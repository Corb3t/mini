#!/usr/bin/env node
// Usage: node soak_logger.mjs --url=http://192.168.1.111 --out=<dir> [--seconds=1800]
//          [--ui-root=<checkout with frontend/jetkvm-ui/node_modules>] [--no-viewer] [--label=<run>]
// JETKVM_TOKEN in the environment is sent as a Bearer token (inject it with op run).
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';

const args = Object.fromEntries(process.argv.slice(2).map(a => {
  const [k, ...v] = a.replace(/^--/, '').split('=');
  return [k, v.length ? v.join('=') : true];
}));
if (!args.url || !args.out) {
  console.error('usage: soak_logger.mjs --url=<mini> --out=<dir> [--seconds=1800] [--ui-root=<checkout>] [--no-viewer] [--label=<run>]');
  process.exit(2);
}
const url = String(args.url).replace(/\/$/, '');
const seconds = Number(args.seconds ?? 1800);
const out = path.resolve(String(args.out));
fs.mkdirSync(out, { recursive: true });
const headers = process.env.JETKVM_TOKEN ? { Authorization: `Bearer ${process.env.JETKVM_TOKEN}` } : {};

async function getJson(pathname, timeoutMs = 2500) {
  const response = await fetch(url + pathname, { headers, signal: AbortSignal.timeout(timeoutMs) });
  if (!response.ok) throw new Error(`${pathname} HTTP ${response.status}`);
  return response.json();
}

async function rpc(method) {
  const response = await fetch(`${url}/api/rpc`, {
    method: 'POST', headers: { ...headers, 'Content-Type': 'application/json' },
    body: JSON.stringify({ jsonrpc: '2.0', id: 1, method }), signal: AbortSignal.timeout(5000),
  });
  const body = await response.json();
  if (body.error) throw new Error(`${method}: ${body.error.message}`);
  return body.result;
}

function find(object, key, prefer) {
  let first;
  const walk = (o, trail) => {
    if (!o || typeof o !== 'object' || Array.isArray(o)) return undefined;
    for (const [k, v] of Object.entries(o)) {
      const here = trail ? `${trail}.${k}` : k;
      if (k === key && (v === null || typeof v !== 'object')) {
        if (!prefer || here.includes(prefer)) return v;
        if (first === undefined) first = v;
      }
      const deeper = walk(v, here);
      if (deeper !== undefined) return deeper;
    }
    return undefined;
  };
  const hit = walk(object, '');
  return hit !== undefined ? hit : first;
}

function deviceSample(stats) {
  return {
    uptimeSeconds: find(stats, 'uptimeSeconds'),
    encoderFps: find(stats, 'fps'),
    accessUnitsSent: find(stats, 'accessUnitsSent'),
    accessUnitsNoSlot: find(stats, 'accessUnitsNoSlot'),
    accessUnitsStalled: find(stats, 'accessUnitsStalled'),
    rtpRetransmits: find(stats, 'rtpRetransmits', 'network'),
    nackCount: find(stats, 'nackCount'),
    pliCount: find(stats, 'pliCount'),
    peerTaskStackHighWatermark: find(stats, 'peerTaskStackHighWatermark'),
    wifiConnected: find(stats, 'connected', 'wifi'),
    rssiDbm: find(stats, 'rssiDbm', 'wifi'),
    channel: find(stats, 'channel', 'wifi'),
    disconnects: find(stats, 'disconnects', 'wifi'),
    lastDisconnectReason: find(stats, 'lastDisconnectReason', 'wifi'),
    linkRefreshFailures: find(stats, 'linkRefreshFailures', 'wifi'),
  };
}

const VIEWER_HOOK = () => {
  window.__exp21Peers = [];
  const Original = window.RTCPeerConnection;
  window.RTCPeerConnection = function (...a) {
    const pc = new Original(...a);
    window.__exp21Peers.push(pc);
    return pc;
  };
  window.RTCPeerConnection.prototype = Original.prototype;
};

async function viewerSample(page) {
  return page.evaluate(async () => {
    const video = document.querySelector('video');
    const quality = video?.getVideoPlaybackQuality?.();
    let inbound = null;
    for (const pc of window.__exp21Peers ?? []) {
      if (pc.connectionState === 'closed') continue;
      (await pc.getStats()).forEach(r => {
        if (r.type === 'inbound-rtp' && r.kind === 'video') inbound = r;
      });
    }
    return {
      framesDecoded: inbound?.framesDecoded ?? null,
      framesReceived: inbound?.framesReceived ?? null,
      framesDropped: inbound?.framesDropped ?? null,
      packetsLost: inbound?.packetsLost ?? null,
      freezeCount: inbound?.freezeCount ?? null,
      totalFreezesDuration: inbound?.totalFreezesDuration ?? null,
      webrtcFps: inbound?.framesPerSecond ?? null,
      frameWidth: inbound?.frameWidth ?? null,
      frameHeight: inbound?.frameHeight ?? null,
      videoElemTotalFrames: quality?.totalVideoFrames ?? null,
      videoElemDroppedFrames: quality?.droppedVideoFrames ?? null,
    };
  });
}

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const recordingFile = path.join(out, 'recording.jsonl');
const recording = fs.createWriteStream(recordingFile);
const state = {};
for (const [name, method] of [['wifiSettings', 'getWifiSettings'], ['tailscale', 'getTailscaleStatus'], ['version', 'getLocalVersion']]) {
  try { state[name] = await rpc(method); } catch (e) { state[name] = { error: e.message }; }
}
if (state.wifiSettings && !state.wifiSettings.error) {
  const { band, channel, rssi, connected, ssid } = state.wifiSettings;
  state.wifiSettings = { band, channel, rssi, connected, ssidSet: Boolean(ssid) };
}

let browser = null;
let page = null;
if (!args['no-viewer']) {
  const uiRoot = path.resolve(String(args['ui-root'] ?? process.cwd()));
  const require = createRequire(path.join(uiRoot, 'frontend', 'jetkvm-ui', 'node_modules') + path.sep);
  const { chromium } = require('playwright-core');
  browser = await chromium.launch({
    headless: true,
    ...(process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE ? { executablePath: process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE } : { channel: 'chrome' }),
    args: ['--autoplay-policy=no-user-gesture-required', '--disable-audio-output', '--disable-accelerated-video-decode'],
  });
  const context = await browser.newContext({ viewport: { width: 1920, height: 1080 } });
  await context.addInitScript(VIEWER_HOOK);
  page = await context.newPage();
  await page.goto(`${url}/`, { waitUntil: 'domcontentloaded', timeout: 30_000 });
  const deadline = Date.now() + 60_000;
  while (Date.now() < deadline && !((await viewerSample(page)).framesDecoded > 0)) await sleep(1000);
}

const started = Date.now();
const rows = [];
let stop = false;
process.on('SIGINT', () => { stop = true; });
process.on('SIGTERM', () => { stop = true; });
for (let i = 0; i <= seconds && !stop; i++) {
  const due = started + i * 1000;
  if (Date.now() < due) await sleep(due - Date.now());
  const row = { t: Date.now(), dt: (Date.now() - started) / 1000 };
  try {
    const raw = await getJson('/webrtc/stats?details=1');
    row.device = deviceSample(raw);
    if (i % 60 === 0) row.raw = raw;
  } catch (e) {
    row.device = null;
    row.deviceError = e.message;
  }
  if (page) {
    try { row.viewer = await viewerSample(page); } catch (e) { row.viewer = null; row.viewerError = e.message; }
  }
  recording.write(JSON.stringify(row) + '\n');
  delete row.raw;
  rows.push(row);
}
recording.end();
for (const [name, method] of [['wifiSettingsEnd', 'getWifiSettings'], ['tailscaleEnd', 'getTailscaleStatus']]) {
  try { state[name] = await rpc(method); } catch (e) { state[name] = { error: e.message }; }
}
if (state.wifiSettingsEnd && !state.wifiSettingsEnd.error) {
  const { band, channel, rssi, connected } = state.wifiSettingsEnd;
  state.wifiSettingsEnd = { band, channel, rssi, connected };
}
if (browser) await browser.close();

const withDevice = rows.filter(r => r.device);
const delta = key => {
  const values = withDevice.map(r => r.device[key]).filter(v => typeof v === 'number');
  return values.length >= 2 ? values.at(-1) - values[0] : null;
};
const minimum = key => {
  const values = withDevice.map(r => r.device[key]).filter(v => typeof v === 'number');
  return values.length ? Math.min(...values) : null;
};
const quantile = (values, q) => {
  if (!values.length) return null;
  const sorted = [...values].sort((a, b) => a - b);
  return sorted[Math.min(sorted.length - 1, Math.floor(q * (sorted.length - 1)))];
};
const viewerRows = rows.filter(r => r.viewer && typeof r.viewer.framesDecoded === 'number');
const decodedFps = viewerRows.slice(1).map((r, i) => (r.viewer.framesDecoded - viewerRows[i].viewer.framesDecoded) / ((r.t - viewerRows[i].t) / 1000));
let lastDecodeAt = viewerRows[0]?.t ?? null;
let maxNoDecodeGapSec = 0;
for (let i = 1; i < viewerRows.length; i++) {
  if (viewerRows[i].viewer.framesDecoded > viewerRows[i - 1].viewer.framesDecoded) {
    maxNoDecodeGapSec = Math.max(maxNoDecodeGapSec, (viewerRows[i].t - lastDecodeAt) / 1000);
    lastDecodeAt = viewerRows[i].t;
  }
}
const viewerDelta = key => viewerRows.length >= 2 ? viewerRows.at(-1).viewer[key] - viewerRows[0].viewer[key] : null;
const uptimes = withDevice.map(r => r.device.uptimeSeconds).filter(v => typeof v === 'number');
const summary = {
  label: args.label ?? null,
  url,
  seconds: (rows.at(-1).t - rows[0].t) / 1000,
  samples: rows.length,
  deviceSamples: withDevice.length,
  devicePollErrors: rows.length - withDevice.length,
  rebootSeen: uptimes.some((v, i) => i > 0 && v < uptimes[i - 1]),
  state,
  deltas: {
    accessUnitsNoSlot: delta('accessUnitsNoSlot'),
    accessUnitsSent: delta('accessUnitsSent'),
    accessUnitsStalled: delta('accessUnitsStalled'),
    rtpRetransmits: delta('rtpRetransmits'),
    nackCount: delta('nackCount'),
    pliCount: delta('pliCount'),
    disconnects: delta('disconnects'),
    linkRefreshFailures: delta('linkRefreshFailures'),
  },
  peerTaskStackHighWatermarkMin: minimum('peerTaskStackHighWatermark'),
  rssiDbm: {
    min: minimum('rssiDbm'),
    median: quantile(withDevice.map(r => r.device.rssiDbm).filter(v => typeof v === 'number'), 0.5),
  },
  channels: [...new Set(withDevice.map(r => r.device.channel))],
  disconnectReasons: [...new Set(withDevice.map(r => r.device.lastDisconnectReason))],
  viewer: page ? {
    samples: viewerRows.length,
    decodedFpsMean: decodedFps.length ? decodedFps.reduce((a, b) => a + b, 0) / decodedFps.length : null,
    decodedFpsP5: quantile(decodedFps, 0.05),
    decodedFpsMedian: quantile(decodedFps, 0.5),
    secondsBelow29_5: decodedFps.filter(v => v < 29.5).length,
    maxNoDecodeGapSec,
    framesDecoded: viewerDelta('framesDecoded'),
    framesDropped: viewerDelta('framesDropped'),
    packetsLost: viewerDelta('packetsLost'),
    freezeCount: viewerDelta('freezeCount'),
    videoElemDroppedFrames: viewerDelta('videoElemDroppedFrames'),
  } : null,
};
fs.writeFileSync(path.join(out, 'summary.json'), JSON.stringify(summary, null, 2) + '\n');
console.log(JSON.stringify(summary, null, 2));

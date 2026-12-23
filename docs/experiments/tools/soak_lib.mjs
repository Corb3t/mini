import { createRequire } from 'node:module';
import path from 'node:path';

export const VIEWER_START_TIMEOUT_MS = 60_000;
export const OPEN_GAP_LIMIT_SEC = 5;

export function find(object, key, prefer) {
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

export function deviceSample(stats) {
  return {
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
    hdmiSync: find(stats, 'sync', 'hdmiReceiver'),
    hdmiWidth: find(stats, 'detectedWidth', 'hdmiReceiver'),
    hdmiHeight: find(stats, 'detectedHeight', 'hdmiReceiver'),
    hdmiFps: find(stats, 'detectedFps', 'hdmiReceiver'),
  };
}

export const RULE_FIELDS = [
  'accessUnitsNoSlot', 'rtpRetransmits', 'peerTaskStackHighWatermark', 'disconnects', 'linkRefreshFailures',
];

const CHANNEL_NOT_READY = /RPC data channel not available|no RPC channel/;

export function rpcClient({ url, token, page, fetchImpl = fetch, channelWaitMs = 15_000, sleep = ms => new Promise(r => setTimeout(r, ms)) }) {
  const once = (method, params) => page.evaluate(([m, p]) => new Promise((resolve, reject) => {
    const hooks = window.__kvmTestHooks;
    if (!hooks) return reject(new Error('no RPC channel'));
    hooks.sendJsonRpc(m, p, r => (r.error ? reject(new Error(`${m}: ${r.error.message}`)) : resolve(r.result)), 5000);
  }), [method, params]);
  const overPage = async (method, params) => {
    let waited = 0;
    for (;;) {
      try {
        return await once(method, params);
      } catch (e) {
        if (!CHANNEL_NOT_READY.test(e.message) || waited >= channelWaitMs) throw e;
        await sleep(500);
        waited += 500;
      }
    }
  };
  const overHttp = async (method, params) => {
    const response = await fetchImpl(`${url}/api/rpc`, {
      method: 'POST',
      headers: { Authorization: `Bearer ${token}`, 'Content-Type': 'application/json' },
      body: JSON.stringify({ jsonrpc: '2.0', id: 1, method, params }),
      signal: AbortSignal.timeout(5000),
    });
    const body = await response.json();
    if (body.error) throw new Error(`${method}: ${body.error.message}`);
    return body.result;
  };
  return async (method, params = {}) => {
    if (page) {
      try { return await overPage(method, params); } catch (e) { if (!token) throw e; }
    }
    if (!token) throw new Error(`${method}: no RPC path (no viewer page and no JETKVM_TOKEN)`);
    return overHttp(method, params);
  };
}

export function launchViewer(uiRoot) {
  const require = createRequire(path.join(uiRoot, 'frontend', 'jetkvm-ui', 'node_modules') + path.sep);
  const { chromium } = require('playwright-core');
  return chromium.launch({
    headless: true,
    ...(process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE
      ? { executablePath: process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE } : { channel: 'chrome' }),
    args: ['--autoplay-policy=no-user-gesture-required', '--disable-audio-output', '--disable-accelerated-video-decode'],
  });
}

export const VIEWER_HOOK = () => {
  window.__exp21Peers = [];
  const Original = window.RTCPeerConnection;
  window.RTCPeerConnection = function (...a) {
    const pc = new Original(...a);
    window.__exp21Peers.push(pc);
    return pc;
  };
  window.RTCPeerConnection.prototype = Original.prototype;
};

export function viewerSample(page) {
  return page.evaluate(async () => {
    const video = document.querySelector('video');
    const quality = video?.getVideoPlaybackQuality?.();
    const peers = window.__exp21Peers ?? [];
    const inbound = [];
    for (let i = 0; i < peers.length; i++) {
      const pc = peers[i];
      if (pc.connectionState === 'closed') continue;
      let video = null;
      (await pc.getStats()).forEach(r => { if (r.type === 'inbound-rtp' && r.kind === 'video') video = r; });
      if (video) {
        inbound.push({
          pc: i,
          framesDecoded: video.framesDecoded ?? 0,
          framesReceived: video.framesReceived ?? 0,
          framesDropped: video.framesDropped ?? 0,
          packetsLost: video.packetsLost ?? 0,
          freezeCount: video.freezeCount ?? 0,
          totalFreezesDuration: video.totalFreezesDuration ?? 0,
          frameWidth: video.frameWidth ?? null,
          frameHeight: video.frameHeight ?? null,
        });
      }
    }
    return {
      peerConnections: peers.length,
      openPeerConnections: peers.filter(pc => pc.connectionState !== 'closed').length,
      inbound,
      videoElemTotalFrames: quality?.totalVideoFrames ?? null,
      videoElemDroppedFrames: quality?.droppedVideoFrames ?? null,
    };
  });
}

export const decodedTotal = viewer => (viewer?.inbound ?? []).reduce((sum, r) => sum + (r.framesDecoded || 0), 0);

export async function waitForFirstFrame(sample, { timeoutMs = VIEWER_START_TIMEOUT_MS, now = Date.now, sleep } = {}) {
  const end = now() + timeoutMs;
  for (;;) {
    let viewer = null;
    try { viewer = await sample(); } catch { viewer = null; }
    if (decodedTotal(viewer) > 0) return viewer;
    if (now() >= end) {
      throw new Error(`the viewer decoded no frames within ${Math.round(timeoutMs / 1000)} s`);
    }
    await sleep(1000);
  }
}

function perPcDelta(prev, cur, key) {
  if (!cur) return 0;
  const before = new Map((prev?.inbound ?? []).map(r => [r.pc, r[key] || 0]));
  let sum = 0;
  for (const r of cur.inbound ?? []) {
    const d = (r[key] || 0) - (before.get(r.pc) ?? 0);
    if (d > 0) sum += d;
  }
  return sum;
}

const quantile = (values, q) => {
  if (!values.length) return null;
  const sorted = [...values].sort((a, b) => a - b);
  return sorted[Math.min(sorted.length - 1, Math.floor(q * (sorted.length - 1)))];
};

export function summarize(rows, { endT } = {}) {
  const device = rows.filter(r => r.device);
  const series = key => device.map(r => r.device[key]).filter(v => typeof v === 'number');
  const delta = key => {
    const v = series(key);
    return v.length >= 2 ? v.at(-1) - v[0] : null;
  };
  const min = key => {
    const v = series(key);
    return v.length ? Math.min(...v) : null;
  };
  const healthRows = rows.filter(r => typeof r.uptimeSeconds === 'number');
  let reboots = 0;
  for (let i = 1; i < healthRows.length; i++) {
    if (healthRows[i].uptimeSeconds < healthRows[i - 1].uptimeSeconds) reboots++;
  }

  const finalT = endT ?? rows.at(-1)?.t ?? 0;
  const viewerRows = rows.filter(r => 'viewer' in r);
  let viewer = null;
  if (viewerRows.length) {
    const fps = [];
    let lastDecodeAt = null;
    let maxClosedGap = 0;
    let prev = null;
    let viewerStoppedAt = null;
    let frames = 0;
    let dropped = 0;
    let lost = 0;
    let freezes = 0;
    let peerConnections = 0;
    for (const r of viewerRows) {
      if (!r.viewer) {
        if (viewerStoppedAt === null) viewerStoppedAt = r.t;
        continue;
      }
      viewerStoppedAt = null;
      peerConnections = Math.max(peerConnections, r.viewer.peerConnections ?? 0);
      const decoded = perPcDelta(prev?.viewer, r.viewer, 'framesDecoded');
      if (prev) {
        fps.push(decoded / ((r.t - prev.t) / 1000));
        frames += decoded;
        dropped += perPcDelta(prev.viewer, r.viewer, 'framesDropped');
        lost += perPcDelta(prev.viewer, r.viewer, 'packetsLost');
        freezes += perPcDelta(prev.viewer, r.viewer, 'freezeCount');
      }
      const anyDecoded = prev ? decoded > 0 : decodedTotal(r.viewer) > 0;
      if (anyDecoded) {
        if (lastDecodeAt !== null) maxClosedGap = Math.max(maxClosedGap, (r.t - lastDecodeAt) / 1000);
        lastDecodeAt = r.t;
      }
      prev = { t: r.t, viewer: r.viewer };
    }
    const openGapAtEndSec = lastDecodeAt === null ? (finalT - viewerRows[0].t) / 1000 : (finalT - lastDecodeAt) / 1000;
    viewer = {
      samples: viewerRows.filter(r => r.viewer).length,
      failedSamples: viewerRows.filter(r => !r.viewer).length,
      peerConnections,
      reconnects: Math.max(0, peerConnections - 1),
      decodedFpsMean: fps.length ? fps.reduce((a, b) => a + b, 0) / fps.length : null,
      decodedFpsP5: quantile(fps, 0.05),
      decodedFpsMedian: quantile(fps, 0.5),
      secondsBelow29_5: fps.filter(v => v < 29.5).length,
      negativeFpsSamples: fps.filter(v => v < 0).length,
      framesDecoded: frames,
      framesDropped: dropped,
      packetsLost: lost,
      freezeCount: freezes,
      maxClosedGapSec: maxClosedGap,
      openGapAtEndSec,
      maxNoDecodeGapSec: Math.max(maxClosedGap, openGapAtEndSec),
      viewerStopped: viewerStoppedAt !== null,
    };
  }

  const missingRuleFields = RULE_FIELDS.filter(k => !series(k).length);
  const hdmiRows = device.filter(r => r.device.hdmiSync !== undefined && r.device.hdmiSync !== null);
  const hdmiBad = hdmiRows.filter(r => !(r.device.hdmiSync === true && r.device.hdmiWidth === 1920
    && r.device.hdmiHeight === 1080 && r.device.hdmiFps === 30));
  const hdmi = { samples: hdmiRows.length, badSamples: hdmiBad.length, firstBadT: hdmiBad[0]?.t ?? null };
  const validity = [];
  if (hdmi.badSamples > 0) validity.push('hdmi-signal-lost');
  if (reboots > 0) validity.push('reboot');
  if (viewer?.viewerStopped) validity.push('viewer-stopped');
  if (viewer && viewer.openGapAtEndSec > OPEN_GAP_LIMIT_SEC) validity.push('open-decode-gap');
  if (viewer && viewer.reconnects > 0) validity.push('viewer-reconnected');

  return {
    samples: rows.length,
    deviceSamples: device.length,
    devicePollErrors: rows.length - device.length,
    healthSamples: healthRows.length,
    reboots,
    uptimeFirst: healthRows[0]?.uptimeSeconds ?? null,
    uptimeLast: healthRows.at(-1)?.uptimeSeconds ?? null,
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
    peerTaskStackHighWatermarkMin: min('peerTaskStackHighWatermark'),
    encoderFpsMean: series('encoderFps').length ? series('encoderFps').reduce((a, b) => a + b, 0) / series('encoderFps').length : null,
    rssiDbm: { min: min('rssiDbm'), median: quantile(series('rssiDbm'), 0.5) },
    channels: [...new Set(device.map(r => r.device.channel))],
    disconnectReasons: [...new Set(device.map(r => r.device.lastDisconnectReason))],
    missingRuleFields,
    hdmi,
    viewer,
    validity,
  };
}

export function bootReady({ health, version, wifi, tailscale }, { version: expected, beforeUptime, previousUptime }) {
  const uptime = health?.uptimeSeconds;
  const checks = {
    rebooted: typeof uptime === 'number' && Number.isFinite(beforeUptime) && uptime < beforeUptime,
    counting: typeof uptime === 'number' && typeof previousUptime === 'number' && uptime > previousUptime,
    version: version?.systemVersion === expected,
    wifiConnected: wifi?.connected === true,
    tailscaleRunning: tailscale?.backendState === 'Running',
  };
  return { ready: Object.values(checks).every(Boolean), checks };
}

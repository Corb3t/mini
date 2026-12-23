#!/usr/bin/env node
// Usage: node soak_logger.mjs --url=http://192.168.1.111 --out=<dir> [--seconds=1800]
//          [--ui-root=<checkout with frontend/jetkvm-ui/node_modules>] [--no-viewer] [--label=<run>]
// JETKVM_TOKEN in the environment is sent as a Bearer token (inject it with op run).
// Exit status: 0 run complete, 2 usage, 3 the viewer decoded no frames within 60 s.
import fs from 'node:fs';
import path from 'node:path';
import {
  VIEWER_HOOK, deviceSample, launchViewer, rpcClient, summarize, viewerSample, waitForFirstFrame,
} from './soak_lib.mjs';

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
const token = process.env.JETKVM_TOKEN || null;
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

async function getStats() {
  const response = await fetch(`${url}/webrtc/stats?details=1`, {
    headers: token ? { Authorization: `Bearer ${token}` } : {}, signal: AbortSignal.timeout(2500),
  });
  if (!response.ok) throw new Error(`stats HTTP ${response.status}`);
  return response.json();
}

let browser = null;
let page = null;
if (!args['no-viewer']) {
  browser = await launchViewer(path.resolve(String(args['ui-root'] ?? process.cwd())));
  const context = await browser.newContext({ viewport: { width: 1920, height: 1080 } });
  await context.addInitScript(VIEWER_HOOK);
  page = await context.newPage();
  await page.goto(`${url}/`, { waitUntil: 'domcontentloaded', timeout: 30_000 });
  try {
    await waitForFirstFrame(() => viewerSample(page), { sleep });
  } catch (e) {
    console.error(e.message);
    fs.writeFileSync(path.join(out, 'summary.json'), JSON.stringify({ label: args.label ?? null, error: e.message }, null, 2) + '\n');
    await browser.close();
    process.exit(3);
  }
}
const rpc = rpcClient({ url, token, page });

const state = {};
const pick = (o, keys) => (o && !o.error ? Object.fromEntries(keys.map(k => [k, o[k]])) : o);
async function readState(suffix) {
  for (const [name, method, keys] of [
    ['version', 'getLocalVersion', null],
    ['wifiSettings', 'getWifiSettings', ['band', 'channel', 'rssi', 'connected', 'applying', 'apply_failed']],
    ['tailscale', 'getTailscaleStatus', ['running', 'backendState', 'loggedIn']],
    ['deviceHealth', 'getDeviceHealth', null],
    ['apiTokens', 'getApiAccess', null],
  ]) {
    try {
      let value = await rpc(method);
      if (method === 'getApiAccess') value = (value.tokens ?? []).map(t => ({ name: t.name, client: t.client, role: t.role, lastUsedAt: t.lastUsedAt }));
      state[name + suffix] = keys ? pick(value, keys) : value;
    } catch (e) {
      state[name + suffix] = { error: e.message };
    }
  }
}
const tokenUse = () => {
  const before = Array.isArray(state.apiTokensStart) ? state.apiTokensStart : [];
  const after = Array.isArray(state.apiTokensEnd) ? state.apiTokensEnd : [];
  return after.filter(t => /desk/i.test(`${t.name} ${t.client}`)).map(t => ({
    name: t.name,
    lastUsedAtStart: before.find(b => b.name === t.name)?.lastUsedAt ?? null,
    lastUsedAtEnd: t.lastUsedAt,
    advanced: Boolean(t.lastUsedAt) && t.lastUsedAt !== (before.find(b => b.name === t.name)?.lastUsedAt ?? null),
  }));
};
await readState('Start');

const recording = fs.createWriteStream(path.join(out, 'recording.jsonl'));
const rows = [];
let stop = false;
process.on('SIGINT', () => { stop = true; });
process.on('SIGTERM', () => { stop = true; });
const started = Date.now();
for (let i = 0; i <= seconds && !stop; i++) {
  const due = started + i * 1000;
  if (Date.now() < due) await sleep(due - Date.now());
  const row = { t: Date.now(), dt: (Date.now() - started) / 1000 };
  try {
    const raw = await getStats();
    row.device = deviceSample(raw);
    if (i % 60 === 0) row.raw = raw;
  } catch (e) {
    row.device = null;
    row.deviceError = e.message;
  }
  try {
    const health = await rpc('getDeviceHealth');
    row.uptimeSeconds = health.uptimeSeconds;
  } catch (e) {
    row.healthError = e.message;
  }
  if (page) {
    try { row.viewer = await viewerSample(page); } catch (e) { row.viewer = null; row.viewerError = e.message; }
  }
  recording.write(JSON.stringify(row) + '\n');
  delete row.raw;
  rows.push(row);
}
const endT = Date.now();
await new Promise(resolve => recording.end(resolve));
await readState('End');
if (browser) await browser.close().catch(() => {});

const summary = { label: args.label ?? null, url, seconds: (endT - started) / 1000, deskHub: tokenUse(), state, ...summarize(rows, { endT }) };
fs.writeFileSync(path.join(out, 'summary.json'), JSON.stringify(summary, null, 2) + '\n');
console.log(JSON.stringify(summary, null, 2));

import assert from 'node:assert/strict';
import test from 'node:test';
import { bootReady, summarize, waitForFirstFrame } from './soak_lib.mjs';

const device = n => ({
  accessUnitsNoSlot: n, rtpRetransmits: 10 * n, peerTaskStackHighWatermark: 4000 - n,
  disconnects: 0, linkRefreshFailures: 0, encoderFps: 30, rssiDbm: -65, channel: 100, lastDisconnectReason: 0,
});
const viewer = (inbound, peerConnections = inbound.length) => ({
  peerConnections, openPeerConnections: inbound.length, inbound, videoElemTotalFrames: null, videoElemDroppedFrames: null,
});
const pc = (index, framesDecoded) => ({ pc: index, framesDecoded, framesDropped: 0, packetsLost: 0, freezeCount: 0 });
const row = (s, extra) => ({ t: s * 1000, device: device(s), uptimeSeconds: 1000 + s, ...extra });

test('a viewer that never decodes a frame fails after 60 s', async () => {
  let clock = 0;
  await assert.rejects(
    waitForFirstFrame(async () => viewer([pc(0, 0)]), { now: () => clock, sleep: async ms => { clock += ms; } }),
    /decoded no frames within 60 s/,
  );
  assert.ok(clock >= 60_000);
});

test('a viewer whose page fails to sample also never starts', async () => {
  let clock = 0;
  await assert.rejects(
    waitForFirstFrame(async () => { throw new Error('page crashed'); }, { now: () => clock, sleep: async ms => { clock += ms; } }),
    /decoded no frames/,
  );
});

test('a viewer that decodes returns at once', async () => {
  const v = await waitForFirstFrame(async () => viewer([pc(0, 5)]), { now: () => 0, sleep: async () => {} });
  assert.equal(v.inbound[0].framesDecoded, 5);
});

test('a viewer that dies partway is stopped and its open gap is counted to the end', () => {
  const rows = [];
  for (let s = 0; s <= 10; s++) rows.push(row(s, { viewer: viewer([pc(0, 30 * s)]) }));
  for (let s = 11; s <= 20; s++) rows.push(row(s, { viewer: null, viewerError: 'Target closed' }));
  const summary = summarize(rows, { endT: 20_000 });
  assert.equal(summary.viewer.viewerStopped, true);
  assert.equal(summary.viewer.failedSamples, 10);
  assert.equal(summary.viewer.openGapAtEndSec, 10);
  assert.equal(summary.viewer.maxNoDecodeGapSec, 10);
  assert.ok(summary.validity.includes('viewer-stopped'));
  assert.ok(summary.validity.includes('open-decode-gap'));
});

test('a decode gap still open at the end counts even with the viewer alive', () => {
  const rows = [];
  for (let s = 0; s <= 10; s++) rows.push(row(s, { viewer: viewer([pc(0, 30 * Math.min(s, 3))]) }));
  const summary = summarize(rows, { endT: 10_000 });
  assert.equal(summary.viewer.maxClosedGapSec, 1);
  assert.equal(summary.viewer.openGapAtEndSec, 7);
  assert.equal(summary.viewer.maxNoDecodeGapSec, 7);
  assert.ok(summary.validity.includes('open-decode-gap'));
  assert.equal(summary.viewer.viewerStopped, false);
});

test('a browser reconnect gives no negative frame rate and counts both peer connections', () => {
  const rows = [];
  for (let s = 0; s <= 5; s++) rows.push(row(s, { viewer: viewer([pc(0, 30 * s)]) }));
  rows.push(row(6, { viewer: viewer([], 1) }));
  for (let s = 7; s <= 10; s++) rows.push(row(s, { viewer: viewer([pc(1, 30 * (s - 6))], 2) }));
  const summary = summarize(rows, { endT: 10_000 });
  assert.equal(summary.viewer.negativeFpsSamples, 0);
  assert.equal(summary.viewer.peerConnections, 2);
  assert.equal(summary.viewer.reconnects, 1);
  assert.equal(summary.viewer.framesDecoded, 150 + 120);
  assert.equal(summary.viewer.maxClosedGapSec, 2);
  assert.ok(summary.validity.includes('viewer-reconnected'));
});

test('a reboot is found from getDeviceHealth uptimeSeconds going down', () => {
  const rows = [];
  for (let s = 0; s <= 5; s++) rows.push(row(s, { viewer: viewer([pc(0, 30 * s)]) }));
  rows.push({ t: 6000, device: null, deviceError: 'fetch failed', healthError: 'fetch failed', viewer: viewer([pc(0, 150)]) });
  for (let s = 7; s <= 10; s++) rows.push({ ...row(s, { viewer: viewer([pc(0, 150)]) }), uptimeSeconds: s - 6 });
  const summary = summarize(rows, { endT: 10_000 });
  assert.equal(summary.reboots, 1);
  assert.ok(summary.validity.includes('reboot'));
  assert.equal(summary.devicePollErrors, 1);
});

test('a clean run is valid and every rule field has a value', () => {
  const rows = [];
  for (let s = 0; s <= 10; s++) rows.push(row(s, { viewer: viewer([pc(0, 30 * s)]) }));
  const summary = summarize(rows, { endT: 10_000 });
  assert.deepEqual(summary.validity, []);
  assert.deepEqual(summary.missingRuleFields, []);
  assert.equal(summary.deltas.accessUnitsNoSlot, 10);
  assert.equal(summary.deltas.rtpRetransmits, 100);
  assert.equal(summary.peerTaskStackHighWatermarkMin, 3990);
  assert.equal(summary.viewer.decodedFpsMean, 30);
  assert.equal(summary.reboots, 0);
});

test('a missing rule field is reported', () => {
  const rows = [0, 1, 2].map(s => ({ ...row(s), device: { ...device(s), accessUnitsNoSlot: undefined } }));
  assert.deepEqual(summarize(rows).missingRuleFields, ['accessUnitsNoSlot']);
});

test('boot is ready only after a reboot, counting uptime, the expected version, Wi-Fi and Tailscale', () => {
  const reading = {
    health: { uptimeSeconds: 40 }, version: { systemVersion: '0.5.27-exp21a.2' },
    wifi: { connected: true }, tailscale: { backendState: 'Running' },
  };
  const options = { version: '0.5.27-exp21a.2', beforeUptime: 28613, previousUptime: 35 };
  assert.equal(bootReady(reading, options).ready, true);
  assert.equal(bootReady(reading, { ...options, previousUptime: null }).ready, false);
  assert.equal(bootReady({ ...reading, health: { uptimeSeconds: 30000 } }, { ...options, previousUptime: 29000 }).ready, false);
  assert.equal(bootReady({ ...reading, version: { systemVersion: '0.5.27-fork-a986922' } }, options).ready, false);
  assert.equal(bootReady({ ...reading, tailscale: { backendState: 'Starting' } }, options).ready, false);
});

test('an RPC over the page waits for the data channel to open', async () => {
  const { rpcClient } = await import('./soak_lib.mjs');
  let calls = 0;
  const page = { evaluate: async () => { calls++; if (calls < 4) throw new Error('page.evaluate: Error: getDeviceHealth: RPC data channel not available'); return { uptimeSeconds: 12 }; } };
  const rpc = rpcClient({ url: 'http://mini', token: null, page, sleep: async () => {} });
  assert.deepEqual(await rpc('getDeviceHealth'), { uptimeSeconds: 12 });
  assert.equal(calls, 4);
  const never = rpcClient({ url: 'http://mini', token: null, page: { evaluate: async () => { throw new Error('RPC data channel not available'); } }, sleep: async () => {}, channelWaitMs: 2000 });
  await assert.rejects(never('getDeviceHealth'), /data channel not available/);
});

test('an HDMI signal that drops during the run marks it unused', () => {
  const hd = ok => ({ hdmiSync: ok, hdmiWidth: ok ? 1920 : 0, hdmiHeight: ok ? 1080 : 0, hdmiFps: ok ? 30 : 0 });
  const rows = [];
  for (let s = 0; s <= 10; s++) {
    const r = row(s, { viewer: viewer([pc(0, 30 * s)]) });
    Object.assign(r.device, hd(s !== 5));
    rows.push(r);
  }
  const summary = summarize(rows, { endT: 10_000 });
  assert.deepEqual(summary.hdmi, { samples: 11, badSamples: 1, firstBadT: 5000 });
  assert.ok(summary.validity.includes('hdmi-signal-lost'));
});

test('a steady 1080p30 HDMI signal leaves the run valid', () => {
  const rows = [];
  for (let s = 0; s <= 10; s++) {
    const r = row(s, { viewer: viewer([pc(0, 30 * s)]) });
    Object.assign(r.device, { hdmiSync: true, hdmiWidth: 1920, hdmiHeight: 1080, hdmiFps: 30 });
    rows.push(r);
  }
  const summary = summarize(rows, { endT: 10_000 });
  assert.equal(summary.hdmi.badSamples, 0);
  assert.deepEqual(summary.validity, []);
});

#!/usr/bin/env node
// Usage: node wait_boot.mjs --url=http://192.168.1.111 --version=<expected> --before-uptime=<s>
//          [--ui-root=<checkout>] [--timeout=900]
// Gate 4: the Mini rebooted (getDeviceHealth uptimeSeconds below --before-uptime and counting),
// runs --version, Wi-Fi is connected and Tailscale is Running. Exit 0 when all hold, 1 on timeout.
import path from 'node:path';
import { bootReady, launchViewer, rpcClient } from './soak_lib.mjs';

const args = Object.fromEntries(process.argv.slice(2).map(a => {
  const [k, ...v] = a.replace(/^--/, '').split('=');
  return [k, v.join('=')];
}));
const url = args.url.replace(/\/$/, '');
const deadline = Date.now() + Number(args.timeout || 900) * 1000;
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const browser = await launchViewer(path.resolve(args['ui-root'] || process.cwd()));
let last = null;
let previousUptime = null;
try {
  while (Date.now() < deadline) {
    const context = await browser.newContext();
    try {
      const page = await context.newPage();
      await page.goto(`${url}/`, { waitUntil: 'domcontentloaded', timeout: 15_000 });
      const rpc = rpcClient({ url, token: process.env.JETKVM_TOKEN || null, page });
      const reading = {
        health: await rpc('getDeviceHealth'),
        version: await rpc('getLocalVersion'),
        wifi: await rpc('getWifiSettings'),
        tailscale: await rpc('getTailscaleStatus'),
      };
      const verdict = bootReady(reading, {
        version: args.version, beforeUptime: Number(args['before-uptime']), previousUptime,
      });
      previousUptime = reading.health.uptimeSeconds;
      last = { at: new Date().toISOString(), ...verdict, uptimeSeconds: reading.health.uptimeSeconds,
        resetReason: reading.health.resetReason, version: reading.version?.systemVersion,
        band: reading.wifi?.band, channel: reading.wifi?.channel, rssi: reading.wifi?.rssi,
        tailscale: reading.tailscale?.backendState };
      console.error(JSON.stringify(last));
      if (verdict.ready) {
        console.log(JSON.stringify(last));
        process.exitCode = 0;
        break;
      }
    } catch (e) {
      last = { at: new Date().toISOString(), error: e.message.split('\n')[0] };
      console.error(JSON.stringify(last));
    } finally {
      await context.close().catch(() => {});
    }
    await sleep(5000);
  }
  if (!last?.ready) {
    console.log(JSON.stringify({ timeout: true, last }));
    process.exitCode = 1;
  }
} finally {
  await browser.close().catch(() => {});
}

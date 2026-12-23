#!/usr/bin/env node
// Usage: node target_screen.mjs --url=http://192.168.1.111 --out=<dir> --name=<prefix> [--reload] [--ui-root=<checkout>]
// Saves one frame of the Mini's video as <prefix>.png (the target's screen through the Mini), the token
// use list as <prefix>-tokens.json, and with --reload then sends Command-R (left GUI + R) once.
// Never run during a soak.
import fs from 'node:fs';
import path from 'node:path';
import { VIEWER_HOOK, launchViewer, rpcClient, viewerSample, waitForFirstFrame } from './soak_lib.mjs';

const args = Object.fromEntries(process.argv.slice(2).map(a => {
  const [k, ...v] = a.replace(/^--/, '').split('=');
  return [k, v.length ? v.join('=') : true];
}));
const url = String(args.url).replace(/\/$/, '');
const out = path.resolve(String(args.out));
fs.mkdirSync(out, { recursive: true });
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const LEFT_GUI = 0x08;
const HID_R = 0x15;

const browser = await launchViewer(path.resolve(String(args['ui-root'] ?? process.cwd())));
try {
  const context = await browser.newContext({ viewport: { width: 1920, height: 1080 } });
  await context.addInitScript(VIEWER_HOOK);
  const page = await context.newPage();
  await page.goto(`${url}/`, { waitUntil: 'domcontentloaded', timeout: 30_000 });
  await waitForFirstFrame(() => viewerSample(page), { sleep });
  await sleep(2000);
  const rpc = rpcClient({ url, token: null, page });
  const tokens = (await rpc('getApiAccess')).tokens.map(t => ({ name: t.name, client: t.client, role: t.role, lastUsedAt: t.lastUsedAt }));
  const frame = await page.evaluate(() => {
    const video = document.querySelector('video');
    const canvas = document.createElement('canvas');
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    canvas.getContext('2d').drawImage(video, 0, 0);
    return { width: canvas.width, height: canvas.height, png: canvas.toDataURL('image/png').split(',')[1] };
  });
  const file = path.join(out, `${args.name}.png`);
  fs.writeFileSync(file, Buffer.from(frame.png, 'base64'));
  const record = { at: new Date().toISOString(), screenshot: file, width: frame.width, height: frame.height, tokens, reloadSent: false };
  if (args.reload) {
    await rpc('keyboardReport', { modifier: LEFT_GUI, keys: [HID_R] });
    await sleep(60);
    await rpc('keyboardReport', { modifier: 0, keys: [] });
    record.reloadSent = true;
    record.reloadAt = new Date().toISOString();
  }
  fs.writeFileSync(path.join(out, `${args.name}-tokens.json`), JSON.stringify(record, null, 2) + '\n');
  console.log(JSON.stringify({ ...record, tokens: record.tokens.length }));
} finally {
  await browser.close().catch(() => {});
}

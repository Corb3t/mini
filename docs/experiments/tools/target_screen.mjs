#!/usr/bin/env node
// Usage: node target_screen.mjs --url=http://192.168.1.111 --out=<dir> --name=<prefix> [--reload | --reload-only [--confirm-restart[=<s>]]] [--ui-root=<checkout>]
// Saves one frame of the Mini's video as <prefix>.png (the target's screen through the Mini), the token
// use list as <prefix>-tokens.json, and with --reload then sends Command-R (left GUI + R) once.
// --reload-only sends Command-R without a new screenshot, after a separate screenshot was checked.
// --confirm-restart also saves one frame <s> seconds (default 5) after Command-R as <prefix>-restart.png
// and records restartShotAt, so restart_check.py can confirm the sprites counter began again.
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

async function commandR(rpc, record) {
  try {
    await rpc('keyboardReport', { modifier: LEFT_GUI, keys: [HID_R, 0, 0, 0, 0, 0] });
    record.reloadAt = new Date().toISOString();
    await sleep(60);
  } finally {
    await rpc('keyboardReport', { modifier: 0, keys: [0, 0, 0, 0, 0, 0] });
  }
  record.reloadSent = true;
}

function grabFrame(page) {
  return page.evaluate(() => {
    const video = document.querySelector('video');
    const canvas = document.createElement('canvas');
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    canvas.getContext('2d').drawImage(video, 0, 0);
    return { width: canvas.width, height: canvas.height, png: canvas.toDataURL('image/png').split(',')[1] };
  });
}

const browser = await launchViewer(path.resolve(String(args['ui-root'] ?? process.cwd())));
try {
  const context = await browser.newContext({ viewport: { width: 1920, height: 1080 } });
  await context.addInitScript(VIEWER_HOOK);
  const page = await context.newPage();
  await page.goto(`${url}/`, { waitUntil: 'domcontentloaded', timeout: 30_000 });
  await waitForFirstFrame(() => viewerSample(page), { sleep });
  await sleep(Number(args.settle ?? 2) * 1000);
  const rpc = rpcClient({ url, token: null, page });
  const tokens = (await rpc('getApiAccess')).tokens.map(t => ({ name: t.name, client: t.client, role: t.role, lastUsedAt: t.lastUsedAt }));
  if (args['reload-only']) {
    const record = { at: new Date().toISOString(), tokens, reloadSent: false };
    await commandR(rpc, record);
    if (args['confirm-restart']) {
      const wait = args['confirm-restart'] === true ? 5 : Number(args['confirm-restart']);
      await sleep(Math.max(0, Date.parse(record.reloadAt) + wait * 1000 - Date.now()));
      const shot = await grabFrame(page);
      record.restartShotAt = new Date().toISOString();
      record.restartShot = path.join(out, `${args.name}-restart.png`);
      fs.writeFileSync(record.restartShot, Buffer.from(shot.png, 'base64'));
    }
    fs.writeFileSync(path.join(out, `${args.name}-tokens.json`), JSON.stringify(record, null, 2) + '\n');
    console.log(JSON.stringify({ ...record, tokens: record.tokens.length }));
    process.exit(0);
  }
  const frame = await grabFrame(page);
  const file = path.join(out, `${args.name}.png`);
  fs.writeFileSync(file, Buffer.from(frame.png, 'base64'));
  const record = { at: new Date().toISOString(), screenshot: file, width: frame.width, height: frame.height, tokens, reloadSent: false };
  if (args.reload) await commandR(rpc, record);
  fs.writeFileSync(path.join(out, `${args.name}-tokens.json`), JSON.stringify(record, null, 2) + '\n');
  console.log(JSON.stringify({ ...record, tokens: record.tokens.length }));
} finally {
  await browser.close().catch(() => {});
}

import { createRequire } from 'node:module';
const [url, ...methods] = process.argv.slice(2);
const require = createRequire(process.env.UI_NODE_MODULES + '/');
const { chromium } = require('playwright-core');
const browser = await chromium.launch({ headless: true, executablePath: process.env.CHROME_BIN });
const page = await (await browser.newContext()).newPage();
await page.goto(url + '/', { waitUntil: 'domcontentloaded', timeout: 30000 });
const out = {};
const end = Date.now() + 45000;
for (const spec of methods) {
  const [m, p] = spec.split('=');
  for (;;) {
    try {
      out[m] = await page.evaluate(([m, p]) => new Promise((res, rej) => {
        const h = window.__kvmTestHooks; if (!h) return rej(new Error('no RPC channel'));
        h.sendJsonRpc(m, p ? JSON.parse(p) : {}, r => r.error ? rej(new Error(r.error.message)) : res(r.result), 10000);
      }), [m, p]);
      break;
    } catch (e) {
      if (!/RPC data channel not available|no RPC channel/.test(e.message) || Date.now() > end) { out[m] = { error: e.message }; break; }
      await new Promise(r => setTimeout(r, 500));
    }
  }
}
console.log(JSON.stringify(out));
await browser.close();

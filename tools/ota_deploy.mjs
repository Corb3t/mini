#!/usr/bin/env node
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { benchFile, buildImage, readBench } from './combined_load/runner/build.mjs';
import { addressTowards } from './combined_load/runner/switches.mjs';

const BENCH_MARKERS = [
  'memoryOwners',
  'qpMax or rateKbps is out of range',
  'JetKVM Mini e2e mock cloud test CA',
  'Wi-Fi setup code: %s',
];

const WEBRTC_REQUIRED_PSRAM_BYTES = 6_029_312;

export function findBenchMarkers(buffer) {
  return BENCH_MARKERS.filter(marker => buffer.includes(Buffer.from(marker, 'utf8')));
}

export function verifyDeviceAdmission(status, expectedVersion) {
  const actualVersion = status?.version?.systemVersion;
  if (expectedVersion && actualVersion !== expectedVersion) {
    throw new Error(`expected systemVersion ${expectedVersion}, got ${actualVersion ?? 'missing'}`);
  }
  const mem = status?.memory;
  if (!mem || typeof mem !== 'object') {
    throw new Error('device_status response missing memory object');
  }
  if (mem.floorsOk !== true) {
    throw new Error(`memory.floorsOk is ${String(mem.floorsOk)} (freePsram=${mem.freePsram}, headroom=${mem.webrtcPsramHeadroom})`);
  }
  if (mem.webrtcPeerAdmissible === false) {
    throw new Error(`memory.webrtcPeerAdmissible is false (freePsram=${mem.freePsram}, headroom=${mem.webrtcPsramHeadroom})`);
  }
  if (!mem.webrtcPeerAllocated && (typeof mem.freePsram !== 'number' || mem.freePsram < WEBRTC_REQUIRED_PSRAM_BYTES)) {
    throw new Error(`idle freePsram ${mem.freePsram} is below ${WEBRTC_REQUIRED_PSRAM_BYTES}`);
  }
  return {
    systemVersion: actualVersion,
    freePsram: mem.freePsram,
    webrtcPsramHeadroom: mem.webrtcPsramHeadroom ?? (mem.freePsram - WEBRTC_REQUIRED_PSRAM_BYTES),
    webrtcPeerAdmissible: mem.webrtcPeerAdmissible ?? true,
  };
}

function readToken(opRef) {
  if (process.env.JETKVM_ADMIN_TOKEN) {
    return process.env.JETKVM_ADMIN_TOKEN.trim();
  }
  if (opRef) {
    const token = execFileSync('op', ['read', opRef], { encoding: 'utf8' }).trim();
    if (!token) throw new Error('1Password returned an empty token');
    return token;
  }
  throw new Error('set JETKVM_ADMIN_TOKEN or pass --op-ref=op://...');
}

async function postJson(url, token, body, timeoutMs = 15_000) {
  const response = await fetch(url, {
    method: 'POST',
    headers: {
      'Content-Type': 'application/json',
      Authorization: `Bearer ${token}`,
      'X-JetKVM-Agent': 'jetkvm-ota-deploy',
    },
    body: JSON.stringify(body),
    signal: AbortSignal.timeout(timeoutMs),
  });
  const text = await response.text();
  if (!response.ok) {
    throw new Error(`HTTP ${response.status} from ${url}: ${text.slice(0, 200)}`);
  }
  return JSON.parse(text);
}

function makeRpc(baseUrl, token) {
  let id = 0;
  return async (method, params, timeoutMs = 15_000) => {
    const payload = { jsonrpc: '2.0', id: ++id, method };
    if (params !== undefined) payload.params = params;
    return postJson(`${baseUrl}/api/rpc`, token, payload, timeoutMs);
  };
}

async function fetchDeviceStatus(baseUrl, token, timeoutMs = 15_000) {
  const reply = await postJson(
    `${baseUrl}/api/mcp`,
    token,
    {
      jsonrpc: '2.0',
      id: 1,
      method: 'tools/call',
      params: { name: 'device_status', arguments: {} },
    },
    timeoutMs,
  );
  if (reply.error) {
    throw new Error(`device_status RPC error: ${JSON.stringify(reply.error)}`);
  }
  const text = reply?.result?.content?.[0]?.text;
  if (typeof text !== 'string') {
    throw new Error('device_status returned no text content');
  }
  return JSON.parse(text);
}

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

export async function deployOta({
  root,
  bench,
  imagePath,
  url,
  opRef,
  version,
  allowBench = false,
  timeoutSeconds = 120,
}) {
  const cfgPath = benchFile(root, bench);
  const benchCfg = readBench(cfgPath);
  const benchName = path.basename(cfgPath, '.env');
  const resolvedImage = imagePath
    ? path.resolve(imagePath)
    : buildImage(root, benchCfg, {
        directory: path.join(root, '.e2e-out', 'release', benchName),
        release: true,
        version,
      });

  const [builtVersion, builtSku] = execFileSync(
    'python3',
    [path.join(root, 'tools', 'mini_image.py'), resolvedImage],
    { encoding: 'utf8' },
  ).trim().split(/\s+/);
  if (!builtVersion || !builtSku) {
    throw new Error(`could not read image header from ${resolvedImage}`);
  }
  if (benchCfg.JETKVM_SKU && builtSku !== benchCfg.JETKVM_SKU) {
    throw new Error(`image SKU ${builtSku} does not match bench SKU ${benchCfg.JETKVM_SKU}`);
  }

  const imageBytes = fs.readFileSync(resolvedImage);
  if (!allowBench) {
    const markers = findBenchMarkers(imageBytes);
    if (markers.length > 0) {
      throw new Error(`refusing bench-instrumented image (${markers.join(', ')}); build with --release or pass --allow-bench`);
    }
  }
  const sha256 = createHash('sha256').update(imageBytes).digest('hex');

  const token = readToken(opRef);
  const targetUrl = (url || benchCfg.JETKVM_URL || '').replace(/\/$/, '');
  if (!targetUrl) {
    throw new Error('no target URL in bench file or --url');
  }
  const rpc = makeRpc(targetUrl, token);
  const localHost = await addressTowards(new URL(targetUrl).hostname);
  const state = { releasesHits: 0, downloadStarted: 0, downloadFinished: 0 };

  let serverBase = '';
  const server = http.createServer((req, res) => {
    const pathname = new URL(req.url, 'http://localhost').pathname;
    if (pathname === '/releases') {
      state.releasesHits++;
      const body = Buffer.from(JSON.stringify({
        systemVersion: '99.0.0',
        systemUrl: `${serverBase}/jetkvm-mini.bin`,
        systemHash: sha256,
      }));
      res.writeHead(200, { 'Content-Type': 'application/json', 'Content-Length': body.length }).end(body);
      return;
    }
    if (pathname === '/jetkvm-mini.bin') {
      state.downloadStarted++;
      res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'Content-Length': imageBytes.length });
      res.end(imageBytes, () => { state.downloadFinished++; });
      return;
    }
    res.writeHead(404, { 'Content-Length': 0 }).end();
  });

  await new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(0, '0.0.0.0', resolve);
  });
  serverBase = `http://${localHost}:${server.address().port}`;

  let origUrl = null;
  let urlChanged = false;
  try {
    const origResp = await rpc('getUpdateApiUrl');
    if (origResp.error) throw new Error(`getUpdateApiUrl failed: ${JSON.stringify(origResp.error)}`);
    origUrl = origResp.result;
    const preHealth = (await rpc('getDeviceHealth')).result ?? {};

    const setResp = await rpc('setUpdateApiUrl', { url: serverBase });
    if (setResp.error) throw new Error(`setUpdateApiUrl failed: ${JSON.stringify(setResp.error)}`);
    urlChanged = true;

    const check = await rpc('checkUpdateComponents', {
      params: { components: { system: '99.0.0' } },
      includePreRelease: false,
    }, 20_000);
    if (check.error || state.releasesHits < 1 || !check.result?.systemUpdateAvailable) {
      throw new Error(`checkUpdateComponents failed: ${JSON.stringify(check)}`);
    }

    try {
      const trig = await rpc('tryUpdateComponents', {
        params: { components: { system: '99.0.0' } },
        includePreRelease: false,
        resetConfig: false,
      }, 30_000);
      if (trig.error) throw new Error(`tryUpdateComponents failed: ${JSON.stringify(trig.error)}`);
    } catch (err) {
      if (err.message.startsWith('tryUpdateComponents failed:')) throw err;
    }

    const deadline = Date.now() + timeoutSeconds * 1000;
    let booted = false;
    let sawPending = false;
    while (Date.now() < deadline) {
      await sleep(2000);
      try {
        const ver = (await rpc('getLocalVersion', undefined, 5000)).result ?? {};
        const health = (await rpc('getDeviceHealth', undefined, 5000)).result ?? {};
        if (ver.systemVersion === builtVersion && (preHealth.uptimeSeconds === undefined || health.uptimeSeconds < preHealth.uptimeSeconds || state.downloadFinished > 0)) {
          booted = true;
          break;
        }
        const pending = (await rpc('isUpdatePending', undefined, 5000)).result;
        if (pending) sawPending = true;
        if (sawPending && pending === false && state.downloadFinished === 0) {
          const st = await rpc('getUpdateStatus', undefined, 5000);
          throw new Error(`OTA aborted before download finished: ${JSON.stringify(st)}`);
        }
      } catch (err) {
        if (err.message.startsWith('OTA aborted')) throw err;
      }
    }
    if (!booted) {
      throw new Error(`timed out waiting ${timeoutSeconds}s for ${builtVersion}`);
    }

    const restoreResp = await rpc('setUpdateApiUrl', { url: origUrl }, 10_000);
    if (restoreResp.error) throw new Error(`failed to restore updateApiUrl: ${JSON.stringify(restoreResp.error)}`);
    urlChanged = false;

    const status = await fetchDeviceStatus(targetUrl, token, 15_000);
    return verifyDeviceAdmission(status, builtVersion);
  } finally {
    if (urlChanged && origUrl !== null) {
      const restoreDeadline = Date.now() + 30_000;
      while (Date.now() < restoreDeadline) {
        try {
          const r = await rpc('setUpdateApiUrl', { url: origUrl }, 5000);
          if (!r.error) break;
        } catch {
          await sleep(1000);
        }
      }
    }
    server.closeAllConnections();
    server.close();
  }
}

if (process.argv[1] && fs.realpathSync(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [bench, ...rest] = process.argv.slice(2);
  const opts = Object.fromEntries(rest.map(arg => {
    const [k, ...v] = arg.replace(/^--/, '').split('=');
    return [k, v.join('=') || true];
  }));
  const allowed = new Set(['op-ref', 'url', 'image', 'version', 'allow-bench', 'timeout']);
  if (!bench || bench.startsWith('--') || Object.keys(opts).some(k => !allowed.has(k))) {
    console.error('usage: ota_deploy.mjs <bench> [--op-ref=op://...] [--url=http://...] [--image=<path>] [--version=<ver>] [--allow-bench]');
    process.exit(2);
  }
  const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
  deployOta({
    root,
    bench,
    imagePath: typeof opts.image === 'string' ? opts.image : undefined,
    url: typeof opts.url === 'string' ? opts.url : undefined,
    opRef: typeof opts['op-ref'] === 'string' ? opts['op-ref'] : undefined,
    version: typeof opts.version === 'string' ? opts.version : undefined,
    allowBench: Boolean(opts['allow-bench']),
    timeoutSeconds: typeof opts.timeout === 'string' ? Number(opts.timeout) : 120,
  }).then(summary => {
    console.log(JSON.stringify(summary));
  }).catch(err => {
    console.error(`ota_deploy failed: ${err.message}`);
    process.exit(1);
  });
}

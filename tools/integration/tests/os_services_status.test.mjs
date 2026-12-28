import assert from 'node:assert/strict';
import { test } from 'node:test';
import { apiAccess } from '../lib/api.mjs';
import { connect, until } from '../lib/mini.mjs';
import { openSession, videoState } from '../lib/os_services.mjs';
import { senderHost } from '../lib/sender_host.mjs';

test('OS Services Service 7 reports read-only host status, enforces opt-in topProcs, and yields display fallback', { timeout: 180_000 }, async t => {
  const mini = await connect();
  let host = null;
  let session = null;
  let api = null;
  t.after(async () => {
    try {
      await mini.open().catch(() => undefined);
      await api?.restore().catch(() => undefined);
      await session?.restore().catch(() => undefined);
    } finally {
      await mini.close();
    }
  });

  if (mini.remoteHost) {
    host = await senderHost(mini);
    session = await openSession(mini, host);
  } else {
    await until(() => videoState(mini), s => s?.osServices?.connected === true, 15).catch(() => undefined);
  }

  const state = await videoState(mini);
  if (!state?.osServices?.status) {
    t.skip('OS Services sender does not advertise status (Service 7)');
    return;
  }

  api = await apiAccess(mini);
  const view = await api.token('view');
  const control = await api.token('control');
  await mini.leave();

  const def = await view.tool('host_status', {});
  assert.equal(def?.isError, undefined, def?.content?.[0]?.text);
  const defText = def.content[0].text;
  assert.ok(Buffer.byteLength(defText, 'utf8') <= 4096);
  assert.equal(defText.includes('\0'), false);
  const parsed = JSON.parse(defText);
  assert.ok(typeof parsed.hostname === 'string' && parsed.hostname.length > 0);
  assert.ok(typeof parsed.os === 'string' && parsed.os.length > 0);
  assert.ok(typeof parsed.arch === 'string' && parsed.arch.length > 0);
  assert.ok(typeof parsed.uptimeSec === 'number' && parsed.uptimeSec > 0);
  assert.ok(parsed.memUsedBytes > 0 && parsed.memUsedBytes <= parsed.memTotalBytes);
  assert.ok(Array.isArray(parsed.storage) && parsed.storage.length >= 1);
  assert.ok(Array.isArray(parsed.network) && parsed.network.length >= 1);
  assert.equal(parsed.topProcs, undefined);

  const top = await view.tool('host_status', { include_top_procs: true });
  assert.equal(top?.isError, undefined, top?.content?.[0]?.text);
  const topParsed = JSON.parse(top.content[0].text);
  assert.ok(Array.isArray(topParsed.topProcs) && topParsed.topProcs.length >= 1 && topParsed.topProcs.length <= 3);
  for (const proc of topParsed.topProcs) {
    assert.ok(typeof proc.name === 'string' && proc.name.length > 0);
    assert.equal(/[/\\\s]/.test(proc.name), false, proc.name);
  }

  for (const bad of ['true', 1]) {
    const rejected = await view.tool('host_status', { include_top_procs: bad });
    assert.equal(rejected?.isError, true);
  }

  const extCard = { layout: 'unraid_array_bay', activate: false, ttl_sec: 35, telemetry: { capacity: 73 } };
  let posted = await api.request('/api/display/card', control.secret, { method: 'POST', body: extCard });
  if (posted.status === 200 && posted.json?.deferred) {
    await new Promise(resolve => setTimeout(resolve, 5200));
    posted = await api.request('/api/display/card', control.secret, { method: 'POST', body: extCard });
  }
  assert.equal(posted.status, 200);
  const afterPush = await view.tool('host_status', {});
  assert.equal(afterPush?.isError, undefined);
  const cached = await api.request('/api/display/card', view.secret, { method: 'GET' });
  assert.equal(cached.status, 200);
  assert.equal(cached.json?.available, true);
  assert.notEqual(cached.json?.card?.layout, 'pulse');

  if (host) {
    await host.exec(host.commands.stopSender, { timeoutMs: 60_000 });
    await mini.open();
    await until(() => videoState(mini), s => !s?.osServices?.status, 20);
    await mini.leave();
    const down = await view.tool('host_status', {});
    assert.equal(down?.isError, true);
    await host.exec(host.commands.startSender, { timeoutMs: 60_000 });
    await mini.open();
    await until(() => videoState(mini), s => s?.osServices?.connected === true && s?.osServices?.status === true, 30);
    await mini.leave();
    const back = await view.tool('host_status', {});
    assert.equal(back?.isError, undefined);
  }
});

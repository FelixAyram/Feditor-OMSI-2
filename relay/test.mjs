// The relay with a pretend Feditor and a pretend AI, on this same PC: node relay/test.mjs (0 = all well)
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const PORT = 18787, base = `http://127.0.0.1:${PORT}`;
const child = spawn(process.execPath, [fileURLToPath(new URL('feditor-relay.mjs', import.meta.url))], { env: { PORT, WAIT_MS: 400, PATIENCE_MS: 1500, GONE_MS: 1500, PER_MINUTE: 40, PER_IP: 3, PASS: 'sesame' }, stdio: ['ignore', 'pipe', 'inherit'] });
let logged = '';
await new Promise((ok) => child.stdout.on('data', (b) => { logged += b, ok(); }));
let bad = 0, done = 0;
const is = (ok, what, got) => { ++done; if (!ok) ++bad, console.log('MAL:', what, got ?? ''); };
const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms));
const post = (path, body = '', headers = {}) => fetch(base + path, { method: 'POST', body, headers });
const open = async (hours = 1) => (await post('/feditor/open', JSON.stringify({ hours }), { Authorization: 'Bearer sesame' })).json();

// The pretend Feditor: answers initialize and tools/list; "slow" is never answered
const feditor = (key) => {
  const f = { on: true, seen: [], quiet: false };
  const auth = { Authorization: `Bearer ${key}` };
  f.ended = (async () => {
    while (f.on) {
      const r = await fetch(base + '/feditor/next', { headers: auth });
      if (r.status === 204) continue;
      if (r.status !== 200) return r.status;
      const q = await r.json(), m = JSON.parse(q.body);
      f.seen.push(q);
      if (m.method === 'slow') continue;
      if (m.id === undefined) { await post(`/feditor/answer?id=${q.id}`, '', { ...auth, 'X-Status': '202' }); continue; }
      const result = m.method === 'initialize' ? { protocolVersion: '2025-06-18', capabilities: { tools: {} }, serverInfo: { name: 'feditor', version: '0' } } : { tools: [{ name: 'get_status', inputSchema: { type: 'object' } }], said: 'ñandú 🚌' };
      await post(`/feditor/answer?id=${q.id}`, JSON.stringify({ jsonrpc: '2.0', id: m.id, result }), { ...auth, 'X-Status': '200' });
    }
  })();
  return f;
};
const rpc = (link, method, id = 1, headers = {}) => post(link, JSON.stringify({ jsonrpc: '2.0', id, method, params: {} }), { 'Content-Type': 'application/json', Accept: 'application/json, text/event-stream', 'MCP-Protocol-Version': '2025-06-18', ...headers });

try {
  is((await post('/feditor/open', '{}')).status === 401, 'without the password no link is opened');
  const a = await open(), f = feditor(a.key);
  is(/^\/s\/[0-9a-f]{64}\/mcp$/.test(a.link) && a.key.length === 64, 'an unguessable link', JSON.stringify(a));
  let r = await rpc(a.link, 'initialize');
  is(r.status === 200 && r.headers.get('content-type') === 'application/json' && (await r.json()).result.serverInfo.name === 'feditor', 'initialize', r.status);
  is(f.seen[0].version === '2025-06-18', 'the version header arrives');
  r = await post(a.link, '{"jsonrpc":"2.0","method":"notifications/initialized"}');
  is(r.status === 202 && (await r.text()) === '', 'a notification: 202 and nothing', r.status);
  is((await (await rpc(a.link, 'tools/list', 2)).json()).result.said === 'ñandú 🚌', 'the letters arrive whole');
  const many = await Promise.all([3, 4, 5].map(async (i) => (await (await rpc(a.link, 'tools/list', i)).json()).id));
  is(many.join() === '3,4,5', 'three at once, each with its own answer', many);
  is((await fetch(base + a.link)).status === 405, 'GET: no stream here');
  is((await fetch(base + '/.well-known/oauth-protected-resource' + a.link)).status === 404, 'no sign-in is announced');
  is((await rpc('/s/' + '0'.repeat(64) + '/mcp', 'initialize')).status === 404, 'another link');
  is((await fetch(base + '/feditor/next', { headers: { Authorization: 'Bearer ' + a.link.slice(3, 67) } })).status === 404, 'the link is not the key');
  is((await post(a.link, 'x'.repeat(300000)).catch(() => ({ status: 413 }))).status === 413, 'too big');
  const t = Date.now();
  is((await rpc(a.link, 'slow')).status === 504 && Date.now() - t < 2500, 'no answer: 504');
  const b = await open(), g = feditor(b.key);
  await rpc(b.link, 'initialize');
  is(f.seen.every((q) => !g.seen.some((p) => p.id === q.id)) && g.seen.length === 1, 'each link its own');
  const c = await open();
  is((await post('/feditor/open', '{}', { Authorization: 'Bearer sesame' })).status === 429, 'so many links for an address');
  let held = 0;
  for (let i = 0; i < 45; ++i) held += (await rpc(b.link, 'tools/list', i)).status === 429;
  is(held > 0 && held < 15, 'so many a minute', held);
  is((await post('/feditor/close', '', { Authorization: `Bearer ${a.key}` })).status === 204, 'cut');
  is((await rpc(a.link, 'initialize')).status === 404 && (await f.ended) === 404, 'cut: the link is dead at once, for both');
  await sleep(3200);
  is((await rpc(c.link, 'initialize')).status === 404, 'Feditor is gone: so is the link');
  is((await rpc(b.link, 'tools/list')).status === 200, 'the one that goes on is still there');
  const d = await open(0.0001); // (raised to the least: 3 minutes)
  is(d.hours === 0.05, 'the least time', d.hours);
  g.on = false;
  is(!logged.includes('/s/') && logged.split('\n').length <= 2, 'nothing in the log', logged);
} catch (e) {
  is(false, 'threw', e.stack);
}
child.kill();
console.log(bad ? `${bad} de ${done} mal` : `ok: ${done}`);
process.exit(bad ? 1 : 0);

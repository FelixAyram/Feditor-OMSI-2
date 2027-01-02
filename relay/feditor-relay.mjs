// The meeting point of Feditor and an AI on the internet. One file, nothing to install: node feditor-relay.mjs (Node 18 on).
//   The AI's side:    POST /s/<link>/mcp        an MCP message (Streamable HTTP, answers in plain JSON, no sign-in)
//   Feditor's side:   POST /feditor/open        {"hours":4} -> {"link":"/s/.../mcp","key":"..."}
//                     GET  /feditor/next        what an AI asks; it waits up to 25 s (204: nothing)
//                     POST /feditor/answer?id=  what Feditor says to it (X-Status: the HTTP status)
//                     POST /feditor/close
//   Feditor always calls out: nobody can reach the PC. Which tools may be used is decided in Feditor, never here. This only
//   carries messages: nothing goes to the disk or to the log, and of links and keys it only remembers the SHA-256.
//
//   PORT (8787)  HOST (127.0.0.1)  TLS_CERT, TLS_KEY (files)  BEHIND_PROXY=1 (the address is the last of X-Forwarded-For)
//   PASS (only the Feditors that bring it may open links)  MAX_LINKS (300)  PER_IP (4 links each)  MAX_HOURS (12)
import { createHash, randomBytes, timingSafeEqual } from 'node:crypto';
import { readFileSync } from 'node:fs';
import http from 'node:http';
import https from 'node:https';

const env = process.env, number = (name, or) => (Number(env[name]) > 0 ? Number(env[name]) : or);
const PORT = number('PORT', 8787), HOST = env.HOST || '127.0.0.1';
const MAX_LINKS = number('MAX_LINKS', 300), PER_IP = number('PER_IP', 4), MAX_HOURS = number('MAX_HOURS', 12);
const WAIT = number('WAIT_MS', 25000), PATIENCE = number('PATIENCE_MS', 95000), GONE = number('GONE_MS', 60000);
const PER_MINUTE = number('PER_MINUTE', 60);
const MOST_ASKED = 256 * 1024, MOST_ANSWERED = 4 * 1024 * 1024, AT_ONCE = 3;

const sha = (s) => createHash('sha256').update(s).digest('hex');
const same = (a, b) => timingSafeEqual(Buffer.from(sha(a)), Buffer.from(sha(b)));
const byLink = new Map(), byKey = new Map(); // SHA-256 -> link

// So many a minute, with all of them at once at the start
const bucket = (perMinute) => {
  let left = perMinute, at = Date.now();
  return () => {
    const now = Date.now();
    left = Math.min(perMinute, left + ((now - at) * perMinute) / 60000), at = now;
    return left >= 1 ? (left -= 1, true) : false;
  };
};
const openings = new Map(); // address -> {ok, at}
const mayOpen = (ip) => {
  if (!openings.has(ip)) openings.set(ip, { ok: bucket(10), at: 0 });
  const o = openings.get(ip);
  o.at = Date.now();
  return o.ok();
};

const say = (res, status, body = '', type = 'application/json') => {
  if (res.headersSent || res.destroyed) return;
  const h = { 'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff', 'Content-Length': Buffer.byteLength(body) };
  if (body) h['Content-Type'] = type;
  if (status === 429) h['Retry-After'] = '10';
  if (status === 413) h.Connection = 'close';
  res.writeHead(status, h).end(body);
};
const read = (req, most) => new Promise((done, fail) => {
  const parts = [];
  let n = 0;
  req.on('data', (b) => {
    if ((n += b.length) > most) return req.pause(), fail(Object.assign(new Error('too much'), { status: 413 }));
    parts.push(b);
  });
  req.on('end', () => done(Buffer.concat(parts).toString('utf8')));
  req.on('error', fail), req.on('aborted', () => fail(new Error('aborted')));
});
const address = (req) => (env.BEHIND_PROXY === '1' && String(req.headers['x-forwarded-for'] || '').split(',').pop().trim()) || req.socket.remoteAddress || '?';
const bearer = (req) => (/^Bearer (\S+)$/i.exec(req.headers.authorization || '') || [])[1] || '';
const short = (v) => String(v || '').slice(0, 200);

const shut = (l) => {
  byLink.delete(l.link), byKey.delete(l.key), l.shut = true;
  if (l.waiting) say(l.waiting, 404), l.waiting = null;
  for (const q of l.asked.values()) q.done(503);
};
const hand = (l) => { // what waits goes to Feditor, if it is listening
  while (l.waiting && l.queue.length) {
    const q = l.asked.get(l.queue.shift());
    if (!q) continue; // (the AI hung up)
    const res = l.waiting;
    l.waiting = null;
    say(res, 200, JSON.stringify(q.message));
  }
};

async function fromAi(req, res, token) {
  const l = byLink.get(sha(token));
  if (!l) return say(res, 404);
  if (req.method !== 'POST') return res.setHeader('Allow', 'POST'), say(res, 405);
  if (!l.ok()) return say(res, 429);
  const body = await read(req, MOST_ASKED);
  if (l.shut) return say(res, 404);
  if (l.asked.size >= AT_ONCE) return say(res, 429);
  const id = randomBytes(12).toString('hex');
  const q = { message: { id, body, version: short(req.headers['mcp-protocol-version']), method: short(req.headers['mcp-method']), name: short(req.headers['mcp-name']), agent: short(req.headers['user-agent']) } };
  const late = setTimeout(() => q.done(504), PATIENCE);
  q.done = (status, text = '') => {
    if (!l.asked.delete(id)) return;
    clearTimeout(late), say(res, status, text);
  };
  res.on('close', () => { if (l.asked.delete(id)) clearTimeout(late); });
  l.asked.set(id, q), l.queue.push(id), hand(l);
}

async function fromFeditor(req, res, url) {
  if (url.pathname === '/feditor/open') {
    if (req.method !== 'POST') return say(res, 405);
    const ip = address(req);
    if (!mayOpen(ip)) return say(res, 429);
    if (env.PASS && !same(bearer(req), env.PASS)) return say(res, 401);
    let asked = {};
    try { asked = JSON.parse((await read(req, 4096)) || '{}') || {}; } catch (e) { return say(res, e.status || 400); }
    if (byLink.size >= MAX_LINKS) return say(res, 503);
    if ([...byLink.values()].filter((l) => l.ip === ip).length >= PER_IP) return say(res, 429);
    const token = randomBytes(32).toString('hex'), key = randomBytes(32).toString('hex');
    const hours = Math.min(MAX_HOURS, Math.max(0.05, Number(asked.hours) || 4));
    const l = { link: sha(token), key: sha(key), ip, until: Date.now() + hours * 3600000, heard: Date.now(), ok: bucket(PER_MINUTE), asked: new Map(), queue: [], waiting: null, shut: false };
    byLink.set(l.link, l), byKey.set(l.key, l);
    return say(res, 200, JSON.stringify({ link: `/s/${token}/mcp`, key, hours }));
  }
  const l = byKey.get(sha(bearer(req)));
  if (!l) return say(res, 404);
  l.heard = Date.now();
  if (url.pathname === '/feditor/next' && req.method === 'GET') {
    if (l.waiting) say(l.waiting, 204); // (it called again: the one before is a dead line)
    l.waiting = res;
    const t = setTimeout(() => { if (l.waiting === res) l.waiting = null, l.heard = Date.now(), say(res, 204); }, WAIT);
    res.on('close', () => { clearTimeout(t); if (l.waiting === res) l.waiting = null; });
    return hand(l);
  }
  if (url.pathname === '/feditor/answer' && req.method === 'POST') {
    const q = l.asked.get(url.searchParams.get('id') || '');
    const text = await read(req, MOST_ANSWERED);
    const status = Number(req.headers['x-status']);
    if (!q) return say(res, 404);
    q.done([200, 202, 400, 404, 413, 429, 503].includes(status) ? status : 502, text);
    return say(res, 204);
  }
  if (url.pathname === '/feditor/close' && req.method === 'POST') return shut(l), say(res, 204);
  return say(res, 404);
}

const serve = async (req, res) => {
  try {
    const url = new URL(req.url, 'http://x');
    const ai = /^\/s\/([0-9a-f]{64})\/mcp\/?$/.exec(url.pathname);
    if (ai) return await fromAi(req, res, ai[1]);
    if (url.pathname.startsWith('/feditor/')) return await fromFeditor(req, res, url);
    if (url.pathname === '/') return say(res, 200, 'Feditor: meeting point for an AI. It keeps nothing. https://github.com/FelixAyram/Feditor-OMSI-2\n', 'text/plain; charset=utf-8');
    return say(res, 404); // (also /.well-known/...: that is how an AI knows there is no sign-in)
  } catch (e) {
    say(res, e.status || 400);
  }
};

setInterval(() => {
  const now = Date.now();
  for (const l of byLink.values()) if (now > l.until || (!l.waiting && now - l.heard > GONE)) shut(l);
  for (const [ip, o] of openings) if (now - o.at > 600000) openings.delete(ip);
}, Math.min(5000, GONE / 2)).unref();

const tls = env.TLS_CERT && env.TLS_KEY;
const server = tls ? https.createServer({ cert: readFileSync(env.TLS_CERT), key: readFileSync(env.TLS_KEY) }, serve) : http.createServer(serve);
server.headersTimeout = 15000, server.requestTimeout = 30000, server.maxConnections = 4 * MAX_LINKS + 100;
server.listen(PORT, HOST, () => {
  console.log(`feditor-relay: ${tls ? 'https' : 'http'}://${HOST}:${server.address().port}`);
  if (!tls && HOST !== '127.0.0.1') console.log('feditor-relay: without TLS of its own: put it behind something that has it (Caddy, the host itself).');
});

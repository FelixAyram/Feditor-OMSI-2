// Feditor's Workshop: the list of lines people share and of the buses to download. It keeps no maps: a shared line is its
// recipe (a few KB of text), and each one's Feditor makes the map from it. Buses are files of the project's own releases.
// Cloudflare Worker + D1 (see README.md). The editor's side is src/net/workshop.cpp.
const PAGE = 24, MAX_RECIPE = 200000, DAY = 86400000;
const BUS_URL = /^https:\/\/github\.com\/FelixAyram\/[\w.-]+\/releases\/download\/[\w.%()-]+\/[\w.%()-]+$/;

const json = (o, status = 200) => new Response(JSON.stringify(o), { status, headers: { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" } });
const no = (status, error) => json({ error }, status);
const hex = b => [...new Uint8Array(b)].map(x => x.toString(16).padStart(2, "0")).join("");
const hash = async s => hex(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s)));
// one line of text, without control or direction-changing characters
const clean = (s, n) => [...(typeof s === "string" ? s : "").toWellFormed().replace(/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2066-\u2069\ufeff]+/g, " ").trim()].slice(0, n).join("");
const num = (v, max) => Number.isFinite(v) && v >= 0 ? Math.min(v, max) : 0;

// Only what the generator writes of a line, never a path of somebody's disk (the editor checks it again when it gets it).
const WORDS = new Set(["feditor_recorrido", "origen", "opciones", "casas", "mapa", "bus", "trenes", "subtes", "gtfs", "gtfs_mas", "linea", "ed"]);
export function recipeProblem(t) {
  if (typeof t !== "string" || t.length > MAX_RECIPE || !t.startsWith("feditor_recorrido 1\n")) return "recipe";
  let lines = 0;
  for (const l of t.split("\n")) {
    if (!l) continue;
    if (/[\u0000-\u0008\u000b-\u001f]/.test(l) || l.includes("..") || /[A-Za-z]:[\\/]/.test(l) || l.includes("\\\\")) return "recipe";
    const w = l.split(" ", 1)[0];
    if (!WORDS.has(w)) return "recipe";
    if ((w === "gtfs" || w === "gtfs_mas") && !/^gtfs(_mas)? gtfs_\w+\.zip$/.test(l)) return "recipe";
    if (w === "linea") lines++;
  }
  return lines > 0 && lines <= 200 ? "" : "recipe";
}

const ROW = "i.id,i.kind,i.title,i.about,i.line,i.place,i.cc,i.km,i.tiles,i.stops,i.bytes,i.version,i.url,i.sha256,i.downloads,i.stars,i.votes,i.made,i.user,u.name AS author";
const show = r => ({
  id: r.id, kind: r.kind, title: r.title, about: r.about, line: r.line, place: r.place, cc: r.cc, km: r.km, tiles: r.tiles, stops: r.stops, bytes: r.bytes, version: r.version,
  url: r.url ?? "", sha256: r.sha256 ?? "", downloads: r.downloads, rating: r.votes ? Math.round(r.stars * 50 / r.votes) / 100 : 0, votes: r.votes, made: r.made, user: r.user ?? 0,
  author: r.author ?? "", mine: r.mine ?? 0, got: r.had ?? 0,
});

async function handle(req, env) {
  const db = env.DB, url = new URL(req.url), p = url.pathname.split("/").filter(Boolean), now = Date.now();
  if (p[0] !== "v1") return no(404, "not found");
  const one = (q, ...a) => db.prepare(q).bind(...a).first();
  const run = (q, ...a) => db.prepare(q).bind(...a).run();
  const bearer = (req.headers.get("authorization") ?? "").replace(/^Bearer /, "");
  const me = bearer ? await one("SELECT id,name,blocked FROM users WHERE token=?", await hash(bearer)) : null;
  let body = {};
  if (req.method === "POST") {
    const t = await req.text();
    if (t.length > MAX_RECIPE + 8000) return no(413, "too large");
    try { body = t ? JSON.parse(t) : {}; } catch { return no(400, "json"); }
    if (!body || typeof body !== "object") return no(400, "json");
  }

  if (req.method === "GET" && p[1] === "items" && p.length === 2) {
    const kind = url.searchParams.get("kind") === "bus" ? "bus" : "map", q = clean(url.searchParams.get("q"), 60), user = Number(url.searchParams.get("user")) || 0;
    const page = Math.max(0, Math.min(1000, Number(url.searchParams.get("page")) | 0));
    // (stars: a few votes weigh little, so that one 5 does not go before forty 4.8)
    const by = { stars: "(i.stars+18.0)/(i.votes+3.0) DESC, i.downloads DESC", new: "i.made DESC" }[url.searchParams.get("sort")] ?? "i.downloads DESC, i.votes DESC";
    const like = "%" + q.replace(/[\\%_]/g, "\\$&") + "%";
    const { results } = await db.prepare(`SELECT ${ROW}, g.half AS mine, g.item IS NOT NULL AS had FROM items i LEFT JOIN users u ON u.id=i.user LEFT JOIN got g ON g.item=i.id AND g.user=?
      WHERE i.kind=? AND i.hidden=0 AND (?=0 OR i.user=?) AND (i.title LIKE ? ESCAPE '\\' OR i.line LIKE ? ESCAPE '\\' OR i.place LIKE ? ESCAPE '\\' OR u.name LIKE ? ESCAPE '\\')
      ORDER BY ${by}, i.id DESC LIMIT ? OFFSET ?`).bind(me?.id ?? 0, kind, user, user, like, like, like, like, PAGE + 1, page * PAGE).all();
    return json({ items: results.slice(0, PAGE).map(show), more: results.length > PAGE ? 1 : 0 });
  }
  if (req.method === "GET" && p[1] === "items" && p[3] === "recipe") {
    const r = await one("SELECT recipe FROM items WHERE id=? AND kind='map' AND hidden=0", Number(p[2]) || 0);
    return r?.recipe ? new Response(r.recipe, { headers: { "content-type": "text/plain; charset=utf-8" } }) : no(404, "not found");
  }
  if (req.method === "GET" && p[1] === "users" && p.length === 3) {
    const id = p[2] === "me" ? me?.id ?? 0 : Number(p[2]) || 0;
    const r = await one("SELECT u.id,u.name,u.made,COUNT(i.id) AS items,COALESCE(SUM(i.downloads),0) AS downloads,COALESCE(SUM(i.stars),0) AS stars,COALESCE(SUM(i.votes),0) AS votes FROM users u LEFT JOIN items i ON i.user=u.id AND i.hidden=0 WHERE u.id=? GROUP BY u.id", id);
    return r ? json({ id: r.id, name: r.name ?? "", made: r.made, items: r.items, downloads: r.downloads, votes: r.votes, rating: r.votes ? Math.round(r.stars * 50 / r.votes) / 100 : 0 }) : no(404, "not found");
  }
  if (req.method !== "POST") return no(404, "not found");

  // the author of Feditor: buses, and what should not be there
  if (p[1] === "admin") {
    if (!env.ADMIN_TOKEN || await hash(bearer) !== await hash(env.ADMIN_TOKEN)) return no(403, "admin");
    if (p[2] === "bus") {
      const t = clean(body.title, 80);
      if (!t || !BUS_URL.test(body.url ?? "") || ![body.sha256, body.key].every(x => /^[0-9a-f]{64}$/.test(x ?? ""))) return no(400, "bus");
      const v = [clean(body.about, 600), num(body.bytes, 4e9), clean(body.version, 20), body.url, body.sha256, body.key];
      const was = await one("SELECT id FROM items WHERE kind='bus' AND title=?", t); // (a new version keeps its downloads and stars)
      if (was) return await run("UPDATE items SET about=?,bytes=?,version=?,url=?,sha256=?,key=?,hidden=0 WHERE id=?", ...v, was.id), json({ id: was.id });
      const r = await one("INSERT INTO items(kind,title,about,bytes,version,url,sha256,key,made) VALUES('bus',?,?,?,?,?,?,?,?) RETURNING id", t, ...v, now);
      return json({ id: r.id });
    }
    if (p[2] === "hide" || p[2] === "show") return await run("UPDATE items SET hidden=?,reports=0 WHERE id=?", p[2] === "hide" ? 1 : 0, Number(body.id) || 0), json({ ok: 1 });
    if (p[2] === "block") return await run("UPDATE users SET blocked=1 WHERE id=?", Number(body.user) || 0), await run("UPDATE items SET hidden=1 WHERE user=?", Number(body.user) || 0), json({ ok: 1 });
    if (p[2] === "reports") return json({ reports: (await db.prepare("SELECT r.item,i.title,i.user,i.hidden,r.why,r.made FROM reports r JOIN items i ON i.id=r.item ORDER BY r.made DESC LIMIT 200").all()).results });
    return no(404, "not found");
  }

  if (p[1] === "users" && p.length === 2) { // a key for this PC; no mail, no password
    const day = Math.floor(now / DAY), who = await hash(day + "|" + (env.ADMIN_TOKEN ?? "") + "|" + (req.headers.get("cf-connecting-ip") ?? "")); // (the address itself is not kept)
    const n = await one("INSERT INTO news(who,day,n) VALUES(?,?,1) ON CONFLICT(who,day) DO UPDATE SET n=n+1 RETURNING n", who, day);
    if (n.n === 1) await run("DELETE FROM news WHERE day<?", day);
    if (n.n > 10) return no(429, "wait");
    const token = hex(crypto.getRandomValues(new Uint8Array(32)));
    const r = await one("INSERT INTO users(token,made) VALUES(?,?) RETURNING id", await hash(token), now);
    return json({ id: r.id, token });
  }
  if (!me) return no(401, "user");
  if (me.blocked) return no(403, "blocked");

  if (p[1] === "users" && p[2] === "me" && p[3] === "name") {
    const name = clean(body.name, 24);
    if (name && !/^[\p{L}\p{N}][\p{L}\p{N} _.-]{1,22}[\p{L}\p{N}]$/u.test(name)) return no(400, "name");
    if (/feditor/i.test(name)) return no(409, "taken"); // (nobody passes for the program)
    try { await run("UPDATE users SET name=? WHERE id=?", name || null, me.id); } catch { return no(409, "taken"); }
    return json({ ok: 1, name });
  }
  if (p[1] !== "items") return no(404, "not found");

  if (p.length === 2) { // to share a line
    const title = clean(body.title, 80), bad = recipeProblem(body.recipe);
    if (!title || bad) return no(400, bad || "title");
    const h = await hash(body.recipe);
    if ((await one("SELECT COUNT(*) AS n FROM items WHERE user=? AND made>?", me.id, now - DAY)).n >= 10) return no(429, "wait");
    if (await one("SELECT id FROM items WHERE recipe_hash=? AND hidden=0", h)) return no(409, "there already");
    const r = await one("INSERT INTO items(kind,user,title,about,line,place,cc,km,tiles,stops,bytes,version,recipe,recipe_hash,made) VALUES('map',?,?,?,?,?,?,?,?,?,?,?,?,?,?) RETURNING id",
      me.id, title, clean(body.about, 600), clean(body.line, 60), clean(body.place, 80), clean(body.cc, 2), num(body.km, 5000), Math.floor(num(body.tiles, 100000)),
      Math.floor(num(body.stops, 100000)), Math.floor(num(body.bytes, 1e13)), clean(body.version, 20), body.recipe, h, now);
    return json({ id: r.id });
  }
  const it = await one("SELECT id,user FROM items WHERE id=? AND hidden=0", Number(p[2]) || 0);
  if (!it) return no(404, "not found");
  if (p[3] === "key") { // what opens a bus's file: asked for when it is installed, never in the list
    const r = await one("SELECT key FROM items WHERE id=? AND kind='bus'", it.id);
    return r?.key ? json({ key: r.key }) : no(404, "not found");
  }
  if (p[3] === "got") { // (each one counts once)
    const r = await run("INSERT OR IGNORE INTO got(item,user) VALUES(?,?)", it.id, me.id);
    if (r.meta.changes && it.user !== me.id) await run("UPDATE items SET downloads=downloads+1 WHERE id=?", it.id);
    return json({ ok: 1 });
  }
  if (p[3] === "stars") { // half: 1..10, half stars
    const half = body.half;
    if (!Number.isInteger(half) || half < 1 || half > 10) return no(400, "stars");
    if (it.user === me.id) return no(403, "yours");
    if (!await one("SELECT item FROM got WHERE item=? AND user=?", it.id, me.id)) return no(403, "download first");
    await db.batch([
      db.prepare("UPDATE got SET half=? WHERE item=? AND user=?").bind(half, it.id, me.id),
      db.prepare("UPDATE items SET stars=(SELECT COALESCE(SUM(half),0) FROM got WHERE item=?1 AND half IS NOT NULL), votes=(SELECT COUNT(half) FROM got WHERE item=?1) WHERE id=?1").bind(it.id),
    ]);
    const r = await one("SELECT stars,votes FROM items WHERE id=?", it.id);
    return json({ rating: Math.round(r.stars * 50 / r.votes) / 100, votes: r.votes });
  }
  if (p[3] === "report") { // (five people: out of sight until it is looked at)
    const r = await run("INSERT OR IGNORE INTO reports(item,user,why,made) VALUES(?,?,?,?)", it.id, me.id, clean(body.why, 300), now);
    if (r.meta.changes) await run("UPDATE items SET reports=reports+1, hidden=CASE WHEN kind='map' AND reports+1>=5 THEN 1 ELSE hidden END WHERE id=?", it.id);
    return json({ ok: 1 });
  }
  if (p[3] === "delete") {
    if (it.user !== me.id) return no(403, "not yours");
    for (const t of ["got", "reports"]) await run(`DELETE FROM ${t} WHERE item=?`, it.id);
    return await run("DELETE FROM items WHERE id=?", it.id), json({ ok: 1 });
  }
  return no(404, "not found");
}

export default {
  async fetch(req, env) {
    try { return await handle(req, env); } catch (e) { console.error(e); return no(500, "server"); }
  },
};

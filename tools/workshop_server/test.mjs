// node --test test.mjs   (the worker against a database in memory, no account needed)
// node test.mjs 8787     (the same, served on this PC: FEDITOR_TEST_WORKSHOP=http://127.0.0.1:8787)
import { DatabaseSync } from "node:sqlite";
import { readFileSync } from "node:fs";
import { createServer } from "node:http";
import assert from "node:assert/strict";
import test from "node:test";
import worker, { recipeProblem } from "./worker.js";

function open() {
  const db = new DatabaseSync(":memory:");
  db.exec(readFileSync(new URL("schema.sql", import.meta.url), "utf8"));
  const prepare = q => {
    const st = db.prepare(q), made = a => ({
      bind: (...b) => made(b), first: async () => st.get(...a) ?? null, all: async () => ({ results: st.all(...a) }),
      run: async () => ({ meta: { changes: Number(st.run(...a).changes) } }),
    });
    return made([]);
  };
  return { DB: { prepare, batch: async l => { for (const s of l) await s.run(); } }, ADMIN_TOKEN: "admin" };
}
const RECIPE = "feditor_recorrido 1\norigen -34.6 -58.4\nopciones 180 1 1 1 1 1 1 2048 0 1 0 1 0\nmapa 0 0 1 1000 1 15 5 23 0 1 0 1 0\ngtfs gtfs_mdb_1.zip\nlinea \t0 40 12.5 0 0 0 0\t65\tx\n";

if (process.argv[2]) {
  const env = open();
  createServer(async (q, s) => {
    const parts = []; for await (const c of q) parts.push(c);
    const r = await worker.fetch(new Request("http://x" + q.url, { method: q.method, headers: q.headers, body: q.method === "POST" ? Buffer.concat(parts) : undefined }), env);
    s.writeHead(r.status, Object.fromEntries(r.headers)).end(Buffer.from(await r.arrayBuffer()));
  }).listen(Number(process.argv[2]), "127.0.0.1", () => console.log("http://127.0.0.1:" + process.argv[2]));
} else {
  const world = () => {
    const env = open();
    const call = async (method, path, body, token, ip = "1.1.1.1") => {
      const r = await worker.fetch(new Request("http://x/v1/" + path, { method, headers: { ...(token && { authorization: "Bearer " + token }), "cf-connecting-ip": ip }, body: body && JSON.stringify(body) }), env);
      const t = await r.text(); let j = t; try { j = JSON.parse(t); } catch {}
      return { s: r.status, j };
    };
    return { call, user: async ip => (await call("POST", "users", {}, null, ip)).j.token };
  };
  test("share, download, rate", async () => {
    const { call, user } = world(), a = await user(), b = await user(), c = await user();
    assert.equal((await call("POST", "users/me/name", { name: "Anahí 65" }, a)).s, 200);
    assert.equal((await call("POST", "users/me/name", { name: "ANAHí 65" }, b)).s, 409);
    assert.equal((await call("POST", "users/me/name", { name: "Feditor oficial" }, b)).s, 409);
    const it = { title: "Línea 65\u202e\n", line: "65", place: "Buenos Aires", cc: "AR", km: 12.5, tiles: 80, stops: 40, bytes: 2.5e9, recipe: RECIPE };
    assert.equal((await call("POST", "items", it)).s, 401);
    const id = (await call("POST", "items", it, a)).j.id;
    assert.equal((await call("POST", "items", it, b)).s, 409);
    assert.equal((await call("POST", `items/${id}/stars`, { half: 9 }, b)).s, 403);
    for (const t of [a, b, b, c]) assert.equal((await call("POST", `items/${id}/got`, {}, t)).s, 200);
    for (const half of [0, 11, 2.5, "9"]) assert.equal((await call("POST", `items/${id}/stars`, { half }, b)).s, 400);
    assert.equal((await call("POST", `items/${id}/stars`, { half: 10 }, a)).s, 403);
    await call("POST", `items/${id}/stars`, { half: 2 }, b);
    await call("POST", `items/${id}/stars`, { half: 9 }, b); // (changes their mind)
    assert.deepEqual((await call("POST", `items/${id}/stars`, { half: 10 }, c)).j, { rating: 4.75, votes: 2 });
    const l = (await call("GET", "items?kind=map&q=anah", null, b)).j.items;
    assert.equal(l.length, 1);
    assert.deepEqual([l[0].title, l[0].author, l[0].downloads, l[0].rating, l[0].mine, l[0].got, l[0].bytes], ["Línea 65", "Anahí 65", 2, 4.75, 9, 1, 2.5e9]);
    assert.equal((await call("GET", "items?q=%25")).j.items.length, 0);
    assert.equal((await call("GET", `items/${id}/recipe`)).j, RECIPE);
    assert.equal((await call("GET", "users/me", null, a)).j.downloads, 2);
    assert.equal((await call("POST", `items/${id}/delete`, {}, b)).s, 403);
    assert.equal((await call("POST", `items/${id}/delete`, {}, a)).s, 200);
    assert.equal((await call("GET", "items")).j.items.length, 0);
  });
  test("recipes that are not", () => {
    assert.equal(recipeProblem(RECIPE), "");
    for (const more of ["bus C:\\Users\\x\n", "gtfs ../a.zip\n", "gtfs D:/a.zip\n", "splines x\n", "bus \\\\pc\\x\n"]) assert.equal(recipeProblem(RECIPE + more), "recipe");
    assert.equal(recipeProblem("feditor_recorrido 1\n"), "recipe");
  });
  test("buses, reports, limits", async () => {
    const { call, user } = world(), bus = { title: "King Long", url: "https://github.com/FelixAyram/Feditor-OMSI-2/releases/download/buses/a.bus.pack", sha256: "0".repeat(64), key: "a".repeat(64), bytes: 9 };
    assert.equal((await call("POST", "admin/bus", bus, "nope")).s, 403);
    assert.equal((await call("POST", "admin/bus", { ...bus, url: "https://evil.example/a" }, "admin")).s, 400);
    const id = (await call("POST", "admin/bus", bus, "admin")).j.id;
    assert.equal((await call("POST", "admin/bus", { ...bus, version: "2" }, "admin")).j.id, id);
    assert.equal((await call("GET", "items?kind=bus")).j.items[0].version, "2");
    assert.equal((await call("POST", "admin/bus", { ...bus, key: "" }, "admin")).s, 400);
    assert.ok(!JSON.stringify((await call("GET", "items?kind=bus")).j).includes(bus.key));
    assert.equal((await call("POST", `items/${id}/key`, {})).s, 401);
    const a = await user("2.2.2.2"), m = (await call("POST", "items", { title: "x", recipe: RECIPE }, a)).j.id;
    for (let i = 0; i < 5; ++i) assert.equal((await call("POST", `items/${m}/report`, { why: "x" }, await user("3.3.3.3"))).s, 200);
    assert.equal((await call("GET", "items")).j.items.length, 0);
    for (let i = 0; i < 9; ++i) await user("2.2.2.2");
    assert.equal((await call("POST", "users", {}, null, "2.2.2.2")).s, 429);
    for (let i = 0; i < 9; ++i) assert.equal((await call("POST", "items", { title: "x", recipe: RECIPE + "ed x" + i + "\n" }, a)).s, 200);
    assert.equal((await call("POST", "items", { title: "x", recipe: RECIPE + "ed y\n" }, a)).s, 429);
  });
}

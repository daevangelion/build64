// SPDX-License-Identifier: MIT
// Tests of the master Worker's logic (docs/specs/net-master.md 1) on the
// in-memory KV and a set clock: heartbeat, listing and expiry, spoofing,
// the rate and per-address limits, refused bodies.
//
//   bun tools/master/test.js        (or: deno run tools/master/test.js; node)
import { handle, ENTRY_TTL_S, RATE_S, PER_IP_MAX, BODY_MAX } from "./worker.js";
import { MemoryKV } from "./kv-memory.js";

let now = 1_700_000_000_000;
let checks = 0, failed = 0;
function check(what, ok, detail = "") {
  checks += 1;
  if (!ok) {
    failed += 1;
    console.log(`FAIL ${what} ${detail}`);
  }
}
function fresh(pageSize) {
  return { SERVERS: new MemoryKV(() => now, pageSize) };
}
function body(over = {}) {
  return { port: 27464, name: "Test server", map: "e1m1", mode: 1, players: 1, bots: 2, slots: 8,
           custom_map: false, protocol: 2, ...over };
}
async function hb(env, ip, b, headers = {}) {
  const text = typeof b === "string" ? b : JSON.stringify(b);
  const h = { "content-type": "application/json", ...headers };
  if (ip !== null) h["cf-connecting-ip"] = ip;
  const r = await handle(new Request("https://master.test/heartbeat", { method: "POST", headers: h, body: text }), env, now);
  return { status: r.status, json: await r.json() };
}
async function list(env, query = "") {
  const r = await handle(new Request(`https://master.test/list${query}`), env, now);
  return { status: r.status, json: await r.json() };
}
const S = 1000;

// heartbeat and listing
{
  const env = fresh();
  const r = await hb(env, "203.0.113.5", body());
  check("heartbeat accepted", r.status === 200 && r.json.ip === "203.0.113.5" && r.json.port === 27464, JSON.stringify(r));
  const l = await list(env);
  const s = l.json.servers;
  check("list has the entry", l.status === 200 && s.length === 1, JSON.stringify(l));
  check("entry fields", s[0].ip === "203.0.113.5" && s[0].port === 27464 && s[0].name === "Test server" &&
        s[0].map === "e1m1" && s[0].mode === 1 && s[0].players === 1 && s[0].bots === 2 && s[0].slots === 8 &&
        s[0].custom_map === false && s[0].protocol === 2 && s[0].age_s === 0, JSON.stringify(s[0]));
  check("entry has no internal time", !("t" in s[0]));
  now += 30 * S;
  const u = await hb(env, "203.0.113.5", body({ players: 3, map: "bb1" }));
  check("update accepted", u.status === 200);
  const l2 = (await list(env)).json.servers;
  check("update replaces the entry", l2.length === 1 && l2[0].players === 3 && l2[0].map === "bb1" && l2[0].age_s === 0,
        JSON.stringify(l2));
  const pc = await (async () => { now += RATE_S * S; return hb(env, "203.0.113.5", body({ custom_map: true, pc_only: true })); })();
  check("pc_only accepted", pc.status === 200 && (await list(env)).json.servers[0].pc_only === true);
  now += RATE_S * S;
  const id = await hb(env, "203.0.113.5", body({ id: "0123456789abcdef" }));
  check("id accepted and listed", id.status === 200 && (await list(env)).json.servers[0].id === "0123456789abcdef");
  for (const bad of ["0123456789ABCDEF", "123", "0000000000000000", 5]) {
    now += RATE_S * S;
    const r = await hb(env, "203.0.113.5", body({ id: bad }));
    check(`id ${JSON.stringify(bad)} refused`, r.status === 400 && r.json.error === "bad field id", JSON.stringify(r));
  }
}

// expiry
{
  const env = fresh();
  await hb(env, "198.51.100.7", body());
  now += (ENTRY_TTL_S - 1) * S;
  check("alive at 179 s", (await list(env)).json.servers.length === 1);
  now += 1 * S;
  check("expired at 180 s", (await list(env)).json.servers.length === 0);
  // a refreshed entry lives 180 s from its last heartbeat
  await hb(env, "198.51.100.7", body());
  now += 100 * S;
  await hb(env, "198.51.100.7", body());
  now += 179 * S;
  check("refresh extends the life", (await list(env)).json.servers.length === 1);
  now += 1 * S;
  check("refreshed entry expires 180 s after its last heartbeat", (await list(env)).json.servers.length === 0);
  // KV may keep an expired key a while: the entry's time decides
  const env2 = fresh();
  await hb(env2, "198.51.100.8", body());
  for (const v of env2.SERVERS.map.values()) v.expires = Infinity;
  now += ENTRY_TTL_S * S;
  check("a lingering expired key is not listed", (await list(env2)).json.servers.length === 0);
}

// spoofing: the address is the connection's
{
  const env = fresh();
  const a = await hb(env, "192.0.2.10", body({ ip: "8.8.8.8" }));
  check("a body naming an address is refused", a.status === 400, JSON.stringify(a));
  const b = await hb(env, "192.0.2.10", body({ address: "8.8.8.8:27464" }));
  check("a body naming an address (other key) is refused", b.status === 400);
  const c = await hb(env, "192.0.2.10", body(), { "x-forwarded-for": "8.8.8.8", "x-real-ip": "8.8.8.8" });
  const l = (await list(env)).json.servers;
  check("forwarding headers are ignored", c.status === 200 && l.length === 1 && l[0].ip === "192.0.2.10", JSON.stringify(l));
  const d = await hb(env, null, body());
  check("no connection address: refused", d.status === 400);
  const e = await hb(env, "2001:db8::1", body());
  check("IPv6: refused (the game is IPv4)", e.status === 400 && /IPv4/.test(e.json.error));
}

// the rate limit
{
  const env = fresh();
  check("first heartbeat", (await hb(env, "192.0.2.20", body())).status === 200);
  now += (RATE_S - 1) * S;
  const r = await hb(env, "192.0.2.20", body());
  check("a heartbeat within 20 s is refused", r.status === 429, JSON.stringify(r));
  const other = await hb(env, "192.0.2.20", body({ port: 27465 }));
  check("the rate is per address, not per port", other.status === 429);
  check("another address is not limited", (await hb(env, "192.0.2.21", body())).status === 200);
  now += 1 * S;
  check("at 20 s it is accepted", (await hb(env, "192.0.2.20", body())).status === 200);
  check("a refused heartbeat changed nothing", (await list(env)).json.servers.length === 2);
}

// at most 4 entries per address
{
  const env = fresh();
  for (let k = 0; k < PER_IP_MAX; ++k) {
    check(`entry ${k + 1} of ${PER_IP_MAX}`, (await hb(env, "192.0.2.30", body({ port: 27464 + k }))).status === 200);
    now += RATE_S * S;
  }
  const r = await hb(env, "192.0.2.30", body({ port: 27500 }));
  check("a fifth entry is refused", r.status === 429 && r.json.max === PER_IP_MAX, JSON.stringify(r));
  check("four listed", (await list(env)).json.servers.length === PER_IP_MAX);
  now += RATE_S * S;
  check("a listed one still refreshes", (await hb(env, "192.0.2.30", body({ port: 27464 }))).status === 200);
  // the first three expire (the fourth was refreshed RATE_S ago... the
  // refreshed one keeps its place): after their time a new one fits
  now += (ENTRY_TTL_S - RATE_S * 2) * S;
  const live = (await list(env)).json.servers.map((s) => s.port).sort();
  check("old entries expired", live.length < PER_IP_MAX, JSON.stringify(live));
  check("then a new port is accepted", (await hb(env, "192.0.2.30", body({ port: 27500 }))).status === 200);
}

// refused bodies
{
  const env = fresh();
  let ip = 10;
  const refuse = async (what, b, status = 400) => {
    const r = await hb(env, `192.0.2.${ip++}`, b);
    check(`refused: ${what}`, r.status === status, JSON.stringify(r));
  };
  await refuse("not JSON", "{port: 1");
  await refuse("an array", JSON.stringify([body()]));
  await refuse("null", "null");
  await refuse("a number", "5");
  for (const k of ["port", "name", "map", "mode", "players", "bots", "slots", "custom_map", "protocol"]) {
    const b = body();
    delete b[k];
    await refuse(`missing ${k}`, b);
  }
  await refuse("port 0", body({ port: 0 }));
  await refuse("port 65536", body({ port: 65536 }));
  await refuse("port as text", body({ port: "27464" }));
  await refuse("port fraction", body({ port: 27464.5 }));
  await refuse("name 33 characters", body({ name: "x".repeat(33) }));
  await refuse("empty name", body({ name: "" }));
  await refuse("name with a control character", body({ name: "a\nb" }));
  await refuse("name not ASCII", body({ name: "caf\u00e9" }));
  await refuse("map with a slash", body({ map: "../e1m1" }));
  await refuse("map 16 characters", body({ map: "a".repeat(16) }));
  await refuse("players above slots", body({ players: 9 }));
  await refuse("bots above slots", body({ bots: 9 }));
  await refuse("negative players", body({ players: -1 }));
  await refuse("custom_map as a number", body({ custom_map: 1 }));
  await refuse("pc_only as text", body({ pc_only: "yes" }));
  await refuse("protocol negative", body({ protocol: -2 }));
  await refuse("oversized body", JSON.stringify({ ...body(), pad: "x".repeat(BODY_MAX) }), 413);
  await refuse("oversized body, valid fields padded with spaces", JSON.stringify(body()) + " ".repeat(BODY_MAX), 413);
  check("refused bodies listed nothing", (await list(env)).json.servers.length === 0);
  check("refused bodies wrote nothing", env.SERVERS.writes === 0);
  const g = await handle(new Request("https://master.test/heartbeat"), env, now);
  check("GET /heartbeat: 405", g.status === 405);
  const p = await handle(new Request("https://master.test/list", { method: "POST", body: "{}" }), env, now);
  check("POST /list: 405", p.status === 405);
  const n = await handle(new Request("https://master.test/"), env, now);
  check("other paths: 404", n.status === 404);
  check("bad protocol query: 400", (await list(env, "?protocol=x")).status === 400);
}

// ?protocol=N and long lists (KV pages)
{
  const env = fresh(3);
  for (let k = 0; k < 10; ++k) {
    check(`server ${k}`, (await hb(env, `192.0.2.${100 + k}`, body({ protocol: k % 2 ? 3 : 2 }))).status === 200);
  }
  const all = (await list(env)).json.servers;
  check("every page listed", all.length === 10, String(all.length));
  const two = (await list(env, "?protocol=2")).json.servers;
  check("?protocol=2 lists only protocol 2", two.length === 5 && two.every((s) => s.protocol === 2));
  check("?protocol=9 lists none", (await list(env, "?protocol=9")).json.servers.length === 0);
}

console.log(`master-test: ${failed ? "FAIL" : "PASS"} ${checks - failed}/${checks} checks`);
if (failed) process.exit(1);

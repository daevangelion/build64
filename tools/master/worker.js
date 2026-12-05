// SPDX-License-Identifier: MIT
// The build64 master server (docs/specs/net-master.md 1): a Cloudflare
// Worker with one KV namespace bound as SERVERS. Servers started with
// `b64-server --public` POST /heartbeat; browsers GET /list.
//
// KV keys: s:<ip>:<port>, one listed server: an empty value, the entry and
// its last heartbeat's time `t` in the key's metadata (so GET /list is one
// KV list call), expiring ENTRY_TTL_S after that heartbeat. The rate limit
// and the per-address count read the address's keys (one list call), so a
// heartbeat costs one KV write.
//
// The listed address is always the connection's (CF-Connecting-IP, set by
// Cloudflare); a body naming an address is refused as an unknown field.

export const ENTRY_TTL_S = 180;      // an entry lives this long after its last heartbeat
export const RATE_S = 20;            // one heartbeat per address per this many seconds
export const PER_IP_MAX = 4;         // entries per address
export const BODY_MAX = 512;         // bytes of a heartbeat body

const FIELDS = {
  port: (v) => Number.isInteger(v) && v >= 1 && v <= 65535,
  name: (v) => typeof v === "string" && /^[\x20-\x7e]{1,32}$/.test(v),
  map: (v) => typeof v === "string" && /^[A-Za-z0-9_.-]{1,15}$/.test(v),
  mode: (v) => Number.isInteger(v) && v >= 0 && v <= 255,
  players: (v) => Number.isInteger(v) && v >= 0 && v <= 255,
  bots: (v) => Number.isInteger(v) && v >= 0 && v <= 255,
  slots: (v) => Number.isInteger(v) && v >= 1 && v <= 255,
  custom_map: (v) => typeof v === "boolean",
  protocol: (v) => Number.isInteger(v) && v >= 0 && v <= 65535,
};
const OPTIONAL = {
  pc_only: (v) => typeof v === "boolean",   // the custom map does not fit the N64 (net-custommaps.md)
  // the server's random id for its run (include/b64/net.h STATUS_REPLY): a browser that reaches one
  // server at two addresses lists it once
  id: (v) => typeof v === "string" && /^[0-9a-f]{16}$/.test(v) && v !== "0000000000000000",
};

function json(status, body) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { "content-type": "application/json", "cache-control": "no-store" },
  });
}

// The heartbeat's entry, or a reason it is refused.
export function validate(body) {
  if (body === null || typeof body !== "object" || Array.isArray(body)) return { error: "not an object" };
  for (const k of Object.keys(body)) if (!(k in FIELDS) && !(k in OPTIONAL)) return { error: `unknown field ${k}` };
  const entry = {};
  for (const [k, ok] of Object.entries(FIELDS)) {
    if (!(k in body)) return { error: `missing field ${k}` };
    if (!ok(body[k])) return { error: `bad field ${k}` };
    entry[k] = body[k];
  }
  for (const [k, ok] of Object.entries(OPTIONAL)) {
    if (!(k in body)) continue;
    if (!ok(body[k])) return { error: `bad field ${k}` };
    entry[k] = body[k];
  }
  if (entry.players > entry.slots || entry.bots > entry.slots) return { error: "counts above slots" };
  return { entry };
}

const IPV4 = /^(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(\.(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)){3}$/;

async function readBody(request) {
  const declared = Number(request.headers.get("content-length") || "0");
  if (declared > BODY_MAX) return null;
  const reader = request.body ? request.body.getReader() : null;
  const chunks = [];
  let total = 0;
  while (reader) {
    const { done, value } = await reader.read();
    if (done) break;
    total += value.byteLength;
    if (total > BODY_MAX) {
      await reader.cancel();
      return null;
    }
    chunks.push(value);
  }
  const all = new Uint8Array(total);
  let at = 0;
  for (const c of chunks) {
    all.set(c, at);
    at += c.byteLength;
  }
  return new TextDecoder().decode(all);
}

async function heartbeat(request, env, now) {
  const ip = request.headers.get("cf-connecting-ip") || "";
  // The game is IPv4 (b64-server binds AF_INET; the N64 list entry holds an
  // IPv4 address): a heartbeat over IPv6 cannot name a joinable address.
  if (!IPV4.test(ip)) return json(400, { error: "IPv4 only" });
  const text = await readBody(request);
  if (text === null) return json(413, { error: "body too large" });
  let body;
  try {
    body = JSON.parse(text);
  } catch {
    return json(400, { error: "not JSON" });
  }
  const { entry, error } = validate(body);
  if (error) return json(400, { error });
  const key = `s:${ip}:${entry.port}`;
  const mine = await env.SERVERS.list({ prefix: `s:${ip}:` });
  const live = mine.keys.filter((k) => k.metadata && now - k.metadata.t < ENTRY_TTL_S * 1000);
  if (live.some((k) => now - k.metadata.t < RATE_S * 1000)) return json(429, { error: "too often", retry_s: RATE_S });
  if (!live.some((k) => k.name === key) && live.length >= PER_IP_MAX)
    return json(429, { error: "too many servers on this address", max: PER_IP_MAX });
  await env.SERVERS.put(key, "", { expirationTtl: ENTRY_TTL_S, metadata: { ...entry, ip, t: now } });
  return json(200, { ok: true, ip, port: entry.port, ttl_s: ENTRY_TTL_S });
}

async function list(url, env, now) {
  const want = url.searchParams.get("protocol");
  if (want !== null && !/^\d{1,5}$/.test(want)) return json(400, { error: "bad protocol" });
  const servers = [];
  let cursor;
  do {
    const page = await env.SERVERS.list({ prefix: "s:", cursor });
    for (const k of page.keys) {
      const m = k.metadata;
      if (!m || now - m.t >= ENTRY_TTL_S * 1000) continue;   // KV expiry is lazy: the time decides
      if (want !== null && m.protocol !== Number(want)) continue;
      const { t, ...entry } = m;
      servers.push({ ...entry, age_s: Math.floor((now - t) / 1000) });
    }
    cursor = page.list_complete ? undefined : page.cursor;
  } while (cursor);
  return json(200, { servers });
}

// The Worker's logic with the clock as an argument (tests, tools/master/local.mjs).
export async function handle(request, env, now) {
  const url = new URL(request.url);
  if (url.pathname === "/heartbeat") {
    if (request.method !== "POST") return json(405, { error: "POST only" });
    return heartbeat(request, env, now);
  }
  if (url.pathname === "/list") {
    if (request.method !== "GET") return json(405, { error: "GET only" });
    return list(url, env, now);
  }
  return json(404, { error: "not found" });
}

export default {
  fetch(request, env) {
    return handle(request, env, Date.now());
  },
};

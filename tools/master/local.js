// SPDX-License-Identifier: MIT
// The master Worker's logic (tools/master/worker.js) as a local HTTP server
// on the in-memory KV, for host tests and LAN parties: the listed address is
// the TCP peer's, as CF-Connecting-IP is on Cloudflare (a client's own
// CF-Connecting-IP header is dropped).
//
//   bun tools/master/local.js [--port 8787] [--host 127.0.0.1]
//
// One line per request on stdout: method, path, peer, status.
import http from "node:http";
import { handle } from "./worker.js";
import { MemoryKV } from "./kv-memory.js";

const args = process.argv.slice(2);
function opt(name, fallback) {
  const i = args.indexOf(name);
  return i >= 0 && i + 1 < args.length ? args[i + 1] : fallback;
}
const port = Number(opt("--port", "8787"));
const host = opt("--host", "127.0.0.1");
const env = { SERVERS: new MemoryKV() };

const server = http.createServer(async (req, res) => {
  const chunks = [];
  for await (const c of req) chunks.push(c);
  const peer = (req.socket.remoteAddress || "").replace(/^::ffff:/, "");
  const headers = new Headers();
  for (const [k, v] of Object.entries(req.headers)) if (k !== "cf-connecting-ip") headers.set(k, String(v));
  headers.set("cf-connecting-ip", peer);
  const body = chunks.length && req.method !== "GET" && req.method !== "HEAD" ? Buffer.concat(chunks) : undefined;
  const r = await handle(new Request(`http://${host}:${port}${req.url}`, { method: req.method, headers, body }), env, Date.now());
  const text = await r.text();
  res.writeHead(r.status, Object.fromEntries(r.headers));
  res.end(text);
  console.log(`master: ${req.method} ${req.url} ${peer} ${r.status}${r.status === 200 ? "" : " " + text}`);
});
server.listen(port, host, () => console.log(`master: listening on http://${host}:${port}`));
for (const s of ["SIGINT", "SIGTERM"]) process.on(s, () => process.exit(0));

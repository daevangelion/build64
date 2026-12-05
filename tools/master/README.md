# build64 master server

The server list's master (`docs/specs/net-master.md` 1): a Cloudflare Worker
with one KV namespace. MIT, as the rest of the engine.

| File | |
|---|---|
| `worker.js` | the Worker (`POST /heartbeat`, `GET /list[?protocol=N]`) |
| `kv-memory.js` | in-memory stand-in for the KV calls the Worker makes |
| `test.js` | the Worker's tests: `bun tools/master/test.js` (or `deno run`) |
| `local.js` | the Worker's logic as a local HTTP server: `bun tools/master/local.js --port 8787 --host 0.0.0.0` |
| `wrangler.toml` | the deployment's settings |

## API

- `POST /heartbeat`, JSON body of at most 512 bytes: `port`, `name` (1-32
  printable ASCII characters), `map` (1-15 of `A-Za-z0-9_.-`), `mode`,
  `players`, `bots`, `slots`, `custom_map`, `protocol`, and optionally
  `pc_only` and `id` (16 lowercase hex digits, not all zero: the server's
  random id for its run, also in its STATUS_REPLY, so a browser lists a
  server it reaches at two addresses once). Any other field is refused. The listed address is the
  connection's (`CF-Connecting-IP`), IPv4 only. Answers 200 `{ok, ip, port,
  ttl_s}`, 400 (bad body, IPv6), 413 (too large) or 429 (more than one
  heartbeat per address in 20 s, or a fifth server on one address).
- `GET /list`: `{"servers": [{ip, port, name, map, mode, players, bots,
  slots, custom_map, protocol, age_s, ...}]}`, the entries heard from in the
  last 180 s. `?protocol=N` keeps only that protocol's; the build64 clients
  ask for every entry, so they can show another protocol's servers greyed.

## Deploying (the user's account)

Needs a Cloudflare account and `wrangler` (`npm i -g wrangler`).

1. `cd tools/master && wrangler login`
2. `wrangler kv namespace create SERVERS`; put the printed `id` in
   `wrangler.toml`.
3. `wrangler deploy`. The Worker answers on
   `https://b64-master.<account>.workers.dev`, or add a route or custom
   domain for your own hostname in the Cloudflare dashboard.
4. Check: `curl https://HOST/list` prints `{"servers":[]}`.
5. Make it the default: build with `make B64_MASTER_URL=https://HOST ...`
   (the server, the PC client) and set `DEFAULT_MASTER` in
   `tools/net/bridge.py`. Until then the default is empty: servers are
   listed only with `--master URL`, and browsers without one show LAN
   servers only.

KV costs: each accepted heartbeat is one KV list and one write, each
`/list` one list per 1,000 entries. A public server heartbeats once a
minute: 1,440 writes a day, above the free plan's 1,000 writes and 1,000
lists a day, so the free plan lists one server for about 16 hours a day.
Workers Paid (1 million writes and lists a month included) lists about 20
servers around the clock.

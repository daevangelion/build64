# Server list: master server, LAN discovery, server browsers

Scope: finding online servers (D26), designed with and approved by the user
on 2026-12-04. Written by Main as requirements for the clean side. No game
code is involved.

## 1. Master (Cloudflare Worker + KV)

- Source in `tools/master/` (MIT), with a deploy note. The user creates the
  Worker and its hostname. The default master URL is a build-time setting,
  empty until the user gives the hostname. Every tool takes `--master URL`.
- `POST /heartbeat` (JSON):

  | Field | Meaning |
  |---|---|
  | `port` | game port |
  | `name` | at most 32 characters |
  | `map` | map name |
  | `mode` | game mode |
  | `players`, `bots`, `slots` | counts |
  | `custom_map` | flag |
  | `protocol` | protocol version |
  | `id` | optional: the server's random per-run id, 16 lowercase hex digits, not all zero |

  The listed address is the request's client IP as Cloudflare reports it,
  plus `port`. A heartbeat cannot name another address.
- **Limits:**
  - at most 4 entries per IP;
  - heartbeats from one IP at most every 20 s;
  - an entry expires 180 s after its last heartbeat;
  - bad or oversized bodies are refused.
- `GET /list?protocol=N`: the live entries as JSON.
- Tests: heartbeat, listing and expiry, spoofing (the address comes from the
  connection), the rate and per-IP limits, and refusing bad bodies.

## 2. Server

- **New options:**
  - `b64-server --name NAME [--public] [--master URL | --no-master]`.
  - It sends heartbeats only with `--public`, every 60 s and on every map or
    player change (within the rate limit).
- **Status on the game port.** It answers a status query: the same fields as
  the heartbeat, with no join. It answers LAN broadcast queries, and the
  reply carries the server's port.
  A status query of `B64_NET_STATUS_QUERY_BYTES` (78) bytes gets a reply that
  ends with the server id (big-endian 64-bit, random per run, never 0); an
  older 70-byte query gets the older reply. Browsers merge rows with the same
  id into one, keeping the lowest ping (one server reached at several
  addresses, e.g. localhost and LAN).
- **Port mapping.** With `--public` it tries UPnP-IGD, then NAT-PMP or PCP, to
  map its UDP port, and logs the result. Failure is not fatal.

## 3. Clients

- **The list** is master results merged with LAN broadcast replies, one entry
  per address. Each entry gets one status query (ping, live fields):
  - an entry with no answer within 2 s shows as unreachable;
  - an entry with another `protocol` is shown greyed and cannot be joined.
- **PC client:** a SERVER BROWSER menu (refresh, sorted by ping), and
  `--connect` as today.
- **N64:**
  - JOIN SERVER opens a SERVER BROWSER that the bridge feeds over the link.
    New link messages: list request, list entry, list end, and connect to an
    address.
  - The bridge does the master, LAN and status work, and the N64 never
    touches the network.
  - The screen shows name, map, players/slots and ping. Picking an entry makes
    the bridge connect there; then the join proceeds as today.
  - The bridge's `--server` becomes optional. When given, it is the first
    entry.
  - The list is held in the `net` unit's memory: at most 32 entries,
    2 KiB.

## 4. Acceptance

1. **Worker tests** pass.
2. **Host test** with a local master (the Worker's logic run locally, or a
   stand-in obeying section 1) and three servers: one public, one LAN-only,
   and one with another protocol, plus one dead entry.
   - The PC client and the host thin client through the bridge list exactly
     the reachable servers, with pings.
   - The wrong-protocol server is greyed, and the dead entry is unreachable.
   - A join from the list reaches PLAYING with 0 hash mismatches.
3. **ares:** the N64 browser lists the host servers through the bridge and
   joins one.
4. **Hardware:** browse and join on the user's M64.
5. **No change** to the existing online suite results.

## 5. Delivery

After drop packs (order in `docs/specs/blood-bots.md` 9). One clean agent
does sections 1-3. The Worker deployment waits for the user's hostname; the
tests run without it.

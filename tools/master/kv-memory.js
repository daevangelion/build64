// SPDX-License-Identifier: MIT
// An in-memory stand-in for the Cloudflare KV calls tools/master/worker.js
// makes (get, put with expirationTtl and metadata, list by prefix with
// cursors), on a clock the caller sets: the Worker's tests and the local
// master (tools/master/local.mjs). Expired keys vanish at the next call,
// as KV's lazily expired keys may linger: the Worker also checks the time
// in each entry.
export class MemoryKV {
  constructor(clock = () => Date.now(), pageSize = 1000) {
    this.clock = clock;
    this.pageSize = pageSize;
    this.map = new Map();   // name -> { value, metadata, expires (ms or Infinity) }
    this.writes = 0;
  }

  sweep() {
    const now = this.clock();
    for (const [k, v] of this.map) if (v.expires <= now) this.map.delete(k);
  }

  async get(name) {
    this.sweep();
    const v = this.map.get(name);
    return v ? v.value : null;
  }

  async put(name, value, options = {}) {
    if (options.expirationTtl !== undefined && options.expirationTtl < 60)
      throw new Error("KV: expirationTtl below 60 s");
    if (options.metadata !== undefined && JSON.stringify(options.metadata).length > 1024)
      throw new Error("KV: metadata above 1024 bytes");
    this.writes += 1;
    const expires = options.expirationTtl ? this.clock() + options.expirationTtl * 1000 : Infinity;
    this.map.set(name, { value: String(value), metadata: options.metadata ?? null, expires });
  }

  async delete(name) {
    this.map.delete(name);
  }

  async list({ prefix = "", cursor } = {}) {
    this.sweep();
    const names = [...this.map.keys()].filter((k) => k.startsWith(prefix)).sort();
    const start = cursor ? Number(cursor) : 0;
    const page = names.slice(start, start + this.pageSize);
    const done = start + page.length >= names.length;
    return {
      keys: page.map((name) => {
        const v = this.map.get(name);
        return { name, metadata: v.metadata, ...(v.expires !== Infinity ? { expiration: Math.floor(v.expires / 1000) } : {}) };
      }),
      list_complete: done,
      ...(done ? {} : { cursor: String(start + page.length) }),
    };
  }
}

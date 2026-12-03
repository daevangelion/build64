#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Helpers for audit-agent.sh when the events view cannot serve an event.

    pagefix.py last PAGE...            print the highest seq in the pages (0 if none)
    pagefix.py entry ENTRY.json SEQ OUT  wrap one raw entry as a one-event page
    pagefix.py cursor TEMPLATE SEQ     print TEMPLATE's cursor moved to after SEQ

An event the events view cannot return is read through the entry view
(`sessions://<node>/<uuid>/entries/seq%3A<n>`), which serves the raw entry;
an entry neither view serves stays unreadable and the audit is not a pass.
"""
import base64
import json
import sys


def last(pages):
    seqs = [0]
    for p in pages:
        seqs += [e.get("seq", 0) for e in json.load(open(p, encoding="utf-8")).get("events", [])]
    return max(seqs)


def entry(path, seq, out):
    d = json.load(open(path, encoding="utf-8"))
    raw = d.get("raw", d)
    kind = "message" if isinstance(raw, dict) and isinstance(raw.get("message"), dict) else str(raw.get("type", "other"))
    json.dump({"events": [{"seq": seq, "kind": kind, "raw": raw}], "next": "entry"}, open(out, "w", encoding="utf-8"))


def cursor(template, seq):
    d = json.loads(base64.urlsafe_b64decode(template + "=" * (-len(template) % 4)))
    d["a"] = {"seq": seq}
    return base64.urlsafe_b64encode(json.dumps(d, separators=(",", ":")).encode()).decode().rstrip("=")


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "last":
        print(last(sys.argv[2:]))
    elif cmd == "entry":
        entry(sys.argv[2], int(sys.argv[3]), sys.argv[4])
    elif cmd == "cursor":
        print(cursor(sys.argv[2], int(sys.argv[3])))
    else:
        sys.exit("usage: pagefix.py last|entry|cursor ...")

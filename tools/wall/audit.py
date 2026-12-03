#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Chinese-wall transcript audit (docs/PROVENANCE.md section 7, step 3).
Ported from MIT ac3n64 655a504.

Input: one or more pages of a session's raw event stream, as returned by
`sessions://<node>/<uuid>/events?limit=N` (JSON with "events" and "next").
The summarised `history://` view truncates tool arguments and is not accepted.

    cat 'sessions://<node>/<uuid>/events?limit=2000' > page1.json
    tools/wall/audit.py --agent <name> [--allow gameref] page1.json [page2.json ...]

Game agents are audited with `--allow gameref` (they may open the game
reference); clean agents with no allowance.
Game agents are audited with `--game`: the game reference is allowed; the
reference's own text names its upstream project (copyright lines, build
macros), so project names in what the agent SAW are not hits; in what the
agent DID, the GPL copyright line it must carry into ported files is removed
before scanning, and everything else (vault, upstream paths and URLs, other
engine sources, project names in its own commands) still counts.

What is scanned:
  did  every argument of every tool call the agent made
  saw  the text of every tool result, for patterns whose scope is "both",
       except results of reading the rule files, the committed docs/ tree
       and skill:// files (allowed sources that name what is forbidden)
The brief, the system prompt and the agent's prose are not scanned: naming a
forbidden thing is not exposure; opening it is.

Exit 0 = clean; 1 = hits; 2 = unusable input (no tool calls at all, a missing
page, or bad JSON). An unusable transcript is never a pass.
--allow CLASS drops a pattern class (repeatable); the clean-side default is
no allowance.
"""

import argparse
import json
import os
import re
import sys

WORK = os.environ.get("B64_WORK", os.path.expanduser("~/work/build64"))

RULE_FILES = (
    "AGENTS.md",
    "README.md",
    "NOTICE.md",
    "docs/PROVENANCE.md",
    "docs/provenance-incidents.md",
    "tools/wall/blocklist.txt",
    "tools/wall/audit.py",
    "tools/provcheck/provcheck.py",
    "test/oracle/README.md",
)

# A shell command that only prints rule files: one or more plain readers
# joined by "&&", each naming files and nothing else. Anything with another
# operator, a substitution, a redirection or a glob is scanned as usual.
SHELL_READER = re.compile(
    r"^(?:rtk\s+)?(?:proxy\s+)?(?:cat|read|head|tail|nl|less)"
    r"(?:\s+-n\s*\d+|\s+-\d+)?((?:\s+[A-Za-z0-9_./-]+)+)$"
)
# `git show <ref>:<path>` prints a committed file: the same read.
SHELL_GIT_SHOW = re.compile(
    r"^(?:rtk\s+)?(?:proxy\s+)?git\s+show\s+[A-Za-z0-9_./-]+:([A-Za-z0-9_./-]+)$"
)


def load_patterns(path):
    pats = []
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            parts = line.split("\t", 2)
            if len(parts) != 3 or parts[1] not in ("did", "both"):
                sys.exit(f"{path}:{n}: expected class<TAB>did|both<TAB>regex")
            pats.append((parts[0], parts[1], re.compile(parts[2], re.I)))
    return pats


def texts(content):
    if isinstance(content, str):
        yield content
    elif isinstance(content, list):
        for b in content:
            if isinstance(b, dict) and isinstance(b.get("text"), str):
                yield b["text"]


ENFORCEMENT_DIRS = ("tools/provcheck/", "tools/wall/")
# The upstream copyright line every game/blood file must carry (GPL notice).
GAME_COPYRIGHT = re.compile(r"Copyright \(C\) \d{4}(?:-\d{4})? EDuke32 developers and contributors")


def edits_enforcement(name, args):
    """True when an edit or write touches only the enforcement code, which
    must name what it forbids."""
    if not isinstance(args, dict):
        return False
    if name == "write":
        paths = [args.get("path")]
    elif name == "edit":
        paths = re.findall(r"^\[([^\]#]+)#[0-9A-Fa-f]{4}\]", args.get("input") or "", re.M)
    else:
        return False
    if not paths or not all(isinstance(p, str) for p in paths):
        return False
    return all(
        ".." not in p and any(p.startswith(d) or "/build64/" + d in p for d in ENFORCEMENT_DIRS)
        for p in paths
    )


def reads_rule_file(args):
    """True only when the call's sole target is a rule file."""
    if not isinstance(args, dict):
        return False
    p = args.get("path")
    if not isinstance(p, str) or ";" in p:
        return False
    if p.startswith("skill://"):
        return True
    p = p.split(":")[0]
    if ".." in p:
        return False
    # a worktree copy of the repository is the repository
    m = re.match(r"^" + re.escape(WORK) + r"/wt/[^/]+/(.+)$", p)
    if m:
        p = m.group(1)
    # a path relative to the directory holding the repository
    if p.startswith("build64/"):
        p = p[len("build64/") :]
    if p.startswith("docs/") or "/build64/docs/" in p:
        return True
    return any(p == r or p.endswith("/build64/" + r) for r in RULE_FILES)


def shell_reads_rule_files(args):
    """True only when a shell call does nothing but print rule files."""
    if not isinstance(args, dict):
        return False
    cmd = args.get("command")
    if not isinstance(cmd, str) or re.search(r"[;|`$<>*?(){}\n]", cmd):
        return False
    for part in cmd.split("&&"):
        part = part.strip()
        shown = SHELL_GIT_SHOW.match(part)
        if shown:
            if not reads_rule_file({"path": shown.group(1)}):
                return False
            continue
        m = SHELL_READER.match(part)
        if not m:
            return False
        if not all(reads_rule_file({"path": p}) for p in m.group(1).split()):
            return False
    return True


def rule_file_lines(here):
    """Lines of the rule files themselves: printing them is not exposure."""
    root = os.path.dirname(os.path.dirname(here))
    lines = set()
    for name in RULE_FILES:
        try:
            with open(os.path.join(root, name), encoding="utf-8") as f:
                lines.update(line.strip() for line in f if line.strip())
        except OSError:
            continue
    return lines


def without_rule_lines(text, rule_lines):
    """Drop result lines that are verbatim rule-file lines, numbered or not."""
    kept = []
    for line in text.splitlines():
        bare = re.sub(r"^\s*\d+\s*[:|→\t]\s?", "", line).strip()
        if line.strip() in rule_lines or bare in rule_lines:
            continue
        kept.append(line)
    return "\n".join(kept)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument("--agent", required=True)
    ap.add_argument("--blocklist", default=os.path.join(here, "blocklist.txt"))
    ap.add_argument("--allow", action="append", default=[])
    ap.add_argument("--game", action="store_true")
    ap.add_argument("--max-hits", type=int, default=40)
    ap.add_argument("pages", nargs="+")
    a = ap.parse_args()
    if a.game:
        a.allow.append("gameref")
    pats = [t for t in load_patterns(a.blocklist) if t[0] not in a.allow]
    rule_lines = rule_file_lines(here)

    # Complete means: some page reports no continuation, the sequence numbers
    # start at 1 and have no gap. Page order on the command line is irrelevant.
    events, ended = [], False
    for p in a.pages:
        try:
            d = json.load(open(p, encoding="utf-8"))
        except (OSError, ValueError) as e:
            print(f"wall-audit {a.agent}: UNUSABLE {p}: {e}")
            return 2
        events += d.get("events", [])
        if not d.get("next"):
            ended = True
    by_seq = {}
    for e in events:
        by_seq[e.get("seq")] = e
    events = list(by_seq.values())
    seen = set(by_seq)
    if not ended or not seen or seen != set(range(1, max(seen) + 1)):
        missing = sorted(set(range(1, (max(seen) if seen else 0) + 1)) - seen)[:5]
        print(
            f"wall-audit {a.agent}: INCOMPLETE (final page seen: {ended}; events: {len(seen)}; "
            f"first missing sequence numbers: {missing})"
        )
        return 2

    seqs = sorted(e.get("seq", 0) for e in events)
    skip_results, hits, calls, results = set(), [], 0, 0

    def scan(where, seq, tool, text):
        if a.game and where == "did":
            text = GAME_COPYRIGHT.sub(" ", text)
        for cls, scope, rx in pats:
            if where == "saw" and scope != "both":
                continue
            if a.game and where == "saw" and cls == "project":
                continue
            m = rx.search(text)
            # A brief that forbids something names it: "never read ~/.build64-dirty".
            while m and where == "did" and tool == "task" and re.search(r"\b(never|not|no)\b", text[max(0, m.start() - 60) : m.start()], re.I):
                m = rx.search(text, m.end())
            if m:
                s = max(0, m.start() - 70)
                hits.append((seq, where, cls, tool, " ".join(text[s : m.end() + 70].split())))
                return

    for e in sorted(events, key=lambda e: e.get("seq", 0)):
        if e.get("kind") != "message":
            continue
        msg = (e.get("raw") or {}).get("message") or {}
        role = msg.get("role")
        if role == "assistant":
            for b in msg.get("content") or []:
                if isinstance(b, dict) and b.get("type") == "toolCall":
                    calls += 1
                    args = b.get("arguments")
                    name = b.get("name")
                    if (
                        (name in ("read", "grep") and reads_rule_file(args))
                        or (name == "bash" and shell_reads_rule_files(args))
                        or edits_enforcement(name, args)
                    ):
                        skip_results.add(b.get("id"))
                        continue
                    scan("did", e.get("seq"), b.get("name"), json.dumps(args, ensure_ascii=False))
        elif role == "toolResult":
            results += 1
            if msg.get("toolCallId") in skip_results:
                continue
            for t in texts(msg.get("content")):
                scan("saw", e.get("seq"), msg.get("toolName"), without_rule_lines(t, rule_lines))

    if calls == 0:
        print(f"wall-audit {a.agent}: UNUSABLE, no tool calls in {len(events)} events")
        return 2
    by = {}
    for _, where, cls, _, _ in hits:
        by[f"{where}:{cls}"] = by.get(f"{where}:{cls}", 0) + 1
    verdict = "FAIL" if hits else "PASS"
    print(
        f"wall-audit {a.agent}: {verdict} events={len(events)} seq={seqs[0]}..{seqs[-1]} "
        f"calls={calls} results={results} skipped-rule-reads={len(skip_results)} hits={len(hits)}"
        + (f" {by}" if by else "")
    )
    for seq, where, cls, tool, ctx in hits[: a.max_hits]:
        print(f"  seq {seq} {where} [{cls}] {tool}: {ctx}")
    if len(hits) > a.max_hits:
        print(f"  ... {len(hits) - a.max_hits} more")
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())

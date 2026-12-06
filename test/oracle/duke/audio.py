# SPDX-License-Identifier: MIT
"""Duke Nukem 3D: sound, music, taunt and cutscene numbers for docs/specs/duke-audio.md
(dirty side: reads the player's data in $B64_WORK/data/duke and the game reference's
sound name list in $B64_WORK/ref/duke-game/src/soundefs.h, and runs the Duke oracle
built with patch layer 0020, test/oracle/patches/duke/0020-duke-oracle-audio.patch,
whose job commands are described at the top of its src/oracle_audio.c).

  audio.py data      every [data] number of the spec: the CON sound and music tables,
                     the VOCs, the MIDI songs (as a General MIDI player of the reference
                     hears them), DUKE.RTS, the ANM headers with the cutscene schedule,
                     and the MUSICANDSFX sprites and sound mirrors of the 41 maps
  audio.py answers   the oracle's sound settings and the answers of the game's sound
                     queries with sound off (E1L1 and E1L5, at map start and after
                     900 ticks of the scripted player)
  audio.py feedback  four maps, the scripted player recorded with sound off for 1,800
                     ticks, replayed with sound off, with the sound option on and no
                     device, and with the device on and the tick clock (twice):
                     state hashes against sound off, voices, ambient actors
  audio.py ambient   E1L1 idle for 2,400 ticks (the start is inside a one-shot
                     ambient's range) in the same modes
  audio.py mirror    E1L1, player 0 before the mirror with lotag 252, open pressed for
                     one tick in every 20, 600 ticks, sound option on without and with
                     the device (tick clock, twice)
  audio.py voices    every table entry played alone as a listener sound with the tick
                     clock: ticks until its voice ends, against the length rule
  audio.py wall      the ambient and feedback jobs with SDL's real-time output thread
                     (results printed and kept in scratch only: not repeatable)
  audio.py all       data, answers, feedback, ambient, mirror, voices

Writes $B64_WORK/fixtures/duke/audio/audio-<command>.json (and voices.txt) and the
manifest $B64_WORK/fixtures/duke/manifest/audio.json; prints what the spec cites.
B64_DUKE_AUDIO_ORACLE names the oracle build in the vault (relative to $HOME; default
.build64-dirty/notes/SpecDuke2/audio/oracle-duke); scratch is
$B64_WORK/tmp/SpecDuke2/audio/jobs.
"""
import collections
import hashlib
import json
import math
import os
import re
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dukedata as dd  # noqa: E402

WORK = os.environ.get("B64_WORK", os.path.expanduser("~/work/build64"))
FIX = os.path.join(WORK, "fixtures", "duke")
OUT = os.path.join(FIX, "audio")
REF = os.path.join(WORK, "ref", "duke-game", "src")
ORACLE = os.environ.get("B64_DUKE_AUDIO_ORACLE", ".build64-dirty/notes/SpecDuke2/audio/oracle-duke")
# the same patches 0001-0004 without layer 0020, built privately (the shared build changes)
BASE = os.environ.get("B64_DUKE_AUDIO_BASE", ".build64-dirty/notes/SpecDuke2/audio/oracle-base")
TMP = os.path.join(WORK, "tmp", "SpecDuke2", "audio", "jobs")

MUSICANDSFX, MIRROR = 5, 560
NUM_SOUNDS = 450
LOUDEST = 150             # the listener-sound level and the 3D clamp (spec 3.3)
TIC = 120                 # clock units per second


def sha(b):
    return hashlib.sha256(b).hexdigest()


# ---------------------------------------------------------------- CON tables

def con_tables(grp):
    toks = [t for _, t in dd.con_tokens(grp=grp)]
    defs = dd.con_defines(grp)

    def num(t):
        try:
            return int(t)
        except ValueError:
            return defs[t]
    table, music, uses = {}, {}, collections.Counter()
    keywords = {"sound", "soundonce", "globalsound", "stopsound", "mikesnd", "ifnosounds"}
    used_ids = collections.defaultdict(set)
    i = 0
    while i < len(toks):
        t = toks[i].lower()
        if t == "definesound":
            k = num(toks[i + 1])
            ps, pe, pr, m, vo = (num(x) for x in toks[i + 3:i + 8])
            table[k] = dict(name=toks[i + 1], file=toks[i + 2].upper(), ps=ps, pe=pe, pr=pr, m=m, vo=vo)
            i += 8
            continue
        if t == "music":
            vol = num(toks[i + 1])
            j, songs = i + 2, []
            while j < len(toks) and toks[j].upper().endswith(".MID"):
                songs.append(toks[j].upper())
                j += 1
            music[vol] = songs
            i = j
            continue
        if t in keywords:
            uses[t] += 1
            if t not in ("mikesnd", "ifnosounds"):
                used_ids[t].add(num(toks[i + 1]))
        i += 1
    return table, music, uses, {k: sorted(v) for k, v in used_ids.items()}


def soundefs():
    out = {}
    for m in re.finditer(r"^#define\s+(\w+)\s+(\d+)", open(os.path.join(REF, "soundefs.h")).read(), re.M):
        out[m.group(1)] = int(m.group(2))
    return out


def c_sound_ids(names):
    """Sound ids named in the reference's C files (by soundefs.h name)."""
    text = ""
    for f in sorted(os.listdir(REF)):
        if f.endswith(".c"):
            text += open(os.path.join(REF, f), encoding="latin-1").read()
    words = set(re.findall(r"\b[A-Z][A-Z0-9_]+\b", text))
    return sorted({v for k, v in names.items() if k in words})


# ---------------------------------------------------------------- VOC

def voc_info(b):
    """Creative VOC: data blocks, rate, bits, channels, samples, text blocks."""
    if b[:19] != b"Creative Voice File":
        return None
    at = struct.unpack_from("<H", b, 20)[0]
    info = dict(version="%x" % struct.unpack_from("<H", b, 22)[0], blocks=[], rate=0, bits=8, channels=1,
                samples=0, data_blocks=0, repeat=False, codec=0)
    while at < len(b) and b[at] != 0:
        kind = b[at]
        size = int.from_bytes(b[at + 1:at + 4], "little")
        blk = b[at + 4:at + 4 + size]
        info["blocks"].append(kind)
        if kind == 1:
            info["rate"] = 1000000 // (256 - blk[0])
            info["codec"] = blk[1]
            info["samples"] += size - 2
            info["data_blocks"] += 1
        elif kind == 9:
            rate, bits, ch, codec = struct.unpack_from("<IBBH", blk, 0)
            if bits in (8, 16) and ch in (1, 2):
                info.update(rate=rate, bits=bits, channels=ch, codec=codec)
                info["samples"] += (size - 12) * 8 // bits // ch
                info["data_blocks"] += 1
            else:
                info["skipped"] = info.get("skipped", 0) + 1     # a player skips it (spec 2.3)
        elif kind == 2:
            info["samples"] += size
            info["data_blocks"] += 1
        elif kind in (6, 7):
            info["repeat"] = True
        at += 4 + size
    info["first_block_samples"] = None
    at = struct.unpack_from("<H", b, 20)[0]
    while at < len(b) and b[at] != 0:
        kind = b[at]
        size = int.from_bytes(b[at + 1:at + 4], "little")
        if kind in (1, 2) or (kind == 9 and b[at + 8] in (8, 16)):
            info["first_block_samples"] = size - (2 if kind == 1 else 12 if kind == 9 else 0)
            break
        at += 4 + size
    info["blocks"] = sorted(set(info["blocks"]))
    info["seconds"] = info["samples"] / info["rate"] if info["rate"] else 0.0
    return info


# ---------------------------------------------------------------- MIDI

def vlq(b, p):
    v = 0
    while True:
        c = b[p]
        p += 1
        v = (v << 7) | (c & 127)
        if c < 128:
            return v, p


def smf_tracks(b):
    if b[:4] != b"MThd":
        raise ValueError("not a MIDI file")
    hl = struct.unpack_from(">I", b, 4)[0]
    fmt, nt, div = struct.unpack_from(">HHH", b, 8)
    p, tracks = 8 + hl, []
    while p + 8 <= len(b) and len(tracks) < nt:
        cid, ln = b[p:p + 4], struct.unpack_from(">I", b, p + 4)[0]
        if cid == b"MTrk":
            tracks.append(b[p + 8:p + 8 + ln])
        p += 8 + ln
    out = []
    for t in tracks:
        ev, q, tick, rs = [], 0, 0, 0
        while q < len(t):
            d, q = vlq(t, q)
            tick += d
            s = t[q]
            if s == 0xFF:
                ty = t[q + 1]
                ln, q2 = vlq(t, q + 2)
                ev.append((tick, "meta", ty, t[q2:q2 + ln]))
                q = q2 + ln
                if ty == 0x2F:
                    break
            elif s in (0xF0, 0xF7):
                ln, q2 = vlq(t, q + 1)
                ev.append((tick, "sysex", s, t[q2:q2 + ln]))
                q = q2 + ln
            else:
                if s & 0x80:
                    rs = s
                    q += 1
                n = 1 if rs & 0xF0 in (0xC0, 0xD0) else 2
                ev.append((tick, "ch", rs, tuple(t[q:q + n])))
                q += n
        out.append(ev)
    return fmt, nt, div, out


def emidi_included(ev):
    """Whether a track plays for a General MIDI player (EMIDI controllers 110/111; spec 6.3)."""
    inc, found = True, False
    for _tick, kind, st, data in ev:
        if kind != "ch" or st & 0xF0 != 0xB0:
            continue
        c, v = data
        if c == 110:
            if v in (0, 127):
                inc, found = True, True
            elif not found:
                inc, found = False, True
        elif c == 111 and v in (0, 127):
            inc = False
    return inc


def seconds(tempo_map, div, tick):
    t, last, us = 0.0, 0, 500000
    for tk, u in tempo_map:
        if tk >= tick:
            break
        t += (tk - last) * us / div / 1e6
        last, us = tk, u
    return t + (tick - last) * us / div / 1e6


def midi_info(b):
    fmt, nt, div, tracks = smf_tracks(b)
    inc = [emidi_included(ev) for ev in tracks]
    tempo = sorted((tk, int.from_bytes(d, "big")) for k, ev in enumerate(tracks) if inc[k]
                   for tk, kind, ty, d in ev if kind == "meta" and ty == 0x51)
    end = max(ev[-1][0] for k, ev in enumerate(tracks) if inc[k] and ev)
    programs = collections.defaultdict(set)
    drums, channels, banks = set(), set(), set()
    loops, song_loops, ccs = [], 0, collections.Counter()
    notes = []
    gs = sum(1 for ev in tracks for _, kind, _, d in ev if kind == "sysex" and bytes(d[:7]) == bytes.fromhex("41104212400" "07f")[:7])
    for k, ev in enumerate(tracks):
        if not inc[k]:
            continue
        emidi_prog = any(kind == "ch" and st & 0xF0 == 0xB0 and d[0] == 112 for _, kind, st, d in ev)
        lstart = None
        for tk, kind, st, d in ev:
            if kind != "ch":
                continue
            ch, cmd = st & 15, st & 0xF0
            if cmd == 0xB0:
                ccs[d[0]] += 1
                if d[0] == 0:
                    banks.add(d[1])
                if d[0] == 112 and emidi_prog:
                    programs[ch].add(d[1])
                if d[0] in (116, 118):
                    lstart = (tk, d[1])
                    song_loops += d[0] == 118
                if d[0] in (117, 119) and d[1] == 127 and lstart:
                    loops.append(dict(track=k, start_s=round(seconds(tempo, div, lstart[0]), 2),
                                      end_s=round(seconds(tempo, div, tk), 2), count=lstart[1], song=d[0] == 119))
                    lstart = None
            elif cmd == 0xC0 and not emidi_prog:
                programs[ch].add(d[0])
            elif cmd == 0x90 and d[1] > 0:
                channels.add(ch)
                notes.append((tk, 1))
                if ch == 9:
                    drums.add(d[0])
            elif cmd == 0x80 or (cmd == 0x90 and d[1] == 0):
                notes.append((tk, -1))
    poly = cur = 0
    for _, d in sorted(notes, key=lambda x: (x[0], x[1])):
        cur += d
        poly = max(poly, cur)
    melodic = sorted({p for ch, ps in programs.items() if ch != 9 for p in ps})
    looped = {l["track"] for l in loops}
    note_tracks = {k for k, ev in enumerate(tracks) if inc[k] and any(
        kind == "ch" and st & 0xF0 == 0x90 and d[1] for _, kind, st, d in ev)}
    inf = [l for l in loops if l["count"] == 0]
    return dict(bytes=len(b), format=fmt, tracks=nt, division=div, included_tracks=sum(inc),
                excluded_tracks=nt - sum(inc), seconds=round(seconds(tempo, div, end), 2),
                channels=sorted(c + 1 for c in channels), programs=melodic,
                drum_kits=sorted(programs.get(9, ())), drum_notes=sorted(drums), banks=sorted(banks),
                max_polyphony=poly, loops=loops, gs_reset=gs,
                loop_from_s=min(l["start_s"] for l in inf) if inf else 0.0,
                loop_kind="song" if any(l["song"] for l in loops) else "tracks" if loops else "file",
                note_tracks=len(note_tracks),
                note_tracks_without_loop=len(note_tracks - looped) if loops and not any(l["song"] for l in loops) else 0,
                emidi_cc=dict(sorted((c, n) for c, n in ccs.items() if 110 <= c <= 119)))


# ---------------------------------------------------------------- RTS, ANM, TMB

def rts_info(b):
    ident, n, ofs = struct.unpack_from("<4sii", b, 0)
    lumps = []
    for i in range(n):
        pos, size, name = struct.unpack_from("<ii8s", b, ofs + 16 * i)
        vi = voc_info(b[pos:pos + size]) if size else None
        lumps.append(dict(index=i, name=name.rstrip(b"\0").decode(), offset=pos, bytes=size,
                          rate=vi["rate"] if vi else None, samples=vi["samples"] if vi else None,
                          seconds=round(vi["seconds"], 2) if vi else None))
    return dict(ident=ident.decode(), lumps=n, directory=ofs, bytes=len(b), sha256=sha(b), entries=lumps)


# The cutscene schedule as the spec states it (duke-audio.md 7.2): playanm type,
# hold per frame in 1/120 s, the episode (volume) it plays in, and its cue table by the
# game's 1-based frame number i (shown frame k = i - 1).
ANIMS = [
    ("LOGO.ANM", 5, 9, None, {1: ["FLY_BY"], 19: ["PIPEBOMB_EXPLODE"]}),
    ("CINEOV2.ANM", 1, 18, 1, {1: ["WIND_AMBIENCE"], 26: ["ENDSEQVOL2SND1"], 36: ["ENDSEQVOL2SND2"], 54: ["THUD"],
                               62: ["ENDSEQVOL2SND3"], 75: ["ENDSEQVOL2SND4"], 81: ["ENDSEQVOL2SND5"],
                               115: ["ENDSEQVOL2SND6"], 124: ["ENDSEQVOL2SND7"]}),
    ("CINEOV3.ANM", 2, 10, 2, None),
    ("RADLOGO.ANM", 3, 10, 2, None),
    ("DUKETEAM.ANM", 4, 10, None, {}),
    ("VOL41A.ANM", 6, 14, None, {1: ["INTRO4_1"], 7: ["INTRO4_3"], 12: ["INTRO4_2"], 26: ["INTRO4_4"]}),
    ("VOL42A.ANM", 7, 18, None, {1: ["INTRO4_B"], 12: ["SHORT_CIRCUIT"], 18: ["INTRO4_5"], 34: ["SHORT_CIRCUIT"]}),
    ("VOL43A.ANM", 9, 10, None, {10: ["INTRO4_6"]}),
    ("VOL4E1.ANM", 8, 10, None, {3: ["DUKE_UNDERWATER"], 35: ["VOL4ENDSND1"]}),
    ("VOL4E2.ANM", 10, 14, None, {11: ["DUKE_UNDERWATER"], 20: ["VOL4ENDSND1"], 39: ["VOL4ENDSND2"], 50: ["*stopall"]}),
    ("VOL4E3.ANM", 11, 10, None, {1: ["BOSS4_DEADSPEECH"], 40: ["VOL4ENDSND1", "DUKE_UNDERWATER"], 50: ["BIGBANG"]}),
]
EP3_CUES = {1: ["WIND_REPEAT"], 98: ["DUKE_GRUNT"], 102: ["THUD", "SQUISHED"], 124: ["ENDSEQVOL3SND3"],
            134: ["ENDSEQVOL3SND2"], 158: ["PIPEBOMB_EXPLODE"]}
FIRST_DELAY = 10          # clock units before the first frame


def anm_info(b):
    u16 = lambda o: struct.unpack_from("<H", b, o)[0]
    u32 = lambda o: struct.unpack_from("<I", b, o)[0]
    return dict(width=u16(20), height=u16(22), records=u32(8), frames=u32(64), rate=u16(68), bytes=len(b),
                sha256=sha(b))


def anims(grp, names):
    out = {}
    for name, typ, hold, _vol, cues in ANIMS:
        a = anm_info(grp.read(name))
        shown = a["records"] - 1
        cues = EP3_CUES if cues is None else cues
        a.update(type=typ, hold=hold, shown=shown, first_frame_at=FIRST_DELAY,
                 last_frame_at=FIRST_DELAY + (shown - 1) * hold,
                 seconds=round((FIRST_DELAY + (shown - 1) * hold) / TIC, 2),
                 shown_fps=round(TIC / hold, 2),
                 cues=[dict(frame=i - 1, t=FIRST_DELAY + (i - 1) * hold, sounds=s,
                            ids=[names.get(x, -1) for x in s]) for i, s in sorted(cues.items()) if i <= shown],
                 cues_past_end=[i - 1 for i in sorted(cues) if i > shown])
        out[name] = a
    return out


# ---------------------------------------------------------------- maps

def map_sounds(grp, table):
    per, kinds, hit = {}, collections.Counter(), collections.Counter()
    amb_ids, trig_ids, rnd_ids = set(), set(), set()
    mirrors, ref_ids, exits, mirror_maps = [], set(), [], set()
    for name, m in dd.maps(grp):
        c = collections.Counter()
        for sec in m.sectors:
            if sec.lotag & 0xFFFF == 0xFFFE:
                exits.append(sec.hitag)
                ref_ids.add(sec.hitag)
        for s in m.sprites:
            if s.picnum != MUSICANDSFX:
                continue
            c["sprites"] += 1
            sec = m.sectors[s.sectnum]
            lt, ht = s.lotag, s.hitag
            if s.pal == 1:
                c["pal1_multiplayer_only"] += 1
            if 1000 <= lt < 2000:
                c["reverb"] += 1
                continue
            if lt >= 999 or lt < 0:
                c["lotag_999_up"] += 1
                continue
            if lt == 0:
                c["lotag_0"] += 1
                continue
            e = table.get(lt)
            if e is None:
                c["undefined_sound"] += 1
                continue
            sl = sec.lotag & 0xFFFF
            amb = (e["m"] & 2) and sl < 9 and sec.floorz != sec.ceilingz
            if amb:
                c["ambient"] += 1
                amb_ids.add(lt)
                hit["ambient_hitag_%s" % ("<=4096" if ht <= 4096 else "<=16384" if ht <= 16384 else ">16384")] += 1
                c["ambient_loop" if e["m"] & 1 else "ambient_oneshot"] += 1
                if not e["m"] & 1:
                    c["ambient_oneshot_repeat_sector" if sl < 3 else "ambient_oneshot_once_sector"] += 1
            if (e["m"] & 16) and sl < 9:
                c["random_in_sector"] += 1
                rnd_ids.add(lt)
            if not amb and not (e["m"] & 16):
                c["operated"] += 1
                trig_ids.add(lt)
                if 0 < ht < NUM_SOUNDS:
                    ref_ids.add(ht)
            ref_ids.add(lt)
            if e["m"] & 16:
                ref_ids.update(range(lt, lt + ht + 1))
        for w in m.walls:
            if w.overpicnum == MIRROR and w.lotag > 0:
                mirrors.append(w.lotag)
                ref_ids.add(w.lotag)
                mirror_maps.add(name)
        per[name] = dict(c)
        kinds.update(c)
    return dict(per_map=per, totals=dict(kinds), ambient_hitag=dict(hit), ambient_ids=sorted(amb_ids),
                operated_ids=sorted(trig_ids), random_ids=sorted(rnd_ids), mirror_walls=len(mirrors),
                mirror_sounds=sorted(set(mirrors)), mirror_maps=sorted(mirror_maps),
                exit_sectors=len(exits), exit_sounds=sorted(set(exits)),
                referenced_ids=sorted(ref_ids),
                max_ambient_per_map=max(v.get("ambient", 0) for v in per.values()))


# ---------------------------------------------------------------- data

def hist(values):
    return dict(sorted(collections.Counter(values).items(), key=lambda kv: str(kv[0])))


def data():
    grp = dd.Grp()
    table, music, uses, con_ids = con_tables(grp)
    names = soundefs()
    maps = map_sounds(grp, table)
    c_ids = c_sound_ids(names)
    con_all = {i for v in con_ids.values() for i in v}
    vocs = {n: voc_info(grp.read(n)) for n in grp.names("VOC")}
    files = {e["file"] for e in table.values()}
    missing = sorted(f for f in files if f not in grp.entries)
    rows = []
    for k in sorted(table):
        e = dict(table[k], id=k)
        v = vocs.get(e["file"])
        if v:
            e.update(rate=v["rate"], samples=v["samples"], seconds=round(v["seconds"], 3),
                     data_blocks=v["data_blocks"], first_block_samples=v["first_block_samples"])
        rows.append(e)
    bits = {b: sum(1 for e in table.values() if e["m"] & b) for b in (1, 2, 4, 8, 16, 32, 64, 128)}
    loops = [e for e in rows if e["m"] & 1]
    st = dict(
        entries=len(table), first_id=min(table), last_id=max(table), num_sounds=NUM_SOUNDS,
        gaps=[k for k in range(min(table), max(table) + 1) if k not in table],
        distinct_files=len(files), missing_files=missing,
        missing_entries=sorted(k for k, e in table.items() if e["file"] not in grp.entries),
        priority=hist(e["pr"] for e in table.values()),
        flags=hist(e["m"] for e in table.values()), flag_bits=bits,
        pitch=hist("%d..%d" % (e["ps"], e["pe"]) for e in table.values()),
        volume=hist(e["vo"] for e in table.values()),
        loops=len(loops), loops_multiblock=[e["id"] for e in loops if e.get("data_blocks", 0) > 1],
        defs_match_soundefs=all(names.get(e["name"]) == k for k, e in table.items() if e["name"] in names),
        soundefs_names=len(names),
        table_names_not_in_soundefs=sorted(e["name"] for e in table.values() if e["name"] not in names),
    )
    vstat = dict(
        files=len(vocs), bytes=sum(len(grp.read(n)) for n in vocs),
        block_sets=hist(",".join(map(str, v["blocks"])) for v in vocs.values()),
        rates=hist(v["rate"] for v in vocs.values()), bits=hist(v["bits"] for v in vocs.values()),
        channels=hist(v["channels"] for v in vocs.values()), codecs=hist(v["codec"] for v in vocs.values()),
        repeat_blocks=sum(v["repeat"] for v in vocs.values()),
        skipped_blocks=sorted(n for n, v in vocs.items() if v.get("skipped")),
        multi_data_blocks=sorted(n for n, v in vocs.items() if v["data_blocks"] > 1),
        samples=sum(v["samples"] for v in vocs.values()),
        seconds=round(sum(v["seconds"] for v in vocs.values()), 1),
        longest=max(((round(v["seconds"], 2), n) for n, v in vocs.items())),
        shortest=min(((round(v["seconds"], 3), n) for n, v in vocs.items() if v["samples"])),
        empty=sorted(n for n, v in vocs.items() if not v["samples"]),
        unreferenced=sorted(n for n in vocs if n not in files),
    )
    mids = {n: midi_info(grp.read(n)) for n in grp.names("MID")}
    slots = []
    for vol in sorted(music):
        for lv, song in enumerate(music[vol]):
            slots.append(dict(volume=vol, slot=lv, song=song, present=song in mids))
    used = {s["song"] for s in slots}
    allprog = sorted({p for m in mids.values() for p in m["programs"]})
    alldrum = sorted({d for m in mids.values() for d in m["drum_notes"]})
    mstat = dict(
        files=len(mids), bytes=sum(m["bytes"] for m in mids.values()),
        minutes=round(sum(m["seconds"] for m in mids.values()) / 60, 1),
        longest=max((m["seconds"], n) for n, m in mids.items()),
        shortest=min((m["seconds"], n) for n, m in mids.items()),
        over_72000_bytes=sorted(n for n, m in mids.items() if m["bytes"] > 72000),
        formats=hist("%d/%d" % (m["format"], m["division"]) for m in mids.values()),
        tracks=hist(m["tracks"] for m in mids.values()),
        with_excluded_tracks=sum(1 for m in mids.values() if m["excluded_tracks"]),
        excluded_tracks=sum(m["excluded_tracks"] for m in mids.values()),
        with_emidi=sum(1 for m in mids.values() if m["emidi_cc"]),
        with_track_loops=sorted(n for n, m in mids.items() if any(not l["song"] for l in m["loops"])),
        with_song_loops=sorted(n for n, m in mids.items() if any(l["song"] for l in m["loops"])),
        infinite_loops=sorted(n for n, m in mids.items() if any(l["count"] == 0 for l in m["loops"])),
        gs_reset=sum(1 for m in mids.values() if m["gs_reset"]),
        emidi_cc=dict(sorted(sum((collections.Counter(m["emidi_cc"]) for m in mids.values()),
                                 collections.Counter()).items())),
        programs=allprog, program_count=len(allprog), drum_notes=alldrum, drum_note_count=len(alldrum),
        drum_kits=sorted({p for m in mids.values() for p in m["drum_kits"]}),
        banks=sorted({b for m in mids.values() for b in m["banks"]}),
        songs_using_drums=sum(1 for m in mids.values() if m["drum_notes"]),
        max_polyphony=max((m["max_polyphony"], n) for n, m in mids.items()),
        polyphony=hist(m["max_polyphony"] // 8 * 8 for m in mids.values()),
        slots=len(slots), slot_songs_missing=sorted({s["song"] for s in slots if not s["present"]}),
        unreferenced=sorted(n for n in mids if n not in used),
        referenced_distinct=len(used & set(mids)),
    )
    rts = rts_info(dd.read_file("DUKE.RTS", grp))
    tmb = grp.read("D3DTIMBR.TMB")
    out = dict(
        sound_table=st, sounds=rows, voc=vstat, con_uses=dict(uses),
        con_ids={k: len(v) for k, v in con_ids.items()},
        con_ids_all=len(con_all), c_ids=len(c_ids), map_ids=len(set(maps["referenced_ids"]) & set(table)),
        ids_used=len((set(c_ids) | con_all | set(maps["referenced_ids"])) & set(table)),
        table_ids_unused=sorted(set(table) - set(c_ids) - con_all - set(maps["referenced_ids"])),
        music_table=music, music=mstat, songs=mids, rts=rts,
        anm=anims(grp, names), maps=maps,
        tmb=dict(bytes=len(tmb), sha256=sha(tmb)),
        inputs={n: sha(dd.read_file(n, grp)) for n in ("GAME.CON", "USER.CON", "DEFS.CON", "DUKE.RTS")},
        grp_sha256=sha(open(grp.path, "rb").read()),
    )
    return out


def summary(d):
    st, v, m = d["sound_table"], d["voc"], d["music"]
    print("sound table: %d entries, ids %d..%d (limit %d), gaps %s" % (st["entries"], st["first_id"],
                                                                      st["last_id"], st["num_sounds"], st["gaps"]))
    print("  files %d distinct, missing %s (entries %s)" % (st["distinct_files"], st["missing_files"],
                                                         st["missing_entries"]))
    print("  priority", st["priority"])
    print("  flags", st["flags"], "bits", st["flag_bits"])
    print("  pitch", st["pitch"])
    print("  volume", st["volume"])
    print("  loops %d, multi-block loops %s" % (st["loops"], st["loops_multiblock"]))
    print("  DEFS.CON ids equal soundefs.h:", st["defs_match_soundefs"], "names not in soundefs.h:",
          st["table_names_not_in_soundefs"])
    print("CON uses", d["con_uses"], "distinct ids", d["con_ids"], "all", d["con_ids_all"], "; C ids", d["c_ids"],
          "; map ids", d["map_ids"], "; used", d["ids_used"], "; table ids used nowhere",
          len(d["table_ids_unused"]), d["table_ids_unused"])
    print("VOC: %d files %d B, %s s, blocks %s, rates %s, bits %s, channels %s, codecs %s, repeat %d" % (
        v["files"], v["bytes"], v["seconds"], v["block_sets"], v["rates"], v["bits"], v["channels"], v["codecs"],
        v["repeat_blocks"]))
    print("  multi-block %s, unplayable blocks in %s, empty %s, longest %s, shortest %s, samples %d" % (
        v["multi_data_blocks"], v["skipped_blocks"], v["empty"], v["longest"], v["shortest"], v["samples"]))
    print("  unreferenced", len(v["unreferenced"]), v["unreferenced"])
    print("music table:", json.dumps(d["music_table"]))
    print("MIDI:", json.dumps({k: m[k] for k in m if k not in ("programs", "drum_notes", "polyphony")}))
    print("  polyphony", m["polyphony"])
    print("  programs", m["programs"])
    print("  drum notes", m["drum_notes"])
    for n, s in d["songs"].items():
        print("  %-12s %6d B div %d tracks %2d (-%2d) %7.2f s ch %2d prog %2d drums %2d poly %2d loop %-6s from %6.2f"
              " silent-after-pass %d%s" % (
            n, s["bytes"], s["division"], s["tracks"], s["excluded_tracks"], s["seconds"],
            len(s["channels"]), len(s["programs"]), len(s["drum_notes"]), s["max_polyphony"], s["loop_kind"],
            s["loop_from_s"], s["note_tracks_without_loop"],
            sorted({(l["start_s"], l["end_s"], l["count"]) for l in s["loops"] if l["count"]})))
    r = d["rts"]
    print("RTS: %s, %d lumps, dir %d, %d B, sha %s" % (r["ident"], r["lumps"], r["directory"], r["bytes"],
                                                     r["sha256"][:16]))
    for e in r["entries"]:
        print("  %2d %-8s %6d B rate %s samples %s (%s s)" % (e["index"], e["name"], e["bytes"], e["rate"],
                                                             e["samples"], e["seconds"]))
    for n, a in d["anm"].items():
        print("ANM %-12s %dx%d records %d frames %d rate %d; type %d hold %d: %d shown, last at %d (%.2f s), "
              "%.2f fps; cues %s; past end %s" % (
                  n, a["width"], a["height"], a["records"], a["frames"], a["rate"], a["type"], a["hold"],
                  a["shown"], a["last_frame_at"], a["seconds"], a["shown_fps"],
                  [(c["frame"], c["t"], c["ids"]) for c in a["cues"]], a["cues_past_end"]))
    mp = d["maps"]
    print("maps:", json.dumps({k: mp[k] for k in mp if k != "per_map"}))
    print("TMB", d["tmb"]["bytes"], "B")


# ---------------------------------------------------------------- oracle runs

MODES = (("off", None), ("option", "sound 0 1 1 tick"), ("tick", "sound 1 1 1 tick"), ("tick2", "sound 1 1 1 tick"))
WALL = (("wall", "sound 1 1 1 wall"), ("wall2", "sound 1 1 1 wall"))
FEEDBACK_MAPS = ((1, 1), (1, 5), (2, 1), (3, 1))
FEEDBACK_TICKS = 1800
OPEN = 1 << 29
MIRROR_AT = (28032, 38792, 1536)   # E1L1: 200 units before wall 355 (lotag 252), facing it


def job(name, lines):
    d = os.path.join(TMP, name)
    shutil.rmtree(d, ignore_errors=True)
    ok, aborted = dd.run_job(lines, d, "audio-" + name.replace("/", "-"), ORACLE)
    if not ok:
        raise RuntimeError("job %s did not finish (aborted %s)" % (name, aborted))
    return d


def read_log(path):
    ev = collections.defaultdict(list)
    head = ""
    for line in open(path):
        t = line.split()
        if not t:
            continue
        if t[0] == "#":
            head = line[2:].strip()
        else:
            ev[t[0]].append([int(x) if re.match(r"^-?\d+$", x) else x for x in t[1:]])
    return head, ev


def hashes(path):
    return [l.split() for l in open(path)]


def first_diff(a, b, col=None):
    """First record whose hash columns differ (col None: any of the three), and how many differ."""
    idx = [k for k in range(min(len(a), len(b))
                            ) if (a[k][1:] != b[k][1:] if col is None else a[k][col] != b[k][col])]
    return (int(a[idx[0]][0]) if idx else None), len(idx)


def log_summary(ev):
    t = ev["t"]
    return dict(max_voices=max([r[1] for r in t] + [0]), max_voices_3d=max([r[2] for r in t] + [0]),
                max_ambient_voices=max([r[3] for r in t] + [0]), max_ambient_on=max([r[4] for r in t] + [0]),
                ambient_on_events=len(ev["on"]), ambient_off_events=len(ev["off"]))


def sndstate(path):
    out = {}
    for line in open(path):
        k, _, v = line.strip().partition(" ")
        out[k if k != "player" else "player " + v.split()[0]] = v
    return out


def answers():
    res = {}
    for vol, lev in ((1, 1), (1, 5)):
        d = job("answers/e%dl%d" % (vol, lev), ["map %d %d" % (vol, lev), "soundstate start", "soundlog s",
                                                "autopilot 1 3", "run 900", "endsoundlog", "soundstate end"])
        head, ev = read_log(os.path.join(d, "s.sndlog"))
        res["E%dL%d" % (vol, lev)] = dict(start=sndstate(os.path.join(d, "start.sndstate")),
                                          end=sndstate(os.path.join(d, "end.sndstate")), log=head,
                                          ambient_on_events=len(ev["on"]), ambient_off_events=len(ev["off"]),
                                          voices_ever=max([r[1] for r in ev["t"]] + [0]))
        print("answers E%dL%d:" % (vol, lev), json.dumps(res["E%dL%d" % (vol, lev)]))
    # without a `sound` command the layer changes nothing: the same job on a build of
    # the same patches 0001-0004 without it gives the same hashes
    same = {}
    for tag, vd in (("base", BASE), ("audio", ORACLE)):
        d = os.path.join(TMP, "answers", "same-" + tag)
        shutil.rmtree(d, ignore_errors=True)
        if not dd.run_job(["map 1 5", "autopilot 1 7", "hashes h", "run 900", "endhashes"], d, "audio-same-" + tag,
                          vd)[0]:
            raise RuntimeError("job same-%s did not finish" % tag)
        same[tag] = open(os.path.join(d, "h.hashes")).read()
    res["base_build_hashes_equal"] = same["base"] == same["audio"]
    res["base_build_records"] = len(same["base"].splitlines())
    print("answers: base build gives the same hashes:", res["base_build_hashes_equal"])
    return res


def compare_modes(name, setup, modes, extra=()):
    """Run `setup` lines in each mode; hashes and sound logs against sound off."""
    runs = {}
    for mode, line in modes:
        lines = ([line] if line else []) + list(extra) + setup
        d = job("%s/%s" % (name, mode), lines)
        _, ev = read_log(os.path.join(d, "s.sndlog"))
        runs[mode] = (hashes(os.path.join(d, "h.hashes")), ev, open(os.path.join(d, "s.sndlog")).read())
    res = {}
    base = runs["off"][0] if "off" in runs else None
    for mode, (h, ev, raw) in runs.items():
        r = log_summary(ev)
        r["records"] = len(h)
        if base is not None:
            r["first_diff_vs_off"], r["records_diff_vs_off"] = first_diff(base, h)
        if "option" in runs:
            r["first_diff_vs_option"], r["records_diff_vs_option"] = first_diff(runs["option"][0], h)
            r["first_world_diff_vs_option"], _ = first_diff(runs["option"][0], h, 2)
        res[mode] = r
    for a, b in (("tick", "tick2"), ("wall", "wall2")):
        if a in runs and b in runs:
            res[a + "_runs_agree"] = runs[a][0] == runs[b][0] and runs[a][2] == runs[b][2]
    return res, runs


def feedback(modes=MODES):
    res = {}
    for vol, lev in FEEDBACK_MAPS:
        tag = "e%dl%d" % (vol, lev)
        rec = job("feedback/%s-rec" % tag, ["map %d %d" % (vol, lev), "record p", "autopilot 1 7",
                                           "hashes h", "run %d" % FEEDBACK_TICKS, "endhashes", "endrecord"])
        pk = os.path.join(rec, "p-p0.txt")
        setup = ["map %d %d" % (vol, lev), "soundlog s", "packets %s" % pk, "hashes h",
                 "run %d" % FEEDBACK_TICKS, "endhashes"]
        r, runs = compare_modes("feedback/" + tag, setup, modes)
        if "off" in runs:
            r["off_replay_equals_record"] = runs["off"][0] == hashes(os.path.join(rec, "h.hashes"))
        res[tag.upper()] = r
        print("feedback %s: %s" % (tag.upper(), json.dumps(r)))
    return res


def ambient(modes=MODES):
    setup = ["map 1 1", "soundwatch 91", "soundlog s", "hashes h", "run 2400", "endhashes"]
    res, runs = compare_modes("ambient", setup, modes)
    for mode, (_, ev, _) in runs.items():
        res[mode]["wind_on_off"] = [[r[0], k] for k in ("on", "off") for r in ev[k] if r[1] == 37]
        res[mode]["wind_on_off"].sort()
        res[mode]["wind_voice_starts"] = sum(1 for r in ev["w"] if r[1] == 91 and r[3] > 0)
    print("ambient:", json.dumps(res))
    return res


def mirror():
    inp = os.path.join(TMP, "mirror-input.txt")
    os.makedirs(TMP, exist_ok=True)
    with open(inp, "w") as f:
        f.write("# open for one tick in every 20\n" + "1 0 0 0 0 %d\n19 0 0 0 0 0\n" % OPEN * 30)
    setup = ["god 1", "map 1 1", "soundwatch 252", "soundlog s", "teleport %d %d %d" % MIRROR_AT, "input %s" % inp,
             "hashes h", "run 600", "endhashes"]
    res, runs = compare_modes("mirror", setup, (("off", None),) + MODES[1:])
    for mode, (_, ev, _) in runs.items():
        st = [r[0] for r in ev["w"] if r[1] == 252 and r[3] > 0]
        res[mode]["mirror_voice_starts"] = len(st)
        res[mode]["mirror_voice_start_ticks"] = st
        res[mode]["teleport"] = ev["teleport"]
    res["uses"] = 30
    print("mirror:", json.dumps(res))
    return res


def voices():
    d = job("voices", ["sound 1 1 1 tick", "map 1 1", "soundlog s", "voiceprobe 0 %d 3000" % (NUM_SOUNDS - 1)])
    _, ev = read_log(os.path.join(d, "s.sndlog"))
    grp = dd.Grp()
    table = con_tables(grp)[0]
    rows, deltas, kinds = [], collections.Counter(), collections.Counter()
    for e in ev["probe"]:
        num = e[0]
        if e[1] in ("noname", "loop"):
            kinds[e[1]] += 1
            rows.append("%3d %s" % (num, e[1]))
            continue
        ps, pe, ticks = e[1], e[2], e[3]
        f = table[num]["file"] if num in table else ""
        if ticks == "none":
            kinds["none"] += 1
            rows.append("%3d %-12s none" % (num, f))
            continue
        v = voc_info(grp.read(f))
        if not v["samples"]:
            kinds["empty_file"] += 1
            rows.append("%3d %-12s empty file, ticks %4d" % (num, f, ticks))
            continue
        if ps != pe:
            kinds["random_pitch"] += 1
            rows.append("%3d %-12s rate %5d samples %6d pitch %d..%d ticks %4d" % (num, f, v["rate"], v["samples"],
                                                                                ps, pe, ticks))
            continue
        q = ps - ps % 4
        rule = math.ceil(30.0 * v["samples"] / (v["rate"] * 2.0 ** (q / 1200.0)))
        deltas[ticks - rule] += 1
        kinds["fixed_pitch"] += 1
        rows.append("%3d %-12s rate %5d samples %6d pitch %5d ticks %4d rule %4d" % (num, f, v["rate"], v["samples"],
                                                                                  ps, ticks, rule))
    with open(os.path.join(OUT, "voices.txt"), "w") as fo:
        fo.write("# id file rate samples pitch(cents) measured-ticks rule-ticks; oracle tick clock, 44,100 Hz\n")
        fo.write("".join(r + "\n" for r in rows))
    res = dict(kinds=dict(sorted(kinds.items())), measured_minus_rule=dict(sorted(deltas.items())))
    print("voices:", json.dumps(res))
    return res


def wall():
    tmp = os.path.join(TMP, "wall.json")
    res = dict(ambient=ambient(MODES[:2] + WALL), feedback=feedback(MODES[:2] + WALL))
    with open(tmp, "w") as f:
        json.dump(res, f, indent=1, sort_keys=True)
    print("wall results (scratch only):", tmp)


def write_manifest():
    files = []
    for n in sorted(os.listdir(OUT)):
        p = os.path.join(OUT, n)
        b = open(p, "rb").read()
        files.append(dict(path="audio/" + n, bytes=len(b), sha256=sha(b)))
    grp = dd.Grp()
    layer = os.path.join(HERE, "..", "patches", "duke", "0020-duke-oracle-audio.patch")
    man = dict(script_sha256=sha(open(os.path.abspath(__file__), "rb").read()),
               inputs={n: sha(dd.read_file(n, grp)) for n in ("GAME.CON", "USER.CON", "DEFS.CON", "DUKE.RTS")},
               grp_sha256=sha(open(grp.path, "rb").read()),
               oracle=dict(build=dd.vault_build_info(ORACLE), base_build=dd.vault_build_info(BASE),
                           layer_0020_sha256=sha(open(layer, "rb").read())),
               files=files)
    os.makedirs(os.path.join(FIX, "manifest"), exist_ok=True)
    with open(os.path.join(FIX, "manifest", "audio.json"), "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")


def main(argv):
    cmds = dict(data=None, answers=answers, feedback=feedback, ambient=ambient, mirror=mirror, voices=voices)
    todo = ["data", "answers", "feedback", "ambient", "mirror", "voices"] if argv == ["all"] else argv
    if argv == ["wall"]:
        wall()
        return
    if not todo or any(c not in cmds for c in todo):
        print(__doc__)
        return
    os.makedirs(OUT, exist_ok=True)
    for cmd in todo:
        if cmd == "data":
            res = data()
            summary(res)
        else:
            res = cmds[cmd]()
        with open(os.path.join(OUT, "audio-%s.json" % cmd), "w") as f:
            json.dump(res, f, indent=1, sort_keys=True)
            f.write("\n")
    write_manifest()


if __name__ == "__main__":
    main(sys.argv[1:])

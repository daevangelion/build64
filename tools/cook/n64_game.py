# SPDX-License-Identifier: MIT
"""Game resource sections (docs/formats/n64-game.md): the read-only source
resources the game reads, one section per type. The resident types are
loaded once at boot into the `gameres` row and read in place through
eng_res; QAV stays on the cart and is read by eng_res_read."""
import struct

from . import blood_qav, blood_seq

VERSION = 1
ID_BASE = 32
SEQ, QAVSIM, COSINE, SURFACE, QAV, INI = 0, 1, 2, 3, 4, 5
# Shadow Warrior (tools/cook/shadow/cart.py): ids 40..42; types 6 and 7 are
# not game resources (sections 38 UI, 39 cutscenes).
PALETTE, PLOCK, EDITION = 8, 9, 10
# Duke Nukem 3D (tools/cook/duke): id 43, the compiled CON scripts (docs/specs/duke-cook.md 4).
CON = 11
NAMES = ("SEQ", "QAVSIM", "COSINE", "SURFACE", "QAV", "INI", None, None, "PALETTE", "PLOCK", "EDITION", "CON")
INI_FILES = ("blood.ini", "cryptic/CRYPTIC.INI")   # ids 0, 1: the level tables (docs/formats/src-ini.md)
HEADER = struct.Struct(">4sIII")
ENTRY = struct.Struct(">iII")
QAV_HEADER, QAV_FRAME, QAV_SIM = 36, 204, 12
# The weapon animations 0..124 and the choking hand 518 (the game's list, GameLead): simulation part
# resident, whole files on the cart.
QAVSIM_IDS = tuple(range(0, 125)) + (518,)


def _pad4(data):
    return bytes(data) + bytes(-len(data) % 4)


def section(kind, items):
    """One section: items is {id: bytes}, at least one, every body non-empty."""
    if not items:
        raise ValueError(f"{NAMES[kind]}: no resources")
    ids = sorted(items)
    at = HEADER.size + ENTRY.size * len(ids)
    at += -at % 4
    entries, bodies = [], []
    for ident in ids:
        body = items[ident]
        if not body:
            raise ValueError(f"{NAMES[kind]} {ident}: empty resource")
        if not -2 ** 31 <= ident < 2 ** 31:
            raise ValueError(f"{NAMES[kind]} {ident}: id outside i32")
        entries.append(ENTRY.pack(ident, at, len(body)))
        bodies.append(_pad4(body))
        at += len(bodies[-1])
    head = HEADER.pack(b"B64G", VERSION, kind, len(ids)) + b"".join(entries)
    return _pad4(head) + b"".join(bodies)


def qav_sim(data, label):
    """The simulation part of a QAV: its header and bytes 0..11 of each frame."""
    frames, extra = divmod(len(data) - QAV_HEADER, QAV_FRAME)
    if len(data) < QAV_HEADER or extra or data[:4] != blood_qav.SIGNATURE:
        raise ValueError(f"QAV {label}: {len(data)} bytes is not a QAV")
    return data[:QAV_HEADER] + b"".join(data[QAV_HEADER + QAV_FRAME * k:QAV_HEADER + QAV_FRAME * k + QAV_SIM]
                                        for k in range(frames))


def sections(extract):
    """{section id: bytes} of every game resource type."""
    seqs = {}
    for ident, name, data in blood_seq.all_seqs(extract):
        if ident in seqs:
            raise ValueError(f"SEQ {name}: id {ident} repeats")
        seqs[ident] = data
    whole = {ident: data for ident, name, data in blood_qav.all_qavs(extract) if ident in QAVSIM_IDS}
    qavs = {ident: qav_sim(data, str(ident)) for ident, data in whole.items()}
    missing = sorted(set(QAVSIM_IDS) - set(qavs))
    if missing:
        raise ValueError(f"QAV ids {missing} missing from the data")
    cosine = extract.rff("BLOOD.RFF").get_name("DAT", "COSINE")
    surface = extract.file("surface.dat")
    if len(cosine) != 2048 or len(surface) != 4096:
        raise ValueError(f"COSINE {len(cosine)} bytes, surface.dat {len(surface)} bytes")
    inis = {ident: extract.file(name) for ident, name in enumerate(INI_FILES) if extract.has(name)}
    if 0 not in inis:
        raise ValueError("blood.ini missing from the data")
    return {ID_BASE + SEQ: section(SEQ, seqs), ID_BASE + QAVSIM: section(QAVSIM, qavs),
            ID_BASE + COSINE: section(COSINE, {0: cosine}), ID_BASE + SURFACE: section(SURFACE, {0: surface}),
            ID_BASE + QAV: section(QAV, whole), ID_BASE + INI: section(INI, inis)}

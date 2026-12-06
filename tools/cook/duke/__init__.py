# SPDX-License-Identifier: MIT
"""Duke Nukem 3D front end of the cook (architecture D30): the Atomic
Edition data ($B64_WORK/data/duke: DUKE3D.GRP and DUKE.RTS) through the
generic readers (src_grp, src_art, src_pal, src_voc, src_anm,
build_map.read_plain), cooked into one cart (cart.py) as
docs/specs/duke-cook.md says. Built from the data files, the Duke specs and
public format documentation only; the compiled CON scripts come from the
game side's tool as bytes (duke-cook.md 4)."""

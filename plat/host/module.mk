# SPDX-License-Identifier: MIT
# plat/host: the software back end of include/b64/gpu.h.
# B64_RACECHECK=1 (diagnostic host builds): writes into memory the frame's
# draws name, between the frame's begin and end, end the run (engine/core/race.h).
COMMON += $(if $(filter 1,$(B64_RACECHECK)),-DB64_RACECHECK=1)
# B64_TCCHECK=1 (diagnostic host builds): the texture coordinates each
# textured triangle hands the RDP on the cart, modelled and checked
# (plat/host/gpu.c, `tc-bad:` and `tc-total:` log lines; test/run/tc-check.py).
COMMON += $(if $(filter 1,$(B64_TCCHECK)),-DB64_TCCHECK=1)
B64_HOST_SOURCES += plat/host/gpu.c

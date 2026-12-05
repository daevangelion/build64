# SPDX-License-Identifier: MIT
# engine/snd: sound service, streaming, CPU mixer; plat/*/snd.c: audio output.
# A pack with the sound sections (tools/cook/n64_snd.py) turns it on; without
# them the service stays off and nothing is allocated.
# engine/snd/init_snd.c: the boot, in code unit `init` (engine/code/boot.h).
B64_SOURCES += engine/snd/snd.c engine/snd/init_snd.c
B64_HOST_SOURCES += plat/host/snd.c
B64_CART_SOURCES += plat/n64/snd.c

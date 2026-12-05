# SPDX-License-Identifier: MIT
# engine/bot: server bots (docs/specs/blood-bots.md; engine/bot/bot.h). Host
# programs only (b64-server, b64-host); never the cart, and the PC client
# leaves them out (it has no server bots; engine/net/qws_bot.c's entry
# points do nothing there).
B64_HOST_SOURCES += engine/bot/graph.c engine/bot/brain.c
B64_PC_REPLACES += engine/bot/graph.c engine/bot/brain.c

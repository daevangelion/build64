# SPDX-License-Identifier: MIT
# engine/net: the online link (include/b64/net.h, docs/design/net.md,
# architecture D26). net.c is resident (the pump and the QW client's
# entry points); net_link.c and the cart's SummerCart64
# transport are code unit `net` (engine/code/units.def); the host transport
# speaks the same USB byte stream over a local socket to tools/net/bridge.py
# (B64_NET_SOCKET), or does the bridge's job itself over UDP to the server
# (B64_NET_UDP: the host test clients and the PC client).
B64_SOURCES += engine/net/net.c engine/net/net_link.c
# The QW layer (docs/design/net-qw.md): qw_*.c are shared by client and
# server and belong to unit `net` on the cart; qws_*.c are the server,
# host only.
B64_SOURCES += engine/net/qw_bits.c engine/net/qw_wire.c engine/net/qw_world.c
# The client (net-qw.md 6-9; unit `net` on the cart, resident entry points
# in net.c): the session and join (qw_client.c), frames, prediction and
# interpolation (qw_client_apply.c).
B64_SOURCES += engine/net/qw_client.c engine/net/qw_client_apply.c
# Size first for the resident entry points (net.c) and the client: unit net
# holds at most 16 pages (half the code pool) with the game's net.o in it.
$(BUILD_DIR)/cart/engine/net/net.o $(BUILD_DIR)/cart/engine/net/qw_client.o $(BUILD_DIR)/cart/engine/net/qw_client_apply.o: \
 N64_CFLAGS += -Os
B64_CART_SOURCES += plat/n64/net.c
# plat/host/custom.c: custom maps on the host (the cache, the cook, the
# download the host transport does as a bridge would).
B64_HOST_SOURCES += plat/host/net.c plat/host/custom.c
# The server list (docs/specs/net-master.md): status replies and heartbeats
# (status.c, fetch.c: curl as a child), the PC's browser search
# (browse.c), a public server's port mapping (portmap.c).
B64_HOST_SOURCES += plat/host/status.c plat/host/fetch.c plat/host/browse.c plat/host/portmap.c
# The master's URL built in (tools/master/README.md): empty until the
# Worker has the user's hostname. Tools take --master URL.
B64_MASTER_URL ?=
$(BUILD_DIR)/host/plat/host/status.o $(BUILD_DIR)/pc/plat/host/status.o: COMMON += -DB64_MASTER_URL='"$(B64_MASTER_URL)"'
# The QW server (engine/net/qws.h): host only, linked by b64-server (and,
# unused, by the other host programs); never part of the cart. qws_bot.c:
# the server's bot slots (docs/specs/blood-bots.md 7).
B64_HOST_SOURCES += engine/net/qws_main.c engine/net/qws_frame.c engine/net/qws_event.c engine/net/qws_vclient.c \
 engine/net/qws_custom.c engine/net/qws_bot.c

# qw-unit: the shared part's round trips on a synthetic world (no game
# data), with engine/world's test support; part of `make unit`.
QW_UNIT := $(BUILD_DIR)/qw-test/qw-unit
B64_UNIT_TESTS += qw-unit
.PHONY: qw-unit
$(QW_UNIT): engine/net/test/qw_unit.c engine/net/qw_bits.c engine/net/qw_wire.c engine/net/qw_world.c engine/net/qw.h \
 include/b64/net.h $(WORLD_TEST_DEPS)
	@mkdir -p $(dir $@)
	$(WORLD_TEST_CC) -DWORLD_STRICT=0 -o $@ engine/net/test/qw_unit.c engine/net/qw_bits.c engine/net/qw_wire.c \
	 engine/net/qw_world.c $(WORLD_TEST_COMMON)
qw-unit: $(QW_UNIT)
	$(QW_UNIT)

# qwc-loop: the QW client (qw_client*.c) against a minimal in-process server
# made with qw.h's writer, on a synthetic world with stubbed link, pools and
# game: join, frames, hash, prediction, interpolation; part of `make unit`.
QWC_LOOP := $(BUILD_DIR)/qw-test/qwc-loop
QWC_LOOP_SOURCES := engine/net/test/qwc_loop.c engine/net/qw_client.c engine/net/qw_client_apply.c engine/net/qw_bits.c \
 engine/net/qw_wire.c engine/net/qw_world.c engine/save/save_codec.c
B64_UNIT_TESTS += qwc-loop
.PHONY: qwc-loop
$(QWC_LOOP): $(QWC_LOOP_SOURCES) engine/net/qw.h engine/net/qw_client.h include/b64/net.h $(WORLD_TEST_DEPS)
	@mkdir -p $(dir $@)
	$(WORLD_TEST_CC) -DWORLD_STRICT=0 -o $@ $(QWC_LOOP_SOURCES) $(WORLD_TEST_COMMON)
qwc-loop: $(QWC_LOOP)
	$(QWC_LOOP)
# The unit's code is a few hundred microseconds a tick, all of it register
# and copy loops: size first (two 4 KiB pages, not three).
$(BUILD_DIR)/cart/engine/net/net_link.o $(BUILD_DIR)/cart/plat/n64/net.o \
 $(BUILD_DIR)/cart/engine/net/qw_bits.o $(BUILD_DIR)/cart/engine/net/qw_wire.o $(BUILD_DIR)/cart/engine/net/qw_world.o: N64_CFLAGS += -Os

# server: the dedicated server, the host build headless (plat/host/server.c
# in place of plat/host/main.c): BUILD_DIR/host/b64-server.
NET_SERVER := $(BUILD_DIR)/host/b64-server
.PHONY: server net-host
server: $(NET_SERVER)
$(NET_SERVER): $(BUILD_DIR)/host/plat/host/server.o host
	$(HOST_CC) -m32 -o $@ $(filter-out %/plat/host/main.o,$(HOST_OBJECTS)) $<
-include $(BUILD_DIR)/host/plat/host/server.d

# net-host: the host-only link check, the host front end's JOIN SERVER
# (test/scenes/net-link-host.route, 900 ticks on the real clock) through
# tools/net/bridge.py to b64-server (with B64_PACK, --game --ui: co-op
# E1M1); test/run/net.sh host. The cart run is test/run/net.sh ares.
net-host:
	test/run/net.sh host

# net-qw: the QuakeWorld-model tests of docs/design/net-qw.md 11.2 on the
# host (test/run/net-qw.py): BUILD_DIR's b64-server and b64-host clients
# over direct UDP (B64_NET_UDP), tools/net/relay.py for impairment; needs
# B64_GAME=blood and a B64_PACK holding e1m1, cp09, bb1 and cpbb03.
# NET_QW_TESTS (default all) and NET_QW_ARGS (e.g. --ticks 600) choose;
# evidence in $(B64_WORK)/evidence/net/NetEngine. net-qw-selftest: the
# harness's and the relay's own checks, and hw-run.sh's bridge start
# (tools/net/hw-run-test.sh), no build.
NET_QW_TESTS ?= all
.PHONY: net-qw net-qw-selftest
net-qw: host server
	$(PYTHON) test/run/net-qw.py --build-dir $(BUILD_DIR) $(NET_QW_ARGS) $(NET_QW_TESTS)
net-qw-selftest:
	$(PYTHON) tools/net/relay.py --selftest
	$(PYTHON) test/run/net-qw.py selftest
	$(PYTHON) test/run/net_qw_routes.py --check
	tools/net/hw-run-test.sh

# master-test: the master server's Worker (tools/master, docs/specs/
# net-master.md 1) on an in-memory KV; MASTER_JS: bun, deno run or node.
MASTER_JS ?= bun
.PHONY: master-test
master-test:
	$(MASTER_JS) tools/master/test.js

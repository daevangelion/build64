# SPDX-License-Identifier: MIT
# Cook checks and M0 measurements of the tile and source-reader slice.
# Include from the top-level Makefile; every target runs from the repository
# root. Anything derived from game data is written under B64_EVIDENCE, which
# must be outside the repository.
PYTHON ?= python3
B64_DATA ?= $(B64_WORK)/data/blood
B64_EVIDENCE ?= $(B64_WORK)/evidence/m0/cook

.PHONY: cook-test cook-inventory cook-tiles cook-sound cook-masks cook-artbudget
.PHONY: codefit

# The code-frame fit proof (tools/cook/codefit.py, docs/design/codefit.md)
# of BUILD_DIR's ROM (B64_GAME=blood or sw, a B64_PACK): every map of its pack
# started on the same build's host in single player and in a match, the
# online client's rows, then the negative control on the map with the
# largest need; the rows in BUILD_DIR/codefit.json. It makes its scratch
# directory in TMPDIR, so TMPDIR must exist (order-only, as for `unit`).
codefit: host | $(TMPDIR)
	$(PYTHON) -m tools.cook.codefit --host $(BUILD_DIR)/host/b64-host --rom $(BUILD_DIR)/build64.z64 $(if $(B64_GAME),--game $(B64_GAME)) \
	 --jobs 4 --report $(BUILD_DIR)/codefit.json

# The cook's tests make their scratch directories in TMPDIR (order-only).
cook-test: | $(TMPDIR)
	$(PYTHON) -m unittest discover -s tools/cook/tests -t .

cook-inventory:
	$(PYTHON) -m tools.cook.inventory --root $(B64_DATA)

cook-tiles:
	$(PYTHON) -m tools.cook.tilestudy --root $(B64_DATA) --out $(B64_EVIDENCE)/tiles

cook-sound:
	$(PYTHON) -m tools.cook.sndsize --root $(B64_DATA)

cook-masks:
	$(PYTHON) -m tools.cook.tilemask --root $(B64_DATA)

cook-artbudget:
	$(PYTHON) -m tools.cook.artbudget --data $(B64_DATA) --out $(B64_EVIDENCE)/artbudget

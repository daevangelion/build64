# SPDX-License-Identifier: MIT
# Cook checks and M0 measurements of the tile and source-reader slice.
# Include from the top-level Makefile; every target runs from the repository
# root. Anything derived from game data is written under B64_EVIDENCE, which
# must be outside the repository.
PYTHON ?= python3
B64_DATA ?= $(B64_WORK)/data/blood
B64_EVIDENCE ?= $(B64_WORK)/evidence/m0/cook

.PHONY: cook-test cook-inventory cook-tiles cook-sound cook-masks cook-artbudget

cook-test:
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

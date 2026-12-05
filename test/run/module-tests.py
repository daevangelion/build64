# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Exercise the real Makefile's module discovery and the unit-fragment
generator on a synthetic tree: a later slice adds sources, libraries, code
units, generated headers, unit tests and cook targets without editing the
Makefile."""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
ROOT = pathlib.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="module-tests-", dir=os.environ["TMPDIR"]) as temporary:
    root = pathlib.Path(temporary)
    for directory in ("engine/test", "engine/code", "engine/world", "plat/host", "plat/n64", "game/demo", "tools/cook"):
        (root / directory).mkdir(parents=True, exist_ok=True)
    for name in ("units.py", "units.def"):
        (root / "engine/code" / name).symlink_to(ROOT / "engine/code" / name)
    (root / "engine/test/module.mk").write_text("# SPDX-License-Identifier: MIT\nB64_SOURCES += engine/test/common.c\nB64_UNIT_SOURCES += engine/test/unit-extra.c\nB64_CODE_UNIT_FRAGMENTS += engine/test/extra.def\nB64_GENERATED_HEADERS += $(GEN)/module-extra.h\nB64_UNIT_TESTS += extra-tests\n$(GEN)/module-extra.h:\n\t@mkdir -p $(dir $@)\n\t@printf '/* synthetic */\\n' >$@\n.PHONY: inspect\ninspect:\n\t@printf '%s\\n' 'HOST=$(HOST_OBJECTS)' 'CART=$(ROM_OBJECTS)' 'LIBS=$(N64_LDFLAGS)' 'SDK=$(B64_SDK_DEPS)' 'ROM=$(N64_TOOLFILES)' 'TESTS=$(B64_UNIT_TESTS)' 'COOK=$(B64_COOK_TARGETS):$(EXTRA_COOK)'\n")
    (root / "engine/test/extra.def").write_text("# SPDX-License-Identifier: MIT\nfixture *fixture.o\nfixture *fixture-more.o\n")
    (root / "engine/world/module.mk").write_text("# SPDX-License-Identifier: MIT\nB64_SOURCES += engine/world/sector.c\n")
    (root / "plat/host/module.mk").write_text("# SPDX-License-Identifier: MIT\nB64_HOST_SOURCES += plat/host/extra.c\n")
    (root / "plat/n64/module.mk").write_text("# SPDX-License-Identifier: MIT\nB64_CART_SOURCES += plat/n64/extra.S plat/n64/gpu.c\nB64_CART_LIBS += -lmodule_fixture\nB64_SDK_DEPS += sdk-fixture\nB64_ROM_FILES += --offset 1048576 fixture.pack\n")
    (root / "game/demo/module.mk").write_text("# SPDX-License-Identifier: MIT\nB64_SOURCES += game/demo/extra.c\n")
    (root / "tools/cook/cook.mk").write_text("# SPDX-License-Identifier: MIT\nB64_COOK_TARGETS := 1\n")
    (root / "tools/cook/extra.mk").write_text("# SPDX-License-Identifier: MIT\nEXTRA_COOK := included\n")
    build = root / "build"

    def make(*targets):
        return subprocess.check_output(["make", "--no-print-directory", "-f", ROOT / "Makefile", f"BUILD_DIR={build}", *targets], cwd=root, text=True)
    report = make("inspect")
    lines = dict(line.split("=", 1) for line in report.splitlines())
    probed = make("B64_SCENE_TEST_SOURCES=engine/test/probe.c", "inspect")
    if "engine/test/probe.o" not in probed or "engine/test/common.o" not in probed:
        raise AssertionError("scene test source clobbered common modules or was lost")
    for source in ("engine/test/common.o", "engine/world/sector.o", "game/demo/extra.o", "engine/core/eng.o"):
        if source not in lines["HOST"] or source not in lines["CART"]:
            raise AssertionError("common module source missing: " + source)
    if "plat/host/extra.o" not in lines["HOST"] or "unit-extra.o" not in lines["HOST"] or "unit-extra.o" in lines["CART"]:
        raise AssertionError("host/unit module source mismatch")
    if "plat/n64/extra.o" not in lines["CART"] or "plat/n64/gpu.o" not in lines["CART"] or "plat/n64/extra.o" in lines["HOST"]:
        raise AssertionError("cart module source mismatch")
    if "-lmodule_fixture" not in lines["LIBS"] or lines["SDK"] != "sdk-fixture" or lines["COOK"] != "1:included":
        raise AssertionError("SDK/link/cook module hooks missing")
    if "--offset 1048576 fixture.pack" not in lines["ROM"] or lines["TESTS"] != "extra-tests":
        raise AssertionError("ROM file / unit test module hooks missing")
    make(str(build / "generated/module-extra.h"), str(build / "generated/units.h"))
    units = json.loads((build / "units.json").read_text())
    if list(units) != ["init", "test", "front", "save", "split", "mapload", "net", "fixture"] or \
            units["init"] != ["*engine/code/init.o", "*engine/res/init_*.o", "*engine/world/init_*.o", "*engine/test/init_*.o",
                              "*engine/snd/init_*.o", "*engine/ui/init_*.o"] or \
            units["fixture"] != ["*fixture.o", "*fixture-more.o"]:
        raise AssertionError("unit fragments were not merged")
    header = (build / "generated/units.h").read_text()
    if "X(fixture)" not in header or "#define B64_UNITS_ENGINE 7u" not in header or "#define B64_UNITS_MAX 32u" not in header:
        raise AssertionError("fragment unit missing from dispatch list")
    # libdragon's tlbcode takes 32 units: the engine's 7 and 25 more fit, 26 do not;
    # a fragment may not extend an engine unit.
    for text, fits, reason in [("".join(f"g{i} *g{i}.o\n" for i in range(25)), True, ""),
                               ("".join(f"g{i} *g{i}.o\n" for i in range(26)), False, "at most 32"),
                               ("init *extra-init.o\n", False, "unit init is the engine's")]:
        (root / "engine/test/many.def").write_text(text)
        result = subprocess.run([sys.executable, ROOT / "engine/code/units.py", ROOT / "engine/code/units.def", build / "many.json",
                                 build / "many.h", root / "engine/test/many.def"], capture_output=True, text=True)
        if (result.returncode == 0) != fits or reason not in result.stderr:
            raise AssertionError(f"code unit fragment rule: {text[:40]!r}")
    (root / "engine/test/extra.def").write_text("invalid-unit! *x.o\n")
    rejected = subprocess.run([sys.executable, ROOT / "engine/code/units.py", ROOT / "engine/code/units.def", build / "bad.json", build / "bad.h", root / "engine/test/extra.def"], capture_output=True, text=True)
    if rejected.returncode == 0 or "invalid code-unit row" not in rejected.stderr:
        raise AssertionError("malformed unit fragment escaped")
    (root / "engine/test/module.mk").unlink()
    make(str(build / "generated/units.h"))
    if list(json.loads((build / "units.json").read_text())) != ["init", "test", "front", "save", "split", "mapload", "net"]:
        raise AssertionError("removed module left stale code units")
print("module fragments PASS (common/host/cart/unit sources, game tree, SDK/libs, ROM files, headers, unit tests, merged/removed units, 32-unit limit, cook wildcard, malformed control)")

#!/usr/bin/env bash
# Compile and run ALL host-side test suites (no devkitPro/libnx required).
#   - test_pctl_gate:     parental-controls gate decision logic (t_5faf9b8f)
#   - test_dialog_layout: dialog geometry containment proof (t_b474c6f7),
#                         extended with the E2 margin/one-line-row proof
#                         (t_799bba28)
#   - text_fit_test:      header/status text-fit guarantees over the longest
#                         real strings (t_799bba28)
#   - site_eh_test:       E-Hentai lo-fi parser (t_45863e40 / C8-fix)
# Needs only a host C++17 compiler. Exits non-zero if any suite fails.
set -euo pipefail
cd "$(dirname "$0")/.."

CXX="${CXX:-}"
if [ -z "$CXX" ]; then
    for c in g++ clang++ c++; do
        if command -v "$c" >/dev/null 2>&1; then CXX="$c"; break; fi
    done
fi
if [ -z "$CXX" ]; then
    echo "error: no C++ compiler found (set CXX=/path/to/compiler)" >&2
    exit 1
fi

# The dialog-layout geometry ships in the Plutonium submodule as a
# ComicNX-maintained patch (tools/apply_plutonium_patch.sh). Make sure the
# submodule is checked out and the patch applied before compiling against
# its headers.
if [ ! -f Plutonium/Plutonium/source/pu/ui/ui_Dialog.cpp ]; then
    echo "Plutonium submodule missing; running git submodule update --init --recursive..." >&2
    git submodule update --init --recursive >/dev/null
fi
bash tools/apply_plutonium_patch.sh

# Relative output path: MSYS-style /tmp paths are not always visible to a
# native Windows linker, while a path relative to the repo root always is.
bindir=".test_host_tests"
rm -rf "$bindir"
mkdir -p "$bindir"
rc=0

echo "== pctl gate logic (t_5faf9b8f) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/test_pctl_gate.cpp -o "$bindir/test_pctl_gate"
"$bindir/test_pctl_gate" || rc=$?

echo "== dialog layout geometry (t_b474c6f7, E2 margin proof t_799bba28) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude -IPlutonium/Plutonium/include \
    tests/test_dialog_layout.cpp -o "$bindir/test_dialog_layout"
"$bindir/test_dialog_layout" || rc=$?

echo "== text fit / header band (t_799bba28) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/text_fit_test.cpp -o "$bindir/text_fit_test"
"$bindir/text_fit_test" tests/fixtures || rc=$?

echo "== site_eh parser suite (t_45863e40) =="
"$CXX" -std=c++17 -Wall -Iinclude -Itests/host_stub \
    tests/site_eh_test.cpp source/site_eh.cpp -o "$bindir/site_eh_test"
"$bindir/site_eh_test" tests/fixtures || rc=$?

echo "== text fit bridge suite: real renderer metric path (t_63fd27a8) =="
# Builds the vendored real chain (pinned FreeType/SDL2 + Plutonium's real
# ttf_Font.cpp/sdl2_CustomTtf.c) and runs the witness THROUGH it. Hard-fails
# when the vendored toolchain (cmake/ninja/pkg-config/network) is missing —
# no silent skip path (tests/README.md documents the requirements).
if ! bash tests/host_bridge/build_bridge.sh "$bindir/text_fit_bridge_test"; then
    echo "bridge suite BUILD FAILED (needs cmake+ninja+pkg-config and network for the pinned vendored downloads)" >&2
    rc=1
else
    "$bindir/text_fit_bridge_test" tests/fixtures || rc=$?
fi

echo "== h0 icon-font audit suite: real renderer metric bridge (t_6cad7efa) =="
# The H0 audit: committed OFL subsets (tests/fixtures/fonts/) sha256-pinned,
# every pinned codepoint covered + measured THROUGH THE BRIDGE at the
# 27 px (row badges/hint bar/status) and 37 px (row title) tiers, including
# baseline pairs and ink bounds. The fontTools cmap precheck for this suite is
# tools/h0_font_subset.py + docs/feature_design_v21.md appendix A.
if ! bash tests/host_bridge/build_bridge.sh "$bindir/h0_font_audit_test" tests/h0_font_audit_test.cpp; then
    echo "h0 audit BUILD FAILED (needs cmake+ninja+pkg-config and the pinned vendored builds)" >&2
    rc=1
else
    "$bindir/h0_font_audit_test" tests/fixtures || rc=$?
fi

rm -rf "$bindir"
if [ "$rc" -ne 0 ]; then
    echo "HOST TESTS FAILED (rc=$rc)" >&2
else
    echo "HOST TESTS: all suites passed"
fi
exit $rc
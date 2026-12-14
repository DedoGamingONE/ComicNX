#!/usr/bin/env bash
# Compile and run ALL host-side test suites (no devkitPro/libnx required).
#   - test_pctl_gate:     parental-controls gate decision logic (t_5faf9b8f)
#   - test_dialog_layout: dialog geometry containment proof (t_b474c6f7),
#                         extended with the E2 margin/one-line-row proof
#                         (t_799bba28)
#   - text_fit_test:      header/status text-fit guarantees over the longest
#                         real strings (t_799bba28)
#   - site_eh_test:       E-Hentai lo-fi parser (t_45863e40 / C8-fix)
#   - persist_test:       shared SD persistence layer: envelope + corruption
#                         policy + ordering/dedupe/cap rules (t_0e256f48)
#   - history_test:       read-history store: record shape + (site, id)
#                         dedupe + record flow + reopen rebuild (t_0e256f48)
#   - searches_test:      saved-search store: record shape + (site, mode,
#                         query) dedupe + record flow + save/open builders
#                         + the listingRequestFor round-trip (t_cc2c8dc8)
#                         + the save-dialog decision: honest commit-outcome
#                         reporting (t_fa86478c)
#   - thumb_policy_test:  G3 listing-thumb cache keying + eligibility /
#                         fallback decisions (t_50b5ae3b)
#   - image_slot_test:    stale-frame guard: the pinned decision table for
#                         every image slot (t_036c9bb4)
#   - touch_input_test:    callback routing, coordinate hit testing, list drags,
#                         and dialog-button hit regions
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

echo "== touch input hit-testing and list gestures =="
"$CXX" -std=c++17 -Wall -Wextra -IPlutonium/Plutonium/include \
    tests/touch_input_test.cpp -o "$bindir/touch_input_test"
"$bindir/touch_input_test" || rc=$?


echo "== dialog layout geometry (t_b474c6f7, E2 margin proof t_799bba28, G4 height pass t_cee55378) =="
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

echo "== download manager pure logic (t_41a1cfee + rework t_5641a061) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub \
    tests/download_test.cpp source/download.cpp source/site_eh.cpp source/persist.cpp -o "$bindir/download_test"
"$bindir/download_test" || rc=$?

echo "== shared persistence layer (t_0e256f48) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude \
    tests/persist_test.cpp source/persist.cpp -o "$bindir/persist_test"
"$bindir/persist_test" tests/fixtures || rc=$?

echo "== history store (t_0e256f48) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub \
    tests/history_test.cpp source/history.cpp source/persist.cpp -o "$bindir/history_test"
"$bindir/history_test" tests/fixtures || rc=$?

echo "== saved-searches store (t_cc2c8dc8) =="
"${CXX}" -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub \
    tests/searches_test.cpp source/searches.cpp source/persist.cpp \
    source/search_path.cpp source/site_eh.cpp -o "$bindir/searches_test"
"$bindir/searches_test" tests/fixtures || rc=$?
echo "== v2.1 UI contracts =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/v21_ui_test.cpp source/v21_ui.cpp -o "$bindir/v21_ui_test"
"$bindir/v21_ui_test" || rc=$?
echo "== v2.2 UI design contract =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/v22_ui_contract_test.cpp source/v22_ui_contract.cpp source/theme_palette.cpp -o "$bindir/v22_ui_contract_test"
"$bindir/v22_ui_contract_test" || rc=$?
echo "== v2.1 hidden credits chord =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/credits_chord_test.cpp source/credits_chord.cpp -o "$bindir/credits_chord_test"
"$bindir/credits_chord_test" || rc=$?
echo "== v2.1 D-pad hold repeat =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/menu_repeat_test.cpp -o "$bindir/menu_repeat_test"
"$bindir/menu_repeat_test" || rc=$?
echo "== v2.1 SD asset manifest =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/assets_manifest_test.cpp source/assets_manifest.cpp -o "$bindir/assets_manifest_test"
"$bindir/assets_manifest_test" || rc=$?
echo "== easter-egg trigger and touch overscroll contracts =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/easter_egg_triggers_test.cpp source/easter_egg_triggers.cpp source/assets_manifest.cpp -o "$bindir/easter_egg_triggers_test"
"$bindir/easter_egg_triggers_test" || rc=$?
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/easter_egg_route_test.cpp source/easter_egg_triggers.cpp -o "$bindir/easter_egg_route_test"
"$bindir/easter_egg_route_test" || rc=$?
echo "== easter asset fixture and reveal presentation contracts =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/easter_asset_behavior_test.cpp source/assets_manifest.cpp source/easter_egg_triggers.cpp -o "$bindir/easter_asset_behavior_test"
"$bindir/easter_asset_behavior_test" || rc=$?
echo "== v2.1 theme palette and contrast =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/theme_palette_test.cpp source/theme_palette.cpp -o "$bindir/theme_palette_test"
"$bindir/theme_palette_test" || rc=$?
echo "== v2.1 persisted settings =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/app_settings_test.cpp source/app_settings.cpp source/persist.cpp -o "$bindir/app_settings_test"
"$bindir/app_settings_test" || rc=$?
echo "== thumb policy: listing-thumb keying + eligibility (t_50b5ae3b) =="
"$CXX" -std=c++17 -Wall -Iinclude -Itests/host_stub \
    tests/thumb_policy_test.cpp source/thumb_policy.cpp source/site_eh.cpp source/search_path.cpp \
    -o "$bindir/thumb_policy_test"
"$bindir/thumb_policy_test" tests/fixtures || rc=$?

echo "== image-slot stale-frame guard (t_036c9bb4) =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude \
    tests/image_slot_test.cpp source/image_slot.cpp -o "$bindir/image_slot_test"
"$bindir/image_slot_test" || rc=$?

echo "== asynchronous network queue and reader prefetch =="
"$CXX" -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub \
    tests/net_queue_test.cpp source/net_queue.cpp source/search_path.cpp source/site_eh.cpp \
    -o "$bindir/net_queue_test"
"$bindir/net_queue_test" || rc=$?
"$CXX" -std=c++17 -Wall -Wextra -Iinclude \
    tests/reader_prefetch_test.cpp -o "$bindir/reader_prefetch_test"
"$bindir/reader_prefetch_test" || rc=$?
"$CXX" -std=c++17 -Wall -Wextra -Iinclude \
    tests/reader_prefetch_lifecycle_test.cpp -o "$bindir/reader_prefetch_lifecycle_test"
"$bindir/reader_prefetch_lifecycle_test" || rc=$?
"$CXX" -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub \
    tests/reader_prefetch_queue_test.cpp source/net_queue.cpp source/search_path.cpp source/site_eh.cpp \
    -o "$bindir/reader_prefetch_queue_test"
"$bindir/reader_prefetch_queue_test" || rc=$?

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
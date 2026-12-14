#!/usr/bin/env bash
# Apply the ComicNX-maintained patches to the pinned Plutonium submodule.
#
# The Plutonium submodule stays pinned at the upstream commit (XorTroll/
# Plutonium); the patches below are build inputs tracked in THIS repo, so a
# fresh clone + `git submodule update --init` + `make` reproduces the patched
# library without forking Plutonium or moving the gitlink.
#
# Called by:
#   - the top-level Makefile (before building libpu)
#   - tests/run_host_tests.sh (before compiling host tests that include the
#     patched Plutonium headers, e.g. pu/ui/ui_DialogLayout.hpp)
#
# Idempotent: detects an already-applied patch via its marker comment. A tree
# carrying an OLDER revision of the patch (an E2-era or D2-era marker without
# the current G4-rework marker) is reset to the pinned submodule state before
# the current patch is applied, so upgrades can never mix patch revisions.
# Line endings: the patch is a git diff of CRLF blobs (i/crlf), so it applies
# as-is to CRLF checkouts; --ignore-space-at-eol covers LF checkouts. git
# apply needs the patch path ABSOLUTE because `git -C Plutonium` changes the
# working directory (MSYS path conversion is disabled on this host).
set -euo pipefail

repo_root="$(cd "$(dirname "$0")/.." && pwd)"
repo_root_native="$(cd "$(dirname "$0")/.." && pwd -W 2>/dev/null || pwd)"
cd "$repo_root"

marker_current="comicnx-g4rework-patch"
marker_stale_e2="comicnx-e2-patch"
marker_stale_d2="comicnx-d2-patch"
target="Plutonium/Plutonium/source/pu/ui/ui_Dialog.cpp"
patch_file="patches/plutonium-dialog-surface-size.patch"
patch_native="$repo_root_native/$patch_file"

if [ ! -f "$target" ]; then
    echo "error: Plutonium submodule not checked out ($target missing)." >&2
    echo "hint:  git submodule update --init --recursive" >&2
    exit 1
fi

base_already=0
if grep -q "$marker_current" "$target"; then
    base_already=1
fi

if [ "$base_already" -eq 0 ]; then
    if [ ! -f "$patch_file" ]; then
        echo "error: missing $patch_file" >&2
        exit 1
    fi

# E2 (t_799bba28): reset files touched by an older patch revision so the
# current one applies to the pristine pinned state (re-applying over a
# patched tree would fail or mix geometries). G4 rework (t_cee55378): the
# current revision is marked comicnx-g4rework-patch; an E2-era or D2-era
# tree is stale and gets reset the same way.
if grep -q "$marker_stale_e2" "$target" || grep -q "$marker_stale_d2" "$target"; then
    echo "stale patch revision detected; resetting Plutonium submodule files..."
    if git -C Plutonium rev-parse --git-dir >/dev/null 2>&1; then
        git -C Plutonium checkout -- \
            Plutonium/include/pu/ui/render/render_Renderer.hpp \
            Plutonium/include/pu/ui/ui_Application.hpp \
            Plutonium/include/pu/ui/ui_Dialog.hpp \
            Plutonium/source/pu/ui/ui_Dialog.cpp 2>/dev/null || true
    fi
    rm -f Plutonium/Plutonium/include/pu/ui/ui_DialogLayout.hpp
fi

applied=0
if git -C Plutonium rev-parse --git-dir >/dev/null 2>&1; then
    if git -C Plutonium apply "$patch_native"; then
        applied=1
    elif git -C Plutonium apply --ignore-whitespace --whitespace=nowarn "$patch_native"; then
        applied=1
    fi
fi
if [ "$applied" -eq 0 ]; then
    # last resort: GNU patch
    patch -p1 -d Plutonium --no-backup-if-mismatch < "$patch_file"
fi

grep -q "$marker_current" "$target" || { echo "error: $patch_file did not apply cleanly" >&2; exit 1; }
echo "applied $patch_file to the Plutonium submodule (marker: $marker_current)"
fi

theme_marker="comicnx-theme-focus-ring-patch"
theme_patch_file="patches/plutonium-theme-focus-ring.patch"
theme_patch_native="$repo_root_native/$theme_patch_file"
if ! grep -q "$theme_marker" "$target"; then
    if [ ! -f "$theme_patch_file" ]; then
        echo "error: missing $theme_patch_file" >&2
        exit 1
    fi
    applied_theme=0
    if git -C Plutonium rev-parse --git-dir >/dev/null 2>&1; then
        if git -C Plutonium apply "$theme_patch_native"; then
            applied_theme=1
        elif git -C Plutonium apply --ignore-whitespace --whitespace=nowarn "$theme_patch_native"; then
            applied_theme=1
        fi
    fi
    if [ "$applied_theme" -eq 0 ]; then
        patch -p1 -d Plutonium --no-backup-if-mismatch < "$theme_patch_file"
    fi
    grep -q "$theme_marker" "$target" || { echo "error: $theme_patch_file did not apply cleanly" >&2; exit 1; }
    echo "applied $theme_patch_file to the Plutonium submodule (marker: $theme_marker)"
fi

touch_marker="comicnx-touch-input-patch"
touch_target="Plutonium/Plutonium/include/pu/ui/ui_TouchInput.hpp"
touch_patch="patches/plutonium-touch-input.patch"
touch_patch_native="$repo_root_native/$touch_patch"
if ! grep -q "$touch_marker" "$touch_target" 2>/dev/null; then
    if [ ! -f "$touch_patch" ]; then
        echo "error: missing $touch_patch" >&2
        exit 1
    fi

    touch_applied=0
    if git -C Plutonium rev-parse --git-dir >/dev/null 2>&1; then
        if git -C Plutonium apply "$touch_patch_native"; then
            touch_applied=1
        elif git -C Plutonium apply --ignore-whitespace --whitespace=nowarn "$touch_patch_native"; then
            touch_applied=1
        fi
    fi
    if [ "$touch_applied" -eq 0 ]; then
        patch -p1 -d Plutonium --no-backup-if-mismatch < "$touch_patch"
    fi

    grep -q "$touch_marker" "$touch_target" || { echo "error: $touch_patch did not apply cleanly" >&2; exit 1; }
    echo "applied $touch_patch to the Plutonium submodule (marker: $touch_marker)"
fi

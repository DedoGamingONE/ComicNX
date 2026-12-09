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
# Idempotent: detects an already-applied patch via its marker comment.
# Line endings: the patch is a git diff of CRLF blobs (i/crlf), so it applies
# as-is to CRLF checkouts; --ignore-space-at-eol covers LF checkouts. git
# apply needs the patch path ABSOLUTE because `git -C Plutonium` changes the
# working directory (MSYS path conversion is disabled on this host).
set -euo pipefail

repo_root="$(cd "$(dirname "$0")/.." && pwd)"
repo_root_native="$(cd "$(dirname "$0")/.." && pwd -W 2>/dev/null || pwd)"
cd "$repo_root"

marker="comicnx-d2-patch"
target="Plutonium/Plutonium/source/pu/ui/ui_Dialog.cpp"
patch_file="patches/plutonium-dialog-surface-size.patch"
patch_native="$repo_root_native/$patch_file"

if [ ! -f "$target" ]; then
    echo "error: Plutonium submodule not checked out ($target missing)." >&2
    echo "hint:  git submodule update --init --recursive" >&2
    exit 1
fi

if grep -q "$marker" "$target"; then
    exit 0
fi

if [ ! -f "$patch_file" ]; then
    echo "error: missing $patch_file" >&2
    exit 1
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

grep -q "$marker" "$target" || { echo "error: $patch_file did not apply cleanly" >&2; exit 1; }
echo "applied $patch_file to the Plutonium submodule (marker: $marker)"
#!/usr/bin/env bash
# F1 gate correction (t_63fd27a8): build the host-side renderer-metric bridge
# binary for tests/text_fit_bridge_test.cpp.
#
# WHY THIS EXISTS: the witness must MEASURE through the repo's real renderer
# font-metric chain — pu::ui::render::GetTextWidth -> GetTextDimensions ->
# pu::ttf::Font -> SDL_ttf -> FreeType — on the pinned analogue font binaries,
# not through fontTools side tables. The on-device chain is Plutonium's own
# vendored sources:
#   Plutonium/Plutonium/source/pu/sdl2/sdl2_CustomTtf.c  (vendored SDL2_ttf
#       layer incl. the TTF_CppWrap_* cpp-wrap; real FreeType underneath)
#   Plutonium/Plutonium/source/pu/ttf/ttf_Font.cpp       (pu::ttf::Font)
# compiled verbatim on the host against REAL upstream builds of the same
# pinned versions the devkitPro portlibs use for Switch (devkitPro
# pacman-packages switch PKGBUILDs, consulted 2026-12-11):
#   SDL2       2.28.5  sha256 332cb37d0be20cb9541739c61f79bae5a477427d79ae85e352089afdaf6666e4
#   freetype   2.13.3  sha256 0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289
# Both are built static into $BRIDGE_VENDOR_DIR/prefix (first run downloads;
# pins are verified before any build starts — a pin mismatch is a hard fail).
# FreeType compression backends (zlib/bzip2/png/harfbuzz/brotli) are disabled
# in the host build; the pinned .ttf fixtures contain no compressed streams,
# so glyph metrics are unaffected.
#
# Only these host-environment elements are shimmed, never faked:
#   tests/host_bridge/shim/switch.h            — libnx typedefs (u8/u32/...)
#   tests/host_bridge/shim/SDL2/*              — compile-only stand-ins for
#     sdl2_Types.hpp includes whose libraries are not on the host link line
#     (no symbols from them are referenced by the compiled chain).
# Everything else — FreeType, SDL2 core RWops, Plutonium ttf_Font.cpp /
# sdl2_CustomTtf.c — is the real code executing the metric calls.
#
# Compiler/toolchain: any C/C++ compiler + cmake + ninja + pkg-config on PATH;
# on this host the defaults are the MSYS2 UCRT64 gcc/g++ (the MSYS base shell
# has no g++), with cmake/ninja from a uv-managed venv in $BRIDGE_VENDOR_DIR.
#
# Usage: bash tests/host_bridge/build_bridge.sh [output-exe-path] [test-source-file]
#   test-source-file defaults to tests/text_fit_bridge_test.cpp; any test
#   built as (own main + the verbatim registry mirror) against the real chain
#   can be passed, e.g. tests/h0_font_audit_test.cpp (t_6cad7efa).
set -euo pipefail
cd "$(dirname "$0")/../.."
REPO="$PWD"

VENDOR="${BRIDGE_VENDOR_DIR:-$REPO/.bridge_vendor}"
mkdir -p "$VENDOR"

CC_BIN="${CXX:-g++}"; command -v "$CC_BIN" >/dev/null 2>&1 || CC_BIN=/c/msys64/ucrt64/bin/g++.exe
CC_C="${CC:-gcc}";   command -v "$CC_C"   >/dev/null 2>&1 || CC_C=/c/msys64/ucrt64/bin/gcc.exe
CMAKE_BIN="${CMAKE:-cmake}"; command -v "$CMAKE_BIN" >/dev/null 2>&1 || CMAKE_BIN="$VENDOR/bvenv/Scripts/cmake.exe"
NINJA_BIN="${NINJA:-ninja}"; command -v "$NINJA_BIN" >/dev/null 2>&1 || NINJA_BIN="$VENDOR/bvenv/Scripts/ninja.exe"
PKGCONFIG_BIN="${PKGCONFIG:-pkg-config}"; command -v "$PKGCONFIG_BIN" >/dev/null 2>&1 || PKGCONFIG_BIN=/c/msys64/ucrt64/bin/pkgconf.exe
if [ ! -x "$CMAKE_BIN" ] && command -v uv >/dev/null 2>&1; then # bootstrap cmake+ninja via uv wheels
    uv venv "$VENDOR/bvenv" >/dev/null 2>&1
    uv pip install --python "$VENDOR/bvenv/Scripts/python.exe" cmake ninja >/dev/null 2>&1
fi
for t in "$CC_BIN" "$CC_C" "$CMAKE_BIN" "$NINJA_BIN" ; do
    [ -x "$t" ] || [ -x "$(command -v "$t" || true)" ] || { echo "build_bridge: missing tool: $t" >&2; exit 1; }
done
# native-path form for the Windows cmake (pip-wheel cmake cannot parse /c/...)
npath() { cygpath -m "$1" 2>/dev/null || echo "$1"; } # -m = windows drive with FORWARD slashes (pkgconf/gmake on this host reject backslash forms)
CC_C_NATIVE=$(npath "$CC_C")
VENDOR_NATIVE=$(npath "$VENDOR")

fetch_verify() { # name url sha256
    local f="$VENDOR/$1"
    if [ ! -f "$f" ]; then
        echo "build_bridge: downloading $1"
        curl -fsSL -o "$f" "$2"
    fi
    echo "$3  $f" | sha256sum -c - >/dev/null
}

build_static() { # srcdir extra-cmake-args...
    local src="$1"; shift
    if [ ! -f "$VENDOR/prefix/lib/pkgconfig/$(basename "$src" | sed 's/-.*//;s/^SDL2$/sdl2/;s/^freetype$/freetype2/').pc" ] && \
       [ ! -e "$VENDOR/$(basename "$src").built" ]; then
        "$CMAKE_BIN" -S "$(npath "$VENDOR/$src")" -B "$(npath "$VENDOR/build-$(basename "$src")")" -G Ninja \
            -DCMAKE_C_COMPILER="$CC_C_NATIVE" -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_INSTALL_PREFIX="$(npath "$VENDOR/prefix")" "$@" >/dev/null
        "$CMAKE_BIN" --build "$(npath "$VENDOR/build-$(basename "$src")")" >/dev/null
        "$CMAKE_BIN" --install "$(npath "$VENDOR/build-$(basename "$src")")" >/dev/null
        touch "$VENDOR/$(basename "$src").built"
    fi
}

fetch_verify SDL2-2.28.5.tar.gz \
    "https://libsdl.org/release/SDL2-2.28.5.tar.gz" \
    "332cb37d0be20cb9541739c61f79bae5a477427d79ae85e352089afdaf6666e4"
fetch_verify freetype-2.13.3.tar.xz \
    "https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz" \
    "0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289"

[ -d "$VENDOR/SDL2-2.28.5" ]     || tar xzf "$VENDOR/SDL2-2.28.5.tar.gz"     -C "$VENDOR"
[ -d "$VENDOR/freetype-2.13.3" ] || tar xJf "$VENDOR/freetype-2.13.3.tar.xz" -C "$VENDOR"

build_static freetype-2.13.3 -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON \
    -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON
build_static SDL2-2.28.5 -DSDL_STATIC=ON -DSDL_SHARED=OFF -DSDL_TEST=OFF

OUT="${1:-$REPO/.test_host_tests/text_fit_bridge_test}"
TEST_SRC="${2:-tests/text_fit_bridge_test.cpp}"
mkdir -p "$(dirname "$OUT")"
export PKG_CONFIG_PATH="$(npath "$VENDOR")/prefix/lib/pkgconfig"
"$CC_BIN" -std=c++17 -Wall -Wextra \
    -I tests/host_bridge/shim \
    -I include \
    -I Plutonium/Plutonium/include \
    -I "$VENDOR_NATIVE/prefix/include" \
    -I "$VENDOR_NATIVE/prefix/include/freetype2" \
    "$TEST_SRC" \
    Plutonium/Plutonium/source/pu/ttf/ttf_Font.cpp \
    Plutonium/Plutonium/source/pu/sdl2/sdl2_CustomTtf.c \
    -o "$OUT" \
    $($PKGCONFIG_BIN --static --cflags --libs sdl2 freetype2) # must stay UNQUOTED: word-split into separate compiler args
echo "build_bridge: built $OUT"

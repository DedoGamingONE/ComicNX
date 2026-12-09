#!/usr/bin/env bash
# Compile and run the host-side pctl gate logic tests (card t_5faf9b8f).
# Needs only a host C++17 compiler - no devkitPro/libnx required.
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

# Relative output path: MSYS-style /tmp paths are not always visible to a
# native Windows linker, while a path relative to the repo root always is.
bindir=".test_host_tests"
rm -rf "$bindir"
mkdir -p "$bindir"
out="$bindir/test_pctl_gate"
"$CXX" -std=c++17 -Wall -Wextra -Iinclude tests/test_pctl_gate.cpp -o "$out"
rc=0
"$out" || rc=$?
rm -rf "$bindir"
exit $rc
#!/usr/bin/env bash
# Builds bootleg. `tools/build.sh` cross-compiles the 32-bit Windows plugin into build/win/;
# `tools/build.sh test` builds and runs the core's unit tests on this machine.
#
# Needs: clang-cl, lld-link, llvm-lib, cmake, ninja, an xwin-unpacked 32-bit MSVC CRT and Windows SDK
# (XWIN_DIR), and Ashita v4's plugin SDK (ASHITA_SDK). Both can be set in the environment or in local/build.env.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=/dev/null
[[ -f "$root/local/build.env" ]] && source "$root/local/build.env"
export XWIN_DIR ASHITA_SDK

case "${1:-}" in
  test)
    cmake -S "$root" -B "$root/build/host" -G Ninja -DBOOTLEG_HOST_TESTS=ON -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -Wall -Wextra" >/dev/null
    cmake --build "$root/build/host"
    "$root/build/host/core_tests"
    ;;
  "")
    : "${XWIN_DIR:?set XWIN_DIR to the xwin-unpacked MSVC CRT and SDK}"
    : "${ASHITA_SDK:?set ASHITA_SDK to Ashita v4s plugins/sdk directory}"
    cmake -S "$root" -B "$root/build/win" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DCMAKE_TOOLCHAIN_FILE="$root/cmake/clang-cl-x86.cmake" -DXWIN_DIR="$XWIN_DIR" -DASHITA_SDK="$ASHITA_SDK" >/dev/null
    cmake --build "$root/build/win"
    echo "built $root/build/win/bootleg.dll"
    ;;
  *) echo "usage: tools/build.sh [test]" >&2; exit 2 ;;
esac

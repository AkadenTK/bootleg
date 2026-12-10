#!/usr/bin/env bash
# Builds bootleg.
#
#   tools/build.sh            cross-compile both 32-bit Windows DLLs into build/win/
#   tools/build.sh test       build and run the core's unit tests on this machine (no game, no Windows)
#   tools/build.sh package    build, then zip the Ashita and Windower packages into dist/
#
# The Windows build needs clang-cl, lld-link, llvm-lib, llvm-rc, cmake and ninja, an xwin-unpacked 32-bit MSVC CRT and
# Windows SDK (XWIN_DIR), and Ashita v4's plugin SDK (ASHITA_SDK). tools/fetch-deps.sh downloads both and writes
# local/build.env, which this script reads; the environment can set them instead.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=/dev/null
[[ -f "$root/local/build.env" ]] && source "$root/local/build.env"
version="$(head -n1 "$root/VERSION")"

build_win() {
  : "${XWIN_DIR:?set XWIN_DIR to the xwin-unpacked MSVC CRT and SDK (tools/fetch-deps.sh)}"
  : "${ASHITA_SDK:?set ASHITA_SDK to Ashita v4s plugins/sdk directory (tools/fetch-deps.sh)}"
  cmake -S "$root" -B "$root/build/win" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_TOOLCHAIN_FILE="$root/cmake/clang-cl-x86.cmake" -DXWIN_DIR="$XWIN_DIR" -DASHITA_SDK="$ASHITA_SDK" >/dev/null
  cmake --build "$root/build/win"
  echo "built bootleg $version: $root/build/win/bootleg.dll, $root/build/win/bootleg_native.dll"
}

# Stages one package directory and zips it as dist/<name>.zip: README, LICENSE and CHANGELOG go to <docs dir>, then
# each (source, destination) pair. The zip's layout mirrors the client's install directory, so it unpacks straight
# into Ashita's or Windower's folder.
#   package <name> <docs dir> [<source> <destination>]...
package() {
  local name="$1" stage="$root/build/package/$1" docs="$2"
  shift 2
  rm -rf "${stage:?}"
  mkdir -p "$stage/$docs"
  cp "$root/README.md" "$root/LICENSE" "$root/CHANGELOG.md" "$stage/$docs/"
  while (($#)); do
    mkdir -p "$stage/$(dirname "$2")"
    cp "$1" "$stage/$2"
    shift 2
  done
  mkdir -p "$root/dist"
  rm -f "$root/dist/$name.zip"
  (cd "$stage" && cmake -E tar cf "$root/dist/$name.zip" --format=zip -- *)
  echo "packaged $root/dist/$name.zip"
}

case "${1:-}" in
  test)
    cmake -S "$root" -B "$root/build/host" -G Ninja -DBOOTLEG_HOST_TESTS=ON -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Werror" >/dev/null
    cmake --build "$root/build/host"
    "$root/build/host/core_tests"
    ;;
  "")
    build_win
    ;;
  package)
    build_win
    package "bootleg-ashita-$version" docs/bootleg "$root/build/win/bootleg.dll" plugins/bootleg.dll
    package "bootleg-windower-$version" addons/bootleg \
      "$root/src/windower/addon/bootleg.lua" addons/bootleg/bootleg.lua \
      "$root/build/win/bootleg_native.dll" addons/bootleg/bootleg_native.dll
    ;;
  *)
    echo "usage: tools/build.sh [test|package]" >&2
    exit 2
    ;;
esac

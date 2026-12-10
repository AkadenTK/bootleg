#!/usr/bin/env bash
# Checks formatting and lint for every language in the repository. CI runs this; run it before pushing.
#
#   tools/lint.sh        check only (exits 1 on any problem)
#   tools/lint.sh fix    rewrite files in place where a formatter can
#
# Needs on PATH: clang-format 19, stylua 2.6, selene 0.33, ruff 0.11, shellcheck. Without a global install,
# `uvx clang-format@19.1.7` and `uvx ruff@0.11.13` work; stylua and selene have release binaries on GitHub.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

fix=0
case "${1:-}" in
  fix) fix=1 ;;
  "") ;;
  *) echo "usage: tools/lint.sh [fix]" >&2; exit 2 ;;
esac

mapfile -t cpp < <(git ls-files '*.cpp' '*.h')
mapfile -t lua < <(git ls-files '*.lua')
mapfile -t sh < <(git ls-files '*.sh')

status=0
run() {
  echo "+ $*"
  "$@" || status=1
}

if ((fix)); then
  run clang-format -i "${cpp[@]}"
  run stylua "${lua[@]}"
  run ruff format tools
  run ruff check --fix tools
else
  run clang-format --dry-run --Werror "${cpp[@]}"
  run stylua --check "${lua[@]}"
  run ruff format --check tools
  run ruff check tools
fi
run selene "${lua[@]}"
run shellcheck "${sh[@]}"
exit $status

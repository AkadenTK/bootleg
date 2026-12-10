#!/usr/bin/env bash
# Prints the CHANGELOG.md section for a release tag, after checking that the tag matches the VERSION file.
#
#   tools/release-notes.sh v0.8.0
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
tag="${1:?usage: tools/release-notes.sh vX.Y.Z}"
version="$(head -n1 "$root/VERSION")"

if [[ "$tag" != "v$version" ]]; then
  echo "tag $tag does not match VERSION ($version)" >&2
  exit 1
fi
notes="$(awk -v v="$version" '
  /^## \[/ { if (on) exit; on = index($0, "## [" v "]") == 1; next }
  on' "$root/CHANGELOG.md")"
if [[ -z "${notes//[[:space:]]/}" ]]; then
  echo "CHANGELOG.md has no section for $version" >&2
  exit 1
fi
printf '%s\n' "$notes"

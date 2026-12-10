#!/usr/bin/env bash
# Downloads what the Windows build needs into local/ (ignored by git) and writes local/build.env for tools/build.sh:
#
#   - xwin, which downloads Microsoft's 32-bit MSVC CRT and Windows SDK and unpacks them into local/xwin-x86.
#     They are Microsoft's, under Microsoft's license; pass --accept-microsoft-license to agree to it
#     (https://go.microsoft.com/fwlink/?LinkId=2086102). About 1 GB is downloaded.
#   - Ashita v4's plugin SDK (plugins/sdk of github.com/AshitaXI/Ashita-v4beta) at the commit bootleg is built
#     against, into local/ashita.
#
#   tools/fetch-deps.sh --accept-microsoft-license
#
# Linux x86-64 only. Needs curl, tar and git.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
local_dir="$root/local"

xwin_version=0.10.0
ashita_repo=https://github.com/AshitaXI/Ashita-v4beta.git
ashita_commit=3aabfee2275e982382c47907002d35641d03da23 # Ashita v4.3.1.2, plugin interface 4.30

if [[ "${1:-}" != --accept-microsoft-license ]]; then
  sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
  exit 2
fi
mkdir -p "$local_dir"

xwin_dir="$local_dir/xwin-x86"
if [[ -d "$xwin_dir/crt/lib/x86" ]]; then
  echo "xwin-x86: already there"
else
  xwin_pkg="xwin-$xwin_version-x86_64-unknown-linux-musl"
  curl -fsSL "https://github.com/Jake-Shadle/xwin/releases/download/$xwin_version/$xwin_pkg.tar.gz" |
    tar xz -C "$local_dir"
  "$local_dir/$xwin_pkg/xwin" --accept-license --arch x86 --cache-dir "$local_dir/xwin-cache" \
    splat --output "$xwin_dir"
  rm -rf "${local_dir:?}/xwin-cache" "${local_dir:?}/$xwin_pkg"
fi

ashita_dir="$local_dir/ashita"
if [[ "$(git -C "$ashita_dir" rev-parse HEAD 2>/dev/null)" == "$ashita_commit" ]]; then
  echo "ashita: already at $ashita_commit"
else
  rm -rf "$ashita_dir"
  git init -q "$ashita_dir"
  git -C "$ashita_dir" remote add origin "$ashita_repo"
  git -C "$ashita_dir" sparse-checkout set plugins/sdk
  git -C "$ashita_dir" fetch -q --depth 1 --filter=blob:none origin "$ashita_commit"
  git -C "$ashita_dir" checkout -q FETCH_HEAD
fi

if [[ -f "$local_dir/build.env" ]]; then
  echo "local/build.env exists; left as it is"
else
  # shellcheck disable=SC2016 # build.sh expands $root when it sources the file
  printf 'XWIN_DIR=%s\nASHITA_SDK=%s\n' '"$root/local/xwin-x86"' '"$root/local/ashita/plugins/sdk"' \
    >"$local_dir/build.env"
  echo "wrote local/build.env"
fi

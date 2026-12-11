#!/usr/bin/env bash
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
# Upload one helper program to update.aestra.studio/tools/ (FD-105: DeepFilterNet's deep-filter, downloaded on first
# use). The app pins each file's SHA-256 in its own code, so this checks the file against that pin first and refuses to
# upload anything else. Uploading is the owner's step; nothing runs this automatically.
#
#   publish_tool.sh <tool> <version> <file> <expected sha256>
#   publish_tool.sh deep-filter 0.5.6 ./deep-filter-0.5.6-x86_64-unknown-linux-musl \
#       70775e251eee44c0f2451a1e833326cf8bcbbe304d3e7cd12851e6fce72ef7da
#
# Environment: AESTRA_UPDATE_UPLOAD_KEY (the Worker's UPLOAD_KEY). AESTRA_UPDATE_BASE overrides the host (tests only).
set -euo pipefail

tool=${1:?tool, e.g. deep-filter}; version=${2:?version, e.g. 0.5.6}; file=${3:?file}; want=${4:?expected sha256}
base=${AESTRA_UPDATE_BASE:-https://update.aestra.studio}
: "${AESTRA_UPDATE_UPLOAD_KEY:?set AESTRA_UPDATE_UPLOAD_KEY}"

[[ $tool =~ ^[a-z0-9][a-z0-9-]{0,63}$ ]] || { echo "bad tool name: $tool" >&2; exit 2; }
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "bad version: $version" >&2; exit 2; }
[ -f "$file" ] || { echo "no such file: $file" >&2; exit 2; }
name=$(basename "$file")
[[ $name =~ ^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$ ]] || { echo "unsafe file name: $name" >&2; exit 2; }

got=$(sha256sum "$file" | cut -d' ' -f1)
if [ "$got" != "$want" ]; then
  echo "refusing to upload: $name hashes to $got, the app pins $want" >&2
  exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
code=$(curl -sS -o "$work/reply" -w '%{http_code}' --retry 3 --max-time 900 -X PUT \
  -H "Authorization: Bearer $AESTRA_UPDATE_UPLOAD_KEY" --data-binary "@$file" "$base/tools/$tool/$version/$name")
if [ "$code" != 200 ]; then echo "upload failed: HTTP $code $(cat "$work/reply")" >&2; exit 1; fi

# Read it back from the public path and compare, so a good upload is proven, not assumed.
back=$(curl -sS --retry 3 --max-time 900 "$base/tools/$tool/$version/$name" | sha256sum | cut -d' ' -f1)
[ "$back" = "$want" ] || { echo "uploaded, but the public copy hashes to $back" >&2; exit 1; }
echo "published $tool $version/$name ($want)"

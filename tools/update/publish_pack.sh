#!/usr/bin/env bash
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
# Upload one content pack to update.aestra.studio/packs/ (Source/App/ContentPack.h: the demo song, later kits). The app
# pins each pack's SHA-256, so this checks the file against it first. A pack is published once: different bytes need a
# new version. Uploading is the owner's step; nothing runs this automatically.
#
#   publish_pack.sh <pack> <version> <file> <expected sha256>
#
# Environment: AESTRA_UPDATE_UPLOAD_KEY (the Worker's UPLOAD_KEY). AESTRA_UPDATE_BASE overrides the host (tests only).
set -euo pipefail

pack=${1:?pack, e.g. red-sunflower}; version=${2:?version, e.g. 1.0.0}; file=${3:?file}; want=${4:?expected sha256}
base=${AESTRA_UPDATE_BASE:-https://update.aestra.studio}
: "${AESTRA_UPDATE_UPLOAD_KEY:?set AESTRA_UPDATE_UPLOAD_KEY}"

[[ $pack =~ ^[a-z0-9][a-z0-9-]{0,63}$ ]] || { echo "bad pack name: $pack" >&2; exit 2; }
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
  -H "Authorization: Bearer $AESTRA_UPDATE_UPLOAD_KEY" -H "x-aestra-sha256: $want" --data-binary "@$file" "$base/packs/$pack/$version/$name")
if [ "$code" != 200 ]; then echo "upload failed: HTTP $code $(cat "$work/reply")" >&2; exit 1; fi

# Read it back from the public path and compare, so a good upload is proven, not assumed.
back=$(curl -sS --retry 3 --max-time 900 "$base/packs/$pack/$version/$name" | sha256sum | cut -d' ' -f1)
[ "$back" = "$want" ] || { echo "uploaded, but the public copy hashes to $back" >&2; exit 1; }
echo "published $pack $version/$name ($want)"

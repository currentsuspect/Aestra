#!/usr/bin/env bash
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
# Publish the installer people download from the website: upload it to the public `stable` channel, then name it in
# stable/<platform>/installer.json. update.aestra.studio/download/<windows|linux> redirects to whatever that file
# names, so the website's buttons never change. The Worker refuses a pointer whose installer is not there yet, so the
# order matters and a half-finished upload never goes live.
#
#   publish_installer.sh <platform: windows-x64|linux-x64> <version> <installer file>
#
#   windows-x64  Aestra-<version>-windows-x64-setup.exe   (Inno Setup, from the Beta Installer workflow)
#   linux-x64    Aestra-<version>-linux-x64.AppImage
#
# Environment: AESTRA_UPDATE_UPLOAD_KEY (the Worker's UPLOAD_KEY). AESTRA_ROLLBACK=1 lets the links go back to an
# older version on purpose; without it the Worker refuses a pointer older than the live one (a stale re-run). Installers are not update packages: the app never
# fetches them, so they carry no signed feed. The in-app update package goes out with publish.sh, as before.
set -euo pipefail

platform=${1:?platform}; version=${2:?version}; installer=${3:?installer file}
base=${AESTRA_UPDATE_BASE:-https://update.aestra.studio}
: "${AESTRA_UPDATE_UPLOAD_KEY:?}"

if ! printf '%s' "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$'; then
  echo "not a version: $version" >&2; exit 1
fi
case "$platform" in
  windows-x64) expected="Aestra-$version-windows-x64-setup.exe" ;;
  linux-x64)   expected="Aestra-$version-linux-x64.AppImage" ;;
  *) echo "no public installer for $platform" >&2; exit 1 ;;
esac
name=$(basename "$installer")
if [ "$name" != "$expected" ]; then echo "expected $expected, got $name" >&2; exit 1; fi
[ -s "$installer" ] || { echo "no file at $installer" >&2; exit 1; }

size=$(wc -c < "$installer" | tr -d ' ')
sha256=$(sha256sum "$installer" | cut -d' ' -f1)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
printf '{"schema":1,"version":"%s","file":"%s","size":%s,"sha256":"%s"}' "$version" "$name" "$size" "$sha256" > "$work/installer.json"

rollback=(); [ "${AESTRA_ROLLBACK:-}" = 1 ] && rollback=(-H "x-aestra-rollback: 1")
put() { # <local file> <remote name>; R2 checks the bytes against the SHA-256 sent with them
  local code
  code=$(curl -sS -o "$work/reply" -w '%{http_code}' --retry 3 --max-time 600 -X PUT \
    -H "Authorization: Bearer $AESTRA_UPDATE_UPLOAD_KEY" -H "x-aestra-sha256: $(sha256sum "$1" | cut -d' ' -f1)" \
    "${rollback[@]}" --data-binary "@$1" "$base/stable/$platform/$2")
  if [ "$code" != 200 ]; then echo "upload of $2 failed: HTTP $code $(cat "$work/reply")" >&2; exit 1; fi
}
put "$installer" "$name"
put "$work/installer.json" installer.json
echo "published $name ($size bytes, sha256 $sha256); $base/download/${platform%-x64} now serves it"

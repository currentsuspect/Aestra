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
# Environment: AESTRA_UPDATE_UPLOAD_KEY (the Worker's UPLOAD_KEY), AESTRA_UPDATE_SIGNING_KEY (Ed25519 seed, hex: the
# pointer is signed like the update feed, and the Worker refuses one it cannot verify), AESTRA_UPDATE_PUBLIC_KEY
# (optional: the signature is checked against it before anything is uploaded). AESTRA_ROLLBACK=1 moves the links back
# to an older version on purpose: the signed pointer then names the live pointer it replaces (version and signature),
# and the Worker takes it only over that exact pointer and only for an hour. Every pointer carries signed_at, so each
# publish is a new pointer and a used rollback cannot be replayed. Without it the Worker refuses a pointer older
# than the live one (a stale re-run). Installers are not update packages: the app never fetches them, so they carry
# no signed feed. AESTRA_FILE_ONLY=1 uploads the installer and stops: a test build gets its own link, and the public
# links stay where they are (no signing key needed). The in-app update package goes out with publish.sh, as before.
set -euo pipefail

platform=${1:?platform}; version=${2:?version}; installer=${3:?installer file}
base=${AESTRA_UPDATE_BASE:-https://update.aestra.studio}
: "${AESTRA_UPDATE_UPLOAD_KEY:?}"
[ "${AESTRA_FILE_ONLY:-}" = 1 ] || : "${AESTRA_UPDATE_SIGNING_KEY:?}"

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
put() { # <local file> <remote name>; R2 checks the bytes against the SHA-256 sent with them
  local code
  code=$(curl -sS -o "$work/reply" -w '%{http_code}' --retry 3 --max-time 600 -X PUT \
    -H "Authorization: Bearer $AESTRA_UPDATE_UPLOAD_KEY" -H "x-aestra-sha256: $(sha256sum "$1" | cut -d' ' -f1)" \
    --data-binary "@$1" "$base/stable/$platform/$2")
  if [ "$code" != 200 ]; then echo "upload of $2 failed: HTTP $code $(cat "$work/reply")" >&2; exit 1; fi
}
if [ "${AESTRA_FILE_ONLY:-}" = 1 ]; then
  put "$installer" "$name"
  echo "uploaded $name ($size bytes, sha256 $sha256); the public download links did not change"
  exit 0
fi
rollback_from=""; rollback_sig=""; live_signed_at=0
# The live pointer, if any: the new one must be signed later than it (the Worker refuses an earlier signed_at).
live_code=$(curl -sS --retry 3 --max-time 60 -o "$work/live.json" -w '%{http_code}' "$base/stable/$platform/installer.json")
case "$live_code" in
  200) live_signed_at=$(python3 -c 'import json,sys; print(int(json.loads(json.load(open(sys.argv[1]))["payload"]).get("signed_at", 0)))' "$work/live.json") ;;
  404) : ;;
  *) echo "could not read the live pointer: HTTP $live_code" >&2; exit 1 ;;
esac
if [ "${AESTRA_ROLLBACK:-}" = 1 ]; then
  # The version the links are on now, read from the live pointer's signed payload.
  [ "$live_code" = 200 ] || { echo "AESTRA_ROLLBACK=1 but no live pointer to go back from" >&2; exit 1; }
  rollback_from=$(python3 -c 'import json,sys; print(json.loads(json.load(open(sys.argv[1]))["payload"])["version"])' "$work/live.json")
  rollback_sig=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["signature"])' "$work/live.json")
  echo "rolling the $platform download back from $rollback_from to $version"
fi
# The pointer, signed with the update signing key (as make_feed.py signs the feed): { payload, signature }.
python3 - "$platform" "$version" "$name" "$size" "$sha256" "$work/installer.json" "$rollback_from" "$rollback_sig" "$live_signed_at" <<'PY'
import json, os, sys, time
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
platform, version, name, size, sha256, out, rollback_from, rollback_sig, live_signed_at = sys.argv[1:]
# Later than the live pointer even if two publishes fall in one second or this clock is a little behind.
signed_at = max(int(time.time()), int(live_signed_at) + 1)
doc = {"schema": 1, "kind": "installer", "platform": platform, "version": version,
       "file": name, "size": int(size), "sha256": sha256, "signed_at": signed_at}
if rollback_from:
    doc.update(rollback_from=rollback_from, rollback_from_signature=rollback_sig)
payload = json.dumps(doc, separators=(",", ":"))
key = Ed25519PrivateKey.from_private_bytes(bytes.fromhex(os.environ["AESTRA_UPDATE_SIGNING_KEY"].strip()))
signature = key.sign(payload.encode())
public = os.environ.get("AESTRA_UPDATE_PUBLIC_KEY", "").strip()
if public:  # fail here, before any upload, if the key in CI is not the one the Worker trusts
    Ed25519PublicKey.from_public_bytes(bytes.fromhex(public)).verify(signature, payload.encode())
with open(out, "w") as f:
    json.dump({"payload": payload, "signature": signature.hex()}, f)
PY

put "$installer" "$name"
put "$work/installer.json" installer.json
echo "published $name ($size bytes, sha256 $sha256); $base/download/${platform%-x64} now serves it"

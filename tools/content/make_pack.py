#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Make a content pack (Source/App/ContentPack.h) from a saved project and the sounds it uses.

    make_pack.py <project.aes> <id> <version> <output folder>

Writes <id>-<version>.tar.gz: project.aes with every sound named "aestra-pack:/Sounds/<file>", and Sounds/. The same input
always gives the same bytes. Prints the size and SHA-256 to pin in ContentPack.cpp. Refuses a project whose sounds are
missing, and any pack that still names a place on this computer. The project itself is only read.
"""
import gzip, hashlib, io, json, os, sys, tarfile

project, pack_id, version, out_dir = sys.argv[1:5]
doc = json.load(open(project, encoding="utf-8"))
sounds = {}  # file on this computer -> its name in the pack


def packed(path):
    if path not in sounds:
        if not os.path.isfile(path):
            sys.exit(f"missing sound: {path}")
        name = os.path.basename(path)
        if name in sounds.values():
            sys.exit(f"two sounds are both called {name}")
        sounds[path] = name
    return "aestra-pack:/Sounds/" + sounds[path]


for unit in doc["arsenal"]["units"]:
    if unit.get("audioClipPath"):
        unit["audioClipPath"] = packed(unit["audioClipPath"])
    state = unit.get("pluginStateHex")
    if state and unit.get("pluginId", "").endswith(".sampler"):
        settings = json.loads(bytes.fromhex(state))
        settings.pop("samplePath", None)  # the loader then takes the sound from audioClipPath
        unit["pluginStateHex"] = json.dumps(settings, separators=(",", ":")).encode().hex()
for source in doc.get("sources", []):
    source["path"] = packed(source["path"])
doc.pop("integrity", None)  # the paths change on every computer; the pack's own hash protects the file
doc["playhead"] = 0
doc["ui"] = {}  # opens in the person's own layout

text = json.dumps(doc, ensure_ascii=False, separators=(",", ":")).encode()
hex_home = [os.path.expanduser("~").encode(), os.path.expanduser("~").encode().hex().encode()]
if any(h in text for h in hex_home):
    sys.exit("the project still names a place on this computer")

raw = io.BytesIO()
with tarfile.open(fileobj=raw, mode="w", format=tarfile.USTAR_FORMAT) as tar:
    files = [("project.aes", text)] + [("Sounds/" + n, open(p, "rb").read()) for p, n in sorted(sounds.items(), key=lambda s: s[1])]
    for name, data in files:
        info = tarfile.TarInfo(name)
        info.size, info.mode = len(data), 0o644
        tar.addfile(info, io.BytesIO(data))
os.makedirs(out_dir, exist_ok=True)
target = os.path.join(out_dir, f"{pack_id}-{version}.tar.gz")
with open(target, "wb") as f, gzip.GzipFile(filename="", mode="wb", fileobj=f, compresslevel=9, mtime=0) as z:
    z.write(raw.getvalue())
data = open(target, "rb").read()
print(target, f"sounds: {len(sounds)}", f"size: {len(data)}", f"sha256: {hashlib.sha256(data).hexdigest()}", sep="\n")

#!/usr/bin/env python3
# © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Fail when a release folder holds a name that AestraLicense/include/ReplacedVersionFiles.h does not know.

    shipped_names_check.py <release folder>

An update keeps whatever is not on the lists there, kShippedFiles and kShippedFolders, as someone's own. A file of ours
that is missing would be carried from version to version, or keep the old version on disk for ever. Libraries (*.dll) are
told apart by the new version instead.
"""
import os
import re
import sys

HEADER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "AestraLicense", "include", "ReplacedVersionFiles.h")

with open(HEADER, encoding="utf-8") as f:
    text = f.read()
folder = sys.argv[1]
windows, other = re.search(r"#ifdef _WIN32\n(.*?)#else\n(.*?)#endif", text, re.S).groups()
ours = windows if os.path.exists(os.path.join(folder, "Aestra.exe")) else other
known = {
    (name, kind == "Folders")
    for kind, block in re.findall(r"kShipped(Files|Folders)\[\] = \{(.*?)\};", ours, re.S)
    for name in re.findall(r'"([^"]+)"', block)
}
found = {(entry.name, entry.is_dir()) for entry in os.scandir(folder) if not entry.name.endswith(".dll")}
if missing := sorted(found - known):
    names = ", ".join(name + ("/" if is_dir else "") for name, is_dir in missing)
    print(f"::error::add to AestraLicense/include/ReplacedVersionFiles.h: {names}")
    sys.exit(1)
if not found:
    print(f"::error::{folder} is empty")
    sys.exit(1)
print(f"An update knows all {len(found)} names in {folder}.")

#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Runs the real AestraUpdater program against fake installs (tests/security/updater_stand_in.cpp stands in for Aestra).

    updater_e2e_test.py <path to AestraUpdater> <path to the stand-in>

A good new version is installed and started; a new version that dies at once is rolled back and the old one is started
again; a broken package changes nothing; a user closing the old version too late changes nothing. Then the whole install
as Aestra does it: the old version, working in its own folder, unpacks the package, starts the updater and closes.
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

UPDATER, STAND_IN = sys.argv[1:3]
EXE = ".exe" if os.name == "nt" else ""
sys.stdout.reconfigure(errors="backslashreplace")  # a Windows console can't print every folder name
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("failed:", what)


def put(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def read(*path):
    with open(os.path.join(*path), encoding="utf-8") as f:
        return f.read()


def world(root, old_plan, new_plan):
    app, staged = os.path.join(root, "Aestra"), os.path.join(root, "Aestra.new")
    for d, plan, version in ((app, old_plan, "old"), (staged, new_plan, "new")):
        os.makedirs(d)
        shutil.copy(STAND_IN, os.path.join(d, "Aestra" + EXE))
        for library in glob.glob(os.path.join(glob.escape(os.path.dirname(STAND_IN)), "*.dll")):
            shutil.copy(library, d)
        put(os.path.join(d, "stand-in.txt"), plan)
        put(os.path.join(d, "version.txt"), version)
    return app, staged


def outcome(root):
    result = os.path.join(root, "data", "last.json")
    return json.loads(read(result)) if os.path.exists(result) else None


def appears(path, seconds=10):
    """A program the updater started writes its marker a moment after."""
    deadline = time.monotonic() + seconds
    while not os.path.exists(path) and time.monotonic() < deadline:
        time.sleep(0.1)
    return os.path.exists(path)


def run(root, app, staged, *extra):
    cmd = [UPDATER, "--app-dir", app, "--staged", staged, "--backup", os.path.join(root, "Aestra.old"), "--exe", "Aestra" + EXE,
           "--result", os.path.join(root, "data", "last.json"), "--from", "0.8.1", "--to", "0.8.2", "--watch-seconds", "3", *extra]
    return subprocess.run(cmd, timeout=60).returncode, outcome(root)


def waiting_process(seconds):
    return subprocess.Popen([sys.executable, "-c", f"import time; time.sleep({seconds})"])


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as root:
    # 1. A good update.
    d = os.path.join(root, "good"); os.makedirs(d)
    app, staged = world(d, "run old-ran 0 0", "run new-ran 5 0")
    code, res = run(d, app, staged)
    check(code == 0 and res and res["ok"], f"good update: exit 0 and ok (got {code} {res})")
    check(read(app, "version.txt") == "new", "good update: the new version is in place")
    check(read(d, "Aestra.old", "version.txt") == "old", "good update: the old one waits in the backup")
    check(appears(os.path.join(app, "new-ran")), "good update: the new version was started")
    check(not os.path.exists(os.path.join(app, "old-ran")), "good update: the old version was not")

    # 2. The new version dies at once: back to the old one, and it is started again.
    d = os.path.join(root, "crash"); os.makedirs(d)
    app, staged = world(d, "run old-ran 0 0", "run new-ran 0 1")
    code, res = run(d, app, staged)
    check(code == 4 and res and not res["ok"] and res["rolledBack"], f"crashing update: exit 4, rolled back (got {code} {res})")
    check(read(app, "version.txt") == "old", "crashing update: the old version is back")
    check(appears(os.path.join(app, "old-ran")), "crashing update: the old version was started again")
    check(not os.path.exists(os.path.join(d, "Aestra.old")), "crashing update: no backup litter")

    # 3. A package with no program: nothing changes, the old version is started again.
    d = os.path.join(root, "broken"); os.makedirs(d)
    app, staged = world(d, "run old-ran 0 0", "run new-ran 0 0")
    os.remove(os.path.join(staged, "Aestra" + EXE))
    code, res = run(d, app, staged)
    check(code == 2 and res and not res["ok"], f"broken package: exit 2 (got {code} {res})")
    check(read(app, "version.txt") == "old" and appears(os.path.join(app, "old-ran")), "broken package: old version untouched and started")

    # 4. The old version never closes: nothing is touched.
    d = os.path.join(root, "busy"); os.makedirs(d)
    app, staged = world(d, "run old-ran 0 0", "run new-ran 0 0")
    sleeper = waiting_process(30)
    try:
        code, res = run(d, app, staged, "--pid", str(sleeper.pid), "--wait-seconds", "1")
    finally:
        sleeper.kill()
        sleeper.wait()
    check(code == 3 and res and not res["ok"], f"old version still running: exit 3 (got {code} {res})")
    check(read(app, "version.txt") == "old" and os.path.isdir(staged), "old version still running: nothing was changed")

    # 5. The old version closes while the updater waits: then it proceeds.
    d = os.path.join(root, "wait"); os.makedirs(d)
    app, staged = world(d, "run old-ran 0 0", "run new-ran 5 0")
    closing = waiting_process(1)
    threading.Thread(target=closing.wait, daemon=True).start()  # reap it the moment it ends, as init would for a real app
    code, res = run(d, app, staged, "--pid", str(closing.pid))
    check(code == 0 and res and res["ok"], f"waits for the old version to close, then updates (got {code} {res})")

    # 6. Missing required arguments.
    check(subprocess.run([UPDATER], capture_output=True).returncode == 64, "no arguments: refuses")

    # 7. The whole install, from a package. Aestra works in its own folder (its shortcuts, Explorer and the updater start it
    #    there), and Windows won't rename a folder any program is working in: up to 0.9.0-beta.2.5 the updater inherited
    #    that folder from Aestra, so no update could install. Once more in a folder that an old Windows code page can't
    #    spell: the updater, and the tar that comes with Windows, both lost their way there.
    for name in ("whole install", "Łukasz 音楽"):
        d = os.path.join(root, name); os.makedirs(d)
        app, staged = world(d, "", "run new-ran 5 0")
        package = shutil.make_archive(os.path.join(d, "package"), "zip" if os.name == "nt" else "gztar", staged)
        shutil.rmtree(staged)
        put(os.path.join(app, "stand-in.txt"), "\n".join(["update", package, os.path.join(d, "data", "last.json")]))
        shutil.copy(UPDATER, app)
        old = subprocess.Popen([os.path.join(app, "Aestra" + EXE)], cwd=app)
        check(old.wait(30) == 0, f"{name}: the package was unpacked and the updater started (got {old.returncode})")
        started = appears(os.path.join(app, "new-ran"), 30)
        time.sleep(6)  # the new version ends, and the updater after it: nothing here is in use when it is cleaned up
        res = outcome(d)
        check(started and read(app, "version.txt") == "new" and res and res["ok"], f"{name}: the new version is installed and started (got {res})")
        shutil.rmtree(os.path.join(tempfile.gettempdir(), f"aestra-updater-{old.pid}"), ignore_errors=True)

# 8. The updater runs from a temporary folder, away from the libraries beside Aestra, so it can't need the Visual C++
#    runtime: a PC without it would close Aestra for the update and open nothing.
if os.name == "nt":
    with open(UPDATER, "rb") as f:
        needs = re.findall(rb"(?i)(?:msvcp|vcruntime|concrt)\w*\.dll", f.read())
    check(not needs, f"AestraUpdater.exe needs {needs}")

print("updater e2e:", "FAILED" if failures else "passed")
sys.exit(1 if failures else 0)

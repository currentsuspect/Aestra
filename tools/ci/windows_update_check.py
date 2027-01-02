#!/usr/bin/env python3
# © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Install Aestra on Windows, then update it from its own Settings page with a real mouse, as a producer does.

The installed version is this build, except that its Aestra.exe calls itself 0.0.1 and trusts a feed signed for this check
(beta-installer.yml builds it). The update it finds is this build's real package, served on this computer under the update
host's own name. Everything between is what people run: the Start menu shortcut, the download, the signature and hash
checks, the hand-over to AestraUpdater, and the new version starting. Songs and takes in the program folder must survive.

    windows_update_check.py --setup <setup.exe> --earlier <Aestra.exe 0.0.1> --feed <folder from make_feed.py>
                            --version <the package's version> --out <folder for screenshots and logs>

It changes the hosts file, the trusted certificates and the OpenGL driver: for a throwaway runner only.
"""
import argparse
import ctypes
import functools
import glob
import http.server
import os
import shutil
import ssl
import subprocess
import sys
import threading
import time
from ctypes import wintypes
from pathlib import Path

from windows_click_check import SW_MAXIMIZE, Screen, click, load, main_window, set_resolution

HOST = "update.aestra.studio"
OPENSSL = r"C:\Program Files\Git\usr\bin\openssl.exe"
# What a producer may have in the program folder: takes from beta.2 and earlier, and anything they put there themselves.
THEIRS = {"Recordings/take one.wav": b"take" * 999, "Untitled.wav": b"export" * 999, "my song.aes": b"song", "samples/kick.wav": b"kick"}


def serve(feed, work):
    """The feed folder at https://update.aestra.studio, for this computer alone."""
    key, cert = str(work / "key.pem"), str(work / "cert.pem")
    subprocess.run([OPENSSL, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", f"/CN={HOST}", "-addext",
                    f"subjectAltName=DNS:{HOST}", "-keyout", key, "-out", cert], check=True, capture_output=True)
    subprocess.run(["certutil", "-addstore", "Root", cert], check=True, capture_output=True)
    with open(Path(os.environ["WINDIR"]) / "System32" / "drivers" / "etc" / "hosts", "a", encoding="ascii") as hosts:
        hosts.write(f"\n127.0.0.1 {HOST}\n")
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 443), functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(feed)))
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()


def processes(name):
    rows = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {name}", "/FO", "CSV", "/NH"], capture_output=True, text=True).stdout
    return [int(row.split('","')[1]) for row in rows.splitlines() if row.startswith('"')]


def wait_for(what, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if answer := what():
            return answer
        time.sleep(0.5)
    return None


def log():
    newest = max(glob.glob(os.path.join(os.environ["LOCALAPPDATA"], "Aestra", "logs", "aestra-*.log")), key=os.path.getmtime, default=None)
    return Path(newest).read_text(encoding="utf-8", errors="replace") if newest else ""


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("setup", "earlier", "feed", "version", "out"):
        parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("this check drives a Windows desktop")
    out = Path(args.out).absolute()
    out.mkdir(parents=True, exist_ok=True)
    work = Path(os.environ["RUNNER_TEMP"]) / "update-check"
    work.mkdir()
    app = Path(os.environ["LOCALAPPDATA"]) / "Programs" / "Aestra"
    old, staged = Path(f"{app}.old"), Path(f"{app}.new")
    shortcut = Path(os.environ["APPDATA"]) / "Microsoft" / "Windows" / "Start Menu" / "Programs" / "Aestra.lnk"
    os.environ.update(GALLIUM_DRIVER="llvmpipe", AESTRA_FIRST_RUN="0")
    os.environ.pop("HOME", None)  # Git's shell sets it; Windows does not
    failures = []

    def check(ok, what):
        print(("ok      " if ok else "FAILED  ") + what, flush=True)
        if not ok:
            failures.append(what)
        return ok

    def theirs():
        return sorted(name for name, data in THEIRS.items() if not (app / name).is_file() or (app / name).read_bytes() != data)

    def window():
        """Aestra's window, maximized, as (left, top, right, bottom) on the screen."""
        handle = wait_for(lambda: next((h for pid in processes("Aestra.exe") if (h := main_window(user, pid))), None), 40)
        if not handle:
            return None
        time.sleep(12)  # the first frames, and the audio device
        user.SetForegroundWindow(handle)
        user.ShowWindow(handle, SW_MAXIMIZE)
        time.sleep(3)
        rect = wintypes.RECT()
        user.GetWindowRect(handle, ctypes.byref(rect))
        return rect.left, rect.top, rect.right, rect.bottom

    def close():
        subprocess.run(["taskkill", "/IM", "Aestra.exe"], capture_output=True)
        if not wait_for(lambda: not processes("Aestra.exe"), 20):
            subprocess.run(["taskkill", "/F", "/IM", "Aestra.exe"], capture_output=True)
        time.sleep(2)

    def update():
        subprocess.run([args.setup, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"], check=True)
        package = (app / "Aestra.exe").read_bytes()
        shutil.copy(args.earlier, app / "Aestra.exe")
        for name, data in THEIRS.items():
            (app / name).parent.mkdir(exist_ok=True)
            (app / name).write_bytes(data)

        os.startfile(shortcut)  # from the Start menu: Aestra works in its own folder then
        place = window()
        screen.shot("earlier-version")
        if not check(place is not None and "Build: Aestra 0.0.1" in log(), "the installed version opens from the Start menu"):
            return
        left, top, right, bottom = place
        dialog_x, dialog_y = (left + right) // 2 - 470, (top + bottom) // 2 - 310  # Settings: 940 x 620, centred
        click(user, right - 155, top + 16)  # the account line in the title bar opens Settings
        click(user, dialog_x + 98, dialog_y + 200)  # Updates, the fifth page
        click(user, dialog_x + 863, dialog_y + 98)  # Check now
        time.sleep(3)
        screen.shot("update-found")
        click(user, dialog_x + 833, dialog_y + 156)  # Download and install
        ready = wait_for(lambda: (staged / "Aestra.exe").is_file(), 60)
        time.sleep(4)
        screen.shot("update-ready")
        if not check(ready, "the update is downloaded, checked and unpacked"):
            return
        before = processes("Aestra.exe")
        click(user, dialog_x + 833, dialog_y + 156)  # Restart and update
        check(wait_for(lambda: not set(before) & set(processes("Aestra.exe")), 30), "the earlier version closes")
        check(wait_for(lambda: processes("Aestra.exe"), 40), "Aestra opens again by itself")
        check(wait_for(lambda: not processes("AestraUpdater.exe"), 60), "the updater finishes")
        window()
        screen.shot("updated")
        check((app / "Aestra.exe").read_bytes() == package, f"the program is {args.version}'s")
        check(f"Build: Aestra {args.version}" in log() and f"installed {args.version}" in log(), f"Aestra says that it was updated to {args.version}")
        check(not theirs(), f"their files are in the program folder {theirs() or ''}")

        close()
        os.startfile(shortcut)  # the start that deletes the earlier version
        check(window() is not None and wait_for(lambda: not old.exists(), 10), "the earlier version is cleared away at the next start")
        check(not theirs(), f"and their files are still there {theirs() or ''}")
        check(processes("Aestra.exe"), "Aestra stays open")
        close()

    user, gdi = load()
    user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    if rc := set_resolution(user, 1920, 1080):
        print(f"the resolution stays as it is ({rc})")
    time.sleep(2)
    screen = Screen(user, gdi, str(out))
    try:
        serve(Path(args.feed), work)
        update()
    finally:
        if failures:
            screen.shot("failed")
            print("\n".join(log().splitlines()[-40:]))
            for folder in (app, old, staged):
                print(folder.name, sorted(p.name for p in folder.iterdir()) if folder.is_dir() else "is not there")
        for path in glob.glob(os.path.join(os.environ["LOCALAPPDATA"], "Aestra", "logs", "aestra-*.log")):
            shutil.copy(path, out)
        for note in (Path(os.environ["APPDATA"]) / "Aestra").glob("last-update*"):
            shutil.copy(note, out)
    for failure in failures:
        print(f"::error::in-app update: {failure}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

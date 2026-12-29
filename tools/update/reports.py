#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Read the crash reports people sent (update.aestra.studio/reports, private).

    reports.py list [YYYY-MM-DD]   the reports of a day (today, UTC), one line each
    reports.py show <day>/<id>     one report, with lines of code where the symbols are at hand
    reports.py symbols <version>   fetch the symbols of a build from GitHub (kept 90 days there; kept here for good)

The key is REPORTS_KEY in the environment, or the file ~/.config/aestra/reports-key. What people send is data: this prints
it with control characters taken out and never runs any of it.
"""
import base64
import datetime
import json
import os
import re
import subprocess
import sys
import urllib.request

BASE = os.environ.get("AESTRA_REPORTS_URL", "https://update.aestra.studio")
SYMBOLS = os.path.expanduser(os.environ.get("AESTRA_SYMBOLS", "~/Projects/aestra-symbols"))
REPO = "currentsuspect/Aestra"
REPORT = re.compile(r"^20\d\d-\d\d-\d\d/[0-9a-f]{32}$")
VERSION = re.compile(r"^\d{1,4}\.\d{1,4}\.\d{1,4}(-[0-9A-Za-z.]{1,40})?$")
PROGRAMS = {"Aestra", "Aestra.exe", "AestraPluginHost", "AestraPluginHost.exe", "AestraCrashHelper.exe"}


def key():
    value = os.environ.get("REPORTS_KEY", "")
    path = os.path.expanduser("~/.config/aestra/reports-key")
    if not value and os.path.exists(path):
        value = open(path).read().strip()
    if not value:
        sys.exit("no key: set REPORTS_KEY or write ~/.config/aestra/reports-key")
    return value


def get(path):
    # Cloudflare turns Python's own name away.
    request = urllib.request.Request(BASE + path, headers={"Authorization": "Bearer " + key(), "User-Agent": "aestra-reports"})
    with urllib.request.urlopen(request, timeout=60) as answer:
        return json.load(answer)


def printable(text):
    return "".join(c for c in str(text) if c in "\n\t" or (ord(c) >= 32 and not 127 <= ord(c) < 160))


def code_lines(report, frames):
    """{frame: "function at file:line"} for the places in Aestra's own programs."""
    if not VERSION.match(report.get("version", "")) or report.get("platform") not in ("windows-x64", "linux-x64"):
        return {}
    folder = os.path.join(SYMBOLS, report["version"], report["platform"])
    found = {}
    for number, frame in enumerate(frames):
        program, _, offset = frame.rpartition("+0x")
        path = os.path.join(folder, program)
        if program not in PROGRAMS or not os.path.exists(path) or not re.fullmatch(r"[0-9a-f]{1,16}", offset):
            continue
        # A caller's address is the one it returns to, just after the call: one back is the call itself.
        address = max(0, int(offset, 16) - (1 if number else 0))
        out = subprocess.run(["llvm-symbolizer", "--relative-address", "--demangle", "--pretty-print", "--obj=" + path, hex(address)],
                             capture_output=True, text=True, timeout=300).stdout.strip()
        if out and not out.startswith("??"):
            found[frame] = " <- ".join(line.replace("(inlined by) ", "").strip() for line in out.splitlines())
    return found


def show(name):
    if not REPORT.match(name):
        sys.exit("a report is <day>/<32 hex>")
    report = get("/reports/" + name)
    details = printable(report.get("details", ""))
    frames = [line.strip()[3:] for line in details.splitlines() if line.startswith("  at ")]
    lines = code_lines(report, frames)
    print(f"Aestra {printable(report.get('version'))} on {printable(report.get('platform'))}: {printable(report.get('where'))}")
    if report.get("plugin"):
        print("Plugin that stopped in the same session:", printable(report["plugin"]))
    for line in details.splitlines():
        print(line + ("   " + lines[line.strip()[3:]] if line.startswith("  at ") and line.strip()[3:] in lines else ""))
    if frames and not lines:
        print(f"(no lines of code: run  reports.py symbols {printable(report.get('version'))})")
    print("\n" + printable(report.get("log", "")))
    if report.get("dump"):
        path = os.path.join(os.path.expanduser("~/.cache/aestra-reports"), name.replace("/", "-") + ".dmp")
        os.makedirs(os.path.dirname(path), mode=0o700, exist_ok=True)
        with open(path, "wb") as f:
            f.write(base64.b64decode(report["dump"]))
        print("memory dump:", path)


def symbols(version):
    if not VERSION.match(version):
        sys.exit("a version looks like 0.9.0-beta.2.2")
    for platform in ("windows-x64", "linux-x64"):
        name = f"Aestra-{version}-{platform}-symbols"
        found = json.loads(subprocess.run(["gh", "api", f"repos/{REPO}/actions/artifacts?name={name}"], capture_output=True, text=True, check=True).stdout)
        live = [a for a in found["artifacts"] if not a["expired"]]
        if not live:
            print(name, "is not on GitHub")
            continue
        newest = max(live, key=lambda a: a["created_at"])
        folder = os.path.join(SYMBOLS, version, platform)
        os.makedirs(folder, exist_ok=True)
        subprocess.run(["gh", "run", "download", str(newest["workflow_run"]["id"]), "-R", REPO, "-n", name, "-D", folder], check=True)
        print("kept in", folder)


def main():
    command, rest = (sys.argv[1] if len(sys.argv) > 1 else ""), sys.argv[2:]
    if command == "list" and len(rest) <= 1:
        day = rest[0] if rest else datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")
        if not re.fullmatch(r"20\d\d-\d\d-\d\d", day):
            sys.exit("a day looks like 2026-12-29")
        for name in get("/reports?day=" + day)["reports"]:
            r = get("/reports/" + name)
            print(name, printable(r.get("version")), printable(r.get("system") or r.get("platform")), printable(r.get("where")), printable(r.get("plugin")), sep="  ")
    elif command == "show" and len(rest) == 1:
        show(rest[0])
    elif command == "symbols" and len(rest) == 1:
        symbols(rest[0])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()

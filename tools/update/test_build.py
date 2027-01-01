#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Tells testers about a test build: one post in the Discord channel #test-builds, through its webhook.

  test_build.py check <version>   before anything is built: is the version newer than the public one, is there a note?
  test_build.py show <version>    print the post
  test_build.py post <version>    send it (DISCORD_TEST_BUILDS_WEBHOOK)

TEST_BUILD_FIXED says what is fixed and TEST_BUILD_TRY (may be empty) what to try, for the people who read the channel.
Several points: one per line, or separated by " | ". A point that ends with ":" is a heading; when the first one is, it
takes the place of "Fixed:". The files are put online first, by publish_installer.sh with
AESTRA_FILE_ONLY=1. Used by the Beta Installer workflow (publish: test).
"""
import http.client
import json
import os
import re
import sys
import urllib.error
import urllib.request

BASE = os.environ.get("AESTRA_UPDATE_BASE", "https://update.aestra.studio")
VERSION = re.compile(r"^\d+\.\d+\.\d+(-[0-9A-Za-z]+(\.[0-9A-Za-z]+)*)?$")
LIMIT = 2000  # Discord refuses a longer message
SUPPRESS_EMBEDS = 1 << 2


def order(version):
    """Sorts versions the way the app does (semantic versioning): beta.2 < beta.2.1 < beta.3 < the release."""
    core, _, pre = version.partition("-")
    parts = [(0, int(p), "") if p.isdigit() else (1, 0, p) for p in pre.split(".")] if pre else []
    return [int(n) for n in core.split(".")], not pre, parts


def points(text):
    return [p.strip().lstrip("-• ").strip() for p in re.split(r"\n| \| ", text or "") if p.strip(" -•\t")]


def links(version):
    return {
        "Windows": f"{BASE}/stable/windows-x64/Aestra-{version}-windows-x64-setup.exe?from=discord",
        "Linux": f"{BASE}/stable/linux-x64/Aestra-{version}-linux-x64.AppImage?from=discord",
    }


def listed(found, heading):
    """The points as a list under `heading`, or under their own headings (points that end with ":")."""
    lines = [] if found[0].endswith(":") else [heading]
    for p in found:
        lines += (["", p] if lines else [p]) if p.endswith(":") else [f"- {p}"]
    return lines


def message(version, fixed, to_try):
    fixed, to_try = points(fixed), points(to_try)
    if all(p.endswith(":") for p in fixed):
        raise ValueError("say what this build fixes (the 'fixed' box): testers read it")
    lines = [f"**Test build {version}**", *listed(fixed, "Fixed:")]
    if to_try:
        lines += ["", "Try:", *(f"- {p}" for p in to_try)]
    lines += ["", *(f"{name}: {url}" for name, url in links(version).items())]
    lines += ["", "If something breaks, tell me in #report-an-issue."]
    text = "\n".join(lines)
    if len(text) > LIMIT:
        raise ValueError(f"the post is {len(text)} characters, Discord takes {LIMIT}: shorten the notes")
    return text


def problem_with(version, public):
    """Why this version cannot be a test build, or '' when it can. `public` is what the website gives people now."""
    if not VERSION.match(version):
        return f"not a version: '{version}'"
    if "-" not in version:
        return f"{version} is a release's number: a test build is named after the public one, like {public}.1"
    if order(version) <= order(public):
        return f"{version} is not newer than the public {public}: Aestra would offer testers the older build as an update"
    return ""


def public_version():
    """The newest public version of the two platforms."""
    found = []
    for platform in ("windows-x64", "linux-x64"):
        with urllib.request.urlopen(request(f"{BASE}/stable/{platform}/installer.json"), timeout=30) as reply:
            found.append(json.load(reply)["version"])
    return max(found, key=order)


def request(url, data=None):
    headers = {"User-Agent": "aestra-test-builds/1", "Content-Type": "application/json"}
    return urllib.request.Request(url, data=data, headers=headers)


def body(text):
    # No pings, whatever the notes say, and no large preview under each link. The name and picture are the webhook's own
    # (Rough Mix), so they are changed in Discord.
    return {"content": text, "allowed_mentions": {"parse": []}, "flags": SUPPRESS_EMBEDS}


def post(text, webhook):
    # Sent once: a retry after a lost answer could post twice. The webhook's address is a secret, so never printed.
    try:
        with urllib.request.urlopen(request(webhook + "?wait=true", json.dumps(body(text)).encode()), timeout=60) as reply:
            print("Discord took the post:", reply.status)
    except urllib.error.HTTPError as err:
        raise RuntimeError(f"Discord refused the post: HTTP {err.code}") from None
    except (http.client.InvalidURL, ValueError):  # a bad address: nothing was sent
        raise RuntimeError("DISCORD_TEST_BUILDS_WEBHOOK is not a web address: paste it again, without spaces") from None
    except (http.client.HTTPException, OSError):
        raise RuntimeError("no answer from Discord: look at the channel before you run this again") from None


def main(argv):
    if len(argv) != 2 or argv[0] not in ("check", "show", "post"):
        print(__doc__)
        return 2
    command, version = argv
    try:
        text = message(version, os.environ.get("TEST_BUILD_FIXED"), os.environ.get("TEST_BUILD_TRY"))
        if command == "check":
            wrong = problem_with(version, public_version())
            if wrong:
                raise ValueError(wrong)
        if command == "post":
            webhook = os.environ.get("DISCORD_TEST_BUILDS_WEBHOOK", "").strip()
            if not webhook:
                raise RuntimeError("DISCORD_TEST_BUILDS_WEBHOOK is not set")
            post(text, webhook)
        else:
            print(text)
    except (ValueError, RuntimeError, OSError) as err:
        print(f"::error::{err}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

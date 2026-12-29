#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""test_build.py: the post's text, which versions may be a test build, and what is sent to Discord (a local server)."""
import http.server
import json
import os
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_build as tb  # noqa: E402

failures = []


def expect(ok, what):
    if not ok:
        failures.append(what)
        print("failed:", what)


def refused(call):
    try:
        call()
    except (ValueError, RuntimeError) as err:
        return str(err)
    return ""


versions = ["0.9.0-beta.1.22", "0.9.0-beta.2", "0.9.0-beta.2.1", "0.9.0-beta.2.10", "0.9.0-beta.3", "0.9.0-beta.10", "0.9.0-rc.1", "0.9.0", "0.9.1-beta.1"]
expect(sorted(reversed(versions), key=tb.order) == versions, "versions sort as the app sorts them")
expect(tb.problem_with("0.9.0-beta.2.1", "0.9.0-beta.2") == "", "a build after the public one may be tested")
expect("not newer" in tb.problem_with("0.9.0-beta.1.22", "0.9.0-beta.2"), "a build the app would replace is refused")
expect("not newer" in tb.problem_with("0.9.0-beta.2", "0.9.0-beta.2"), "the public version itself is refused")
expect("release's number" in tb.problem_with("0.9.0", "0.9.0-beta.2"), "a release's number is kept for the release")
expect("not a version" in tb.problem_with("2.1", "0.9.0-beta.2"), "a short number is refused")
for typo in ("0.9.0-beta..3", "0.9.0-beta.3.", "0.9.0-.3", "0.9.0-"):
    expect("not a version" in tb.problem_with(typo, "0.9.0-beta.2"), f"{typo} is refused before a build")

text = tb.message("0.9.0-beta.2.1", "The driver stays | - Opens on Windows N\n", "Settings > Audio")
expect(text.startswith("**Test build 0.9.0-beta.2.1**\nFixed:\n- The driver stays\n- Opens on Windows N\n\nTry:\n- Settings > Audio\n"), "each point gets its own line")
expect("/stable/windows-x64/Aestra-0.9.0-beta.2.1-windows-x64-setup.exe" in text, "the Windows file is linked")
expect("/stable/linux-x64/Aestra-0.9.0-beta.2.1-linux-x64.AppImage" in text, "the Linux file is linked")
expect("Try:" not in tb.message("0.9.0-beta.2.1", "One fix", ""), "nothing to try, no heading")
expect("what this build fixes" in refused(lambda: tb.message("0.9.0-beta.2.1", " | \n", "x")), "a post without a fix is refused")
expect("what this build fixes" in refused(lambda: tb.message("0.9.0-beta.2.1", "New:", "")), "headings alone are not a note")
text = tb.message("0.9.0-beta.2.1", "New: | A de-esser | Fixed: | A gap at the loop", "")
expect(text.startswith("**Test build 0.9.0-beta.2.1**\nNew:\n- A de-esser\n\nFixed:\n- A gap at the loop\n\nWindows:"), "a point that ends with a colon is a heading")
expect("shorten" in refused(lambda: tb.message("0.9.0-beta.2.1", "x" * 2000, "")), "a post too long for Discord is refused")

received = []


class Discord(http.server.BaseHTTPRequestHandler):
    status = 200

    def do_POST(self):
        received.append((self.path, json.loads(self.rfile.read(int(self.headers["Content-Length"])))))
        self.send_response(Discord.status)
        self.end_headers()

    def log_message(self, *args):
        pass


server = http.server.HTTPServer(("127.0.0.1", 0), Discord)
threading.Thread(target=server.serve_forever, daemon=True).start()
hook = f"http://127.0.0.1:{server.server_port}/hook/SECRET"
tb.post("@everyone hello", hook)
expect(len(received) == 1 and received[0][0] == "/hook/SECRET?wait=true", "one post is sent")
expect(received[0][1]["allowed_mentions"] == {"parse": []}, "nobody is pinged")
Discord.status = 404
why = refused(lambda: tb.post("hello", hook))
expect("HTTP 404" in why and "SECRET" not in why, "a refusal is reported without the webhook's address")
expect(len(received) == 2, "a refused post is not sent again")
for bad in (hook + " /", "hook/SECRET", "http://127.0.0.1:SECRET/hook"):
    why = refused(lambda: tb.post("hello", bad))
    expect("paste it again" in why and "SECRET" not in why, "a badly pasted webhook is reported without its address")
expect(len(received) == 2, "nothing is sent to a bad address")
server.shutdown()

if failures:
    sys.exit(1)
print("test_build: ok")

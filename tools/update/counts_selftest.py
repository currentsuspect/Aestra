#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""counts.py adds the days of a week together and keeps the weeks apart."""
import datetime

from counts import summary


def row(day, kind, n, version="0.9.0", source="", platform="windows-x64"):
    return {"day": day, "kind": kind, "platform": platform, "version": version, "source": source, "n": n}


lines = summary([
    row("2026-12-28", "download", 3, source="youtube"),
    row("2027-01-03", "download", 1, platform="linux-x64"),
    row("2026-12-27", "download", 9),
    row("2026-12-29", "week", 5),
    row("2026-12-29", "week", 2, version="0.8.3"),
], 2, datetime.date(2026, 12, 30))
assert lines == [
    "Week of 28 Dec 2026 (so far)",
    "  downloads     4   (youtube 3, no label 1; windows-x64 3, linux-x64 1)",
    "  in use        7   (0.9.0 5, 0.8.3 2)",
    "  updates       0",
    "Week of 21 Dec 2026",
    "  downloads     9   (no label 9; windows-x64 9)",
    "  in use        0",
    "  updates       0",
], lines
print("counts: ok")

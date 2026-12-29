#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""How many people download and use Aestra (update.aestra.studio/counts, private). Totals only: there is nobody in them.

    counts.py [weeks]   one block a week, newest first (default 4)

The key is the one reports.py uses.
"""
import collections
import datetime
import sys

from reports import get, printable


def monday(day):
    date = datetime.date.fromisoformat(day)
    return date - datetime.timedelta(days=date.weekday())


def summary(rows, weeks, today):
    """The lines to print for the newest `weeks` weeks, the current one first."""
    totals = collections.defaultdict(collections.Counter)
    for row in rows:
        week, kind, n = totals[monday(row["day"])], row["kind"], int(row["n"])
        week[kind] += n
        if kind == "download":
            week["from", printable(row["source"]) or "no label"] += n
            week["system", printable(row["platform"])] += n
        if kind == "week":
            week["version", printable(row["version"]) or "unknown"] += n

    def split(week, what):
        parts = sorted(((n, k[1]) for k, n in week.items() if isinstance(k, tuple) and k[0] == what), reverse=True)
        return ", ".join(f"{name} {n}" for n, name in parts)

    lines = []
    for back in range(weeks):
        start = monday(today.isoformat()) - datetime.timedelta(weeks=back)
        week = totals[start]
        lines.append(f"Week of {start:%d %b %Y}{' (so far)' if back == 0 else ''}")
        lines.append(f"  downloads     {week['download']}" + (f"   ({split(week, 'from')}; {split(week, 'system')})" if week["download"] else ""))
        lines.append(f"  in use        {week['week']}" + (f"   ({split(week, 'version')})" if week["week"] else ""))
        lines.append(f"  updates       {week['update']}")
    return lines


def main():
    weeks = int(sys.argv[1]) if len(sys.argv) > 1 else 4
    if not 1 <= weeks <= 520:
        sys.exit(__doc__)
    today = datetime.datetime.now(datetime.timezone.utc).date()
    since = monday(today.isoformat()) - datetime.timedelta(weeks=weeks - 1)
    print("\n".join(summary(get(f"/counts?since={since}")["counts"], weeks, today)))


if __name__ == "__main__":
    main()

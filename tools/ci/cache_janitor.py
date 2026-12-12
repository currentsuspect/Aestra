#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""Keep the repository's GitHub Actions cache under budget, so nobody has to think about it (FD-93 follow-up).

WHY

GitHub gives the repository 10 GB of Actions cache and, past that, evicts the least recently used entries. On
2026-12-12 the cache held 10.6 GB in 12,347 entries: 6.4 GB of sccache entries from develop, 3.8 GB in nine copies
of the 419 MB Windows vcpkg bundle (one per edit of ci.yml, plus a copy per PR that changed it), and the rest small.
Over the cap, GitHub evicts whatever is oldest, which is how develop's compiler cache kept being thrown away and
Linux lanes settled at ~55% hits. This is the same silent failure artifact-retention.yml guards against.

THE RULES, in order (each is cheap to reason about, and the plan is printed before anything is deleted)

1. A closed pull request's caches go. A PR ref's entries are readable only by that PR, so once it closes they can
   never be hit again; on the PR's own close event they go at once, and the daily run catches any it missed.
2. A superseded bundle goes. For caches that are not sccache entries (vcpkg, node, gitleaks...), the family is the
   key with its hashes taken out; within one ref and one family only the newest copy is the one a run restores, so
   the older copies go.
3. The budget holds. If the total is still over BUDGET, sccache entries go least recently used first: pull-request
   refs, then main, then develop. It stops at TARGET (below BUDGET, so one busy day does not trip it again), and it
   never touches an entry used in the last PROTECT_HOURS, which a running CI job may be reading.

The planner is a pure function of the cache list (plan()), so the tests feed it a fixed list and check the plan.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.request
from dataclasses import dataclass
from typing import Any
from datetime import datetime, timedelta, timezone

GB = 1_000_000_000
BUDGET = 8 * GB         # act above this: 2 GB of headroom under GitHub's 10 GB cap
TARGET = 7 * GB         # trim down to this, so the next day's growth fits
PROTECT_HOURS = 6       # an entry used this recently may be in use by a running job

PR_REF = re.compile(r"^refs/pull/(\d+)/")


@dataclass(frozen=True)
class Cache:
    id: int
    key: str
    ref: str
    size: int
    created: datetime
    accessed: datetime


@dataclass(frozen=True)
class Deletion:
    cache: Cache
    reason: str


def family(key: str) -> str:
    """What a cache is, without which version of it: every long hex run (a commit, a file hash) becomes "*".

    windows-vcpkg-<vcpkg commit>-Windows-<ci.yml hash> and windows-vcpkg-<newer commit>-Windows-libsodium-gtest are
    both versions of "windows-vcpkg-*-Windows-..." for their own library list, so a new vcpkg pin supersedes the old.
    """
    return re.sub(r"[0-9a-f]{16,}", "*", key)


def is_sccache(cache: Cache) -> bool:
    return cache.key.startswith("sccache/")


def ref_rank(ref: str) -> int:
    """Which compiler-cache entries go first under budget: a PR's, then main's, then develop's (the one PRs read)."""
    if PR_REF.match(ref):
        return 0
    if ref == "refs/heads/main":
        return 1
    if ref == "refs/heads/develop":
        return 3
    return 2


def plan(caches: list[Cache], open_prs: set[int], now: datetime, closed_pr: int | None = None) -> list[Deletion]:
    doomed: dict[int, Deletion] = {}

    # Rule 1: a closed pull request's caches.
    for c in caches:
        m = PR_REF.match(c.ref)
        if m and (int(m.group(1)) not in open_prs or int(m.group(1)) == closed_pr):
            doomed[c.id] = Deletion(c, f"pull request #{m.group(1)} is closed")

    # Rule 2: superseded bundles (newest per ref and family survives).
    newest: dict[tuple[str, str], Cache] = {}
    for c in caches:
        if c.id in doomed or is_sccache(c):
            continue
        k = (c.ref, family(c.key))
        if k not in newest or c.created > newest[k].created:
            newest[k] = c
    for c in caches:
        if c.id in doomed or is_sccache(c):
            continue
        keep = newest[(c.ref, family(c.key))]
        if keep.id != c.id:
            doomed[c.id] = Deletion(c, f"superseded by a newer {family(c.key)} on {c.ref}")

    # Rule 3: the budget, compiler-cache entries least recently used first.
    total = sum(c.size for c in caches if c.id not in doomed)
    if total > BUDGET:
        protect = now - timedelta(hours=PROTECT_HOURS)
        candidates = sorted(
            (c for c in caches if c.id not in doomed and is_sccache(c) and c.accessed < protect),
            key=lambda c: (ref_rank(c.ref), c.accessed),
        )
        for c in candidates:
            if total <= TARGET:
                break
            doomed[c.id] = Deletion(c, f"over budget ({total / GB:.2f} GB > {TARGET / GB:.0f} GB), least recently used")
            total -= c.size
    return list(doomed.values())


# --- GitHub ----------------------------------------------------------------------------------------------------------

def api(method: str, path: str, token: str) -> Any:
    req = urllib.request.Request(
        f"https://api.github.com{path}",
        method=method,
        headers={"Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json",
                 "X-GitHub-Api-Version": "2022-11-28", "User-Agent": "aestra-cache-janitor"},
    )
    with urllib.request.urlopen(req, timeout=60) as resp:
        body = resp.read()
        return json.loads(body) if body else None


def parse_time(text: str) -> datetime:
    return datetime.fromisoformat(text.replace("Z", "+00:00"))


def list_caches(repo: str, token: str) -> list[Cache]:
    caches, page = [], 1
    while True:
        data = api("GET", f"/repos/{repo}/actions/caches?per_page=100&page={page}", token)
        batch = data.get("actions_caches", [])
        caches += [Cache(c["id"], c["key"], c["ref"], c["size_in_bytes"], parse_time(c["created_at"]),
                         parse_time(c["last_accessed_at"])) for c in batch]
        if len(batch) < 100:
            return caches
        page += 1


def list_open_prs(repo: str, token: str) -> set[int]:
    prs, page = set(), 1
    while True:
        batch = api("GET", f"/repos/{repo}/pulls?state=open&per_page=100&page={page}", token)
        prs |= {p["number"] for p in batch}
        if len(batch) < 100:
            return prs
        page += 1


def main() -> int:
    parser = argparse.ArgumentParser(description="Keep the Actions cache under budget.")
    parser.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY"))
    parser.add_argument("--dry-run", action="store_true", help="print the plan, delete nothing")
    parser.add_argument("--closed-pr", type=int, default=None, help="a PR that just closed: its caches go now")
    args = parser.parse_args()
    token = os.environ.get("GH_TOKEN") or os.environ.get("GITHUB_TOKEN")
    if not args.repo or not token:
        print("cache-janitor: needs --repo (or GITHUB_REPOSITORY) and GH_TOKEN", file=sys.stderr)
        return 2

    caches = list_caches(args.repo, token)
    deletions = plan(caches, list_open_prs(args.repo, token), datetime.now(timezone.utc), args.closed_pr)
    before = sum(c.size for c in caches)
    freed = sum(d.cache.size for d in deletions)
    lines = [f"Actions cache: {before / GB:.2f} GB in {len(caches)} entries; budget {BUDGET / GB:.0f} GB.",
             f"{'Would delete' if args.dry_run else 'Deleting'} {len(deletions)} entries, {freed / GB:.2f} GB, "
             f"leaving {(before - freed) / GB:.2f} GB."]
    by_reason: dict[str, list[int]] = {}
    for d in deletions:
        by_reason.setdefault(d.reason.split(" (")[0], [0, 0])
        by_reason[d.reason.split(" (")[0]][0] += 1
        by_reason[d.reason.split(" (")[0]][1] += d.cache.size
    lines += [f"- {n} x {reason}: {size / GB:.2f} GB" for reason, (n, size) in sorted(by_reason.items())]
    report = "\n".join(lines)
    print(report)
    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a", encoding="utf-8") as f:
            f.write(report + "\n")

    if args.dry_run:
        return 0
    failed = 0
    for d in deletions:
        try:
            api("DELETE", f"/repos/{args.repo}/actions/caches/{d.cache.id}", token)
        except urllib.error.HTTPError as e:
            if e.code != 404:  # already gone (GitHub evicted it, or another run deleted it): fine
                failed += 1
                print(f"could not delete {d.cache.key} on {d.cache.ref}: HTTP {e.code}", file=sys.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

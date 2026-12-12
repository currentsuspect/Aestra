#!/usr/bin/env python3
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
"""The cache janitor's plan, checked against fixed cache lists (run: python3 -m unittest tools/ci/test_cache_janitor.py)."""
import os
import sys
import unittest
from datetime import datetime, timedelta, timezone

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cache_janitor as j  # noqa: E402

NOW = datetime(2026, 12, 12, 12, 0, tzinfo=timezone.utc)
VCPKG = "windows-vcpkg-52f5569a8e867859fac967c1e3f10ca0a8a3cc39-Windows-"


def cache(id, key, ref="refs/heads/develop", size=1_000, age_h=24, used_h=None):
    return j.Cache(id, key, ref, size, NOW - timedelta(hours=age_h), NOW - timedelta(hours=age_h if used_h is None else used_h))


class Plan(unittest.TestCase):
    def ids(self, deletions):
        return sorted(d.cache.id for d in deletions)

    def test_closed_pull_request_caches_go(self):
        caches = [cache(1, "sccache/a", "refs/pull/10/merge"), cache(2, VCPKG + "a" * 64, "refs/pull/11/merge"),
                  cache(3, "sccache/b", "refs/pull/12/merge")]
        self.assertEqual(self.ids(j.plan(caches, open_prs={12}, now=NOW)), [1, 2])

    def test_a_pr_that_just_closed_goes_even_if_the_list_still_shows_it_open(self):
        caches = [cache(1, "sccache/a", "refs/pull/12/merge")]
        self.assertEqual(self.ids(j.plan(caches, open_prs={12}, now=NOW, closed_pr=12)), [1])

    def test_only_the_newest_bundle_of_a_family_survives_per_ref(self):
        caches = [cache(1, VCPKG + "1" * 64, age_h=100), cache(2, VCPKG + "2" * 64, age_h=50),
                  cache(3, VCPKG + "3" * 64, age_h=5), cache(4, VCPKG + "4" * 64, "refs/heads/main", age_h=200)]
        self.assertEqual(self.ids(j.plan(caches, open_prs=set(), now=NOW)), [1, 2])

    def test_a_new_vcpkg_pin_supersedes_the_old_but_not_another_lane(self):
        old = "windows-vcpkg-" + "a" * 40 + "-Windows-libsodium-gtest"
        new = "windows-vcpkg-" + "b" * 40 + "-Windows-libsodium-gtest"
        plugin = "windows-vcpkg-" + "b" * 40 + "-Windows-libsodium"
        caches = [cache(1, old, age_h=90), cache(2, new, age_h=3), cache(3, plugin, age_h=200)]
        self.assertEqual(self.ids(j.plan(caches, open_prs=set(), now=NOW)), [1])

    def test_keys_without_a_hash_tail_are_their_own_family(self):
        caches = [cache(1, "gitleaks-cache-8.24.3-linux-x64", "refs/heads/main"),
                  cache(2, "node-cache-Linux-x64-npm-" + "a" * 64, "refs/heads/main")]
        self.assertEqual(self.ids(j.plan(caches, open_prs=set(), now=NOW)), [])

    def test_compiler_cache_entries_are_never_treated_as_bundles(self):
        caches = [cache(i, f"sccache/{i:x}", age_h=i) for i in range(1, 6)]
        self.assertEqual(self.ids(j.plan(caches, open_prs=set(), now=NOW)), [])

    def test_under_budget_nothing_else_goes(self):
        caches = [cache(1, "sccache/a", size=j.BUDGET - 1)]
        self.assertEqual(j.plan(caches, open_prs=set(), now=NOW), [])

    def test_over_budget_trims_least_recently_used_down_to_target_main_before_develop(self):
        g = j.GB
        caches = [cache(1, "sccache/d-old", size=3 * g, used_h=40), cache(2, "sccache/d-new", size=3 * g, used_h=10),
                  cache(3, "sccache/m-new", "refs/heads/main", size=2 * g, used_h=8),
                  cache(4, "sccache/d-hot", size=1 * g, used_h=1)]
        # 9 GB > 8 GB budget: main's goes first (7 GB = target), so develop is untouched.
        self.assertEqual(self.ids(j.plan(caches, open_prs=set(), now=NOW)), [3])

    def test_entries_in_use_by_a_running_job_are_never_trimmed(self):
        g = j.GB
        caches = [cache(1, "sccache/hot", size=9 * g, used_h=1)]
        self.assertEqual(j.plan(caches, open_prs=set(), now=NOW), [])

    def test_the_12_december_cache(self):
        # The shape measured on 2026-12-12: nine 419 MB vcpkg copies (five on develop, four on closed PRs) and 6.4 GB of
        # develop sccache. The plan drops the four PR copies and four superseded develop copies, and lands under budget.
        mb = 1_000_000
        caches = [cache(100 + i, VCPKG + f"{i:064x}", size=419 * mb, age_h=10 * i) for i in range(5)]
        caches += [cache(200 + i, VCPKG + f"{i:064x}", f"refs/pull/{1530 + i}/merge", size=419 * mb) for i in range(4)]
        caches += [cache(300 + i, f"sccache/{i:x}", size=640 * mb, used_h=20 + i) for i in range(10)]
        deletions = j.plan(caches, open_prs=set(), now=NOW)
        left = sum(c.size for c in caches) - sum(d.cache.size for d in deletions)
        self.assertEqual(len([d for d in deletions if "closed" in d.reason]), 4)
        self.assertEqual(len([d for d in deletions if "superseded" in d.reason]), 4)
        self.assertLessEqual(left, j.BUDGET)
        self.assertNotIn(100, self.ids(deletions))  # the newest develop bundle survives


if __name__ == "__main__":
    unittest.main()

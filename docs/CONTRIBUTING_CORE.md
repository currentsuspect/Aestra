# Working from the public repository

Everything you need to build and change Aestra is in this repository. Start with [CONTRIBUTING.md](https://github.com/currentsuspect/Aestra/blob/develop/CONTRIBUTING.md) and the [building guide](getting-started/building.md). This page has the two checks that are easy to miss.

## The commit hook

Run `python3 scripts/install_hooks.py` once. Before each commit, the hook runs `scripts/pre_commit_checks.py`, which looks for things that shouldn't be in the repository.

Python is the one that counts. The `.ps1` files (`scripts/pre-commit-checks.ps1`, `scripts/pre-commit.ps1`, `scripts/install-hooks.ps1` and `scripts/install-pre-commit.ps1`) are wrappers for PowerShell users: each calls the Python script and holds no logic of its own. `scripts/ci/check-script-layer.sh` checks both halves of that: no CI step or git hook may call a `.ps1` directly, and a `.ps1` with a Python twin must still hand over to it.

## Keys and private files

Keep signing keys, tokens and anyone's private files out of commits. To scan your copy for secrets before you push, use gitleaks:

```sh
gitleaks detect --source . --report-path gitleaks-report.json
```

If you aren't sure whether something belongs in the public repository, ask before you push it.

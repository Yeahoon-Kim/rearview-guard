#!/usr/bin/env bash
# Fresh-checkout test against an already running VM: export the committed files only (git archive) into an empty temp dir,
# build, deploy, run the smoke test from there. Run from the repository root with a clean commit.
set -euo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
git -C "$SRC" diff --quiet && git -C "$SRC" diff --cached --quiet || { echo "uncommitted changes: commit first, the test uses committed files only"; exit 1; }
git -C "$SRC" archive HEAD | tar -x -C "$T"
cd "$T"
echo "fresh tree at $T: $(ls | tr '\n' ' ')"
make build deploy test

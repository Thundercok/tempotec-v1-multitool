#!/bin/sh
# Put work/rockbox at the pinned upstream commit with our patches on top,
# on a branch named tempotecv1. Safe to re-run.
#
#   rockbox/apply.sh
#
# Refuses to run if work/rockbox has uncommitted changes: export them with
# `git format-patch` into rockbox/patches/ first, or they would be lost.
set -eu
PIN=bd3aa6088d37de29b13a7e9ef85e52a6a222fba3
URL=https://github.com/Rockbox/rockbox.git
here=$(cd "$(dirname "$0")" && pwd)
RB=$here/../../work/rockbox

if [ ! -d "$RB/.git" ]; then
  git clone -q "$URL" "$RB"
fi
cd "$RB"
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  echo "work/rockbox has uncommitted changes; export them to rockbox/patches first" >&2
  exit 1
fi
git cat-file -e "$PIN^{commit}" 2>/dev/null || git fetch -q --depth 1 origin "$PIN"
git checkout -q -B tempotecv1 "$PIN"
git am -q "$here"/patches/*.patch
git log --oneline "$PIN"..HEAD

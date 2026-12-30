#!/bin/bash
# Fails if a website change on main does not name its reviewer. A pull request counts as one change.
# Usage: check-reviewed.sh <last live commit> <new commit>
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

trailer() { git log --format="%(trailers:key=$1,valueonly,separator=%x0A)" "${@:2}"; }

# On its own line, so the script stops here if either commit can't be found.
changes=$(git rev-list --first-parent "$1..$2" -- website .github/workflows/website.yml .github/check-reviewed.sh)
reviewed_later=$(trailer Also-reviewed --first-parent "$1..$2")

unreviewed=0
for commit in $changes; do
  if [ -n "$(trailer Reviewed-by -1 "$commit")" ]; then continue; fi
  if grep -qxF "$commit" <<< "$reviewed_later"; then continue; fi
  git log -1 --format='Not reviewed: %H %s' "$commit"
  unreviewed=1
done
if [ "$unreviewed" = 1 ]; then echo 'See "Review" in website/README.md for how to clear this.'; fi
exit "$unreviewed"

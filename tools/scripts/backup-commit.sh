#!/usr/bin/env bash
# Stage everything (respecting .gitignore), commit with a timestamp, push if a remote exists.
# Not scheduled anywhere; run by hand. Set SYNC=1 to refresh from the workspace first.
set -euo pipefail
cd "$(dirname "$0")/.."
[ "${SYNC:-0}" = 1 ] && ./scripts/sync-from-workspace.sh
git add -A
if git diff --cached --quiet; then echo "nothing to commit"; else
  git commit -q -m "backup: $(date '+%Y-%m-%d %H:%M %Z')"
  echo "committed: $(git log -1 --format=%h)"
fi
if git remote get-url origin >/dev/null 2>&1; then git push origin HEAD; else echo "no remote, local commit only"; fi

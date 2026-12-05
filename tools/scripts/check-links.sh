#!/usr/bin/env bash
# Internal link checker for markdown files.
# Usage: tools/scripts/check-links.sh
# Scans all .md files, extracts local links (not http/https/anchors-only) and
# verifies the target exists relative to the linking file. Exits 1 if any broken.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
broken=0
total=0
while IFS= read -r f; do
  rel="${f#"$ROOT"/}"
  dir="$(dirname "$f")"
  # extract markdown link targets [text](target)
  while IFS= read -r target; do
    # skip external and pure anchors
    case "$target" in
      http*|\#*|mailto:*) continue ;;
    esac
    # strip anchor
    path="${target%%#*}"
    [ -z "$path" ] && continue
    # skip template placeholders and shell snippets
    case "$path" in
      *<*>|*$WT*|*$B/*|*"$*"|*/r/*|*/w/*|*" "*) continue ;;
    esac
    total=$((total+1))
    if [ ! -e "$dir/$path" ]; then
      echo "BROKEN: $rel -> $path"
      broken=$((broken+1))
    fi
  done < <(grep -oE '\]\([^)]+\)' "$f" 2>/dev/null | sed -E 's/^\]\(//; s/\)$//; s/\?.*//' | sort -u)
done < <(find "$ROOT" -name '*.md' -not -path '*/node_modules/*' -not -path '*/.git/*' | sort)
echo "checked $total local links across $(find "$ROOT" -name '*.md' -not -path '*/node_modules/*' -not -path '*/.git/*' | wc -l | tr -d ' ') files"
if [ "$broken" -gt 0 ]; then
  echo "FAIL: $broken broken link(s)"
  exit 1
fi
echo "OK: no broken internal links"

#!/bin/sh
set -eu
cd "$(dirname "$0")"
src=../../components/ai_buddy_apps
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for module in feed url dm; do
    cc -std=c11 -Wall -Wextra -Werror "$@" -I"$src" "t_patio_$module.c" \
        "$src/ab_patio_$module.c" -o "$tmp/$module"
    "$tmp/$module"
done

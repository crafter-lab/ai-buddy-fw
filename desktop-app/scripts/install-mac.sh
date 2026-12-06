#!/usr/bin/env bash
# Install the just-built app as the only visible copy: /Applications/AI Buddy.app.
# Then remove the bundle from target/ so Launchpad and Spotlight do not list a second copy.
set -euo pipefail
cd "$(dirname "$0")/.."
SRC="src-tauri/target/release/bundle/macos/AI Buddy.app"
DST="/Applications/AI Buddy.app"
if [[ ! -d $SRC ]]; then
    echo "install-mac: missing $SRC (run npm run build:mac first)" >&2
    exit 1
fi
ditto "$SRC" "$DST"
# Drop the build-tree bundle; the binary stays at src-tauri/target/release/ai-buddy-hub.
rm -rf "$SRC"
echo "install-mac: installed $DST ($(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$DST/Contents/Info.plist")) and removed the target bundle"

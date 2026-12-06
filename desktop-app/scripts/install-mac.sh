#!/usr/bin/env bash
# Install the just-built app as the only visible copy: /Applications/AI Buddy.app.
# Then remove the bundle from target/ so Launchpad and Spotlight do not list a second copy.
# Optional: set AI_BUDDY_SIGN_IDENTITY (or install a local self-signed "AI Buddy Local Dev" cert)
# to re-sign with a stable designated requirement; default ad-hoc builds also avoid Keychain
# re-prompts since 0.4.1 via `/usr/bin/security` ACLs in platform.rs.
set -euo pipefail
cd "$(dirname "$0")/.."
SRC="src-tauri/target/release/bundle/macos/AI Buddy.app"
DST="/Applications/AI Buddy.app"
if [[ ! -d $SRC ]]; then
    echo "install-mac: missing $SRC (run npm run build:mac first)" >&2
    exit 1
fi
SIGN_ID="${AI_BUDDY_SIGN_IDENTITY:-}"
if [[ -z "$SIGN_ID" ]] && security find-identity -v -p codesigning 2>/dev/null | grep -q '"AI Buddy Local Dev"'; then
    SIGN_ID="AI Buddy Local Dev"
fi
if [[ -n "$SIGN_ID" ]]; then
    codesign --force --deep --sign "$SIGN_ID" "$SRC"
    echo "install-mac: signed bundle with local identity '$SIGN_ID'"
fi
ditto "$SRC" "$DST"
# Drop the build-tree bundle; the binary stays at src-tauri/target/release/ai-buddy-hub.
rm -rf "$SRC"
echo "install-mac: installed $DST ($(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$DST/Contents/Info.plist")) and removed the target bundle"

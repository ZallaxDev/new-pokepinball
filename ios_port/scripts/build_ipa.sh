#!/usr/bin/env bash
# An unsigned IPA from the Xcode project that build_xcode.sh makes, on a Mac
# with Xcode 27.1 or later (the fold's calls are iOS 27.1's).
#   ios_port/scripts/build_ipa.sh PROJECT_FOLDER OUT.ipa
# Nobody's account is used: whoever installs it signs it with their own
# (AltStore, SideStore, Sideloadly).
set -euo pipefail
[ $# = 2 ] && [ -d "$1/PokePinball.xcodeproj" ] || { echo "build_ipa: PROJECT_FOLDER OUT.ipa"; exit 1; }
command -v xcodebuild >/dev/null || { echo "build_ipa: Xcode is missing"; exit 1; }
PROJECT="$(cd "$1" && pwd)"
mkdir -p "$(dirname "$2")"
OUT="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
xcodebuild -project "$PROJECT/PokePinball.xcodeproj" -scheme PokePinball -configuration Release \
    -sdk iphoneos -destination 'generic/platform=iOS' -derivedDataPath "$T/derived" \
    CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY= build
mkdir "$T/Payload"
cp -R "$T/derived/Build/Products/Release-iphoneos/PokePinball.app" "$T/Payload/"
# Without the debugger's map, which has this Mac's paths.
xcrun strip -S "$T/Payload/PokePinball.app/PokePinball"
rm -f "$OUT"
(cd "$T" && zip -qry -X "$OUT" Payload)
ls -l "$OUT"

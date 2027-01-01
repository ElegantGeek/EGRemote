#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

fail() {
    echo "Error: $*" >&2
    exit 1
}

if [[ -z "${NOTARY_PROFILE:-}" ]]; then
    fail "NOTARY_PROFILE is required for official macOS releases. Store credentials with 'xcrun notarytool store-credentials <profile> --apple-id <email> --team-id <TEAM_ID> --password <app-specific-password>' and pass NOTARY_PROFILE=<profile>."
fi

identities=$(security find-identity -v -p codesigning 2>&1) || fail "failed to query codesigning identities from keychain"

if [[ -z "${SIGN_IDENTITY:-}" ]]; then
    if [[ -n "${APPLE_TEAM_ID:-}" ]]; then
        SIGN_IDENTITY=$(awk -F'"' -v tid="(${APPLE_TEAM_ID})" '$2 ~ /^Developer ID Application:/ && index($2, tid) == length($2) - length(tid) + 1 {print $2; exit}' <<<"$identities")
    else
        SIGN_IDENTITY=$(awk -F'"' '$2 ~ /^Developer ID Application:/ {print $2; exit}' <<<"$identities")
    fi
fi

[[ -n "${SIGN_IDENTITY:-}" ]] || fail "no matching 'Developer ID Application' certificate found in keychain${APPLE_TEAM_ID:+ for team ${APPLE_TEAM_ID}}"
[[ "$SIGN_IDENTITY" == "Developer ID Application:"* ]] || fail "SIGN_IDENTITY must be a 'Developer ID Application:' identity (got: ${SIGN_IDENTITY})"
if [[ -n "${APPLE_TEAM_ID:-}" && "$SIGN_IDENTITY" != *"(${APPLE_TEAM_ID})" ]]; then
    fail "SIGN_IDENTITY '${SIGN_IDENTITY}' does not match APPLE_TEAM_ID '${APPLE_TEAM_ID}'"
fi
grep -Fq -- "\"${SIGN_IDENTITY}\"" <<<"$identities" || fail "SIGN_IDENTITY '${SIGN_IDENTITY}' was not found in valid codesigning identities"

export SIGN_IDENTITY
export HARDENED_RUNTIME=1

arch=${ARCH:-arm64}
[[ "$arch" == "arm64" ]] || fail "Official macOS release ships arm64 (Apple Silicon) only; ARCH=${arch} is not published."
version=$(/usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" Packaging/Info.plist)
dist="$PWD/dist"
mkdir -p "$dist"

../tailrtc/scripts/build_mbedtls_min.sh
EGREMOTE_UI_TEST=0 ./build.sh
app="$PWD/.build/EGRemote.app"
base="EGRemote-${version}-${arch}"
dmg_path="$dist/${base}.dmg"
staging="$dist/.dmg-staging"

verify_codesign_metadata() {
    local target="$1"
    local require_runtime="$2"
    local meta
    meta=$(codesign -dv --verbose=2 "$target" 2>&1) || fail "codesign metadata inspection failed for $target"
    grep -q '^Authority=Developer ID Application:' <<<"$meta" || fail "$target is not signed with Developer ID Application"
    if grep -q '^Signature=adhoc$' <<<"$meta"; then
        fail "$target has an ad-hoc signature"
    fi
    grep -q '^Timestamp=' <<<"$meta" || fail "$target is missing a secure timestamp"
    if [[ "$require_runtime" == "1" ]]; then
        grep -Eq '^CodeDirectory .*flags=.*\(runtime\)' <<<"$meta" || fail "$target is missing hardened runtime"
    fi
    if [[ -n "${APPLE_TEAM_ID:-}" ]]; then
        grep -Fxq "TeamIdentifier=${APPLE_TEAM_ID}" <<<"$meta" || fail "$target TeamIdentifier does not match APPLE_TEAM_ID=${APPLE_TEAM_ID}"
    else
        grep -Eq '^TeamIdentifier=[A-Z0-9]{10}$' <<<"$meta" || fail "$target is missing a valid TeamIdentifier"
    fi
}

rm -f "$dmg_path"
rm -rf "$staging"
mkdir -p "$staging"
cp -R "$app" "$staging/EGRemote.app"
ln -s /Applications "$staging/Applications"

hdiutil create -volname "EGRemote" -srcfolder "$staging" -fs HFS+ -fsargs "-c c=64,a=16,e=16" -layout NONE -ov -format ULMO "$dmg_path" >/dev/null
rm -rf "$staging"
if [[ "$arch" == "arm64" ]]; then
    python3 repack-dmg.py "$dmg_path" "$app/Contents/MacOS/EGRemote"
fi

codesign --force --sign "$SIGN_IDENTITY" --timestamp "$dmg_path"

echo "Submitting $dmg_path for Apple notarization (profile: $NOTARY_PROFILE)..."
notary_json=$(xcrun notarytool submit "$dmg_path" --keychain-profile "$NOTARY_PROFILE" --wait --output-format json)
echo "$notary_json"
notary_status=$(python3 -c 'import json,sys; print(json.load(sys.stdin).get("status",""))' <<<"$notary_json")
notary_id=$(python3 -c 'import json,sys; print(json.load(sys.stdin).get("id",""))' <<<"$notary_json")
if [[ "$notary_status" != "Accepted" ]]; then
    if [[ -n "$notary_id" ]]; then
        xcrun notarytool log "$notary_id" --keychain-profile "$NOTARY_PROFILE" >&2 || true
    fi
    fail "Apple notarization failed with status '${notary_status}' (id: ${notary_id})"
fi
xcrun stapler staple "$dmg_path"
xcrun stapler staple "$app"

codesign --verify --deep --strict "$app"
verify_codesign_metadata "$app" 1
xcrun stapler validate "$app"
spctl -a -t exec -vvv "$app"

codesign --verify --strict "$dmg_path"
verify_codesign_metadata "$dmg_path" 0
xcrun stapler validate "$dmg_path"
spctl -a -t open --context context:primary-signature -vvv "$dmg_path"

echo "Notarized and verified:"
ls -lh "$dmg_path"

bin_bytes=$(stat -f%z "$app/Contents/MacOS/EGRemote")
web_bytes=$(find "$app/Contents/Resources/Web" -type f -exec stat -f%z {} + | awk '{s+=$1} END {print s+0}')
dmg_bytes=$(stat -f%z "$dmg_path")
awk -v bin="$bin_bytes" -v web="$web_bytes" -v dmg="$dmg_bytes" 'BEGIN {
    printf "Size ledger (macOS):\n"
    printf "  Binary:             %d B (%.1f KB)\n", bin, bin/1000
    printf "  Web assets:         %d B (%.1f KB)\n", web, web/1000
    printf "  Installer (.dmg):   %d B (%.1f KB)\n", dmg, dmg/1000
}'

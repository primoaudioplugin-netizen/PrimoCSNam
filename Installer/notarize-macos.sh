#!/usr/bin/env bash
# Signs and notarizes the macOS artefacts (VST3, AU, Standalone.app).
#
# Required environment:
#   DEVELOPER_ID   e.g. "Developer ID Application: Your Name (TEAMID)"
#   APPLE_ID       Apple ID email for notarytool
#   APPLE_TEAM_ID  10-character team id
#   APP_PASSWORD   app-specific password for notarytool (store in keychain:
#                  xcrun notarytool store-credentials "PrimoCSNam" ...)
#
# Usage:
#   ./Installer/notarize-macos.sh [artefact-root]
#   Artefact root default: out/macos-full/PrimoCSNam_artefacts/Release
#
# A production build needs a paid Apple Developer ID certificate; without
# one this script cannot succeed. It is ready to run as-is once the
# certificate/credentials exist.
set -euo pipefail

ROOT="${1:-out/macos-full/PrimoCSNam_artefacts/Release}"

: "${DEVELOPER_ID:?Set DEVELOPER_ID (e.g. 'Developer ID Application: Name (TEAMID)')}"
: "${APPLE_ID:?Set APPLE_ID}"
: "${APPLE_TEAM_ID:?Set APPLE_TEAM_ID}"
: "${APP_PASSWORD:?Set APP_PASSWORD or use keychain profile}"
KEYCHAIN_PROFILE="${KEYCHAIN_PROFILE:-PrimoCSNam}"

sign_one() {
  local target="$1"
  echo "==> codesign $target"
  codesign --force --deep --options runtime --timestamp \
    --sign "$DEVELOPER_ID" "$target"
  codesign --verify --deep --strict --verbose=2 "$target"
}

for target in \
  "$ROOT/VST3/PrimoCSNam.vst3" \
  "$ROOT/AU/PrimoCSNam.component" \
  "$ROOT/Standalone/PrimoCSNam.app"; do
  if [ -e "$target" ]; then
    sign_one "$target"
  else
    echo "skip (not found): $target"
  fi
done

ZIP="$(mktemp -d)/PrimoCSNam-notarize.zip"
echo "==> zipping signed artefacts for notarization"
ditto -c -k --keepParent "$ROOT/VST3/PrimoCSNam.vst3" "$ZIP"

echo "==> submitting to notarytool"
SUBMISSION_JSON="$(xcrun notarytool submit "$ZIP" \
  --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APP_PASSWORD" \
  --keychain-profile "$KEYCHAIN_PROFILE" --wait --output-format json)"
echo "$SUBMISSION_JSON"

for target in \
  "$ROOT/VST3/PrimoCSNam.vst3" \
  "$ROOT/AU/PrimoCSNam.component" \
  "$ROOT/Standalone/PrimoCSNam.app"; do
  if [ -e "$target" ]; then
    echo "==> stapling $target"
    xcrun stapler staple "$target"
  fi
done

echo "Done. Verify with: spctl --assess --type execute -vv <target>"

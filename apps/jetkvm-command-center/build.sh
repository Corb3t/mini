#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

app=".build/JetKVMCommandCenter.app"
bin="$app/Contents/MacOS/JetKVMCommandCenterDevCheck"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" .build/snapshots
rm -f "$app/Contents/MacOS/JetKVMCommandCenter"

echo "=== Checking zero-build Preact/htm/Signals modules ==="
check_script=""
for candidate in \
  "$HOME/.agent-config/skills/preact-htm/scripts/check.py" \
  "$HOME/.gemini/config/skills/preact-htm/scripts/check.py"; do
  if [ -f "$candidate" ]; then
    check_script="$candidate"
    break
  fi
done
if [ -n "$check_script" ]; then
  python3 "$check_script" ui
else
  echo "ERROR: preact-htm/scripts/check.py not found" >&2
  exit 1
fi

echo "=== Bundling local WebKit document & portable HTML ==="
python3 export_portable.py --native --out "$app/Contents/Resources/CommandCenter.htm"
python3 export_portable.py --out ".build/JetKVM Command Center.html"

if [ ! -f "$app/Contents/Resources/AppIcon.icns" ]; then
  echo "=== Generating native macOS AppIcon.icns ==="
  rm -rf .build/AppIcon.iconset
  xcrun swift Swift/generate_icon.swift .build/AppIcon.iconset
  iconutil -c icns .build/AppIcon.iconset -o "$app/Contents/Resources/AppIcon.icns"
fi

cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key>
  <string>en</string>
  <key>CFBundleDisplayName</key>
  <string>JetKVM Command Center</string>
  <key>CFBundleExecutable</key>
  <string>JetKVMCommandCenterDevCheck</string>
  <key>CFBundleIconFile</key>
  <string>AppIcon</string>
  <key>CFBundleIdentifier</key>
  <string>app.corbet.jetkvm.commandcenter.devcheck</string>
  <key>CFBundleName</key>
  <string>JetKVM Command Center</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>2.2.0</string>
  <key>CFBundleVersion</key>
  <string>9</string>
  <key>LSMinimumSystemVersion</key>
  <string>14.0</string>
  <key>LSUIElement</key>
  <true/>
  <key>NSHighResolutionCapable</key>
  <true/>
  <key>NSAppTransportSecurity</key>
  <dict>
    <key>NSAllowsArbitraryLoads</key>
    <true/>
  </dict>
</dict>
</plist>
PLIST

cp THIRD_PARTY_NOTICES.md "$app/Contents/Resources/"

target="$(uname -m)-apple-macosx14.0"
echo "=== Compiling Swift host & live Tailscale/JetKVM service layer ==="
xcrun swiftc -parse-as-library -O \
  -target "$target" \
  -module-cache-path "$PWD/.build/Modules" \
  -swift-version 5 \
  Swift/Models.swift Swift/Services.swift Swift/KeychainAndDiscovery.swift Swift/JetKVMDeviceSession.swift Swift/LiveTailscaleCoordinator.swift Swift/WebBridge.swift Swift/NativeWindowsAndApp.swift \
  -o "$bin"

resolve_sign_identity() {
  if [ -n "${JETKVM_SIGN_IDENTITY:-}" ]; then
    echo "$JETKVM_SIGN_IDENTITY"
    return 0
  fi
  local identities sha
  identities="$(security find-identity -v -p codesigning 2>/dev/null || true)"
  for pattern in \
    '"JetKVM Command Center Local Dev"' \
    '"(Apple Development|Developer ID Application):[^"]*"'; do
    sha="$(echo "$identities" | sed -En "s/^[[:space:]]*[0-9]+\)[[:space:]]+([0-9A-F]{40})[[:space:]]+${pattern}.*/\1/p" | head -n 1)"
    if [ -n "$sha" ]; then
      echo "$sha"
      return 0
    fi
  done
  echo "-"
}

PROD_BUNDLE_ID="app.corbet.jetkvm.commandcenter"
SIGN_IDENTITY="$(resolve_sign_identity)"
sign_app() {
  local target_app="$1"
  local bundle_id="${2:-}"
  if [ -z "$bundle_id" ]; then
    bundle_id="$(plutil -extract CFBundleIdentifier raw "$target_app/Contents/Info.plist" 2>/dev/null || echo "$PROD_BUNDLE_ID")"
  fi
  xattr -cr "$target_app" 2>/dev/null || true
  if [ "$SIGN_IDENTITY" != "-" ]; then
    if codesign --force --deep --timestamp=none --sign "$SIGN_IDENTITY" --identifier "$bundle_id" "$target_app" 2>/dev/null; then
      codesign --verify --deep --strict "$target_app"
      return 0
    fi
    echo "WARN: codesign with $SIGN_IDENTITY failed, falling back to ad-hoc" >&2
  fi
  codesign -s - --force --deep --timestamp=none --identifier "$bundle_id" "$target_app"
  codesign --verify "$target_app"
}

LSREGISTER="/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"
sync_launchservices() {
  "$LSREGISTER" -u "$PWD/$app" 2>/dev/null || true
  if [ -d "$HOME/Applications/JetKVM Command Center.app" ]; then
    "$LSREGISTER" -f "$HOME/Applications/JetKVM Command Center.app" 2>/dev/null || true
  fi
}

sign_app "$app" "app.corbet.jetkvm.commandcenter.devcheck"
sync_launchservices
echo "Signed $app with identity: $SIGN_IDENTITY"

stop_installed_app() {
  pkill -x JetKVMCommandCenter 2>/dev/null || true
  pkill -x "JetKVM Command Center" 2>/dev/null || true
  for _ in 1 2 3 4 5 6 7 8; do
    if ! pgrep -x JetKVMCommandCenter >/dev/null 2>&1 && ! pgrep -x "JetKVM Command Center" >/dev/null 2>&1; then
      break
    fi
    sleep 0.2
  done
}

case "${1:-}" in
  --check)
    echo "=== Running WebUI daemon self-test ==="
    python3 serve.py --self-test
    echo "=== Running pure Swift + live WebKit verification gate ==="
    rm -rf .build/snapshots/*
    "$bin" --self-test
    sync_launchservices
    ;;
  --serve)
    shift
    exec python3 serve.py "$@"
    ;;
  --live-probe)
    echo "=== Running non-secret live Tailscale + JetKVM Mini telemetry & UI probe ==="
    shift
    "$bin" --live-probe "$@"
    sync_launchservices
    ;;
  --window)
    stop_installed_app
    shift
    target_bundle="$HOME/Applications/JetKVM Command Center.app"
    if [ ! -d "$target_bundle" ]; then
      target_bundle="$PWD/$app"
    fi
    open -n "$target_bundle" --args --window "$@"
    echo "Launched JetKVM Command Center via LaunchServices (window + menu bar, Live Tailscale mode)."
    ;;
  --run)
    stop_installed_app
    target_bundle="$HOME/Applications/JetKVM Command Center.app"
    if [ ! -d "$target_bundle" ]; then
      target_bundle="$PWD/$app"
    fi
    open "$target_bundle"
    echo "Launched JetKVM Command Center in the macOS menu bar (Live Tailscale mode)."
    ;;
  --install)
    stop_installed_app
    dest="$HOME/Applications/JetKVM Command Center.app"
    mkdir -p "$HOME/Applications"
    rm -rf "$dest"
    cp -R "$app" "$dest"
    mv "$dest/Contents/MacOS/JetKVMCommandCenterDevCheck" "$dest/Contents/MacOS/JetKVM Command Center"
    plutil -replace CFBundleExecutable -string "JetKVM Command Center" "$dest/Contents/Info.plist"
    plutil -replace CFBundleIdentifier -string "$PROD_BUNDLE_ID" "$dest/Contents/Info.plist"
    sign_app "$dest" "$PROD_BUNDLE_ID"
    sync_launchservices
    open "$dest"
    echo "Installed and launched: $dest"
    ;;
  *)
    echo "Built and signed $app"
    ;;
esac

#!/bin/bash
# Build, lint, self-test, snapshot, install, and launch JetKVM Command Center.
#
#   bash build.sh            validate preact-htm, bundle CommandCenter.htm, compile & sign JetKVMCommandCenter.app
#   bash build.sh --check    run preact-htm check.py, compile, run Swift + WebKit self-tests & write 31 snapshots
#   bash build.sh --window   compile and launch interactive macOS window + live menu bar item (Live Tailscale default)
#   bash build.sh --run      compile and launch menu-bar-only app (Live Tailscale default)
#   bash build.sh --install  install signed app to ~/Applications/JetKVM Command Center.app and launch in menu bar
set -euo pipefail
cd "$(dirname "$0")"

app=".build/JetKVMCommandCenter.app"
bin="$app/Contents/MacOS/JetKVMCommandCenter"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" .build/snapshots

echo "=== Checking zero-build Preact/htm/Signals modules ==="
python3 ~/.gemini/config/skills/preact-htm/scripts/check.py ui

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
  <key>CFBundleExecutable</key>
  <string>JetKVMCommandCenter</string>
  <key>CFBundleIconFile</key>
  <string>AppIcon</string>
  <key>CFBundleIdentifier</key>
  <string>com.corbet.jetkvm.commandcenter</string>
  <key>CFBundleName</key>
  <string>JetKVM Command Center</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>2.1.0</string>
  <key>CFBundleVersion</key>
  <string>8</string>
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
  Swift/Models.swift Swift/Services.swift Swift/LiveTailscaleCoordinator.swift Swift/WebBridge.swift Swift/NativeWindowsAndApp.swift \
  -o "$bin"

codesign -s - --force --timestamp=none "$app"
codesign --verify "$app"

case "${1:-}" in
  --check)
    echo "=== Running WebUI daemon self-test ==="
    python3 serve.py --self-test
    echo "=== Running pure Swift + live WebKit verification gate ==="
    rm -rf .build/snapshots/*
    "$bin" --self-test
    ;;
  --serve)
    shift
    exec python3 serve.py "$@"
    ;;
  --live-probe)
    echo "=== Running non-secret live Tailscale + JetKVM Mini telemetry & UI probe ==="
    "$bin" --live-probe
    ;;
  --window)
    pkill -x JetKVMCommandCenter 2>/dev/null || true
    nohup "$bin" --window >/dev/null 2>&1 &
    echo "Launched JetKVM Command Center (window + menu bar, Live Tailscale mode)."
    ;;
  --run)
    pkill -x JetKVMCommandCenter 2>/dev/null || true
    open "$app"
    echo "Launched JetKVM Command Center in the macOS menu bar (Live Tailscale mode)."
    ;;
  --install)
    pkill -x JetKVMCommandCenter 2>/dev/null || true
    dest="$HOME/Applications/JetKVM Command Center.app"
    mkdir -p "$HOME/Applications"
    rm -rf "$dest"
    cp -R "$app" "$dest"
    codesign -s - --force --timestamp=none "$dest"
    open "$dest"
    echo "Installed and launched: $dest"
    ;;
  *)
    echo "Built and signed $app"
    ;;
esac

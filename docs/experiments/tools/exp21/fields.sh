# usage: fields.sh <out.json>
S=${EXP21_DIR:?set EXP21_DIR to the work folder}; H=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
CHROME_BIN="$HOME/Library/Caches/ms-playwright/chromium-1259/chrome-mac-arm64/Google Chrome for Testing.app/Contents/MacOS/Google Chrome for Testing" UI_NODE_MODULES=${EXP21_ARM_A:-$HOME/.worktrees/jetkvm-mini/exp-21-arm-a}/frontend/jetkvm-ui/node_modules node $H/page_rpc.mjs http://192.168.1.111 getLocalVersion getDeviceHealth getNetworkSettings getAutoUpdateState getDevChannelState getUsbDebuggingState getUpdateApiUrl getWifiSettings getTailscaleStatus > "$1"

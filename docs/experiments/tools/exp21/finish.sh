S=${EXP21_DIR:?set EXP21_DIR to the work folder}; H=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); A=${EXP21_ARM_A:-$HOME/.worktrees/jetkvm-mini/exp-21-arm-a}
T=$H/..; UI=$A/frontend/jetkvm-ui
export PLAYWRIGHT_CHROMIUM_EXECUTABLE="$HOME/Library/Caches/ms-playwright/chromium-1259/chrome-mac-arm64/Google Chrome for Testing.app/Contents/MacOS/Google Chrome for Testing"
export CHROME_BIN="$PLAYWRIGHT_CHROMIUM_EXECUTABLE" UI_NODE_MODULES=$UI/node_modules
mkdir -p $S/cl $S/restore
if [ "${1:-}" != restore-only ]; then
  bash $H/fields.sh $S/cl/fields-before.json
  python3 -c "import json;d=json.load(open('$S/cl/fields-before.json'));print('combined load on', d['getLocalVersion']['systemVersion'], 'ts', d['getTailscaleStatus'].get('backendState'))"
  echo "combined load start $(date -u +%FT%TZ)"
  (cd $A && node tools/combined_load/runner/run.mjs $S/mac-mini-lan.env --image=$S/r2-bench-d/jetkvm-mini.bin --list=short --without=cloud,tailscale,wireguard,hid,httpsMountDisk,tfMountCdrom,audio,microphone,camera --out=$S/cl/out > $S/cl/run.log 2>&1); echo "combined load exit=$? $(date -u +%FT%TZ)"
  tail -15 $S/cl/run.log | cut -c1-250
  bash $H/fields.sh $S/cl/fields-after.json
  python3 -c "import json;d=json.load(open('$S/cl/fields-after.json'));print('after combined load', d['getLocalVersion']['systemVersion'], 'ts', d['getTailscaleStatus'].get('backendState'), 'band', d['getWifiSettings'].get('band'))"
fi
SHA=27939136cd2ba9ee34418b993b1f822c42d57d1e2d1f139d87599e676e6f119c; IMG=$S/restore-clean/jetkvm-mini.bin
GOT=$(shasum -a 256 $IMG | cut -d' ' -f1); echo "restore sha $GOT"; [ "$GOT" = "$SHA" ] || { echo "RESTORE SHA MISMATCH"; exit 10; }
bash $H/fields.sh $S/restore/fields-before.json
UP=$(python3 -c "import json;print(json.load(open('$S/restore/fields-before.json'))['getDeviceHealth']['uptimeSeconds'])")
echo "restore start $(date -u +%FT%TZ) uptime $UP"
(cd $A && INTEGRATION_BENCH=$S/mac-mini-lan.env INTEGRATION_IMAGE=$IMG timeout 600 node tools/integration/lib/install.mjs > $S/restore/flash.log 2>&1); echo "restore install exit=$?"; cut -c1-250 $S/restore/flash.log
node $T/wait_boot.mjs --url=http://192.168.1.111 --version=0.5.27-fork-a986922 --before-uptime=$UP --ui-root=$UI --timeout=900 > $S/restore/gate4.log 2>&1; echo "restore gate4 exit=$? $(date -u +%FT%TZ)"; tail -1 $S/restore/gate4.log | cut -c1-400
bash $H/fields.sh $S/restore/fields-after.json
python3 $H/fieldcmp.py $S/restore
python3 -c "import json;d=json.load(open('$S/restore/fields-after.json'));print('autoUpdate',d['getAutoUpdateState'],'devChannel',d['getDevChannelState'],'usbDebugging',d['getUsbDebuggingState'],'updateApiUrl',d['getUpdateApiUrl'],'wifi',{k:d['getWifiSettings'].get(k) for k in ('band','channel','connected')})"
curl -s -m 10 'http://192.168.1.111/webrtc/stats?details=1' | python3 -c 'import json,sys;d=json.load(sys.stdin);print("memoryOwners" in d, "videoTuning" in d)'
echo FINISH_DONE

# usage: soak.sh <arm c|d> <slot e.g. C1> [reboot]
set -u
S=${EXP21_DIR:?set EXP21_DIR to the work folder}; H=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); ARM=$1; SLOT=$2; MODE=${3:-flash}; D=$S/soaks/$SLOT; mkdir -p $D
T=$H/..; UI=${EXP21_ARM_A:-$HOME/.worktrees/jetkvm-mini/exp-21-arm-a}/frontend/jetkvm-ui
. $H/host_awake.sh; host_awake || { echo "SOAK REFUSED"; exit 17; }
export PLAYWRIGHT_CHROMIUM_EXECUTABLE="$HOME/Library/Caches/ms-playwright/chromium-1259/chrome-mac-arm64/Google Chrome for Testing.app/Contents/MacOS/Google Chrome for Testing"
export CHROME_BIN="$PLAYWRIGHT_CHROMIUM_EXECUTABLE" UI_NODE_MODULES=$UI/node_modules
case $ARM in
 c) SHA=9bc3a9c043eb4db38fc66c8475627aa93f834d8a5ca244aad933fecd98abf1b8; VER=0.5.27-exp21c.2;;
 d) SHA=9b7451f41e95474a0b94891295f00d55108935647733005553402ad4034e33a0; VER=0.5.27-exp21d.2;;
 *) echo bad arm; exit 9;;
esac
IMG=$S/r2-bench-$ARM/jetkvm-mini.bin
bash $H/fields.sh $D/fields-before.json
UP=$(python3 -c "import json;print(json.load(open('$D/fields-before.json'))['getDeviceHealth']['uptimeSeconds'])")
if [ "$MODE" = reboot ]; then
  echo "reboot start $(date -u +%FT%TZ) uptime $UP"
  node $H/page_rpc.mjs http://192.168.1.111 'reboot={"force":false}' > $D/reboot.json 2>&1; cat $D/reboot.json | cut -c1-200
else
  GOT=$(shasum -a 256 $IMG | cut -d' ' -f1)
  echo "sha $GOT"; [ "$GOT" = "$SHA" ] || { echo "SHA MISMATCH"; exit 10; }
  echo "flash start $(date -u +%FT%TZ) uptime $UP"
  (cd ${EXP21_ARM_A:-$HOME/.worktrees/jetkvm-mini/exp-21-arm-a} && INTEGRATION_BENCH=$S/mac-mini-lan.env INTEGRATION_IMAGE=$IMG timeout 420 node tools/integration/lib/install.mjs > $D/flash.log 2>&1); IE=$?; echo "install exit=$IE"; tail -3 $D/flash.log | cut -c1-200
  case $IE in 0|2) ;; *) echo "INSTALL FAILED"; exit 15;; esac
fi
node $T/wait_boot.mjs --url=http://192.168.1.111 --version=$VER --before-uptime=$UP --ui-root=$UI --timeout=600 > $D/gate4.log 2>&1; G=$?; echo "gate4 exit=$G $(date -u +%FT%TZ)"; tail -1 $D/gate4.log | cut -c1-400
[ $G = 0 ] || { echo "GATE4 FAILED"; exit 11; }
bash $H/fields.sh $D/fields-after.json
python3 $H/fieldcmp.py $D
hdmi() { curl -s -m 10 'http://192.168.1.111/webrtc/stats?details=1' | python3 -c 'import json,sys;h=json.load(sys.stdin)["hdmiReceiver"];print("ok" if (h["sync"] and h["detectedWidth"]==1920 and h["detectedHeight"]==1080 and h["detectedFps"]==30) else "missing", h["detectedWidth"],h["detectedHeight"],h["detectedFps"],h["sync"])'; }
H=$(hdmi); echo "hdmi $H"
case $H in ok*) ;; *) sleep 60; H=$(hdmi); echo "hdmi retry $H"; case $H in ok*) ;; *) echo "HDMI MISSING"; exit 12;; esac;; esac
node $T/target_screen.mjs --url=http://192.168.1.111 --out=$D --name=pre --settle=8 --ui-root=$UI | tail -1
magick $D/pre.png -crop 420x40+0+1040 -scale 300% $D/pre-count.png
OCR=$(tesseract $D/pre-count.png - --psm 7 2>/dev/null); TOP=$(magick $D/pre.png -crop 1920x24+0+0 -format '%[fx:int(mean.r*255)] %[fx:int(mean.b*255)]' info:)
echo "pre ocr '$OCR' top $TOP"
set -- $TOP
echo "$OCR" | grep -Eq 'n=25[0@oO]' && [ "$1" -lt 40 ] && [ "$2" -gt 150 ] || { echo "PAGE NOT CONFIRMED"; exit 13; }
node $T/target_screen.mjs --url=http://192.168.1.111 --out=$D --name=reload --reload-only --confirm-restart=5 --ui-root=$UI > $D/reload.out 2>&1 || { echo "RELOAD FAILED"; tail -3 $D/reload.out; exit 14; }; tail -1 $D/reload.out
magick $D/reload-restart.png -crop 420x40+0+1040 -scale 300% $D/reload-restart-count.png
python3 $H/restart_check.py $D/reload-tokens.json "$(tesseract $D/reload-restart-count.png - --psm 7 2>/dev/null)" || { echo "COUNTER DID NOT RESTART"; exit 16; }
echo "soak start $(date -u +%FT%TZ)"; touch $D/STARTED
node $T/soak_logger.mjs --url=http://192.168.1.111 --out=$D/log --seconds=1800 --ui-root=$UI --label=exp21-$SLOT > $D/logger.out 2>&1; echo "logger exit=$?"
node $T/target_screen.mjs --url=http://192.168.1.111 --out=$D --name=post --settle=8 --ui-root=$UI | tail -1
magick $D/post.png -crop 420x40+0+1040 -scale 300% $D/post-count.png
echo "post ocr '$(tesseract $D/post-count.png - --psm 7 2>/dev/null)'"
python3 $H/evaluate.py $D
echo SOAK_DONE

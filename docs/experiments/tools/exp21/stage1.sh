# usage: stage1.sh <slot>...   e.g. D1 C2 D2 C3 D3 ; unused counts in $S/unused.json
S=${EXP21_DIR:?set EXP21_DIR to the work folder}; H=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
for SLOT in "$@"; do
  ARM=$(echo $SLOT | cut -c1 | tr CD cd)
  NAME=$SLOT; MODE=flash; if [ -n "$FIRST_RERUN" ]; then NAME=${SLOT}r; MODE=reboot; FIRST_RERUN=; fi
  while :; do
    echo "=== $NAME start $(date -u +%FT%TZ) mode $MODE"
    bash $H/soak.sh $ARM $NAME $MODE > $S/soak-$NAME.log 2>&1; X=$?
    grep -E "install exit|gate4 exit|FIELD|after:|hdmi|pre ocr|soak start|logger exit|post ocr" $S/soak-$NAME.log | cut -c1-200
    [ $X = 0 ] || { echo "STOP soak.sh exit $X at $NAME"; exit 1; }
    R=$(python3 $H/decide.py $S/soaks/$NAME); echo "$NAME verdict: $R"
    case "$R" in
      COUNTED*) echo "$SLOT $NAME" >> $S/counted.txt; break;;
      UNUSED*) N=$(python3 -c "import json;print(json.load(open('$S/unused.json'))['$ARM'])")
         if [ "$N" -ge 1 ]; then echo "STOP second unused soak on arm $ARM ($NAME)"; exit 1; fi
         python3 -c "import json;d=json.load(open('$S/unused.json'));d['$ARM']+=1;json.dump(d,open('$S/unused.json','w'))"
         NAME=${SLOT}r; MODE=reboot; continue;;
      *) echo "STOP $R"; exit 1;;
    esac
  done
  case $SLOT in D*) i=$(echo $SLOT | cut -c2)
    CN=$(grep "^C$i " $S/counted.txt | tail -1 | cut -d' ' -f2); DN=$NAME
    python3 - $S/soaks/$CN $S/soaks/$DN <<'PY' || { echo "STOP rssi pair differs by more than 5 dB"; exit 1; }
import json,sys
c=json.load(open(sys.argv[1]+'/eval.json'))['rssi']['median']; d=json.load(open(sys.argv[2]+'/eval.json'))['rssi']['median']
print('pair rssi median C %s D %s diff %s'%(c,d,abs(c-d))); sys.exit(0 if abs(c-d)<=5 else 1)
PY
  ;; esac
done
echo STAGE1_DONE

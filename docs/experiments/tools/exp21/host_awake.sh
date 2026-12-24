# Sourced by soak.sh. host_awake refuses a soak unless this Mac runs on AC power with its lid open,
# then holds caffeinate (display, idle, disk and system sleep) until the calling script exits.
# In report 21 the viewer host's display turned off 12 min into soak D2r and the viewer lost video for 15 min.
host_awake() {
  pmset -g batt | head -1 | grep -q "'AC Power'" || { echo "HOST NOT ON AC POWER: $(pmset -g batt | head -1)"; return 1; }
  local lid; lid=$(ioreg -r -k AppleClamshellState -d 4 | awk -F'= ' '/"AppleClamshellState"/{print $2; exit}')
  [ "$lid" = "No" ] || { echo "HOST LID CLOSED OR UNKNOWN: '${lid}'"; return 1; }
  caffeinate -dims -w $$ & local caf=$!
  sleep 1
  local held; held=$(pmset -g assertions | grep -E "pid $caf\(caffeinate\)")
  for a in PreventUserIdleDisplaySleep PreventUserIdleSystemSleep PreventSystemSleep; do
    echo "$held" | grep -q " $a " || { echo "HOST NOT KEPT AWAKE: caffeinate $caf holds no $a"; kill $caf 2>/dev/null; return 1; }
  done
  echo "host awake: AC power, lid open, caffeinate pid $caf"
}

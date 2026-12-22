#!/bin/bash
# Logs forecasts every quarter hour into the git checkout in $1, saves each set as a commit,
# then updates the scorecard. Stops at once if the markets are closed.
#   RUN_MINUTES   how long to keep going (0 = one set)
#   PUSH          1 to push to the track-record branch after each set
#   TSA, SLOT     changed only by tests
set -u
dir=$1
tsa=${TSA:-live/build/tsa.exe}
slot=${SLOT:-900}
end=$(( $(date +%s) + ${RUN_MINUTES:-0} * 60 ))
saved=1
logged=0

save() {
  git -C "$dir" add -A
  git -C "$dir" diff --cached --quiet || git -C "$dir" commit -qm "$1 $(date -u +'%Y-%m-%d %H:%M') UTC"
  if [ "${PUSH:-0}" = 1 ]; then
    # A failed push is not lost: the commit stays and goes out with the next one.
    if git -C "$dir" push -q origin HEAD:track-record; then saved=1; else saved=0; fi
  fi
}

while :; do
  out=$("$tsa" log --data "$dir" 2>&1); ok=$?
  echo "$out"
  if [ $ok -ne 0 ]; then
    # Markets that were already logged are left alone by the second try.
    sleep $(( slot / 30 ))
    out=$("$tsa" log --data "$dir" 2>&1); ok=$?
    echo "$out"
  fi
  if [ $ok -eq 0 ] && ! grep -qv 'market closed' <<< "$out"; then echo "Markets are closed. Stopping."; break; fi
  logged=1
  save Forecasts

  now=$(date +%s)
  next=$(( (now / slot + 1) * slot + slot / 60 ))
  [ $next -ge $end ] && break
  sleep $(( next - now ))
done

if [ $logged -eq 1 ]; then
  "$tsa" report --data "$dir" || ok=1
  save Scorecard
fi

[ $saved -eq 1 ] || { echo "The last forecasts could not be pushed."; exit 1; }
exit $ok

#!/bin/bash
# Logs forecasts every quarter hour into the git checkout in $1 and saves each set as a commit.
#   RUN_MINUTES   how long to keep going (0 = one set)
#   PUSH          1 to push to the track-record branch after each set
#   TSA, SLOT, CLOSED_LIMIT   changed only by tests
set -u
dir=$1
tsa=${TSA:-live/build/tsa.exe}
slot=${SLOT:-900}
end=$(( $(date +%s) + ${RUN_MINUTES:-0} * 60 ))
closed_since=0
saved=1

save() {
  git -C "$dir" add -A
  git -C "$dir" diff --cached --quiet || git -C "$dir" commit -qm "Forecasts $(date -u +'%Y-%m-%d %H:%M') UTC"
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
  save

  now=$(date +%s)
  if [ $ok -eq 0 ] && ! grep -qv 'market closed' <<< "$out"; then
    [ $closed_since -eq 0 ] && closed_since=$now
    # Longer than the daily one-hour break: the weekend or a holiday.
    if [ $(( now - closed_since )) -ge ${CLOSED_LIMIT:-5400} ]; then echo "Markets are closed. Stopping."; break; fi
  else
    closed_since=0
  fi

  next=$(( (now / slot + 1) * slot + slot / 60 ))
  [ $next -ge $end ] && break
  sleep $(( next - now ))
done

[ $saved -eq 1 ] || { echo "The last forecasts could not be pushed."; exit 1; }
exit $ok

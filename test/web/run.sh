#!/usr/bin/env bash
# Regression net for the web companion (meshcored-companion's web service and page).
#
#   run.sh             service + page + contract suites (about 10 minutes: the contract scenarios run in real time)
#   run.sh --slow      also the slow one: a start-up stress loop
#   run.sh --mutants   also check that deliberate breaks in a copy of the page script and of the service logic are caught
#   run.sh --only service|page|contract|contract-service|mutants [name filters...]
#
# Starts its own throwaway nodes on 127.0.0.1:8090-8099 from fixture copies in a temp dir, stops them,
# prints one PASS/FAIL line per test and exits non-zero if anything failed.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
BIN=$REPO/.pio/build/linux_companion/meshcored-companion
SLOW=0; MUTANTS=0; ONLY=""; FILTERS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --slow) SLOW=1 ;;
    --mutants) MUTANTS=1 ;;
    --only) ONLY=$2; shift ;;
    *) FILTERS+=("$1") ;;
  esac
  shift
done

# the binary: build it when missing or older than its sources
if [ ! -x "$BIN" ] || [ -n "$(find "$REPO/src" "$REPO/examples/companion_radio" "$REPO/variants/linux" "$REPO/platformio.ini" -newer "$BIN" -type f -print -quit 2>/dev/null)" ]; then
  echo "building linux_companion ..."
  (cd "$REPO" && pio run -e linux_companion) > /tmp/webtest-build.log 2>&1 || { echo "FAIL build :: pio run -e linux_companion (see /tmp/webtest-build.log)"; exit 1; }
fi
node -e 'process.exit(Number(process.versions.node.split(".")[0]) >= 20 ? 0 : 1)' 2>/dev/null || { echo "FAIL setup :: Node.js 20 or later is needed"; exit 1; }
for p in $(seq 8090 8099); do
  if (exec 3<>/dev/tcp/127.0.0.1/$p) 2>/dev/null; then echo "FAIL setup :: port $p is in use (the suite needs 8090-8099)"; exit 1; fi
done

# short temp dir: Unix socket paths are limited to 108 bytes
export WEBTEST_TMP=$(mktemp -d /tmp/webtest.XXXXXX)
trap 'rm -rf "$WEBTEST_TMP"' EXIT
export PYTHONDONTWRITEBYTECODE=1
OUT=$WEBTEST_TMP/out.txt
: > "$OUT"
[ $SLOW = 1 ] && export WEBTEST_SLOW=1

suite() {   # name, command...
  local name=$1; shift
  if [ -n "$ONLY" ] && [ "$ONLY" != "$name" ]; then return 0; fi
  echo "=== $name"
  local log=$WEBTEST_TMP/$name.log
  "$@" "${FILTERS[@]}" > "$log" 2>&1
  local rc=$?
  grep -E '^(PASS|FAIL|SKIP|SUMMARY|    )' "$log"
  grep -E '^(PASS|FAIL|SKIP|SUMMARY)' "$log" >> "$OUT"
  if [ $rc != 0 ] && ! grep -q '^FAIL' "$log"; then
    echo "FAIL $name :: exited with $rc: $(tail -c 600 "$log" | tr '\n' ' ')" | tee -a "$OUT"
  fi
}
# The service's own delivery of direct messages is tested in real time (it has no time-scale switch), with
# its own pair of nodes on 8097/8098: it runs beside the other suites and its lines are printed after them.
BG_NAMES=(); BG_PIDS=()
bg_start() {   # name, command...
  local name=$1; shift
  if [ -n "$ONLY" ] && [ "$ONLY" != "$name" ]; then return 0; fi
  ( "$@" "${FILTERS[@]}" > "$WEBTEST_TMP/$name.log" 2>&1; echo $? > "$WEBTEST_TMP/$name.rc" ) &
  BG_NAMES+=("$name"); BG_PIDS+=($!)
}
bg_finish() {
  local i
  for i in "${!BG_NAMES[@]}"; do
    local name=${BG_NAMES[$i]} log=$WEBTEST_TMP/${BG_NAMES[$i]}.log
    wait "${BG_PIDS[$i]}"
    local rc; rc=$(cat "$WEBTEST_TMP/$name.rc" 2>/dev/null || echo 1)
    echo "=== $name"
    grep -E '^(PASS|FAIL|SKIP|SUMMARY|    )' "$log"
    grep -E '^(PASS|FAIL|SKIP|SUMMARY)' "$log" >> "$OUT"
    if [ "$rc" != 0 ] && ! grep -q '^FAIL' "$log"; then
      echo "FAIL $name :: exited with $rc: $(tail -c 600 "$log" | tr '\n' ' ')" | tee -a "$OUT"
    fi
  done
}
START=$(date +%s)
bg_start contract-service python3 "$HERE/contract/test_contract.py" --adapter service
suite service python3 "$HERE/test_service.py"
suite page python3 "$HERE/run_page.py"
suite contract python3 "$HERE/contract/test_contract.py"
# (the contract scenarios run in real time already: the service has no time-scale switch, so there is no second pass)
bg_finish
if [ $MUTANTS = 1 ] || [ "$ONLY" = mutants ]; then
  ONLY= suite mutants python3 "$HERE/mutants.py"
fi

PASSES=$(grep -c '^PASS' "$OUT"); FAILS=$(grep -c '^FAIL' "$OUT"); SKIPS=$(grep -c '^SKIP' "$OUT")
echo "=== summary"
grep '^SUMMARY' "$OUT"
echo "TOTAL passes=$PASSES fails=$FAILS skipped=$SKIPS in $(( $(date +%s) - START )) s"
[ "$FAILS" = 0 ] && [ "$PASSES" -gt 0 ]

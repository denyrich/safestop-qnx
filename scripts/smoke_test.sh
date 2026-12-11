#!/bin/sh
# smoke_test.sh — asserts the three demo behaviours. Exit non-zero on failure.
set -u
cd "$(dirname "$0")/.."
make -s safestop
fail=0
check() { # check <name> <needle> <file>
  if grep -q "$2" "$3"; then echo "PASS: $1";
  else echo "FAIL: $1 (missing '$2' in $3)"; fail=1; fi
}

./safestop --seconds 3 --csv /tmp/ss-clean.csv > /tmp/ss-clean.out 2>&1 || true
check "clean run E-STOPs" "E-STOP events    : 1" /tmp/ss-clean.out
check "clean run has no misses" "deadline misses (>20000 us)        : 0 /" /tmp/ss-clean.out
check "clean run verdict" "verdict          : CLEAN" /tmp/ss-clean.out
check "clean CSV has rows" "^1,2.9" /tmp/ss-clean.csv

./safestop --seconds 5 --fault stuck-sensor --csv /tmp/ss-stuck.csv > /tmp/ss-stuck.out 2>&1
rc=$?
[ "$rc" = "3" ] && echo "PASS: stuck-sensor exit code 3" || { echo "FAIL: stuck-sensor exit $rc (want 3)"; fail=1; }
check "watchdog trips" "watchdog FAILSAFE: TRIPPED" /tmp/ss-stuck.out
check "failsafe verdict" "FAILSAFE WORKED" /tmp/ss-stuck.out

./safestop --seconds 3 --fault slow-controller --csv /tmp/ss-slow.csv > /tmp/ss-slow.out 2>&1 || true
check "slow controller misses deadlines" "deadline misses (>20000 us)        : [1-9]" /tmp/ss-slow.out
check "slow controller does NOT trip watchdog" "watchdog FAILSAFE: no" /tmp/ss-slow.out

exit $fail

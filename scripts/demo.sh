#!/bin/sh
# demo.sh — the 60-second SafeStop demo (run from the repo root).
# 1. clean run: robot approaches the wall, E-STOP fires at ~2.5 s,
#    every cycle inside the 20 ms deadline.
# 2. stuck-sensor fault: watchdog must trip FAILSAFE (~exit code 3).
# 3. slow-controller fault: deadlines miss, p99 blows up, watchdog
#    must NOT trip (heartbeats are still alive).
set -eu
cd "$(dirname "$0")/.."
make -s safestop

echo "=== 1/3  clean run (expect E-STOP ~2.5 s, 0 deadline misses) ==="
./safestop --seconds 5 --csv log-clean.csv || true
echo
echo "=== 2/3  stuck-sensor fault (expect watchdog FAILSAFE, exit 3) ==="
./safestop --seconds 5 --fault stuck-sensor --csv log-stuck.csv || true
echo
echo "=== 3/3  slow-controller fault (expect deadline misses, no FAILSAFE) ==="
./safestop --seconds 5 --fault slow-controller --csv log-slow.csv || true
echo
echo "CSVs: log-clean.csv log-stuck.csv log-slow.csv"

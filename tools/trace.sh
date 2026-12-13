#!/usr/bin/env bash
# Records a 5 s kernel event trace on the guest while the system runs,
# copies it to build/atp.kev, and summarises atp's user events
# (100 = cycle start, 101 = cycle end with compute time in microseconds)
# with the SDP's traceprinter. Open build/atp.kev in the QNX Momentics
# System Profiler for the full timeline.
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck disable=SC1091
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null

ip=$(tools/vm-ip.sh)
tools/vm-ssh.sh 'tracelogger -s 5 -n 0 -f /tmp/atp.kev > /dev/null 2>&1; ls -l /tmp/atp.kev'
mkdir -p build
scp -q -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
    -i "$HOME/.ssh/id_ed25519" "root@$ip:/tmp/atp.kev" build/atp.kev
echo "trace copied to build/atp.kev"

traceprinter -f build/atp.kev > build/atp-trace.txt
starts=$(grep -c ':EVENT:100 ' build/atp-trace.txt || true)
ends=$(grep -c ':EVENT:101 ' build/atp-trace.txt || true)
echo "atp cycle starts in trace: $starts, cycle ends: $ends (expected about 500 each for 5 s)"

#!/usr/bin/env bash
# Starts the whole system on the QEMU guest and leaves it running:
# brake_rm and atp first, then the launcher (train_sim, advisor, dmi).
# Usage: tools/start-target.sh [supervised|legacy] [track_file]
# Logs on the guest: /tmp/atp_*.log
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-supervised}
track=${2:-scenarios/santiago.trk}
case "$mode" in supervised | legacy) ;; *) echo "mode must be supervised or legacy" >&2; exit 2 ;; esac

tools/vm-ssh.sh "for p in launcher advisor dmi train_sim atp brake_rm; do slay -f -Q \$p; done
cd /data/atp || exit 1
nohup ./brake_rm -u 0 > /tmp/atp_brake_rm.log 2>&1 < /dev/null &
sleep 0.5
nohup ./atp -t $track -m $mode > /tmp/atp_atp.log 2>&1 < /dev/null &
sleep 0.5
nohup ./launcher -d /data/atp -t $track > /tmp/atp_launcher.log 2>&1 < /dev/null &
sleep 1; echo started $mode on $track"

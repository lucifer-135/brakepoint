#!/usr/bin/env bash
# Builds the QNX programs and copies them, with the scenarios, to /data/atp
# on the QEMU guest. Running copies are stopped first so the files can be
# replaced.
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck disable=SC1091
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null
make target

ip=$(tools/vm-ip.sh)
scp_opts=(-q -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR
    -i "$HOME/.ssh/id_ed25519")
# slay gives up at the first name it cannot find, so stop each one separately,
# then give the processes a moment to exit before their files are replaced.
tools/vm-ssh.sh 'for p in launcher advisor dmi train_sim atp brake_rm; do slay -f -Q "$p"; done; sleep 0.5; mkdir -p /data/atp/scenarios; true'
scp "${scp_opts[@]}" build/x86_64/* "root@$ip:/data/atp/"
scp "${scp_opts[@]}" scenarios/*.trk "root@$ip:/data/atp/scenarios/"
echo "deployed to root@$ip:/data/atp"

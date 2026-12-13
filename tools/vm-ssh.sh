#!/usr/bin/env bash
# Runs a command on the QNX QEMU guest as root.
# The guest's host keys are regenerated with every image build, so host-key
# checking is off. Use this only for the local test VM.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
ip=$("$here/vm-ip.sh")
exec ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
    -o ConnectTimeout=5 -i "$HOME/.ssh/id_ed25519" "root@$ip" "$@"

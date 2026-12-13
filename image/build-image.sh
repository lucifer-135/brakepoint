#!/usr/bin/env bash
# Rebuilds the QNX QEMU image with the ATP boot snippets and starts it
# headless. brake_rm and atp start from the IFS before networking; the
# launcher starts from post_start. Run inside WSL.
# Usage: image/build-image.sh            (image dir: ~/qnx-work/qemu)
#        ATP_IMAGE_DIR=... image/build-image.sh
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
work=${ATP_IMAGE_DIR:-$HOME/qnx-work/qemu}
# shellcheck disable=SC1091
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null

make -C "$repo" target
mkdir -p "$work/local/snippets"
for f in "$repo"/image/snippets/*.custom; do
    sed "s|@REPO@|$repo|g" "$f" > "$work/local/snippets/$(basename "$f")"
done

cd "$work"
mkqnximage --stop > /dev/null 2>&1 || true
# This command keeps running for as long as QEMU does; run it in its own
# terminal or as a background job. QEMU is killed when the wsl.exe call that
# started it returns, so nothing here may return early: mkqnximage hands
# QEMU its stdout, and cat holds the script open until QEMU exits. QEMU runs
# with -nographic, which puts its monitor on stdin, so stdin is held open.
echo "building the image; QEMU then boots headless and this command keeps running"
echo "check the guest from another shell: tools/vm-ip.sh && tools/vm-ssh.sh 'pidin -f an'"
tail -f /dev/null | mkqnximage --type=qemu --noprompt --ssh-ident="$HOME/.ssh/id_ed25519.pub" \
    --build --run=-h 2>&1 | cat

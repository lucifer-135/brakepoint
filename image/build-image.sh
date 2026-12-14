#!/usr/bin/env bash
# Rebuilds the QNX QEMU image with the ATP boot snippets and starts it
# headless. brake_rm and atp start from the IFS before networking; the
# launcher starts from post_start. Run inside WSL.
# Usage: image/build-image.sh                  no security policy (~/qnx-work/qemu)
#        image/build-image.sh --secpol=open    policy generation (~/qnx-work/qemu-secure)
#        image/build-image.sh --secpol=secure  enforces image/secpol/atp.policy
#                                              (~/qnx-work/qemu-secure)
#        ATP_IMAGE_DIR=... overrides the image directory.
#        ATP_IMAGE_IP=192.168.122.50/24 gives the guest a static address, for
#        when the libvirt DHCP server is not running; then use ATP_VM_IP for
#        the tools.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
secpol=no
case "${1:-}" in
    "") ;;
    --secpol=open) secpol=open ;;
    --secpol=secure) secpol=secure ;;
    *) echo "usage: $0 [--secpol=open|--secpol=secure]" >&2; exit 2 ;;
esac
policy_opts=(--secpol="$secpol" --policy=none)
if [ "$secpol" = secure ]; then
    policy_opts=(--secpol=secure --policy="$repo/image/secpol/atp.policy")
fi
if [ -n "${ATP_IMAGE_IP:-}" ]; then
    policy_opts+=(--ip="$ATP_IMAGE_IP")
else
    policy_opts+=(--ip=dhcp)
fi
if [ "$secpol" = no ]; then
    work=${ATP_IMAGE_DIR:-$HOME/qnx-work/qemu}
else
    work=${ATP_IMAGE_DIR:-$HOME/qnx-work/qemu-secure}
fi
# shellcheck disable=SC1091
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null

make -C "$repo" target
mkdir -p "$work/local/snippets"
# Only one guest runs at a time: both images use the same bridge.
for dir in "$HOME/qnx-work/qemu" "$HOME/qnx-work/qemu-secure"; do
    if [ -d "$dir/output" ]; then
        (cd "$dir" && mkqnximage --stop > /dev/null 2>&1) || true
    fi
done
for f in "$repo"/image/snippets/*.custom; do
    sed "s|@REPO@|$repo|g" "$f" > "$work/local/snippets/$(basename "$f")"
done

cd "$work"
# This command keeps running for as long as QEMU does; run it in its own
# terminal or as a background job. QEMU is killed when the wsl.exe call that
# started it returns, so nothing here may return early: mkqnximage hands
# QEMU its stdout, and cat holds the script open until QEMU exits. QEMU runs
# with -nographic, which puts its monitor on stdin, so stdin is held open.
echo "building the image; QEMU then boots headless and this command keeps running"
echo "check the guest from another shell: tools/vm-ip.sh && tools/vm-ssh.sh 'pidin -f an'"
tail -f /dev/null | mkqnximage --type=qemu --noprompt --ssh-ident="$HOME/.ssh/id_ed25519.pub" \
    "${policy_opts[@]}" --build --run=-h 2>&1 | cat

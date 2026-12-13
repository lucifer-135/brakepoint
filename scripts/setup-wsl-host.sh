#!/usr/bin/env bash
# Installs the Ubuntu 24.04 (WSL2) host packages needed to build for QNX 8.0
# and boot a QNX 8.0 target in QEMU, following the QNX "QSTI on QEMU using WSL"
# codelab. Run it as your normal user; it asks for your sudo password.
set -euo pipefail

sudo apt-get update
sudo apt-get install -y \
  qemu-system-x86 qemu-utils qemu-kvm \
  libvirt-daemon-system libvirt-clients bridge-utils \
  net-tools openssh-client binutils curl unzip \
  libgtk-3-0t64

# Access to /dev/kvm and libvirt without sudo after the next login.
sudo usermod -aG kvm,libvirt "$USER"

# libvirt's "default" network provides the virbr0 bridge that QEMU uses.
sudo systemctl enable --now libvirtd
sudo virsh net-autostart default
# libvirtd can bring the network up on its own while this runs, so a failed
# net-start ("already active") is fine; check the end state instead.
sudo virsh net-start default 2>/dev/null || true
if ! sudo virsh net-list --name | grep -qx default; then
  echo "The libvirt default network is not active." >&2
  exit 1
fi

# Let qemu-bridge-helper attach guests to virbr0.
sudo mkdir -p /etc/qemu
echo "allow virbr0" | sudo tee /etc/qemu/bridge.conf >/dev/null
sudo chmod 640 /etc/qemu/bridge.conf
sudo chown root:kvm /etc/qemu/bridge.conf
# mkqnximage's check-net refuses to start QEMU unless the helper is setuid root,
# because it creates the guest's tap device on virbr0.
sudo chmod u+s /usr/lib/qemu/qemu-bridge-helper

ip -brief addr show virbr0
echo "Host setup finished. Run 'wsl --shutdown' from Windows once so the new groups apply."

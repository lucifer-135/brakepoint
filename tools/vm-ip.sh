#!/usr/bin/env bash
# Prints the IPv4 address of the QNX QEMU guest: $ATP_VM_IP if set, otherwise
# the newest DHCP lease on the libvirt default network (the address changes
# on every boot).
set -euo pipefail
if [ -n "${ATP_VM_IP:-}" ]; then
    echo "$ATP_VM_IP"
    exit 0
fi
ip=$(virsh -c qemu:///system net-dhcp-leases default |
    awk '$4 == "ipv4" {print $1 " " $2 " " $5}' | sort | tail -1 | awk '{print $3}' | cut -d/ -f1)
if [ -z "$ip" ]; then
    echo "vm-ip: no DHCP lease found; is the QNX VM running?" >&2
    exit 1
fi
echo "$ip"

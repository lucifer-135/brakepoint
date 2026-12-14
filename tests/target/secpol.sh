#!/usr/bin/env bash
# Checks the security policy image variant (image/build-image.sh --secpol=secure)
# on the running guest.
#   types           brake_rm, atp, train_sim and dmi run with their policy types.
#   dmi_root_write  a dmi started as root but with type dmi_t cannot open
#                   /dev/brake for writing: the policy refuses it even though
#                   the user ID check alone would allow root.
#   atp_drives      the train has moved, so atp (type atp_t) could release
#                   the brake: brake_rm holds it applied until atp writes.
set -uo pipefail
cd "$(dirname "$0")/../.."

fail=0
vm() { tools/vm-ssh.sh "$@"; }
result() {
    if [ "$1" -eq 0 ]; then echo "PASS $2"; else echo "FAIL $2: $3"; fail=1; fi
}

types=$(vm "pidin -f an_" 2>&1)
ok=0
for pair in brake_rm:brake_rm_t atp:atp_t train_sim:sim_t dmi:dmi_t; do
    name=${pair%%:*} type=${pair#*:}
    echo "$types" | grep -E "/$name +$type" > /dev/null || ok=1
done
result $ok "types: brake_rm_t, atp_t, sim_t, dmi_t" "$(echo "$types" | grep -E 'brake_rm|/atp|train_sim|dmi')"

# dmi prints its write access to /dev/brake at startup, then waits for a client.
out=$(vm "on -T dmi_t -u 0:0 /data/atp/dmi -p 5599 -t /data/atp/scenarios/santiago.trk > /tmp/atp_dmi_probe.log 2>&1 < /dev/null &
p=\$!; sleep 1; kill -9 \$p; cat /tmp/atp_dmi_probe.log" 2>&1)
echo "$out" | grep -q "uid 0, write access to /dev/brake: Operation not permitted"
result $? "dmi_root_write: root with type dmi_t refused write to /dev/brake" "$out"

status=$(vm "/data/atp/atpctl status" 2>&1)
pos=$(echo "$status" | tr ' ' '\n' | grep "^sim_pos_m=" | cut -d= -f2)
awk -v p="${pos:-0}" 'BEGIN { exit !(p > 100) }'
result $? "atp_drives: train moved ${pos:-?} m under the policy" "$status"

[ $fail -eq 0 ]

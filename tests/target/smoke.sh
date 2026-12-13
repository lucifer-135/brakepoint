#!/usr/bin/env bash
# End-to-end check on the QEMU guest. Run tools/deploy.sh first.
#   supervised_run  Santiago approach under supervision: the supervisor brakes
#                   before 2400 m and the train does not derail.
#   deadman         atp stopped with SIGSTOP: the brake stage latches the
#                   emergency brake within 100 ms.
set -uo pipefail
cd "$(dirname "$0")/../.."

D=/data/atp
fail=0
status=""

vm() { tools/vm-ssh.sh "$@"; }
field() { echo "$status" | tr ' ' '\n' | grep "^$1=" | head -1 | cut -d= -f2; }
lt() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(a < b) }'; }

# Background only simple commands with every stream redirected: a
# backgrounded "cd && cmd" list keeps a subshell holding the SSH session open.
vm "for p in train_sim atp brake_rm; do slay -f -Q \$p; done; rm -f /tmp/atp_*.log; cd $D || exit 1
nohup ./brake_rm -u 0 > /tmp/atp_brake_rm.log 2>&1 < /dev/null &
sleep 0.5
nohup ./atp -t scenarios/santiago.trk -m supervised > /tmp/atp_atp.log 2>&1 < /dev/null &
sleep 0.5
nohup ./train_sim -t scenarios/santiago.trk -s 42 > /tmp/atp_train_sim.log 2>&1 < /dev/null &
sleep 0.2; echo started"

# The run takes about three minutes of real time; poll until the train stops.
for _ in $(seq 1 60); do
    sleep 5
    status=$(vm "$D/atpctl status")
    if [ "$(field derailed)" = 1 ] || lt "$(field sim_v_kmh)" 0.1; then
        break
    fi
done

first_brake=$(field first_brake_m)
if [ "$(field derailed)" = 0 ] && lt 0 "$first_brake" && lt "$first_brake" 2400 &&
    lt 1000 "$(field sim_pos_m)"; then
    echo "PASS supervised_run (first brake at ${first_brake} m, stopped at $(field sim_pos_m) m)"
else
    echo "FAIL supervised_run"
    echo "$status"
    fail=1
fi

out=$(vm "slay -f -Q -s SIGSTOP atp; sleep 0.3; cat /dev/brake; slay -f -Q -s SIGCONT atp; sleep 0.2;
grep 'dead-man trip' /tmp/atp_brake_rm.log")
trip_ms=$(echo "$out" | sed -n 's/.*no command for \([0-9]*\) ms.*/\1/p' | head -1)
if echo "$out" | grep -q 'applied=2 latched=1 deadman_trips=1' && [ -n "$trip_ms" ] &&
    [ "$trip_ms" -le 100 ]; then
    echo "PASS deadman (emergency brake latched after ${trip_ms} ms without a command)"
else
    echo "FAIL deadman"
    echo "$out"
    fail=1
fi

vm "for p in train_sim atp brake_rm; do slay -f -Q \$p; done; true"
if [ "$fail" != 0 ]; then
    echo "--- target logs ---"
    vm "tail -n 20 /tmp/atp_brake_rm.log /tmp/atp_atp.log /tmp/atp_train_sim.log"
fi
exit "$fail"

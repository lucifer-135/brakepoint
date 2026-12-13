#!/usr/bin/env bash
# End-to-end check on the QEMU guest. Run tools/deploy.sh first.
#   supervised_run  Santiago approach under supervision: the supervisor brakes
#                   before 2400 m and the train does not derail.
#   deadman         atp stopped with SIGSTOP: the brake stage latches the
#                   emergency brake within 100 ms.
#   launcher_restart     dmi killed: the launcher restarts it within 1 s.
#   guard_relax          advisor asks to narrow the margin: atp refuses.
#   brake_write_refused  uid 1000 (and dmi) cannot open /dev/brake for writing.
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

# Whole system under the launcher: train_sim, advisor and dmi (as uid 1000).
vm "for p in launcher advisor dmi train_sim atp brake_rm; do slay -f -Q \$p; done; cd $D || exit 1
nohup ./brake_rm -u 0 > /tmp/atp_brake_rm.log 2>&1 < /dev/null &
sleep 0.5
nohup ./atp -t scenarios/santiago.trk -m supervised > /tmp/atp_atp.log 2>&1 < /dev/null &
sleep 0.5
nohup ./launcher -d $D -t scenarios/santiago.trk > /tmp/atp_launcher.log 2>&1 < /dev/null &
sleep 2; echo started"

out=$(vm "slay -f -Q dmi; sleep 1; grep 'restart dmi' /tmp/atp_launcher.log")
if echo "$out" | grep -q 'restart dmi 1'; then
    echo "PASS launcher_restart (dmi killed, restarted within 1 s)"
else
    echo "FAIL launcher_restart"
    echo "$out"
    fail=1
fi

status=$(vm "$D/atpctl ai relax; sleep 1; $D/atpctl status; $D/atpctl ai clean")
relax=$(echo "$status" | tr ' ' '\n' | grep '^relax_blocked=' | cut -d= -f2)
if [ -n "$relax" ] && [ "$relax" -gt 0 ] && echo "$status" | grep -q 'e_final=0.0258'; then
    echo "PASS guard_relax (${relax} requests to narrow the margin refused, margin unchanged)"
else
    echo "FAIL guard_relax"
    echo "$status"
    fail=1
fi

out=$(vm "on -u 1000:1000 $D/atpctl brake-write 0 2>&1; grep 'write access' /tmp/atp_launcher.log")
if echo "$out" | grep -q 'open /dev/brake for writing: Operation not permitted' &&
    echo "$out" | grep -q 'uid 1000, write access to /dev/brake: Operation not permitted'; then
    echo "PASS brake_write_refused (uid 1000 and dmi get EPERM)"
else
    echo "FAIL brake_write_refused"
    echo "$out"
    fail=1
fi

vm "for p in launcher advisor dmi train_sim atp brake_rm; do slay -f -Q \$p; done; true"
if [ "$fail" != 0 ]; then
    echo "--- target logs ---"
    vm "tail -n 20 /tmp/atp_brake_rm.log /tmp/atp_atp.log /tmp/atp_train_sim.log /tmp/atp_launcher.log"
fi
exit "$fail"

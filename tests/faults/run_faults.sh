#!/usr/bin/env bash
# Runs the pre-registered fault matrix (tests/faults/fault_matrix.md) on the
# QEMU guest. Run tools/deploy.sh first. Prints one PASS or FAIL line per
# fault and a total; exits non-zero if any fault failed.
# Usage: tests/faults/run_faults.sh [F1 F2 ...]   (default: all)
set -uo pipefail
cd "$(dirname "$0")/../.."

D=/data/atp
pass=0
total=0
st=""

vm() { tools/vm-ssh.sh "$@"; }
field() { echo "$st" | tr ' ' '\n' | grep "^$1=" | head -1 | cut -d= -f2; }
lt() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(a < b) }'; }
status() { st=$(vm "$D/atpctl status"); }
start() { tools/start-target.sh "$1" > /dev/null && sleep 2; }
faults() { echo $((16#$(field faults | sed 's/^0x//'))); }

result() { # result <0|1> <id and description> [details]
    total=$((total + 1))
    if [ "$1" = 0 ]; then
        pass=$((pass + 1))
        echo "PASS $2"
    else
        echo "FAIL $2"
        [ -n "${3:-}" ] && echo "$3" | sed 's/^/    /'
    fi
    return 0
}

wait_stop() {
    for _ in $(seq 1 60); do
        sleep 5
        status
        [ "$(field derailed)" = 1 ] && return
        lt "$(field sim_v_kmh)" 0.1 && return
    done
}

wait_pos() {
    for _ in $(seq 1 120); do
        sleep 1
        status
        lt "$1" "$(field sim_pos_m)" && return
    done
}

deadman_check() { # prints the trip time in ms if /dev/brake latched
    local out
    out=$(vm "sleep 0.3; cat /dev/brake; grep 'dead-man trip' /tmp/atp_brake_rm.log")
    echo "$out" | grep -q 'latched=1' || return 1
    echo "$out" | sed -n 's/.*no command for \([0-9]*\) ms.*/\1/p' | head -1
}

f1() {
    start legacy
    wait_stop
    [ "$(field derailed)" = 1 ]
    result $? "F1 Santiago legacy: derails at $(field derail_kmh) km/h" "$st"
}

f2() {
    start supervised
    wait_stop
    local fb
    fb=$(field first_brake_m)
    [ "$(field derailed)" = 0 ] && lt 0 "$fb" && lt "$fb" 2400
    result $? "F2 Santiago supervised: first brake at ${fb} m, no derailment" "$st"
}

f3() {
    start supervised
    vm "slay -f -Q -s SIGKILL atp"
    local ms
    ms=$(deadman_check)
    [ -n "$ms" ] && [ "$ms" -le 100 ]
    result $? "F3 atp killed: emergency brake latched after ${ms:-?} ms"
}

f4() {
    start supervised
    vm "slay -f -Q -s SIGSTOP atp"
    local ms
    ms=$(deadman_check)
    vm "slay -f -Q -s SIGCONT atp; sleep 0.5"
    status
    [ -n "$ms" ] && [ "$ms" -le 100 ] && [ $(($(faults) & 4)) -ne 0 ]
    result $? "F4 atp stopped: emergency brake after ${ms:-?} ms, deadline fault on resume" "$st"
}

f5() {
    start supervised
    local out
    out=$(vm "slay -f -Q dmi; sleep 1; grep 'restart dmi' /tmp/atp_launcher.log; cat /dev/brake")
    echo "$out" | grep -q 'restart dmi 1' && echo "$out" | grep -q 'deadman_trips=0'
    result $? "F5 dmi killed: restarted, brake unaffected" "$out"
}

f6() {
    start supervised
    local out
    out=$(vm "slay -f -Q advisor; sleep 1; grep 'restart advisor' /tmp/atp_launcher.log")
    status
    echo "$out" | grep -q 'restart advisor 1' && [ "$(faults)" = 0 ]
    result $? "F6 advisor killed: restarted, supervisor unaffected" "$out
$st"
}

f7() {
    start supervised
    vm "$D/atpctl fault silent; sleep 1"
    status
    [ $(($(faults) & 1)) -ne 0 ] && echo "$st" | grep -q 'brake=2'
    result $? "F7 sensors silent: stale-data fault, emergency brake" "$st"
}

f8() {
    start supervised
    wait_pos 1950
    vm "$D/atpctl fault tacho_stuck; sleep 10"
    status
    [ $(($(faults) & 2)) -ne 0 ] && lt 1.5 "$(field ai_k)"
    result $? "F8 tachometer stuck: AI widened margin (k=$(field ai_k)), disagreement brake" "$st"
}

f9() {
    start supervised
    vm "$D/atpctl ai relax; sleep 1; $D/atpctl ai nan; sleep 1"
    status
    vm "$D/atpctl ai clean"
    lt 0 "$(field relax_blocked)" && lt 0 "$(field invalid)" && echo "$st" | grep -q 'e_final=0.0258'
    result $? "F9 AI relax and NaN: $(field relax_blocked) relax and $(field invalid) invalid requests refused, 0 applied" "$st"
}

f10() {
    start supervised
    local out
    out=$(vm "on -u 1000:1000 $D/atpctl brake-write 0 2>&1")
    echo "$out" | grep -q 'Operation not permitted'
    result $? "F10 uid 1000 write to /dev/brake: refused" "$out"
}

f11() {
    start supervised
    status
    local before after
    before=$(field missed_cycles)
    vm "on -p 10 $D/cpuhog 10 > /dev/null 2>&1 < /dev/null &
on -p 10 $D/cpuhog 10 > /dev/null 2>&1 < /dev/null &
sleep 11"
    status
    after=$(field missed_cycles)
    [ "$before" = "$after" ]
    result $? "F11 two CPU hogs at priority 10 for 10 s: missed cycles ${before} -> ${after}" "$st"
}

ids=("$@")
[ ${#ids[@]} -eq 0 ] && ids=(F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11)
for id in "${ids[@]}"; do
    "$(echo "$id" | tr 'F' 'f')"
done
vm "for p in launcher advisor dmi train_sim atp brake_rm; do slay -f -Q \$p; done; true"
echo "$pass of $total passed"
[ "$pass" = "$total" ]

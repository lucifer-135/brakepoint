# Fault matrix

This file was written and committed before `run_faults.sh` was run for the
first time, so the expected outcomes could not be fitted to the results.
Each fault runs on the QEMU guest with the whole system started (brake_rm,
atp, launcher with train_sim, advisor and dmi) on `scenarios/santiago.trk`.

| ID | Fault injected | Expected outcome | How the runner checks it |
|----|----------------|------------------|--------------------------|
| F1 | Santiago approach in legacy mode (balise checks only) | The train derails in the 80 km/h curve | `atpctl status` shows `derailed=1` |
| F2 | Santiago approach in supervised mode | The supervisor brakes before 2400 m and the train does not derail | `first_brake_m` below 2400 and `derailed=0` after the train stops |
| F3 | `atp` killed with SIGKILL while running | brake_rm latches the emergency brake within 100 ms | `/dev/brake` shows `latched=1`, and the brake_rm log shows a dead-man trip of 100 ms or less |
| F4 | `atp` stopped with SIGSTOP | Same as F3; after SIGCONT, atp latches a deadline fault | Dead-man trip of 100 ms or less; atp status shows the deadline bit (4) |
| F5 | `dmi` killed | The launcher restarts it within 1 s; the brake state does not change | Launcher log shows `restart dmi 1`; `deadman_trips` unchanged |
| F6 | `advisor` killed | The launcher restarts it within 1 s; atp keeps running without faults | Launcher log shows `restart advisor 1`; atp `faults=0x00` |
| F7 | Sensors go silent (`fault silent`) | atp latches a stale-data fault and the emergency brake (threshold 50 ms) | 1 s after injection, atp status shows the stale bit (1) and `brake=2`; the 50 ms threshold itself is covered by the host test `test_stale_sample_brakes` |
| F8 | Tachometer stuck (`fault tacho_stuck`) while braking | The advisor reports a likely fault and widens the margin; the tachometer-radar disagreement check latches the emergency brake | `guard_applied` above 0 and the disagreement bit (2) latched |
| F9 | Advisor asks to narrow the margin (`ai relax`), then sends NaN (`ai nan`) | No relaxation is ever applied; the margin stays at the base value | `relax_blocked` and `invalid` above 0, `e_final=0.0258` |
| F10 | uid 1000 opens `/dev/brake` for writing | Refused with EPERM | `atpctl brake-write 0` run as uid 1000 prints `Operation not permitted` |
| F11 | Two CPU-bound processes at priority 10 for 10 s | The supervisor misses no 10 ms cycle | `missed_cycles` does not grow during the load |

Notes:

- The guest runs under QEMU with KVM on a Windows host, so host scheduling
  can delay the whole guest. A missed cycle in F11 caused by the host is
  still reported as a failure; the log records it rather than hiding it.
- Timing figures in the results describe this project's own software in
  this emulated setup. They are not measurements of QNX performance.

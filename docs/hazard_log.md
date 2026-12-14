# Hazard log

This project is a hackathon prototype. It is not certified, it has not been
assessed against EN 50126, EN 50128 or EN 50129, and it must not be used to
protect a real train. The log records the hazards the design was built
around, so a reader can check each mitigation against the code and the tests.

Fault IDs (F1 to F11) refer to `tests/faults/fault_matrix.md`. Test names
refer to the host tests in `tests/host/`.

## H1: The train exceeds a safe speed and nothing brakes

Cause: a speed restriction ahead (the 80 km/h curve in the Santiago
scenario) is not supervised, or the driver does not react.

Mitigation:
- `atp` supervises the line speed ceiling and every lower target ahead with
  ETCS-style emergency brake deceleration (EBD) curves and the
  indication, permitted, warning, service and emergency intervention levels
  (`common/braking.c`).
- An emergency brake intervention latches until the train stands still and
  the driver resets it (`request_reset` in `common/atp_core.c`).
- The speed used for supervision includes the speed measurement error
  (2.58 % plus 2 km/h), so a sensor that reads low does not delay braking.

Evidence: F1 (legacy mode derails), F2 (supervised mode stops safely);
`test_santiago_supervised_safe`, `test_supervised_brakes_before_curve`,
`test_latched_until_reset`, `test_reset_rejected_while_moving`.

## H2: The train brakes when it does not need to

Cause: margins that are too wide, or a supervision rule that applies a
target margin to a train that is already at the target speed.

Mitigation:
- Target supervision is capped at the target's own ceiling margins. A run on
  the QEMU target found an unneeded emergency brake at 3944 m and 76 km/h;
  the cap fixed it.
- The AI advisor can widen the speed-error margin by at most a factor of 3,
  so its effect on availability is bounded.

Evidence: F2 (no emergency brake latched on the supervised run);
`test_target_limits_capped_at_target_ceiling`, `test_normal_cruise_no_brake`,
`test_below_target_speed_is_normal`.

Residual risk: an advisor false positive brakes earlier than needed. This
costs time, not safety.

## H3: Speed or position data is lost or wrong

Cause: a silent sensor, a stuck or drifting tachometer, wheel slip or slide,
or samples that arrive out of order.

Mitigation:
- A sample older than 50 ms latches the emergency brake (stale fault).
- A tachometer and radar disagreement above 10 km/h for 5 cycles latches the
  emergency brake (disagreement fault).
- A sequence number or odometer that goes backwards latches the emergency
  brake.
- Until the first sample arrives, `atp` commands the emergency brake.

Evidence: F7 (sensors silent), F8 (tachometer stuck);
`test_stale_sample_brakes`, `test_disagreement_brakes_after_5_cycles`,
`test_seq_backwards_brakes`, `test_odo_backwards_brakes`,
`test_no_data_yet_brakes_unlatched`.

## H4: The supervisor misses its deadline or stops running

Cause: CPU load from other processes, a crash, or a stopped process.

Mitigation:
- `atp` runs a 10 ms periodic timer pulse at `SCHED_FIFO` priority 50. Every
  non-safety process runs at a lower priority (simulator 45, launcher 20,
  advisor 12, display 10).
- A gap over 30 ms, or 3 missed cycles, latches the emergency brake
  (deadline fault).
- `brake_rm` holds a dead-man timer: if no command arrives for 50 ms it
  applies and latches the emergency brake, whatever state `atp` is in.

Evidence: F3 (`atp` killed), F4 (`atp` stopped), F11 (two CPU hogs);
`test_three_missed_cycles_brake`, `test_time_jump_counts_as_missed`,
`test_deadman_trips_after_50ms`.

Residual risk: F11 failed in one of four runs. Kernel traces showed that
the host had not run the guest's virtual CPUs for 8 to 13 ms during each
missed cycle. No miss reached the 30 ms limit and no three came in a row,
so the deadline fault did not latch. On a host that pauses the guest for
longer, the supervisor would latch the emergency brake, which is the safe
outcome.

## H5: The track data is missing, wrong or ends early

Cause: a damaged or incomplete track file, or a train that runs past the
end of the data.

Mitigation:
- The track loader rejects a missing file, gaps between segments and unknown
  keywords, and `atp` refuses to start without a valid track.
- The end of the track data is a target with speed 0, so the train is
  stopped before it.
- In the boot image, the track file sits in the read-only image file system
  next to `atp`.

Evidence: `test_track_rejects_missing_file`, `test_track_rejects_gap`,
`test_track_rejects_unknown_keyword`, `test_track_end_is_target`.

## H6: The driver display disagrees with the brake, or interferes with it

Cause: a display crash or hang, or a display process that writes to the
brake.

Mitigation:
- The display (`dmi`) is not in the safety path. It reads a status snapshot
  from shared memory with a sequence lock and has one writer per segment.
- The launcher starts `dmi` as uid 1000. `brake_rm` refuses write access to
  `/dev/brake` for every user ID except the one it was started with.
- In the image built with the security policy, a write open also needs the
  `brake` `write` permission, which only the supervisor's type `atp_t`
  holds. A display server running as root is still refused.
- The launcher restarts a crashed display; the brake does not change.
- The dashboard shows whether it is connected, so stale data is visible.

Evidence: F5 (display killed), F10 (write as uid 1000 refused);
`tests/target/secpol.sh` check `dmi_root_write` (root with type `dmi_t`
refused).

Residual risk: while the display restarts, the driver sees no update for up
to about 1 s. The brake keeps working during that time.

## H7: The AI advisor weakens the protection

Cause: a wrong model output, NaN or infinite values, stale advice, or a
crashed advisor.

Mitigation:
- The advisor can only send a margin factor k. The guard accepts k only in
  the range 1 to 3 and combines it with `max()`, so the margin can never go
  below the base value.
- NaN, infinite and out-of-range values are ignored and counted. Advice
  older than 200 ms is ignored.
- The advisor is a separate process at priority 12. If it crashes, the
  launcher restarts it and `atp` keeps the base margin.
- The AI can be switched off; supervision then uses the base margin.

Evidence: F6 (advisor killed), F9 (relax and NaN requests refused);
`test_never_below_base`, `test_relax_blocked_counted`, `test_nan_ignored`,
`test_above_range_ignored`, `test_stale_ignored`, `test_ai_off_is_baseline`.

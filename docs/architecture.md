# Architecture

The system is six QNX processes on one QEMU x86_64 guest running QNX 8.0.
Two of them are on the safety path: `brake_rm`, which owns the brake, and
`atp`, the supervisor. Everything else (the train simulator, the AI
advisor, the driver display server and the launcher) can crash without
stopping the brake from working, and none of them can release the brake of
a moving train with a command (see "Commands to atp").

```mermaid
flowchart LR
    subgraph safety["Safety path (started from the boot image)"]
        atp["atp<br/>supervisor<br/>SCHED_FIFO 50, 10 ms"]
        brake["brake_rm<br/>/dev/brake resource manager<br/>SCHED_FIFO 60, 50 ms dead-man"]
    end
    sim["train_sim<br/>train and sensor model<br/>prio 45"]
    adv["advisor<br/>sensor-fault MLP<br/>prio 12"]
    dmi["dmi<br/>driver display server<br/>prio 10, uid 1000"]
    launcher["launcher<br/>spawns and restarts<br/>prio 20"]
    host["Host browser<br/>dashboard/bridge.py + index.html"]

    sim -- "MsgSend: sensor sample (5 ms timeout)" --> atp
    adv -- "MsgSend: get window, send advice k" --> atp
    atp -- "devctl DCMD_BRAKE_SET every cycle (write open: uid 0 and brake write permission)" --> brake
    sim -- "devctl DCMD_BRAKE_GET (read open)" --> brake
    atp -. "shared memory /atp_status (seqlock)" .-> dmi
    sim -. "shared memory /atp_sim" .-> dmi
    launcher -. "shared memory /atp_launcher" .-> dmi
    dmi -- "MsgSend: reset, restart, fault, AI commands" --> atp
    launcher -- "posix_spawn with priority and uid;<br/>process-death events" --> sim & adv & dmi
    dmi -- "TCP 7070, JSON lines" --> host
```

## Processes

| Process | Priority | Role | QNX features used |
|---------|----------|------|-------------------|
| `brake_rm` | 60 | Owns `/dev/brake`. Accepts a write open only from a caller that has the `brake` `write` security permission and the user ID `brake_rm` was started with. Applies and latches the emergency brake if no command arrives for 50 ms. | Resource manager (`resmgr_attach`, `iofunc_*`), devctl, `iofunc_client_info_ext` for the caller's user ID, `secpol_check_permission`, timer pulse |
| `atp` | 50 | Runs the supervision cycle every 10 ms: checks sample age, sensor agreement, sequence and deadline, then the braking curves, then sends the brake command. | Named channel (`name_attach`), periodic timer pulse (`timer_create` with `SIGEV_PULSE`), `SCHED_FIFO`, kernel trace user events |
| `train_sim` | 45 | Moves the simulated train, reads the brake state and sends one sensor sample per cycle. Injects sensor faults on request. | `MsgSend` with `TimerTimeout`, devctl on `/dev/brake` |
| `launcher` | 20 | Starts the non-safety processes with fixed priorities, user IDs and security policy types, and restarts the advisor and the display when they die. | `posix_spawn` with `POSIX_SPAWN_SETSCHEDULER` and `POSIX_SPAWN_SETCRED`, `secpol_posix_spawnattr_settypeid`, `procmgr_event_notify_add(PROCMGR_EVENT_PROCESS_DEATH)` |
| `advisor` | 12 | Every 50 ms, reads the last 20 sensor samples from `atp`, computes 6 features and runs a small MLP that estimates the chance of a sensor fault. Sends a margin factor k = 1 + 2p. | Named channel, `MsgSend` |
| `dmi` | 10 | Serves the driver display: one TCP client, a status line every 50 ms, commands back to `atp`, `train_sim` and `advisor`. | POSIX shared memory, `MsgSend`, sockets |

## The supervision cycle

1. The timer pulse arrives at priority 50. QNX runs the receiving thread at
   the priority of what it receives, so the tick runs at 50 while a message
   from the advisor or the display runs at their own lower priority.
2. `atp` takes the newest sample. It latches the emergency brake if the
   sample is older than 50 ms, if the tachometer and radar disagree by more
   than 10 km/h for more than 5 cycles, if a speed or odometer value is not
   a valid number or a speed is negative, if the sequence or the odometer
   goes backwards, or if 3 cycles in a row came late or more than 30 ms
   passed since the last cycle.
3. Otherwise it computes the speed used for supervision (measured speed plus
   the speed-error margin) and checks it against the line ceiling and every
   lower target in the next 8 km. The result is one of the ETCS-style levels:
   normal, indication, overspeed, warning, service brake or emergency brake.
4. It sends the brake command with devctl. `brake_rm` restarts its dead-man
   timer on every command.
5. It publishes the status snapshot and emits a trace event with the compute
   time.

## How the AI is contained

The advisor's only output is the factor k that widens the speed-error
margin. `atp` passes it through a guard (`common/guard.c`):

- k must be finite and between 1 and 3; anything else is ignored and counted;
- advice older than 200 ms is ignored;
- the final margin is `max(base, k × base)`, so it can never shrink.

A wider margin moves the braking curves earlier. It never moves them later.
The advisor runs as its own process at priority 12, so it cannot delay the
supervision cycle. If it dies, the launcher restarts it and `atp` uses the
base margin in the meantime.

## Boot order

In the boot image built by `image/build-image.sh`, `brake_rm` and `atp` are
part of the image file system (IFS). They start from the IFS start-up script
before the disks and the network come up. The launcher, and with it the
simulator, the advisor and the display, starts at the end of start-up from
`post_start`. From the moment `brake_rm` starts, the brake is applied until
`atp` commands otherwise.

## Who may write to the brake

Two independent checks in `brake_rm` (`io_open` in
`src/brake_rm/brake_rm.c`) decide whether a process may open `/dev/brake`
for writing. Read opens, which the simulator and the display need, are not
restricted.

1. **Security permission.** At start-up, `brake_rm` registers a custom
   permission, class `brake` and permission `write`, with
   `secpol_get_permission`. On every write open it calls
   `secpol_check_permission` for the caller.
2. **User ID.** The caller must have the user ID that `brake_rm` was started
   with (`-u 0`). The launcher starts the display server as uid 1000, so the
   display fails this check.

The image can be built in three ways with `image/build-image.sh`:

| Build | What happens |
|-------|--------------|
| No policy (default) | Without a policy, QNX grants the custom permission only to root, so the user ID check carries the decision. The simulator and the advisor run as root, so on this image they would pass both checks; the display server (uid 1000) does not. |
| `--secpol=open` | Every process gets its type, and `secpolgenerate` records every permission the system uses. |
| `--secpol=secure` | The image enforces `image/secpol/atp.policy`, in which only the type `atp_t` holds `brake` `write`. |

The policy file is the recording from the open image after the whole fault
matrix had run, with the grants that the tests themselves had caused
removed: brake write for `dmi_t`, for the root SSH shell and for `sshd_t`,
and the right of the root SSH shell to attach `/dev/brake`. With this
policy, a display server started as root but with the type `dmi_t` is
refused, although the user ID check alone would let it in.

Each process gets its type in one of two places. The start-up scripts run
`brake_rm`, `atp` and the launcher through `on -T <type>`. The launcher sets
the types `sim_t`, `advisor_t` and `dmi_t` with
`secpol_posix_spawnattr_settypeid` before it spawns each child.

## Commands to atp

`atp` receives sensor samples, AI advice, driver commands and operator
commands on one named channel. It checks that every message is as long as
its type requires and refuses a shorter one with EBADMSG. It does not check
which local process sent a message, so the rules that protect the brake sit
in the commands themselves (`common/atp_core.c`):

- A driver reset clears an emergency brake only when the measured speed is
  below 0.1 m/s (`atp_core_request_reset`).
- A change between supervised and legacy mode is accepted only at
  standstill.
- A new run (`CTRL_RESTART`, used by `atpctl restart` and the dashboard's
  run buttons) clears every latch only when the newest sensor sample shows
  standstill, or shows that the simulator itself began a new run (sequence
  number 50 or lower) (`atp_core_request_restart`). A process that sends
  this command in the middle of a run is refused with EBUSY.

A process that sent false sensor samples could still make a moving train
look stopped. On the secure image, the policy decides which types may
connect to `atp` at all.

## Fault containment

| What fails | What happens |
|------------|--------------|
| `atp` crashes or stops | `brake_rm` latches the emergency brake after 50 ms (F3, F4) |
| Sensor data stops or is wrong | `atp` latches the emergency brake (F7, F8) |
| `advisor` crashes or sends bad values | `atp` uses the base margin; the launcher restarts the advisor (F6, F9) |
| `dmi` crashes | The launcher restarts it; the brake is unaffected (F5) |
| A non-root process, such as the display server, writes to `/dev/brake` | The open is refused with EPERM (F10). With the security policy, every process except `atp` is refused, root included |
| A process sends `atp` a command to start a new run while the train moves | Refused with EBUSY; the latches stay (`test_restart_rejected_while_moving`) |
| Low-priority CPU load | `atp` runs at a higher priority than the load. F11 passed in four of five runs; the one failure was traced to the host not running the guest's virtual CPUs (see the README) |

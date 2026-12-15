# Brakepoint: an onboard train protection supervisor on QNX 8.0

Brakepoint is an onboard Automatic Train Protection (ATP) supervisor
written in C for QNX SDP 8.0. It runs on a QEMU x86_64 guest, replays the
approach to the 2013 Santiago de Compostela derailment, and brakes the
simulated train before the curve. When one of its own processes fails, the
brake stays safe.

Demo video (2:53): [https://youtu.be/Q5ChgxHo2FM](https://youtu.be/Q5ChgxHo2FM)

## The problem

On 24 July 2013, a train approached the 80 km/h Angrois curve near Santiago
de Compostela at 195 km/h and derailed at 179 km/h; 79 people died
([Wikipedia](https://en.wikipedia.org/wiki/Santiago_de_Compostela_derailment)).
The line relied on older signalling that checks speed only at fixed points
and could not override the driver, because ETCS had been switched off on that
section in 2012. The judicial investigation named the missing ETCS as a
contributory factor
([Rail Technology Magazine](https://www.railtechnologymagazine.com/Comment/analysing-the-root-causes-of-spains-high-speed-derailment)).

Continuous supervision is still not the norm. At the end of 2024, only 19 %
of EU rail vehicles carried onboard ETCS
([Railway Pro](https://www.railwaypro.com/wp/only-19-of-vehicles-are-equipped-with-onboard-etcs-in-the-eu/)).
In India, Kavach covers roughly 2,500 to 3,100 of about 70,000 route km; the
sources differ by date
([Railway.supply](https://www.railway.supply/indian-railways-kavach-rollout-reaches-2633-route-km/),
[Business Today](https://www.businesstoday.in/latest/economy/story/kavach-4-0-how-indian-railways-is-re-engineering-train-safety-across-its-busiest-routes-550403-2026-08-20)).

## What the demo shows

The same Santiago approach runs twice on the QNX guest:

- In **legacy mode**, the supervisor only checks speed at two balise points,
  as the older signalling did. The driver keeps 195 km/h, and the simulated
  train derails in the curve at 181 km/h.
- In **supervised mode**, the supervisor checks the speed every 10 ms against
  ETCS-style braking curves for the curve ahead. It starts braking at about
  1,905 m, and the train passes the curve without derailing.

These screenshots of the dashboard come from the recorded runs on the QNX
guest.

![The dashboard after the legacy run. The banner reads "Derailed at 181 km/h" and the speed trace drops to zero at 4 km.](docs/img/dashboard-legacy.png)

*Legacy mode: the driver keeps 195 km/h and brakes only 250 m before the
curve. The simulated train derails at 4,000 m at 181 km/h.*

![The dashboard during the supervised run. The speed trace follows the permitted speed down from about 1.9 km, and the train enters the curve at 75 km/h.](docs/img/dashboard-supervised.png)

*Supervised mode: the supervisor starts braking at about 1,905 m and holds
the speed under the permitted speed (dashed amber line). The train enters the
curve at 75 km/h. The dead-man counter on the right reads 1 because of an
earlier take in the same session: a host stall made the guest miss one cycle,
and brake_rm applied the emergency brake by itself.*

Then the demo breaks the system on purpose: it kills the supervisor, stops
it, crashes the display and the AI advisor, silences the sensors, asks the AI
to relax the protection, writes to the brake from the wrong process, and
loads the CPU. Each fault and its expected outcome were written down and
committed before the first run, in
[tests/faults/fault_matrix.md](tests/faults/fault_matrix.md).

## Where is QNX

| QNX feature | File | Function | What it does here | Video |
|-------------|------|----------|-------------------|-------|
| Resource manager | [src/brake_rm/brake_rm.c](src/brake_rm/brake_rm.c) | `main` (`resmgr_attach`), `io_open`, `io_devctl` | The brake is a device, `/dev/brake`. The supervisor commands it with `devctl`; the simulator and the display read it. | [1:57](https://youtu.be/Q5ChgxHo2FM?t=117) |
| Timer pulse as a dead-man | [src/brake_rm/brake_rm.c](src/brake_rm/brake_rm.c) | `main` (`timer_create` with `SIGEV_PULSE_INIT`), `on_tick` | If no brake command arrives for 50 ms, `brake_rm` applies and latches the emergency brake by itself. | [2:05](https://youtu.be/Q5ChgxHo2FM?t=125) |
| Client credentials | [src/brake_rm/brake_rm.c](src/brake_rm/brake_rm.c) | `io_open` (`iofunc_client_info_ext`) | A write open is refused unless the caller has the user ID that `brake_rm` was started with. | Not shown |
| Security policy permission | [src/brake_rm/brake_rm.c](src/brake_rm/brake_rm.c), [image/secpol/atp.policy](image/secpol/atp.policy) | `main` (`secpol_get_permission`), `io_open` (`secpol_check_permission`) | A write open also needs the custom permission `brake` `write`, which the policy grants only to the supervisor's type `atp_t`. | [2:19](https://youtu.be/Q5ChgxHo2FM?t=139) |
| Security policy types | [src/launcher/launcher.c](src/launcher/launcher.c), [image/snippets/ifs_start.custom](image/snippets/ifs_start.custom) | `spawn_child` (`secpol_posix_spawnattr_settypeid`); `on -T` in the start-up script | Every process runs with its own type: `brake_rm_t`, `atp_t`, `sim_t`, `advisor_t`, `dmi_t`, `launcher_t`. | [2:13](https://youtu.be/Q5ChgxHo2FM?t=133) |
| Native message passing | [src/atp/atp.c](src/atp/atp.c), [src/train_sim/train_sim.c](src/train_sim/train_sim.c), [src/advisor/advisor.c](src/advisor/advisor.c) | `main` (`name_attach`, `MsgReceive`), `send_sample` and `send_atp` (`MsgSend` with `TimerTimeout`) | Sensor samples, AI advice and driver commands reach the supervisor as messages. Senders time out instead of blocking. | [1:47](https://youtu.be/Q5ChgxHo2FM?t=107) |
| Periodic timer pulse | [qnx/rt.c](qnx/rt.c), [src/atp/atp.c](src/atp/atp.c) | `rt_periodic_pulse`, `run_cycle` | A pulse every 10 ms drives the supervision cycle. | [1:07](https://youtu.be/Q5ChgxHo2FM?t=67) |
| Fixed priorities (`SCHED_FIFO`) | [qnx/rt.c](qnx/rt.c), [src/launcher/launcher.c](src/launcher/launcher.c) | `rt_set_priority`, `spawn_child` (`POSIX_SPAWN_SETSCHEDULER`) | brake_rm 60, atp 50, train_sim 45, launcher 20, advisor 12, dmi 10. | Not shown |
| Dropping privileges at spawn | [src/launcher/launcher.c](src/launcher/launcher.c) | `spawn_child` (`posix_spawnattr_setcred`, `POSIX_SPAWN_SETCRED`) | The network-facing display server runs as uid 1000, not as root. | [1:43](https://youtu.be/Q5ChgxHo2FM?t=103) |
| Process-death notification | [src/launcher/launcher.c](src/launcher/launcher.c) | `main` (`MsgRegisterEvent`, `procmgr_event_notify_add`), `on_death` | The launcher restarts the advisor and the display when they die. | [1:39](https://youtu.be/Q5ChgxHo2FM?t=99) |
| Shared memory | [common/status_shm.c](common/status_shm.c) | `shm_map`, `seq_write`, `seq_read` | The supervisor publishes its status; readers use a sequence lock and never block the writer. | Not shown |
| Kernel trace user events | [src/atp/atp.c](src/atp/atp.c), [tools/trace.sh](tools/trace.sh) | `run_cycle` (`TraceEvent`) | Each cycle logs a start event (100) and an end event with its compute time (101), readable with `traceprinter` or the System Profiler. | Not shown |
| Start from the boot image | [image/snippets/ifs_start.custom](image/snippets/ifs_start.custom), [image/snippets/ifs_files.custom](image/snippets/ifs_files.custom), [image/build-image.sh](image/build-image.sh) | IFS start-up script, `mkqnximage` | `brake_rm` and `atp` start from the image file system before the disks and the network come up. | Not shown |

The Video column links to the moment in the demo video that shows the feature.
Features marked "Not shown" are in the code but not in the video.

## How it works

Six QNX processes run on the guest. Two of them form the safety path:
`brake_rm`, which owns the brake, and `atp`, the supervisor. The train
simulator, the AI advisor, the display server and the launcher can crash
without stopping the brake from working. No command message on its own can
release the brake of a moving train: a driver reset needs the sensors to
show standstill, and a new run needs the simulator itself to have restarted.

![Brakepoint architecture. train_sim and the advisor send messages to atp. atp commands brake_rm through /dev/brake every 10 ms, and train_sim reads the brake state. atp shares its status with dmi, which sends driver commands back to atp and talks to the host dashboard over TCP port 7070. The launcher starts and restarts train_sim, the advisor and dmi.](docs/img/architecture.svg)

In the diagram, the moving dashes show the direction in which data flows.

Every 10 ms, the supervisor checks that its sensor data is fresh and
consistent, then compares the measured speed, plus a margin for measurement
error, with ETCS-style limits: indication, permitted speed, warning, service
brake intervention and emergency brake intervention. The limits come from an
emergency braking deceleration curve for the line speed and for each lower
speed restriction ahead. An emergency brake latches until the train stands
still and the driver resets it.

The AI advisor is a small neural network (an MLP) that estimates the chance
of a sensor fault from the last 20 samples. Its only output is a factor k
between 1 and 3 that widens the speed measurement margin. A guard in the
supervisor uses `max(base, k × base)`, so the AI can move braking earlier but
never later. Values outside the range, NaN and advice older than 200 ms are
ignored and counted.

More detail is in [docs/architecture.md](docs/architecture.md), and the
hazards with their mitigations and tests are in
[docs/hazard_log.md](docs/hazard_log.md).

## Build and run

The project was built and tested with this setup:

- QNX SDP 8.0, installed in `~/qnx800` inside WSL;
- target: QNX 8.0.0 x86_64 on QEMU with KVM, built with `mkqnximage`
  (2 virtual CPUs, 1 GB);
- compiler: `qcc -Vgcc_ntox86_64` for the target, and `gcc` with `python3`
  for the host tests;
- host: Windows 11 with WSL2 Ubuntu 24.04.

1. Install the QEMU and libvirt packages and set up the network bridge. The
   script asks for your sudo password.

   ```bash
   scripts/setup-wsl-host.sh
   ssh-keygen -t ed25519 -f ~/.ssh/id_ed25519 -N ""   # key for the test VM, if you have none
   ```

2. Run the host tests. They cover the supervision logic, the braking curves,
   the AI guard, the sensor model, the track loader, the closed-loop
   Santiago runs and the dashboard bridge.

   ```bash
   make host-test
   ```

3. Build the QNX programs. The binaries go to `build/x86_64/`.

   ```bash
   source ~/qnx800/qnxsdp-env.sh
   make target
   ```

4. Build the QEMU image and boot it. The script runs `make target`, adds the
   ATP start-up snippets to the image and keeps running while QEMU runs, so
   start it in its own terminal. At boot, `brake_rm` and `atp` start in
   supervised mode, and the launcher starts the other processes.

   ```bash
   image/build-image.sh
   ```

5. Check the guest from another terminal.

   ```bash
   tools/vm-ip.sh                                  # the guest's address
   tools/vm-ssh.sh 'pidin -f an'                   # the running processes
   tools/vm-ssh.sh '/data/atp/atpctl status'       # the supervisor's state
   ```

6. Start the dashboard and open <http://localhost:8080> in a browser. The
   bridge connects to the display server on port 7070 of the guest.

   ```bash
   python3 dashboard/bridge.py
   ```

7. Replay the approach in either mode. The dashboard has the same controls.

   ```bash
   tools/start-target.sh legacy
   tools/start-target.sh supervised
   ```

8. Run the checks on the guest.

   ```bash
   tests/faults/run_faults.sh      # the fault matrix, F1 to F11
   tests/target/smoke.sh           # five end-to-end checks
   tools/trace.sh                  # a 5 s kernel trace, saved to build/atp.kev
   ```

   After a code change, `tools/deploy.sh` rebuilds the programs and copies
   them to `/data/atp` on the running guest without a new image.

9. Build the image with the security policy, and check it.

   ```bash
   image/build-image.sh --secpol=secure
   tests/target/secpol.sh
   ```

If the guest gets no address because the libvirt DHCP server is not
running, build with `ATP_IMAGE_IP=192.168.122.50/24` and run the tools with
`ATP_VM_IP=192.168.122.50`.

## Results

All results below were measured on the QEMU guest described above. Timing
figures describe this project's own software in an emulated setup; they are
not measurements of QNX performance.

### Fault matrix

The fault matrix ran five times on 14 December 2026. Runs 1 and 2 used the
image without a security policy. Run 3 used the image that records a
security policy. Run 4 used the programs after the security policy work,
and run 5 the programs after the final code review fixes, both on the image
without a policy. The raw output is in
[tests/faults/results/](tests/faults/results/).

| ID | Fault | Result |
|----|-------|--------|
| F1 | Santiago approach in legacy mode | Pass in 5 of 5 runs. The train derails in the curve at 181 km/h. |
| F2 | Santiago approach in supervised mode | Pass in 5 of 5 runs. The first brake comes at 1,904 to 1,905 m, and the train does not derail. |
| F3 | `atp` killed with SIGKILL | Pass in 5 of 5 runs. `brake_rm` latched the emergency brake 54 to 55 ms after the last command. |
| F4 | `atp` stopped with SIGSTOP | Pass in 5 of 5 runs. The emergency brake latched after 53 to 57 ms; on resume, `atp` latched a deadline fault. |
| F5 | `dmi` killed | Pass in 5 of 5 runs. The launcher restarted it, and the brake did not change. |
| F6 | `advisor` killed | Pass in 5 of 5 runs. The launcher restarted it, and the supervisor kept running without faults. |
| F7 | Sensors go silent | Pass in 5 of 5 runs. `atp` latched a stale-data fault and the emergency brake. |
| F8 | Tachometer stuck while braking | Pass in 5 of 5 runs. The advisor widened the margin (k = 3.00), and the disagreement check latched the emergency brake. |
| F9 | AI asks to relax the margin, then sends NaN | Pass in 5 of 5 runs. 100 to 105 relax requests and 110 to 113 invalid values were refused; none was applied. |
| F10 | uid 1000 opens `/dev/brake` for writing | Pass in 5 of 5 runs. The open was refused with "Operation not permitted". |
| F11 | Two CPU-bound processes at priority 10 for 10 s | Fail in run 1 (missed cycles 0 to 1); pass in runs 2 to 5 (0 to 0). See below. |

**About F11.** F11 failed in run 1, and it stays recorded as a failure.
To find the cause, the same load ran again outside the matrix, in 10- and
20-second windows, while `tracelogger` recorded kernel traces. Those traces
are not in this repository because of their size; the findings are
summarised here. With two CPU-bound processes at priority 10 keeping both
virtual CPUs busy, the supervisor missed up to 9 of 2,000 cycles in a
20-second window. During every miss, neither virtual CPU took a single
interrupt for 8 to 13 ms, which means the host was not running the QEMU
guest (here QEMU and KVM run nested inside WSL2). The traces show that the
supervisor ran as soon as its timer fired. No miss reached the 30 ms limit,
and misses never came three in a row, so the deadline fault did not latch; at worst two came
in a row. In a 20-second window without the CPU load, it missed none,
although earlier long runs without load also showed an occasional miss.

### Other checks

- **Host tests:** 72 C tests and 7 Python tests pass with `make host-test`.
- **End-to-end smoke test:** 5 of 5 checks pass (supervised run, dead-man,
  launcher restart, AI relax refused, brake write refused).
- **Kernel trace:** a 5-second trace holds 500 cycle-start and 500 cycle-end
  events from `atp`.
- **Boot order:** the console shows `brake_rm` and `atp` starting before the
  system logger and the network.
- **Security policy image:** `tests/target/secpol.sh` passes 3 of 3 checks.
  Every process runs with its own type. A display server started as root, but
  with the type `dmi_t`, is refused write access to `/dev/brake`; the user ID
  check alone would have allowed it. The supervisor, with type `atp_t`, still
  drives the train. A root shell over SSH is also refused when it writes to
  `/dev/brake`.
- **AI model:** on held-out simulated sensor windows, the model reached an
  accuracy of 0.9991 with a false-alarm rate of 0.0009. These windows come
  from the project's own sensor simulation, not from a real train.

### Known limitations

- The fault matrix restarts `brake_rm` and `atp` from an SSH shell. The
  security policy does not let programs started from that shell attach or
  write to `/dev/brake`, so the fault matrix runs on the image without a
  policy.
- The supervision follows the ETCS approach in outline only. It assumes one
  guaranteed emergency deceleration of 0.7 m/s², corrected for the track
  gradient, instead of the full ETCS brake model, and it does not implement
  balise telegrams, movement authorities or radio.
- The sensors, the train and the driver are simulated.
- On the image without a security policy, the simulator and the advisor run
  as root, so they would pass both brake checks; only the display server
  (uid 1000) is kept out. The image with the security policy limits brake
  writes to the supervisor's type `atp_t`.
- `atp` checks the length of every message but not which local process sent
  it. A command on its own cannot release the brake of a moving train, but a
  process that sent false sensor samples could make the train look stopped.
- The display server's port 7070 accepts demo commands (new run, simulated
  sensor faults, AI on or off) without authentication, so it must stay on the
  private VM network. The bridge accepts commands only from the dashboard
  page.

## What this project does not claim

- It is not certified and has not been assessed against EN 50126, EN 50128,
  EN 50129 or EN 50716. The hazard log and the fault tests follow the style
  of those standards only.
- It is not ETCS compliant. The supervision is ETCS-style and loosely
  follows SUBSET-026 section 3.13.
- It does not claim that it would have prevented the Santiago derailment. It
  shows what continuous supervision does in this replay.
- It publishes no QNX performance figures and no comparison with other
  operating systems. The only timing results are this project's own deadline
  counts in QEMU.
- It gives no hard real-time guarantee and no worst-case execution time. The
  supervision cycle uses fixed loops and no heap allocation, but its timing
  was only observed under emulation.
- It does not claim that the AI makes the train safer. The AI is advisory,
  was trained and tested on simulated faults, and can only widen the
  margins; no relaxation was applied in any run.
- It runs on standard QNX SDP 8.0 on QEMU x86_64. QNX sells a separate
  pre-certified operating system for rail, which this project does not use.
- It does not use HAM, APS or PPS. It uses process-death notifications, a
  dead-man timer and fixed priorities instead.
- It is not a replacement for Kavach or any other deployed train protection
  system.

## Repository layout

| Path | Contents |
|------|----------|
| `common/` | Safety logic in plain C with no QNX calls: braking curves, supervisor core, AI guard, brake dead-man logic, sensor and train models, track loader, MLP |
| `qnx/` | QNX helpers shared by the programs: priorities, timer pulses, message definitions |
| `src/` | The QNX programs: `brake_rm`, `atp`, `train_sim`, `launcher`, `advisor`, `dmi`, `atpctl`, `cpuhog` |
| `scenarios/` | The Santiago track profile |
| `image/` | Image build script, start-up snippets and the security policy |
| `dashboard/` | Host bridge (Python standard library) and the dashboard page |
| `tests/host/` | Host unit and closed-loop tests |
| `tests/target/`, `tests/faults/` | Checks on the QEMU guest and the fault matrix |
| `tools/` | Deploy, start, trace, and the AI training pipeline |
| `docs/` | Architecture, hazard log, and the diagram and screenshots used in this README |

## Use of AI in building this project

The author built this project with the help of Claude, an AI assistant made
by Anthropic, used through Claude Code. The assistant helped with research,
design, C and Python code, tests, scripts and documentation. The author
directed the work, ran the builds and the tests on the QNX guest, and
reviewed the results.

The AI advisor inside the project is a separate thing: a small neural
network trained by `tools/train_mlp.py` on simulated sensor data, whose
weights are compiled into `common/weights.h`.

## Licence

The code is released under the MIT licence; see [LICENSE](LICENSE). The Libre
Franklin font in `dashboard/fonts/` is under the SIL Open Font License; see
[dashboard/fonts/OFL.txt](dashboard/fonts/OFL.txt).

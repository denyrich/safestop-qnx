# SafeStop — a deterministic E-stop guardian, the QNX way

**QNX Global Hackathon 2026** · $50,000 prize pool · submissions close
**15 Dec 2026, 2:00 PM ET (16 Dec 2026, 02:00 WIB)** · Devpost: `qnx.devpost.com`

SafeStop is a tiny real-time demo of the idea QNX is built for: a
safety guardian that *provably* reacts in time, and *provably* fails
safe when something else breaks. A robot drives toward a wall; a
sensor thread samples every 10 ms, a controller thread decides
DRIVE / E-STOP, and a watchdog thread forces a failsafe stop if any
heartbeat goes silent for 300 ms. Every sensor → actuator round trip
is timed against a 20 ms deadline and reported as min / avg / p95 /
p99 / max.

The point of the demo is not the robot — it is the **three behaviours
you can watch**:

| Run | What happens | What it proves |
| --- | --- | --- |
| clean | E-STOP fires at ~2.5 s, 0 deadline misses | the loop meets its deadline |
| `--fault stuck-sensor` | watchdog trips FAILSAFE in ~300 ms | a frozen sensor cannot hide |
| `--fault slow-controller` | 100% deadline misses, watchdog does *not* trip | the guardian tells lateness apart from death |

## What makes this QNX, not just threads

- **Microkernel-style message passing.** Threads never share sensor
  data. The sensor `MsgSend`s a reading to the controller, which
  `MsgReceive`s it and `MsgReply`s a command — the same pattern QNX
  Neutrino services use. The channel interface is `src/channel.h`.
- **Two backends, one application.** `src/channel_posix.c` emulates
  QNX message passing on Linux (mutex + condvar queue); `src/channel_qnx.c`
  implements the same interface with real Neutrino primitives
  (`ChannelCreate` / `ConnectAttach` / `MsgSend` / `MsgReceive` /
  `MsgReply`). `src/main.c` is unchanged between the two.
- **Priorities.** Watchdog 90, sensor 80, controller 70, requested as
  `SCHED_FIFO` — on QNX the microkernel enforces them strictly.
- **Actuate first, log after.** The controller replies *before* it
  prints or writes CSV, so no slow I/O sits inside the timed path.
  (An earlier version logged first; that one print cost 33 ms on one
  cycle — the bug is the lesson.)

## Quick start (Linux, no hardware, no QNX needed)

```sh
make            # builds ./safestop (gcc, pthreads, no dependencies)
./scripts/demo.sh        # the 60-second demo: all three runs
./scripts/smoke_test.sh  # asserts all three behaviours (9 checks)
```

Single runs:

```sh
./safestop --seconds 5                                   # clean run
./safestop --seconds 5 --fault stuck-sensor              # exit code 3 = FAILSAFE tripped
./safestop --seconds 5 --fault slow-controller           # 100% deadline misses
./safestop --seconds 10 --seed 7 --csv my-run.csv       # custom run, per-cycle CSV
```

Sample output is in [`demo/sample-output.txt`](demo/sample-output.txt).
Expected clean-run numbers on a quiet machine: p50 ≈ 0.1 ms,
p99 ≈ 0.5–2 ms, max a few ms, 0 misses. Exit codes: `0` clean /
E-STOP as designed, `3` watchdog FAILSAFE, `2` usage error.

> **SCHED_FIFO warning on Linux:** the container/VM this was built
> in denies `SCHED_FIFO` (`Operation not permitted`, no `CAP_SYS_NICE`),
> so the demo warns once per thread and runs `SCHED_OTHER`. The logic
> and the numbers are unchanged; only priority enforcement differs.
> On a machine where you *can* get `SCHED_FIFO` (e.g. `sudo`), the
> warning disappears. On real QNX there is no fallback — priorities
> are enforced by the microkernel. A rare transient miss on a loaded
> Linux host is itself the argument for QNX.

## On real QNX 8.0 (SDP, QEMU or Raspberry Pi)

```sh
source ~/qnx800/qnxsdp-env.sh        # your SDP install path
make qnx                              # qcc -Vgcc_ntox86_64 -> ./safestop-qnx
mkqnximage --type=qemu --arch=x86_64 --ssh-ident=$HOME/.ssh/id_ed25519.pub --build
mkqnximage --run                      # then: ssh into the guest and run ./safestop
```

`src/channel_qnx.c` is written against the SDP 8.0 API; it has not
been compiled here because this VM has no SDK (see Blocker below).
If `qcc` rejects a call, the fix belongs in `channel_qnx.c`, not in
`main.c`.

## ⚠️ Blocker: the QNX SDK needs a myQNX account (Deny's step)

The QNX Everywhere license is **free for non-commercial use, but it
is not an anonymous download**. Verified 11 Dec 2026 on
[blackberry.qnx.com/en/products/qnx-everywhere](https://blackberry.qnx.com/en/products/qnx-everywhere)
("To receive your license, you must have a myQNX account"):

1. Create / log in to a **myQNX account** at `qnx.com/getqnx`.
2. Complete the QNX Everywhere license form, accept the license, and
   deploy it to the account (allow up to 1 hour for it to appear).
3. Download the **QNX Software Center** installer for Linux hosts,
   sign in, install **QNX SDP 8.0** (~6.4 GB) into `~/qnx800`.
4. Then `make qnx` above works, and the same demo runs on real QNX 8.0
   under QEMU — no hardware needed.

**Nothing was registered, submitted, posted, or paid for this
project, and no credentials were used.** This repo is build-only
until Deny does steps 1–3 and says go.

## Layout

```
Makefile                 Linux build (default) + `make qnx` target
src/
  main.c                 sensor / controller / watchdog + reporting
  safestop.h             shared types, deadlines, scenario constants
  channel.h              QNX-style channel interface (MsgSend/Receive/Reply)
  channel_posix.c        POSIX mirror backend (runs anywhere)
  channel_qnx.c          real Neutrino backend (needs SDP 8.0 + qcc)
scripts/
  demo.sh                60-second demo: clean + both fault runs
  smoke_test.sh          9 assertions over the three behaviours
demo/sample-output.txt   captured output of ./scripts/demo.sh
```

## Hackathon fit

Category: **Developer Tooling / Robotics** (a reusable QNX patterns
demo: message-passing IPC, priority design, watchdog failsafe, and
deadline measurement in ~600 lines of C). It is also a codelab in
disguise: every design choice is explained where it lives in the
code, and the fault-injection modes exist so a judge can *see* the
guardian work instead of taking it on trust.

## License

MIT. QNX is a trademark of BlackBerry Limited; this project is not
affiliated with or endorsed by BlackBerry/QNX.

# SafeStop — QNX Global Hackathon 2026 · Devpost submission fields

> **DO NOT submit this file anywhere yet.** Copy-paste fields for Devpost
> (`qnx.devpost.com`), to be used only after Deny completes the remaining
> steps listed at the bottom. Deadline: **15 Dec 2026, 2:00 PM ET
> (16 Dec 2026, 02:00 WIB)**.

## Title

**SafeStop — a deterministic E-stop guardian, the QNX way**

## Tagline

A safety guardian that provably reacts in time — and provably fails safe
when something else breaks. Watchdog E-stop in 300 ms, 20 ms deadline,
fault injection included.

## Description

### What it does

SafeStop is a small real-time demo of the idea QNX is built for: a safety
guardian that **provably reacts in time, and provably fails safe when
something else breaks**.

A robot drives toward a wall. A sensor thread samples every 10 ms, a
controller thread decides DRIVE / E-STOP, and a watchdog thread forces a
failsafe stop if any heartbeat goes silent for 300 ms. Every sensor →
actuator round trip is timed against a 20 ms deadline and reported as
min / avg / p95 / p99 / max, with a per-cycle CSV log.

The point of the demo is not the robot — it is the **three behaviours
you can watch**:

| Run | What happens | What it proves |
| --- | --- | --- |
| clean | E-STOP fires at ~2.5 s, 0 deadline misses | the loop meets its deadline |
| `--fault stuck-sensor` | watchdog trips FAILSAFE in ~300 ms (exit code 3) | a frozen sensor cannot hide |
| `--fault slow-controller` | 100% deadline misses, watchdog does *not* trip | the guardian tells lateness apart from death |

### QNX design

- **Microkernel-style message passing.** Threads never share sensor data.
  The sensor `MsgSend`s a reading to the controller, which `MsgReceive`s
  it and `MsgReply`s a command — the same pattern QNX Neutrino services
  use. The channel interface is `src/channel.h`.
- **Two backends, one application.** `src/channel_posix.c` emulates QNX
  message passing on Linux (mutex + condvar queue);
  `src/channel_qnx.c` implements the same interface with real Neutrino
  primitives (`ChannelCreate` / `ConnectAttach` / `MsgSend` /
  `MsgReceive` / `MsgReply`). `src/main.c` is unchanged between the two.
- **Priorities.** Watchdog 90, sensor 80, controller 70, requested as
  `SCHED_FIFO` — on QNX the microkernel enforces them strictly.
- **Actuate first, log after.** The controller replies *before* it prints
  or writes CSV, so no slow I/O sits inside the timed path. (An earlier
  version logged first; that one print cost 33 ms on one cycle — the bug
  is the lesson.)
- **Watchdog: 300 ms** heartbeat timeout → forced FAILSAFE stop.
- **Deadline: 20 ms** per sensor → actuator round trip, measured and
  reported every run.

### Fault injection results (Linux POSIX mirror, smoke test 9/9 pass)

- Clean run: E-STOP at ~2.5 s, 0 deadline misses, verdict CLEAN.
- `stuck-sensor`: watchdog FAILSAFE tripped, exit code 3.
- `slow-controller`: 100% deadline misses, watchdog correctly does NOT
  trip (lateness ≠ death).
- Expected clean-run numbers on a quiet machine: p50 ≈ 0.1 ms,
  p99 ≈ 0.5–2 ms, max a few ms.

### What is still pending (honest status)

The real-QNX backend (`src/channel_qnx.c`) is written against the
SDP 8.0 API but **has not been compiled yet** — this VM has no QNX SDK.
The QNX Everywhere license is free for non-commercial use, but it
requires a myQNX account (see "Remaining steps" below). Once SDP 8.0
is installed, `make qnx` builds the same application for Neutrino and
it runs under QEMU with no hardware needed.

## Links

- GitHub repo: https://github.com/denyrich/safestop-qnx
- Demo video: *(pending — Deny to record after QNX verify)*

## Tech stack

C11 · QNX Neutrino 8.0 (SDP) · QNX message passing
(`ChannelCreate` / `MsgSend` / `MsgReceive` / `MsgReply`) · `SCHED_FIFO`
priorities · POSIX mirror backend (Linux, pthreads) · make · QEMU
(`mkqnximage`) for the QNX run.

## How to build / run

### Linux (no QNX needed)

```sh
make                     # builds ./safestop (gcc, pthreads, no dependencies)
./scripts/demo.sh        # the 60-second demo: all three runs
./scripts/smoke_test.sh  # asserts all three behaviours (9 checks)
```

Single runs:

```sh
./safestop --seconds 5                                # clean run
./safestop --seconds 5 --fault stuck-sensor           # exit code 3 = FAILSAFE tripped
./safestop --seconds 5 --fault slow-controller        # 100% deadline misses
./safestop --seconds 10 --seed 7 --csv my-run.csv    # custom run, per-cycle CSV
```

Exit codes: `0` clean / E-STOP as designed, `3` watchdog FAILSAFE,
`2` usage error. Sample output: `demo/sample-output.txt`.

### On real QNX 8.0 (once SDP 8.0 is installed)

```sh
source ~/qnx800/qnxsdp-env.sh        # your SDP install path
make qnx                              # qcc -Vgcc_ntox86_64 -> ./safestop-qnx
mkqnximage --type=qemu --arch=x86_64 --ssh-ident=$HOME/.ssh/id_ed25519.pub --build
mkqnximage --run                      # then: ssh into the guest and run ./safestop
```

## Category

Developer Tooling / Robotics

## Remaining steps for Deny (before Devpost submission)

1. **Create a myQNX account** at `qnx.com/getqnx` (free QNX Everywhere
   license for non-commercial use; the license form takes up to ~1 hour
   to appear on the account).
2. **Download QNX Software Center** for Linux, sign in, install
   **QNX SDP 8.0** (~6.4 GB) into `~/qnx800`.
3. **Verify on real QNX:** `source ~/qnx800/qnxsdp-env.sh && make qnx`,
   then `mkqnximage --type=qemu` and run `./safestop` in the guest —
   confirm the same three behaviours (clean / stuck-sensor /
   slow-controller) under Neutrino.
4. **Record a demo video** (screen capture of the three runs is enough).
5. **Register + submit on Devpost** (`qnx.devpost.com`) with the fields
   above before **15 Dec 2026, 2:00 PM ET (16 Dec 2026, 02:00 WIB)**.

Nothing has been registered, submitted, posted, or paid for this
project, and no credentials were used.

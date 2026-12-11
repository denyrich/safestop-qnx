/* safestop.h — shared types for SafeStop RTOS demo.
 *
 * SafeStop is a deterministic emergency-stop guardian for a mobile
 * robot / small EV, written the QNX way: a microkernel-style design
 * where threads are servers that talk only through message-passing
 * channels (QNX MsgSend/MsgReceive/MsgReply), never through shared
 * memory. The same application logic compiles two ways:
 *
 *   - POSIX mirror (this VM / Linux):  src/channel_posix.c emulates
 *     QNX message passing with mutexes + condition variables, and
 *     SCHED_FIFO priorities are requested where the OS allows them.
 *   - Real QNX 8.0:                  src/channel_qnx.c uses the real
 *     Neutrino primitives (ChannelCreate / ConnectAttach / MsgSend /
 *     MsgReceive / MsgReply). See Makefile target `qnx` and README.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef SAFESTOP_H
#define SAFESTOP_H

#include <stdint.h>
#include <stdio.h>

#define SS_TICK_MS        10      /* sensor period */
#define SS_DEADLINE_US    20000   /* sensor -> actuator deadline: 20 ms */
#define SS_WATCHDOG_MS    300     /* missed-heartbeat trip threshold */
#define SS_QUEUE_MAX      64      /* channel queue depth */
#define SS_MAX_SAMPLES    10000

#define SS_DIST_STOP_M    0.5     /* obstacle closer than this -> E-STOP */
#define SS_TEMP_STOP_C    85.0    /* hotter than this -> E-STOP */

typedef enum { SS_RUNNING = 0, SS_ESTOP = 1, SS_FAILSAFE = 2 } ss_state_t;

typedef enum { SS_FAULT_NONE = 0, SS_FAULT_STUCK_SENSOR,
               SS_FAULT_SLOW_CONTROLLER } ss_fault_t;

typedef struct {
    int      seconds;             /* run duration (default 5) */
    ss_fault_t fault;             /* fault-injection mode */
    unsigned seed;                /* deterministic scenario seed */
    const char *csv_path;         /* per-cycle log, default log.csv */
} ss_config_t;

/* One sensor reading, sent sensor -> controller over the channel. */
typedef struct {
    uint64_t seq;
    int64_t  t_send_ns;           /* CLOCK_MONOTONIC timestamp at send */
    double   distance_m;          /* nearest obstacle, metres */
    double   temp_c;              /* motor / battery temperature, C */
} ss_request_t;

/* Controller's reply: the actuator command for this cycle. */
typedef struct {
    uint64_t seq;
    int      command;             /* 0 = drive on, 1 = E-STOP, -1 = aborted */
    ss_state_t state;
} ss_reply_t;

/* Latency statistics, updated by the sensor thread after each reply. */
typedef struct {
    uint64_t n, missed;           /* samples, samples past SS_DEADLINE_US */
    uint64_t timeouts;            /* sends aborted (channel closed / fault) */
    double   lat_us[SS_MAX_SAMPLES];
    double   min_us, max_us, sum_us;
} ss_stats_t;

static inline int64_t ss_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

const char *ss_state_name(ss_state_t s);
const char *ss_fault_name(ss_fault_t f);

#endif /* SAFESTOP_H */

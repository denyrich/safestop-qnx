/* main.c — SafeStop: deterministic E-stop guardian, QNX-style.
 *
 * Threads (QNX priorities — SCHED_FIFO, requested; see note below):
 *   watchdog    prio 90  heartbeats; trips FAILSAFE after 300 ms silence
 *   sensor      prio 80  samples every 10 ms, MsgSends to controller
 *   controller  prio 70  decides DRIVE / E-STOP, replies, logs CSV
 *
 * Scenario (deterministic, seedable): the robot drives toward a wall.
 * distance falls 10 mm per tick from 3.00 m, so it crosses the 0.50 m
 * E-STOP line at tick 250 (~2.5 s). Temperature climbs slowly and
 * never trips on its own. Every sensor->actuator round trip is timed
 * against a 20 ms deadline and reported as min/avg/p95/p99/max.
 *
 * Fault injection (the demo's point — a guardian must be *seen* working):
 *   --fault stuck-sensor       sensor freezes after 1 s; watchdog
 *                              must trip FAILSAFE within ~300 ms.
 *   --fault slow-controller    controller takes 80 ms per cycle;
 *                              deadlines miss, p99 blows up, but the
 *                              watchdog must NOT trip (heartbeats live).
 *
 * Priority note: SCHED_FIFO needs CAP_SYS_NICE / root. On this Linux
 * mirror, if the OS refuses, we warn once and run SCHED_OTHER — the
 * logic and the numbers are unchanged, only the enforcement differs.
 * On real QNX 8.0 the microkernel enforces the priorities strictly.
 *
 * Exit codes: 0 = clean run (or E-STOP as designed), 3 = watchdog
 * FAILSAFE tripped, 2 = usage error.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "channel.h"
#include "safestop.h"

const char *ss_state_name(ss_state_t s)
{
    switch (s) {
    case SS_RUNNING:  return "RUNNING";
    case SS_ESTOP:    return "E-STOP";
    case SS_FAILSAFE: return "FAILSAFE";
    }
    return "?";
}

const char *ss_fault_name(ss_fault_t f)
{
    switch (f) {
    case SS_FAULT_NONE:             return "none";
    case SS_FAULT_STUCK_SENSOR:     return "stuck-sensor";
    case SS_FAULT_SLOW_CONTROLLER:  return "slow-controller";
    }
    return "?";
}

/* ---- shared state (heartbeats + stats only; no sensor data flows here) */
static ss_config_t   g_cfg;
static ss_channel_t *g_chan;
static FILE         *g_csv;
static pthread_mutex_t g_stats_lock = PTHREAD_MUTEX_INITIALIZER;
static ss_stats_t    g_stats;
static atomic_int_fast64_t g_last_sensor_ns   = 0;
static atomic_int_fast64_t g_last_ctrl_ns     = 0;
static atomic_int          g_stop             = 0;
static atomic_int          g_watchdog_tripped = 0;
static atomic_int          g_estop_count      = 0;

static void sleep_ms(long ms)
{
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) { }
}

static double scenario_noise(uint64_t seq, unsigned seed)
{
    /* Deterministic ±5 mm jitter from a cheap integer hash. */
    uint32_t x = (uint32_t)(seq * 2654435761u + seed * 97u);
    x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15;
    return ((x % 1000) / 1000.0 - 0.5) * 0.01;
}

static void record_latency(double lat_us)
{
    pthread_mutex_lock(&g_stats_lock);
    if (g_stats.n < SS_MAX_SAMPLES)
        g_stats.lat_us[g_stats.n] = lat_us;
    g_stats.n++;
    if (lat_us < g_stats.min_us || g_stats.n == 1) g_stats.min_us = lat_us;
    if (lat_us > g_stats.max_us) g_stats.max_us = lat_us;
    g_stats.sum_us += lat_us;
    if (lat_us > SS_DEADLINE_US) g_stats.missed++;
    pthread_mutex_unlock(&g_stats_lock);
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double percentile(double *sorted, uint64_t n, double p)
{
    if (n == 0) return 0;
    size_t i = (size_t)ceil(p / 100.0 * (double)n) - 1;
    if (i >= n) i = n - 1;
    return sorted[i];
}

/* ---- threads ---------------------------------------------------------- */

static void *sensor_thread(void *arg)
{
    (void)arg;
    /* Warm-up: 20 uncounted round-trips absorb cold-start jitter
     * (page faults, cache, host scheduling) so the timed run measures
     * steady-state behaviour. Standard RT practice; the controller
     * answers seq==0 messages without logging or tripping. */
    for (int i = 0; i < 20; i++) {
        ss_request_t w = { .seq = 0, .t_send_ns = ss_now_ns(),
                           .distance_m = 3.0, .temp_c = 40.0 };
        ss_reply_t wr;
        if (ss_msg_send(g_chan, &w, &wr) != 0) return NULL;
    }
    uint64_t seq = 0;
    const int64_t t_end = ss_now_ns() + (int64_t)g_cfg.seconds * 1000000000LL;
    while (!atomic_load(&g_stop) && ss_now_ns() < t_end) {
        seq++;
        double dist = 3.0 - 0.01 * (double)seq + scenario_noise(seq, g_cfg.seed);
        double temp = 40.0 + 0.05 * (double)seq;
        if (dist < 0.05) dist = 0.05;

        ss_request_t req = { .seq = seq, .t_send_ns = ss_now_ns(),
                             .distance_m = dist, .temp_c = temp };
        atomic_store(&g_last_sensor_ns, req.t_send_ns);

        if (g_cfg.fault == SS_FAULT_STUCK_SENSOR && seq == 100) {
            printf("[sensor] FAULT INJECTED: freezing for 2 s (seq=%llu)\n",
                   (unsigned long long)seq);
            fflush(stdout);
            sleep_ms(2000);
            if (atomic_load(&g_stop)) break;
        }

        ss_reply_t rep;
        int64_t t0 = ss_now_ns();
        int rc = ss_msg_send(g_chan, &req, &rep);
        if (rc != 0) {
            pthread_mutex_lock(&g_stats_lock);
            g_stats.timeouts++;
            pthread_mutex_unlock(&g_stats_lock);
            break;  /* channel closed: watchdog or shutdown */
        }
        record_latency((ss_now_ns() - t0) / 1000.0);
        if (seq % 100 == 0)
            printf("[sensor] seq=%llu dist=%.2f m temp=%.1f C -> %s\n",
                   (unsigned long long)seq, dist, temp,
                   ss_state_name(rep.state));
        sleep_ms(SS_TICK_MS);
    }
    return NULL;
}

static void *controller_thread(void *arg)
{
    (void)arg;
    ss_state_t state = SS_RUNNING;
    for (;;) {
        ss_msg_t *msg = NULL;
        if (ss_msg_receive(g_chan, &msg) != 0) break;  /* closed */
        const ss_request_t *r = ss_msg_request(msg);
        atomic_store(&g_last_ctrl_ns, ss_now_ns());

        if (r->seq == 0) {   /* warm-up round-trip: answer, don't log */
            ss_reply_t rep = { .seq = 0, .command = 0, .state = state };
            ss_msg_reply(msg, &rep);
            continue;
        }

        if (g_cfg.fault == SS_FAULT_SLOW_CONTROLLER)
            sleep_ms(80);   /* FAULT: blow the 20 ms deadline */

        bool tripped = false;
        if (state == SS_RUNNING &&
            (r->distance_m < SS_DIST_STOP_M || r->temp_c > SS_TEMP_STOP_C)) {
            state = SS_ESTOP;
            atomic_fetch_add(&g_estop_count, 1);
            tripped = true;
        }

        /* Reply FIRST (actuate), log after: nothing slow may sit
         * inside the timed sensor -> actuator path. */
        ss_reply_t rep = { .seq = r->seq,
                           .command = (state == SS_RUNNING) ? 0 : 1,
                           .state = state };
        ss_msg_reply(msg, &rep);
        if (tripped) {
            printf("[ctrl] *** E-STOP *** seq=%llu dist=%.2f m temp=%.1f C "
                   "(limits: %.2f m / %.0f C)\n",
                   (unsigned long long)r->seq, r->distance_m, r->temp_c,
                   SS_DIST_STOP_M, SS_TEMP_STOP_C);
            fflush(stdout);
        }
        if (g_csv)
            fprintf(g_csv, "%llu,%.3f,%.1f,%s\n",
                    (unsigned long long)r->seq, r->distance_m, r->temp_c,
                    ss_state_name(state));
    }
    return NULL;
}

static void *watchdog_thread(void *arg)
{
    (void)arg;
    while (!atomic_load(&g_stop)) {
        sleep_ms(SS_TICK_MS);
        int64_t now = ss_now_ns();
        int64_t s = atomic_load(&g_last_sensor_ns);
        int64_t c = atomic_load(&g_last_ctrl_ns);
        if ((s && now - s > (int64_t)SS_WATCHDOG_MS * 1000000LL) ||
            (c && now - c > (int64_t)SS_WATCHDOG_MS * 1000000LL)) {
            atomic_store(&g_watchdog_tripped, 1);
            printf("[watchdog] *** FAILSAFE *** heartbeat stale — "
                   "sensor silent %lld ms, controller silent %lld ms "
                   "(trip threshold %d ms) — forcing E-STOP\n",
                   (long long)(s ? (now - s) / 1000000 : -1),
                   (long long)(c ? (now - c) / 1000000 : -1),
                   SS_WATCHDOG_MS);
            fflush(stdout);
            atomic_store(&g_stop, 1);
            ss_channel_close(g_chan);
            return NULL;
        }
    }
    return NULL;
}

/* ---- thread launch with QNX-style priorities -------------------------- */

static int spawn(pthread_t *t, void *(*fn)(void *), int prio, const char *name)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    struct sched_param sp = { .sched_priority = prio };
    int rc = pthread_attr_setschedpolicy(&attr, SCHED_FIFO) ||
             pthread_attr_setschedparam(&attr, &sp) ||
             pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    if (rc == 0) rc = pthread_create(t, &attr, fn, NULL);
    if (rc != 0) {
        /* Fall back: SCHED_OTHER. Logic unchanged, priorities unenforced. */
        fprintf(stderr,
                "[warn] SCHED_FIFO prio %d unavailable for %s (%s) — "
                "running SCHED_OTHER; on QNX 8.0 the microkernel "
                "enforces this priority.\n",
                prio, name, strerror(rc));
        rc = pthread_create(t, NULL, fn, NULL);
    }
    pthread_attr_destroy(&attr);
    return rc;
}

/* ---- main ------------------------------------------------------------- */

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [--seconds N] [--fault none|stuck-sensor|slow-controller]\n"
            "            [--csv PATH] [--seed N]\n", prog);
}

int main(int argc, char **argv)
{
    g_cfg = (ss_config_t){ .seconds = 5, .fault = SS_FAULT_NONE,
                           .seed = 42, .csv_path = "log.csv" };
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--seconds") && i + 1 < argc)
            g_cfg.seconds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fault") && i + 1 < argc) {
            const char *f = argv[++i];
            if (!strcmp(f, "none")) g_cfg.fault = SS_FAULT_NONE;
            else if (!strcmp(f, "stuck-sensor")) g_cfg.fault = SS_FAULT_STUCK_SENSOR;
            else if (!strcmp(f, "slow-controller")) g_cfg.fault = SS_FAULT_SLOW_CONTROLLER;
            else { usage(argv[0]); return 2; }
        } else if (!strcmp(argv[i], "--csv") && i + 1 < argc)
            g_cfg.csv_path = argv[++i];
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
            g_cfg.seed = (unsigned)atoi(argv[++i]);
        else { usage(argv[0]); return 2; }
    }
    if (g_cfg.seconds <= 0 || g_cfg.seconds > 120) {
        fprintf(stderr, "seconds must be 1..120\n");
        return 2;
    }

    printf("SafeStop RTOS demo — QNX-style microkernel message passing\n"
           "tick=%d ms  deadline=%d us  watchdog=%d ms  fault=%s  run=%ds\n",
           SS_TICK_MS, SS_DEADLINE_US, SS_WATCHDOG_MS,
           ss_fault_name(g_cfg.fault), g_cfg.seconds);

    g_chan = ss_channel_create();
    if (!g_chan) { fprintf(stderr, "channel create failed\n"); return 1; }
    g_csv = fopen(g_cfg.csv_path, "w");
    if (g_csv) fprintf(g_csv, "seq,distance_m,temp_c,state\n");

    pthread_t sensor, ctrl, watchdog;
    if (spawn(&watchdog, watchdog_thread, 90, "watchdog") ||
        spawn(&sensor, sensor_thread, 80, "sensor") ||
        spawn(&ctrl, controller_thread, 70, "controller")) {
        fprintf(stderr, "thread create failed\n");
        return 1;
    }

    pthread_join(sensor, NULL);
    atomic_store(&g_stop, 1);
    ss_channel_close(g_chan);   /* wake the controller if it is waiting */
    pthread_join(ctrl, NULL);
    pthread_join(watchdog, NULL);
    if (g_csv) fclose(g_csv);
    ss_channel_destroy(g_chan);

    /* ---- report ---- */
    ss_stats_t st;
    pthread_mutex_lock(&g_stats_lock);
    st = g_stats;
    pthread_mutex_unlock(&g_stats_lock);
    double *sorted = malloc(sizeof(double) * (st.n ? st.n : 1));
    uint64_t n = st.n < SS_MAX_SAMPLES ? st.n : SS_MAX_SAMPLES;
    if (sorted) {
        memcpy(sorted, st.lat_us, sizeof(double) * n);
        qsort(sorted, n, sizeof(double), cmp_double);
    }
    printf("\n--- SafeStop report -------------------------------------------\n"
           "cycles completed : %llu\n"
           "E-STOP events    : %d\n"
           "watchdog FAILSAFE: %s\n"
           "send timeouts    : %llu\n"
           "latency us  min/avg/p95/p99/max : %.0f / %.0f / %.0f / %.0f / %.0f\n"
           "deadline misses (>%d us)        : %llu / %llu (%.1f%%)\n"
           "CSV log          : %s\n"
           "verdict          : %s\n",
           (unsigned long long)st.n,
           atomic_load(&g_estop_count),
           atomic_load(&g_watchdog_tripped) ? "TRIPPED" : "no",
           (unsigned long long)st.timeouts,
           n ? sorted[0] : 0, st.n ? st.sum_us / (double)st.n : 0,
           percentile(sorted, n, 95), percentile(sorted, n, 99),
           n ? sorted[n - 1] : 0,
           SS_DEADLINE_US,
           (unsigned long long)st.missed, (unsigned long long)st.n,
           st.n ? 100.0 * (double)st.missed / (double)st.n : 0,
           g_cfg.csv_path,
           atomic_load(&g_watchdog_tripped)
               ? "FAILSAFE WORKED — guardian caught the fault"
               : (st.missed == 0 ? "CLEAN — every cycle met its deadline"
                                 : "DEADLINE MISSES — see fault mode"));
    free(sorted);
    return atomic_load(&g_watchdog_tripped) ? 3 : 0;
}

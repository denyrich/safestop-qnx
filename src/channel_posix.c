/* channel_posix.c — POSIX mirror of QNX Neutrino message passing.
 *
 * Implements the channel.h interface with a bounded FIFO queue guarded
 * by a mutex + condition variables. Semantics intentionally match QNX:
 * a sender blocks until the receiver replies (MsgSend), the receiver
 * blocks until a message arrives (MsgReceive), and closing the channel
 * wakes every waiter the way ChannelDestroy() would — senders get an
 * aborted reply (command == -1), the receiver gets -1.
 *
 * On real QNX 8.0 this file is NOT used; channel_qnx.c is linked
 * instead and the same main.c runs on the microkernel unchanged.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include "channel.h"

struct ss_msg {
    ss_request_t req;
    ss_reply_t   rep;
    int          done;      /* reply written */
    int          picked;    /* receiver has taken it off the queue */
    pthread_mutex_t lock;
    pthread_cond_t  cond;
    ss_msg_t *next;
};

struct ss_channel {
    pthread_mutex_t lock;
    pthread_cond_t  not_empty;
    ss_msg_t *head, *tail;
    int count;
    int closed;
};

ss_channel_t *ss_channel_create(void)
{
    ss_channel_t *ch = calloc(1, sizeof(*ch));
    if (!ch) return NULL;
    pthread_mutex_init(&ch->lock, NULL);
    pthread_cond_init(&ch->not_empty, NULL);
    return ch;
}

void ss_channel_close(ss_channel_t *ch)
{
    if (!ch) return;
    pthread_mutex_lock(&ch->lock);
    ch->closed = 1;
    /* Abort every queued message so its sender wakes up. */
    for (ss_msg_t *m = ch->head; m; m = m->next) {
        pthread_mutex_lock(&m->lock);
        m->rep.command = -1;
        m->rep.state = SS_FAILSAFE;
        m->done = 1;
        pthread_cond_signal(&m->cond);
        pthread_mutex_unlock(&m->lock);
    }
    ch->head = ch->tail = NULL;
    ch->count = 0;
    pthread_cond_broadcast(&ch->not_empty);
    pthread_mutex_unlock(&ch->lock);
}

void ss_channel_destroy(ss_channel_t *ch)
{
    if (!ch) return;
    ss_channel_close(ch);
    pthread_mutex_destroy(&ch->lock);
    pthread_cond_destroy(&ch->not_empty);
    free(ch);
}

int ss_msg_send(ss_channel_t *ch, const ss_request_t *req, ss_reply_t *rep)
{
    ss_msg_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    m->req = *req;
    pthread_mutex_init(&m->lock, NULL);
    pthread_cond_init(&m->cond, NULL);

    pthread_mutex_lock(&ch->lock);
    if (ch->closed || ch->count >= SS_QUEUE_MAX) {
        pthread_mutex_unlock(&ch->lock);
        pthread_mutex_destroy(&m->lock);
        pthread_cond_destroy(&m->cond);
        free(m);
        return -1;
    }
    m->next = NULL;
    if (ch->tail) ch->tail->next = m; else ch->head = m;
    ch->tail = m;
    ch->count++;
    pthread_cond_signal(&ch->not_empty);
    pthread_mutex_unlock(&ch->lock);

    pthread_mutex_lock(&m->lock);
    while (!m->done)
        pthread_cond_wait(&m->cond, &m->lock);
    *rep = m->rep;
    pthread_mutex_unlock(&m->lock);
    pthread_mutex_destroy(&m->lock);
    pthread_cond_destroy(&m->cond);
    free(m);
    return (rep->command == -1) ? -1 : 0;
}

int ss_msg_receive(ss_channel_t *ch, ss_msg_t **msg_out)
{
    pthread_mutex_lock(&ch->lock);
    while (!ch->head && !ch->closed)
        pthread_cond_wait(&ch->not_empty, &ch->lock);
    if (!ch->head) {               /* closed and drained */
        pthread_mutex_unlock(&ch->lock);
        return -1;
    }
    ss_msg_t *m = ch->head;
    ch->head = m->next;
    if (!ch->head) ch->tail = NULL;
    ch->count--;
    m->picked = 1;
    pthread_mutex_unlock(&ch->lock);
    *msg_out = m;
    return 0;
}

void ss_msg_reply(ss_msg_t *msg, const ss_reply_t *rep)
{
    pthread_mutex_lock(&msg->lock);
    msg->rep = *rep;
    msg->done = 1;
    pthread_cond_signal(&msg->cond);
    pthread_mutex_unlock(&msg->lock);
}

const ss_request_t *ss_msg_request(const ss_msg_t *msg) { return &msg->req; }

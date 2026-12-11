/* channel.h — QNX-style message-passing channel interface.
 *
 * Mirrors the Neutrino API surface the application uses:
 *
 *   ss_channel_create()   ~ ChannelCreate()
 *   ss_msg_send()         ~ MsgSend()        (blocks until reply)
 *   ss_msg_receive()      ~ MsgReceive()     (blocks until a message arrives)
 *   ss_msg_reply()        ~ MsgReply()
 *   ss_channel_close()    ~ ChannelDestroy() (wakes all waiters with -1)
 *
 * Two backends implement this interface: channel_posix.c (Linux mirror)
 * and channel_qnx.c (real QNX 8.0, Neutrino sys/neutrino.h).
 * The application (main.c) never sees which backend is linked.
 */
#ifndef SS_CHANNEL_H
#define SS_CHANNEL_H

#include "safestop.h"

typedef struct ss_msg ss_msg_t;
typedef struct ss_channel ss_channel_t;

ss_channel_t *ss_channel_create(void);
void          ss_channel_destroy(ss_channel_t *ch);

/* Close the channel: queued senders wake with reply.command == -1 and
 * a blocked receiver returns -1. Safe to call from the watchdog. */
void ss_channel_close(ss_channel_t *ch);

/* Send a request and block until the reply arrives.
 * Returns 0 on a real reply, -1 if aborted (channel closed). */
int ss_msg_send(ss_channel_t *ch, const ss_request_t *req, ss_reply_t *rep);

/* Receive the next request. Returns 0 and *msg_out set, or -1 when the
 * channel is closed and drained. The receiver must answer with
 * ss_msg_reply(); the sender frees the message after waking. */
int ss_msg_receive(ss_channel_t *ch, ss_msg_t **msg_out);

/* Answer a received message (does not free it). */
void ss_msg_reply(ss_msg_t *msg, const ss_reply_t *rep);

/* Read the request carried by a received message. */
const ss_request_t *ss_msg_request(const ss_msg_t *msg);

#endif /* SS_CHANNEL_H */

/* channel_qnx.c — REAL QNX 8.0 (Neutrino) backend for channel.h.
 *
 * NOT compiled on Linux. Link this file instead of channel_posix.c
 * when building with the QNX SDP 8.0 toolchain (qcc). The application
 * in main.c is unchanged: on QNX the sensor thread MsgSends to a
 * channel owned by the controller thread, exactly as QNX microkernel
 * services do — message passing is the IPC, there is no shared memory
 * between the two threads.
 *
 * Build on a QNX 8.0 host / Developer Desktop (see README § "On real QNX"):
 *   source ~/qnx800/qnxsdp-env.sh
 *   qcc -Vgcc_ntox86_64 -o safestop src/main.c src/channel_qnx.c -lsocket
 *   # then package with mkqnximage --type=qemu --arch=x86_64, or copy
 *   # the binary to a running QNX target and run ./safestop
 *
 * NOTE: verified by reading the SDP 8.0 API docs, not by compiling —
 * this VM has no QNX SDK (myQNX account required, see README).
 * If qcc rejects a call, the fix belongs here, not in main.c.
 */
#ifdef __QNX__

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/neutrino.h>
#include <sys/netmgr.h>

#include "channel.h"

struct ss_channel {
    int chid;   /* ChannelCreate() id, owned by the receiving thread */
    int coid;   /* ConnectAttach() id, used by sending threads */
};

struct ss_msg {
    ss_request_t req;
    int rcvid;  /* MsgReceive() id, needed for MsgReply() */
};

ss_channel_t *ss_channel_create(void)
{
    ss_channel_t *ch = calloc(1, sizeof(*ch));
    if (!ch) return NULL;
    ch->chid = ChannelCreate(0);
    if (ch->chid == -1) { free(ch); return NULL; }
    /* _NTO_SIDE_CHANNEL: connect within this process/node. */
    ch->coid = ConnectAttach(ND_LOCAL_NODE, 0, ch->chid,
                             _NTO_SIDE_CHANNEL, 0);
    if (ch->coid == -1) {
        ChannelDestroy(ch->chid);
        free(ch);
        return NULL;
    }
    return ch;
}

void ss_channel_close(ss_channel_t *ch)
{
    if (!ch) return;
    /* ChannelDestroy wakes a thread blocked in MsgSend with ESRCH
     * and a thread blocked in MsgReceive returns -1; main.c treats
     * both as "aborted" and shuts down cleanly. */
    ChannelDestroy(ch->chid);
    ConnectDetach(ch->coid);
    ch->chid = ch->coid = -1;
}

void ss_channel_destroy(ss_channel_t *ch)
{
    if (!ch) return;
    if (ch->chid != -1) ss_channel_close(ch);
    free(ch);
}

int ss_msg_send(ss_channel_t *ch, const ss_request_t *req, ss_reply_t *rep)
{
    /* Fixed-size messages: struct is small and plain data, so a
     * single MsgSend carries request and reply with no iov juggling. */
    int rc = MsgSend(ch->coid, req, sizeof(*req), rep, sizeof(*rep));
    return (rc == -1) ? -1 : 0;
}

int ss_msg_receive(ss_channel_t *ch, ss_msg_t **msg_out)
{
    ss_msg_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    m->rcvid = MsgReceive(ch->chid, &m->req, sizeof(m->req), NULL);
    if (m->rcvid == -1) { free(m); return -1; }
    *msg_out = m;
    return 0;
}

void ss_msg_reply(ss_msg_t *msg, const ss_reply_t *rep)
{
    MsgReply(msg->rcvid, 0 /* EOK */, rep, sizeof(*rep));
    free(msg);
}

const ss_request_t *ss_msg_request(const ss_msg_t *msg) { return &msg->req; }

#endif /* __QNX__ */

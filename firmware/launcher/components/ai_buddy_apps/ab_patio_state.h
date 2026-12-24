/* Caller owns synchronization. The network worker stages a response outside
 * the lock and publishes it only for the original selection. */
#pragma once
#include "ab_patio_feed.h"
#include <string.h>

typedef struct {
    ab_patio_feed_t feed;
    ab_patio_dm_t dm;
    ab_patio_send_t queue[AB_PATIO_SENDQ];
    ab_patio_status_t status;
    uint32_t epoch;
    bool visible;
} patio_state_t;

static inline void patio_select(patio_state_t *s, const char *agent)
{
    s->epoch++;
    memset(&s->dm, 0, sizeof s->dm);
    strcpy(s->dm.agent, agent);
    memset(s->queue, 0, sizeof s->queue);
    s->status.queued = 0;
    s->status.dm_http = 0;
    s->status.sent = s->status.send_failed = false;
    s->status.revision++;
}

static inline bool patio_enqueue(patio_state_t *s, const ab_patio_send_t *msg)
{
    if (s->status.queued == AB_PATIO_SENDQ || strcmp(s->dm.agent, msg->agent)) {
        return false;
    }
    s->queue[s->status.queued++] = *msg;
    s->status.sent = s->status.send_failed = false;
    return true;
}

static inline void patio_delivery(patio_state_t *s, bool accepted, bool retry)
{
    if (retry) {
        if (s->queue[0].tries < UINT8_MAX) {
            s->queue[0].tries++;
        }
        return;
    }
    s->status.sent = accepted;
    s->status.send_failed = !accepted;
    s->queue[0] = s->queue[1];
    memset(&s->queue[1], 0, sizeof s->queue[1]);
    s->status.queued--;
}

static inline bool patio_current(const patio_state_t *s, uint32_t epoch, const char *agent)
{
    return epoch == s->epoch && !strcmp(agent, s->dm.agent);
}

static inline void patio_publish_feed(patio_state_t *s, const ab_patio_feed_t *parsed)
{
    if (parsed) {
        s->feed = *parsed;
    } else {
        s->feed.stale = s->feed.valid;
    }
}
static inline void patio_publish_dm(patio_state_t *s, const ab_patio_dm_t *parsed)
{
    if (parsed) {
        if (memcmp(&s->dm, parsed, sizeof *parsed)) {
            s->status.revision++;
        }
        s->dm = *parsed;
    } else {
        s->dm.stale = s->dm.valid;
    }
}

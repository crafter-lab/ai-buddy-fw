/* ai-buddy 0.9.2: Universal Physical Approval (#22) protocol + fail-safe state machine.
 * Pure C11, host-testable. Voice NEVER approves; timeout ALWAYS expires safely without approving. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_APPROVAL_ID_MAX      48
#define AB_APPROVAL_AGENT_MAX   48
#define AB_APPROVAL_ACTION_MAX  64
#define AB_APPROVAL_SUMMARY_MAX 128
#define AB_APPROVAL_RISK_MAX    12
#define AB_APPROVAL_POLL_MS     4000

typedef struct {
    bool valid;
    char id[AB_APPROVAL_ID_MAX];
    char agent_id[AB_APPROVAL_AGENT_MAX];
    char action[AB_APPROVAL_ACTION_MAX];
    char summary[AB_APPROVAL_SUMMARY_MAX];
    char risk[AB_APPROVAL_RISK_MAX]; /* "low" | "medium" | "high" */
    uint32_t ttl_sec;
    uint32_t remaining_sec;
} ab_patio_approval_t;

typedef enum {
    AB_APR_SM_IDLE = 0,
    AB_APR_SM_SHOWING,
    AB_APR_SM_APPROVED,
    AB_APR_SM_DENIED,
    AB_APR_SM_EXPIRED,
} ab_approval_sm_state_t;

typedef struct {
    ab_approval_sm_state_t state;
    ab_patio_approval_t current;
    uint32_t shown_ms;
    uint32_t deadline_ms;
    uint32_t voice_rejects;
} ab_approval_sm_t;

/* Parse GET /api/device/approvals JSON and extract the first valid pending approval.
 * Returns true if a pending approval with remaining_sec > 0 was found; false otherwise (out zeroed). */
bool ab_patio_approval_parse(const char *json, size_t len, ab_patio_approval_t *out);

/* Encode POST /api/device/approvals/:id/resolve JSON body.
 * Fail-safe: refuses to encode "approve" unless source is strictly "physical_touch". */
bool ab_patio_approval_encode_resolve(const char *decision, const char *source, char *out, size_t cap);

/* Validate an approval id safe for URL path interpolation (alphanumeric, '-', '_'). */
bool ab_patio_approval_id_ok(const char *id);

/* Pure-C fail-safe approval UI state machine (host-testable). */
void ab_approval_sm_init(ab_approval_sm_t *sm);
bool ab_approval_sm_show(ab_approval_sm_t *sm, const ab_patio_approval_t *req, uint32_t now_ms);
bool ab_approval_sm_touch(ab_approval_sm_t *sm, bool approve, uint32_t now_ms);
bool ab_approval_sm_voice(ab_approval_sm_t *sm);
bool ab_approval_sm_tick(ab_approval_sm_t *sm, uint32_t now_ms);
uint32_t ab_approval_sm_remaining_ms(const ab_approval_sm_t *sm, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

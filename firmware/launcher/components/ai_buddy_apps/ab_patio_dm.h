#pragma once
#include "ab_patio_feed.h"

bool ab_patio_agent_ok(const char *agent);
bool ab_patio_body_ok(const char *body);
bool ab_patio_dm_parse(const char *json, size_t len, const char *agent, ab_patio_dm_t *out);
bool ab_patio_dm_encode(const ab_patio_send_t *msg, char *out, size_t cap);
bool ab_patio_dm_ack(const char *json, size_t len, int status);

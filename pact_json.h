#ifndef PACT_JSON_H
#define PACT_JSON_H

#include "pact_types.h"

/* ── JSON Serialization ──────────────────────────────────────────────── */

int agent_card_to_json(const AgentCard *card, char *buf, int buf_size);
int task_to_json(const Task *task, char *buf, int buf_size);
int envelope_to_json(const PactEnvelope *env, char *buf, int buf_size);

/* ── JSON Parsing (minimal) ──────────────────────────────────────────── */

int json_get_string(const char *json, const char *key, char *out, int out_size);
int json_get_int(const char *json, const char *key, int *out);
int agent_card_from_json(const char *json, AgentCard *card);
int task_from_json(const char *json, Task *task);

/* ── Ollama JSON helpers ──────────────────────────────────────────────── */

int ollama_chat_request_json(const char *model, const Message *messages,
                             int count, char *buf, int buf_size);
int ollama_chat_response_parse(const char *json, char *content,
                               int content_size);

#endif /* PACT_JSON_H */

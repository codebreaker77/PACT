#ifndef PACT_OLLAMA_H
#define PACT_OLLAMA_H

#include "pact_types.h"

/* Default Ollama server address */
#define OLLAMA_HOST "127.0.0.1"
#define OLLAMA_PORT 11434

/* ── Ollama API Functions ─────────────────────────────────────────────── */

int ollama_init(void);
void ollama_cleanup(void);
int ollama_check_health(void);
int ollama_list_models(char models[][PACT_MAX_MODEL], int max_models);
int ollama_chat(const char *model, const Message *messages, int msg_count,
                char *response, int resp_size);

#endif /* PACT_OLLAMA_H */

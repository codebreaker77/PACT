#ifndef PACT_PROTOCOL_H
#define PACT_PROTOCOL_H

/*  PACT — Protocol for Agent Communication & Tasks
 *  Filesystem-based transport layer for local Ollama agents. */

#include "pact_types.h"

/* ── Filesystem Transport ─────────────────────────────────────────────── */

#define PACT_BASE_DIR ".pact"

/* Initialize the PACT filesystem workspace. Creates base dirs. */
int pact_init_workspace(void);

/* ── Agent Registration & Discovery ──────────────────────────────────── */

int pact_register_agent(const AgentCard *card);
int pact_discover_agents(AgentCard *agents, int max_agents);
int pact_peer_exists(const char *peer_name);
int pact_wait_for_peer(const char *peer_name);

/* ── Task Management ──────────────────────────────────────────────────── */

void pact_generate_task_id(char *id, int id_size);
int pact_create_task(Task *task);
int pact_read_task(const char *task_id, Task *task);
int pact_update_task(const Task *task);

/* ── Dynamic Conversation ─────────────────────────────────────────────── */

int pact_find_active_task(const char *my_name, Task *task);
int pact_find_completed_task(const char *my_name, Task *task);
int pact_is_my_turn(const Task *task, const char *my_name);
int pact_append_message(Task *task, const char *sender, MessageRole role,
                        const char *content);

#endif /* PACT_PROTOCOL_H */

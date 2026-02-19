#ifndef PACT_TYPES_H
#define PACT_TYPES_H

/*  PACT — Protocol for Agent Communication & Tasks
 *  A filesystem-based inter-agent messaging protocol for Ollama agents. */

#include <time.h>

/* ── Constants ────────────────────────────────────────────────────────── */

#define PACT_MAX_NAME 64
#define PACT_MAX_DESC 256
#define PACT_MAX_MODEL 64
#define PACT_MAX_SKILLS 8
#define PACT_MAX_SKILL_LEN 64
#define PACT_MAX_PATH 512
#define PACT_MAX_CONTENT 8192
#define PACT_MAX_MESSAGES 64
#define PACT_POLL_INTERVAL 2 /* seconds between inbox polls */
#define PACT_MAX_AGENTS 16
#define PACT_UUID_LEN 37 /* 36 chars + null */
#define PACT_MAX_METHOD 32

/* ── Enums ────────────────────────────────────────────────────────────── */

typedef enum { ROLE_USER, ROLE_AGENT, ROLE_SYSTEM } MessageRole;

typedef enum {
  TASK_SUBMITTED,
  TASK_WORKING,
  TASK_INPUT_REQUIRED,
  TASK_COMPLETED,
  TASK_FAILED,
  TASK_CANCELED
} TaskState;

typedef enum {
  ENVELOPE_SYN,
  ENVELOPE_ACK,
  ENVELOPE_MESSAGE_SEND,
  ENVELOPE_TASKS_GET,
  ENVELOPE_TASKS_CANCEL
} EnvelopeMethod;

/* ── Data Structures ──────────────────────────────────────────────────── */

/* Agent Card — identity + capabilities of an Ollama-backed agent */
typedef struct {
  char name[PACT_MAX_NAME];
  char description[PACT_MAX_DESC];
  char model[PACT_MAX_MODEL]; /* Ollama model name, e.g. "gemma3" */
  char skills[PACT_MAX_SKILLS][PACT_MAX_SKILL_LEN];
  int skill_count;
  char endpoint[PACT_MAX_PATH]; /* filesystem path to agent dir */
} AgentCard;

/* A single message in a conversation */
typedef struct {
  MessageRole role;
  char sender[PACT_MAX_NAME]; /* which agent wrote this */
  char content[PACT_MAX_CONTENT];
  time_t timestamp;
} Message;

/* A task — the unit of work delegated between agents */
typedef struct {
  char id[PACT_UUID_LEN];
  TaskState state;
  char from_agent[PACT_MAX_NAME];
  char to_agent[PACT_MAX_NAME];
  Message messages[PACT_MAX_MESSAGES];
  int message_count;
  time_t created_at;
  time_t updated_at;
} Task;

/* JSON-RPC-style envelope for inter-agent filesystem messages */
typedef struct {
  EnvelopeMethod method;
  char from[PACT_MAX_NAME];
  char to[PACT_MAX_NAME];
  char task_id[PACT_UUID_LEN];
  char payload[PACT_MAX_CONTENT]; /* JSON body */
  time_t timestamp;
} PactEnvelope;

/* ── Helper: state to string ──────────────────────────────────────────── */

static inline const char *task_state_str(TaskState s) {
  switch (s) {
  case TASK_SUBMITTED:
    return "submitted";
  case TASK_WORKING:
    return "working";
  case TASK_INPUT_REQUIRED:
    return "input_required";
  case TASK_COMPLETED:
    return "completed";
  case TASK_FAILED:
    return "failed";
  case TASK_CANCELED:
    return "canceled";
  default:
    return "unknown";
  }
}

static inline const char *role_str(MessageRole r) {
  switch (r) {
  case ROLE_USER:
    return "user";
  case ROLE_AGENT:
    return "assistant";
  case ROLE_SYSTEM:
    return "system";
  default:
    return "user";
  }
}

static inline const char *method_str(EnvelopeMethod m) {
  switch (m) {
  case ENVELOPE_SYN:
    return "syn";
  case ENVELOPE_ACK:
    return "ack";
  case ENVELOPE_MESSAGE_SEND:
    return "message/send";
  case ENVELOPE_TASKS_GET:
    return "tasks/get";
  case ENVELOPE_TASKS_CANCEL:
    return "tasks/cancel";
  default:
    return "unknown";
  }
}

#endif /* PACT_TYPES_H */

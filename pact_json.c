#include "pact_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ══════════════════════════════════════════════════════════════════════
   Internal helpers
   ══════════════════════════════════════════════════════════════════════ */

static int json_escape(const char *src, char *dst, int dst_size) {
  int j = 0;
  for (int i = 0; src[i] && j < dst_size - 2; i++) {
    switch (src[i]) {
    case '"':
      dst[j++] = '\\';
      dst[j++] = '"';
      break;
    case '\\':
      dst[j++] = '\\';
      dst[j++] = '\\';
      break;
    case '\n':
      dst[j++] = '\\';
      dst[j++] = 'n';
      break;
    case '\r':
      dst[j++] = '\\';
      dst[j++] = 'r';
      break;
    case '\t':
      dst[j++] = '\\';
      dst[j++] = 't';
      break;
    default:
      dst[j++] = src[i];
      break;
    }
  }
  dst[j] = '\0';
  return j;
}

static const char *skip_ws(const char *p) {
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
    p++;
  return p;
}

/* ══════════════════════════════════════════════════════════════════════
   JSON Parsing
   ══════════════════════════════════════════════════════════════════════ */

int json_get_string(const char *json, const char *key, char *out,
                    int out_size) {
  char pattern[128];
  snprintf(pattern, sizeof(pattern), "\"%s\"", key);

  const char *p = strstr(json, pattern);
  if (!p)
    return 0;

  p += strlen(pattern);
  p = skip_ws(p);
  if (*p != ':')
    return 0;
  p++;
  p = skip_ws(p);
  if (*p != '"')
    return 0;
  p++;

  int i = 0;
  while (*p && *p != '"' && i < out_size - 1) {
    if (*p == '\\' && *(p + 1)) {
      p++;
      switch (*p) {
      case 'n':
        out[i++] = '\n';
        break;
      case 'r':
        out[i++] = '\r';
        break;
      case 't':
        out[i++] = '\t';
        break;
      case '"':
        out[i++] = '"';
        break;
      case '\\':
        out[i++] = '\\';
        break;
      default:
        out[i++] = *p;
        break;
      }
    } else {
      out[i++] = *p;
    }
    p++;
  }
  out[i] = '\0';
  return 1;
}

int json_get_int(const char *json, const char *key, int *out) {
  char pattern[128];
  snprintf(pattern, sizeof(pattern), "\"%s\"", key);

  const char *p = strstr(json, pattern);
  if (!p)
    return 0;

  p += strlen(pattern);
  p = skip_ws(p);
  if (*p != ':')
    return 0;
  p++;
  p = skip_ws(p);

  *out = atoi(p);
  return 1;
}

/* ══════════════════════════════════════════════════════════════════════
   JSON Serialization
   ══════════════════════════════════════════════════════════════════════ */

int agent_card_to_json(const AgentCard *card, char *buf, int buf_size) {
  char esc_name[128], esc_desc[512], esc_model[128], esc_ep[1024];
  json_escape(card->name, esc_name, sizeof(esc_name));
  json_escape(card->description, esc_desc, sizeof(esc_desc));
  json_escape(card->model, esc_model, sizeof(esc_model));
  json_escape(card->endpoint, esc_ep, sizeof(esc_ep));

  int n = snprintf(buf, buf_size,
                   "{\n"
                   "  \"name\": \"%s\",\n"
                   "  \"description\": \"%s\",\n"
                   "  \"model\": \"%s\",\n"
                   "  \"endpoint\": \"%s\",\n"
                   "  \"skills\": [",
                   esc_name, esc_desc, esc_model, esc_ep);

  for (int i = 0; i < card->skill_count; i++) {
    char esc_skill[128];
    json_escape(card->skills[i], esc_skill, sizeof(esc_skill));
    n += snprintf(buf + n, buf_size - n, "%s\"%s\"", i > 0 ? ", " : "",
                  esc_skill);
  }
  n += snprintf(buf + n, buf_size - n, "]\n}");
  return n;
}

int task_to_json(const Task *task, char *buf, int buf_size) {
  char esc_id[64], esc_from[128], esc_to[128];
  json_escape(task->id, esc_id, sizeof(esc_id));
  json_escape(task->from_agent, esc_from, sizeof(esc_from));
  json_escape(task->to_agent, esc_to, sizeof(esc_to));

  int n = snprintf(buf, buf_size,
                   "{\n"
                   "  \"id\": \"%s\",\n"
                   "  \"state\": \"%s\",\n"
                   "  \"from_agent\": \"%s\",\n"
                   "  \"to_agent\": \"%s\",\n"
                   "  \"created_at\": %lld,\n"
                   "  \"updated_at\": %lld,\n"
                   "  \"messages\": [\n",
                   esc_id, task_state_str(task->state), esc_from, esc_to,
                   (long long)task->created_at, (long long)task->updated_at);

  for (int i = 0; i < task->message_count; i++) {
    char esc_content[PACT_MAX_CONTENT * 2];
    char esc_sender[128];
    json_escape(task->messages[i].content, esc_content, sizeof(esc_content));
    json_escape(task->messages[i].sender, esc_sender, sizeof(esc_sender));
    n += snprintf(buf + n, buf_size - n,
                  "    { \"role\": \"%s\", \"sender\": \"%s\", \"content\": "
                  "\"%s\", \"timestamp\": "
                  "%lld }%s\n",
                  role_str(task->messages[i].role), esc_sender, esc_content,
                  (long long)task->messages[i].timestamp,
                  i < task->message_count - 1 ? "," : "");
  }
  n += snprintf(buf + n, buf_size - n, "  ]\n}");
  return n;
}

int envelope_to_json(const PactEnvelope *env, char *buf, int buf_size) {
  char esc_from[128], esc_to[128], esc_tid[64],
      esc_payload[PACT_MAX_CONTENT * 2];
  json_escape(env->from, esc_from, sizeof(esc_from));
  json_escape(env->to, esc_to, sizeof(esc_to));
  json_escape(env->task_id, esc_tid, sizeof(esc_tid));
  json_escape(env->payload, esc_payload, sizeof(esc_payload));

  return snprintf(buf, buf_size,
                  "{\n"
                  "  \"method\": \"%s\",\n"
                  "  \"from\": \"%s\",\n"
                  "  \"to\": \"%s\",\n"
                  "  \"task_id\": \"%s\",\n"
                  "  \"payload\": \"%s\",\n"
                  "  \"timestamp\": %lld\n"
                  "}",
                  method_str(env->method), esc_from, esc_to, esc_tid,
                  esc_payload, (long long)env->timestamp);
}

/* ══════════════════════════════════════════════════════════════════════
   JSON Deserialization
   ══════════════════════════════════════════════════════════════════════ */

int agent_card_from_json(const char *json, AgentCard *card) {
  memset(card, 0, sizeof(AgentCard));

  if (!json_get_string(json, "name", card->name, sizeof(card->name)))
    return 0;
  json_get_string(json, "description", card->description,
                  sizeof(card->description));
  json_get_string(json, "model", card->model, sizeof(card->model));
  json_get_string(json, "endpoint", card->endpoint, sizeof(card->endpoint));

  const char *sk = strstr(json, "\"skills\"");
  if (sk) {
    sk = strchr(sk, '[');
    if (sk) {
      sk++;
      card->skill_count = 0;
      while (*sk && *sk != ']' && card->skill_count < PACT_MAX_SKILLS) {
        sk = skip_ws(sk);
        if (*sk == '"') {
          sk++;
          int i = 0;
          while (*sk && *sk != '"' && i < PACT_MAX_SKILL_LEN - 1) {
            card->skills[card->skill_count][i++] = *sk++;
          }
          card->skills[card->skill_count][i] = '\0';
          card->skill_count++;
          if (*sk == '"')
            sk++;
        }
        if (*sk == ',')
          sk++;
      }
    }
  }
  return 1;
}

int task_from_json(const char *json, Task *task) {
  memset(task, 0, sizeof(Task));

  json_get_string(json, "id", task->id, sizeof(task->id));
  json_get_string(json, "from_agent", task->from_agent,
                  sizeof(task->from_agent));
  json_get_string(json, "to_agent", task->to_agent, sizeof(task->to_agent));

  char state_str_buf[32];
  if (json_get_string(json, "state", state_str_buf, sizeof(state_str_buf))) {
    if (strcmp(state_str_buf, "submitted") == 0)
      task->state = TASK_SUBMITTED;
    else if (strcmp(state_str_buf, "working") == 0)
      task->state = TASK_WORKING;
    else if (strcmp(state_str_buf, "input_required") == 0)
      task->state = TASK_INPUT_REQUIRED;
    else if (strcmp(state_str_buf, "completed") == 0)
      task->state = TASK_COMPLETED;
    else if (strcmp(state_str_buf, "failed") == 0)
      task->state = TASK_FAILED;
    else if (strcmp(state_str_buf, "canceled") == 0)
      task->state = TASK_CANCELED;
  }

  int ct = 0;
  json_get_int(json, "created_at", &ct);
  task->created_at = ct;
  json_get_int(json, "updated_at", &ct);
  task->updated_at = ct;

  const char *msgs = strstr(json, "\"messages\"");
  if (msgs) {
    msgs = strchr(msgs, '[');
    if (msgs) {
      msgs++;
      task->message_count = 0;
      while (*msgs && *msgs != ']' && task->message_count < PACT_MAX_MESSAGES) {
        const char *obj = strchr(msgs, '{');
        if (!obj)
          break;
        const char *obj_end = strchr(obj, '}');
        if (!obj_end)
          break;

        int obj_len = (int)(obj_end - obj + 1);
        char msg_json[PACT_MAX_CONTENT];
        if (obj_len < (int)sizeof(msg_json)) {
          memcpy(msg_json, obj, obj_len);
          msg_json[obj_len] = '\0';

          char role_s[16];
          Message *m = &task->messages[task->message_count];
          memset(m, 0, sizeof(Message));
          if (json_get_string(msg_json, "role", role_s, sizeof(role_s))) {
            if (strcmp(role_s, "user") == 0)
              m->role = ROLE_USER;
            else if (strcmp(role_s, "assistant") == 0)
              m->role = ROLE_AGENT;
            else if (strcmp(role_s, "system") == 0)
              m->role = ROLE_SYSTEM;
            else
              m->role = ROLE_USER;
          }
          json_get_string(msg_json, "sender", m->sender, sizeof(m->sender));
          json_get_string(msg_json, "content", m->content, sizeof(m->content));
          int ts = 0;
          json_get_int(msg_json, "timestamp", &ts);
          m->timestamp = ts;
          task->message_count++;
        }
        msgs = obj_end + 1;
      }
    }
  }
  return 1;
}

/* ══════════════════════════════════════════════════════════════════════
   Ollama API JSON helpers
   ══════════════════════════════════════════════════════════════════════ */

int ollama_chat_request_json(const char *model, const Message *messages,
                             int count, char *buf, int buf_size) {
  char esc_model[128];
  json_escape(model, esc_model, sizeof(esc_model));

  int n = snprintf(buf, buf_size,
                   "{ \"model\": \"%s\", \"stream\": false, \"messages\": [\n",
                   esc_model);

  for (int i = 0; i < count; i++) {
    char esc_content[PACT_MAX_CONTENT * 2];
    json_escape(messages[i].content, esc_content, sizeof(esc_content));
    n += snprintf(buf + n, buf_size - n,
                  "  { \"role\": \"%s\", \"content\": \"%s\" }%s\n",
                  role_str(messages[i].role), esc_content,
                  i < count - 1 ? "," : "");
  }
  n += snprintf(buf + n, buf_size - n, "] }");
  return n;
}

int ollama_chat_response_parse(const char *json, char *content,
                               int content_size) {
  const char *msg = strstr(json, "\"message\"");
  if (!msg)
    return 0;

  const char *c = strstr(msg, "\"content\"");
  if (!c)
    return 0;

  c += strlen("\"content\"");
  c = skip_ws(c);
  if (*c != ':')
    return 0;
  c++;
  c = skip_ws(c);
  if (*c != '"')
    return 0;
  c++;

  int i = 0;
  while (*c && *c != '"' && i < content_size - 1) {
    if (*c == '\\' && *(c + 1)) {
      c++;
      switch (*c) {
      case 'n':
        content[i++] = '\n';
        break;
      case 'r':
        content[i++] = '\r';
        break;
      case 't':
        content[i++] = '\t';
        break;
      case '"':
        content[i++] = '"';
        break;
      case '\\':
        content[i++] = '\\';
        break;
      default:
        content[i++] = *c;
        break;
      }
    } else {
      content[i++] = *c;
    }
    c++;
  }
  content[i] = '\0';
  return 1;
}

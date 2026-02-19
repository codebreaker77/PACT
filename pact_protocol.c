#include "pact_protocol.h"
#include "pact_json.h"
#include <direct.h> /* _mkdir on Windows */
#include <io.h>     /* _findfirst, _findnext on Windows */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#define SLEEP_SEC(s) Sleep((s) * 1000)
#else
#include <unistd.h>
#define SLEEP_SEC(s) sleep(s)
#endif

/* ══════════════════════════════════════════════════════════════════════
   Internal helpers
   ══════════════════════════════════════════════════════════════════════ */

static int mkdirp(const char *path) {
  char tmp[PACT_MAX_PATH];
  char *p = NULL;
  snprintf(tmp, sizeof(tmp), "%s", path);
  for (p = tmp + 1; *p; p++) {
    if (*p == '/' || *p == '\\') {
      *p = '\0';
      _mkdir(tmp);
      *p = '/';
    }
  }
  return _mkdir(tmp);
}

static int write_file(const char *path, const char *content) {
  FILE *f = fopen(path, "w");
  if (!f) {
    fprintf(stderr, "  [FS] Error: cannot write %s\n", path);
    return -1;
  }
  fputs(content, f);
  fclose(f);
  return 0;
}

static int read_file(const char *path, char *buf, int buf_size) {
  FILE *f = fopen(path, "r");
  if (!f)
    return -1;
  int total = 0;
  int n;
  while (total < buf_size - 1 &&
         (n = (int)fread(buf + total, 1, buf_size - total - 1, f)) > 0) {
    total += n;
  }
  buf[total] = '\0';
  fclose(f);
  return total;
}

/* ══════════════════════════════════════════════════════════════════════
   Workspace
   ══════════════════════════════════════════════════════════════════════ */

int pact_init_workspace(void) {
  mkdirp(PACT_BASE_DIR "/agents");
  mkdirp(PACT_BASE_DIR "/tasks");
  mkdirp(PACT_BASE_DIR "/output");
  return 0;
}

/* ══════════════════════════════════════════════════════════════════════
   Agent Registration & Discovery
   ══════════════════════════════════════════════════════════════════════ */

int pact_register_agent(const AgentCard *card) {
  char dir[PACT_MAX_PATH];
  char card_path[PACT_MAX_PATH];

  snprintf(dir, sizeof(dir), "%s/agents/%s", PACT_BASE_DIR, card->name);
  snprintf(card_path, sizeof(card_path), "%s/agent.json", dir);

  mkdirp(dir);

  char json[4096];
  agent_card_to_json(card, json, sizeof(json));
  return write_file(card_path, json);
}

int pact_discover_agents(AgentCard *agents, int max_agents) {
  int count = 0;
  char search_pattern[PACT_MAX_PATH];
  snprintf(search_pattern, sizeof(search_pattern), "%s/agents/*",
           PACT_BASE_DIR);

  struct _finddata_t fdata;
  intptr_t hFind = _findfirst(search_pattern, &fdata);
  if (hFind == -1)
    return 0;

  do {
    if (fdata.attrib & _A_SUBDIR) {
      if (strcmp(fdata.name, ".") == 0 || strcmp(fdata.name, "..") == 0)
        continue;

      char card_path[PACT_MAX_PATH];
      snprintf(card_path, sizeof(card_path), "%s/agents/%s/agent.json",
               PACT_BASE_DIR, fdata.name);

      char json[4096];
      if (read_file(card_path, json, sizeof(json)) > 0) {
        if (agent_card_from_json(json, &agents[count])) {
          count++;
          if (count >= max_agents)
            break;
        }
      }
    }
  } while (_findnext(hFind, &fdata) == 0);

  _findclose(hFind);
  return count;
}

int pact_peer_exists(const char *peer_name) {
  char card_path[PACT_MAX_PATH];
  snprintf(card_path, sizeof(card_path), "%s/agents/%s/agent.json",
           PACT_BASE_DIR, peer_name);
  FILE *f = fopen(card_path, "r");
  if (f) {
    fclose(f);
    return 1;
  }
  return 0;
}

int pact_wait_for_peer(const char *peer_name) {
  printf("[WAIT] Waiting for peer '%s' to come online...\n", peer_name);
  while (!pact_peer_exists(peer_name)) {
    printf("  ... peer '%s' not found, retrying in %ds\n", peer_name,
           PACT_POLL_INTERVAL);
    SLEEP_SEC(PACT_POLL_INTERVAL);
  }
  printf("[WAIT] Peer '%s' is online!\n", peer_name);
  return 0;
}

/* ══════════════════════════════════════════════════════════════════════
   Task Management
   ══════════════════════════════════════════════════════════════════════ */

void pact_generate_task_id(char *id, int id_size) {
  srand((unsigned int)time(NULL) ^ (unsigned int)clock());
  snprintf(id, id_size, "task_%04x%04x", rand() & 0xFFFF, rand() & 0xFFFF);
}

int pact_create_task(Task *task) {
  task->created_at = time(NULL);
  task->updated_at = task->created_at;
  task->state = TASK_SUBMITTED;

  char path[PACT_MAX_PATH];
  snprintf(path, sizeof(path), "%s/tasks/%s.json", PACT_BASE_DIR, task->id);

  char *json = (char *)malloc(PACT_MAX_CONTENT * PACT_MAX_MESSAGES);
  if (!json)
    return -1;
  task_to_json(task, json, PACT_MAX_CONTENT * PACT_MAX_MESSAGES);
  int ret = write_file(path, json);
  free(json);
  return ret;
}

int pact_read_task(const char *task_id, Task *task) {
  char path[PACT_MAX_PATH];
  snprintf(path, sizeof(path), "%s/tasks/%s.json", PACT_BASE_DIR, task_id);

  char *json = (char *)malloc(PACT_MAX_CONTENT * PACT_MAX_MESSAGES);
  if (!json)
    return -1;
  int n = read_file(path, json, PACT_MAX_CONTENT * PACT_MAX_MESSAGES);
  if (n <= 0) {
    free(json);
    return -1;
  }
  int ret = task_from_json(json, task) ? 0 : -1;
  free(json);
  return ret;
}

int pact_update_task(const Task *task) {
  char path[PACT_MAX_PATH];
  snprintf(path, sizeof(path), "%s/tasks/%s.json", PACT_BASE_DIR, task->id);

  char *json = (char *)malloc(PACT_MAX_CONTENT * PACT_MAX_MESSAGES);
  if (!json)
    return -1;
  task_to_json(task, json, PACT_MAX_CONTENT * PACT_MAX_MESSAGES);
  int ret = write_file(path, json);
  free(json);
  return ret;
}

/* ══════════════════════════════════════════════════════════════════════
   Dynamic Conversation
   ══════════════════════════════════════════════════════════════════════ */

int pact_find_active_task(const char *my_name, Task *task) {
  char search_pattern[PACT_MAX_PATH];
  snprintf(search_pattern, sizeof(search_pattern), "%s/tasks/*.json",
           PACT_BASE_DIR);

  struct _finddata_t fdata;
  intptr_t hFind = _findfirst(search_pattern, &fdata);
  if (hFind == -1)
    return -1;

  do {
    char task_id[PACT_UUID_LEN];
    strncpy(task_id, fdata.name, sizeof(task_id) - 1);
    task_id[sizeof(task_id) - 1] = '\0';
    char *dot = strstr(task_id, ".json");
    if (dot)
      *dot = '\0';

    Task t;
    if (pact_read_task(task_id, &t) == 0) {
      if (t.state != TASK_COMPLETED && t.state != TASK_FAILED &&
          t.state != TASK_CANCELED) {
        if (strcmp(t.from_agent, my_name) == 0 ||
            strcmp(t.to_agent, my_name) == 0) {
          *task = t;
          _findclose(hFind);
          return 0;
        }
      }
    }
  } while (_findnext(hFind, &fdata) == 0);

  _findclose(hFind);
  return -1;
}

int pact_find_completed_task(const char *my_name, Task *task) {
  char search_pattern[PACT_MAX_PATH];
  snprintf(search_pattern, sizeof(search_pattern), "%s/tasks/*.json",
           PACT_BASE_DIR);

  struct _finddata_t fdata;
  intptr_t hFind = _findfirst(search_pattern, &fdata);
  if (hFind == -1)
    return -1;

  do {
    char task_id[PACT_UUID_LEN];
    strncpy(task_id, fdata.name, sizeof(task_id) - 1);
    task_id[sizeof(task_id) - 1] = '\0';
    char *dot = strstr(task_id, ".json");
    if (dot)
      *dot = '\0';

    Task t;
    if (pact_read_task(task_id, &t) == 0) {
      if (t.state == TASK_COMPLETED && (strcmp(t.from_agent, my_name) == 0 ||
                                        strcmp(t.to_agent, my_name) == 0)) {
        *task = t;
        _findclose(hFind);
        return 0;
      }
    }
  } while (_findnext(hFind, &fdata) == 0);

  _findclose(hFind);
  return -1;
}

int pact_is_my_turn(const Task *task, const char *my_name) {
  if (task->message_count == 0)
    return 0;

  for (int i = task->message_count - 1; i >= 0; i--) {
    if (task->messages[i].role == ROLE_SYSTEM)
      continue;
    return (strcmp(task->messages[i].sender, my_name) != 0);
  }
  return 0;
}

int pact_append_message(Task *task, const char *sender, MessageRole role,
                        const char *content) {
  if (task->message_count >= PACT_MAX_MESSAGES) {
    fprintf(stderr, "[PACT] Error: max messages reached\n");
    return -1;
  }

  Message *m = &task->messages[task->message_count++];
  memset(m, 0, sizeof(Message));
  m->role = role;
  strncpy(m->sender, sender, PACT_MAX_NAME - 1);
  strncpy(m->content, content, PACT_MAX_CONTENT - 1);
  m->content[PACT_MAX_CONTENT - 1] = '\0';
  m->timestamp = time(NULL);

  task->updated_at = time(NULL);
  task->state = TASK_WORKING;
  return pact_update_task(task);
}

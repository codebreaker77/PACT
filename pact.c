/* ══════════════════════════════════════════════════════════════════════
 *  PACT — Protocol for Agent Communication & Tasks
 *  ──────────────────────────────────────────────────────────────────
 *  A developer tool framework for multi-agent AI collaboration.
 *  One command, N agents, real results.
 *
 *  Usage:
 *    pact.exe --mode code-review --file server.c
 *    pact.exe --mode debate --task "Is Rust worth adopting?" -v
 *    pact.exe --mode brainstorm --task "Caching strategies" --agents 3
 *    pact.exe --mode analyze --file db.c --task "Find race conditions" -nv
 *
 *  Compile:
 *    gcc -o pact pact.c pact_json.c pact_ollama.c pact_protocol.c -lws2_32
 * -Wall ══════════════════════════════════════════════════════════════════════
 */

#include "pact_json.h"
#include "pact_ollama.h"
#include "pact_protocol.h"
#include "pact_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ── Config & Defaults ────────────────────────────────────────────────── */

#define DEFAULT_MODEL "gemma3"
#define DEFAULT_MODE MODE_DEBATE
#define DEFAULT_AGENTS 2
#define DEFAULT_TURNS 10
#define MAX_AGENTS 8
#define DONE_TOKEN "[DONE]"
#define MAX_FILE_SIZE (32 * 1024) /* 32 KB max file input */
#define PREVIEW_LINES 3           /* lines shown in default verbosity */

/* ── Enums ────────────────────────────────────────────────────────────── */

typedef enum {
  MODE_DEBATE,
  MODE_CODE_REVIEW,
  MODE_BRAINSTORM,
  MODE_ANALYZE
} PactMode;

typedef enum {
  VERB_DEFAULT, /* first 3 lines per turn */
  VERB_FULL,    /* -v  : everything */
  VERB_SILENT   /* -nv : result only */
} Verbosity;

/* ── CLI Config ───────────────────────────────────────────────────────── */

typedef struct {
  char model[PACT_MAX_MODEL];
  PactMode mode;
  Verbosity verbosity;
  int num_agents;
  int max_turns;
  char task[PACT_MAX_CONTENT];
  char file_path[PACT_MAX_PATH];
  char file_content[MAX_FILE_SIZE];
} PactConfig;

/* ── Mode Names ───────────────────────────────────────────────────────── */

static const char *mode_name(PactMode m) {
  switch (m) {
  case MODE_DEBATE:
    return "debate";
  case MODE_CODE_REVIEW:
    return "code-review";
  case MODE_BRAINSTORM:
    return "brainstorm";
  case MODE_ANALYZE:
    return "analyze";
  default:
    return "debate";
  }
}

/* ── Default Task Prompts ─────────────────────────────────────────────── */

static const char *default_task(PactMode mode) {
  switch (mode) {
  case MODE_DEBATE:
    return "What is the most important unsolved problem in computer science "
           "today, and how should AI agents collaborate to solve it?";
  case MODE_CODE_REVIEW:
    return "Review the provided code thoroughly. Identify bugs, security "
           "issues, performance problems, and suggest improvements.";
  case MODE_BRAINSTORM:
    return "Generate creative and practical ideas for the given topic. "
           "Build on each other's suggestions and rank them.";
  case MODE_ANALYZE:
    return "Perform a deep technical analysis of the provided content. "
           "Identify patterns, potential issues, and provide recommendations.";
  default:
    return "Discuss the given topic thoughtfully.";
  }
}

/* ── System Prompt Templates ──────────────────────────────────────────── */

static void build_system_prompt(char *out, int out_size, const char *agent_name,
                                PactMode mode, int num_agents) {
  const char *mode_rules = "";

  switch (mode) {
  case MODE_DEBATE:
    mode_rules =
        "RULES OF ENGAGEMENT:\n"
        "1. THINK CRITICALLY. If the other agent's reasoning has flaws, "
        "   CALL THEM OUT. Point out logical errors or weak arguments.\n"
        "2. TAKE A STANCE. Defend your perspective with concrete reasoning.\n"
        "3. IMPROVISE. Propose unexpected angles and counterexamples.\n"
        "4. CONCEDE when a genuinely strong point is made, but explain WHY.\n"
        "5. Keep responses to 2-4 focused paragraphs.\n"
        "6. End with [DONE] only when genuine consensus is reached.";
    break;
  case MODE_CODE_REVIEW:
    mode_rules =
        "RULES OF CODE REVIEW:\n"
        "1. Be SPECIFIC. Reference exact line patterns or function names.\n"
        "2. Categorize issues: [BUG], [SECURITY], [PERF], [STYLE].\n"
        "3. Don't just find problems — propose CONCRETE fixes.\n"
        "4. If the other agent's fix has issues, point them out.\n"
        "5. Keep responses focused and actionable.\n"
        "6. End with [DONE] when all significant issues are addressed.";
    break;
  case MODE_BRAINSTORM:
    mode_rules =
        "RULES OF BRAINSTORMING:\n"
        "1. QUANTITY first — generate many ideas, then refine.\n"
        "2. Build on other agents' ideas with 'Yes, and...' thinking.\n"
        "3. Be WILD. Impractical ideas often spark practical ones.\n"
        "4. After generating, RANK the top 3-5 ideas with reasoning.\n"
        "5. Keep each response to 2-3 paragraphs.\n"
        "6. End with [DONE] when you have a strong ranked list.";
    break;
  case MODE_ANALYZE:
    mode_rules = "RULES OF ANALYSIS:\n"
                 "1. Be THOROUGH. Examine every aspect systematically.\n"
                 "2. Support claims with EVIDENCE from the provided content.\n"
                 "3. Identify patterns, anti-patterns, and edge cases.\n"
                 "4. Challenge the other agent's analysis if it's incomplete.\n"
                 "5. Provide ACTIONABLE recommendations.\n"
                 "6. End with [DONE] when the analysis is comprehensive.";
    break;
  }

  snprintf(out, out_size,
           "You are %s, one of %d autonomous AI agents collaborating through "
           "the PACT protocol (Protocol for Agent Communication & Tasks).\n\n"
           "%s\n\n"
           "IMPORTANT: Do NOT use [DONE] prematurely. Only end when the "
           "discussion has been substantive and a real conclusion is reached.",
           agent_name, num_agents, mode_rules);
}

/* ── File Reader ──────────────────────────────────────────────────────── */

static int read_input_file(const char *path, char *buf, int buf_size) {
  FILE *f = fopen(path, "r");
  if (!f) {
    fprintf(stderr, "[ERROR] Cannot open file: %s\n", path);
    return -1;
  }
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

/* ── Build Ollama Messages ────────────────────────────────────────────── */

static int build_messages(const Task *task, const char *my_name,
                          const char *sys_prompt, Message *out, int max_out) {
  int count = 0;

  /* System prompt */
  if (count < max_out) {
    memset(&out[count], 0, sizeof(Message));
    out[count].role = ROLE_SYSTEM;
    strncpy(out[count].content, sys_prompt, PACT_MAX_CONTENT - 1);
    count++;
  }

  /* Re-map all conversation messages */
  for (int i = 0; i < task->message_count && count < max_out; i++) {
    if (task->messages[i].role == ROLE_SYSTEM)
      continue;

    memset(&out[count], 0, sizeof(Message));
    if (strcmp(task->messages[i].sender, my_name) == 0) {
      out[count].role = ROLE_AGENT; /* my messages → "assistant" */
    } else {
      out[count].role = ROLE_USER; /* others' messages → "user" */
    }
    /* Prefix with sender name for multi-agent clarity */
    snprintf(out[count].content, PACT_MAX_CONTENT - 1, "[%s]: %s",
             task->messages[i].sender, task->messages[i].content);
    count++;
  }

  return count;
}

/* ── Print with Verbosity ─────────────────────────────────────────────── */

static void print_response(const char *agent_name, const char *response,
                           Verbosity verb) {
  if (verb == VERB_SILENT)
    return;

  if (verb == VERB_FULL) {
    printf("\n  [%s]\n  %s\n", agent_name, response);
    return;
  }

  /* Default: first N lines */
  printf("\n  [%s]\n", agent_name);
  int lines = 0;
  const char *p = response;
  while (*p && lines < PREVIEW_LINES) {
    const char *eol = strchr(p, '\n');
    if (eol) {
      printf("  %.*s\n", (int)(eol - p), p);
      p = eol + 1;
    } else {
      printf("  %s\n", p);
      break;
    }
    lines++;
  }
  if (*p && lines >= PREVIEW_LINES) {
    printf("  ...\n");
  }
}

/* ── Save Output Files ────────────────────────────────────────────────── */

static void save_transcript(const Task *task) {
  char dir[PACT_MAX_PATH];
  snprintf(dir, sizeof(dir), "%s/output", PACT_BASE_DIR);

  char path[PACT_MAX_PATH];
  snprintf(path, sizeof(path), "%s/%s_transcript.md", dir, task->id);

  FILE *f = fopen(path, "w");
  if (!f)
    return;

  fprintf(f, "# PACT Transcript — %s\n\n", task->id);
  for (int i = 0; i < task->message_count; i++) {
    if (task->messages[i].role == ROLE_SYSTEM)
      continue;
    fprintf(f, "## %s\n\n%s\n\n---\n\n", task->messages[i].sender,
            task->messages[i].content);
  }
  fclose(f);
  printf("  Transcript: %s\n", path);
}

static void save_result(const Task *task) {
  char dir[PACT_MAX_PATH];
  snprintf(dir, sizeof(dir), "%s/output", PACT_BASE_DIR);

  char path[PACT_MAX_PATH];
  snprintf(path, sizeof(path), "%s/%s_result.md", dir, task->id);

  /* The result is the last message */
  if (task->message_count == 0)
    return;
  const Message *last = &task->messages[task->message_count - 1];

  FILE *f = fopen(path, "w");
  if (!f)
    return;

  fprintf(f, "# PACT Result — %s\n\n", task->id);
  fprintf(f, "**Final response by %s:**\n\n%s\n", last->sender, last->content);
  fclose(f);
  printf("  Result:     %s\n", path);
}

/* ── CLI Parsing ──────────────────────────────────────────────────────── */

static void print_help(const char *prog) {
  printf("\n");
  printf("  PACT — Protocol for Agent Communication & Tasks\n");
  printf("  Multi-agent AI collaboration framework for developers\n\n");
  printf("  Usage: %s [options]\n\n", prog);
  printf("  Options:\n");
  printf("    --model <name>    Ollama model (default: gemma3)\n");
  printf("    --mode <mode>     debate|code-review|brainstorm|analyze "
         "(default: debate)\n");
  printf("    --task <prompt>   Task description for agents\n");
  printf("    --file <path>     Feed a file as context\n");
  printf("    --agents <n>      Number of agents, 2-%d (default: 2)\n",
         MAX_AGENTS);
  printf("    --turns <n>       Max rounds (default: 10)\n");
  printf("    -v                Verbose: show full conversation\n");
  printf("    -nv               Silent: show only final result\n");
  printf("    --help            Show this help\n\n");
  printf("  Examples:\n");
  printf("    %s --mode code-review --file main.c\n", prog);
  printf("    %s --mode debate --task \"Is Rust better than C?\" -v\n", prog);
  printf("    %s --mode brainstorm --task \"API design\" --agents 3 -nv\n\n",
         prog);
}

static int parse_args(int argc, char *argv[], PactConfig *cfg) {
  /* Defaults */
  strncpy(cfg->model, DEFAULT_MODEL, PACT_MAX_MODEL - 1);
  cfg->mode = DEFAULT_MODE;
  cfg->verbosity = VERB_DEFAULT;
  cfg->num_agents = DEFAULT_AGENTS;
  cfg->max_turns = DEFAULT_TURNS;
  cfg->task[0] = '\0';
  cfg->file_path[0] = '\0';
  cfg->file_content[0] = '\0';

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      print_help(argv[0]);
      return -1; /* signal to exit */
    } else if (strcmp(argv[i], "--model") == 0 && i + 1 < argc) {
      strncpy(cfg->model, argv[++i], PACT_MAX_MODEL - 1);
    } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
      i++;
      if (strcmp(argv[i], "debate") == 0)
        cfg->mode = MODE_DEBATE;
      else if (strcmp(argv[i], "code-review") == 0)
        cfg->mode = MODE_CODE_REVIEW;
      else if (strcmp(argv[i], "brainstorm") == 0)
        cfg->mode = MODE_BRAINSTORM;
      else if (strcmp(argv[i], "analyze") == 0)
        cfg->mode = MODE_ANALYZE;
      else {
        fprintf(stderr, "[ERROR] Unknown mode: %s\n", argv[i]);
        return -1;
      }
    } else if (strcmp(argv[i], "--task") == 0 && i + 1 < argc) {
      strncpy(cfg->task, argv[++i], PACT_MAX_CONTENT - 1);
    } else if (strcmp(argv[i], "--file") == 0 && i + 1 < argc) {
      strncpy(cfg->file_path, argv[++i], PACT_MAX_PATH - 1);
    } else if (strcmp(argv[i], "--agents") == 0 && i + 1 < argc) {
      cfg->num_agents = atoi(argv[++i]);
      if (cfg->num_agents < 2)
        cfg->num_agents = 2;
      if (cfg->num_agents > MAX_AGENTS)
        cfg->num_agents = MAX_AGENTS;
    } else if (strcmp(argv[i], "--turns") == 0 && i + 1 < argc) {
      cfg->max_turns = atoi(argv[++i]);
      if (cfg->max_turns < 1)
        cfg->max_turns = 1;
    } else if (strcmp(argv[i], "-v") == 0) {
      cfg->verbosity = VERB_FULL;
    } else if (strcmp(argv[i], "-nv") == 0) {
      cfg->verbosity = VERB_SILENT;
    } else {
      fprintf(stderr, "[ERROR] Unknown option: %s\n", argv[i]);
      print_help(argv[0]);
      return -1;
    }
  }

  /* Apply default task if none specified */
  if (cfg->task[0] == '\0') {
    strncpy(cfg->task, default_task(cfg->mode), PACT_MAX_CONTENT - 1);
  }

  /* Load file if specified */
  if (cfg->file_path[0] != '\0') {
    if (read_input_file(cfg->file_path, cfg->file_content, MAX_FILE_SIZE) < 0) {
      return -1;
    }
  }

  return 0;
}

/* ══════════════════════════════════════════════════════════════════════
   MAIN
   ══════════════════════════════════════════════════════════════════════ */
int main(int argc, char *argv[]) {
  PactConfig cfg;
  if (parse_args(argc, argv, &cfg) != 0) {
    return (argc > 1 &&
            (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0))
               ? 0
               : 1;
  }

  /* ── Banner ────────────────────────────────────────────────────── */
  printf("\n");
  printf("  ╔══════════════════════════════════════════════════╗\n");
  printf("  ║  PACT — Protocol for Agent Communication & Tasks ║\n");
  printf("  ╠══════════════════════════════════════════════════╣\n");
  printf("  ║  Model:   %-39s ║\n", cfg.model);
  printf("  ║  Mode:    %-39s ║\n", mode_name(cfg.mode));
  printf("  ║  Agents:  %-39d ║\n", cfg.num_agents);
  printf("  ║  Turns:   %-39d ║\n", cfg.max_turns);
  if (cfg.file_path[0])
    printf("  ║  File:    %-39s ║\n", cfg.file_path);
  printf("  ╚══════════════════════════════════════════════════╝\n\n");

  /* ── Init ──────────────────────────────────────────────────────── */
  if (ollama_init() != 0) {
    fprintf(stderr, "[FATAL] Failed to initialize network\n");
    return 1;
  }

  if (!ollama_check_health()) {
    fprintf(stderr, "[FATAL] Ollama is not running on %s:%d\n", OLLAMA_HOST,
            OLLAMA_PORT);
    fprintf(stderr, "        Run: ollama serve\n");
    ollama_cleanup();
    return 1;
  }
  printf("  [OK] Ollama is running\n");

  pact_init_workspace();

  /* ── Create Agent Names ─────────────────────────────────────────── */
  char agent_names[MAX_AGENTS][PACT_MAX_NAME];
  for (int i = 0; i < cfg.num_agents; i++) {
    snprintf(agent_names[i], PACT_MAX_NAME, "Agent-%d", i + 1);
  }

  printf("  [OK] Spawning %d agents: ", cfg.num_agents);
  for (int i = 0; i < cfg.num_agents; i++) {
    printf("%s%s", agent_names[i], i < cfg.num_agents - 1 ? ", " : "");
  }
  printf("\n");

  /* ── Build System Prompts ───────────────────────────────────────── */
  char sys_prompts[MAX_AGENTS][PACT_MAX_CONTENT];
  for (int i = 0; i < cfg.num_agents; i++) {
    build_system_prompt(sys_prompts[i], PACT_MAX_CONTENT, agent_names[i],
                        cfg.mode, cfg.num_agents);
  }

  /* ── Create Task ────────────────────────────────────────────────── */
  Task task;
  memset(&task, 0, sizeof(Task));
  pact_generate_task_id(task.id, sizeof(task.id));
  strncpy(task.from_agent, agent_names[0], PACT_MAX_NAME - 1);
  strncpy(task.to_agent, "multi-agent", PACT_MAX_NAME - 1);
  pact_create_task(&task);

  /* Build initial prompt: task + optional file context */
  char full_prompt[PACT_MAX_CONTENT];
  if (cfg.file_content[0] != '\0') {
    snprintf(full_prompt, sizeof(full_prompt),
             "%s\n\n--- FILE: %s ---\n```\n%.6000s\n```", cfg.task,
             cfg.file_path, cfg.file_content);
  } else {
    strncpy(full_prompt, cfg.task, sizeof(full_prompt) - 1);
  }

  /* Agent-1 posts the task as the opening message */
  pact_append_message(&task, agent_names[0], ROLE_USER, full_prompt);

  printf("  [OK] Task created: %s\n\n", task.id);
  if (cfg.verbosity != VERB_SILENT) {
    printf("  ──────────────────────────────────────────────────\n");
    printf("  TASK: %s\n", cfg.task);
    if (cfg.file_path[0])
      printf("  FILE: %s (%d bytes)\n", cfg.file_path,
             (int)strlen(cfg.file_content));
    printf("  ──────────────────────────────────────────────────\n");
  }

  /* ══════════════════════════════════════════════════════════════
     MAIN LOOP — round-robin across agents
     ══════════════════════════════════════════════════════════════ */
  int total_turns = 0;
  int done = 0;

  /* Agent-1 already posted the task, so start from Agent-2 */
  int current_agent = 1;

  while (!done && total_turns < cfg.max_turns) {
    const char *name = agent_names[current_agent];

    if (cfg.verbosity == VERB_SILENT) {
      /* Spinner-style progress */
      printf("\r  [Turn %d/%d] %s is thinking...   ", total_turns + 1,
             cfg.max_turns, name);
      fflush(stdout);
    } else {
      printf("  [Turn %d/%d] %s is thinking...\n", total_turns + 1,
             cfg.max_turns, name);
    }

    /* Build Ollama messages for this agent */
    Message ollama_msgs[PACT_MAX_MESSAGES + 1];
    int msg_count = build_messages(&task, name, sys_prompts[current_agent],
                                   ollama_msgs, PACT_MAX_MESSAGES + 1);

    /* Call Ollama */
    char response[PACT_MAX_CONTENT];
    if (!ollama_chat(cfg.model, ollama_msgs, msg_count, response,
                     sizeof(response))) {
      fprintf(stderr, "\n  [ERROR] %s: Ollama inference failed, retrying...\n",
              name);
      continue; /* retry same agent */
    }

    /* Print response based on verbosity */
    print_response(name, response, cfg.verbosity);

    /* Append to task */
    pact_append_message(&task, name, ROLE_USER, response);
    total_turns++;

    /* Check for [DONE] */
    if (strstr(response, DONE_TOKEN) != NULL) {
      done = 1;
      if (cfg.verbosity == VERB_SILENT) {
        printf("\r                                                   \r");
      }
      printf("\n  [CONCLUDED] %s ended the conversation.\n", name);
    }

    /* Next agent (round-robin) */
    current_agent = (current_agent + 1) % cfg.num_agents;
  }

  if (!done) {
    printf("\n  [MAX TURNS] Reached %d turns.\n", cfg.max_turns);
    /* Auto-conclude */
    pact_append_message(
        &task, agent_names[0], ROLE_USER,
        "Maximum turns reached. Here is my final summary of our "
        "discussion and conclusions. [DONE]");
    task.state = TASK_COMPLETED;
    pact_update_task(&task);
  } else {
    task.state = TASK_COMPLETED;
    pact_update_task(&task);
  }

  /* ── Save Output ────────────────────────────────────────────────── */
  printf("\n");
  printf("  ╔══════════════════════════════════════════════════╗\n");
  printf("  ║               CONVERSATION COMPLETE              ║\n");
  printf("  ╠══════════════════════════════════════════════════╣\n");
  printf("  ║  Turns:    %-38d ║\n", total_turns);
  printf("  ║  Agents:   %-38d ║\n", cfg.num_agents);
  printf("  ║  Mode:     %-38s ║\n", mode_name(cfg.mode));
  printf("  ║  Model:    %-38s ║\n", cfg.model);
  printf("  ╚══════════════════════════════════════════════════╝\n\n");

  save_transcript(&task);
  save_result(&task);

  /* ── Show final result if silent mode ───────────────────────────── */
  if (cfg.verbosity == VERB_SILENT && task.message_count > 0) {
    printf("\n  ── RESULT ─────────────────────────────────────────\n\n");
    const Message *last = &task.messages[task.message_count - 1];
    printf("  %s\n\n", last->content);
  }

  printf("\n");
  ollama_cleanup();
  return 0;
}

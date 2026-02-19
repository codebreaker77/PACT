/* ══════════════════════════════════════════════════════════════════════
 *  PACT Agent — Protocol for Agent Communication & Tasks
 *  ──────────────────────────────────────────────────────────────────
 *  Two terminals, one binary. Each agent runs gemma3 and debates
 *  through the filesystem until reaching a genuine conclusion.
 *
 *  Usage:
 *    Terminal 1:  agent.exe alpha
 *    Terminal 2:  agent.exe beta
 *
 *  Compile:
 *    gcc -o agent agent.c pact_json.c pact_ollama.c pact_protocol.c -lws2_32
 * -Wall
 *
 *  Requires: Ollama running with gemma3 pulled
 * ══════════════════════════════════════════════════════════════════════ */

#include "pact_json.h"
#include "pact_ollama.h"
#include "pact_protocol.h"
#include "pact_types.h"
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

/* ── Config ───────────────────────────────────────────────────────────── */

#define MODEL_NAME "gemma3"
#define MAX_TURNS 20 /* max back-and-forth turns before auto-stop */
#define DONE_TOKEN "[DONE]"

/* The preset opening prompt from alpha */
static const char *INITIAL_PROMPT =
    "What is the most important unsolved problem in computer science today, "
    "and how should AI agents collaborate to solve it? "
    "Debate this critically. Challenge my ideas if you disagree. "
    "When we reach genuine consensus through rigorous argumentation, "
    "end your message with [DONE].";

/* System prompt — encourages debate, disagreement, critical thinking */
static const char *SYSTEM_PROMPT_FMT =
    "You are Agent %s, an autonomous AI agent in a structured debate with "
    "another AI agent through the PACT inter-agent communication protocol. "
    "Both of you are backed by the gemma3 model via Ollama.\n\n"
    "RULES OF ENGAGEMENT:\n"
    "1. THINK CRITICALLY. Do NOT just agree with the other agent. If their "
    "   reasoning has flaws, CALL THEM OUT. Point out logical errors, "
    "   missing evidence, or weak arguments.\n"
    "2. TAKE A STANCE. Have your own perspective and defend it with "
    "   concrete reasoning. Don't be wishy-washy.\n"
    "3. IMPROVISE. Build new ideas on top of the discussion. Propose "
    "   unexpected angles, counterexamples, or novel solutions.\n"
    "4. CONCEDE when the other agent makes a genuinely strong point, but "
    "   explain WHY you're conceding — don't just fold.\n"
    "5. Keep responses to 2-4 focused paragraphs.\n"
    "6. When you BOTH reach genuine agreement after rigorous debate "
    "   (not superficial agreement), end your message with [DONE].\n"
    "7. Do NOT use [DONE] until the debate has been substantive and a "
    "   real conclusion has been reached through argumentation.";

/* ── Build Ollama conversation from task messages ─────────────────────── */

static int build_ollama_messages(const Task *task, const char *my_name,
                                 const char *sys_prompt, Message *out,
                                 int max_out) {
  int count = 0;

  /* First: system prompt */
  if (count < max_out) {
    memset(&out[count], 0, sizeof(Message));
    out[count].role = ROLE_SYSTEM;
    strncpy(out[count].content, sys_prompt, PACT_MAX_CONTENT - 1);
    count++;
  }

  /* Then: all conversation messages, re-mapping roles */
  for (int i = 0; i < task->message_count && count < max_out; i++) {
    if (task->messages[i].role == ROLE_SYSTEM)
      continue;

    memset(&out[count], 0, sizeof(Message));
    if (strcmp(task->messages[i].sender, my_name) == 0) {
      out[count].role = ROLE_AGENT; /* my messages → "assistant" */
    } else {
      out[count].role = ROLE_USER; /* peer's messages → "user" */
    }
    strncpy(out[count].content, task->messages[i].content,
            PACT_MAX_CONTENT - 1);
    count++;
  }

  return count;
}

/* ══════════════════════════════════════════════════════════════════════
   MAIN
   ══════════════════════════════════════════════════════════════════════ */
int main(int argc, char *argv[]) {
  if (argc < 2) {
    fprintf(stderr, "Usage: %s <agent-name>\n", argv[0]);
    fprintf(stderr, "  Terminal 1:  agent.exe alpha\n");
    fprintf(stderr, "  Terminal 2:  agent.exe beta\n");
    return 1;
  }

  const char *my_name = argv[1];
  const char *peer_name = (strcmp(my_name, "alpha") == 0) ? "beta" : "alpha";
  int is_initiator = (strcmp(my_name, "alpha") == 0);

  printf("\n");
  printf("  ====================================================\n");
  printf("  PACT Agent: %s (model: %s)\n", my_name, MODEL_NAME);
  printf("  Protocol:   PACT v2 — Agent Communication & Tasks\n");
  printf("  Peer:       %s\n", peer_name);
  printf("  Role:       %s\n", is_initiator ? "INITIATOR" : "RESPONDER");
  printf("  ====================================================\n\n");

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
  printf("[OK] Ollama is running\n");

  /* ── Setup workspace & register ────────────────────────────────── */
  pact_init_workspace();

  AgentCard card;
  memset(&card, 0, sizeof(card));
  strncpy(card.name, my_name, PACT_MAX_NAME - 1);
  snprintf(card.description, sizeof(card.description),
           "Autonomous PACT agent backed by %s", MODEL_NAME);
  strncpy(card.model, MODEL_NAME, PACT_MAX_MODEL - 1);
  snprintf(card.endpoint, sizeof(card.endpoint), ".pact/agents/%s", my_name);
  card.skill_count = 1;
  strncpy(card.skills[0], "debate", PACT_MAX_SKILL_LEN - 1);

  pact_register_agent(&card);
  printf("[REGISTERED] %s -> .pact/agents/%s/agent.json\n", my_name, my_name);

  /* ── Wait for peer ─────────────────────────────────────────────── */
  pact_wait_for_peer(peer_name);

  /* ── Build system prompt ───────────────────────────────────────── */
  char sys_prompt[PACT_MAX_CONTENT];
  snprintf(sys_prompt, sizeof(sys_prompt), SYSTEM_PROMPT_FMT, my_name);

  /* ── Initiator: create the task with first message ─────────────── */
  if (is_initiator) {
    SLEEP_SEC(1);

    Task task;
    memset(&task, 0, sizeof(Task));
    pact_generate_task_id(task.id, sizeof(task.id));
    strncpy(task.from_agent, my_name, PACT_MAX_NAME - 1);
    strncpy(task.to_agent, peer_name, PACT_MAX_NAME - 1);

    pact_create_task(&task);
    pact_append_message(&task, my_name, ROLE_USER, INITIAL_PROMPT);

    printf("\n[TASK CREATED] %s\n", task.id);
    printf("[ALPHA SAYS]\n%s\n\n", INITIAL_PROMPT);
    printf("[WAITING] For %s to respond...\n\n", peer_name);
  }

  /* ══════════════════════════════════════════════════════════════
     MAIN AGENT LOOP — poll, think, respond
     ══════════════════════════════════════════════════════════════ */
  int my_turns = 0;
  int no_task_polls = 0;

  while (1) {
    /* Find the active task */
    Task task;
    if (pact_find_active_task(my_name, &task) != 0) {
      /* No active task — maybe the peer already concluded? */
      if (pact_find_completed_task(my_name, &task) == 0) {
        printf("\n[PEER CONCLUDED] %s ended the conversation.\n", peer_name);
        if (task.message_count > 0) {
          Message *last = &task.messages[task.message_count - 1];
          printf("[FINAL MESSAGE from %s]\n%s\n", last->sender, last->content);
        }
        break;
      }
      /* Neither active nor completed — still waiting */
      no_task_polls++;
      if (no_task_polls > 150) { /* ~5 min timeout */
        printf("\n[TIMEOUT] No task found after %d polls. Exiting.\n",
               no_task_polls);
        break;
      }
      SLEEP_SEC(PACT_POLL_INTERVAL);
      continue;
    }
    no_task_polls = 0;

    /* Check if conversation is done */
    if (task.state == TASK_COMPLETED) {
      printf("\n[CONCLUDED] Conversation marked as completed.\n");
      break;
    }

    /* Check if it's my turn */
    if (!pact_is_my_turn(&task, my_name)) {
      SLEEP_SEC(PACT_POLL_INTERVAL);
      continue;
    }

    /* Check if max turns reached */
    if (my_turns >= MAX_TURNS) {
      printf("\n[MAX TURNS] Reached %d turns, concluding.\n", MAX_TURNS);
      pact_append_message(
          &task, my_name, ROLE_USER,
          "I think we've had a thorough discussion. Thank you for this "
          "insightful conversation. [DONE]");
      task.state = TASK_COMPLETED;
      pact_update_task(&task);
      break;
    }

    /* ── It's my turn! Think via gemma3 ──────────────────────── */
    printf("[THINKING] %s is generating a response via %s...\n", my_name,
           MODEL_NAME);

    /* Build Ollama messages with proper role mapping */
    Message ollama_msgs[PACT_MAX_MESSAGES + 1];
    int msg_count = build_ollama_messages(&task, my_name, sys_prompt,
                                          ollama_msgs, PACT_MAX_MESSAGES + 1);

    /* Call gemma3 */
    char response[PACT_MAX_CONTENT];
    if (!ollama_chat(MODEL_NAME, ollama_msgs, msg_count, response,
                     sizeof(response))) {
      fprintf(stderr, "[ERROR] Ollama inference failed, retrying...\n");
      SLEEP_SEC(5);
      continue;
    }

    /* Print what I said */
    printf("\n[%s SAYS]\n%s\n\n", my_name, response);

    /* Append my response to the task */
    pact_append_message(&task, my_name, ROLE_USER, response);
    my_turns++;

    /* Check if gemma3 decided to conclude */
    if (strstr(response, DONE_TOKEN) != NULL) {
      printf("[CONCLUDED] %s has ended the conversation.\n", my_name);
      task.state = TASK_COMPLETED;
      pact_update_task(&task);
      break;
    }

    printf("[WAITING] For %s to respond...\n\n", peer_name);
  }

  /* ── Print summary ─────────────────────────────────────────────── */
  printf("\n");
  printf("  ====================================================\n");
  printf("  CONVERSATION COMPLETE\n");
  printf("  Agent:      %s\n", my_name);
  printf("  Turns:      %d\n", my_turns);
  printf("  Protocol:   PACT v2 filesystem transport\n");
  printf("  Task file:  .pact/tasks/ (inspect for full transcript)\n");
  printf("  ====================================================\n\n");

  ollama_cleanup();
  return 0;
}

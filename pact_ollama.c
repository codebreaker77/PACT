#include "pact_ollama.h"
#include "pact_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef SOCKET socket_t;
#define CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int socket_t;
#define CLOSESOCK close
#define INVALID_SOCKET -1
#define SOCKET_ERROR -1
#endif

/* ══════════════════════════════════════════════════════════════════════
   Internal: raw HTTP over TCP
   ══════════════════════════════════════════════════════════════════════ */

#define HTTP_BUF_SIZE (64 * 1024)

static socket_t tcp_connect(void) {
  struct sockaddr_in addr;
  socket_t sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (sock == INVALID_SOCKET)
    return INVALID_SOCKET;

  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(OLLAMA_PORT);
  addr.sin_addr.s_addr = inet_addr(OLLAMA_HOST);

  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
    CLOSESOCK(sock);
    return INVALID_SOCKET;
  }
  return sock;
}

static int http_request(const char *method, const char *path, const char *body,
                        char *response, int resp_size) {
  socket_t sock = tcp_connect();
  if (sock == INVALID_SOCKET)
    return -1;

  char request[HTTP_BUF_SIZE];
  int req_len;

  if (body && strlen(body) > 0) {
    req_len = snprintf(request, sizeof(request),
                       "%s %s HTTP/1.1\r\n"
                       "Host: %s:%d\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: %d\r\n"
                       "Connection: close\r\n"
                       "\r\n"
                       "%s",
                       method, path, OLLAMA_HOST, OLLAMA_PORT,
                       (int)strlen(body), body);
  } else {
    req_len = snprintf(request, sizeof(request),
                       "%s %s HTTP/1.1\r\n"
                       "Host: %s:%d\r\n"
                       "Connection: close\r\n"
                       "\r\n",
                       method, path, OLLAMA_HOST, OLLAMA_PORT);
  }

  if (send(sock, request, req_len, 0) == SOCKET_ERROR) {
    CLOSESOCK(sock);
    return -1;
  }

  int total = 0;
  int n;
  while (total < resp_size - 1) {
    n = recv(sock, response + total, resp_size - total - 1, 0);
    if (n <= 0)
      break;
    total += n;
  }
  response[total] = '\0';
  CLOSESOCK(sock);
  return total;
}

static const char *http_body(const char *response) {
  const char *body = strstr(response, "\r\n\r\n");
  if (body)
    return body + 4;
  return response;
}

/* ══════════════════════════════════════════════════════════════════════
   Public API
   ══════════════════════════════════════════════════════════════════════ */

int ollama_init(void) {
#ifdef _WIN32
  WSADATA wsa;
  return WSAStartup(MAKEWORD(2, 2), &wsa);
#else
  return 0;
#endif
}

void ollama_cleanup(void) {
#ifdef _WIN32
  WSACleanup();
#endif
}

int ollama_check_health(void) {
  char response[4096];
  int n = http_request("GET", "/", NULL, response, sizeof(response));
  if (n <= 0)
    return 0;
  return (strstr(response, "200 OK") != NULL ||
          strstr(response, "Ollama is running") != NULL);
}

int ollama_list_models(char models[][PACT_MAX_MODEL], int max_models) {
  char response[HTTP_BUF_SIZE];
  int n = http_request("GET", "/api/tags", NULL, response, sizeof(response));
  if (n <= 0)
    return 0;

  const char *body = http_body(response);
  int count = 0;

  const char *p = body;
  while (count < max_models) {
    p = strstr(p, "\"name\"");
    if (!p)
      break;
    p += 6;

    while (*p && *p != '"')
      p++;
    if (!*p)
      break;
    p++;

    int i = 0;
    while (*p && *p != '"' && i < PACT_MAX_MODEL - 1) {
      models[count][i++] = *p++;
    }
    models[count][i] = '\0';

    char *latest = strstr(models[count], ":latest");
    if (latest)
      *latest = '\0';

    count++;
    if (*p == '"')
      p++;
  }
  return count;
}

int ollama_chat(const char *model, const Message *messages, int msg_count,
                char *response_content, int resp_size) {
  char req_body[HTTP_BUF_SIZE];
  ollama_chat_request_json(model, messages, msg_count, req_body,
                           sizeof(req_body));

  printf("  [OLLAMA] Sending chat request to model '%s' (%d messages)...\n",
         model, msg_count);

  char response[HTTP_BUF_SIZE];
  int n =
      http_request("POST", "/api/chat", req_body, response, sizeof(response));
  if (n <= 0) {
    fprintf(stderr, "  [OLLAMA] Error: no response from Ollama\n");
    return 0;
  }

  const char *body = http_body(response);
  if (!ollama_chat_response_parse(body, response_content, resp_size)) {
    fprintf(stderr, "  [OLLAMA] Error: could not parse response\n");
    fprintf(stderr, "  [OLLAMA] Raw body (first 500 chars): %.500s\n", body);
    return 0;
  }

  return 1;
}

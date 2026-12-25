#define _GNU_SOURCE
#include "viewer.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t cancelled;
static void cancel(int signal_number) {
  (void)signal_number;
  cancelled = 1;
}
static void launch(int input, int output, const char *directory) {
  setsid();
  int null = open("/dev/null", O_WRONLY);
  if (null < 0 || dup2(input, 0) < 0 || dup2(output, 1) < 0 || dup2(null, 2) < 0 || chdir(directory))
    _exit(127);
  close(input);
  close(output);
  close(null);
  for (char **p = environ; *p;) {
    if (!strncmp(*p, "OPENSET_MODEL_", 14)) {
      char *key = strndup(*p, strcspn(*p, "="));
      if (!key || unsetenv(key)) _exit(127);
      free(key);
    } else
      p++;
  }
  execlp("codex", "codex", "--approve-for-me", "app-server", "--stdio", "--disable", "apps", "--disable",
         "shell_tool", "--disable", "hooks", "--disable", "multi_agent", "--disable", "multi_agent_v2",
         "--disable", "view_image", "-c", "web_search=\"disabled\"", "-c", "mcp_servers={}", "-c",
         "plugins={}", (char *)NULL);
  _exit(127);
}
static void send_event(FILE *out, const char *method, int id, Json params) {
  Json event = object();
  set(event, "method", method);
  put(event, "params", params);
  if (id) number(event, "id", id);
  fprintf(out, "%s\n", encode(event));
  fflush(out);
}

typedef struct {
  const char *directory, *prompt, *error, *stage;
  FILE *out;
  char *buffer, *answer;
  size_t buffered;
  bool done;
} Stream;

static void note(const char *label, const char *value) {
  if (!isatty(1) || !isatty(2) || eq(env_or("TERM", ""), "dumb")) return;
  clear_activity();
  fprintf(stderr, "%s ", paint(label, BLUE));
  highlight(stderr, value, false);
  fputc('\n', stderr);
}
static void stage(Stream *s, const char *label) {
  s->stage = label;
  s->buffered = 0;
  *s->buffer = 0;
  activity(label, 0);
}
static void message(Stream *s, Json event) {
  if (!event) return;
  const char *method = text(event, "method");
  Json params = get(event, "params"), result = get(event, "result"), item = get(params, "item");
  const char *type = text(item, "type");
  int id = json_object_get_int(get(event, "id"));
  if (*method && get(event, "id")) {
    Json reject = parse("{\"error\":{\"code\":-32601,\"message\":\"Unsupported request\"}}");
    put(reject, "id", get(event, "id"));
    fprintf(s->out, "%s\n", encode(reject));
    fflush(s->out);
  } else if (get(event, "error"))
    s->error = "Codex could not start the chat. Check your login and CLI version.";
  else if (id == 1) {
    send_event(s->out, "initialized", 0, object());
    Json options = parse("{\"ephemeral\":true,\"approvalPolicy\":\"on-request\",\"approvalsReviewer\":\"auto_"
                         "review\",\"sandbox\":\"workspace-write\"}");
    set(options, "cwd", s->directory);
    send_event(s->out, "thread/start", 2, options);
  } else if (id == 2) {
    if (!eq(text(result, "approvalsReviewer"), "auto_review")) {
      s->error = "Codex automatic approval review is unavailable.";
      return;
    }
    stage(s, "Sending question to Codex");
    Json turn = object(), input = array(), part = object();
    set(part, "type", "text");
    set(part, "text", s->prompt);
    add(input, part);
    put(turn, "input", input);
    set(turn, "threadId", text(get(result, "thread"), "id"));
    send_event(s->out, "turn/start", 3, turn);
  } else if (eq(method, "turn/started"))
    stage(s, "Codex is working");
  else if (eq(method, "turn/plan/updated")) {
    Json plan = get(params, "plan");
    for (size_t i = 0; i < count(plan); i++)
      if (eq(text(at(plan, i), "status"), "inProgress")) note("Plan", text(at(plan, i), "step"));
  } else if (eq(method, "item/started")) {
    if (eq(type, "agentMessage"))
      stage(s, eq(text(item, "phase"), "commentary") ? "Codex update" : "Codex is answering");
    else if (eq(type, "commandExecution") || eq(type, "mcpToolCall") || eq(type, "webSearch") ||
             eq(type, "fileChange"))
      note("Codex", type);
    else if (eq(type, "reasoning"))
      stage(s, "Codex is working");
  } else if (eq(method, "item/agentMessage/delta")) {
    const char *delta = text(params, "delta");
    size_t d = strlen(delta);
    if (d > MARKDOWN_LIMIT - s->buffered) {
      s->error = "Codex reply exceeds the 128 KiB limit";
      return;
    }
    memcpy(s->buffer + s->buffered, delta, d + 1);
    s->buffered += d;
  } else if (eq(method, "item/completed") && eq(type, "agentMessage")) {
    const char *value = text(item, "text");
    if (!*value) value = s->buffer;
    if (eq(text(item, "phase"), "commentary")) {
      note("Codex", value);
      stage(s, "Codex is working");
    } else {
      value = trim(value);
      if (strlen(value) > MARKDOWN_LIMIT) {
        s->error = "Codex reply exceeds the 128 KiB limit";
        return;
      }
      strcpy(s->answer, value);
    }
  } else if (eq(method, "error") && yes(params, "willRetry"))
    note("Codex", "Connection interrupted. Retrying.");
  else if (eq(method, "turn/completed")) {
    if (!eq(text(get(params, "turn"), "status"), "completed"))
      s->error = "Codex request failed. Check 'codex login status' and your connection.";
    else if (!*s->answer)
      s->error = "Codex returned an empty answer.";
    else
      s->done = true;
  }
}
static void stream(Stream *s, int fd, int timeout_seconds) {
  stage(s, "Starting Codex");
  send_event(s->out, "initialize", 1, parse("{\"clientInfo\":{\"name\":\"openset\",\"version\":\"1.0.0\"}}"));
  double deadline = seconds() + timeout_seconds;
  size_t cap = 8 * 1024 * 1024, n = 0;
  char *buf = alloc_bytes(cap + 1);
  while (!s->done && !s->error && !cancelled) {
    if (seconds() >= deadline) {
      s->error = format("Codex timed out after %d second%s. Increase --codex-timeout SECONDS to allow more time.",
                        timeout_seconds, timeout_seconds == 1 ? "" : "s");
      break;
    }
    if (n == cap) {
      s->error = "Codex event too large";
      break;
    }
    struct pollfd p = {fd, POLLIN | POLLHUP, 0};
    int ready = poll(&p, 1, 120);
    if (ready < 0 && errno == EINTR) continue;
    void *mark = turn_mark();
    activity(s->stage, s->buffered);
    release_since(mark);
    if (!ready) continue;
    ssize_t r = read(fd, buf + n, cap - n);
    if (r <= 0) {
      s->error = "Codex disconnected. Check 'codex login status' and your CLI version.";
      break;
    }
    n += r;
    char *start = buf, *end;
    while (!s->done && !s->error && (end = memchr(start, '\n', buf + n - start))) {
      *end = 0;
      message(s, parse(start));
      release_since(mark);
      start = end + 1;
    }
    n -= start - buf;
    memmove(buf, start, n);
  }
}
const char *codex_answer(const char *prompt, int timeout_seconds, const char **error) {
  char directory[] = "/tmp/openset-chat-XXXXXX";
  int input[2], output[2];
  *error = "Could not start Codex";
  if (!mkdtemp(directory)) return NULL;
  if (pipe(input)) {
    rmdir(directory);
    return NULL;
  }
  if (pipe(output)) {
    close(input[0]);
    close(input[1]);
    rmdir(directory);
    return NULL;
  }
  pid_t pid = fork();
  if (pid == 0) {
    close(input[1]);
    close(output[0]);
    launch(input[0], output[1], directory);
  }
  close(input[0]);
  close(output[1]);
  FILE *out = fdopen(input[1], "w");
  cancelled = 0;
  struct sigaction sa = {.sa_handler = cancel}, previous;
  sigaction(SIGINT, &sa, &previous);
  Stream state = {.out = out,
                  .directory = directory,
                  .prompt = prompt,
                  .answer = alloc_bytes(MARKDOWN_LIMIT + 1),
                  .buffer = alloc_bytes(MARKDOWN_LIMIT + 1)};
  if (pid > 0 && out) stream(&state, output[0], timeout_seconds);
  if (out)
    fclose(out);
  else
    close(input[1]);
  close(output[0]);
  if (pid > 0) {
    int status, exited = 0;
    for (int i = 0; i < 50 && !cancelled; i++) {
      if (waitpid(pid, &status, WNOHANG) == pid) {
        exited = 1;
        break;
      }
      usleep(10000);
    }
    if (!exited) {
      kill(-pid, SIGKILL);
      kill(pid, SIGKILL);
      waitpid(pid, NULL, 0);
    } else if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
      state.error = "Codex CLI is missing. Install it and run 'codex login', or use --provider server.";
  }
  sigaction(SIGINT, &previous, NULL);
  rmdir(directory);
  if (cancelled)
    *error = "Codex request cancelled";
  else if (state.error)
    *error = state.error;
  else if (state.done) {
    *error = NULL;
    return state.answer;
  }
  return NULL;
}

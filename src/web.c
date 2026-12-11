#define _POSIX_C_SOURCE 200809L
#define FIO_HTTP
#define FIO_FIOBJ
#include "fio-stl.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { SOURCE_LIMIT = 32768, REQUEST_LIMIT = SOURCE_LIMIT * 6 + 1024,
       OUTPUT_LIMIT = 1048576, IMAGE_LIMIT = 8 * 1048576, RUN_TIMEOUT_MS = 5000 };
static fio_io_async_s request_queue;

typedef struct { int ok; char *text; size_t len; unsigned char *image; size_t image_len; long ms; } RunResult;

static long now_ms(void) {
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}
static void write_all(int fd, const char *data, size_t len) {
  while (len) { ssize_t n = write(fd, data, len); if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return; data += n; len -= (size_t)n; }
}
static char *read_file(const char *path, size_t limit, size_t *len) {
  FILE *f = fopen(path, "rb"); if (!f) return NULL;
  if (fseek(f, 0, SEEK_END)) { fclose(f); return NULL; }
  long size = ftell(f); if (size < 0 || (size_t)size > limit) { fclose(f); return NULL; }
  rewind(f); char *data = malloc((size_t)size + 1); if (!data) { fclose(f); return NULL; }
  if (fread(data, 1, (size_t)size, f) != (size_t)size) { free(data); fclose(f); return NULL; }
  fclose(f); data[size] = 0; *len = (size_t)size; return data;
}
static RunResult run_engine(const char *source, size_t source_len, bool image, bool prove, bool typst) {
  RunResult result = {0}; long start = now_ms();
  char source_path[] = "/tmp/settyp-web-source-XXXXXX";
  char image_path[] = "/tmp/settyp-web-image-XXXXXX";
  int source_fd = mkstemp(source_path);
  if (source_fd < 0) { result.text = strdup("Cannot create temporary source file"); return result; }
  write_all(source_fd, source, source_len); close(source_fd);
  if (image || typst) { int fd = mkstemp(image_path); if (fd < 0) {
      unlink(source_path); result.text = strdup("Cannot create temporary output file"); return result; } close(fd); }
  int pipefd[2]; if (pipe(pipefd)) { unlink(source_path); if (image || typst) unlink(image_path);
    result.text = strdup("Cannot create process pipe"); return result; }
  pid_t pid = fork();
  if (pid == 0) {
    close(pipefd[0]); dup2(pipefd[1], STDOUT_FILENO); dup2(pipefd[1], STDERR_FILENO); close(pipefd[1]);
    struct rlimit cpu = {.rlim_cur = 4, .rlim_max = 4}; setrlimit(RLIMIT_CPU, &cpu);
    struct rlimit memory = {.rlim_cur = 384 * 1048576, .rlim_max = 384 * 1048576}; setrlimit(RLIMIT_AS, &memory);
    if (image) execl("./settyp", "settyp", "--png", source_path, image_path, (char *)NULL);
    else if (typst) execl("./settyp", "settyp", "--export-typst", source_path, image_path, (char *)NULL);
    else if (prove) execl("./settyp", "settyp", "--prove", source_path, (char *)NULL);
    else execl("./settyp", "settyp", source_path, (char *)NULL);
    _exit(127);
  }
  close(pipefd[1]);
  if (pid < 0) { close(pipefd[0]); unlink(source_path); if (image || typst) unlink(image_path);
    result.text = strdup("Cannot start openset"); return result; }
  fcntl(pipefd[0], F_SETFL, fcntl(pipefd[0], F_GETFL) | O_NONBLOCK);
  char *buffer = malloc(OUTPUT_LIMIT + 1); if (!buffer) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); exit(1); }
  size_t used = 0; bool done = false, eof = false, timed_out = false, too_large = false; int status = 0;
  while (!done || !eof) {
    struct pollfd pfd = {.fd = pipefd[0], .events = POLLIN | POLLHUP};
    poll(&pfd, 1, 50);
    for (;;) { ssize_t n = read(pipefd[0], buffer + used, OUTPUT_LIMIT - used);
      if (n > 0) { used += (size_t)n; if (used == OUTPUT_LIMIT) { too_large = true; kill(pid, SIGKILL); break; } }
      else if (n == 0) { eof = true; break; }
      else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      else if (errno != EINTR) { eof = true; break; }
    }
    if (!done && waitpid(pid, &status, WNOHANG) == pid) done = true;
    if (!done && now_ms() - start > RUN_TIMEOUT_MS) { timed_out = true; kill(pid, SIGKILL); waitpid(pid, &status, 0); done = true; }
    if (too_large && !done) { waitpid(pid, &status, 0); done = true; }
  }
  close(pipefd[0]); unlink(source_path); buffer[used] = 0;
  result.ms = now_ms() - start;
  if (timed_out) { free(buffer); buffer = strdup("Run exceeded the 5 second limit"); used = strlen(buffer); }
  else if (too_large) { free(buffer); buffer = strdup("Output exceeded the 1 MB limit"); used = strlen(buffer); }
  result.ok = !timed_out && !too_large && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  if (image && result.ok) {
    result.image = (unsigned char *)read_file(image_path, IMAGE_LIMIT, &result.image_len);
    if (!result.image) { result.ok = 0; free(buffer); buffer = strdup("PNG could not be read or exceeded 8 MB"); used = strlen(buffer); }
  }
  if (typst && result.ok) {
    size_t exported_len = 0; char *exported = read_file(image_path, OUTPUT_LIMIT, &exported_len);
    if (!exported) { result.ok = 0; free(buffer); buffer = strdup("Typst export could not be read or exceeded 1 MB"); used = strlen(buffer); }
    else { free(buffer); buffer = exported; used = exported_len; }
  }
  if (image || typst) unlink(image_path);
  result.text = buffer; result.len = used;
  return result;
}
static void result_free(RunResult *r) { free(r->text); free(r->image); }
static int path_is(fio_http_s *h, const char *path) {
  fio_str_info_s p = fio_http_path(h); size_t n = strlen(path);
  return p.len == n && !memcmp(p.buf, path, n);
}
static int origin_allowed(fio_http_s *h) {
  fio_str_info_s origin = fio_http_request_header(h, FIO_STR_INFO1("origin"), 0);
  if (!origin.len) return 1; /* CLI clients need not send Origin. */
  static const char allowed[] = "https://openset.piprocess.org";
  if (origin.len == sizeof(allowed) - 1 && !memcmp(origin.buf, allowed, sizeof(allowed) - 1))
    return 1;
  fio_str_info_s host = fio_http_request_header(h, FIO_STR_INFO1("host"), 0);
  for (size_t i = 0; i < 2; ++i) {
    const char *scheme = i ? "https://" : "http://";
    size_t scheme_len = i ? 8 : 7;
    if (host.len && origin.len == host.len + scheme_len &&
        !memcmp(origin.buf, scheme, scheme_len) &&
        !memcmp(origin.buf + scheme_len, host.buf, host.len)) return 1;
  }
  return 0;
}
static void content_type(fio_http_s *h, const char *type) {
  fio_http_response_header_set(h, FIO_STR_INFO1("content-type"), FIO_STR_INFO1((char *)type));
  fio_http_response_header_set(h, FIO_STR_INFO1("cache-control"), FIO_STR_INFO1("no-store"));
}
static void send_text(fio_http_s *h, int status, const char *type, char *data, size_t len) {
  fio_http_status_set(h, (size_t)status); content_type(h, type);
  fio_http_write(h, .buf = data, .len = len, .dealloc = free, .finish = 1);
}
static char *json_result(int ok, const char *output, size_t output_len, long ms, size_t *len) {
  FIOBJ obj = fiobj_hash_new();
  fiobj_hash_set2(obj, "ok", 2, ok ? fiobj_true() : fiobj_false());
  fiobj_hash_set2(obj, "output", 6, fiobj_str_new_cstr(output ? output : "", output ? output_len : 0));
  fiobj_hash_set2(obj, "ms", 2, fiobj_num_new(ms));
  FIOBJ json = fiobj2json(FIOBJ_INVALID, obj, 0);
  fio_str_info_s info = fiobj_str_info(json);
  char *data = malloc(info.len + 1); if (!data) exit(1);
  memcpy(data, info.buf, info.len); data[info.len] = 0; *len = info.len;
  fiobj_free(json); fiobj_free(obj); return data;
}
static char *source_from_json(const char *data, size_t len, size_t *source_len, bool *prove) {
  if (!data || !len || len > REQUEST_LIMIT) return NULL;
  FIOBJ obj = fiobj_json_parse2((char *)data, len, NULL);
  if (FIOBJ_IS_INVALID(obj) || !FIOBJ_TYPE_IS(obj, FIOBJ_T_HASH)) { fiobj_free(obj); return NULL; }
  FIOBJ field = fiobj_hash_get2(obj, "source", 6);
  if (!FIOBJ_TYPE_IS(field, FIOBJ_T_STRING)) { fiobj_free(obj); return NULL; }
  if (prove) {
    FIOBJ mode = fiobj_hash_get2(obj, "mode", 4);
    fio_str_info_s value = FIOBJ_TYPE_IS(mode, FIOBJ_T_STRING) ? fiobj_str_info(mode) : (fio_str_info_s){0};
    *prove = value.len == 5 && !memcmp(value.buf, "prove", 5);
  }
  fio_str_info_s value = fiobj_str_info(field);
  if (!value.len || value.len > SOURCE_LIMIT || memchr(value.buf, 0, value.len)) { fiobj_free(obj); return NULL; }
  char *source = malloc(value.len + 1); if (!source) exit(1);
  memcpy(source, value.buf, value.len); source[value.len] = 0; *source_len = value.len;
  fiobj_free(obj); return source;
}
static void send_error(fio_http_s *h, int status, const char *message) {
  size_t len; char *json = json_result(0, message, strlen(message), 0, &len);
  send_text(h, status, "application/json; charset=utf-8", json, len);
}
static void publish_activity(void) {
  static char message[] = "{\"type\":\"activity\",\"message\":\"A run finished\"}";
  fio_pubsub_publish(.channel = FIO_BUF_INFO1("runs"), .message = FIO_BUF_INFO2(message, sizeof(message) - 1));
}
static void on_http(fio_http_s *h) {
  if (fio_http_method_is_get(h) && path_is(h, "/api/health")) {
    char *body = strdup("{\"ok\":true,\"engine\":\"openset\",\"server\":\"facil.io\"}");
    send_text(h, 200, "application/json; charset=utf-8", body, strlen(body)); return;
  }
  if (fio_http_method_is_get(h) && path_is(h, "/api/examples")) {
    size_t len = 0; char *body = read_file("examples/catalog.json", SOURCE_LIMIT, &len);
    if (!body) { send_error(h, 500, "Example catalog unavailable"); return; }
    send_text(h, 200, "application/json; charset=utf-8", body, len); return;
  }
  static const struct { const char *path; const char *file; } examples[] = {
    {"/api/examples/sets", "examples/sets.typ"},
    {"/api/examples/proofs", "examples/proofs.typ"},
    {"/api/examples/deduction", "examples/deduction.typ"},
    {"/api/examples/lists", "examples/lists.typ"},
    {"/api/examples/algebra", "examples/algebra.typ"},
    {"/api/examples/logic", "examples/logic.typ"},
    {"/api/examples/joins", "examples/joins.typ"},
    {"/api/examples/relational", "examples/relational.typ"},
  };
  for (size_t i = 0; fio_http_method_is_get(h) && i < sizeof(examples) / sizeof(examples[0]); ++i) {
    if (!path_is(h, examples[i].path)) continue;
    const char *file = examples[i].file;
    size_t len = 0; char *body = read_file(file, SOURCE_LIMIT, &len);
    if (!body) { send_error(h, 500, "Example unavailable"); return; }
    send_text(h, 200, "text/plain; charset=utf-8", body, len); return;
  }
  if (fio_http_method_is_post(h) && (path_is(h, "/api/eval") || path_is(h, "/api/render") || path_is(h, "/api/prove") || path_is(h, "/api/export-typst"))) {
    if (!origin_allowed(h)) { send_error(h, 403, "Origin is not allowed"); return; }
    bool image = path_is(h, "/api/render"), prove = path_is(h, "/api/prove"), typst = path_is(h, "/api/export-typst");
    size_t body_len = fio_http_body_length(h);
    if (body_len > REQUEST_LIMIT) { send_error(h, 413, "Source is too large"); return; }
    fio_http_body_seek(h, 0); fio_str_info_s body = fio_http_body_read(h, body_len);
    size_t source_len = 0; char *source = source_from_json(body.buf, body.len, &source_len, NULL);
    if (!source) { send_error(h, 400, "Expected JSON object with a nonempty source string"); return; }
    RunResult result = run_engine(source, source_len, image, prove, typst); free(source);
    if (image && result.ok) {
      fio_http_status_set(h, 200); content_type(h, "image/png");
      fio_http_write(h, .buf = result.image, .len = result.image_len, .dealloc = free, .finish = 1);
      result.image = NULL;
    } else if (typst && result.ok) {
      char *body = result.text; result.text = NULL;
      send_text(h, 200, "text/plain; charset=utf-8", body, result.len);
    } else {
      size_t len = 0; char *json = json_result(result.ok, result.text, result.len, result.ms, &len);
      send_text(h, result.ok ? 200 : 422, "application/json; charset=utf-8", json, len);
    }
    publish_activity(); result_free(&result); return;
  }
  send_error(h, 404, "Not found");
}
static int ws_auth(fio_http_s *h) { return path_is(h, "/ws") && origin_allowed(h) ? 0 : 1; }
static void ws_open(fio_http_s *h) {
  fio_http_subscribe(h, .channel = FIO_BUF_INFO1("runs"));
  static char ready[] = "{\"type\":\"ready\"}";
  fio_http_websocket_write(h, ready, sizeof(ready) - 1, 1);
}
static void ws_message(fio_http_s *h, fio_buf_info_s message, uint8_t is_text) {
  size_t source_len = 0; bool prove = false;
  char *source = is_text ? source_from_json(message.buf, message.len, &source_len, &prove) : NULL;
  if (!source) {
    const char *message = "Expected JSON object with source";
    size_t len; char *json = json_result(0, message, strlen(message), 0, &len);
    fio_http_websocket_write(h, json, len, 1); free(json); return;
  }
  static char running[] = "{\"type\":\"running\"}";
  fio_http_websocket_write(h, running, sizeof(running) - 1, 1);
  RunResult result = run_engine(source, source_len, false, prove, false); free(source);
  size_t len; char *json = json_result(result.ok, result.text, result.len, result.ms, &len);
  fio_http_websocket_write(h, json, len, 1); free(json);
  publish_activity(); result_free(&result);
}
int main(int argc, char **argv) {
  if (argc > 2) { fprintf(stderr, "usage: %s [host:port]\n", argv[0]); return 2; }
  const char *address = argc == 2 ? argv[1] : "127.0.0.1:7980";
  fio_io_async_attach(&request_queue, 2);
  fio_http_listener_s *listener = fio_http_listen(address,
      .on_http = on_http,
      .on_authenticate_websocket = ws_auth,
      .on_open = ws_open,
      .on_message = ws_message,
      .public_folder = FIO_STR_INFO1("web"),
      .max_body_size = REQUEST_LIMIT,
      .ws_max_msg_size = REQUEST_LIMIT,
      .queue = &request_queue,
      .log = 0);
  if (!listener) { fprintf(stderr, "Cannot listen on %s\n", address); return 1; }
  fprintf(stderr, "openset web UI: http://%s\n", address);
  fio_io_start(0);
  return 0;
}

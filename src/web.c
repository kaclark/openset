#define _POSIX_C_SOURCE 200809L
#define FIO_EXTERN_COMPLETE
#include "web.h"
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
#include "sqlite_abi.h"

enum { OUTPUT_LIMIT = 1048576, IMAGE_LIMIT = 8 * 1048576, RUN_TIMEOUT_MS = 5000 };
static fio_io_async_s request_queue;

static long now_ms(void) {
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}
static void write_all(int fd, const char *data, size_t len) {
  while (len) { ssize_t n = write(fd, data, len); if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return; data += n; len -= (size_t)n; }
}
char *read_file(const char *path, size_t limit, size_t *len) {
  FILE *f = fopen(path, "rb"); if (!f) return NULL;
  if (fseek(f, 0, SEEK_END)) { fclose(f); return NULL; }
  long size = ftell(f); if (size < 0 || (size_t)size > limit) { fclose(f); return NULL; }
  rewind(f); char *data = malloc((size_t)size + 1); if (!data) { fclose(f); return NULL; }
  if (fread(data, 1, (size_t)size, f) != (size_t)size) { free(data); fclose(f); return NULL; }
  fclose(f); data[size] = 0; *len = (size_t)size; return data;
}
RunResult run_engine(const char *source, size_t source_len, RunMode mode) {
  bool image = mode == RUN_RENDER, typst = mode == RUN_EXPORT, model = mode == RUN_MODEL;
  bool harness = mode == RUN_HARNESS;
  const size_t limit = harness ? IMAGE_LIMIT : OUTPUT_LIMIT;
  const long timeout = harness ? 28000 : model ? 22000 : RUN_TIMEOUT_MS;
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
    if (setpgid(0, 0)) _exit(127);
    close(pipefd[0]); dup2(pipefd[1], STDOUT_FILENO); dup2(pipefd[1], STDERR_FILENO); close(pipefd[1]);
    struct rlimit cpu = {.rlim_cur = 4, .rlim_max = 4}; setrlimit(RLIMIT_CPU, &cpu);
    struct rlimit memory = {.rlim_cur = 384 * 1048576, .rlim_max = 384 * 1048576}; setrlimit(RLIMIT_AS, &memory);
    if (harness) execl("./openset-harness", "openset-harness", source_path, (char *)NULL);
    else if (model) execl("./openset-harness", "openset-harness", source_path, "--model", (char *)NULL);
    else if (image) execl("./settyp", "settyp", "--png", source_path, image_path, (char *)NULL);
    else if (typst) execl("./settyp", "settyp", "--export-typst", source_path, image_path, (char *)NULL);
    else if (mode == RUN_PROVE) execl("./settyp", "settyp", "--prove", source_path, (char *)NULL);
    else execl("./settyp", "settyp", source_path, (char *)NULL);
    _exit(127);
  }
  close(pipefd[1]);
  if (pid < 0) { close(pipefd[0]); unlink(source_path); if (image || typst) unlink(image_path);
    result.text = strdup("Cannot start openset"); return result; }
  setpgid(pid, pid);
  fcntl(pipefd[0], F_SETFL, fcntl(pipefd[0], F_GETFL) | O_NONBLOCK);
  char *buffer = malloc(limit + 1); if (!buffer) { kill(-pid, SIGKILL); waitpid(pid, NULL, 0); exit(1); }
  size_t used = 0; bool done = false, eof = false, timed_out = false, too_large = false; int status = 0;
  while (!done || !eof) {
    struct pollfd pfd = {.fd = pipefd[0], .events = POLLIN | POLLHUP};
    poll(&pfd, 1, 50);
    for (;;) { ssize_t n = read(pipefd[0], buffer + used, limit - used);
      if (n > 0) { used += (size_t)n; if (used == limit) { too_large = true; kill(-pid, SIGKILL); break; } }
      else if (n == 0) { eof = true; break; }
      else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      else if (errno != EINTR) { eof = true; break; }
    }
    if (!done && waitpid(pid, &status, WNOHANG) == pid) done = true;
    if (now_ms() - start > timeout && (!done || !eof)) {
      timed_out = true;
      kill(-pid, SIGKILL);
      if (!done) waitpid(pid, &status, 0);
      break;
    }
    if (too_large && !done) { waitpid(pid, &status, 0); done = true; }
  }
  close(pipefd[0]); unlink(source_path); buffer[used] = 0;
  result.ms = now_ms() - start;
  if (timed_out) { free(buffer); buffer = strdup(harness ? "Harness timed out" : model ? "Model exceeded the 22 second limit" : "Run exceeded the 5 second limit"); used = strlen(buffer); }
  else if (too_large) { free(buffer); buffer = strdup(harness ? "Output exceeded 8 MB" : "Output exceeded the 1 MB limit"); used = strlen(buffer); }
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
void result_free(RunResult *r) { free(r->text); free(r->image); }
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
FIOBJ result_object(int ok, const char *output, size_t output_len, long ms) {
  FIOBJ obj = fiobj_hash_new();
  fiobj_hash_set2(obj, "ok", 2, ok ? fiobj_true() : fiobj_false());
  FIOBJ text = fiobj_str_new_cstr(output ? output : "", output ? output_len : 0);
  /* A lexer diagnostic can quote only the first byte of a Unicode operator.
     Replace broken bytes before facil.io encodes them as non-JSON hex escapes. */
  fio_str_info_s bytes = fiobj_str_info(text);
  if (!fio_string_utf8_valid(bytes)) {
    for (size_t i = 0; i < bytes.len;) {
      size_t width = fio_utf8_char_len_bounded(bytes.buf + i, bytes.len - i);
      if (width) i += width;
      else bytes.buf[i++] = '?';
    }
  }
  fiobj_hash_set2(obj, "output", 6, text);
  fiobj_hash_set2(obj, "ms", 2, fiobj_num_new(ms));
  return obj;
}
static char *json_result(int ok, const char *output, size_t output_len, long ms, size_t *len) {
  FIOBJ obj = result_object(ok, output, output_len, ms);
  FIOBJ json = fiobj2json(FIOBJ_INVALID, obj, 0);
  fio_str_info_s info = fiobj_str_info(json);
  char *data = malloc(info.len + 1); if (!data) exit(1);
  memcpy(data, info.buf, info.len); data[info.len] = 0; *len = info.len;
  fiobj_free(json); fiobj_free(obj); return data;
}
fio_str_info_s source_field(FIOBJ obj) {
  FIOBJ field = fiobj_hash_get2(obj, "source", 6);
  if (!FIOBJ_TYPE_IS(field, FIOBJ_T_STRING)) return (fio_str_info_s){0};
  fio_str_info_s value = fiobj_str_info(field);
  if (!value.len || value.len > SOURCE_LIMIT || memchr(value.buf, 0, value.len)) return (fio_str_info_s){0};
  return value;
}
static char *source_from_json(const char *data, size_t len, size_t *source_len, bool *prove) {
  if (!data || !len || len > REQUEST_LIMIT) return NULL;
  FIOBJ obj = fiobj_json_parse2((char *)data, len, NULL);
  if (FIOBJ_IS_INVALID(obj) || !FIOBJ_TYPE_IS(obj, FIOBJ_T_HASH)) { fiobj_free(obj); return NULL; }
  fio_str_info_s value = source_field(obj);
  if (!value.len) { fiobj_free(obj); return NULL; }
  if (prove) {
    FIOBJ mode = fiobj_hash_get2(obj, "mode", 4);
    fio_str_info_s name = FIOBJ_TYPE_IS(mode, FIOBJ_T_STRING) ? fiobj_str_info(mode) : (fio_str_info_s){0};
    *prove = name.len == 5 && !memcmp(name.buf, "prove", 5);
  }
  char *source = malloc(value.len + 1); if (!source) exit(1);
  memcpy(source, value.buf, value.len); source[value.len] = 0; *source_len = value.len;
  fiobj_free(obj); return source;
}
static void send_error(fio_http_s *h, int status, const char *message) {
  size_t len; char *json = json_result(0, message, strlen(message), 0, &len);
  send_text(h, status, "application/json; charset=utf-8", json, len);
}
static sqlite3 *library_open(void) {
  const char *path = getenv("OPENSET_MML_DB");
  if (!path || !*path) path = "third_party/mizar/mml.sqlite";
  sqlite3 *db = NULL;
  if (sqlite3_open_v2(path, &db, SQ_OPEN_READONLY, NULL) != SQ_OK) {
    if (db) sqlite3_close(db);
    return NULL;
  }
  return db;
}
void obj_string(FIOBJ obj, const char *key, const char *value) {
  fiobj_hash_set2(obj, key, strlen(key), fiobj_str_new_cstr(value ? value : "", value ? strlen(value) : 0));
}
void obj_number(FIOBJ obj, const char *key, long long value) {
  fiobj_hash_set2(obj, key, strlen(key), fiobj_num_new(value));
}
void send_object(fio_http_s *h, int status, FIOBJ obj) {
  FIOBJ json = fiobj2json(FIOBJ_INVALID, obj, 0);
  fio_str_info_s info = fiobj_str_info(json);
  char *body = malloc(info.len + 1); if (!body) exit(1);
  memcpy(body, info.buf, info.len); body[info.len] = 0;
  fiobj_free(json); fiobj_free(obj);
  send_text(h, status, "application/json; charset=utf-8", body, info.len);
}
static const char *column(sqlite3_stmt *stmt, int index) {
  const unsigned char *value = sqlite3_column_text(stmt, index);
  return value ? (const char *)value : "";
}
static bool valid_mizar_id(const char *id) {
  if (*id < 'A' || *id > 'Z') return false;
  while ((*id >= 'A' && *id <= 'Z') || (*id >= '0' && *id <= '9') || *id == '_') id++;
  if (*id++ != ':' || *id < '1' || *id > '9') return false;
  while (*id >= '0' && *id <= '9') id++;
  return *id == 0;
}
static bool valid_article(const char *name) {
  if (*name < 'A' || *name > 'Z') return false;
  while ((*name >= 'A' && *name <= 'Z') || (*name >= '0' && *name <= '9') || *name == '_') name++;
  return *name == 0;
}
static FIOBJ theorem_object(sqlite3_stmt *stmt) {
  FIOBJ obj = fiobj_hash_new();
  obj_string(obj, "id", column(stmt, 0));
  obj_string(obj, "article", column(stmt, 1));
  obj_string(obj, "statement", column(stmt, 2));
  obj_number(obj, "line", sqlite3_column_int64(stmt, 3));
  obj_string(obj, "title", column(stmt, 4));
  obj_string(obj, "status", "mizar-source");
  return obj;
}
static void library_stats(fio_http_s *h, sqlite3 *db) {
  sqlite3_stmt *stmt = NULL;
  if (sqlite3_prepare_v2(db, "SELECT key,value FROM meta", -1, &stmt, NULL) != SQ_OK) {
    send_error(h, 500, "Mizar index query failed"); return;
  }
  FIOBJ obj = fiobj_hash_new();
  while (sqlite3_step(stmt) == SQ_ROW) obj_string(obj, column(stmt, 0), column(stmt, 1));
  sqlite3_finalize(stmt);
  send_object(h, 200, obj);
}
static void library_detail(fio_http_s *h, sqlite3 *db, const char *id) {
  if (!valid_mizar_id(id)) { send_error(h, 400, "Expected ARTICLE:number"); return; }
  sqlite3_stmt *stmt = NULL;
  const char *sql = "SELECT t.id,t.article,t.statement,t.line,a.title FROM theorems t JOIN articles a ON a.name=t.article WHERE t.id=?";
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQ_OK) { send_error(h, 500, "Mizar index query failed"); return; }
  sqlite3_bind_text(stmt, 1, id, -1, NULL);
  if (sqlite3_step(stmt) != SQ_ROW) { sqlite3_finalize(stmt); send_error(h, 404, "Mizar theorem not found"); return; }
  FIOBJ obj = theorem_object(stmt);
  char url[256]; const char *article = column(stmt, 1);
  size_t n = strlen(article); if (n > 100) n = 100;
  char lower[101]; memcpy(lower, article, n); lower[n] = 0;
  for (size_t i = 0; i < n; ++i) if (lower[i] >= 'A' && lower[i] <= 'Z') lower[i] += 'a' - 'A';
  /* Source and HTML links preserve the pinned Mizar release. */
  snprintf(url, sizeof(url), "https://mizar.uwb.edu.pl/version/8.1.15_5.106.1517/html/%s.html#T%s", lower, strchr(id, ':') + 1);
  obj_string(obj, "proof_url", url);
  snprintf(url, sizeof(url), "https://mizar.uwb.edu.pl/version/8.1.15_5.106.1517/mml/%s.miz", lower);
  obj_string(obj, "source_url", url);
  sqlite3_finalize(stmt);
  send_object(h, 200, obj);
}
static FIOBJ library_matches(sqlite3 *db, fio_str_info_s query) {
  if (!query.len || query.len > 120 || memchr(query.buf, 0, query.len)) return FIOBJ_INVALID;
  char term[121]; memcpy(term, query.buf, query.len); term[query.len] = 0;
  bool exact = valid_mizar_id(term);
  char pattern[250]; size_t used = 0; if (!exact) pattern[used++] = '%';
  for (size_t i = 0; i < query.len; ++i) {
    if (!exact && (query.buf[i] == '%' || query.buf[i] == '_' || query.buf[i] == '\\')) pattern[used++] = '\\';
    pattern[used++] = query.buf[i];
  }
  if (!exact) pattern[used++] = '%'; pattern[used] = 0;
  /* Match titles with punctuation between names, e.g. Ford/Fulkerson. */
  char title_pattern[250];
  memcpy(title_pattern, pattern, used + 1);
  for (size_t i = 0; i < used; ++i)
    if (title_pattern[i] == '-' || title_pattern[i] == '/') title_pattern[i] = ' ';
  sqlite3_stmt *stmt = NULL;
  const char *sql = exact ?
    "SELECT t.id,t.article,t.statement,t.line,a.title FROM theorems t JOIN articles a ON a.name=t.article WHERE t.id=?" :
    "SELECT t.id,t.article,t.statement,t.line,a.title FROM theorems t JOIN articles a ON a.name=t.article WHERE t.id LIKE ? ESCAPE '\\' OR replace(replace(a.title,'/',' '),'-',' ') LIKE ? ESCAPE '\\' OR t.statement LIKE ? ESCAPE '\\' LIMIT 30";
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQ_OK) return FIOBJ_INVALID;
  for (int i = 1; i <= (exact ? 1 : 3); ++i) sqlite3_bind_text(stmt, i, i == 2 ? title_pattern : pattern, -1, NULL);
  FIOBJ results = fiobj_array_new();
  while (sqlite3_step(stmt) == SQ_ROW) fiobj_array_push(results, theorem_object(stmt));
  sqlite3_finalize(stmt);
  return results;
}
FIOBJ search_mizar(fio_str_info_s query) {
  sqlite3 *db = library_open();
  if (!db) return FIOBJ_INVALID;
  FIOBJ results = library_matches(db, query);
  sqlite3_close(db);
  return results;
}
static void library_search(fio_http_s *h, sqlite3 *db) {
  size_t len = fio_http_body_length(h);
  if (len > 2048) { send_error(h, 413, "Search is too large"); return; }
  fio_http_body_seek(h, 0); fio_str_info_s body = fio_http_body_read(h, len);
  FIOBJ parsed = fiobj_json_parse2(body.buf, body.len, NULL);
  FIOBJ field = FIOBJ_TYPE_IS(parsed, FIOBJ_T_HASH) ? fiobj_hash_get2(parsed, "query", 5) : FIOBJ_INVALID;
  if (!FIOBJ_TYPE_IS(field, FIOBJ_T_STRING)) { fiobj_free(parsed); send_error(h, 400, "Expected JSON query string"); return; }
  fio_str_info_s query = fiobj_str_info(field);
  if (!query.len || query.len > 120 || memchr(query.buf, 0, query.len)) { fiobj_free(parsed); send_error(h, 400, "Search must contain 1 to 120 characters"); return; }
  FIOBJ results = library_matches(db, query);
  fiobj_free(parsed);
  if (!results) { send_error(h, 500, "Mizar search failed"); return; }
  send_object(h, 200, results);
}
static void library_browse(fio_http_s *h, sqlite3 *db) {
  size_t len = fio_http_body_length(h);
  if (!len || len > 512) { send_error(h, 400, "Expected a small JSON browse request"); return; }
  fio_http_body_seek(h, 0); fio_str_info_s body = fio_http_body_read(h, len);
  FIOBJ parsed = fiobj_json_parse2(body.buf, body.len, NULL);
  if (!FIOBJ_TYPE_IS(parsed, FIOBJ_T_HASH)) { fiobj_free(parsed); send_error(h, 400, "Expected a JSON object"); return; }
  FIOBJ page_field = fiobj_hash_get2(parsed, "page", 4);
  FIOBJ article_field = fiobj_hash_get2(parsed, "article", 7);
  if (!FIOBJ_TYPE_IS(page_field, FIOBJ_T_STRING)) { fiobj_free(parsed); send_error(h, 400, "Expected page as a string"); return; }
  fio_str_info_s page_value = fiobj_str_info(page_field);
  if (!page_value.len || page_value.len > 5) { fiobj_free(parsed); send_error(h, 400, "Invalid page"); return; }
  int64_t page = 0;
  for (size_t i = 0; i < page_value.len; ++i) {
    if (page_value.buf[i] < '0' || page_value.buf[i] > '9') { fiobj_free(parsed); send_error(h, 400, "Invalid page"); return; }
    page = page * 10 + page_value.buf[i] - '0';
  }
  bool by_article = !FIOBJ_IS_INVALID(article_field);
  char article[101] = {0};
  if (by_article) {
    if (!FIOBJ_TYPE_IS(article_field, FIOBJ_T_STRING)) { fiobj_free(parsed); send_error(h, 400, "Invalid article"); return; }
    fio_str_info_s value = fiobj_str_info(article_field);
    if (!value.len || value.len >= sizeof(article)) { fiobj_free(parsed); send_error(h, 400, "Invalid article"); return; }
    memcpy(article, value.buf, value.len); article[value.len] = 0;
    if (!valid_article(article)) { fiobj_free(parsed); send_error(h, 400, "Invalid article"); return; }
  }
  fiobj_free(parsed);
  sqlite3_stmt *stmt = NULL;
  FIOBJ obj = fiobj_hash_new();
  FIOBJ items = fiobj_array_new();
  const int64_t page_size = 40;
  obj_number(obj, "page", page);
  obj_number(obj, "page_size", page_size);
  if (by_article) {
    if (sqlite3_prepare_v2(db, "SELECT title FROM articles WHERE name=?", -1, &stmt, NULL) != SQ_OK) goto browse_error;
    sqlite3_bind_text(stmt, 1, article, -1, NULL);
    if (sqlite3_step(stmt) != SQ_ROW) { sqlite3_finalize(stmt); fiobj_free(items); fiobj_free(obj); send_error(h, 404, "Mizar article not found"); return; }
    obj_string(obj, "title", column(stmt, 0)); sqlite3_finalize(stmt); stmt = NULL;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM theorems WHERE article=?", -1, &stmt, NULL) != SQ_OK) goto browse_error;
    sqlite3_bind_text(stmt, 1, article, -1, NULL);
    if (sqlite3_step(stmt) != SQ_ROW) goto browse_error;
    obj_number(obj, "total", sqlite3_column_int64(stmt, 0)); sqlite3_finalize(stmt); stmt = NULL;
    obj_string(obj, "article", article);
    if (sqlite3_prepare_v2(db, "SELECT t.id,t.article,t.statement,t.line,a.title FROM theorems t JOIN articles a ON a.name=t.article WHERE t.article=? ORDER BY t.ordinal LIMIT ? OFFSET ?", -1, &stmt, NULL) != SQ_OK) goto browse_error;
    sqlite3_bind_text(stmt, 1, article, -1, NULL);
    sqlite3_bind_int64(stmt, 2, page_size); sqlite3_bind_int64(stmt, 3, page * page_size);
    while (sqlite3_step(stmt) == SQ_ROW) fiobj_array_push(items, theorem_object(stmt));
  } else {
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM articles", -1, &stmt, NULL) != SQ_OK) goto browse_error;
    if (sqlite3_step(stmt) != SQ_ROW) goto browse_error;
    obj_number(obj, "total", sqlite3_column_int64(stmt, 0)); sqlite3_finalize(stmt); stmt = NULL;
    if (sqlite3_prepare_v2(db, "SELECT a.name,a.title,(SELECT COUNT(*) FROM theorems t WHERE t.article=a.name) FROM articles a ORDER BY a.name LIMIT ? OFFSET ?", -1, &stmt, NULL) != SQ_OK) goto browse_error;
    sqlite3_bind_int64(stmt, 1, page_size); sqlite3_bind_int64(stmt, 2, page * page_size);
    while (sqlite3_step(stmt) == SQ_ROW) {
      FIOBJ entry = fiobj_hash_new();
      obj_string(entry, "name", column(stmt, 0)); obj_string(entry, "title", column(stmt, 1));
      obj_number(entry, "theorem_count", sqlite3_column_int64(stmt, 2));
      fiobj_array_push(items, entry);
    }
  }
  sqlite3_finalize(stmt);
  fiobj_hash_set2(obj, "items", 5, items);
  send_object(h, 200, obj);
  return;
browse_error:
  if (stmt) sqlite3_finalize(stmt);
  fiobj_free(items); fiobj_free(obj); send_error(h, 500, "Mizar browse query failed");
}
static void library_source(fio_http_s *h, const char *article) {
  if (!valid_article(article) || strlen(article) > 100) { send_error(h, 400, "Invalid Mizar article"); return; }
  char path[180]; size_t n = strlen(article);
  memcpy(path, "third_party/mizar/mml/", 22);
  for (size_t i = 0; i < n; ++i) path[22 + i] = (char)tolower((unsigned char)article[i]);
  memcpy(path + 22 + n, ".miz", 5);
  size_t len = 0; char *body = read_file(path, 2 * 1048576, &len);
  if (!body) { send_error(h, 404, "Mizar source not found"); return; }
  send_text(h, 200, "text/plain; charset=utf-8", body, len);
}
void publish_activity(void) {
  static char message[] = "{\"type\":\"activity\",\"message\":\"A run finished\"}";
  fio_pubsub_publish(.channel = FIO_BUF_INFO1("runs"), .message = FIO_BUF_INFO2(message, sizeof(message) - 1));
}
const char *example_file(fio_str_info_s slug) {
  static const struct { const char *slug; const char *file; } examples[] = {
    {"sets", "examples/sets.typ"}, {"proofs", "examples/proofs.typ"},
    {"deduction", "examples/deduction.typ"}, {"mizar", "examples/mizar.typ"},
    {"lists", "examples/lists.typ"}, {"algebra", "examples/algebra.typ"},
    {"logic", "examples/logic.typ"}, {"joins", "examples/joins.typ"},
    {"relational", "examples/relational.typ"},
    {"maxflow", "proofs/max-flow-min-cut.typ"}, {"symbolic", "proofs/sets.typ"},
    {"network", "proofs/network.typ"}, {"forddefs", "proofs/ford.typ"},
    {"ford", "proofs/ford-fulkerson.typ"},
    {"binary", "examples/binary-search.typ"}, {"prune", "proofs/binary-search.typ"},
    {"lambert", "examples/lambert.typ"},
  };
  for (size_t i = 0; i < sizeof(examples) / sizeof(examples[0]); ++i)
    if (slug.len == strlen(examples[i].slug) && !memcmp(slug.buf, examples[i].slug, slug.len))
      return examples[i].file;
  return NULL;
}
static void on_http(fio_http_s *h) {
  fio_str_info_s request_path = fio_http_path(h);
  if (path_is(h, "/mcp")) {
    if (!origin_allowed(h)) { send_error(h, 403, "Origin is not allowed"); return; }
    mcp_handle(h); return;
  }
  if (fio_http_method_is_post(h) && path_is(h, "/api/harness")) {
    if (!origin_allowed(h)) { send_error(h, 403, "Origin is not allowed"); return; }
    size_t len = fio_http_body_length(h);
    if (!len || len > CHAT_REQUEST_LIMIT) { send_error(h, 413, "Invalid harness request size"); return; }
    fio_http_body_seek(h, 0);
    fio_str_info_s body = fio_http_body_read(h, len);
    RunResult run = run_engine(body.buf, body.len, RUN_HARNESS);
    if (!run.ok) { result_free(&run); send_error(h, 502, "Harness failed or exceeded its limits"); return; }
    send_text(h, 200, "application/json; charset=utf-8", run.text, run.len);
    run.text = NULL;
    result_free(&run);
    return;
  }
  if (fio_http_method_is_get(h) && path_is(h, "/api/agents/model/status")) {
    const char *url = getenv("OPENSET_MODEL_URL"), *name = getenv("OPENSET_MODEL_NAME"), *token = getenv("OPENSET_MODEL_ACCESS_TOKEN");
    bool enabled = url && *url && name && *name && token && *token;
    FIOBJ obj = fiobj_hash_new();
    fiobj_hash_set2(obj, "enabled", 7, enabled ? fiobj_true() : fiobj_false());
    obj_string(obj, "model", enabled ? name : "");
    send_object(h, 200, obj); return;
  }
  if (fio_http_method_is_post(h) && path_is(h, "/api/agents/model")) {
    if (!origin_allowed(h)) { send_error(h, 403, "Origin is not allowed"); return; }
    const char *url = getenv("OPENSET_MODEL_URL"), *name = getenv("OPENSET_MODEL_NAME"), *token = getenv("OPENSET_MODEL_ACCESS_TOKEN");
    if (!url || !*url || !name || !*name || !token || !*token) { send_error(h, 503, "Model connector is not configured"); return; }
    size_t len = fio_http_body_length(h);
    if (!len || len > 12288) { send_error(h, 413, "Model request is too large"); return; }
    fio_http_body_seek(h, 0); fio_str_info_s body = fio_http_body_read(h, len);
    RunResult result = run_engine(body.buf, body.len, RUN_MODEL);
    if (!result.ok) { result_free(&result); send_error(h, 502, "Model bridge failed or timed out"); return; }
    char *json = result.text; result.text = NULL;
    send_text(h, 200, "application/json; charset=utf-8", json, result.len);
    result_free(&result); return;
  }
  if (fio_http_method_is_get(h) && request_path.len > 20 && !memcmp(request_path.buf, "/api/library/source/", 20)) {
    char article[101]; size_t n = request_path.len - 20;
    if (n >= sizeof(article)) send_error(h, 400, "Mizar article is too long");
    else { memcpy(article, request_path.buf + 20, n); article[n] = 0; library_source(h, article); }
    return;
  }
  if ((fio_http_method_is_get(h) && (path_is(h, "/api/library/stats") ||
       (request_path.len > 21 && !memcmp(request_path.buf, "/api/library/theorem/", 21)))) ||
      (fio_http_method_is_post(h) && (path_is(h, "/api/library/search") || path_is(h, "/api/library/browse")))) {
    if (fio_http_method_is_post(h) && !origin_allowed(h)) { send_error(h, 403, "Origin is not allowed"); return; }
    sqlite3 *db = library_open();
    if (!db) { send_error(h, 503, "Mizar index unavailable"); return; }
    if (path_is(h, "/api/library/stats")) library_stats(h, db);
    else if (path_is(h, "/api/library/search")) library_search(h, db);
    else if (path_is(h, "/api/library/browse")) library_browse(h, db);
    else {
      char id[160]; size_t n = request_path.len - 21;
      if (n >= sizeof(id)) send_error(h, 400, "Mizar reference is too long");
      else { memcpy(id, request_path.buf + 21, n); id[n] = 0; library_detail(h, db, id); }
    }
    sqlite3_close(db); return;
  }
  if (fio_http_method_is_get(h) && path_is(h, "/api/health")) {
    char *body = strdup("{\"ok\":true,\"engine\":\"openset\",\"server\":\"facil.io\"}");
    send_text(h, 200, "application/json; charset=utf-8", body, strlen(body)); return;
  }
  if (fio_http_method_is_get(h) && path_is(h, "/api/examples")) {
    size_t len = 0; char *body = read_file("examples/catalog.json", SOURCE_LIMIT, &len);
    if (!body) { send_error(h, 500, "Example catalog unavailable"); return; }
    send_text(h, 200, "application/json; charset=utf-8", body, len); return;
  }
  if (fio_http_method_is_get(h) && request_path.len > 14 && !memcmp(request_path.buf, "/api/examples/", 14)) {
    const char *file = example_file(FIO_STR_INFO2(request_path.buf + 14, request_path.len - 14));
    if (!file) { send_error(h, 404, "Example not found"); return; }
    size_t len = 0; char *body = read_file(file, SOURCE_LIMIT, &len);
    if (!body) { send_error(h, 500, "Example unavailable"); return; }
    send_text(h, 200, "text/plain; charset=utf-8", body, len); return;
  }
  if (fio_http_method_is_post(h) && (path_is(h, "/api/eval") || path_is(h, "/api/render") || path_is(h, "/api/prove") || path_is(h, "/api/export-typst"))) {
    if (!origin_allowed(h)) { send_error(h, 403, "Origin is not allowed"); return; }
    RunMode mode = path_is(h, "/api/render") ? RUN_RENDER : path_is(h, "/api/prove") ? RUN_PROVE :
                   path_is(h, "/api/export-typst") ? RUN_EXPORT : RUN_EVAL;
    size_t body_len = fio_http_body_length(h);
    if (body_len > REQUEST_LIMIT) { send_error(h, 413, "Source is too large"); return; }
    fio_http_body_seek(h, 0); fio_str_info_s body = fio_http_body_read(h, body_len);
    size_t source_len = 0; char *source = source_from_json(body.buf, body.len, &source_len, NULL);
    if (!source) { send_error(h, 400, "Expected JSON object with a nonempty source string"); return; }
    RunResult result = run_engine(source, source_len, mode); free(source);
    if (mode == RUN_RENDER && result.ok) {
      fio_http_status_set(h, 200); content_type(h, "image/png");
      fio_http_write(h, .buf = result.image, .len = result.image_len, .dealloc = free, .finish = 1);
      result.image = NULL;
    } else if (mode == RUN_EXPORT && result.ok) {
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
static int sse_auth(fio_http_s *h) {
  /* facil.io treats a leading text/event-stream in Accept as an upgrade,
     even on MCP POSTs that also accept JSON. Finish the ordinary HTTP
     response here and decline the upgrade. In the pinned facil.io version,
     the refusal path drops an extra IO reference for an answered request. */
  if (path_is(h, "/mcp")) {
    fio_io_dup(fio_http_io(h));
    on_http(h);
  }
  return 1;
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
  RunResult result = run_engine(source, source_len, prove ? RUN_PROVE : RUN_EVAL); free(source);
  size_t len; char *json = json_result(result.ok, result.text, result.len, result.ms, &len);
  fio_http_websocket_write(h, json, len, 1); free(json);
  publish_activity(); result_free(&result);
}
int main(int argc, char **argv) {
  if (argc > 2) { fprintf(stderr, "usage: %s [host:port]\n", argv[0]); return 2; }
  const char *address = argc == 2 ? argv[1] : "127.0.0.1:7980";
  if (setenv("OPENSET_WEB", "1", 1)) return 1;
  fio_io_async_attach(&request_queue, 2);
  fio_http_listener_s *listener = fio_http_listen(address,
      .on_http = on_http,
      .on_authenticate_sse = sse_auth,
      .on_authenticate_websocket = ws_auth,
      .on_open = ws_open,
      .on_message = ws_message,
      .public_folder = FIO_STR_INFO1("web"),
      .max_body_size = CHAT_REQUEST_LIMIT,
      .ws_max_msg_size = REQUEST_LIMIT,
      .queue = &request_queue,
      .log = 0);
  if (!listener) { fprintf(stderr, "Cannot listen on %s\n", address); return 1; }
  fprintf(stderr, "openset web UI: http://%s\n", address);
  fio_io_start(0);
  return 0;
}

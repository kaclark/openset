#define _GNU_SOURCE
#include "chat.h"
#include <ctype.h>
#include <curl/curl.h>
#include <stdarg.h>

typedef struct Item {
  void *ptr;
  void (*drop)(void *);
  struct Item *next;
} Item;
static Item *items;

static void *track(void *ptr, void (*drop)(void *)) {
  if (!ptr) abort();
  Item *item = malloc(sizeof *item);
  if (!item) abort();
  *item = (Item){ptr, drop, items};
  items = item;
  return ptr;
}
void *turn_mark(void) {
  return items;
}
void release_turn(void) {
  release_since(NULL);
}
void release_since(void *mark) {
  while (items != mark) {
    Item *item = items;
    items = item->next;
    item->drop(item->ptr);
    free(item);
  }
}
void *alloc_bytes(size_t n) {
  return track(calloc(1, n), free);
}
char *slice(const char *s, size_t n) {
  return track(strndup(s, n), free);
}
char *format(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char *s = NULL;
  if (vasprintf(&s, fmt, args) < 0) abort();
  va_end(args);
  return track(s, free);
}
char *trim(const char *s) {
  while (isspace((unsigned char)*s))
    ++s;
  size_t n = strlen(s);
  while (n && isspace((unsigned char)s[n - 1]))
    --n;
  return slice(s, n);
}
const char *env_or(const char *key, const char *fallback) {
  const char *s = getenv(key);
  return s && *s ? s : fallback;
}
char *read_text(const char *path, size_t limit) {
  FILE *file = eq(path, "-") ? stdin : fopen(path, "rb");
  if (!file) return NULL;
  char *data = alloc_bytes(limit + 1);
  size_t n = fread(data, 1, limit + 1, file);
  bool valid = n <= limit && !ferror(file) && !memchr(data, 0, n);
  if (file != stdin) fclose(file);
  return valid ? data : NULL;
}
static void drop_json(void *j) {
  json_object_put(j);
}
Json object(void) {
  return track(json_object_new_object(), drop_json);
}
Json array(void) {
  return track(json_object_new_array(), drop_json);
}
Json string(const char *s) {
  return track(json_object_new_string(s), drop_json);
}
Json parse(const char *s) {
  if (!s) return NULL;
  struct json_tokener *tok = json_tokener_new_ex(128);
  if (!tok) return NULL;
  json_tokener_set_flags(tok, JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
  Json j = json_tokener_parse_ex(tok, s, strlen(s) + 1);
  json_tokener_free(tok);
  return j ? track(j, drop_json) : NULL;
}

typedef struct {
  char *data;
  size_t size, limit;
} Response;
static size_t receive(char *s, size_t size, size_t n, void *ctx) {
  Response *r = ctx;
  size_t bytes = size * n;
  if (bytes > r->limit - r->size) return 0;
  memcpy(r->data + r->size, s, bytes);
  r->size += bytes;
  return bytes;
}
Json post_json(const char *url, Json body, const char *bearer, bool mcp, size_t limit, long timeout,
               const char **error) {
  CURL *curl = curl_easy_init();
  if (!curl) {
    *error = "Could not initialize HTTP";
    return NULL;
  }
  Response r = {alloc_bytes(limit + 1), 0, limit};
  struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
  headers = curl_slist_append(headers, mcp ? "Accept: application/json, text/event-stream"
                                           : "Accept: application/json");
  if (mcp) headers = curl_slist_append(headers, "MCP-Protocol-Version: 2025-11-25");
  if (bearer && *bearer) headers = curl_slist_append(headers, format("Authorization: Bearer %s", bearer));
  curl_easy_setopt(curl, CURLOPT_URL, url);
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, encode(body));
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &r);
  CURLcode rc = curl_easy_perform(curl);
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
  if (rc != CURLE_OK) {
    *error = rc == CURLE_WRITE_ERROR ? "HTTP response is too large" : curl_easy_strerror(rc);
    return NULL;
  }
  if (status < 200 || status >= 300) {
    *error = format("Endpoint returned HTTP %ld", status);
    return NULL;
  }
  Json result = memchr(r.data, 0, r.size) ? NULL : parse(r.data);
  if (!is(result, json_type_object)) {
    *error = "Invalid JSON response";
    return NULL;
  }
  return result;
}

static void free_code(void *p) {
  pcre2_code_free(p);
}
static void free_data(void *p) {
  pcre2_match_data_free(p);
}
Pattern pattern(const char *expr) {
  int error;
  PCRE2_SIZE offset;
  pcre2_code *code =
      pcre2_compile((PCRE2_SPTR)expr, PCRE2_ZERO_TERMINATED, PCRE2_UTF | PCRE2_UCP, &error, &offset, NULL);
  if (!code) {
    fprintf(stderr, "Invalid expression at %zu\n", offset);
    abort();
  }
  return (Pattern){track(code, free_code),
                   track(pcre2_match_data_create_from_pattern(code, NULL), free_data)};
}
bool find(Pattern p, const char *s, size_t start, size_t *offsets, size_t groups) {
  int n = pcre2_match(p.code, (PCRE2_SPTR)s, PCRE2_ZERO_TERMINATED, start, 0, p.data, NULL);
  if (n < 0 || (size_t)n < groups) return false;
  if (groups) memcpy(offsets, pcre2_get_ovector_pointer(p.data), 2 * groups * sizeof *offsets);
  return true;
}
bool matches(const char *s, const char *expr) {
  return find(pattern(expr), s, 0, NULL, 0);
}
char *capture(const char *s, const char *expr) {
  size_t m[4];
  return find(pattern(expr), s, 0, m, 2) ? slice(s + m[2], m[3] - m[2]) : NULL;
}

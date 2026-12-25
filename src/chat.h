#ifndef OPENSET_CHAT_H
#define OPENSET_CHAT_H
#include "chat_limits.h"
#include <json-c/json.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

/* Keep code boundaries identical in the graphics worker and text viewer.
 * The two captures contain the language tag and the original source. */
#define CODE_FENCE "(?ms)^[ ]{0,3}\\x60{3}[ \\t]*([\\w.+-]*)[ \\t]*\\r?\\n(.*?)^[ ]{0,3}\\x60{3}[ \\t]*\\r?$"

/* Objects and strings live for one request (one command in the viewer).
 * put/add retain references. Keep persistent history separately. */
typedef struct json_object *Json;
void release_turn(void);
void *turn_mark(void);
void release_since(void *mark);
void *alloc_bytes(size_t size);
char *slice(const char *s, size_t len);
char *format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
char *trim(const char *s);
const char *env_or(const char *key, const char *fallback);
char *read_text(const char *path, size_t limit);
Json object(void);
Json array(void);
Json string(const char *s);
Json parse(const char *s);
static inline const char *encode(Json j) {
  return json_object_to_json_string_ext(j, JSON_C_TO_STRING_PLAIN);
}
static inline bool is(Json j, enum json_type type) {
  return json_object_is_type(j, type);
}
static inline bool has(Json j, const char *k) {
  return is(j, json_type_object) && json_object_object_get_ex(j, k, NULL);
}
static inline Json get(Json j, const char *k) {
  return is(j, json_type_object) ? json_object_object_get(j, k) : NULL;
}
static inline Json at(Json j, size_t i) {
  return is(j, json_type_array) ? json_object_array_get_idx(j, i) : NULL;
}
static inline size_t count(Json j) {
  return is(j, json_type_array) ? json_object_array_length(j) : 0;
}
static inline void put(Json j, const char *k, Json v) {
  json_object_object_add(j, k, json_object_get(v));
}
static inline void add(Json j, Json v) {
  json_object_array_add(j, json_object_get(v));
}
static inline void set(Json j, const char *k, const char *s) {
  json_object_object_add(j, k, json_object_new_string(s));
}
static inline void number(Json j, const char *k, int64_t i) {
  json_object_object_add(j, k, json_object_new_int64(i));
}
static inline void set_bool(Json j, const char *k, bool b) {
  json_object_object_add(j, k, json_object_new_boolean(b));
}
static inline bool yes(Json j, const char *k) {
  return json_object_get_boolean(get(j, k));
}
static inline const char *str(Json j) {
  if (!is(j, json_type_string)) return "";
  const char *s = json_object_get_string(j);
  return (size_t)json_object_get_string_len(j) == strlen(s) ? s : "";
}
static inline const char *text(Json j, const char *k) {
  return str(get(j, k));
}
static inline bool eq(const char *a, const char *b) {
  return !strcmp(a, b);
}
Json post_json(const char *url, Json body, const char *bearer, bool mcp, size_t limit, long timeout,
               const char **error);

typedef struct {
  pcre2_code *code;
  pcre2_match_data *data;
} Pattern;
Pattern pattern(const char *expr);
bool find(Pattern p, const char *s, size_t start, size_t *offsets, size_t groups);
bool matches(const char *s, const char *expr);
char *capture(const char *s, const char *expr);
#endif

#ifndef OPENSET_HARNESS_H
#define OPENSET_HARNESS_H
#include "chat.h"
#include <sqlite3.h>
#define MARKDOWN "markdown-raw_html-raw_tex-raw_attribute-yaml_metadata_block-auto_identifiers"

_Noreturn void fail(const char *message);
const char *field(Json request, const char *key, size_t limit);
const char *digest(const char *a, const char *b);
sqlite3_stmt *query(const char *sql, ...);
bool next_row(sqlite3_stmt *stmt);
const char *column(sqlite3_stmt *stmt, int i);
void execute(const char *sql);
char *program(char **argv, const char *input, bool sandbox, size_t *length);
char *pandoc(const char *input, const char *from, const char *to);
const char *font_key(Json request);
Json fonts(const char *key);
char *graph_png(const char *dot, int columns);
void render(Json result, Json request, const char *font, Json links);
Json wiki(Json request, const char *action);
Json page_by_id(const char *id);
Json wiki_context(const char *id, const char *task);
Json revise_wiki(Json request);
char *linked_markup(const char *markdown, Json links, bool web);
#endif

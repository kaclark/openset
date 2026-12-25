#ifndef OPENSET_VIEWER_H
#define OPENSET_VIEWER_H
#include "chat.h"

enum Graphics { TEXT, KITTY, ITERM };
enum Color { GOLD, MINT, BLUE, VIOLET, RED, GREY };
extern enum Graphics graphics;
extern bool color;
void setup_terminal(const char *mode);
int columns(void);
const char *clean(const char *s);
const char *paint(const char *s, enum Color c);
void highlight(FILE *out, const char *s, bool code);
void display(Json result, int width, bool wiki);
void activity(const char *stage, size_t received);
void clear_activity(void);
double seconds(void);
const char *codex_answer(const char *prompt, int timeout_seconds, const char **error);
#endif

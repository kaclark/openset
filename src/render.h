#ifndef SETTYP_RENDER_H
#define SETTYP_RENDER_H
#include <stdbool.h>
#include <stddef.h>

typedef struct {
  char *source;
  char *result;
  bool binding;
} RenderRow;

void render_png(const char *path, const RenderRow *rows, size_t count);
#endif

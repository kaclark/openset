#include "render.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <png.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A deliberately small C rasterizer for openset equations, not Typst layout. */
enum { WIDTH = 1600, MARGIN = 70, HEADER = 156, LINE_HEIGHT = 38 };
typedef struct { unsigned char *rgba; int width, height; FT_Face face; } Canvas;

static void fail(const char *message) { fprintf(stderr, "%s\n", message); exit(1); }
static void pixel(Canvas *c, int x, int y, unsigned char r, unsigned char g,
                  unsigned char b, unsigned char alpha) {
  if (x < 0 || y < 0 || x >= c->width || y >= c->height) return;
  unsigned char *p = c->rgba + ((size_t)y * c->width + x) * 4;
  unsigned inv = 255u - alpha;
  p[0] = (unsigned char)((r * alpha + p[0] * inv) / 255u);
  p[1] = (unsigned char)((g * alpha + p[1] * inv) / 255u);
  p[2] = (unsigned char)((b * alpha + p[2] * inv) / 255u);
}
static void rule(Canvas *c, int y) {
  for (int x = MARGIN; x < c->width - MARGIN; x++) pixel(c, x, y, 215, 223, 233, 255);
}
static uint32_t codepoint(const unsigned char **s) {
  uint32_t x = *(*s)++;
  if (x < 0x80) return x;
  int n = (x & 0xe0) == 0xc0 ? 1 : (x & 0xf0) == 0xe0 ? 2 : (x & 0xf8) == 0xf0 ? 3 : 0;
  if (!n) return '?';
  x &= (1u << (6 - n)) - 1u;
  while (n--) { unsigned char b = *(*s)++; if ((b & 0xc0) != 0x80) return '?'; x = (x << 6) | (b & 0x3f); }
  return x;
}
static void draw_text(Canvas *c, int x, int baseline, const char *s,
                      int size, unsigned char r, unsigned char g, unsigned char b) {
  if (FT_Set_Pixel_Sizes(c->face, 0, (unsigned)size)) fail("cannot size font");
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    uint32_t cp = codepoint(&p);
    if (FT_Load_Char(c->face, cp, FT_LOAD_RENDER)) continue;
    FT_GlyphSlot glyph = c->face->glyph;
    FT_Bitmap *bmp = &glyph->bitmap;
    int gx = x + glyph->bitmap_left, gy = baseline - glyph->bitmap_top;
    for (unsigned row = 0; row < bmp->rows; row++)
      for (unsigned col = 0; col < bmp->width; col++) {
        unsigned char a = bmp->buffer[row * (unsigned)bmp->pitch + col];
        pixel(c, gx + (int)col, gy + (int)row, r, g, b, a);
      }
    x += glyph->advance.x >> 6;
    if (x >= c->width - MARGIN) break;
  }
}
static char *math_text(const char *input) {
  /* Only visual substitutions; evaluation always uses the original source. */
  size_t cap = strlen(input) * 4 + 1, used = 0;
  char *out = malloc(cap); if (!out) fail("out of memory");
  for (const char *p = input; *p;) {
    const char *replacement = NULL; size_t skip = 1;
    if (!strncmp(p, " in ", 4)) { replacement = " ∈ "; skip = 4; }
    else if (!strncmp(p, " * ", 3)) { replacement = " × "; skip = 3; }
    else if (!strncmp(p, " | ", 3)) { replacement = " ∣ "; skip = 3; }
    else if (!strncmp(p, "<=", 2)) { replacement = "≤"; skip = 2; }
    else if (!strncmp(p, ">=", 2)) { replacement = "≥"; skip = 2; }
    else if (!strncmp(p, "!=", 2)) { replacement = "≠"; skip = 2; }
    if (replacement) { size_t n = strlen(replacement); memcpy(out + used, replacement, n); used += n; }
    else out[used++] = *p;
    p += skip;
  }
  out[used] = 0; return out;
}
typedef struct { char **source, **result; size_t ns, nr; int height; } RowLayout;
static void push_line(char ***lines, size_t *count, const unsigned char *start, size_t length) {
  char **next = realloc(*lines, (*count + 1) * sizeof(**lines));
  if (!next) fail("out of memory");
  *lines = next; char *line = malloc(length + 1); if (!line) fail("out of memory");
  memcpy(line, start, length); line[length] = 0; (*lines)[(*count)++] = line;
}
static char **wrap_text(FT_Face face, const char *text, int size, int maxwidth, size_t *count) {
  if (FT_Set_Pixel_Sizes(face, 0, (unsigned)size)) fail("cannot size font");
  char **lines = NULL; *count = 0;
  const unsigned char *start = (const unsigned char *)text, *p = start, *last_space = NULL;
  int width = 0;
  while (*p) {
    const unsigned char *glyph_start = p;
    uint32_t cp = codepoint(&p);
    int advance = 0;
    if (!FT_Load_Char(face, cp, FT_LOAD_DEFAULT)) advance = face->glyph->advance.x >> 6;
    if (width + advance > maxwidth && glyph_start > start) {
      const unsigned char *end = last_space && last_space > start ? last_space : glyph_start;
      push_line(&lines, count, start, (size_t)(end - start));
      start = last_space && last_space > start ? last_space + 1 : glyph_start;
      p = start; last_space = NULL; width = 0; continue;
    }
    if (cp == ' ') last_space = glyph_start;
    width += advance;
  }
  push_line(&lines, count, start, (size_t)(p - start));
  return lines;
}
void render_png(const char *path, const RenderRow *rows, size_t count) {
  if (count > 100) fail("too many equations to render in one PNG");
  FT_Library library;
  if (FT_Init_FreeType(&library)) fail("cannot initialize FreeType");
  Canvas c = {.width = WIDTH};
  const char *font = getenv("OPENSET_FONT");
  if (!font) font = getenv("SETTYP_FONT");
  if (!font) font = "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf";
  if (FT_New_Face(library, font, 0, &c.face)) fail("cannot open font; set OPENSET_FONT to a TTF file");
  RowLayout *layout = calloc(count ? count : 1, sizeof(*layout));
  if (!layout) fail("out of memory");
  int height = HEADER + 55;
  for (size_t i = 0; i < count; i++) {
    char *source = math_text(rows[i].source);
    layout[i].source = wrap_text(c.face, source, 27, WIDTH - 2 * MARGIN, &layout[i].ns);
    layout[i].result = wrap_text(c.face, rows[i].result, 27, WIDTH - 2 * MARGIN - 58, &layout[i].nr);
    layout[i].height = 72 + (int)(layout[i].ns + layout[i].nr) * LINE_HEIGHT;
    height += layout[i].height;
    free(source);
  }
  if (height > 20000) fail("rendered image exceeds height limit");
  if (height < 380) height = 380;
  c.height = height;
  c.rgba = malloc((size_t)WIDTH * height * 4);
  if (!c.rgba) fail("out of memory");
  for (size_t i = 0; i < (size_t)WIDTH * height; i++) {
    c.rgba[4*i] = 250; c.rgba[4*i+1] = 251; c.rgba[4*i+2] = 253; c.rgba[4*i+3] = 255;
  }
  draw_text(&c, MARGIN, 75, "openset", 43, 25, 44, 72);
  draw_text(&c, MARGIN, 112, "Set-builder source and evaluated values", 21, 95, 108, 125);
  rule(&c, 133);
  int top = HEADER;
  for (size_t i = 0; i < count; i++) {
    draw_text(&c, MARGIN, top + 21, rows[i].binding ? "DEFINITION" : "EXPRESSION", 15, 104, 116, 134);
    int baseline = top + 58;
    for (size_t j = 0; j < layout[i].ns; j++, baseline += LINE_HEIGHT)
      draw_text(&c, MARGIN, baseline, layout[i].source[j], 27, 31, 43, 61);
    baseline += 7;
    draw_text(&c, MARGIN + 18, baseline, "=", 28, 20, 96, 156);
    for (size_t j = 0; j < layout[i].nr; j++, baseline += LINE_HEIGHT)
      draw_text(&c, MARGIN + 58, baseline, layout[i].result[j], 27, 20, 96, 156);
    rule(&c, top + layout[i].height - 13);
    top += layout[i].height;
    for (size_t j = 0; j < layout[i].ns; j++) free(layout[i].source[j]);
    for (size_t j = 0; j < layout[i].nr; j++) free(layout[i].result[j]);
    free(layout[i].source); free(layout[i].result);
  }
  png_image image = {0}; image.version = PNG_IMAGE_VERSION;
  image.width = WIDTH; image.height = (png_uint_32)height; image.format = PNG_FORMAT_RGBA;
  if (!png_image_write_to_file(&image, path, 0, c.rgba, 0, NULL)) {
    fprintf(stderr, "PNG write failed: %s\n", image.message); exit(1);
  }
  FT_Done_Face(c.face); FT_Done_FreeType(library); free(c.rgba); free(layout);
}

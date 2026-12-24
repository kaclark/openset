#define _GNU_SOURCE
#include "harness.h"
#include <ctype.h>
#include <openssl/evp.h>
#include <unistd.h>

static const struct {
  const char *key, *family, *folder, *file;
} families[] = {{"libertinus-serif", "Libertinus Serif", NULL, NULL},
                {"jetbrains-mono", "JetBrains Mono", "third_party/jetbrains-mono", NULL},
                {"dejavu-sans-mono", "DejaVu Sans Mono", NULL, NULL},
                {"new-computer-modern", "New Computer Modern", NULL, NULL},
                {"dejavu-sans", "DejaVu Sans", "/usr/share/fonts/truetype/dejavu", "DejaVuSans.ttf"},
                {"dejavu-serif", "DejaVu Serif", "/usr/share/fonts/truetype/dejavu", "DejaVuSerif.ttf"},
                {0}};
static bool available(int i) {
  return !families[i].file || !access(format("%s/%s", families[i].folder, families[i].file), R_OK);
}
const char *font_key(Json request) {
  if (!has(request, "font")) return families[0].key;
  char *key = trim(field(request, "font", 64)), *dest = key;
  for (char *p = key; *p; p++) {
    if (isspace((unsigned char)*p)) {
      if (dest != key && dest[-1] != '-') *dest++ = '-';
    } else
      *dest++ = tolower((unsigned char)*p);
  }
  *dest = 0;
  for (int i = 0; families[i].key; i++)
    if (eq(families[i].key, key) && available(i)) return families[i].key;
  fail("Unknown font. Use --list-fonts or /fonts to see available fonts.");
}
Json fonts(const char *key) {
  Json out = object(), list = object();
  for (int i = 0; families[i].key; i++)
    if (available(i)) set(list, families[i].key, families[i].family);
  put(out, "fonts", list);
  set(out, "default", families[0].key);
  set(out, "font", key);
  return out;
}

char *pandoc(const char *input, const char *from, const char *to) {
  char *args[] = {"pandoc",
                  "--sandbox",
                  "--wrap=none",
                  "-f",
                  (char *)from,
                  "-t",
                  (char *)to,
                  "--math-method=mathml",
                  "--no-highlight",
                  eq(to, "html5") ? NULL : "--fail-if-warnings",
                  NULL};
  return program(args, input, true, NULL);
}

static char *typeset(const char *markdown, int columns, const char *key, Json links) {
  char *markup = linked_markup(markdown, links, false);
  if (!markup) return NULL;
  /* Never expose raw Typst or arbitrary calls to the compiler. */
  if (matches(markup,
              "(?m)(?<!\\\\)#(?!(?:strong|emph|scale|strike|underline|super|sub|text|linebreak)\\b|quote\\("
              "block: true\\)\\[|h\\(2em\\)|box\\(stroke: black, inset: 3pt, \\[|divider\\(\\)$)"))
    return NULL;
  const char *box = "#box(stroke: black, inset: 3pt, [";
  const char *replacement = "#box(stroke: rgb(\"88e4cd\"), inset: 5pt, [";
  int i = 0;
  while (!eq(key, families[i].key))
    ++i;
  const char *family = families[i].family;
  bool mono = strstr(key, "-mono") != NULL;
  int width = columns * 7;
  char *theme =
      format("#set page(width: %dpt, height: auto, margin: (x: 15pt, y: 13pt), fill: none)\n"
             "#let divider() = line(length: 100%%, stroke: 0.65pt + rgb(\"567086\"))\n"
             "#set text(font: \"%s\", size: %spt, fill: rgb(\"e2e9ed\"))\n"
             "#set par(leading: 0.67em, spacing: 1.05em)\n"
             "#show heading: set text(fill: rgb(\"f4c887\"), weight: \"bold\")\n"
             "#show strong: set text(fill: rgb(\"f4c887\"))\n"
             "#show underline: set text(fill: rgb(\"9ac4ff\"))\n"
             "#show quote: set text(fill: rgb(\"b4cbff\"), style: \"italic\")\n"
             "#show raw: set text(font: \"%s\", fill: rgb(\"b4cbff\"))\n"
             "#show math.equation: set text(font: \"New Computer Modern Math\", fill: rgb(\"88e4cd\"))\n"
             "#show math.equation.where(block: true): set text(size: 15pt)\n",
             width < 330   ? 330
             : width > 740 ? 740
                           : width,
             family, mono ? "11.5" : "13", mono ? family : "DejaVu Sans Mono");
  char *doc = alloc_bytes(strlen(theme) + 2 * strlen(markup) + 1);
  char *p = stpcpy(doc, theme);
  for (const char *q = markup; *q;) {
    if (!strncmp(q, box, strlen(box))) {
      p = stpcpy(p, replacement);
      q += strlen(box);
    } else
      *p++ = *q++;
  }
  char *args[] = {"typst",    "compile", "--root", ".",   "-j", "1", "--ignore-system-fonts",
                  "--format", "png",     "--ppi",  "144", "-",  "-", NULL,
                  NULL,       NULL};
  char path[4096];
  if (families[i].folder) {
    if (!realpath(families[i].folder, path)) return NULL;
    args[13] = "--font-path";
    args[14] = path;
  }
  size_t n = 0;
  char *png = program(args, doc, true, &n);
  if (!png || n < 24 || memcmp(png, "\x89PNG\r\n\x1a\n", 8)) return NULL;
  char *data = alloc_bytes(4 * ((n + 2) / 3) + 1);
  EVP_EncodeBlock((unsigned char *)data, (unsigned char *)png, n);
  return data;
}
static void prose(Json parts, const char *s) {
  const char *start = s;
  int lines = 0;
  bool display = false;
  for (const char *p = s; *p;) {
    if (p[0] == '$' && p[1] == '$' && (p == s || p[-1] != '\\')) {
      display = !display;
      p += 2;
      continue;
    }
    if (*p++ != '\n') continue;
    lines++;
    if (*p != '\n' || display) continue;
    while (*p == '\n') {
      p++;
      lines++;
    }
    if (p - start > 1500 || lines > 34) {
      Json part = object();
      set(part, "markdown", slice(start, p - start));
      add(parts, part);
      start = p;
      lines = 0;
    }
  }
  if (*trim(start)) {
    Json part = object();
    set(part, "markdown", start);
    add(parts, part);
  }
}
void render(Json result, Json request, const char *font, Json links) {
  int columns = 80;
  if (has(request, "columns")) {
    Json c = get(request, "columns");
    columns = json_object_get_int(c);
    if (!is(c, json_type_int) || columns < 1 || columns > 500) fail("Invalid column count");
  }
  Json parts = array();
  const char *s = text(result, "markdown");
  Pattern fence = pattern("(?ms)^\\x60{3}([\\w.+-]*)[ \\t]*\\n(.*?)^\\x60{3}[ \\t]*$");
  size_t start = 0, m[6];
  while (find(fence, s, start, m, 3)) {
    prose(parts, slice(s + start, m[0] - start));
    Json part = object();
    set(part, "language", slice(s + m[2], m[3] - m[2]));
    set(part, "source", slice(s + m[4], m[5] - m[4]));
    add(parts, part);
    start = m[1];
  }
  prose(parts, s + start);
  for (size_t i = 0; i < count(parts); i++) {
    Json part = at(parts, i);
    if (!get(part, "markdown")) continue;
    void *mark = turn_mark();
    char *data = typeset(text(part, "markdown"), columns, font, links);
    if (data)
      set(part, "png", data);
    else {
      set(result, "warning", "Could not typeset a section. Showing its Markdown.");
      put(part, "source", get(part, "markdown"));
      json_object_object_del(part, "markdown");
      set(part, "language", "markdown");
    }
    release_since(mark);
  }
  if (count(parts) == 1 && get(at(parts, 0), "png"))
    put(result, "png", get(at(parts, 0), "png"));
  else
    put(result, "parts", parts);
}

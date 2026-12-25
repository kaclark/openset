#define _GNU_SOURCE
#include "viewer.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

enum Graphics graphics;
bool color;
static bool live;
static char pane[48], previous[16];
static const char *colors[] = {"244;200;135", "136;228;205", "154;196;255",
                               "211;174;255", "255;146;139", "152;171;193"};

static bool tmux(char *action, char *flag, char *option, char *value, char *out, size_t size) {
  int fd[2];
  if (pipe(fd)) return false;
  pid_t pid = fork();
  if (pid == 0) {
    int null = open("/dev/null", O_WRONLY);
    if (null < 0 || dup2(fd[1], 1) < 0 || dup2(null, 2) < 0) _exit(127);
    close(fd[0]);
    close(fd[1]);
    close(null);
    if (*pane)
      execlp("tmux", "tmux", action, flag, "-t", pane, option, value, (char *)NULL);
    else
      execlp("tmux", "tmux", action, flag, option, value, (char *)NULL);
    _exit(127);
  }
  close(fd[1]);
  if (out) {
    ssize_t n = read(fd[0], out, size - 1);
    out[n > 0 ? n : 0] = 0;
    out[strcspn(out, "\r\n")] = 0;
  }
  close(fd[0]);
  int status;
  return pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status);
}
static void restore(void) {
  char current[16];
  if (tmux("show-options", "-pv", "allow-passthrough", NULL, current, sizeof current) && eq(current, "on"))
    tmux("set-option", *previous ? "-p" : "-pu", "allow-passthrough", *previous ? previous : NULL, NULL, 0);
}
static bool enable_kitty(void) {
  char current[16];
  if (!tmux("show-options", "-Apv", "allow-passthrough", NULL, current, sizeof current)) return false;
  if (eq(current, "on") || eq(current, "all")) return true;
  if (!*pane || !isatty(1) ||
      !tmux("show-options", "-pv", "allow-passthrough", NULL, previous, sizeof previous) ||
      !tmux("set-option", "-p", "allow-passthrough", "on", NULL, 0))
    return false;
  atexit(restore);
  return true;
}
void setup_terminal(const char *mode) {
  setlocale(LC_CTYPE, "");
  const char *term = env_or("TERM", ""), *program = env_or("TERM_PROGRAM", "");
  bool inside = getenv("TMUX") != NULL;
  live = isatty(1) && isatty(2) && !eq(term, "dumb");
  color = isatty(1) && !getenv("NO_COLOR") && !eq(term, "dumb");
  snprintf(pane, sizeof pane, "%s", env_or("TMUX_PANE", ""));
  if (eq(mode, "auto")) {
    if (!isatty(1)) return;
    char outer[120];
    if (inside && tmux("display-message", "-p", "#{client_termname}", NULL, outer, sizeof outer) && *outer)
      term = outer;
    if (getenv("KITTY_WINDOW_ID") || eq(term, "xterm-kitty") || eq(program, "ghostty"))
      mode = "kitty";
    else if (eq(program, "iTerm.app") || eq(program, "WezTerm"))
      mode = "iterm";
    else
      return;
  }
  graphics = eq(mode, "kitty") ? KITTY : eq(mode, "iterm") ? ITERM : TEXT;
  if (inside && graphics != TEXT && (graphics != KITTY || !enable_kitty())) {
    fputs("Using text. Kitty graphics in tmux need 'tmux set -p allow-passthrough on'.\n", stderr);
    graphics = TEXT;
  }
}
static int terminal_width(void) {
  struct winsize w = {0};
  int n = atoi(env_or("COLUMNS", "0"));
  if (n <= 0 && !ioctl(1, TIOCGWINSZ, &w)) n = w.ws_col;
  return n > 0 ? n : 80;
}
int columns(void) {
  int n = terminal_width() - 1;
  return n < 1 ? 1 : n > 106 ? 106 : n;
}
const char *clean(const char *s) {
  char *out = alloc_bytes(strlen(s) + 1), *p = out;
  mbstate_t state = {0};
  for (size_t n = strlen(s); n;) {
    wchar_t c;
    size_t step = mbrtowc(&c, s, n, &state);
    if (!step || step > n) {
      memset(&state, 0, sizeof state);
      step = 1;
    } else if (iswprint(c) || c == '\n' || c == '\t') {
      memcpy(p, s, step);
      p += step;
    }
    s += step;
    n -= step;
  }
  return out;
}
const char *paint(const char *s, enum Color c) {
  return color ? format("\033[38;2;%sm%s\033[0m", colors[c], s) : s;
}
static void tokens(FILE *out, const char *s, Pattern scan, const enum Color *palette) {
  size_t start = 0, m[2];
  while (find(scan, s, start, m, 1)) {
    size_t *v = pcre2_get_ovector_pointer(scan.data);
    int group = 1;
    while (v[2 * group] == PCRE2_UNSET)
      group++;
    fwrite(s + start, 1, m[0] - start, out);
    fprintf(out, "\033[38;2;%sm%.*s\033[0m", colors[palette[group - 1]], (int)(m[1] - m[0]), s + m[0]);
    start = m[1];
  }
  fputs(s + start, out);
}

/* Apply colors locally. Never interpret terminal escape sequences supplied
 * by the article or the server. Scan whole blocks for multiline comments. */
static void highlight_code(FILE *out, const char *source, const char *language) {
  if (!color || eq(language, "text") || eq(language, "plaintext")) {
    fputs(source, out);
    return;
  }
  if (matches(language, "(?i)^(?:c|h|cpp|c\\+\\+|cxx|hpp|objectivec)$")) {
    Pattern c = pattern(
        "(?m)(//[^\\n]*|/\\*(?s:.*?)(?:\\*/|\\z))"
        "|(\"(?:\\\\.|[^\"\\\\\\n])*\"|'(?:\\\\.|[^'\\\\\\n])*'|<[^<>\\s]+\\.h>)"
        "|(#[ \\t]*\\w+|\\b[A-Z][A-Z0-9_]+\\b)"
        "|(\\b(?:if|else|switch|case|default|for|do|while|break|continue|return|goto|sizeof|typedef|"
        "struct|enum|union|static|extern|inline|const|volatile|restrict|auto|class|public|private|"
        "protected|using|template|typename|namespace|constexpr|new|delete|try|catch|throw)\\b)"
        "|(\\b(?:void|bool|char|short|int|long|float|double|signed|unsigned|size_t|[a-zA-Z_]\\w*_t)\\b)"
        "|(\\b[a-zA-Z_]\\w*(?=\\h*\\())"
        "|(\\b(?:0[xX][0-9a-fA-F]+|0[bB][01]+|\\d+(?:\\.\\d*)?(?:[eE][-+]?\\d+)?)[fFuUlL]*\\b)"
        "|([=<>!+*/%&|^~?:-]+)");
    tokens(out, source, c, (enum Color[]){GREY, MINT, GOLD, VIOLET, MINT, BLUE, GOLD, RED});
    return;
  }
  const char *comment = matches(language, "(?i)^(?:python|py|bash|sh|zsh|ruby|r|yaml)$") ? "#[^\\n]*" :
                        matches(language, "(?i)^(?:mizar|miz)$") ? "::[^\\n]*" :
                        matches(language, "(?i)^(?:sql|lua|haskell)$") ? "--[^\\n]*" : "//[^\\n]*|#\\h[^\\n]*";
  Pattern syntax = pattern(format(
      "(%s)|(\"(?:\\\\.|[^\"\\\\\\n])*\"|'(?:\\\\.|[^'\\\\\\n])*')|(#\\w+|\\b\\d+(?:\\.\\d+)?\\b)"
      "|(\\b(?:intro|obtain|witness|inst|split|auto|qed|ext|induct|use|exact|have|in|not|or|and|if|"
      "else|elif|then|end|while|for|return|def|let|const|function|import|from|break|continue|class|"
      "true|false|True|False|Real|Set|Bool|V|as|with|raise|yield|try|except|None|async|await|var|"
      "fn|pub|mut|func|package|type|struct|proof|theorem|thus|hence|assume|holds|by)\\b)"
      "|(\\b\\w+(?=\\()|\\\\[a-zA-Z]+)|([=<>!+*/%%$|:-]+)", comment));
  tokens(out, source, syntax, (enum Color[]){GREY, MINT, GOLD, VIOLET, BLUE, RED});
}

void highlight(FILE *out, const char *s, bool code) {
  const char *source = clean(s);
  if (!color || code) {
    highlight_code(out, source, "");
    return;
  }
  Pattern md = pattern("(?m)(\\x60[^\\x60\\n]+\\x60)|(\\x24{1,2}[^$\\n]+\\x24{1,2}|\\\\[a-zA-Z]+)"
                       "|(^#{1,6} .+|\\*\\*[^*\\n]+\\*\\*)|(^[-*] |\\b\\d+\\b)");
  enum Color palette[] = {BLUE, MINT, GOLD, VIOLET};
  Pattern fence = pattern(CODE_FENCE);
  size_t start = 0, m[6];
  while (find(fence, source, start, m, 3)) {
    tokens(out, slice(source + start, m[0] - start), md, palette);
    fputs(paint(slice(source + m[0], m[4] - m[0]), GREY), out);
    highlight_code(out, slice(source + m[4], m[5] - m[4]), slice(source + m[2], m[3] - m[2]));
    fputs(paint(slice(source + m[5], m[1] - m[5]), GREY), out);
    start = m[1];
  }
  tokens(out, source + start, md, palette);
}
double seconds(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}
static bool active;
void clear_activity(void) {
  if (!active) return;
  fputs("\r\033[2K", stderr);
  fflush(stderr);
  active = false;
}
void activity(const char *stage, size_t received) {
  if (!live) return;
  static double started, last;
  static const char *label;
  double now = seconds();
  if (!started || !stage) started = now;
  if (!stage) stage = "Preparing conversation";
  if (active && label == stage && now - last < .25) return;
  last = now;
  label = stage;
  clear_activity();
  int width = terminal_width() - 1;
  const char *size = received ? format("   %zu bytes received", received) : "";
  const char *line = format("%4.1fs   %s%s", now - started, stage, size);
  fputs(paint(format("%.*s", width, line), GOLD), stderr);
  fflush(stderr);
  active = true;
}

/* Leading entries of Kitty's row/column diacritic table. Each graphics
 * placement occupies ordinary scrollback cells, including in tmux. */
static const unsigned marks[] = {
    0x305,  0x30d,  0x30e,  0x310,  0x312,  0x33d,  0x33e,  0x33f,  0x346,  0x34a,  0x34b,  0x34c,  0x350,
    0x351,  0x352,  0x357,  0x35b,  0x363,  0x364,  0x365,  0x366,  0x367,  0x368,  0x369,  0x36a,  0x36b,
    0x36c,  0x36d,  0x36e,  0x36f,  0x483,  0x484,  0x485,  0x486,  0x487,  0x592,  0x593,  0x594,  0x595,
    0x597,  0x598,  0x599,  0x59c,  0x59d,  0x59e,  0x59f,  0x5a0,  0x5a1,  0x5a8,  0x5a9,  0x5ab,  0x5ac,
    0x5af,  0x5c4,  0x610,  0x611,  0x612,  0x613,  0x614,  0x615,  0x616,  0x617,  0x657,  0x658,  0x659,
    0x65a,  0x65b,  0x65d,  0x65e,  0x6d6,  0x6d7,  0x6d8,  0x6d9,  0x6da,  0x6db,  0x6dc,  0x6df,  0x6e0,
    0x6e1,  0x6e2,  0x6e4,  0x6e7,  0x6e8,  0x6eb,  0x6ec,  0x730,  0x732,  0x733,  0x735,  0x736,  0x73a,
    0x73d,  0x73f,  0x740,  0x741,  0x743,  0x745,  0x747,  0x749,  0x74a,  0x7eb,  0x7ec,  0x7ed,  0x7ee,
    0x7ef,  0x7f0,  0x7f1,  0x7f3,  0x816,  0x817,  0x818,  0x819,  0x81b,  0x81c,  0x81d,  0x81e,  0x81f,
    0x820,  0x821,  0x822,  0x823,  0x825,  0x826,  0x827,  0x829,  0x82a,  0x82b,  0x82c,  0x82d,  0x951,
    0x953,  0x954,  0xf82,  0xf83,  0xf86,  0xf87,  0x135d, 0x135e, 0x135f, 0x17dd, 0x193a, 0x1a17, 0x1a75,
    0x1a76, 0x1a77, 0x1a78, 0x1a79, 0x1a7a, 0x1a7b, 0x1a7c, 0x1b6b, 0x1b6d, 0x1b6e, 0x1b6f, 0x1b70, 0x1b71,
    0x1b72, 0x1b73, 0x1cd0, 0x1cd1, 0x1cd2, 0x1cda, 0x1cdb, 0x1ce0, 0x1dc0, 0x1dc1, 0x1dc3, 0x1dc4, 0x1dc5,
    0x1dc6, 0x1dc7, 0x1dc8, 0x1dc9, 0x1dcb, 0x1dcc, 0x1dd1, 0x1dd2, 0x1dd3, 0x1dd4, 0x1dd5, 0x1dd6, 0x1dd7,
    0x1dd8, 0x1dd9, 0x1dda, 0x1ddb, 0x1ddc, 0x1ddd, 0x1dde, 0x1ddf, 0x1de0, 0x1de1, 0x1de2, 0x1de3, 0x1de4,
    0x1de5, 0x1de6,
};
static bool draw(const char *data, int width) {
  size_t len = strlen(data);
  if (graphics == TEXT || len < 32 || len % 4 || len > 8 * 1024 * 1024 ||
      strspn(data, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") != len)
    return false;
  unsigned char head[25];
  if (EVP_DecodeBlock(head, (const unsigned char *)data, 32) != 24 || memcmp(head, "\x89PNG\r\n\x1a\n", 8))
    return false;
  uint32_t x, y;
  memcpy(&x, head + 16, 4);
  memcpy(&y, head + 20, 4);
  x = ntohl(x);
  y = ntohl(y);
  if (!x || !y) return false;
  if (graphics == ITERM) {
    printf("\033]1337;File=inline=1;width=%d;preserveAspectRatio=1:%s\a\n", width, data);
    return true;
  }
  struct winsize w = {0};
  double aspect = .5;
  if (!ioctl(1, TIOCGWINSZ, &w) && w.ws_row && w.ws_col && w.ws_xpixel && w.ws_ypixel)
    aspect = (double)w.ws_xpixel * w.ws_row / (w.ws_ypixel * (double)w.ws_col);
  double h = ceil(width * aspect * y / x);
  if (h > sizeof marks / sizeof *marks || width > (int)(sizeof marks / sizeof *marks)) return false;
  unsigned id;
  if (RAND_bytes((unsigned char *)&id, sizeof id) != 1) return false;
  id = id % 0xffff00 + 256;
  bool inside = getenv("TMUX") != NULL;
  for (size_t i = 0; i < len; i += 3000) {
    if (inside) fputs("\033Ptmux;\033", stdout);
    fputs("\033_G", stdout);
    if (!i) printf("a=T,U=1,i=%u,f=100,c=%d,r=%d,", id, width, (int)h);
    printf("q=2,m=%d;%.3000s", i + 3000 < len, data + i);
    fputs(inside ? "\033\033\\\033\\" : "\033\\", stdout);
  }
  for (int row = 0; row < (int)h; row++) {
    printf("\033[38;2;%u;%u;%um", id >> 16, (id >> 8) & 255, id & 255);
    for (int col = 0; col < width; col++)
      printf("\xf4\x8e\xbb\xae%lc%lc", (wint_t)marks[row], (wint_t)marks[col]);
    puts("\033[0m");
  }
  return true;
}
static void names(Json list, enum Color c) {
  for (size_t i = 0; i < count(list); i++)
    printf("%s%s", i ? ", " : "", paint(clean(str(at(list, i))), c));
  putchar('\n');
}
static void report(Json check) {
  const char *verdict = text(check, "verdict");
  printf("%s  %s  ", paint("OpenSet", BLUE), paint(clean(verdict), eq(verdict, "FAILED") ? RED : MINT));
  names(get(check, "theorems"), GOLD);
  if (count(get(check, "imports"))) {
    printf("%s ", paint("Mizar   ", BLUE));
    names(get(check, "imports"), VIOLET);
  }
  if (get(check, "error")) puts(paint(clean(text(check, "error")), RED));
}
static void missing_image(const char *markdown, bool wiki) {
  if (wiki) {
    if (graphics != TEXT) fputs("Could not display a section. Open the wiki link to read it.\n", stderr);
    return;
  }
  highlight(stdout, markdown, false);
  putchar('\n');
}
void display(Json result, int width, bool wiki) {
  if (get(result, "warning")) fprintf(stderr, "%s\n", paint(clean(text(result, "warning")), RED));
  Json parts = get(result, "parts");
  if (graphics != TEXT && count(parts)) {
    for (size_t i = 0; i < count(parts); i++) {
      Json p = at(parts, i);
      if (wiki && yes(p, "fallback")) continue;
      if (get(p, "source")) {
        const char *language = text(p, "language");
        if (eq(language, "markdown"))
          highlight(stdout, text(p, "source"), false);
        else
          highlight_code(stdout, clean(text(p, "source")), language);
        putchar('\n');
      } else if (!draw(text(p, "png"), width))
        missing_image(text(p, "markdown"), wiki);
    }
  } else if (get(result, "markdown") && !draw(text(result, "png"), width))
    missing_image(text(result, "markdown"), wiki);
  if (get(result, "source")) {
    highlight(stdout, text(result, "source"), true);
    putchar('\n');
  }
  Json proofs = get(result, "proofs");
  for (size_t i = 0; i < count(proofs); i++) {
    Json row = at(proofs, i);
    printf("%s  ", paint(clean(text(row, "id")), GREY));
    names(get(row, "theorems"), GOLD);
  }
  if (get(result, "verdict")) report(result);
  if (get(result, "check")) report(get(result, "check"));
  fflush(stdout);
}

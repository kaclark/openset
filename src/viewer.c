#define _GNU_SOURCE
#include "viewer.h"
#include <errno.h>
#include <limits.h>
#include <readline/readline.h>
#include <readline/history.h>
#include <signal.h>
#include <unistd.h>

static const char *url, *provider, *error;
static char *font, *session, *question, *markdown, *page_id, *page_title;
static Json answers, link_preview;
static int width;
static int codex_seconds = DEFAULT_CODEX_SECONDS;

static void replace(char **dst, const char *s) {
  char *copy = s ? strdup(s) : NULL;
  free(*dst);
  *dst = copy;
}
static bool problem(const char *message) {
  error = message;
  return false;
}
static Json call(const char *action, Json body) {
  set(body, "action", action);
  set_bool(body, "graphics", graphics != TEXT);
  number(body, "columns", width);
  if (font && !get(body, "font")) set(body, "font", font);
  Json reply = post_json(format("%s/api/harness", url), body, NULL, false, 8 * 1024 * 1024, 32, &error);
  if (!reply) return NULL;
  if (!yes(reply, "ok")) {
    problem(text(reply, "error"));
    return NULL;
  }
  return reply;
}
static Json tool(const char *name, Json args) {
  Json rpc = object(), params = object();
  set(rpc, "jsonrpc", "2.0");
  number(rpc, "id", 1);
  set(rpc, "method", "tools/call");
  set(params, "name", format("openset_%s", name));
  put(params, "arguments", args);
  put(rpc, "params", params);
  Json reply = post_json(format("%s/mcp", url), rpc, NULL, true, 16 * 1024 * 1024, 32, &error);
  if (!reply) return NULL;
  Json result = get(reply, "result"), body = get(result, "structuredContent");
  if (get(reply, "error"))
    problem(text(get(reply, "error"), "message"));
  else if (yes(result, "isError") || !yes(body, "ok"))
    problem(get(body, "error") ? text(body, "error") : text(at(get(result, "content"), 0), "text"));
  else
    return body;
  return NULL;
}

static bool select_font(const char *value, bool show) {
  Json args = object();
  if (value && *value) set(args, "font", value);
  Json info = call("fonts", args);
  if (!info) return false;
  replace(&font, text(info, "font"));
  Json list = get(info, "fonts");
  if (!is(list, json_type_object)) return problem("Missing font catalog");
  if (show) {
    json_object_object_foreach(list, key, family) {
      printf("%s%s%s\n", paint(format("%-23s", clean(key)), BLUE), clean(str(family)),
             eq(font, key) ? "  (current)" : "");
    }
  } else
    puts(paint(clean(text(list, font)), GOLD));
  return true;
}
static void remember(const char *q, const char *md, bool save) {
  replace(&question, q);
  replace(&markdown, md);
  if (save) {
    Json pair = object();
    set(pair, "question", q);
    set(pair, "markdown", md);
    add(answers, pair);
  }
}
/* Fetch only more graphics. Never replay a model turn, proof, or wiki write
 * to continue displaying an answer. Keep the full text even if a page fails. */
static void display_reply(Json result, const char *id) {
  display(result, width, id != NULL);
  int next = json_object_get_int(get(result, "next_part"));
  while (next > 0 && graphics != TEXT) {
    void *mark = turn_mark();
    Json args = object();
    put(args, "markdown", get(result, "markdown"));
    if (id) set(args, "wiki_id", id);
    number(args, "part", next);
    activity("Typesetting the next sections", 0);
    Json batch = call("render", args);
    clear_activity();
    int cursor = json_object_get_int(get(batch, "next_part"));
    if (!batch || (cursor && cursor <= next)) {
      fprintf(stderr, "Could not load more images (%s). %s\n", error ? clean(error) : "invalid render cursor",
              id ? "Open the wiki link to read the rest." : "Showing the full reply as Markdown.");
      error = NULL;
      if (!id) {
        highlight(stdout, text(result, "markdown"), false);
        putchar('\n');
      }
      release_since(mark);
      break;
    }
    display(batch, width, id != NULL);
    next = cursor;
    release_since(mark);
  }
}
static bool redraw(const char *md, const char *id) {
  if (graphics == TEXT) {
    highlight(stdout, md, false);
    putchar('\n');
    return true;
  }
  Json args = object();
  set(args, "markdown", md);
  if (id) set(args, "wiki_id", id);
  Json reply = call("render", args);
  if (!reply) return false;
  display_reply(reply, id);
  return true;
}
static void clear_preview(void) {
  json_object_put(link_preview);
  link_preview = NULL;
}
static void leave(void) {
  clear_preview();
  replace(&page_id, NULL);
  replace(&page_title, NULL);
}
static void page_link(Json page) {
  const char *path = text(page, "path");
  if (!matches(path, "^/wiki\\.html\\?page=[a-f0-9]{32}\\z")) return;
  const char *address = clean(format("%s%s", url, path));
  if (isatty(1) && matches(address, "^https?://[^\\s]+\\z")) printf("\033]8;;%s\033\\", address);
  printf("%s  %s", paint(clean(text(page, "title")), GOLD), address);
  if (isatty(1)) fputs("\033]8;;\033\\", stdout);
  putchar('\n');
}
static void navigation(Json page) {
  Json links = get(page, "links"), back = get(page, "backlinks");
  if (count(links)) puts(paint("Links to  •  /wiki TITLE", MINT));
  for (size_t i = 0; i < count(links); i++)
    page_link(at(links, i));
  if (count(back)) puts(paint("Linked from", MINT));
  for (size_t i = 0; i < count(back); i++)
    page_link(at(back, i));
}
static bool open_page(const char *value) {
  if (!*value) {
    leave();
    Json index = tool("list_wiki_pages", object());
    if (!index) return false;
    printf("%s/wiki.html\n", clean(url));
    Json pages = get(index, "pages");
    for (size_t i = 0; i < count(pages); i++) {
      Json page = at(pages, i);
      printf("%s  %s\n", paint(clean(text(page, "id")), GREY), paint(clean(text(page, "title")), GOLD));
    }
    return true;
  }
  Json args = object();
  set(args, matches(value, "^[a-f0-9]{32}\\z") ? "id" : "title", value);
  Json page = tool("get_wiki_page", args);
  if (!page) return false;
  page_link(page);
  puts(paint(clean(text(page, "question")), GOLD));
  Json turns = get(page, "followups");
  for (size_t i = 0; i < count(turns); i++)
    printf("  %zu  %s\n", i + 1, paint(clean(text(at(turns, i), "question")), BLUE));
  for (size_t i = 0; i <= count(turns); i++) {
    void *mark = turn_mark();
    Json part = i ? at(turns, i - 1) : page;
    if (i) puts(paint(clean(text(part, "question")), GOLD));
    if (!redraw(text(part, "markdown"), text(page, "id"))) return false;
    release_since(mark);
  }
  navigation(page);
  clear_preview();
  replace(&page_id, text(page, "id"));
  replace(&page_title, text(page, "title"));
  remember(NULL, text(page, "markdown"), false);
  return true;
}
static bool save_page(const char *title) {
  if (page_id && !*title) {
    if (!question) return problem("This page is already published.");
    Json args = object();
    set(args, "id", page_id);
    set(args, "question", question);
    set(args, "markdown", markdown);
    Json page = tool("append_wiki_page", args);
    if (!page) return false;
    printf("Added to ");
    page_link(page);
    return true;
  }
  if (!question || !markdown)
    return problem("Ask a question first. There is no answer to publish in this chat.");
  Json args = object();
  set(args, "question", question);
  set(args, "markdown", markdown);
  if (*title) set(args, "title", title);
  Json page = tool("publish_wiki_page", args);
  if (page) page_link(page);
  return page != NULL;
}
static void show_context(Json reply) {
  Json related = get(reply, "related");
  if (!count(related)) return;
  clear_activity();
  fputs(paint("Wiki context", MINT), stdout);
  for (size_t i = 0; i < count(related); i++)
    printf("  •  %s", clean(text(at(related, i), "title")));
  putchar('\n');
  fflush(stdout);
}
static Json ask(const char *prompt, const char *draft_source) {
  Json args = object();
  set(args, "prompt", prompt);
  const char *wiki_id = draft_source ? draft_source : page_id;
  if (wiki_id)
    set(args, "wiki_id", wiki_id);
  else if (session)
    set(args, "session", session);
  activity(NULL, 0);
  Json result = NULL;
  if (eq(provider, "codex")) {
    Json prepared = call("codex_prompt", args);
    if (!prepared) return NULL;
    show_context(prepared);
    const char *answer = codex_answer(text(prepared, "prompt"), codex_seconds, &error);
    if (!answer) return NULL;
    set(args, "markdown", answer);
    activity(graphics == TEXT ? "OpenSet is checking the reply"
                              : "OpenSet is checking and typesetting the reply", 0);
    result = call("codex_reply", args);
    if (!result && !wiki_id) {
      clear_activity();
      highlight(stdout, answer, false);
      putchar('\n');
      fputs("Answer displayed without OpenSet verification or rendering.\n", stderr);
    }
  } else {
    set(args, "token", env_or("OPENSET_MODEL_ACCESS_TOKEN", ""));
    activity("Waiting for the server model", 0);
    result = call("ask", args);
    if (result) show_context(result);
  }
  clear_activity();
  if (result) {
    if (!page_id && get(result, "session")) replace(&session, text(result, "session"));
    if (!draft_source) remember(prompt, text(result, "markdown"), true);
    display_reply(result, wiki_id);
  }
  return result;
}
static bool followup(const char *prompt) {
  Json reply = ask(prompt, NULL);
  if (!reply || !page_id) return reply != NULL;
  clear_preview();
  return save_page("");
}
static Json link_one(const char *source, const char *from, const char *term, const char *title,
                     const char *target) {
  Json args = object();
  set(args, "id", source);
  set(args, "term", term);
  if (target)
    set(args, "target", target);
  else if (title)
    set(args, "title", title);
  Json linked = tool("link_wiki_term", args);
  if (!linked) return NULL;
  if (yes(linked, "needs_markdown")) {
    printf("Creating a linked page for %s\n", paint(clean(title ? title : term), GOLD));
    Json reply = ask(text(linked, "question"), source);
    if (!reply) return NULL;
    put(args, "markdown", get(reply, "markdown"));
    linked = tool("link_wiki_term", args);
    if (!linked) return NULL;
  }
  printf("Linked from %s to ", clean(from));
  page_link(linked);
  return linked;
}

static bool scan_links(Json preview, Json args, bool outgoing) {
  Json rows = get(preview, "matches"), pages = get(preview, "pages");
  activity(outgoing ? "Checking the article for outgoing links" : "Following links and backlinks", 0);
  do {
    void *mark = turn_mark();
    Json batch = tool(outgoing ? "find_wiki_outlinks" : "find_wiki_links", args);
    if (!batch) return false;
    if (!has(preview, "title")) put(preview, "title", get(batch, "title"));
    if (get(batch, "target")) put(preview, "target", get(batch, "target"));
    Json visited = get(batch, "pages");
    for (size_t i = 0; i < count(visited); i++)
      put(pages, text(at(visited, i), "id"), get(at(visited, i), "title"));
    Json hits = get(batch, "matches");
    for (size_t i = 0; i < count(hits); i++)
      add(rows, at(hits, i));
    if (get(batch, "after"))
      put(args, "after", get(batch, "after"));
    else
      json_object_object_del(args, "after");
    release_since(mark);
  } while (has(args, "after"));
  return true;
}

/* Search for the term throughout the component, then check the destination's
 * own prose against the titles reachable from it. Bare /links only does the latter. */
static bool preview_links(const char *term, const char *title, const char *target) {
  Json preview = object(), rows = array(), pages = object();
  put(preview, "matches", rows);
  put(preview, "pages", pages);
  activity(NULL, 0);
  if (term) {
    Json args = object();
    set(args, "id", page_id);
    set(args, "term", term);
    if (target)
      set(args, "target", target);
    else if (title)
      set(args, "title", title);
    if (!scan_links(preview, args, false)) return false;
    target = has(preview, "target") ? text(preview, "target") : NULL;
  }
  if (target) {
    Json args = object();
    set(args, "id", target);
    if (!scan_links(preview, args, true)) return false;
  }
  clear_activity();
  size_t scanned = json_object_object_length(pages), shown = 0;
  printf("Searched %zu connected page%s via links and backlinks.\n", scanned, scanned == 1 ? "" : "s");
  json_object_object_foreach(pages, id, name) {
    (void)id;
    if (shown == 8) {
      printf("  +%zu more", scanned - shown);
      break;
    }
    printf("%s%s", shown++ ? "  •  " : "  ", clean(str(name)));
  }
  if (shown) putchar('\n');
  const char *article = clean(text(preview, "title"));
  printf("%s  •  %s\n", paint(article, GOLD),
         term ? (target ? "Incoming and outgoing links" : "Incoming links") : "Outgoing links");
  if (!count(rows)) {
    puts("No additional links found.");
    return true;
  }
  link_preview = json_object_get(preview);
  for (size_t i = 0; i < count(rows); i++) {
    Json row = at(rows, i);
    int n = json_object_get_int(get(row, "occurrences"));
    const char *dest = has(row, "target_title") ? clean(text(row, "target_title")) : article;
    printf("  %zu  %s -> %s   “%s”   %d occurrence%s%s\n     %s\n", i + 1,
           paint(clean(text(row, "title")), BLUE), paint(dest, GOLD),
           paint(clean(text(row, "term")), MINT), n, n == 1 ? "" : "s",
           yes(row, "shortened") ? "   (possible short form)" : "", clean(text(row, "excerpt")));
  }
  puts("Use /link-add 1 or /link-add all to link the selected phrases throughout those pages.");
  return true;
}

static bool link_term(const char *value, bool preview_only) {
  if (!page_id) return problem("Open a wiki page first with /wiki TITLE.");
  clear_preview();
  if (preview_only && !*value) return preview_links(NULL, NULL, page_id);
  const char *arrow = strstr(value, "->");
  const char *term = arrow ? trim(slice(value, arrow - value)) : value;
  const char *title = arrow ? trim(arrow + 2) : NULL;
  if (!*term || (title && !*title)) return problem("Use /link TERM or /link TERM -> TITLE.");
  const char *target = NULL;
  if (!preview_only) {
    Json linked = link_one(page_id, page_title, term, title, NULL);
    if (linked)
      target = text(linked, "id");
    else {
      if (!error || strncmp(error, "Term not found", 14)) return false;
      puts(paint(clean(error), RED));
      error = NULL;
    }
  }
  return preview_links(term, title, target);
}

static bool accept_links(const char *selection) {
  if (!link_preview) return problem("Use /links or /links TERM to preview connected pages first.");
  Json rows = get(link_preview, "matches");
  bool *chosen = alloc_bytes(count(rows) * sizeof *chosen);
  const char *usage = "Choose numbers from the preview, e.g. /link-add 1 2 or /link-add all.";
  if (eq(selection, "all")) {
    for (size_t i = 0; i < count(rows); i++)
      chosen[i] = true;
  } else {
    char *list = slice(selection, strlen(selection)), *token;
    bool any = false;
    while ((token = strsep(&list, " ,\t"))) {
      if (!*token) continue;
      char *end;
      unsigned long i = strtoul(token, &end, 10);
      if (*end || !i || i > count(rows)) return problem(usage);
      chosen[i - 1] = true;
      any = true;
    }
    if (!any) return problem(usage);
  }
  /* Incoming suggestions share a destination, possibly created on the
   * first save. Each outgoing suggestion has its own existing destination. */
  bool created = false;
  for (size_t i = 0; i < count(rows); i++) {
    if (!chosen[i]) continue;
    void *mark = turn_mark();
    Json row = at(rows, i);
    Json dest = has(row, "target") ? row : link_preview;
    Json linked = link_one(text(row, "id"), text(row, "title"), text(row, "term"), text(link_preview, "title"),
                           has(dest, "target") ? text(dest, "target") : NULL);
    if (!linked) return false;
    if (!has(dest, "target")) {
      put(link_preview, "target", get(linked, "id"));
      created = true;
    }
    release_since(mark);
  }
  const char *target = created ? trim(text(link_preview, "target")) : NULL;
  clear_preview();
  return !created || preview_links(NULL, NULL, target);
}
static bool history_command(const char *value) {
  if (!*value) {
    if (!count(answers)) puts("No answers yet. Ask a question first.");
    for (size_t i = 0; i < count(answers); i++)
      printf("%3zu  %s\n", i + 1, clean(text(at(answers, i), "question")));
    if (count(answers)) puts("Use /history N to redraw an answer.");
    return true;
  }
  char *end = NULL;
  unsigned long index = strtoul(value, &end, 10);
  if (*end || !index || index > count(answers)) return problem("Choose an answer number from /history.");
  Json pair = at(answers, index - 1);
  leave();
  remember(text(pair, "question"), text(pair, "markdown"), false);
  puts(paint(clean(question), GOLD));
  return redraw(markdown, NULL);
}
static bool command(const char *action, const char *value) {
  width = columns();
  if (eq(action, "new")) {
    leave();
    replace(&session, NULL);
    remember(NULL, NULL, false);
    json_object_put(answers);
    answers = json_object_new_array();
    clear_history();
    return true;
  }
  if (eq(action, "leave")) {
    leave();
    puts("Back in chat.");
    return true;
  }
  if (eq(action, "history")) return history_command(value);
  if (eq(action, "wiki")) {
    if (!open_page(value)) {
      leave();
      return false;
    }
    return true;
  }
  if (eq(action, "link") || eq(action, "links")) return link_term(value, eq(action, "links"));
  if (eq(action, "link-add")) return accept_links(value);
  if (eq(action, "save")) return save_page(value);
  if (eq(action, "ask")) return followup(value);
  if (eq(action, "font") || eq(action, "fonts")) {
    bool show = eq(action, "fonts") || !*value;
    if (!select_font(show ? font : value, show)) return false;
    if (show) return true;
    if (graphics == TEXT) {
      puts("Text mode uses your terminal font.");
      return true;
    }
    if (page_id) return open_page(page_id);
    return !markdown || redraw(markdown, NULL);
  }
  Json args = object();
  if (eq(action, "check") || eq(action, "upload") || eq(action, "render")) {
    const char *path = !strncmp(value, "~/", 2) ? format("%s/%s", env_or("HOME", ""), value + 2) : value;
    int limit = eq(action, "render") ? MARKDOWN_LIMIT : 32768;
    const char *source = read_text(path, limit);
    if (!source) return problem(format("Cannot read input. Choose a file up to %d bytes.", limit));
    set(args, eq(action, "render") ? "markdown" : "source", source);
  } else if (eq(action, "get"))
    set(args, "id", value);
  else if (!eq(action, "list") && !eq(action, "binary") && !eq(action, "ford") && !eq(action, "demo"))
    return problem("Unknown command. Use /wiki, /link, /leave, /history, /new or /quit.");
  Json result = call(action, args);
  if (!result) return false;
  if (get(result, "markdown")) {
    leave();
    remember(NULL, text(result, "markdown"), false);
  }
  display_reply(result, NULL);
  if (eq(action, "upload")) puts(paint(clean(text(result, "id")), BLUE));
  return true;
}

/* Interpret only complete commands entered at the terminal. Neither model
 * output nor article text can trigger a publication. */
#define PLEASE "(?i)^(?:(?:can|could|would) you )?(?:please )?"
#define PERIOD "(?: please)?[.!?]*\\z"
static bool input_line(const char *line, bool interactive) {
  if (*line == '/') {
    const char *space = strchr(line, ' ');
    return command(space ? slice(line + 1, space - line - 1) : line + 1, space ? trim(space) : "");
  }
  if (matches(line, PLEASE "(?:save|publish|add|post) (?:this|that|it|the (?:last|previous))"
                           "(?: (?:explanation|answer|response|reply))? (?:to|on|in|into) (?:(?:the|our|my) "
                           ")?(?:openset )?wiki" PERIOD))
    return command("save", "");
  char *title = capture(line, PLEASE "(?:pull up|open|show(?: me)?|read|bring up|find) (?:the )?(?:openset "
                                     ")?wiki(?: page)? (?:for |on |about )?[\"“]?(.+?)[\"”]?" PERIOD);
  if (title) return command("wiki", title);
  char *term = capture(
      line, PLEASE
      "(?:let['’]?s )?(?:start|create|make) (?:a )?new wiki page (?:for|on|about) "
      "[\"“]?(.+?)[\"”]?,? and (?:to )?link (?:every (?:instance|occurrence)|all (?:instances|occurrences)) "
      "of [\"“]?\\1[\"”]? (?:in|on) (?:this|the current) (?:wiki )?page to (?:that|the|this|it)(?: new)?(?: "
      "wiki)?(?: page)?" PERIOD);
  if (term) return command("link", term);
  if (matches(line, PLEASE "(?:let['’]?s )?(?:start|create|make) (?:a )?new wiki page .*\\blink\\b"))
    return problem("Use /link TERM to create or reuse a page and link every occurrence.");
  if (interactive) add_history(line);
  return command("ask", line);
}
static int finish_command(bool ok) {
  clear_activity();
  if (!ok) fprintf(stderr, "%s\n", paint(clean(error && *error ? error : "OpenSet request failed"), RED));
  error = NULL;
  release_turn();
  return ok ? 0 : 1;
}
static void usage(void) {
  puts("Usage: ./openset [--url URL] [--graphics auto|kitty|iterm|text] [--font NAME]\n"
       "                 [--provider codex|server] [--codex-timeout SECONDS]\n"
       "                 [--ask QUESTION | --wiki [ID|TITLE] |\n"
       "                  --demo | --ford | --binary | --list-fonts | --render FILE |\n"
       "                  --check FILE | --upload FILE | --list | --get ID]\n"
       "Run without an action to ask questions or pipe Markdown on stdin.\n"
       "Local Codex timeout defaults to 3600 seconds. Set OPENSET_CODEX_TIMEOUT or --codex-timeout.");
}
static int interact(void) {
  puts(paint("OpenSet   /binary  /demo  /ford  /fonts  /font NAME  /list  /get ID  /check FILE  /upload FILE "
             " /render FILE  /quit",
             BLUE));
  printf("Ask via %s. /history [N] recalls answers. /save [TITLE] publishes. /wiki [TITLE] reads. /new "
         "starts over.\n",
         provider);
  while (true) {
    if (page_id)
      printf("%s\n", paint(format("Shared wiki • %s   Questions append here. /link TERM   /links [TERM]   "
                                  "/leave for private chat",
                                  clean(page_title)),
                           GOLD));
    char *raw = readline(color ? "\001\033[38;2;136;228;205m\002openset> \001\033[0m\002" : "openset> ");
    if (!raw) {
      putchar('\n');
      break;
    }
    char *line = trim(raw);
    free(raw);
    if (eq(line, "/exit") || eq(line, "/quit")) break;
    finish_command(!*line || input_line(line, true));
  }
  return 0;
}
int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  url = env_or("OPENSET_URL", "http://127.0.0.1:7980");
  provider = env_or("OPENSET_PROVIDER", "codex");
  const char *timeout = getenv("OPENSET_CODEX_TIMEOUT");
  const char *mode = "auto", *selection = env_or("OPENSET_FONT", NULL), *action = NULL, *value = "";
  for (int i = 1; i < argc; i++) {
    const char *arg = argv[i];
    if (eq(arg, "--help") || eq(arg, "-h")) {
      usage();
      return 0;
    }
    if (strncmp(arg, "--", 2)) {
      usage();
      return 2;
    }
    arg += 2;
    if (eq(arg, "url") || eq(arg, "graphics") || eq(arg, "font") || eq(arg, "provider") ||
        eq(arg, "codex-timeout")) {
      if (++i >= argc) {
        usage();
        return 2;
      }
      if (eq(arg, "url"))
        url = argv[i];
      else if (eq(arg, "graphics"))
        mode = argv[i];
      else if (eq(arg, "font"))
        selection = argv[i];
      else if (eq(arg, "codex-timeout"))
        timeout = argv[i];
      else
        provider = argv[i];
    } else {
      if (action) {
        usage();
        return 2;
      }
      action = eq(arg, "list-fonts") ? "fonts" : arg;
      if (eq(arg, "get") || eq(arg, "render") || eq(arg, "ask") || eq(arg, "check") || eq(arg, "upload") ||
          (eq(arg, "wiki") && i + 1 < argc && strncmp(argv[i + 1], "--", 2))) {
        if (++i >= argc) {
          usage();
          return 2;
        }
        value = argv[i];
      } else if (!eq(arg, "wiki") && !eq(arg, "binary") && !eq(arg, "demo") && !eq(arg, "ford") &&
                 !eq(arg, "list") && !eq(action, "fonts")) {
        usage();
        return 2;
      }
    }
  }
  if (timeout) {
    char *end;
    errno = 0;
    long duration = strtol(timeout, &end, 10);
    if (errno || *end || duration < 1 || duration > INT_MAX) {
      fputs("Codex timeout must be a positive number of seconds.\n", stderr);
      return 2;
    }
    codex_seconds = (int)duration;
  }
  if ((!eq(mode, "auto") && !eq(mode, "kitty") && !eq(mode, "text") && !eq(mode, "iterm")) ||
      (!eq(provider, "server") && !eq(provider, "codex"))) {
    usage();
    return 2;
  }
  size_t n = strlen(url);
  while (n && url[n - 1] == '/')
    n--;
  char *base = strndup(url, n);
  url = base;
  setup_terminal(mode);
  answers = json_object_new_array();
  replace(&font, selection);
  int rc = 0;
  if (action)
    rc = finish_command(eq(action, "ask") ? input_line(value, false) : command(action, value));
  else if (!isatty(0))
    rc = finish_command(command("render", "-"));
  else
    rc = interact();
  json_object_put(answers);
  clear_history();
  leave();
  free(font);
  free(session);
  free(question);
  free(markdown);
  free(base);
  release_turn();
  return rc;
}

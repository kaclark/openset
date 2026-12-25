#define _GNU_SOURCE
#include "harness.h"
#include <ctype.h>

static void schema(void) {
  execute("CREATE TABLE IF NOT EXISTS wiki_pages(id TEXT PRIMARY KEY,title TEXT NOT NULL,"
          "question TEXT NOT NULL,markdown TEXT NOT NULL,created INTEGER NOT NULL);"
          "CREATE TABLE IF NOT EXISTS wiki_followups(page TEXT REFERENCES wiki_pages(id),"
          "id TEXT NOT NULL,question TEXT NOT NULL,markdown TEXT NOT NULL,created INTEGER NOT NULL,PRIMARY "
          "KEY(page,id));"
          "CREATE TABLE IF NOT EXISTS wiki_links(page TEXT REFERENCES wiki_pages(id),"
          "term TEXT COLLATE NOCASE NOT NULL,target TEXT REFERENCES wiki_pages(id),PRIMARY KEY(page,term));"
          "CREATE INDEX IF NOT EXISTS wiki_links_target ON wiki_links(target);");
}
static const char *validate_id(const char *id) {
  if (!matches(id, "^[a-f0-9]{32}\\z")) fail("Invalid wiki page ID");
  return id;
}
static const char *resolve(const char *title) {
  sqlite3_stmt *stmt = query("SELECT id FROM wiki_pages WHERE title=? COLLATE NOCASE LIMIT 2", title);
  if (!next_row(stmt)) return NULL;
  const char *id = column(stmt, 0);
  if (next_row(stmt)) fail("Several pages have this title. Choose a page ID from /wiki.");
  return id;
}
static Json summary(sqlite3_stmt *stmt) {
  Json row = object();
  set(row, "id", column(stmt, 0));
  set(row, "title", column(stmt, 1));
  number(row, "created", sqlite3_column_int64(stmt, 2));
  set(row, "path", format("/wiki.html?page=%s", text(row, "id")));
  return row;
}
static Json load(const char *id, bool full) {
  sqlite3_stmt *stmt =
      query("SELECT id,title,created,question,markdown FROM wiki_pages WHERE id=?", validate_id(id));
  if (!next_row(stmt)) fail("Unknown wiki page. Use /wiki to list titles.");
  Json row = summary(stmt);
  if (full) {
    set(row, "question", column(stmt, 3));
    set(row, "markdown", column(stmt, 4));
  }
  sqlite3_finalize(stmt);
  if (!full) return row;
  Json replies = array(), links = array(), back = array();
  stmt = query("SELECT id,question,markdown,created FROM wiki_followups WHERE page=? ORDER BY rowid", id);
  while (next_row(stmt)) {
    Json turn = object();
    set(turn, "id", column(stmt, 0));
    set(turn, "question", column(stmt, 1));
    set(turn, "markdown", column(stmt, 2));
    number(turn, "created", sqlite3_column_int64(stmt, 3));
    add(replies, turn);
  }
  stmt = query("SELECT p.id,p.title,p.created,l.term FROM wiki_links l JOIN wiki_pages p ON p.id=l.target "
               "WHERE l.page=? ORDER BY length(l.term) DESC,l.rowid",
               id);
  while (next_row(stmt)) {
    Json link = summary(stmt);
    set(link, "term", column(stmt, 3));
    add(links, link);
  }
  stmt = query("SELECT DISTINCT p.id,p.title,p.created FROM wiki_links l JOIN wiki_pages p ON p.id=l.page "
               "WHERE l.target=? LIMIT 100",
               id);
  while (next_row(stmt))
    add(back, summary(stmt));
  if (count(links)) put(row, "links", links);
  if (count(back)) put(row, "backlinks", back);
  if (count(replies)) put(row, "followups", replies);
  return row;
}
Json page_by_id(const char *id) {
  schema();
  return load(id, true);
}

/* Both link discovery and prompt preparation traverse the same graph.
 * UNION deduplicates cycles and distinct paths to a single article. */
#define CONNECTED "WITH RECURSIVE connected(id) AS (VALUES(?1)" \
                  " UNION SELECT l.target FROM wiki_links l JOIN connected c ON l.page=c.id" \
                  " UNION SELECT l.page FROM wiki_links l JOIN connected c ON l.target=c.id) "

enum { CONTEXT_PAGES = 8, PASSAGE_BYTES = 2200, SEARCH_WORDS = 12 };

typedef struct {
  Pattern words[SEARCH_WORDS];
  int weights[SEARCH_WORDS], n;
} Search;

static Search search_terms(const char *task) {
  Search search = {0};
  /* Weight the subject of a new article more than its source title. */
  const char *topic = capture(task, "^What does (.+?) mean in the context of ");
  if (topic && !strchr(topic, '\\')) {
    search.words[0] = pattern(format("(?i)\\Q%s\\E", topic));
    search.weights[search.n++] = 8;
  }
  Pattern word = pattern("(?i)\\b(?!(?:what|does|mean|the|context|and|how|for|this|that|from|with|can|are|"
                         "why|about|explain|please)\\b)[\\p{L}\\p{N}]{3,48}\\b");
  size_t m[2], offset = 0;
  Json seen = object();
  while (search.n < SEARCH_WORDS && find(word, task, offset, m, 1)) {
    offset = m[1];
    const char *key = slice(task + m[0], m[1] - m[0]);
    if (has(seen, key)) continue;
    set_bool(seen, key, true);
    search.words[search.n] = pattern(format("(?i)\\b%s\\b", key));
    search.weights[search.n++] = 1;
  }
  return search;
}

static int relevance(Search *search, const char *text) {
  int score = 0;
  for (int i = 0; i < search->n; i++)
    if (find(search->words[i], text, 0, NULL, 0)) score += search->weights[i];
  return score;
}

/* Prefer complete sections and paragraphs. Only split a paragraph if it
 * exceeds the budget on its own, always at a UTF-8 character boundary. */
static const char *passage_end(const char *s) {
  const char *heading = strstr(s, "\n#");
  if (heading && heading - s <= PASSAGE_BYTES) return heading;
  if (strlen(s) <= PASSAGE_BYTES) return s + strlen(s);
  const char *end = s + PASSAGE_BYTES;
  for (const char *p = end; p > s; p--)
    if (p[-1] == '\n' && *p == '\n') return p;
  while ((*end & 0xc0) == 0x80)
    end--;
  return end;
}

Json wiki_context(const char *id, const char *task) {
  Search search = search_terms(task);
  Json related = array();
  int scores[CONTEXT_PAGES];
  sqlite3_stmt *pages = query(CONNECTED
      "SELECT p.id,p.title,EXISTS(SELECT 1 FROM wiki_links WHERE (page=?1 AND target=p.id)"
      " OR (target=?1 AND page=p.id)) FROM connected c JOIN wiki_pages p ON c.id=p.id"
      " WHERE p.id<>?1 ORDER BY p.id", id);
  while (next_row(pages)) {
    void *mark = turn_mark();
    const char *other = column(pages, 0), *title = column(pages, 1), *excerpt = NULL;
    int best = -1;
    sqlite3_stmt *entries = query("SELECT markdown FROM wiki_pages WHERE id=?1 UNION ALL "
                                  "SELECT markdown FROM wiki_followups WHERE page=?1", other);
    while (next_row(entries)) {
      const char *s = column(entries, 0);
      while (*s) {
        const char *end = passage_end(s);
        const char *part = slice(s, end - s);
        int score = relevance(&search, part);
        if (score > best) {
          best = score;
          excerpt = part;
        }
        s = end + strspn(end, "\r\n");
      }
    }
    /* Direct neighbors win ties. Keep one passage per page, even if many
     * follow-ups match, and release rejected content before the next page. */
    int score = 2 * (best + relevance(&search, title)) + sqlite3_column_int(pages, 2);
    size_t pos = 0;
    while (pos < count(related) && scores[pos] >= score) pos++;
    if (excerpt && pos < CONTEXT_PAGES) {
      Json ref = object();
      set(ref, "id", other);
      set(ref, "title", title);
      set(ref, "excerpt", excerpt);
      size_t last = count(related) < CONTEXT_PAGES ? count(related) : CONTEXT_PAGES - 1;
      for (size_t i = last; i > pos; i--) {
        scores[i] = scores[i - 1];
        json_object_array_put_idx(related, i, json_object_get(at(related, i - 1)));
      }
      scores[pos] = score;
      json_object_array_put_idx(related, pos, json_object_get(ref));
    }
    release_since(mark);
  }
  return related;
}

static char *label(const char *s) {
  char *result = alloc_bytes(strlen(s) + 1), *p = result;
  for (; *s; s++) {
    if (isspace((unsigned char)*s)) {
      if (p > result && p[-1] != ' ') *p++ = ' ';
    } else
      *p++ = *s;
  }
  if (p > result && p[-1] == ' ') --p;
  *p = 0;
  if (!*result || matches(result, "[\\p{Cc}\\p{Cf}]")) fail("Invalid wiki title");
  return result;
}
static const char *publish(const char *question, const char *markdown, const char *title) {
  if (!title) {
    title = capture(markdown, "(?m)^#{1,3}\\h+(?:\\d+[.)]\\h+)?(.+)$");
    if (!title) title = question;
    size_t n = strlen(title);
    if (n > 160) {
      n = 160;
      while ((title[n] & 0xc0) == 0x80)
        --n;
      title = slice(title, n);
    }
  }
  const char *id = digest(question, markdown);
  next_row(query("INSERT INTO wiki_pages VALUES(?,?,?,?,unixepoch()) ON CONFLICT(id) DO NOTHING", id,
                 label(title), question, markdown));
  return id;
}

/* Transform only Pandoc prose. Do not edit the source or descend into math,
 * code, media, link targets or attributes. Treat adjacent words as a run so
 * a technical phrase can span spaces and soft line breaks. */
typedef struct {
  Pattern match;
  Json link;
  int hits;
  bool ambiguous;
  char excerpt[352];
  char spelling[121];
} Term;

static void record_hit(Term *term, const char *s, size_t begin, size_t end) {
  /* Suppress a suggested adjective if even one use appears to modify a
   * different noun, e.g. "analytic structure". A name ending in a capital
   * variable (Lambert W) can stand on its own before a verb. */
  if (yes(term->link, "shortened") && !matches(text(term->link, "term"), " [A-Z]$") &&
      matches(s + end, "(?i)^ (?!on\\b|at\\b|in\\b|and\\b|or\\b|if\\b|for\\b|near\\b)\\p{L}"))
    term->ambiguous = true;
  if (term->hits++) return;
  size_t left = begin > 100 ? begin - 100 : 0, right = end + 100;
  if (right > strlen(s)) right = strlen(s);
  while ((s[left] & 0xc0) == 0x80)
    left++;
  while ((s[right] & 0xc0) == 0x80)
    right--;
  snprintf(term->excerpt, sizeof term->excerpt, "%s%.*s%s", left ? "..." : "", (int)(right - left), s + left,
           s[right] ? "..." : "");
  if (end - begin < sizeof term->spelling)
    snprintf(term->spelling, sizeof term->spelling, "%.*s", (int)(end - begin), s + begin);
}
static Json inline_node(const char *type, Json contents) {
  Json node = object();
  set(node, "t", type);
  if (contents) put(node, "c", contents);
  return node;
}
static void words(Json out, const char *s, size_t len) {
  for (size_t i = 0; i < len;) {
    if (s[i] == ' ') {
      add(out, inline_node("Space", NULL));
      i++;
      continue;
    }
    size_t start = i;
    while (i < len && s[i] != ' ')
      ++i;
    add(out, inline_node("Str", string(slice(s + start, i - start))));
  }
}
static void link_run(Json out, const char *s, Term *terms, size_t n, bool web) {
  size_t start = 0, len = strlen(s);
  while (start < len) {
    size_t begin = len, end = len, which = n;
    for (size_t k = 0; k < n; k++) {
      size_t m[2];
      if (!find(terms[k].match, s, start, m, 1)) continue;
      /* Existing links precede probes and cannot be displaced by them. */
      if (which < n && has(terms[which].link, "id") && !has(terms[k].link, "id") && m[1] > begin) continue;
      if (m[0] < begin || (m[0] == begin && m[1] > end)) {
        begin = m[0];
        end = m[1];
        which = k;
      }
    }
    words(out, s + start, begin - start);
    if (which == n) break;
    Json content = array();
    words(content, s + begin, end - begin);
    if (web) {
      Json body = array(), target = array();
      add(body, parse("[\"\",[],[]]"));
      add(body, content);
      add(target, get(terms[which].link, "path"));
      add(target, get(terms[which].link, "title"));
      add(body, target);
      add(out, inline_node("Link", body));
    } else
      add(out, inline_node("Underline", content));
    record_hit(&terms[which], s, begin, end);
    start = end;
  }
}
static const char *word(Json item) {
  const char *tag = text(item, "t");
  if (eq(tag, "Str")) return text(item, "c");
  return eq(tag, "SoftBreak") || eq(tag, "Space") ? " " : NULL;
}
static Json transform(Json node, Term *terms, size_t n, bool web) {
  if (is(node, json_type_array)) {
    Json out = array();
    for (size_t i = 0; i < count(node);) {
      if (!n || !word(at(node, i))) {
        add(out, transform(at(node, i++), terms, n, web));
        continue;
      }
      size_t j = i, len = 0;
      while (j < count(node) && word(at(node, j))) {
        len += strlen(word(at(node, j)));
        j++;
      }
      char *s = alloc_bytes(len + 1), *p = s;
      while (i < j)
        p = stpcpy(p, word(at(node, i++)));
      link_run(out, s, terms, n, web);
    }
    return out;
  }
  const char *tag = text(node, "t");
  /* Pandoc keeps hashes in raw inline code. Let its Typst writer escape
   * names like Array#sort as literal text before checking compiler calls. */
  if (!web && eq(tag, "Code") && strchr(str(at(get(node, "c"), 1)), '#'))
    return inline_node("Str", at(get(node, "c"), 1));
  if (!*tag || eq(tag, "Link") || eq(tag, "Image") || eq(tag, "Math") || eq(tag, "Code") ||
      eq(tag, "CodeBlock") || eq(tag, "RawInline") || eq(tag, "RawBlock"))
    return node;
  Json c = get(node, "c");
  if (is(c, json_type_array)) put(node, "c", transform(c, terms, n, web));
  return node;
}
static Term *compile_links(Json links) {
  size_t n = count(links);
  Term *terms = alloc_bytes(sizeof(Term) * n);
  for (size_t i = 0; i < n; i++) {
    terms[i].link = at(links, i);
    terms[i].match = pattern(format("(?i)(?<!\\w)\\Q%s\\E(?!\\w)", text(terms[i].link, "term")));
  }
  return terms;
}
char *linked_markup(const char *markdown, Json links, bool web) {
  bool inline_hash = !web && strchr(markdown, '#') && strchr(markdown, '`');
  if (!count(links) && !inline_hash) return pandoc(markdown, MARKDOWN, web ? "html5" : "typst");
  Json doc = parse(pandoc(markdown, MARKDOWN, "json"));
  if (!doc) return NULL;
  put(doc, "blocks", transform(get(doc, "blocks"), compile_links(links), count(links), web));
  return pandoc(encode(doc), "json", web ? "html5" : "typst");
}

/* Use exactly the same parser and overlap rules for previews and writes. */
static Term *inspect_prose(Json page, Json links) {
  Json turns = get(page, "followups");
  Term *terms = compile_links(links);
  for (size_t i = 0; i <= count(turns); i++) {
    Json entry = i ? at(turns, i - 1) : page;
    void *mark = turn_mark();
    Json doc = parse(pandoc(text(entry, "markdown"), MARKDOWN, "json"));
    if (!doc) fail(format("Pandoc could not inspect %s", text(page, "title")));
    transform(get(doc, "blocks"), terms, count(links), false);
    release_since(mark);
  }
  return terms;
}

/* Only available to a local operator, never through the shared HTTP API.
 * Keep the public ID, questions and edges stable. Archive the previous text
 * atomically and reject edits based on stale copies of the page. */
Json revise_wiki(Json request) {
  const char *id = validate_id(field(request, "id", 32));
  const char *previous = field(request, "previous", MARKDOWN_LIMIT), *md = field(request, "markdown", MARKDOWN_LIMIT);
  Json page = page_by_id(id), links = get(page, "links");
  if (eq(text(page, "markdown"), md)) return load(id, false);
  if (!eq(text(page, "markdown"), previous)) fail("Wiki article has changed. Read it again before revising.");
  set(page, "markdown", md);
  if (count(links)) {
    Term *terms = inspect_prose(page, links);
    for (size_t i = 0; i < count(links); i++)
      if (!terms[i].hits) fail(format("Revision would orphan the link for %s", text(at(links, i), "term")));
  }
  execute("BEGIN IMMEDIATE");
  Json current = load(id, true);
  if (!eq(text(current, "markdown"), previous) || count(get(current, "links")) != count(links))
    fail("Wiki article or links changed while preparing the revision");
  execute("CREATE TABLE IF NOT EXISTS wiki_revisions(page TEXT REFERENCES wiki_pages(id),"
          "markdown TEXT NOT NULL,archived INTEGER NOT NULL)");
  next_row(query("INSERT INTO wiki_revisions VALUES(?,?,unixepoch())", id, previous));
  next_row(query("UPDATE wiki_pages SET markdown=? WHERE id=?", md, id));
  execute("COMMIT");
  return load(id, false);
}

static const char *technical_term(Json request) {
  char *term = label(field(request, "term", 120));
  if (strchr(term, '\\') || !matches(term, "[\\p{L}\\p{N}]")) fail("Invalid technical term");
  if (has(request, "target") && has(request, "title")) fail("Specify either the destination title or its ID");
  return term;
}

static const char *destination_title(Json request, const char *term) {
  if (has(request, "title")) return label(field(request, "title", 160));
  char *title = label(term);
  title[0] = toupper((unsigned char)title[0]);
  return title;
}

static Json link_term(Json request, const char *id) {
  const char *term = technical_term(request);
  const char *title = destination_title(request, term);
  Json source = load(id, true), links = get(source, "links");
  if (!links) links = array();
  const char *target = has(request, "target") ? validate_id(field(request, "target", 32)) : NULL;
  for (size_t i = 0; i < count(links); i++) {
    Json link = at(links, i);
    if (!strcasecmp(text(link, "term"), term)) {
      if ((target && !eq(target, text(link, "id"))) ||
          (has(request, "title") && strcasecmp(title, text(link, "title"))))
        fail("This term is already linked to another page");
      return link;
    }
  }
  if (count(links) >= 64) fail("Page has reached its term limit");
  Json probe = object();
  set(probe, "term", term);
  add(links, probe);
  if (!inspect_prose(source, links)[count(links) - 1].hits)
    fail(format("Term not found in unlinked prose on %s. Check the phrase or use /links TERM.",
                text(source, "title")));
  /* Serialize creation only after Pandoc is done. A retry never replaces a page. */
  execute("BEGIN IMMEDIATE");
  if (!target) target = resolve(title);
  if (!target) {
    const char *question = format("What does %s mean in the context of %s?",
                                  has(request, "title") ? title : term, text(source, "title"));
    if (!has(request, "markdown")) {
      execute("ROLLBACK");
      Json pending = object();
      set_bool(pending, "needs_markdown", true);
      set(pending, "question", question);
      put(pending, "related", wiki_context(id, question));
      return pending;
    }
    target = publish(question, field(request, "markdown", MARKDOWN_LIMIT), title);
  }
  if (eq(target, id)) fail("Cannot link a page to itself");
  Json result = load(target, false);
  next_row(query("INSERT INTO wiki_links VALUES(?,?,?) ON CONFLICT(page,term) DO NOTHING", id, term, target));
  sqlite3_stmt *stmt = query("SELECT target FROM wiki_links WHERE page=? AND term=?", id, term);
  if (!next_row(stmt) || !eq(column(stmt, 0), target)) fail("This term is already linked");
  sqlite3_finalize(stmt);
  execute("COMMIT");
  set(result, "term", term);
  return result;
}

static void variant(Json variants, const char *term, bool shortened) {
  if (!term || !*term || strlen(term) > 120 || strchr(term, '\\')) return;
  for (size_t i = 0; i < count(variants); i++)
    if (!strcasecmp(text(at(variants, i), "term"), term)) return;
  Json item = object();
  set(item, "term", term);
  set_bool(item, "shortened", shortened);
  add(variants, item);
}

/* Suggestions only. A different spelling is never silently applied. */
static Json spellings(const char *term, const char *title) {
  Json variants = array();
  const char *shorter = capture(title, "(?i)^(.+) functions?$");
  variant(variants, title, false);
  if (matches(title, "(?i)[a-z]s$") && !matches(title, "(?i)(?:ss|is|us)$"))
    variant(variants, slice(title, strlen(title) - 1), false);
  else if (matches(title, "(?i)[a-rt-z]$"))
    variant(variants, format("%ss", title), false);
  variant(variants, shorter, true);
  variant(variants, term, false);
  return variants;
}

/* Prefer a full name over its abbreviation for this destination only.
 * A page can mention several different functions in one paragraph. */
static bool has_full_name(Term *terms, size_t n, const char *target) {
  for (size_t i = 0; i < n; i++) {
    Json link = terms[i].link;
    if (has(link, "id")) {
      if (target && eq(target, text(link, "id"))) return true;
    } else if (terms[i].hits && !yes(link, "shortened") &&
               (!has(link, "target") || (target && eq(text(link, "target"), target))))
      return true;
  }
  return false;
}

static void suggest_on_page(Json results, Json page, Json variants, const char *target) {
  Json links = get(page, "links"), probes = array();
  if (count(links) >= 64) return;
  for (size_t i = 0; i < count(links); i++)
    add(probes, at(links, i));
  for (size_t i = 0; i < count(variants); i++) {
    Json candidate = at(variants, i);
    bool used = false;
    for (size_t j = 0; j < count(links); j++)
      if (!strcasecmp(text(at(links, j), "term"), text(candidate, "term"))) used = true;
    if (!used) add(probes, candidate);
  }
  if (count(probes) == count(links)) return;
  Term *terms = inspect_prose(page, probes);
  for (size_t i = count(links); i < count(probes); i++) {
    Term *t = &terms[i];
    bool shortened = yes(t->link, "shortened");
    const char *dest = has(t->link, "target") ? text(t->link, "target") : target;
    if (!t->hits || t->ambiguous || (shortened && has_full_name(terms, count(probes), dest))) continue;
    Json match = object();
    put(match, "id", get(page, "id"));
    put(match, "title", get(page, "title"));
    if (has(t->link, "target")) {
      put(match, "target", get(t->link, "target"));
      put(match, "target_title", get(t->link, "target_title"));
    }
    set(match, "term", *t->spelling ? t->spelling : text(t->link, "term"));
    set(match, "excerpt", t->excerpt);
    number(match, "occurrences", t->hits);
    set_bool(match, "shortened", shortened);
    add(results, match);
  }
}

static Json find_links(Json request, const char *id, bool outgoing) {
  const char *after = has(request, "after") ? validate_id(field(request, "after", 32)) : "";
  Json result = object(), suggestions = array(), pages = array(), variants = array();
  Json origin = load(id, outgoing);
  const char *target = NULL;
  if (outgoing) {
    put(result, "title", get(origin, "title"));
  } else {
    const char *term = technical_term(request);
    const char *title = destination_title(request, term);
    target = has(request, "target") ? validate_id(field(request, "target", 32)) : resolve(title);
    if (target) {
      title = text(load(target, false), "title");
      set(result, "target", target);
    }
    set(result, "title", title);
    variants = spellings(term, title);
  }
  sqlite3_stmt *stmt = query(CONNECTED "SELECT p.id,p.title FROM connected c JOIN wiki_pages p ON p.id=c.id"
                             " WHERE p.id>?2 ORDER BY p.id LIMIT 17",
                             id, after);
  const char *last = NULL;
  while (next_row(stmt)) {
    if (count(pages) == 16) {
      set(result, "after", last);
      sqlite3_finalize(stmt);
      break;
    }
    last = column(stmt, 0);
    const char *name = column(stmt, 1);
    Json page = object();
    set(page, "id", last);
    set(page, "title", name);
    add(pages, page);
    if (outgoing) {
      if (eq(last, id)) continue;
      Json names = spellings(name, name);
      for (size_t i = 0; i < count(names); i++) {
        Json candidate = at(names, i);
        put(candidate, "target", get(page, "id"));
        put(candidate, "target_title", get(page, "title"));
        add(variants, candidate);
      }
    } else if (!target || !eq(last, target)) {
      void *mark = turn_mark();
      suggest_on_page(suggestions, load(last, true), variants, target);
      release_since(mark);
    }
  }
  /* Parse each answer just once for all destination titles in this batch. */
  if (outgoing) suggest_on_page(suggestions, origin, variants, NULL);
  put(result, "matches", suggestions);
  put(result, "pages", pages);
  number(result, "scanned", count(pages));
  return result;
}

Json wiki(Json request, const char *action) {
  schema();
  if (eq(action, "wiki_list")) {
    const char *q = has(request, "query") ? trim(field(request, "query", 120)) : "";
    sqlite3_stmt *stmt = query("SELECT id,title,created FROM wiki_pages p WHERE "
                               "instr(lower(title||char(10)||question||char(10)||markdown),lower(?1))"
                               " OR EXISTS(SELECT 1 FROM wiki_followups f WHERE f.page=p.id AND "
                               "instr(lower(f.question||char(10)||f.markdown),lower(?1)))"
                               " ORDER BY rowid DESC LIMIT 100",
                               q);
    Json out = object(), rows = array();
    while (next_row(stmt))
      add(rows, summary(stmt));
    put(out, "pages", rows);
    return out;
  }
  if (eq(action, "wiki_publish")) {
    return load(publish(field(request, "question", 2000), field(request, "markdown", MARKDOWN_LIMIT),
                        has(request, "title") ? field(request, "title", 160) : NULL),
                false);
  }
  const char *id = NULL;
  if (eq(action, "wiki_get") && has(request, "title")) {
    if (has(request, "id")) fail("Specify either title or ID");
    id = resolve(label(field(request, "title", 160)));
    if (!id) fail("Unknown wiki page. Use /wiki to list titles.");
  } else
    id = validate_id(field(request, "id", 32));
  if (eq(action, "wiki_link")) return link_term(request, id);
  if (eq(action, "wiki_find_links")) return find_links(request, id, false);
  if (eq(action, "wiki_find_outlinks")) return find_links(request, id, true);
  if (eq(action, "wiki_append")) {
    const char *q = field(request, "question", 2000), *md = field(request, "markdown", MARKDOWN_LIMIT),
               *key = digest(q, md);
    execute("BEGIN IMMEDIATE");
    Json source = load(id, false);
    if (!eq(key, id)) {
      next_row(query("INSERT INTO wiki_followups VALUES(?,?,?,?,unixepoch()) ON CONFLICT(page,id) DO NOTHING",
                     id, key, q, md));
      sqlite3_stmt *stmt = query("SELECT count(*) FROM wiki_followups WHERE page=?", id);
      if (!next_row(stmt) || sqlite3_column_int(stmt, 0) > 32) fail("Page has reached its follow-up limit");
      sqlite3_finalize(stmt);
    }
    execute("COMMIT");
    set(source, "entry", key);
    return source;
  }
  if (!eq(action, "wiki_get")) fail("Unknown wiki action");
  Json page = load(id, true);
  if (eq(text(request, "format"), "web")) {
    Json turns = get(page, "followups");
    for (size_t i = 0; i <= count(turns); i++) {
      Json entry = i ? at(turns, i - 1) : page;
      void *mark = turn_mark();
      char *html = linked_markup(text(entry, "markdown"), get(page, "links"), true);
      if (html) set(entry, "html", html);
      release_since(mark);
    }
  }
  return page;
}

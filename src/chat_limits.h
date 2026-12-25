#ifndef OPENSET_CHAT_LIMITS_H
#define OPENSET_CHAT_LIMITS_H

/* Shared by the viewer, the HTTP/MCP listener and the harness worker.
 * One JSON escape can take six bytes. Leave room for the question and headers. */
enum {
  MARKDOWN_LIMIT = 128 * 1024,
  CHAT_REQUEST_LIMIT = 6 * (MARKDOWN_LIMIT + 2000) + 4096,
  DEFAULT_CODEX_SECONDS = 3600
};

#endif

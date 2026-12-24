#define _POSIX_C_SOURCE 200809L
#include "web.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Stateless Streamable HTTP. The request owns all borrowed JSON fields until
   dispatch finishes. put() transfers ownership of its value to the parent. */
static void put(FIOBJ obj, const char *key, FIOBJ value) {
  fiobj_hash_set2(obj, key, strlen(key), value);
}
static FIOBJ get(FIOBJ obj, const char *key) {
  if (!FIOBJ_TYPE_IS(obj, FIOBJ_T_HASH)) return FIOBJ_INVALID;
  return fiobj_hash_get2(obj, key, strlen(key));
}
static const char *string_value(FIOBJ value) {
  if (!FIOBJ_TYPE_IS(value, FIOBJ_T_STRING)) return NULL;
  fio_str_info_s s = fiobj_str_info(value);
  return memchr(s.buf, 0, s.len) ? NULL : s.buf;
}
static FIOBJ string(const char *s) {
  return fiobj_str_new_cstr(s, strlen(s));
}
static FIOBJ envelope(FIOBJ id) {
  FIOBJ obj = fiobj_hash_new();
  obj_string(obj, "jsonrpc", "2.0");
  put(obj, "id", id ? fiobj_dup(id) : fiobj_null());
  return obj;
}
static void rpc_error(fio_http_s *h, FIOBJ id, int status, int code, const char *message) {
  FIOBJ response = envelope(id), error = fiobj_hash_new();
  obj_number(error, "code", code);
  obj_string(error, "message", message);
  put(response, "error", error);
  send_object(h, status, response);
}

static const struct { const char *name; RunMode mode; const char *description; } tools[] = {
  {"openset_eval", RUN_EVAL,
   "Evaluate finite Typst-style OpenSet math. Example: $ {x * x | x in [1, 2, 3]} $"},
  {"openset_prove", RUN_PROVE,
   "Check general #proof programs (see symbolic and maxflow examples), #theorem claims and #step deductions. Returns proof steps, witnesses or counterexamples. "
   "VERIFIED applies to finite domains, PROVED to deductions, INHERITED to typed imports, EXTERNAL to citations."},
  {"openset_render", RUN_RENDER,
   "Render OpenSet equations and their evaluated results as a PNG image."},
  {"openset_export_typst", RUN_EXPORT,
   "Check a deductive proof and return a Typst document as text. See the deduction example."},
};
static const char examples_tool[] = "openset_examples";

static const struct { const char *name, *action, *field, *description; } proof_tools[] = {
  {"openset_upload_proof", "upload", "source",
   "Verify a complete OpenSet #proof program and store only closed proofs by content ID. See symbolic and maxflow examples."},
  {"openset_get_proof", "get", "id",
   "Retrieve source by its full proof ID and recheck every deduction with the current kernel."},
  {"openset_list_proofs", "list", NULL,
   "List the 50 most recent stored proof IDs and theorem names."},
};

static FIOBJ tool_definition(const char *name, const char *description, const char *key, bool write) {
  FIOBJ tool = fiobj_hash_new(), schema = fiobj_hash_new(), properties = fiobj_hash_new();
  FIOBJ hints = fiobj_hash_new();
  obj_string(tool, "name", name);
  obj_string(tool, "description", description);
  obj_string(schema, "type", "object");
  put(schema, "additionalProperties", fiobj_false());
  if (key) {
    FIOBJ field = fiobj_hash_new();
    obj_string(field, "type", "string");
    obj_number(field, "minLength", 1);
    if (!strcmp(key, "slug"))
      obj_string(field, "description", "Catalog slug such as symbolic, maxflow or sets. Omit to list examples. Use network for maxflow definitions, ford and forddefs for Mizar imports.");
    else {
      obj_number(field, "maxLength", !strcmp(key, "id") ? 64 : !strcmp(key, "query") ? 120 : SOURCE_LIMIT);
      FIOBJ required = fiobj_array_new();
      fiobj_array_push(required, string(key));
      put(schema, "required", required);
    }
    put(properties, key, field);
  }
  put(schema, "properties", properties);
  put(tool, "inputSchema", schema);
  put(hints, "readOnlyHint", write ? fiobj_false() : fiobj_true());
  if (write) {
    put(hints, "destructiveHint", fiobj_false());
    put(hints, "idempotentHint", fiobj_true());
  }
  put(hints, "openWorldHint", fiobj_false());
  put(tool, "annotations", hints);
  return tool;
}
static FIOBJ list_tools(void) {
  FIOBJ result = fiobj_hash_new(), list = fiobj_array_new();
  for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); ++i)
    fiobj_array_push(list, tool_definition(tools[i].name, tools[i].description, "source", false));
  for (size_t i = 0; i < sizeof(proof_tools) / sizeof(proof_tools[0]); ++i)
    fiobj_array_push(list, tool_definition(proof_tools[i].name, proof_tools[i].description,
                     proof_tools[i].field, !strcmp(proof_tools[i].action, "upload")));
  fiobj_array_push(list, tool_definition(examples_tool,
      "List OpenSet example programs or fetch the runnable .typ source of one by slug.", "slug", false));
  fiobj_array_push(list, tool_definition("openset_search_mizar",
      "Search the pinned Mizar library by name, statement or ID. Results are external citations. See ford for typed imports.", "query", false));
  put(result, "tools", list);
  return result;
}

static FIOBJ tool_result(FIOBJ block, FIOBJ structured, bool error) {
  FIOBJ result = fiobj_hash_new(), content = fiobj_array_new();
  fiobj_array_push(content, block);
  put(result, "content", content);
  if (structured) put(result, "structuredContent", structured);
  put(result, "isError", error ? fiobj_true() : fiobj_false());
  return result;
}
static FIOBJ text_block(FIOBJ text) {
  FIOBJ block = fiobj_hash_new();
  obj_string(block, "type", "text");
  put(block, "text", text);
  return block;
}
static FIOBJ tool_error(const char *message) {
  return tool_result(text_block(string(message)), FIOBJ_INVALID, true);
}
static FIOBJ examples_result(FIOBJ args) {
  FIOBJ slug = get(args, "slug");
  if (args && fiobj_hash_count(args) != (slug ? 1u : 0u))
    return tool_error("Expected only an optional slug.");
  const char *file = "examples/catalog.json";
  if (slug) {
    if (!FIOBJ_TYPE_IS(slug, FIOBJ_T_STRING) || !(file = example_file(fiobj_str_info(slug))))
      return tool_error("Unknown example. Call openset_examples without a slug to list available programs.");
  }
  size_t len = 0;
  char *data = read_file(file, SOURCE_LIMIT, &len);
  if (!data) return tool_error("Example data unavailable.");
  FIOBJ text = fiobj_str_new_cstr(data, len), structured = fiobj_hash_new();
  if (slug) {
    put(structured, "slug", fiobj_dup(slug));
    put(structured, "source", fiobj_dup(text));
  } else {
    FIOBJ catalog = fiobj_json_parse2(data, len, NULL);
    if (!FIOBJ_TYPE_IS(catalog, FIOBJ_T_ARRAY)) {
      fiobj_free(catalog); fiobj_free(text); fiobj_free(structured); free(data);
      return tool_error("Invalid example catalog.");
    }
    put(structured, "examples", catalog);
  }
  free(data);
  return tool_result(text_block(text), structured, false);
}
static FIOBJ run_tool(RunMode mode, FIOBJ args) {
  if (!args || fiobj_hash_count(args) != 1 || !get(args, "source"))
    return tool_error("Expected a single source argument.");
  fio_str_info_s source = source_field(args);
  if (!source.len) return tool_error("Expected nonempty source up to 32768 UTF-8 bytes without NUL.");
  RunResult run = run_engine(source.buf, source.len, mode);
  FIOBJ result;
  if (run.ok && mode == RUN_RENDER) {
    FIOBJ block = fiobj_hash_new(), data = fiobj_str_new();
    fiobj_str_write_base64enc(data, run.image, run.image_len, 0);
    obj_string(block, "type", "image");
    obj_string(block, "mimeType", "image/png");
    put(block, "data", data);
    result = tool_result(block, FIOBJ_INVALID, false);
  } else {
    const char *text = run.text ? run.text : "";
    if (!run.ok && !*text) text = "OpenSet execution failed.";
    FIOBJ structured = result_object(run.ok, text, run.len ? run.len : strlen(text), run.ms);
    result = tool_result(text_block(fiobj_dup(get(structured, "output"))), structured, !run.ok);
  }
  result_free(&run);
  publish_activity();
  return result;
}
static FIOBJ proof_tool(size_t i, FIOBJ args) {
  const char *key = proof_tools[i].field;
  if ((args ? fiobj_hash_count(args) : 0) != (key ? 1u : 0u) ||
      (key && !string_value(get(args, key))))
    return tool_error("Invalid proof tool arguments.");
  FIOBJ request = fiobj_hash_new();
  obj_string(request, "action", proof_tools[i].action);
  if (key) put(request, key, fiobj_dup(get(args, key)));
  FIOBJ json = fiobj2json(FIOBJ_INVALID, request, 0);
  fio_str_info_s data = fiobj_str_info(json);
  RunResult run = run_engine(data.buf, data.len, RUN_HARNESS);
  fiobj_free(json);
  fiobj_free(request);
  FIOBJ result = run.ok ? fiobj_json_parse2(run.text, run.len, NULL) : FIOBJ_INVALID;
  result_free(&run);
  if (!FIOBJ_TYPE_IS(result, FIOBJ_T_HASH)) {
    fiobj_free(result);
    return tool_error("Proof checker failed or exceeded its limits.");
  }
  bool error = get(result, "ok") != fiobj_true();
  return tool_result(text_block(fiobj2json(FIOBJ_INVALID, result, 0)), result, error);
}

static FIOBJ call_tool(FIOBJ params) {
  const char *name = string_value(get(params, "name"));
  FIOBJ args = get(params, "arguments");
  if (!name || (args && !FIOBJ_TYPE_IS(args, FIOBJ_T_HASH))) return FIOBJ_INVALID;
  if (!strcmp(name, examples_tool)) return examples_result(args);
  if (!strcmp(name, "openset_search_mizar")) {
    if (!args || fiobj_hash_count(args) != 1 || !string_value(get(args, "query")))
      return tool_error("Expected a query string.");
    FIOBJ matches = search_mizar(fiobj_str_info(get(args, "query")));
    if (!matches) return tool_error("Expected 1 to 120 bytes and an available Mizar index.");
    FIOBJ result = fiobj_hash_new();
    put(result, "matches", matches);
    return tool_result(text_block(fiobj2json(FIOBJ_INVALID, result, 0)), result, false);
  }
  for (size_t i = 0; i < sizeof(proof_tools) / sizeof(proof_tools[0]); ++i)
    if (!strcmp(name, proof_tools[i].name)) return proof_tool(i, args);
  for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); ++i)
    if (!strcmp(name, tools[i].name)) return run_tool(tools[i].mode, args);
  return FIOBJ_INVALID;
}

static const char *const versions[] = {"2026-07-28", "2025-11-25", "2025-06-18", "2025-03-26"};
static FIOBJ supported_versions(void) {
  FIOBJ list = fiobj_array_new();
  for (size_t i = 0; i < sizeof(versions) / sizeof(versions[0]); ++i)
    fiobj_array_push(list, string(versions[i]));
  return list;
}
static bool matches(fio_str_info_s header, const char *s) {
  return s && header.len && header.len == strlen(s) && !memcmp(header.buf, s, header.len);
}
static const char *legacy_version(fio_str_info_s value) {
  for (size_t i = 1; i < sizeof(versions) / sizeof(versions[0]); ++i)
    if (matches(value, versions[i])) return versions[i];
  return NULL;
}
static FIOBJ server_info(FIOBJ requested) {
  FIOBJ result = fiobj_hash_new(), capabilities = fiobj_hash_new();
  put(capabilities, "tools", fiobj_hash_new());
  put(result, "capabilities", capabilities);
  obj_string(result, "instructions",
             "Use openset_examples for syntax. Supply a full program. For symbolic deduction use #proof, see symbolic or maxflow. Only openset_upload_proof persists results.");
  if (requested) {
    const char *version = legacy_version(fiobj_str_info(requested));
    obj_string(result, "protocolVersion", version ? version : versions[1]);
    FIOBJ info = fiobj_hash_new();
    obj_string(info, "name", "openset");
    obj_string(info, "version", "1.0.0");
    put(result, "serverInfo", info);
  } else {
    put(result, "supportedVersions", supported_versions());
  }
  return result;
}
static void unsupported_version(fio_http_s *h, FIOBJ id, fio_str_info_s version) {
  FIOBJ response = envelope(id), error = fiobj_hash_new(), data = fiobj_hash_new();
  obj_number(error, "code", -32022);
  obj_string(error, "message", "Unsupported protocol version");
  put(data, "supported", supported_versions());
  put(data, "requested", fiobj_str_new_cstr(version.buf, version.len));
  put(error, "data", data);
  put(response, "error", error);
  send_object(h, 400, response);
}

static bool name_matches(fio_str_info_s header, const char *name) {
  if (header.len < 11 || memcmp(header.buf, "=?base64?", 9) ||
      memcmp(header.buf + header.len - 2, "?=", 2)) return matches(header, name);
  FIOBJ decoded = fiobj_str_new();
  fio_str_info_s value = fiobj_str_write_base64dec(decoded, header.buf + 9, header.len - 11);
  bool ok = matches(value, name);
  fiobj_free(decoded);
  return ok;
}
static void dispatch(fio_http_s *h, FIOBJ request) {
  FIOBJ id = get(request, "id"), params = get(request, "params");
  const char *rpc = string_value(get(request, "jsonrpc"));
  const char *method = string_value(get(request, "method"));
  if (!rpc || strcmp(rpc, "2.0") || !method || !*method ||
      (id && !FIOBJ_TYPE_IS(id, FIOBJ_T_NUMBER) && !FIOBJ_TYPE_IS(id, FIOBJ_T_STRING))) {
    rpc_error(h, NULL, 400, -32600, "Invalid JSON-RPC request"); return;
  }
  if (params && !FIOBJ_TYPE_IS(params, FIOBJ_T_HASH)) {
    rpc_error(h, id, 400, -32602, "Expected an object for params"); return;
  }
  fio_str_info_s version = fio_http_request_header(h, FIO_STR_INFO1("mcp-protocol-version"), 0);
  if (version.len && !matches(version, versions[0]) && !legacy_version(version)) {
    unsupported_version(h, id, version); return;
  }
  if (!id) {
    /* Never execute a tool sent as a notification. */
    fio_http_status_set(h, 202);
    fio_http_finish(h);
    return;
  }

  /* Newer clients send per-request metadata. Clients using initialize can
     omit the version header on the handshake or on 2025-03-26 requests. */
  FIOBJ meta = get(params, "_meta");
  FIOBJ declared = get(meta, "io.modelcontextprotocol/protocolVersion");
  bool modern = matches(version, versions[0]) || declared;
  if (modern) {
    fio_str_info_s method_header = fio_http_request_header(h, FIO_STR_INFO1("mcp-method"), 0);
    fio_str_info_s name_header = fio_http_request_header(h, FIO_STR_INFO1("mcp-name"), 0);
    if (!matches(version, versions[0]) || !matches(version, string_value(declared)) ||
        !matches(method_header, method) ||
        (!strcmp(method, "tools/call") && !name_matches(name_header, string_value(get(params, "name"))))) {
      rpc_error(h, id, 400, -32020, "Missing or mismatched MCP headers"); return;
    }
    if (!FIOBJ_TYPE_IS(get(meta, "io.modelcontextprotocol/clientInfo"), FIOBJ_T_HASH) ||
        !FIOBJ_TYPE_IS(get(meta, "io.modelcontextprotocol/clientCapabilities"), FIOBJ_T_HASH)) {
      rpc_error(h, id, 400, -32602, "Missing MCP client metadata"); return;
    }
  }

  FIOBJ result = FIOBJ_INVALID;
  if (!modern && !strcmp(method, "initialize")) {
    FIOBJ requested = get(params, "protocolVersion");
    if (string_value(requested)) result = server_info(requested);
  } else if (!strcmp(method, "server/discover")) {
    result = server_info(NULL);
  } else if (!strcmp(method, "ping")) {
    result = fiobj_hash_new();
  } else if (!strcmp(method, "tools/list")) {
    result = list_tools();
  } else if (!strcmp(method, "tools/call")) {
    result = call_tool(params);
  } else {
    rpc_error(h, id, modern ? 404 : 200, -32601, "Method not found"); return;
  }
  if (!result) {
    rpc_error(h, id, 200, -32602, "Invalid parameters or unknown tool"); return;
  }
  if (modern) {
    obj_string(result, "resultType", "complete");
    if (!strcmp(method, "server/discover") || !strcmp(method, "tools/list")) {
      obj_string(result, "cacheScope", "private");
      obj_number(result, "ttlMs", 0);
    }
  }
  FIOBJ response = envelope(id);
  put(response, "result", result);
  send_object(h, 200, response);
}

void mcp_handle(fio_http_s *h) {
  if (!fio_http_method_is_post(h)) {
    fio_http_response_header_set(h, FIO_STR_INFO1("allow"), FIO_STR_INFO1("POST"));
    fio_http_status_set(h, 405);
    fio_http_finish(h);
    return;
  }
  fio_str_info_s type = fio_http_request_header(h, FIO_STR_INFO1("content-type"), 0);
  if (type.len < 16 || strncasecmp(type.buf, "application/json", 16) ||
      (type.len > 16 && type.buf[16] != ';')) {
    rpc_error(h, NULL, 415, -32600, "Expected application/json"); return;
  }
  size_t len = fio_http_body_length(h), consumed = 0;
  if (len > REQUEST_LIMIT) { rpc_error(h, NULL, 413, -32600, "Request too large"); return; }
  fio_http_body_seek(h, 0);
  fio_str_info_s body = fio_http_body_read(h, len);
  FIOBJ request = fiobj_json_parse2(body.buf, body.len, &consumed);
  while (consumed < body.len && body.buf[consumed] && strchr(" \r\n\t", body.buf[consumed])) ++consumed;
  if (!request || consumed != body.len)
    rpc_error(h, NULL, 400, -32700, "Parse error");
  else
    dispatch(h, request);
  fiobj_free(request);
}

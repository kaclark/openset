#ifndef SETTYP_WEB_H
#define SETTYP_WEB_H
#include "chat_limits.h"

#define FIO_EXTERN
#define FIO_HTTP
#define FIO_FIOBJ
#include "fio-stl.h"

enum { SOURCE_LIMIT = 32768, REQUEST_LIMIT = SOURCE_LIMIT * 6 + 1024 };
typedef enum { RUN_EVAL, RUN_PROVE, RUN_RENDER, RUN_EXPORT, RUN_MODEL, RUN_HARNESS } RunMode;
typedef struct { int ok; char *text; size_t len; unsigned char *image; size_t image_len; long ms; } RunResult;

char *read_file(const char *path, size_t limit, size_t *len);
const char *example_file(fio_str_info_s slug);
fio_str_info_s source_field(FIOBJ obj);
RunResult run_engine(const char *source, size_t source_len, RunMode mode);
void result_free(RunResult *r);
void publish_activity(void);

FIOBJ result_object(int ok, const char *output, size_t output_len, long ms);
void obj_string(FIOBJ obj, const char *key, const char *value);
void obj_number(FIOBJ obj, const char *key, long long value);
void send_object(fio_http_s *h, int status, FIOBJ obj);
FIOBJ search_mizar(fio_str_info_s query);
void mcp_handle(fio_http_s *h);

#endif

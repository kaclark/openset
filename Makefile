CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
RENDER_CFLAGS = $(shell pkg-config --cflags freetype2 libpng)
RENDER_LIBS = $(shell pkg-config --libs freetype2 libpng)
SQLITE_LIBS ?= -l:libsqlite3.so.0

-include config.mk

CHAT_LIBS = -ljson-c -lcurl -lpcre2-8 -lcrypto
all: settyp settyp-web openset

openset: src/viewer.c src/terminal.c src/codex.c src/viewer.h src/chat.c src/chat.h src/chat_limits.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDFLAGS) $(CHAT_LIBS) -lreadline -lm

openset-harness: src/harness.c src/wiki.c src/typeset.c src/harness.h src/chat.c src/chat.h src/chat_limits.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDFLAGS) $(CHAT_LIBS) $(SQLITE_LIBS)

settyp: src/settyp.c src/render.c src/render.h src/sqlite_abi.h
	$(CC) $(CFLAGS) $(RENDER_CFLAGS) -o $@ src/settyp.c src/render.c $(RENDER_LIBS) $(SQLITE_LIBS)

settyp-web: src/web.c src/web.h src/mcp.c src/chat_limits.h src/sqlite_abi.h vendor/fio-stl.h settyp | openset-harness
	$(CC) $(CFLAGS) -pthread -isystem vendor -o $@ src/web.c src/mcp.c $(LDFLAGS) -lssl -lcrypto -lm $(SQLITE_LIBS)

third_party/mizar/mml.sqlite: tools/build_mml_index.py third_party/mizar/manifest.json
	python3 tools/build_mml_index.py

mml-index: third_party/mizar/mml.sqlite

diagraph: .build/typst-packages/preview/diagraph/0.3.8/graphviz_interface/diagraph.wasm

.build/typst-packages/preview/diagraph/0.3.8/graphviz_interface/diagraph.wasm: tools/install-diagraph.sh
	sh tools/install-diagraph.sh

wasm: web/settyp-wasm.js

web/settyp-wasm.js: src/settyp.c src/render.c src/render.h src/sqlite_abi.h web/DejaVuSerif.ttf
	emcc -O2 -std=c11 -D_GNU_SOURCE -sUSE_SQLITE3=1 -sUSE_FREETYPE=1 -sUSE_LIBPNG=1 \
	  -sMODULARIZE=1 -sEXPORT_NAME=createOpenSet -sENVIRONMENT=web,worker \
	  -sEXPORTED_RUNTIME_METHODS=FS,callMain -sINVOKE_RUN=0 -sALLOW_MEMORY_GROWTH=1 \
	  --embed-file web/DejaVuSerif.ttf@/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf \
	  -o web/settyp-wasm.js src/settyp.c src/render.c

serve: settyp-web
	./settyp-web

test: settyp mml-index
	sh ./tests/run.sh
	python3 ./tests/deduction.py

test-web: settyp-web openset mml-index
	sh ./tests/web.sh
	python3 ./tests/agents.py
	python3 ./tests/model.py

clean:
	rm -f settyp settyp-web openset openset-harness

.PHONY: all test test-web clean serve mml-index wasm diagraph

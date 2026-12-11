CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
RENDER_CFLAGS := $(shell pkg-config --cflags freetype2 libpng)
RENDER_LIBS := $(shell pkg-config --libs freetype2 libpng)
SQLITE_LIBS ?= -l:libsqlite3.so.0

all: settyp settyp-web

settyp: src/settyp.c src/render.c src/render.h src/sqlite_abi.h
	$(CC) $(CFLAGS) $(RENDER_CFLAGS) -o $@ src/settyp.c src/render.c $(RENDER_LIBS) $(SQLITE_LIBS)

settyp-web: src/web.c src/sqlite_abi.h vendor/fio-stl.h settyp
	$(CC) $(CFLAGS) -pthread -isystem vendor -o $@ src/web.c -lm $(SQLITE_LIBS)

third_party/mizar/mml.sqlite: tools/build_mml_index.py third_party/mizar/manifest.json
	python3 tools/build_mml_index.py

mml-index: third_party/mizar/mml.sqlite

serve: settyp-web
	./settyp-web

test: settyp mml-index
	sh ./tests/run.sh

test-web: settyp-web mml-index
	sh ./tests/web.sh

clean:
	rm -f settyp settyp-web

.PHONY: all test test-web clean serve mml-index

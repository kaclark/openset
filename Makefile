CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
RENDER_CFLAGS := $(shell pkg-config --cflags freetype2 libpng)
RENDER_LIBS := $(shell pkg-config --libs freetype2 libpng)
SQLITE_LIBS ?= -l:libsqlite3.so.0

all: settyp settyp-web

settyp: src/settyp.c src/render.c src/render.h src/sqlite_abi.h
	$(CC) $(CFLAGS) $(RENDER_CFLAGS) -o $@ src/settyp.c src/render.c $(RENDER_LIBS) $(SQLITE_LIBS)

settyp-web: src/web.c vendor/fio-stl.h settyp
	$(CC) $(CFLAGS) -pthread -isystem vendor -o $@ src/web.c -lm

serve: settyp-web
	./settyp-web

test: settyp
	sh ./tests/run.sh

test-web: settyp-web
	sh ./tests/web.sh

clean:
	rm -f settyp settyp-web

.PHONY: all test test-web clean serve

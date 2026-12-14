FROM debian:bookworm-slim AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential pkg-config libfreetype6-dev libpng-dev libsqlite3-0 python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY Makefile ./
COPY src/ ./src/
COPY vendor/ ./vendor/
COPY tools/build_mml_index.py ./tools/
COPY third_party/mizar/ ./third_party/mizar/
RUN make all
RUN make mml-index

FROM emscripten/emsdk:3.1.74 AS wasm
WORKDIR /app
COPY Makefile ./
COPY src/ ./src/
COPY web/DejaVuSerif.ttf ./web/
RUN make wasm

FROM debian:bookworm-slim

ENV PYTHONDONTWRITEBYTECODE=1

RUN apt-get update && apt-get install -y --no-install-recommends \
    libfreetype6 libpng16-16 libsqlite3-0 fonts-dejavu-core python3 ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && groupadd --system --gid 10001 settyp \
    && useradd --system --uid 10001 --gid 10001 --home-dir /app settyp

WORKDIR /app
COPY --from=build /app/settyp /app/settyp-web ./
COPY --from=build /app/third_party/mizar/ ./third_party/mizar/
COPY web/ ./web/
COPY --from=wasm /app/web/settyp-wasm.js /app/web/settyp-wasm.wasm ./web/
COPY examples/*.typ ./examples/
COPY examples/catalog.json ./examples/
COPY tools/model_bridge.py ./tools/
USER 10001:10001
EXPOSE 7980
CMD ["./settyp-web", "0.0.0.0:7980"]

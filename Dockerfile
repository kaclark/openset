FROM debian:bookworm-slim AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential pkg-config libfreetype6-dev libpng-dev libsqlite3-dev python3 \
    libjson-c-dev libcurl4-openssl-dev libssl-dev libpcre2-dev libreadline-dev \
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

FROM debian:bookworm-slim AS typeset
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl xz-utils
WORKDIR /bin-tools
ARG TARGETARCH
RUN set -eu; \
    case "$TARGETARCH" in \
      amd64) cpu=x86_64; pandoc_sha=b1b952cf00581713d9141f571b1855bc40fc766061ea97e51bba6f48efa0ddac; \
             typst_sha=a6d077d0a95eed5a2eba715b2dae06be954f624ccbf85758a03f389ded33118c ;; \
      arm64) cpu=aarch64; pandoc_sha=715e5137b7594c243c4f5462ebae6d62d9d3f5bfa826f4ae833ade5e40a07052; \
             typst_sha=5aa8d74a3d906e60ea12a66ac2f37f8eef1b14cbad7182a745e393a10c23dcee ;; \
      *) exit 1 ;; \
    esac; \
    curl -fLsS --retry 3 -o pandoc.tar.gz "https://github.com/jgm/pandoc/releases/download/3.15/pandoc-3.15-linux-${TARGETARCH}.tar.gz"; \
    echo "$pandoc_sha  pandoc.tar.gz" | sha256sum -c -; \
    tar -xzf pandoc.tar.gz --strip-components=2 pandoc-3.15/bin/pandoc; \
    curl -fLsS --retry 3 -o typst.tar.xz "https://github.com/typst/typst/releases/download/v0.15.1/typst-${cpu}-unknown-linux-musl.tar.xz"; \
    echo "$typst_sha  typst.tar.xz" | sha256sum -c -; \
    tar -xJf typst.tar.xz --strip-components=1 "typst-${cpu}-unknown-linux-musl/typst"
COPY tools/install-diagraph.sh ./
RUN sh install-diagraph.sh

FROM debian:bookworm-slim

ENV PYTHONDONTWRITEBYTECODE=1

RUN apt-get update && apt-get install -y --no-install-recommends \
    libfreetype6 libpng16-16 libsqlite3-0 fonts-dejavu-core python3 ca-certificates \
    libjson-c5 libcurl4 libpcre2-8-0 libssl3 libreadline8 \
    && rm -rf /var/lib/apt/lists/* \
    && groupadd --system --gid 10001 settyp \
    && useradd --system --uid 10001 --gid 10001 --home-dir /app settyp

WORKDIR /app
COPY --from=build /app/settyp /app/settyp-web /app/openset-harness /app/openset ./
COPY --from=build /app/third_party/mizar/ ./third_party/mizar/
COPY web/ ./web/
COPY --from=wasm /app/web/settyp-wasm.js /app/web/settyp-wasm.wasm ./web/
COPY examples/*.typ ./examples/
COPY examples/catalog.json ./examples/
COPY --from=typeset /bin-tools/pandoc /bin-tools/typst /usr/local/bin/
COPY --from=typeset /bin-tools/.build/typst-packages/ ./.build/typst-packages/
COPY templates/ ./templates/
COPY src/deduction.py src/mizar_bridge.py ./src/
COPY prompts/ ./prompts/
COPY third_party/jetbrains-mono/ ./third_party/jetbrains-mono/
COPY proofs/ ./proofs/
RUN install -d -o 10001 -g 10001 /app/state
USER 10001:10001
EXPOSE 7980
CMD ["./settyp-web", "0.0.0.0:7980"]

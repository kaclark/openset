FROM debian:bookworm-slim AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential pkg-config libfreetype6-dev libpng-dev libsqlite3-0 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY Makefile ./
COPY src/ ./src/
COPY vendor/ ./vendor/
RUN make all

FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    libfreetype6 libpng16-16 libsqlite3-0 fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/* \
    && groupadd --system --gid 10001 settyp \
    && useradd --system --uid 10001 --gid 10001 --home-dir /app settyp

WORKDIR /app
COPY --from=build /app/settyp /app/settyp-web ./
COPY web/ ./web/
COPY examples/*.typ ./examples/
COPY examples/catalog.json ./examples/
USER 10001:10001
EXPOSE 7980
CMD ["./settyp-web", "0.0.0.0:7980"]

# syntax=docker/dockerfile:1

FROM debian:bookworm-slim AS build

RUN apt-get update \
    && apt-get install -y --no-install-recommends clang make ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY . .

RUN make clean && make CXX=clang++

FROM debian:bookworm-slim

WORKDIR /app
COPY --from=build /app/Build/Server /usr/local/bin/http-server

ENV HOST=0.0.0.0
ENV PORT=8080
EXPOSE 8080

CMD ["http-server"]

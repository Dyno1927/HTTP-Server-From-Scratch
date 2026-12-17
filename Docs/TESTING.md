# Testing

## Unit tests

```sh
make test
```

Builds and runs all unit tests in `Tests/` (parser, router, static file handler).
Returns non-zero on any failure.

## Sanitizers

```sh
make san          # ASan + UBSan build of the server
make clean
make CXX=clang++ CXXFLAGS="-std=c++20 -Wall -Wextra -g -O0 -IInclude -fsanitize=address,undefined" test
```

## Fuzzing (parser)

```sh
make Build/FuzzParser
./Build/FuzzParser -max_total_time=30 -rss_limit_mb=256
```

## Manual / protocol tests

Start the server with `make run`, then in another terminal:

```sh
# valid request
printf 'GET / HTTP/1.1\r\nHost: x\r\n\r\n' | nc 127.0.0.1 8080

# fragmented
(printf 'GET / HTTP/1.1\r\n'; sleep 0.3; printf 'Host: x\r\n\r\n') | nc 127.0.0.1 8080

# malformed -> 400
printf 'GET / HTTP/1.1\r\nBadLine\r\n\r\n' | nc 127.0.0.1 8080

# keep-alive: two requests on one connection
printf 'GET /health HTTP/1.1\r\nHost: x\r\n\r\nGET /health HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 8080

# pipelining (both sent before any response)
printf 'GET /health HTTP/1.1\r\nHost: x\r\n\r\nGET /api/items HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 8080

# Connection: close -> server closes after one response
printf 'GET /health HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 8080
```

Note: the demo binds `[::1]:8080` by default. Use `nc ::1 8080` for the default, or run with `HOST=127.0.0.1 make run` to match the `127.0.0.1` examples above.

## Concurrency smoke (Phase 10)

With the server running, hold one slow client open and confirm a second request still gets a response:

```sh
# terminal 1: slow client (holds the socket open)
nc 127.0.0.1 8080

# terminal 2: should still return 200 while terminal 1 is idle
printf 'GET /health HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 8080
```

## CI

`.github/workflows/Build.yml` runs the matrix build, `make test`, and the
sanitizer build on every push/PR to `stable` and `dev`.

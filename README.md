# HTTP-Server-From-Scratch

I'm writing an HTTP server in C++ from scratch — no framework, no library that
already speaks HTTP for me..

## What I want out of it

- A TCP listener that accepts connections and reads real bytes off a socket (IPv6-first, IPv4 fallback).
- An HTTP/1.1 parser: request line, headers, body — including the parts that
  are easy to get wrong (`Content-Length`, chunked encoding, header folding).
- A response writer with correct status lines, headers, and body framing.
- Keep-alive, then concurrency, then the boring but necessary bits: timeouts,
  limits, and not falling over on a malformed request.

## Layout

```
.github/     workflows + templates
CMake/       CMake package config
Build/       build output (gitignored, created by make/cmake)
Docs/        scope, roadmap, testing, security
Examples/    small apps using the public library API
Include/     public headers (`Include/http/`) + internal/compat headers
Src/         library implementation + demo main
Tests/       unit tests + concurrency harness + CMake consume smoke test
Dockerfile   container build/run
LICENSE      MIT
Makefile     build + run + san + tests
README
```

## Build

Everything builds with Clang and C++20:

```sh
make          # build Build/Server
make run      # build, then run it (listens on [::1]:8080 by default)
make test     # build and run the tests (Tests/), incl. the concurrency harness
make san      # rebuild with AddressSanitizer + UndefinedBehaviorSanitizer
make clean    # remove Build/
```

If GCC is the only compiler you have, `make CXX=g++` works too (and
`make CXX=g++ test` for tests). I also build against LLVM's libc++ now —
add `-stdlib=libc++` to `CXXFLAGS` if you have it installed; CI covers both
standard libraries (see `Docs/Testing.md`).

## Testing

See [`Docs/Testing.md`](Docs/Testing.md) for the test commands and manual protocol checks.

## Docker

```sh
docker build -t http-server-from-scratch .
docker run --rm -p 8080:8080 http-server-from-scratch
```

The container runs the demo server (`HOST=0.0.0.0`, `PORT=8080`).

## Use it as a library (CMake)

```sh
cmake -S . -B Build/cmake -DCMAKE_INSTALL_PREFIX=$PWD/Build/install
cmake --build Build/cmake -j4
cmake --install Build/cmake
cmake -S Tests/Consume -B Build/consume -DCMAKE_PREFIX_PATH=$PWD/Build/install
cmake --build Build/consume -j4
```

```cpp
#include "http/Server.hpp"

int main() {
    // IPv6-first: localhost() = ::1 (private), lan() = :: (LAN/all, dual-stack).
    // IPv4 literals like "127.0.0.1" / "0.0.0.0" also work.
    http::Server server(http::ServerConfig::localhost(8080));
    server.route("GET", "/health", [](const http::Request &) {
        http::Response r;
        r.statusCode = 200;
        r.reason = "OK";
        r.body = "{\"status\":\"ok\"}";
        r.headers["Content-Type"] = "application/json";
        r.headers["Content-Length"] = std::to_string(r.body.size());
        return r;
    });
    if (!server.listenAndRun()) return 1; // start + run
}
```

## Branches

- `stable` — stable. Only merged, working code lands here.
- `dev` — developing. Day-to-day work and experiments happen here; merged into
  `stable` once a phase's completion criteria are met.

I keep `stable` green and do all work on `dev`.

## CI

GitHub Actions (`.github/workflows/Build.yml`) runs on every push and pull
request to `stable` (and `dev`): a matrix build with both Clang and GCC, the
tests (`make test`), sanitizer builds (ASan + UBSan, plus TSan on the
concurrency harness), and a libc++ job that repeats the tests and sanitizers
against LLVM's standard library. A green check means the code compiles on
both compilers and both stdlibs, the tests pass, and it stays
sanitizer-clean.

## Status

Phase 9 (reusable C++ library API) is done. Public API lives under `Include/http/`
(`http::Server`, `ServerConfig`, `Request`, `Response`, `Router`), internal
parser/socket/static-file details stay private, and the demo lives in
`Examples/BasicServer.cpp` / `Src/Main.cpp`. CMake build + install/export is in
place for consumption from another CMake project.

Phase 10 (concurrency and performance) is **in progress**: the server now handles
connections concurrently with a bounded thread-per-connection model (`maxConnections`
cap), so one slow client doesn't block the rest. I added a concurrency harness
(`Tests/ServerConcurrencyTests.cpp`) that throws fast, slow, idle keep-alive,
abruptly disconnecting, and over-cap clients at a real server; TSan caught two
races in my connection bookkeeping, I fixed them, and the harness is now clean
under TSan and ASan+UBSan on both libstdc++ and libc++ (see `Docs/ResultsLog.md`).
Graceful shutdown and the worker-pool/event-loop comparison are still ahead.

Previous phases (1-8) are tagged `phase-1`..`phase-8`. Builds clean on Clang and
GCC against libstdc++ or libc++, tests pass, sanitizer-clean (TSan, ASan + UBSan).

## License

MIT — see [LICENSE](LICENSE). Take it, fork it, ship it, use it in whatever you
like, commercial or not. The one thing the license asks is that you keep the
copyright notice and credit me, Dyno, as the original author.

---

Built by [Dyno](https://github.com/Dyno1927).

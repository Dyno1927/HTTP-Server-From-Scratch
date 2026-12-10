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
Tests/       unit tests + CMake consume smoke test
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
make test     # build and run the unit tests (Tests/)
make san      # rebuild with AddressSanitizer + UndefinedBehaviorSanitizer
make clean    # remove Build/
```

If GCC is the only compiler you have, `make CXX=g++` works too (and
`make CXX=g++ test` for tests).

## Testing

Check ./Docs/TESTING.md 8080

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
unit tests (`make test`), and a sanitizer build (ASan + UBSan). A green check
means the code compiles on both compilers, the tests pass, and it stays
sanitizer-clean.

## Status

Phase 9 reusable C++ library API done. Public API lives under `Include/http/`
(`http::Server`, `ServerConfig`, `Request`, `Response`, `Router`), internal
parser/socket/static-file details stay private, and the demo moved to
`Examples/BasicServer.cpp` / `Src/Main.cpp`. CMake build + install/export
skeleton is in place for consumption from another CMake project. Builds clean on
both Clang and GCC, sanitizer-clean (ASan + UBSan).

Previous phases: Phase 1 (TCP listener), Phase 2 (valid HTTP response),
Phase 3 (request parsing), Phase 4 (first REST API), Phase 5 (correct
HTTP message framing), Phase 6 (connection management and keep-alive),
Phase 7 (static files), Phase 8 (hardening) are tagged `phase-1`..`phase-8`.
Next up: Phase 10 (concurrency and performance).

## License

MIT — see [LICENSE](LICENSE). Take it, fork it, ship it, use it in whatever you
like, commercial or not. The one thing the license asks is that you keep the
copyright notice and credit me, Dyno, as the original author.

---

Built by [Dyno](https://github.com/Dyno1927).

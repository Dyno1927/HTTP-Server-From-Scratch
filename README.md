# HTTP-Server-From-Scratch

I'm writing an HTTP server in C++ from scratch — no framework, no library that
already speaks HTTP for me..

## What I want out of it

- A TCP listener that accepts connections and reads real bytes off a socket.
- An HTTP/1.1 parser: request line, headers, body — including the parts that
  are easy to get wrong (`Content-Length`, chunked encoding, header folding).
- A response writer with correct status lines, headers, and body framing.
- Keep-alive, then concurrency, then the boring but necessary bits: timeouts,
  limits, and not falling over on a malformed request.

## Layout

```
.github/    workflows
Build/      compiler output (gitignored, created by make)
Docs/
Include/    headers
Src/        implementation
Tests/      unit tests
.gitignored
LICENSE     MIT
Makefile    build + run + san + tests
README
```

## Build

Everything builds with Clang and C++20:

```sh
make          # build Build/Server
make run      # build, then run it (listens on 127.0.0.1:8080)
make test     # build and run the unit tests (Tests/)
make san      # rebuild with AddressSanitizer + UndefinedBehaviorSanitizer
make clean    # remove Build/
```

If GCC is the only compiler you have, `make CXX=g++` works too (and
`make CXX=g++ test` for tests).

## Testing

Check ./Docs/TESTING.md 8080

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

Phase 8 hardening pass done. Parser rejects invalid header/trailer control chars,
more regression tests added (parser/response/static), libFuzzer smoke target for
the parser, CI runs sanitizer tests + fuzz smoke. Builds clean on both Clang and
GCC, sanitizer-clean (ASan + UBSan).

Previous phases: Phase 1 (TCP listener), Phase 2 (valid HTTP response),
Phase 3 (request parsing), Phase 4 (first REST API), Phase 5 (correct
HTTP message framing), Phase 6 (connection management and keep-alive),
Phase 7 (static files) are tagged `phase-1`..`phase-7`. Next up: Phase 9
(reusable C++ library API).

## License

MIT — see [LICENSE](LICENSE). Take it, fork it, ship it, use it in whatever you
like, commercial or not. The one thing the license asks is that you keep the
copyright notice and credit me, Dyno, as the original author.

---

Built by [Dyno](https://github.com/Dyno1927).

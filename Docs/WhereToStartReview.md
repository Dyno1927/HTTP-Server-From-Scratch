# Where to Start a Review

A reviewer-oriented map of this codebase: what the system does, where the real risk is, and what to verify first.

## 1) Mental model (one pass)

This is a small HTTP/1.1 server library in C++ (`http::Server`) with a demo app.

- **Input:** raw TCP bytes from a client socket.
- **Parse:** `HTTPParser` incrementally turns bytes into a `Request` (or rejects).
- **Dispatch:** `Router` matches `method + path` (with `{param}` extraction); static files are a fallback on 404.
- **Output:** `Response::toString()` serializes an HTTP response; server writes it and decides keep-alive/close.
- **Runtime (Phase 10):** one accept loop; each accepted connection is handled by a bounded detached worker thread (`maxConnections` cap).

Public API lives in `Include/http/*`. Implementation lives in `Src/*`.

## 2) Start the review here (highest value first)

Review in this order — it follows bytes -> decision -> response -> surface area.

| Order | File(s) | Why review it early |
|---|---|---|
| 1 | `Src/Server.cpp` + `Include/http/Server.hpp` | Owns sockets, timeouts, connection lifetime, concurrency, and the trust boundary (all network input). Bugs here are crashes/leaks/hangs/races. |
| 2 | `Src/HTTPParser.cpp` + `Include/HTTPParser.hpp` | Parses untrusted input. Correctness + limits here define security/framing behavior. |
| 3 | `Src/Router.cpp` + `Include/http/Router.hpp` | Request dispatch/param extraction; controls 404 vs 405 and what handler runs. |
| 4 | `Src/HTTPResponse.cpp` + `Include/http/Response.hpp` | Response framing (`Content-Length`, status/header/body layout). |
| 5 | `Src/StaticFileHandler.cpp` | Filesystem exposure (path traversal / symlink / root escape) — small but security-sensitive. |
| 6 | `Src/Main.cpp`, `Examples/BasicServer.cpp`, `CMakeLists.txt`, `Makefile`, CI/Docker | Usage surface and build/package claims; lower risk than the parser/server. |

## 3) What to verify per component

### A. `Server` (`Src/Server.cpp`) — trust boundary + lifecycle
**Owns:** listen socket, accept loop, per-client fd, timeouts, send loop, keep-alive policy, worker threads.

**Check:**
- **FD lifecycle:** every accepted fd is closed on every path (parse error, timeout, send failure, max-connections reject, thread-create failure). No double-close / leak.
- **Limits enforced where claimed:** `maxConnections` is capped atomically (no overshoot under races); backlog/timeout config actually applied.
- **Keep-alive framing:** connection reused only when a full request was parsed and policy allows it (`HTTP/1.1` default keep-alive unless `Connection: close`; `HTTP/1.0` only on `keep-alive`). Body framing must be complete before next request.
- **Partial I/O:** `sendAll` handles short writes and `EINTR`; `recv` handles `EINTR`/timeout/peer close. No assumption of one `recv == one request`.
- **Shutdown/lifetime:** `stop()` closes listener; workers drain (counter+CV). Destructor waits before destroying members used by workers. No use-after-free on `router_`/`staticFiles_`/config.
- **Thread safety:** per-connection state is local (`HTTPParser`, buffer, fd). Shared state is read-only during `run()` (`router_`, `staticFiles_` pointer/value as currently designed); the listener fd and connection counter are atomic. Harness is TSan-clean on libstdc++ and libc++ (see `Docs/ResultsLog.md`) — confirm no new shared mutable state sneaks in.
- **Error behavior:** malformed request -> `400` and close; accept errors don’t kill the loop unless stopping.

**Red flags / current gaps to note:** in-flight client sockets aren’t explicitly shut down on `stop()` (they drain on timeout); `setStaticRoot()`/`route()` are not synchronized for concurrent mutation during `run()` (documented as configure-before-run).

### B. `HTTPParser` (`Src/HTTPParser.cpp`) — untrusted input
**Owns:** incremental parse state, header/body framing, size limits.

**Check:**
- **State machine correctness:** incomplete data returns `Incomplete` (no crash, no false-complete); bad framing returns `Error`.
- **Framing rules:** `Content-Length` vs chunked handling, duplicate/conflicting framing rejected, chunk size parsing, CRLF expectations, trailer handling (as implemented).
- **Limits:** request line / header size / header count / total size / body size caps enforced before allocation/acceptance grows unbounded.
- **Byte handling:** works on arbitrary byte chunks (fragmented across `recv`s); no out-of-bounds on empty/short buffers.
- **Request-target/header normalization:** method/path/version parsed as expected; header name handling matches scope (case-insensitive lookup).

**Evidence:** `Tests/ParserTests.cpp` + fuzz target (`make Build/FuzzParser`); compare behavior against `Docs/HTTP-SCOPE.md`.

### C. `Router` (`Src/Router.cpp`)
**Check:** exact/param matching, `{id}` extraction, method mismatch -> `405` (not `404`) when path matches another method, no params leaking across matches, handler receives copied request with params filled.

### D. `Response` / framing (`Src/HTTPResponse.cpp`)
**Check:** status line, CRLF line endings, `Content-Length` matches actual body bytes, header emission is deterministic enough for tests, no missing blank line between headers and body.

### E. `StaticFileHandler` (`Src/StaticFileHandler.cpp`) — filesystem boundary
**Check:** root confinement (no `..` traversal / percent-decoded escape), only intended methods served, directory handling (`/` -> `index.html` as scoped), file size cap, missing/unreadable -> safe error (no path leakage), MIME fallback.

### F. Build / packaging / demo
**Check:** public headers install/export match real API (`http::`), CMake/Makefile targets compile what they claim, examples use public API only, CI covers clang+gcc, libc++, tests, fuzz smoke, and TSan/ASan/UBSan.

## 4) Cross-cutting review questions

- **Can malformed/slow input hang or exhaust memory?** (timeouts, max sizes, incremental parse)
- **Can one client affect others?** (Phase 10 concurrency, per-connection isolation, max-connections)
- **Can a response be framed wrong?** (Content-Length/body mismatch, keep-alive on incomplete body)
- **Can a path escape the static root?** (decode + normalize + root prefix check)
- **What happens on partial failure?** (`send`/`recv` errors, thread creation failure, bind/listen errors)
- **Are claims in docs true?** Cross-check `Docs/HTTP-SCOPE.md` / README against code and tests.

## 5) Evidence to collect (run, don’t assume)

```sh
make test                 # all tests, incl. the concurrency harness
./Build/ServerConcurrencyTests  # the harness on its own (after make test)
```

For TSan/ASan+UBSan and libc++ variants, use the commands in `Docs/Testing.md` — the harness binary under sanitizers is the highest-value evidence for the concurrency code.

Useful manual probes (see `Docs/Testing.md`): fragmented request, malformed header -> 400, two pipelined/keep-alive requests on one connection, `Connection: close`, slow-client + second client (concurrency).

## 6) Known limitations (context, not excuses)

- No TLS/HTTP/2; HTTP/1.1 subset only (see `Docs/HTTP-SCOPE.md`).
- Thread-per-connection model (bounded), not an event loop/pool yet; stop is not a full graceful drain of client sockets.
- Static files: GET only, whole-file read (capped), no cache/ETag/Range.
- Routes/static root are expected to be configured before `run()`.

When reviewing, treat anything outside this scope as “not claimed” — but flag it if the code/docs imply otherwise.

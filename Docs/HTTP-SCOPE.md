# HTTP Scope — what this server implements

Current phase: **Phase 10 in progress (concurrency/perf)**. Phase 9 packaged the server as a reusable library (`Include/http/`) plus an example app; Phase 10 is layering in concurrency. Everything below is what the code in `Src/` actually does today. Planned features are not listed here.

## Implemented

- TCP listener (IPv6-first) on `::1:8080` by default (private localhost). Can bind `::` for LAN/all interfaces (dual-stack IPv4 fallback when `ipv6Only=false`), or explicit IPv4 literals like `127.0.0.1`/`0.0.0.0`.
- Concurrency (Phase 10, first step): bounded thread-per-connection. Each accepted client is handled on its own worker thread, capped by `maxConnections` (default 128). A slow client does not block other clients. (No worker pool / event loop yet.)
- Request line parsing: `METHOD SP request-target SP HTTP-version CRLF`.
  Accepted versions: `HTTP/1.0`, `HTTP/1.1`.
- Header parsing: `name: value` pairs, case-insensitive names (stored
  lowercased), OWS trimming on values.
- Incremental parsing: handles fragmented input across multiple `recv()`
  calls; distinguishes `Incomplete` (need more bytes) from `Error`.
- Resource limits: request line 8 KB, per header 8 KB, 100 headers max,
  64 KB total.
- Responses: `200 OK` with a JSON body for `/health`, `/api/items`,
  `/api/items/{id}`; `404 Not Found` for unknown paths; `405 Method Not Allowed`
  for known paths with the wrong method; `400 Bad Request` on parse failure or
  early client close.
- Routing: method + path dispatch through `Router`; endpoints `/health`,
  `/api/items`, `/api/items/{id}`; unknown path -> 404, known path with wrong
  method -> 405.
- Correct framing: status line, headers, blank line, body; `Content-Length`
  matches body size.
- Request bodies: `Content-Length` (fixed) and `Transfer-Encoding: chunked`
  (decoded). Framing chosen per request; conflicting or ambiguous framing
  (both headers, duplicate `Content-Length`, unsupported coding) is rejected.
- Basic hardening: invalid header/trailer names or control chars in header/trailer
  values are rejected.
- Body size cap (1 MiB); chunked body cap enforced across chunks.
- Trailers parsed after the final chunk.
- Connection management: persistent connections (keep-alive) by default for
  `HTTP/1.1`; `Connection: close` and `HTTP/1.0` default to close. Multiple
  requests on one TCP connection supported.
- Request pipelining: leftover bytes after a complete request are preserved and
  parsed as the next request.
- Read/write/idle timeouts (30s) via `SO_RCVTIMEO`/`SO_SNDTIMEO`.
- Connection count cap (128) enforced in the accept loop.
- Client disconnects (`recv` returning 0, `send` failures) handled without
  crashing or leaking file descriptors.
- Static file serving (optional): `StaticFileHandler` serves GET requests from a
  configured root; query/fragment stripped, percent-decoded, traversal blocked,
  directory `/` maps to `index.html`. Bounded read (1 MiB max). MIME mapped by
  extension with `application/octet-stream` fallback.

## Not implemented yet

- Worker pool / event-loop (`epoll`/`poll`) concurrency models and perf baselines (rest of Phase 10).
- TLS, HTTP/2, WebSockets (later phases).

## Known limitations

- Thread-per-connection model only (bounded by `maxConnections`); no worker pool or event loop yet.
- `stop()` closes the listener but does not wake workers blocked in `recv()`: idle keep-alive clients drain on the idle timeout (30s default) rather than an explicit graceful shutdown. That's a remaining Phase 10 task.
- `HTTP/1.0` keep-alive is honoured only when explicitly requested
  (`Connection: keep-alive`); `HTTP/1.1` keep-alive is the default.
- Error responses are generic; no detail is echoed back to the client.
- Static files: GET only, no true streaming (whole file read into memory, capped
  at 1 MiB), no cache/ETag/Range support, limited MIME map.

# Security Notes

This is a learning project, not a hardened production server. It runs on loopback by default (`::1`, IPv6-first; IPv4 literals still work) and should not be exposed to untrusted networks.

## What I enforce

- Request-line, header, total-size, and body-size limits (`HTTPParser` limits).
- Bounded static file reads (1 MiB max) and root-boundary checks (path normalization + canonical root check).
- Rejection of malformed request lines, invalid header names, invalid header/trailer values (control chars), invalid/ambiguous framing, and oversized bodies.
- Idle read/write timeouts and a connection-count cap.
- Connection close on parse/protocol errors.
- Thread-safety checked with ThreadSanitizer on the concurrency harness (both libstdc++ and libc++ builds in CI); the races it found in my fd/counter bookkeeping are fixed.

## Known gaps / risks

- No TLS (plain HTTP only).
- Concurrency hardening is partial: bounded thread-per-connection with a connection cap exists, but `stop()` does not yet wake workers blocked in `recv()` — idle keep-alive clients drain on the idle timeout instead of an explicit graceful shutdown. No worker pool/event loop yet.
- No authentication, rate limiting, or request logging policy beyond minimal stderr/stdout logs.
- Error responses are generic (by design) but not a full security policy.
- Static file serving is minimal (no ETag/Range/cache controls, limited MIME map).

## Reporting / fixes

When a bug is found, I fix it and add a regression test when practical.
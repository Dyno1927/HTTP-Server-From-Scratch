# Security Notes

This is a learning project, not a hardened production server. It runs on loopback by default (`127.0.0.1`) and should not be exposed to untrusted networks.

## What I enforce

- Request-line, header, total-size, and body-size limits (`HTTPParser` limits).
- Bounded static file reads (1 MiB max) and root-boundary checks (path normalization + canonical root check).
- Rejection of malformed request lines, invalid header names, invalid header/trailer values (control chars), invalid/ambiguous framing, and oversized bodies.
- Idle read/write timeouts and a connection-count cap.
- Connection close on parse/protocol errors.

## Known gaps / risks

- No TLS (plain HTTP only).
- No concurrency hardening yet (single-threaded accept loop).
- No authentication, rate limiting, or request logging policy beyond minimal stderr/stdout logs.
- Error responses are generic (by design) but not a full security policy.
- Static file serving is minimal (no ETag/Range/cache controls, limited MIME map).

## Reporting / fixes

When a bug is found, I fix it and add a regression test when practical.
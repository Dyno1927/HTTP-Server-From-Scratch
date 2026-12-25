# Testing

## Unit tests

```sh
make test
```

Builds and runs all tests in `Tests/` (parser, router, response, static file
handler, and the Phase 10 concurrency harness). Returns non-zero on any failure.

## Sanitizers

```sh
make san          # ASan + UBSan build of the server
make clean
make CXX=clang++ CXXFLAGS="-std=c++20 -Wall -Wextra -g -O0 -IInclude -fsanitize=address,undefined" test
```

## libc++ (second standard library)

By default everything links libstdc++ (GCC's library, even under Clang). I also
run the full suite against LLVM's libc++ — on Arch that's `pacman -S libc++ libc++abi`,
on Debian/Ubuntu `apt install libc++-dev libc++abi-dev`. The only extra flag is
`-stdlib=libc++`; always `make clean` first so objects don't mix stdlibs:

```sh
make clean
make CXXFLAGS="-std=c++20 -Wall -Wextra -g -O1 -IInclude -pthread -stdlib=libc++" test

# sanitizers against libc++ (separate clean builds, as always)
make clean && make CXXFLAGS="-std=c++20 -Wall -Wextra -g -O1 -IInclude -pthread -stdlib=libc++ -fsanitize=thread" Build/ServerConcurrencyTests
./Build/ServerConcurrencyTests

make clean && make CXXFLAGS="-std=c++20 -Wall -Wextra -g -O1 -IInclude -pthread -stdlib=libc++ -fsanitize=address,undefined" Build/ServerConcurrencyTests
./Build/ServerConcurrencyTests
```

CI runs all of this in the `libcxx` job. Results from my first libc++ pass
(2026-12-25) are in [`Docs/ResultsLog.md`](ResultsLog.md).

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

## Phase 10 race/leak checks (commands)

The main vehicle is the concurrency harness binary — it exercises the server
under concurrent load and exits non-zero on TSan warnings (exit 66), so loop
it a few times per build:

```sh
make clean
make CXXFLAGS="-std=c++20 -Wall -Wextra -g -O1 -IInclude -pthread -fsanitize=thread" Build/ServerConcurrencyTests
for i in 1 2 3; do ./Build/ServerConcurrencyTests || break; done
```

This is how I found two real races on 2026-12-25 (plain-`int` listener fd
raced by `stop()` vs `accept()`, and relaxed counter ops missing
happens-before for detached workers); both are fixed and the harness is
TSan/ASan-clean on libstdc++ and libc++. Details in
[`Docs/ResultsLog.md`](ResultsLog.md).

TSAN (data races). TSAN is **not** compatible with ASan, so run it as its own build.

```sh
make clean
make CXX=clang++ CXXFLAGS="-std=c++20 -Wall -Wextra -g -O1 -IInclude -pthread -fsanitize=thread" -j4
make CXX=clang++ CXXFLAGS="-std=c++20 -Wall -Wextra -g -O1 -IInclude -pthread -fsanitize=thread" test
```

Manual smoke against the TSAN-built server:

```sh
HOST=127.0.0.1 PORT=18080 ./Build/Server &
SRV=$!
sleep 0.2

# hold one connection open, then hit /health from another
python3 - <<'PY'
import socket, threading, time

def slow():
    s = socket.create_connection(('127.0.0.1', 18080), timeout=2)
    time.sleep(1.5)
    s.close()

t = threading.Thread(target=slow); t.start(); time.sleep(0.1)
s2 = socket.create_connection(('127.0.0.1', 18080), timeout=2)
s2.sendall(b'GET /health HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n')
data = s2.recv(4096)
print(b'200 OK' in data)
s2.close(); t.join()
PY

kill $SRV
wait
```

ASan + UBSan (leaks/UB/memory bugs):

```sh
make clean
make CXX=clang++ CXXFLAGS="-std=c++20 -Wall -Wextra -g -O0 -IInclude -pthread -fsanitize=address,undefined" -j4
make CXX=clang++ CXXFLAGS="-std=c++20 -Wall -Wextra -g -O0 -IInclude -pthread -fsanitize=address,undefined" test
```

Or the Makefile shortcut for the server binary (ASan+UBSan): `make san`.

## Benchmarking (wrk)

`wrk` is handy for quick throughput/latency numbers. It wasn't installed by default here; on Arch:

```sh
# run this yourself if you want wrk
sudo pacman -S wrk
```

Run the server (pick one):

```sh
make clean && make -j4
HOST=127.0.0.1 PORT=8080 ./Build/Server
# or just: make run   (defaults to [::1]:8080)
```

Bench commands (quote the IPv6 URL in zsh, and hit `/health` — `/` is a 404 in the demo):

```sh
# baseline-ish: 100 connections, 60s
wrk -t4 -c100 -d60s --latency 'http://[::1]:8080/health'

# quick sanity
wrk -t8 -c100 -d10s --latency 'http://[::1]:8080/health'

# compare around the default maxConnections cap (128)
wrk -c50  -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c100 -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c128 -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c200 -d30s -t8 --latency 'http://[::1]:8080/health'

# over the cap on purpose (expect read/connect errors from the server closing extras)
wrk -c1000  -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c10000 -d5s  -t8 --latency 'http://[::1]:8080/health'
```

Notes:
- `wrk` is good for load/latency, not correctness. Run the TSAN build if you want race signal under load.
- Past numbers live in [`Docs/ResultsLog.md`](ResultsLog.md).

## CI

`.github/workflows/Build.yml` runs on every push/PR to `stable` and `dev`:

- matrix build with Clang and GCC + `make test`
- sanitizers: ASan+UBSan test run, TSan concurrency harness, parser fuzz smoke
- `libcxx` job: full test suite + TSan/ASan harness runs against libc++
- CMake build + `ctest` + install/consume smoke test, and the Docker image

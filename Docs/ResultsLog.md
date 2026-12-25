# Results Log

Benchmark / check results I actually ran (or we ran together). Raw numbers, no victory lap.

> Easter egg for future me: if the p99 ever hits 1 second on `/health`, something is on fire. Probably not the CPU.

## 2026-12-18 — Phase 10 first wrk pass (thread-per-connection)

Setup:
- Build: `make clean && make -j4` (normal build)
- Server: demo app on `[::1]:8080` (`make run` / default)
- Endpoint: `http://[::1]:8080/health` (200 JSON)
- Tool: `wrk`
- Note: `maxConnections` default is 128 in server config, so runs above that are expected to get dropped connections.

### Run A — quick baseline (60s)

Command:

```sh
wrk -t4 -c100 -d60s --latency 'http://[::1]:8080/health'
```

Result:

```text
Running 1m test @ http://[::1]:8080/health
  4 threads and 100 connections
  Thread Stats   Avg      Stdev     Max   +/- Stdev
    Latency   455.69us  301.36us  11.08ms   76.49%
    Req/Sec    44.49k     4.14k   67.93k    72.71%
  Latency Distribution
     50%  446.00us
     75%  630.00us
     90%  759.00us
     99%    1.41ms
  10624839 requests in 1.00m, 1.09GB read
Requests/sec: 177057.01
Transfer/sec:     18.57MB
```

### Run B — mixed sanity checks (same session)

Commands / results:

```sh
wrk -c100 -d10s -t8 --latency 'http://[::1]:8080/health'
```

```text
Latency   453.14us  268.34us  12.09ms   78.53%
Req/Sec    22.78k     3.28k   43.45k    73.25%
50%  432.00us  75%  573.00us  90%  722.00us  99%  1.25ms
1813232 requests in 10.01s, 190.22MB read
Requests/sec: 181169.06
Transfer/sec:     19.01MB
```

```sh
wrk -c1000 -d5s -t8 --latency 'http://[::1]:8080/health'
```

```text
Latency   748.01us    1.15ms  71.29ms   91.57%
Req/Sec    15.29k     8.57k   37.01k    61.75%
50%  426.00us  75%  0.90ms  90%  1.71ms  99%  4.83ms
610270 requests in 5.07s, 64.02MB read
Socket errors: connect 0, read 163810, write 0, timeout 0
Requests/sec: 120334.71
Transfer/sec:     12.62MB
```

```sh
wrk -c10000 -d5s -t8 --latency 'http://[::1]:8080/health'
```

```text
Latency   798.54us    0.88ms  16.34ms   89.09%
Req/Sec    20.98k    10.64k   44.77k    57.60%
50%  538.00us  75%  1.00ms  90%  1.76ms  99%  4.24ms
522391 requests in 5.07s, 54.80MB read
Socket errors: connect 8987, read 202803, write 0, timeout 0
Requests/sec: 103099.17
Transfer/sec:     10.82MB
```

```sh
wrk -c100 -d10s -t1 --latency 'http://[::1]:8080/health'
```

```text
Latency   458.50us  164.54us   3.07ms   64.80%
Req/Sec   113.14k     3.59k  118.24k    63.00%
50%  450.00us  75%  578.00us  90%  654.00us  99%  0.89ms
1126283 requests in 10.01s, 118.15MB read
Requests/sec: 112533.32
Transfer/sec:     11.81MB
```

```sh
wrk -c1000 -d30s -t8 --latency 'http://[::1]:8080/health'
```

```text
Latency     0.86ms    0.96ms  25.45ms   91.63%
Req/Sec    12.90k     6.60k   33.94k    65.05%
50%  653.00us  75%  1.07ms  90%  1.67ms  99%  4.61ms
3079335 requests in 30.10s, 323.04MB read
Socket errors: connect 0, read 1275873, write 0, timeout 0
Requests/sec: 102308.56
Transfer/sec:     10.73MB
```

### Run C — comparable cap sweep (clean baseline set)

Commands:

```sh
wrk -c50  -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c100 -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c128 -d30s -t8 --latency 'http://[::1]:8080/health'
wrk -c200 -d30s -t8 --latency 'http://[::1]:8080/health'
```

Summary:

| conns | req/s | p50 | p75 | p90 | p99 | errors |
|---:|---:|---:|---:|---:|---:|---|
| 50  | 179,736.85 | 212us | 264us | 353us | 0.52ms | none |
| 100 | 181,942.02 | 430us | 574us | 651us | 0.95ms | none |
| 128 | 182,149.62 | 578us | 793us | 0.88ms | 1.37ms | none |
| 200 | 132,549.71 | 626us | 0.95ms | 1.41ms | 3.80ms | read 823,784 |

Raw outputs:

```text
c=50
  Latency   222.53us  123.03us   5.41ms   80.03%
  Req/Sec    22.58k     1.63k   35.53k    78.11%
  5410067 requests in 30.10s, 567.54MB read
  Requests/sec: 179736.85  Transfer/sec: 18.86MB

c=100
  Latency   445.97us  199.87us   7.93ms   72.89%
  Req/Sec    22.87k     1.81k   43.40k    85.21%
  5476479 requests in 30.10s, 574.51MB read
  Requests/sec: 181942.02  Transfer/sec: 19.09MB

c=128
  Latency   603.93us  285.15us  17.90ms   75.58%
  Req/Sec    22.92k     1.96k   46.29k    82.90%
  5482704 requests in 30.10s, 575.16MB read
  Requests/sec: 182149.62  Transfer/sec: 19.11MB

c=200
  Latency   776.73us  737.14us  18.66ms   91.45%
  Req/Sec    16.69k     6.21k   54.12k    72.46%
  3987926 requests in 30.09s, 418.35MB read
  Socket errors: connect 0, read 823784, write 0, timeout 0
  Requests/sec: 132549.71  Transfer/sec: 13.91MB
```

### What this means (so far)

- Under the default cap (`maxConnections=128`), the `/health` path stayed clean and fast on loopback (~180k req/s, sub-ms p99).
- Past the cap, the server drops extra connections (by design right now), which shows up as wrk read/connect errors and lower effective throughput. That's protection, not graceful load shedding.
- This is a loopback micro-benchmark of one tiny endpoint. Good baseline signal, not a full Phase 10 performance story.

## 2026-12-25 — Lesson 1: sanitizers on both stdlibs (libstdc++ + libc++)

I built the concurrency harness (`Tests/ServerConcurrencyTests.cpp`) under TSan
and ASan+UBSan, against libstdc++ (default) and libc++ 23 (`-stdlib=libc++`),
separate `make clean` builds each time. Commands are in `Docs/Testing.md`.

### TSan found two real races (libstdc++ build)

1. `serverFd_` was a plain `int`: `stop()` wrote it (`Src/Server.cpp:396`)
   while the accept thread read it in `accept()` (`Src/Server.cpp:226`).
   Fixed by making it `std::atomic<int>` with an `exchange(-1)` in `stop()`
   (exactly one caller owns the fd now).
2. Detached workers did their final `activeConnections_` decrement with
   `memory_order_relaxed` and exited unjoined, so there was no happens-before
   between their last access and `Server` destruction. Fixed with
   `acq_rel` RMWs / `acquire` loads so the counter's RMW chain synchronizes
   worker exit with the destructor.

Pre-fix: exit 66, 4 warnings per run, all five harness scenarios still passing
(races ≠ wrong answers, which is exactly why I needed TSan). Post-fix below.

### Results (post-fix, final code)

| Build | Runs | Result |
|---|---|---|
| TSan, libstdc++ | 8 (5 + 3 re-verified) | exit 0, 0 warnings |
| TSan, libc++ 23 | 3 | exit 0, 0 warnings |
| ASan+UBSan, libstdc++ | 4 | exit 0, 0 reports (incl. leaks) |
| ASan+UBSan, libc++ 23 | 3 | exit 0, 0 reports (incl. leaks) |
| Normal `make test`, both stdlibs | 1 each | all pass, no compiler warnings |

One self-inflicted note for future me: I first made the counter *loads*
`acq_rel` too, which is invalid — `load()` only allows
relaxed/acquire/seq_cst. The normal `-O0` build's libstdc++ assertions caught
it instantly. The sanitizers hadn't complained because x86 makes it harmless
there. Load orderings now: RMW `acq_rel`, loads `acquire`.

CI now covers all of this: the `sanitizers` job runs the TSan harness
(libstdc++), and a new `libcxx` job runs `make test` + TSan + ASan harnesses
against libc++. The races were in my code, not in either stdlib — both
libraries agree the fixed code is clean.

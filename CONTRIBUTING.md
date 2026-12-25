# Contributing

Cool that you want to poke at this.

## Quick setup

```sh
git clone https://github.com/Dyno1927/HTTP-Server-From-Scratch.git
cd HTTP-Server-From-Scratch
make
make test
```

You’ll need Clang (or GCC) and Make. For the CMake/library flow you’ll also need CMake. I build against both libstdc++ and LLVM's libc++ in CI — if you have libc++ installed, `-stdlib=libc++` in `CXXFLAGS` is the only extra flag you need.

```sh
cmake -S . -B Build/cmake -DCMAKE_INSTALL_PREFIX=$PWD/Build/install
cmake --build Build/cmake -j4
ctest --test-dir Build/cmake --output-on-failure
```

## Workflow

- `dev` is where the work happens.
- `stable` is the green/release branch.
- Small fixes can go straight to `dev`; bigger work gets a `feature/...`, `fix/...`, `chore/...`, or `docs/...` branch.

## Before opening a PR

- Run `make test`.
- If you touched concurrency or socket/fd lifecycle, run the harness under TSan and ASan+UBSan too (commands in `Docs/Testing.md`) — races in this code are timing bugs and tests alone won't catch them.
- If you touched the CMake/library surface, run the CMake build + `ctest` too.
- Keep the change focused. No drive-by refactors.
- Update docs when behavior or the public API changes.

## Style / conventions

- C++20, built with Clang/GCC.
- Follow the existing naming/layout in the repo.
- Keep comments short and only where they actually help.

## Reporting bugs / ideas

Open an issue with a repro (curl command, payload, or small program) and your compiler/OS. For security stuff, see [Docs/SECURITY.md](Docs/SECURITY.md).

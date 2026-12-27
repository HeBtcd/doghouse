<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/hero-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/hero-light.svg">
  <img alt="doghouse" src="assets/hero-dark.svg" width="100%">
</picture>

# doghouse

[English](README.md) / [简体中文](README.zh-CN.md)

Header-only C++20 deterministic simulation library: paged CoW timelines, `PersistentMap` subtree diffs, `Dual<K>` forward-mode autodiff, Adam, and MAP-Elites. Inspired by Kyle Kukshtel's [Your Game Is A Harness](https://kylekukshtel.com/ai-harness-engineering-game-development-claude-code).

* Pure transitions `State + Command + Data -> Result<State>` with explicit command, RNG, and rule-data inputs
* Paged CoW `Timeline` (`fork`, `rewind`, `seek`, `evaluate`, `refold`) with structural page sharing across branches
* `PersistentMap` structural-sharing diff; `IndexedDeltaView` sparse per-step delta views
* `Dual<K>` forward-mode automatic differentiation, order-preserving parallel batches, Adam, and MAP-Elites
* `dogpark` combat/camera example, C API (`capi.h`), optional [`okdiff`](https://github.com/HeBtcd/okdiff) frame-sequence diffing

## Getting Started

CMake 3.20+, C++20. Link `dog_core` or build demo and tests:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build --output-on-failure && ./build/dogpark_demo
```

```cpp
#include <dog/timeline.hpp>

// Define initial(Data) -> State and transition(State, Command, Data) -> Result<State>
dog::Timeline<Move> run(2);
run.push(1);
run.push(1);                      // state == 4

auto alt = run.fork(1);           // CoW branch at step 1
alt->push(-1);                    // alt == 0, parent state unchanged

auto replayed = run.evaluate(2, 3); // replay recorded inputs with speed=3 -> 6
```

[`tests/core.cpp`](tests/core.cpp) · [`examples/dogpark/`](examples/dogpark/main.cpp) · [`dynamics`](https://github.com/HeBtcd/dynamics) · [MIT](LICENSE)

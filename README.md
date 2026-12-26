# doghouse

[English](README.md) / [简体中文](README.zh-CN.md)

Header-only C++20 library for deterministic game simulation outside Unity or Unreal.

* Pure `State + Command + Data -> Result<State>` transitions take explicit inputs so replays match
* Paged CoW `Timeline` (`fork`, `rewind`, `seek`, `evaluate`, `refold`) shares history across branches without altering parent runs
* `PersistentMap` skips shared subtrees when diffing states, while `IndexedDeltaView` reads sparse per-step deltas
* Differentiates simulations with `Dual<K>` forward-mode automatic differentiation, runs ordered parallel batches, and tunes parameters via Adam and MAP-Elites
* Ships with the `dogpark` combat & spring-camera demo, a C API (`capi.h`), and optional [`okdiff`](https://github.com/HeBtcd/okdiff) frame-sequence diffing

## Getting Started

Requires CMake 3.20+ and C++20. Link `dog_core` or build the demo and tests:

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
alt->push(-1);                    // alt == 0, parent intact

auto fast = run.evaluate(2, 3);   // replay original inputs at speed=3 -> 6
```

See [`tests/core.cpp`](tests/core.cpp), [`examples/dogpark/`](examples/dogpark/main.cpp), and [`dynamics`](https://github.com/HeBtcd/dynamics). [MIT](LICENSE).

# doghouse

[English](README.md) / [简体中文](README.zh-CN.md)

Replay a game simulation outside the engine. Record the commands once, branch at an earlier step to try another move, or replay the same inputs under different rules.

## Run the combat example

Use CMake 3.20 or later, a C++20 compiler and a C compiler for the C binding tests. Run from the repository root.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./build/dogpark_demo
```

The three test suites cover the core, the arena and the C API. [Dogpark](examples/dogpark/main.cpp) runs five experiments. In the fourth, the same combat script runs with different movement, attack and camera parameters. Compare the original damage with the damage after replay. Timings depend on the machine.

## Try two alternatives

Link the header-only `dog_core` target with CMake or add `include/` to your include path. In this example two steps forward reach position 4. Reversing the second step brings the branch back to 0. Replaying both original steps at speed 3 reaches 6. The original history stays intact.

```cpp
#include <dog/timeline.hpp>

struct Movement {
    using State = int;
    using Data = int;
    using Command = int;
    using Output = void;

    static State initial(Data) { return 0; }
    static dog::Result<State> transition(State x, Command direction, Data speed) {
        return {x + direction * speed};
    }
};

int main() {
    dog::Timeline<Movement> run(2);
    if (!run.push(1) || !run.push(1)) return 1;

    auto alternate = run.fork(1);
    if (!alternate || !alternate->push(-1)) return 1;
    auto faster = run.evaluate(2, 3);
    return run.head() == 4 && alternate->head() == 0
        && faster && faster->state == 6 ? 0 : 1;
}
```

[Machine](include/dog/world.hpp) checks the signatures of `initial` and `transition`. Record elapsed time, random choices and external observations whenever they influence a transition. Reading hidden global state can make a replay diverge.

## Choose a history operation

| Goal | [Timeline](include/dog/timeline.hpp) |
| --- | --- |
| Inspect a state | `seek(0)` returns the root. Inputs and results start at step 1. Missing steps return an empty optional. |
| Try another command | `fork(n)` shares history pages. Mutating a branch leaves its siblings intact. `rewind(n)` drops the suffix on the current branch. |
| Compare rules | `evaluate(n, data)` replays a prefix without recording. `refold(data)` rebuilds this timeline's checkpoints. |
| Resume a saved state | `Timeline<M>::from(state, data)` fixes the root even when rules change. Ordinary timelines recompute the root from the new data. |

One `push` records one transition. A span command is copied, including an empty batch. Other commands must own their replay data. The default checkpoint interval is 64 steps. Zero disables checkpoints.

## Inspect motion

The optional [okdiff](https://github.com/HeBtcd/okdiff) submodule requires Zig 0.17. Use a fresh frame directory. These commands use a POSIX shell.

```sh
git submodule update --init okdiff
(cd okdiff && zig build -Doptimize=ReleaseFast)
./build/dogpark_demo --dump-frames frames
./okdiff/zig-out/bin/okdiff --trace frames trail.png --json
```

Dogpark writes 40 PNGs at 256 × 128. The trace combines them into one image and reports sequence totals such as `activePixels` and `reversalPixels`.

## Further examples

- [Core tests](tests/core.cpp) cover replay, sparse changes and explicit roots. [Persistent maps](include/dog/map.hpp) skip shared subtrees during comparison.
- [Batch jobs](include/dog/batch.hpp) preserve result order. [Search](include/dog/solve.hpp) includes MAP-Elites and Adam. Some parallel C++ standard library builds need TBB.
- [C bindings](examples/dogpark/dog/capi.h) expose the arena. Use `dog_default_data()` to initialize rules. Set `-DDOGHOUSE_BUILD_DOGPARK=OFF` for the core alone.

# doghouse

Doghouse is a C++20 library for replayable simulation, branching, parallel experiments and numeric search. Link the header-only `dog_core` target. Standalone builds include [Dogpark](examples/dogpark/main.cpp). Use `-DDOGHOUSE_BUILD_DOGPARK=OFF` for the core and its tests alone.

## Simulation

A [machine](include/dog/world.hpp) defines `State`, `Command`, `Data` and `Output`. Its two operations are `M::initial(data) -> State` and `M::transition(state, command, data) -> dog::Result<State, Output>`. Set `Output = void` for state-only transitions. There is no machine instance. To try one command, call the transition directly.

Each input is a value. Record external observations, choices and elapsed time when they affect future transitions. A delayed action can retain its operation, arguments and due step as state. Replay cannot reproduce hidden mutable globals, aliased external data or callbacks with unrecorded effects. The type check only checks the call signatures.

[Timeline](include/dog/timeline.hpp) and its [Stream alias](include/dog/stream.hpp) share one implementation. One `push(cmd)` records one transition. An input of type `std::span<const T>` records the whole batch, including an empty batch, in owned storage. Spans read back from the timeline borrow storage until the next mutation. Other command types must own the data needed for replay.

| Question | Operation |
|---|---|
| Initial or later state | `seek(n)` for 0 through `tick()`, or `head()` for the current state |
| Input or result of a transition | `input(n)`, `at(n)` and `evaluate(n, data)` start at 1 |
| Latest transition | `last()` is empty at zero. `output()` requires a completed transition and a non-void output |
| Every transition in (a, b] | `visit(a, b, visitor)` passes step, input and result in order |
| Independent continuation | `fork(n)` shares pages and copies fixed state and data |
| Drop a suffix | `rewind(n)` truncates this branch |
| Change parameters | `evaluate` replays a prefix without recording. `refold` rebuilds checkpoints for the full history |

Missing steps yield an empty optional. Invalid rewind and visit ranges return false. A full 32-bit step counter prevents another push. A zero stride disables checkpoints. A head fork has constant cost in history length for fixed state and data. A historical fork also trims the index and replays from the preceding checkpoint. Writes detach at most one partial input page and one partial checkpoint page plus index paths.

## Observation and parallelism

- [Batch operations](include/dog/batch.hpp) preserve job order. Use independent writes and nonthrowing workers. Scheduling depends on the C++ standard library. Some libstdc++ builds require TBB. `step_parallel<M>` and `WorldBatch::step_all<M>` retain state only.
- `PersistentArray` branches share storage. Its pool must outlive every branch. `diff_against(other, equal, emit)` skips shared nodes and compares distinct leaves using the caller's equivalence relation.
- [IndexedDeltaView](include/dog/view.hpp) publishes net changes in ID order. `mark_dirty(id)` returns false out of range. `commit(project, equal, emit)` takes a projection returning an optional row. Use `visit` to observe intermediate events.
- [Frame history](include/dog/frame.hpp) belongs to the renderer. `history_suffix(oldest_first, next, compatible)` walks backward while each newer/older pair passes the effect's predicate. `follows` is a strict adjacent-frame predicate. `same_view` compares view, eye and epoch only.

## Numeric search

[Adam](include/dog/solve.hpp) accepts a loss returning [Dual<K>](include/dog/dual.hpp) with automatic or explicitly supplied derivatives. At a kink, conflicting directional derivatives yield NaN in the affected components. Adam reports nonfinite loss or derivatives with a domain error. Loss-based stopping is opt-in. Zero evaluations leave `final_loss` empty.

MAP-Elites uses closed axis bounds. Out-of-range samples count toward `evals` and `outside` and do not occupy cells. Invalid grid dimensions or bounds raise an invalid argument. Measure elapsed time at the caller.

## Dogpark C binding

The optional `dog_capi` target exports [dog/capi.h](examples/dogpark/dog/capi.h) for the arena example. Recompile C clients with this header. Pass explicit rules from `dog_default_data()`. Step, seek, rewind, head and refold return 1 on success and 0 on failure. Missing forks return null. A null handle has tick -1. With count zero a null command pointer represents an empty batch. With positive count it fails without advancing. The arena checksum is a diagnostic digest. Compare full states when exact equality matters.

## Decoupled Visual Trace (`okdiff` Submodule)

[`okdiff/`](okdiff/README.md) is included as a standalone Zig 0.17 SIMD git submodule (independent of `include/dog/`). To inspect the example trajectory, render the frames and run the trace command.

```sh
git submodule update --init
cd okdiff && zig build -Doptimize=ReleaseFast && cd ..
./build/dogpark_demo --dump-frames frames
./okdiff/zig-out/bin/okdiff --trace frames trail.png --delta-bin energy.bin --json
```

## Build & Test

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release
./build/dogpark_demo
```

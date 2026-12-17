# doghouse

Doghouse is a C++20 library for replayable simulation, branching, parallel experiments and numeric search. Link the header-only `dog_core` target. Standalone builds include [Dogpark](examples/dogpark/main.cpp). Use `-DDOGHOUSE_BUILD_DOGPARK=OFF` for the core and its tests alone.

## Simulation

A [machine](include/dog/world.hpp) defines `State`, `Command`, `Data` and `Output`. Its two operations are `M::initial(data) -> State` and `M::transition(state, command, data) -> dog::Result<State, Output>`. Set `Output = void` for state-only transitions. There is no machine instance. To try one command, call the transition directly.

Each input is a value. Record external observations, choices and elapsed time when they affect future transitions. A delayed action can retain its operation, arguments and due step as state. Replay cannot reproduce hidden mutable globals, aliased external data or callbacks with unrecorded effects. The type check only checks the call signatures.

[Timeline](include/dog/timeline.hpp) and its [Stream alias](include/dog/stream.hpp) share one implementation. One `push(cmd)` records one transition. An input of type `std::span<const T>` records the whole batch, including an empty batch, in owned storage. Spans read back from the timeline borrow storage until the next mutation. Other command types must own the data needed for replay.

| Question | Operation |
|---|---|
| Start from an existing state | `Timeline<M>::from(state, data, stride)` creates a new history at step zero |
| Initial or later state | `seek(n)` for 0 through `tick()`, or `head()` for the current state |
| Input or result of a transition | `input(n)`, `at(n)` and `evaluate(n, data)` start at 1 |
| Latest transition | `last()` is empty at zero. `output()` requires a completed transition and a non-void output |
| Every transition in (a, b] | `visit(a, b, visitor)` passes step, input and result in order |
| Independent continuation | `fork(n)` shares pages and copies fixed state and data |
| Drop a suffix | `rewind(n)` truncates this branch |
| Change parameters | `evaluate` replays a prefix without recording. `refold` rebuilds checkpoints for the full history |

A normal timeline derives its initial state from `M::initial(data)` each time the parameters change. A timeline created with `from` keeps its supplied root through `fork`, `rewind`, `evaluate` and `refold`. It owns a fresh command history. Any time or external state needed to continue belongs in the supplied values.

```cpp
auto new_run = dog::Timeline<B>::from(old_run.head(), new_rules);
```

Here B must accept the supplied state. Copying a pointer inside a state still shares the pointee.

Missing steps yield an empty optional. Invalid rewind and visit ranges return false. History positions, checkpoint strides and visitor steps use `uint64_t`. A full counter prevents another push. A zero stride disables checkpoints. A head fork has constant cost in history length for fixed state and data. A historical fork also trims the index and replays from the preceding checkpoint. Writes detach at most one partial input page and one partial checkpoint page plus index paths.

## Observation and parallelism

- [parallel_map](include/dog/batch.hpp) preserves job order. Each job chooses the result to retain. Use independent writes and nonthrowing workers. Scheduling depends on the C++ standard library. Some libstdc++ builds require TBB.
- [PersistentMap<Key, Value>](include/dog/map.hpp) uses unsigned integer addresses. Copy a map to share its root, then use `set`, `erase` or `truncate(first_removed)`. `find` returns a borrowed pointer or null. `diff_against(other, equal, emit)` skips shared subtrees and emits `(key, left, right)` in key order. Null identifies the missing side. Read pointers are valid until mutation of their owning map.
- `PersistentArray` uses the same index with a fixed dense range. Its diff callback receives references. Arrays and maps copy only shared paths during writes. A supplied memory resource must outlive all branches and support their threading model.
- [IndexedDeltaView](include/dog/view.hpp) publishes net changes in ID order. `mark_dirty(id)` returns false out of range. `commit(project, equal, emit)` takes a projection returning an optional row. Use `visit` to observe intermediate events.
- [Frame history](include/dog/frame.hpp) belongs to the renderer. `history_suffix(oldest_first, next, compatible)` walks backward while each newer/older pair passes the effect's predicate. `follows` is a strict adjacent-frame predicate. `same_view` compares view, eye and epoch only.

### Migrating existing callers

Use a vector and `parallel_map` in place of `WorldBatch` and `step_parallel`. Replace `array.set_transient(i, v, edit_id)` with `array.set(i, v)`. Copy a command log and call `truncate(count)` to keep a prefix. The map also backs the paged history index.

## Numeric search

[Adam](include/dog/solve.hpp) accepts a loss returning [Dual<K>](include/dog/dual.hpp) with automatic or explicitly supplied derivatives. At a kink, conflicting directional derivatives yield NaN in the affected components. Adam reports nonfinite loss or derivatives with a domain error. Loss-based stopping is opt-in. Zero evaluations leave `final_loss` empty.

MAP-Elites uses closed axis bounds. Out-of-range samples count toward `evals` and `outside` and do not occupy cells. Invalid grid dimensions or bounds raise an invalid argument. Measure elapsed time at the caller.

## Dogpark C binding

The optional `dog_capi` target exports [dog/capi.h](examples/dogpark/dog/capi.h) for the arena example. The arena state layout and history arguments changed. Recompile C clients with this header. Step positions and strides use `uint64_t`. The signed C tick query reserves -1 for null, so the C binding stops advancing at `INT64_MAX`. Pass explicit rules from `dog_default_data()`. Step, seek, rewind, head and refold return 1 on success and 0 on failure. Missing forks return null. With count zero a null command pointer represents an empty batch. With positive count it fails without advancing. The arena checksum is a diagnostic digest. Compare full states when exact equality matters.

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

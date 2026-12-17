# doghouse

Zero-dependency C++20 computable world core (`namespace dog`) for deterministic simulation, high-throughput branching, incremental delta projection, quality-diversity search, and forward-mode automatic differentiation.

## Core Primitives (`include/dog/`)

| Header | Primitive | Role |
|---|---|---|
| [`batch.hpp`](include/dog/batch.hpp) | `dog::parallel_map`, `dog::step_parallel` | Independent work over a shared seed with ordered results. |
| [`stream.hpp`](include/dog/stream.hpp) | `dog::Machine`, `dog::Result`, `dog::Stream` | State and output are independent. One input per step, strict bounds, checkpointed branches and ordered output ranges. |
| [`frame.hpp`](include/dog/frame.hpp) | `dog::FrameStamp` | Decide whether a view can reuse history across render frames with independent simulation steps. |
| [`dual.hpp`](include/dog/dual.hpp) | `dog::Dual<K>` | Forward-mode dual numbers (`val`, `grad[K]`) and differentiable math (`sqrt`, `exp`, `expm1`, `sin`, `cos`, `abs`, `max`, `min`, `clamp`, `isfinite`, `primal`) |
| [`world.hpp`](include/dog/world.hpp) | `dog::LinearSim`, `dog::SlabPool<T>`, `dog::PersistentArray<V>`, `dog::WorldBatch<S>` | Concept-checked deterministic sim interface, chunked free-list slab allocator, 32-way bitmapped persistent radix trie with `edit_id` transient batching and O(1) subtree-skipping `diff_against`, and contiguous world storage |
| [`timeline.hpp`](include/dog/timeline.hpp) | `dog::CommandLog<C>`, `dog::Timeline<Sim>` | Shared pages for commands and checkpoints for `step`, `seek`, `rewind`, `fork`, and `refold` |
| [`view.hpp`](include/dog/view.hpp) | `dog::IndexedDeltaView<P>` | Zero-allocation generation-stamped DBSP indexed Z-set delta projector (`mark_dirty`, `commit`) |
| [`solve.hpp`](include/dog/solve.hpp) | `dog::run_map_elites`, `dog::adam_solve<K>` | Deterministic 2D MAP-Elites behavioral archive illumination and cosine-annealed Adam optimizer over `Dual<K>` |
| [`capi.h`](include/dog/capi.h) | `dog_timeline_t` C99 ABI | Shared-library boundary (`dog_capi`) exposing timeline create/step/seek/rewind/fork/refold/head/tick |

## Forking and parallel execution

`fork(tick())` shares both histories and copies the current state, parameters and simulation object. Its work is independent of history length for fixed-size values. Each writer detaches at most its partial command page (64 batches) and partial checkpoint page (8 states). A historical fork trims the index down to the requested prefix and replays fewer than one checkpoint interval. The index uses 16-way path copying with bounded depth for 32-bit steps. A large individual batch or expensive state copy can still dominate. Views from `log().at()` borrow storage until mutation.

`stream.evaluate(n, params)` replays original inputs through step n under new data without modifying the source or building checkpoints. Use `fork` when you want to append a different future, and `refold` to retain a new history of checkpoints.

[`batch.hpp`](include/dog/batch.hpp) exposes `parallel_map(seed, jobs, run)` for ordered independent experiments and `step_parallel` for `WorldBatch`. The serial `step_all` remains available. These use the C++ parallel execution policy, whose scheduling depends on the platform standard library. MSVC uses its worker pool. Some libstdc++ configurations require TBB for parallel execution. Keep the seed read-only for the whole batch and mutate only private forks. Workers must not throw or depend on execution order. Output order equals job order. PersistentArray branches share nodes with atomic ownership and synchronize slab allocation. The pool must outlive every branch. Concurrent mutation of the same branch is unsupported.

## State and output

An empty machine type defines `State`, `Command`, `Data`, `Output`, static `initial(data)` and static `transition(state, command, data)`. Both functions are noexcept. Transition returns `dog::Result<State, Output>`. Each transition reads only its inputs. Keep all mutable facts that affect the future in State. The type check rejects machine instance fields. Callers remain responsible for termination, deterministic arithmetic, external observations and the absence of mutable global or aliased state.

`dog::Stream<M> stream(data)` starts at step zero with a value-initialized output. `push(cmd)` records one command. `head()` and `output()` read its results. `at(n)`, `input(n)` and `fork(n)` return empty optionals for invalid requests. Inputs start at step one. `rewind(n)` truncates, while `refold(data)` recomputes from the original commands. Invalid rewind, visit, and exhausted step counters return false without advancing.

`visit(after, through, visitor)` reads steps in (after, through] as (step, command, entry). Keep one cursor per consumer. Repeated frames may consume an empty interval. Restore the cursor with the matching branch, or start a new epoch and discard incompatible presentation history. `FrameStamp::follows` permits repeated and skipped simulation steps within adjacent frames of the same view, eye, epoch, resolution and resource generation. Record cuts and incompatible forks as new epochs. The renderer owns the history buffers.

## Example & Tests

- [`examples/dogpark/`](examples/dogpark/main.cpp): Deterministic arena simulation (`ArenaSim`, `ArenaBatchSoA`, differentiable 2nd-order camera dynamics) exercising all four primitives end to end (`dogpark_demo`, or `--dump-frames <dir>` to emit PNG frames for `okdiff --trace`).
- [`tests/dog_tests.cpp`](tests/dog_tests.cpp): Zero-dependency verification suite (`dog_tests`) covering `Dual<3>` vs finite differences, `Timeline` seek/rewind/fork/refold, `SlabPool` + `PersistentArray` zero-leak equivalence, `IndexedDeltaView` bit-exact delta parity, `run_map_elites` + `adam_solve` convergence, and `dog_capi` DLL round-trip.

## Decoupled Visual Trace (`okdiff` Submodule)

[`okdiff/`](okdiff/README.md) is included as a standalone Zig 0.17 SIMD git submodule (zero coupling into `include/dog/`). Render any `Timeline` window as PNG frames and condense it into a single chromatic motion-trail & reversal map:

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

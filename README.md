# doghouse

Zero-dependency C++20 computable world core (`namespace dog`) for deterministic simulation, high-throughput branching, incremental delta projection, quality-diversity search, and forward-mode automatic differentiation.

## Core Primitives (`include/dog/`)

| Header | Primitive | Role |
|---|---|---|
| [`dual.hpp`](include/dog/dual.hpp) | `dog::Dual<K>` | Forward-mode dual numbers (`val`, `grad[K]`) and differentiable math (`sqrt`, `exp`, `expm1`, `sin`, `cos`, `abs`, `max`, `min`, `clamp`, `isfinite`, `primal`) |
| [`world.hpp`](include/dog/world.hpp) | `dog::LinearSim`, `dog::SlabPool<T>`, `dog::PersistentArray<V>`, `dog::WorldBatch<S>` | Concept-checked deterministic sim interface, chunked free-list slab allocator, 32-way bitmapped persistent radix trie with `edit_id` transient batching and O(1) subtree-skipping `diff_against`, and contiguous parallel rollout batch |
| [`timeline.hpp`](include/dog/timeline.hpp) | `dog::CommandLog<C>`, `dog::Timeline<Sim>` | Flat command log with periodic checkpointing for `step`, `seek`, `rewind`, `fork`, and `refold` |
| [`view.hpp`](include/dog/view.hpp) | `dog::IndexedDeltaView<P>` | Zero-allocation generation-stamped DBSP indexed Z-set delta projector (`mark_dirty`, `commit`) |
| [`solve.hpp`](include/dog/solve.hpp) | `dog::run_map_elites`, `dog::adam_solve<K>` | Deterministic 2D MAP-Elites behavioral archive illumination and cosine-annealed Adam optimizer over `Dual<K>` |
| [`capi.h`](include/dog/capi.h) | `dog_timeline_t` C99 ABI | Shared-library boundary (`dog_capi`) exposing timeline create/step/seek/rewind/fork/refold/head/tick |

## Example & Tests

- [`examples/dogpark/`](examples/dogpark/main.cpp): Deterministic arena simulation (`ArenaSim`, `ArenaBatchSoA`, differentiable 2nd-order camera dynamics) exercising all four primitives end to end (`dogpark_demo`).
- [`tests/dog_tests.cpp`](tests/dog_tests.cpp): Zero-dependency verification suite (`dog_tests`) covering `Dual<3>` vs finite differences, `Timeline` seek/rewind/fork/refold, `SlabPool` + `PersistentArray` zero-leak equivalence, `IndexedDeltaView` bit-exact delta parity, `run_map_elites` + `adam_solve` convergence, and `dog_capi` DLL round-trip.

## Build & Test

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release
./build/dogpark_demo
```

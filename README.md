# doghouse

Deterministic pure-functional gameplay simulation, property fuzzing, performance-closure profiling, and engine-bridge verification workspace (`dog-fold`, `dog-play`, `fisher`, `assay`) across TypeScript, C# (.NET 8 / Unity 6), and C++20 (UE5).

## Components

| Module | Role | Entry / Verification |
|---|---|---|
| `dog-fold` | Pure ECS/sim runner (`dog.game` stdio/TCP host, `walk`, `diff`, batch `behavior`, git worktree `bisect`), Unity C# & UE5 C++20 contracts (`Dog.Sim`, `Dog.Reconcile`, `Dog.Capture`, `Dog.Bridge`), Lean 4 core proofs | `dog-fold/ts/serve/cli.mjs`, `dog-fold/csharp/unity/`, `dog-fold/cpp/ue/`, `dog-fold/proofs/` |
| `dog-play` | Seeded `dog.game` crash/assertion fuzzer, delta-debugging minimizer, `dog.data` sweep | `node dog-play/bin/dog-play.mjs` (`fuzz`, `sweep`) |
| `fisher` | Per-tick timing profiler enforcing `residual_ns = total_ns - sum(parts)` closure and permutation noise floors | `node node_modules/tsx/dist/cli.mjs fisher/src/cli.ts` (`measure`, `record`, `floor`, `diff`, `walk`) |
| `assay` | Zero-dependency `StateTree` diff, validation, prefixed merge, attestation skeleton, and checker | `node node_modules/tsx/dist/cli.mjs assay/cli.ts` |
| `examples/dogpark` | Deterministic arena example composing `dog-fold` engine contracts | `dotnet build examples/dogpark/csharp/Dogpark.sln -c Release` |

## Host Requirements & Tests

Requires Node.js `>=20`, .NET 8 SDK (C# contracts & `examples/dogpark/csharp`), MSVC/Clang C++20 compiler (`dog-fold/cpp/ue-shim` + `examples/dogpark/cpp`), and Lean 4/`lake` for the `dog-core-oracle` differential test. Unity 6 / UE5 Editor are optional host gates for live rendering/capture. Optional purity and image-diff workflows resolve external `lambda-ray` and `okdiff` executables from `PATH` or an npm/exec installation; they are not vendored or required for `npm test`. Docs: [`skill/dog/SKILL.md`](skill/dog/SKILL.md), [`skill/dog-bark/SKILL.md`](skill/dog-bark/SKILL.md).

```sh
npm test
```

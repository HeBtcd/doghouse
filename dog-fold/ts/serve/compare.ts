import type { DogData } from '../core/src/depot/data.ts';
import { GameError, GameProc, type DogLog } from './client.ts';
import { maskOpaquePaths, stateDiffValues, type PathValueDiff } from './diff.ts';

export interface DiffRunsResult {
  readonly identical: boolean;
  readonly first_divergent_tick: number | null;
  readonly ticks: number;
  readonly paths: readonly PathValueDiff[];
  readonly truncated: boolean;
  readonly opaque_paths: readonly string[];
  readonly crash?: { readonly a?: { readonly tick: number; readonly message: string }; readonly b?: { readonly tick: number; readonly message: string } };
}

interface HashRun {
  hashes: string[];
  crashedAt?: { tick: number; message: string };
}

async function runHashes(g: GameProc, log: DogLog, data?: string | DogData, checkpointEvery = 64): Promise<HashRun> {
  const init = await g.reset(log.seed, { checkpoint_every: checkpointEvery, data: data ?? log.data });
  const hashes: string[] = [init.hash];
  try {
    const r = await g.run(log.ticks);
    hashes.push(...r.hashes);
    return { hashes };
  } catch (err) {
    if (!(err instanceof GameError && err.kind === 'crash')) throw err;
  }

  const init2 = await g.reset(log.seed, { checkpoint_every: checkpointEvery, data: data ?? log.data });
  const exact: string[] = [init2.hash];
  for (let i = 0; i < log.ticks.length; i++) {
    try {
      const r = await g.step(log.ticks[i] ?? []);
      exact.push(r.hash);
    } catch (e) {
      return { hashes: exact, crashedAt: { tick: i + 1, message: e instanceof Error ? e.message : String(e) } };
    }
  }
  return { hashes: exact };
}

export async function diffRuns(opts: {
  a: string;
  b: string;
  log: DogLog;
  dataA?: string | DogData;
  dataB?: string | DogData;
  checkpointEvery?: number;
}): Promise<DiffRunsResult> {
  const ga = new GameProc(opts.a);
  const gb = new GameProc(opts.b);
  try {
    const [ha, hb] = await Promise.all([ga.connect(), gb.connect()]);
    const opaquePaths = [...new Set([...(ha.opaque_paths ?? []), ...(hb.opaque_paths ?? [])])].sort();
    const [ra, rb] = await Promise.all([
      runHashes(ga, opts.log, opts.dataA, opts.checkpointEvery),
      runHashes(gb, opts.log, opts.dataB, opts.checkpointEvery),
    ]);

    const len = Math.max(ra.hashes.length, rb.hashes.length);
    let firstDivergent: number | null = null;
    for (let t = 0; t < len; t++) {
      if (ra.hashes[t] !== rb.hashes[t]) {
        firstDivergent = t;
        break;
      }
    }

    if (firstDivergent !== null) {
      let paths: PathValueDiff[] = [];
      let truncated = false;
      const canSeekA = firstDivergent < ra.hashes.length;
      const canSeekB = firstDivergent < rb.hashes.length;
      if (canSeekA && canSeekB) {
        await Promise.all([ga.seek(firstDivergent), gb.seek(firstDivergent)]);
        const [sa, sb] = await Promise.all([ga.state(), gb.state()]);
        const ma = maskOpaquePaths(sa.state, opaquePaths);
        const mb = maskOpaquePaths(sb.state, opaquePaths);
        const diff = stateDiffValues(ma, mb, 200);
        paths = diff.diffs;
        truncated = diff.truncated;
      }
      return {
        identical: false,
        first_divergent_tick: firstDivergent,
        ticks: opts.log.ticks.length,
        paths,
        truncated,
        opaque_paths: opaquePaths,
        ...(ra.crashedAt || rb.crashedAt
          ? { crash: { ...(ra.crashedAt ? { a: ra.crashedAt } : {}), ...(rb.crashedAt ? { b: rb.crashedAt } : {}) } }
          : {}),
      };
    }

    if (ra.crashedAt || rb.crashedAt) {
      const crashTick = Math.max(ra.crashedAt?.tick ?? 0, rb.crashedAt?.tick ?? 0);
      return {
        identical: false,
        first_divergent_tick: crashTick,
        ticks: opts.log.ticks.length,
        paths: [],
        truncated: false,
        opaque_paths: opaquePaths,
        crash: { ...(ra.crashedAt ? { a: ra.crashedAt } : {}), ...(rb.crashedAt ? { b: rb.crashedAt } : {}) },
      };
    }

    return {
      identical: true,
      first_divergent_tick: null,
      ticks: opts.log.ticks.length,
      paths: [],
      truncated: false,
      opaque_paths: opaquePaths,
    };
  } finally {
    await Promise.all([ga.close(), gb.close()]);
  }
}

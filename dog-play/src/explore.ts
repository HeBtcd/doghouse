import { GameClient, UsageError, type AssertResult, type Batch } from './client.js';

export interface SweepPoint {
  value: number | string | boolean;
  final_hash: string;
  first_divergent_tick: number | null;
  divergent_ticks: number;
  crashed?: string;
  assertions: Record<string, boolean>;
}

export interface SweepReport {
  report: 'dog-play.sweep';
  param: string;
  points: SweepPoint[];
}

function mergeParamData(baseData: unknown, param: string, val: number | string | boolean): Record<string, unknown> {
  const baseObj =
    baseData && typeof baseData === 'object' && !Array.isArray(baseData)
      ? structuredClone(baseData as Record<string, unknown>)
      : { protocol: 'dog.data', params: {} };
  const params =
    baseObj.params && typeof baseObj.params === 'object' && !Array.isArray(baseObj.params)
      ? { ...(baseObj.params as Record<string, unknown>) }
      : {};
  params[param] = val;
  return { protocol: 'dog.data', ...baseObj, params };
}

export async function sweep(opts: {
  game: string;
  seed: number;
  ticks: Batch[];
  param: string;
  values: (number | string | boolean)[];
  assertIds?: string[];
  data?: unknown;
}): Promise<{ result: SweepReport; game: { id: string; version: string } }> {
  if (opts.values.length === 0) throw new UsageError('sweep requires at least one parameter value');
  const g = new GameClient(opts.game);
  try {
    const hello = await g.hello();
    const ids = opts.assertIds ?? hello.assertions;
    let baselineHashes: string[] | null = null;
    const points: SweepPoint[] = [];

    for (const val of opts.values) {
      const mutData = mergeParamData(opts.data, opts.param, val);
      const rep = await g.replayFromReset(opts.seed, opts.ticks, ids, mutData);
      if (baselineHashes === null) baselineHashes = rep.hashes;
      let firstDiv: number | null = null;
      let divTicks = 0;
      const len = Math.max(baselineHashes.length, rep.hashes.length);
      for (let t = 0; t < len; t++) {
        if (baselineHashes[t] !== rep.hashes[t]) {
          if (firstDiv === null) firstDiv = t + 1;
          divTicks++;
        }
      }
      const asserts: Record<string, boolean> = {};
      for (const a of rep.assert ?? ([] as AssertResult[])) asserts[a.id] = a.pass;
      const finalHash = rep.hashes[rep.hashes.length - 1] ?? rep.initHash ?? '';
      points.push({
        value: val,
        final_hash: finalHash,
        first_divergent_tick: firstDiv,
        divergent_ticks: divTicks,
        ...(rep.crashed ? { crashed: rep.crashed } : {}),
        assertions: asserts,
      });
    }

    return {
      result: {
        report: 'dog-play.sweep',
        param: opts.param,
        points,
      },
      game: hello.game,
    };
  } finally {
    await g.close();
  }
}

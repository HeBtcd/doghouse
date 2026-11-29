import type { SweepReport } from './explore.js';
import type { FuzzResult } from './fuzz.js';

export interface AssayLeaf {
  id: string;
  node?: true;
  a?: unknown;
  b?: unknown;
  value?: unknown;
  delta?: number;
  rel_delta?: number;
  noise?: { abs: number; rel: number };
  meta?: Record<string, unknown>;
}

export interface AssayStateTree {
  source: 'dog-play';
  leaves: AssayLeaf[];
  meta?: Record<string, unknown>;
}

function esc(seg: string): string {
  return seg.replace(/~/g, '~0').replace(/\//g, '~1');
}

export function fuzzTree(result: FuzzResult): AssayStateTree {
  return {
    source: 'dog-play',
    leaves: [
      { id: 'play/failed', value: result.failed },
      { id: 'play/ticks', value: result.ticks.length },
      { id: 'play/runs', value: result.stats.runs },
      { id: 'play/unique_cells', value: result.stats.uniqueCells },
      { id: 'play/minimality_verified', value: result.stats.minimalityVerified },
    ],
    meta: {
      kind: 'fuzz',
      ...(result.assertion ? { assertion: result.assertion } : {}),
      ...(result.crash ? { crash: result.crash } : {}),
      ...(result.stats.shrinkRatio !== undefined ? { shrink_ratio: result.stats.shrinkRatio } : {}),
    },
  };
}

export function sweepTree(result: SweepReport): AssayStateTree {
  const leaves: AssayLeaf[] = result.points.map((pt, i) => ({
    id: `play/sweep/${esc(result.param)}/p${i}_${esc(String(pt.value))}/divergent_ticks`,
    value: pt.divergent_ticks,
    meta: {
      value: pt.value,
      final_hash: pt.final_hash,
      first_divergent_tick: pt.first_divergent_tick,
      assertions: pt.assertions,
    },
  }));
  return {
    source: 'dog-play',
    leaves,
    meta: { kind: 'sweep', param: result.param, points: result.points.length },
  };
}

import { noiseOf, type Dist } from './stats.ts';
import type { Trace } from './trace.ts';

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
  source: 'fisher';
  noise: { abs: number; rel: number };
  leaves: AssayLeaf[];
  meta?: Record<string, unknown>;
}

const ZERO_DIST: Dist = { median: 0, spread: 0, n: 1 };

function esc(key: string): string {
  return key.replace(/~/g, '~0').replace(/\//g, '~1');
}

function numericLeaf(
  id: string,
  da: Dist,
  db: Dist,
  floorNs: number,
  extraMeta?: Record<string, unknown>,
): AssayLeaf {
  const a = da.median;
  const b = db.median;
  const delta = b - a;
  const leafNoise = noiseOf(da, db, floorNs);
  const leaf: AssayLeaf = {
    id,
    a,
    b,
    delta,
    noise: { abs: leafNoise, rel: 0 },
  };
  if (Math.abs(a) > 1e-12) {
    leaf.rel_delta = delta / Math.abs(a);
  } else if (delta === 0) {
    leaf.rel_delta = 0;
  }
  const meta: Record<string, unknown> = {
    n_a: da.n,
    n_b: db.n,
    spread_a_ns: da.spread,
    spread_b_ns: db.spread,
    ...extraMeta,
  };
  leaf.meta = meta;
  return leaf;
}

export function walkTraces(
  a: Trace,
  b: Trace,
  opts: { floorNs?: number; includeTicks?: boolean } = {},
): AssayStateTree {
  const floorNs = opts.floorNs ?? 0;
  const leaves: AssayLeaf[] = [];

  leaves.push(
    numericLeaf('perf/total', a.summary.total_ns, b.summary.total_ns, floorNs, {
      unit: 'ns',
      ticks_a: a.ticks.length,
      ticks_b: b.ticks.length,
    }),
  );

  leaves.push(
    numericLeaf('perf/residual', a.summary.residual_ns, b.summary.residual_ns, floorNs, {
      unit: 'ns',
      closure_ratio_a: a.summary.closure_ratio,
      closure_ratio_b: b.summary.closure_ratio,
    }),
  );

  const partNames = [...new Set([
    ...Object.keys(a.summary.parts),
    ...Object.keys(b.summary.parts),
  ])].sort();

  for (const name of partNames) {
    leaves.push(
      numericLeaf(
        `perf/part/${esc(name)}`,
        a.summary.parts[name] ?? ZERO_DIST,
        b.summary.parts[name] ?? ZERO_DIST,
        floorNs,
        { unit: 'ns' },
      ),
    );
  }

  if (opts.includeTicks) {
    const n = Math.min(a.ticks.length, b.ticks.length);
    for (let i = 0; i < n; i++) {
      const ta = a.ticks[i]!;
      const tb = b.ticks[i]!;
      const prefix = `perf/ticks/${ta.tick}`;
      leaves.push(numericLeaf(`${prefix}/total`, ta.total_ns, tb.total_ns, floorNs, { unit: 'ns' }));
      leaves.push(numericLeaf(`${prefix}/residual`, ta.residual_ns, tb.residual_ns, floorNs, { unit: 'ns' }));
      const tickParts = [...new Set([...Object.keys(ta.parts), ...Object.keys(tb.parts)])].sort();
      for (const name of tickParts) {
        leaves.push(
          numericLeaf(
            `${prefix}/part/${esc(name)}`,
            ta.parts[name] ?? ZERO_DIST,
            tb.parts[name] ?? ZERO_DIST,
            floorNs,
            { unit: 'ns' },
          ),
        );
      }
    }
  }

  leaves.sort((x, y) => (x.id < y.id ? -1 : x.id > y.id ? 1 : 0));

  return {
    source: 'fisher',
    noise: { abs: floorNs, rel: 0 },
    leaves,
    meta: {
      a: a.source,
      b: b.source,
      mode_a: a.mode,
      mode_b: b.mode,
      repeat_a: a.repeat,
      repeat_b: b.repeat,
      closure_ratio_a: a.summary.closure_ratio,
      closure_ratio_b: b.summary.closure_ratio,
    },
  };
}

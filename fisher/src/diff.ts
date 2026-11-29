import { noiseOf, type Dist } from './stats.ts';
import type { Trace } from './trace.ts';

export interface DiffInterval {
  part: string;
  ticks: [number, number];
  direction: 'up' | 'down';
  delta_ns: number;
  abs_delta_ns: number;
  significant: boolean;
  inconclusive: boolean;
  n: number;
  noise_ns: number;
  spread_ns: number;
}

export interface DiffReport {
  a: string;
  b: string;
  floor_ns: number;
  intervals: DiffInterval[];
  slower: DiffInterval[];
  faster: DiffInterval[];
  top: DiffInterval[];
}

interface Hit {
  tick: number;
  delta: number;
  sig: boolean;
  noise: number;
  spread: number;
  n: number;
}

function contiguous(hits: readonly Hit[]): [number, number][] {
  if (hits.length === 0) return [];
  const ranges: [number, number][] = [];
  let start = hits[0]!.tick;
  let prev = hits[0]!.tick;
  for (const { tick } of hits.slice(1)) {
    if (tick !== prev + 1) {
      ranges.push([start, prev]);
      start = tick;
    }
    prev = tick;
  }
  ranges.push([start, prev]);
  return ranges;
}

const EMPTY: Dist = { median: 0, spread: 0, n: 1 };

function collectDirection(
  part: string,
  hits: readonly Hit[],
  direction: 'up' | 'down',
  out: DiffInterval[],
): void {
  const directed = hits.filter((h) => (direction === 'up' ? h.delta > 0 : h.delta < 0));
  for (const sig of [true, false]) {
    const group = directed.filter((h) => h.sig === sig);
    for (const [from, to] of contiguous(group)) {
      const range = group.filter((h) => h.tick >= from && h.tick <= to);
      let peak = range[0]!;
      for (const h of range) {
        if (Math.abs(h.delta) > Math.abs(peak.delta)) peak = h;
      }
      out.push({
        part,
        ticks: [from, to],
        direction,
        delta_ns: Math.round(peak.delta),
        abs_delta_ns: Math.round(Math.abs(peak.delta)),
        significant: sig,
        inconclusive: !sig,
        n: Math.min(...range.map((h) => h.n)),
        noise_ns: Math.round(Math.max(...range.map((h) => h.noise))),
        spread_ns: Math.round(Math.max(...range.map((h) => h.spread))),
      });
    }
  }
}

export function diffTraces(a: Trace, b: Trace, floorNs: number, topK = 20): DiffReport {
  const n = Math.min(a.ticks.length, b.ticks.length);
  const partNames = new Set<string>();
  for (let t = 0; t < n; t++) {
    for (const k of Object.keys(a.ticks[t]?.parts ?? {})) partNames.add(k);
    for (const k of Object.keys(b.ticks[t]?.parts ?? {})) partNames.add(k);
  }
  const orderedParts = ['total', 'residual', ...[...partNames].sort()];

  const intervals: DiffInterval[] = [];
  for (const part of orderedParts) {
    const hits: Hit[] = [];
    for (let t = 0; t < n; t++) {
      const da =
        part === 'total'
          ? a.ticks[t]!.total_ns
          : part === 'residual'
            ? a.ticks[t]!.residual_ns
            : a.ticks[t]!.parts[part];
      const db =
        part === 'total'
          ? b.ticks[t]!.total_ns
          : part === 'residual'
            ? b.ticks[t]!.residual_ns
            : b.ticks[t]!.parts[part];
      const va = da?.median ?? 0;
      const vb = db?.median ?? 0;
      const delta = vb - va;
      if (delta === 0) continue;
      const xa = da ?? EMPTY;
      const xb = db ?? EMPTY;
      const noise = noiseOf(xa, xb, floorNs);
      hits.push({
        tick: t + 1,
        delta,
        sig: Math.abs(delta) > noise,
        noise,
        spread: xa.spread + xb.spread,
        n: Math.min(xa.n, xb.n),
      });
    }
    collectDirection(part, hits, 'up', intervals);
    collectDirection(part, hits, 'down', intervals);
  }

  intervals.sort((x, y) => y.abs_delta_ns - x.abs_delta_ns || (x.part < y.part ? -1 : x.part > y.part ? 1 : x.ticks[0] - y.ticks[0]));
  const slower = intervals.filter((i) => i.direction === 'up');
  const faster = intervals.filter((i) => i.direction === 'down');
  return {
    a: a.source,
    b: b.source,
    floor_ns: floorNs,
    intervals,
    slower,
    faster,
    top: intervals.slice(0, topK),
  };
}

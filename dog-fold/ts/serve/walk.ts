import type { DogData } from '../core/src/depot/data.ts';
import { canonical } from '../core/src/sim/hash.ts';
import { GameError, GameProc, type DogLog } from './client.ts';
import { maskOpaquePaths, stateDiffValues } from './diff.ts';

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
  source: 'dog-fold';
  leaves: AssayLeaf[];
  meta?: Record<string, unknown>;
}

const MAX_CHANGED = 200;

function esc(key: string): string {
  return key.replace(/~/g, '~0').replace(/\//g, '~1');
}

function enumScalars(value: unknown, base: string, out: Map<string, unknown>): void {
  if (value === null || typeof value !== 'object') {
    out.set(base || '/', value);
    return;
  }
  if (Array.isArray(value)) {
    if (value.length === 0) out.set(base || '/', []);
    else for (let i = 0; i < value.length; i++) enumScalars(value[i], `${base}/${i}`, out);
    return;
  }
  const keys = Object.keys(value as Record<string, unknown>).sort();
  if (keys.length === 0) {
    out.set(base || '/', {});
    return;
  }
  for (const k of keys) enumScalars((value as Record<string, unknown>)[k], `${base}/${esc(k)}`, out);
}

function isUnder(path: string, prefix: string): boolean {
  return path === prefix || path.startsWith(`${prefix}/`);
}

function parentOf(path: string): string {
  const i = path.lastIndexOf('/');
  return i <= 0 ? '' : path.slice(0, i);
}

function hasContent(ptrs: Set<string>, prefix: string): boolean {
  for (const q of ptrs) if (isUnder(q, prefix)) return true;
  return false;
}

interface Trace {
  a?: unknown;
  b?: unknown;
  first_tick: number;
  last_tick: number;
  ticks_differing: number;
  max_delta?: number;
  max_a?: number;
  max_tick?: number;
}

function recordDiffs(sa: unknown, sb: unknown, tick: number, map: Map<string, Trace>): number {
  const { diffs } = stateDiffValues(sa, sb, 2000);
  for (const d of diffs) {
    let tr = map.get(d.path);
    if (!tr) {
      tr = { a: d.a, b: d.b, first_tick: tick, last_tick: tick, ticks_differing: 0 };
      map.set(d.path, tr);
    } else {
      tr.a = d.a;
      tr.b = d.b;
      tr.last_tick = tick;
    }
    tr.ticks_differing += 1;
    if (typeof d.a === 'number' && typeof d.b === 'number' && Number.isFinite(d.a) && Number.isFinite(d.b)) {
      const delta = d.b - d.a;
      if (tr.max_delta === undefined || Math.abs(delta) > Math.abs(tr.max_delta)) {
        tr.max_delta = delta;
        tr.max_a = d.a;
        tr.max_tick = tick;
      }
    }
  }
  return diffs.length;
}

export interface FoldRunCapture {
  readonly hashes: readonly string[];
  readonly states: ReadonlyMap<number, unknown>;
  readonly finalTick: number;
  readonly crashedAt?: { readonly tick: number; readonly message: string };
}

async function captureRun(
  g: GameProc,
  log: DogLog,
  data?: string | DogData,
  checkpointEvery = 64,
): Promise<{ hashes: string[]; crashedAt?: { tick: number; message: string } }> {
  const init = await g.reset(log.seed, { checkpoint_every: checkpointEvery, data: data ?? log.data });
  const hashes = [init.hash];
  try {
    const r = await g.run(log.ticks);
    hashes.push(...r.hashes);
    return { hashes };
  } catch (err) {
    if (!(err instanceof GameError && err.kind === 'crash')) throw err;
  }
  const init2 = await g.reset(log.seed, { checkpoint_every: checkpointEvery, data: data ?? log.data });
  const exact = [init2.hash];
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

async function collectNeededStates(
  g: GameProc,
  log: DogLog,
  hashes: readonly string[],
  neededTicks: readonly number[],
  data?: string | DogData,
  checkpointEvery = 64,
): Promise<Map<number, unknown>> {
  const states = new Map<number, unknown>();
  if (neededTicks.length === 0) return states;
  const sorted = [...new Set(neededTicks)].filter((t) => t >= 0 && t < hashes.length).sort((x, y) => x - y);
  if (sorted.length === 0) return states;

  if (sorted.length === 1 && sorted[0] === hashes.length - 1) {
    states.set(sorted[0], (await g.state()).state);
    return states;
  }

  const want = new Set(sorted);
  await g.reset(log.seed, { checkpoint_every: checkpointEvery, data: data ?? log.data });
  if (want.has(0)) states.set(0, (await g.state()).state);
  const maxTick = sorted[sorted.length - 1]!;
  for (let i = 0; i < maxTick; i++) {
    await g.step(log.ticks[i] ?? []);
    if (want.has(i + 1)) states.set(i + 1, (await g.state()).state);
  }
  return states;
}

export function buildWalkTree(
  ra: FoldRunCapture,
  rb: FoldRunCapture,
  opts: { logName?: string; opaquePaths?: readonly string[] } = {},
): AssayStateTree {
  const opaquePaths = opts.opaquePaths ?? [];
  const isOpaque = (path: string) => opaquePaths.some((op) => path === op || path.startsWith(`${op}/`));

  const maskedA = new Map<number, unknown>();
  const maskedB = new Map<number, unknown>();
  for (const [t, s] of ra.states) maskedA.set(t, maskOpaquePaths(s, opaquePaths));
  for (const [t, s] of rb.states) maskedB.set(t, maskOpaquePaths(s, opaquePaths));

  const valuesA = new Map<string, unknown>();
  const valuesB = new Map<string, unknown>();
  for (const t of [...maskedA.keys()].sort((x, y) => x - y)) enumScalars(maskedA.get(t), '', valuesA);
  for (const t of [...maskedB.keys()].sort((x, y) => x - y)) enumScalars(maskedB.get(t), '', valuesB);

  const ptrsA = new Set(valuesA.keys());
  const ptrsB = new Set(valuesB.keys());
  const union = new Set([...ptrsA, ...ptrsB]);

  const diffs = new Map<string, Trace>();
  const unexplained: number[] = [];
  const n = Math.max(ra.hashes.length, rb.hashes.length);
  for (let i = 0; i < n; i++) {
    if (ra.hashes[i] === rb.hashes[i]) continue;
    const sa = maskedA.get(i);
    const sb = maskedB.get(i);
    if (sa !== undefined && sb !== undefined) {
      if (recordDiffs(sa, sb, i, diffs) === 0) unexplained.push(i);
    } else if (!ra.crashedAt && !rb.crashedAt) {
      unexplained.push(i);
    }
  }

  const emits = new Map<string, AssayLeaf>();
  let changedCount = 0;
  let truncated = false;

  const putLeaf = (path: string, leaf: AssayLeaf): void => {
    emits.set(path, leaf);
  };

  const makeChangedLeaf = (path: string, traces: Trace[]): void => {
    if (changedCount >= MAX_CHANGED) {
      truncated = true;
      return;
    }
    changedCount += 1;
    const last = traces.reduce((m, t) => (t.last_tick > m.last_tick ? t : m));
    const hasA = valuesA.has(path) ? true : last.a !== undefined;
    const hasB = valuesB.has(path) ? true : last.b !== undefined;
    const a = valuesA.has(path) ? valuesA.get(path) : last.a;
    const b = valuesB.has(path) ? valuesB.get(path) : last.b;
    const firstTick = Math.min(...traces.map((t) => t.first_tick));
    const ticksDiffering = traces.reduce((s, t) => s + t.ticks_differing, 0);
    const id = `state${path === '/' ? '' : path}`;
    const meta: Record<string, unknown> = { first_tick: firstTick, ticks_differing: ticksDiffering };
    if (isOpaque(path)) meta.opaque = true;

    if (hasA && !hasB) {
      putLeaf(path, { id, a, meta });
      return;
    }
    if (!hasA && hasB) {
      putLeaf(path, { id, b, meta });
      return;
    }

    const leaf: AssayLeaf = { id, a, b, meta };
    if (typeof a === 'number' && typeof b === 'number' && Number.isFinite(a) && Number.isFinite(b)) {
      const finalDelta = b - a;
      const max = traces.reduce<Trace | undefined>(
        (best, t) =>
          t.max_delta !== undefined && (best?.max_delta === undefined || Math.abs(t.max_delta) > Math.abs(best.max_delta)) ? t : best,
        undefined,
      );
      if (finalDelta !== 0 || max?.max_delta === undefined) {
        leaf.delta = finalDelta;
        if (Math.abs(a) > 1e-12) leaf.rel_delta = finalDelta / Math.abs(a);
        else if (finalDelta === 0) leaf.rel_delta = 0;
      } else {
        leaf.delta = max.max_delta;
        if (Math.abs(max.max_a!) > 1e-12) leaf.rel_delta = max.max_delta / Math.abs(max.max_a!);
        meta.at_tick = max.max_tick;
      }
    }
    putLeaf(path, leaf);
  };

  const presenceGroups = new Map<string, Trace[]>();
  for (const [path, tr] of [...diffs.entries()].sort(([x], [y]) => (x < y ? -1 : 1))) {
    const aGone = tr.a === undefined;
    const bGone = tr.b === undefined;
    if (!aGone && !bGone) {
      makeChangedLeaf(path, [tr]);
      continue;
    }
    const missing = aGone ? ptrsA : ptrsB;
    const present = aGone ? ptrsB : ptrsA;
    let emit = path;
    let cur = path;
    for (;;) {
      const p = parentOf(cur);
      if (p === '') break;
      if (hasContent(missing, p) || !hasContent(present, p)) break;
      emit = p;
      cur = p;
    }
    const group = presenceGroups.get(emit) ?? [];
    group.push(tr);
    presenceGroups.set(emit, group);
  }
  for (const [emit, traces] of [...presenceGroups.entries()].sort(([x], [y]) => (x < y ? -1 : 1))) {
    makeChangedLeaf(emit, traces);
  }

  const candidates = new Set<string>();
  for (const p of union) {
    for (let c = p; c !== ''; c = parentOf(c)) candidates.add(c);
  }
  const subtreeHasDiff = (c: string): boolean => {
    for (const d of diffs.keys()) if (isUnder(d, c)) return true;
    return false;
  };
  const repValue = (vals: Map<string, unknown>, c: string): unknown => {
    let best: string | undefined;
    for (const q of vals.keys()) {
      if (isUnder(q, c) && (best === undefined || q.length < best.length)) best = q;
    }
    return best === undefined ? undefined : vals.get(best);
  };
  const kept = new Set<string>();
  for (const c of [...candidates].sort()) {
    if (emits.has(c)) continue;
    if (subtreeHasDiff(c)) continue;
    if (kept.has(parentOf(c))) continue;
    let covered = false;
    for (let p = parentOf(c); p !== ''; p = parentOf(p)) {
      if (kept.has(p)) {
        covered = true;
        break;
      }
    }
    if (covered) continue;
    kept.add(c);
    const a = repValue(valuesA, c);
    const b = repValue(valuesB, c);
    const id = `state${c === '/' ? '' : c}`;
    if (a !== undefined && b === undefined) {
      if (changedCount >= MAX_CHANGED) {
        truncated = true;
        continue;
      }
      changedCount += 1;
      putLeaf(c, { id, a });
    } else if (a === undefined && b !== undefined) {
      if (changedCount >= MAX_CHANGED) {
        truncated = true;
        continue;
      }
      changedCount += 1;
      putLeaf(c, { id, b });
    } else {
      putLeaf(c, { id, a, b, ...(isOpaque(c) ? { meta: { opaque: true } } : {}) });
    }
  }

  const leaves: AssayLeaf[] = [...emits.entries()]
    .sort(([x], [y]) => (x < y ? -1 : 1))
    .map(([, leaf]) => leaf);

  const residualLeaf: AssayLeaf = {
    id: 'residual/hash',
    a: 0,
    b: unexplained.length,
    delta: unexplained.length,
    ...(unexplained.length === 0 ? { rel_delta: 0 } : { meta: { first_tick: Math.min(...unexplained) } }),
  };
  leaves.push(residualLeaf);

  const crash = ra.crashedAt ?? rb.crashedAt;
  if (crash) {
    leaves.push({
      id: 'crash',
      a: ra.crashedAt ? `t${ra.crashedAt.tick} ${ra.crashedAt.message}` : 'ok',
      b: rb.crashedAt ? `t${rb.crashedAt.tick} ${rb.crashedAt.message}` : 'ok',
      meta: { first_tick: crash.tick },
    });
  }

  let firstDivergent: number | null = null;
  for (let i = 0; i < n; i++) {
    if (ra.hashes[i] !== rb.hashes[i]) {
      firstDivergent = i;
      break;
    }
  }

  return {
    source: 'dog-fold',
    leaves,
    meta: {
      ...(opts.logName ? { log: opts.logName } : {}),
      first_divergent_tick: firstDivergent,
      ticks: Math.max(ra.finalTick, rb.finalTick),
      leaves_cover_hash: unexplained.length === 0 && !truncated,
      ...(truncated ? { paths_truncated: true } : {}),
    },
  };
}

export async function walkRuns(opts: {
  a: string;
  b: string;
  log: DogLog;
  logName?: string;
  dataA?: string | DogData;
  dataB?: string | DogData;
  checkpointEvery?: number;
}): Promise<AssayStateTree> {
  const ga = new GameProc(opts.a);
  const gb = new GameProc(opts.b);
  try {
    const [ha, hb] = await Promise.all([ga.connect(), gb.connect()]);
    const opaquePaths = [...new Set([...(ha.opaque_paths ?? []), ...(hb.opaque_paths ?? [])])].sort();
    const [rawA, rawB] = await Promise.all([
      captureRun(ga, opts.log, opts.dataA, opts.checkpointEvery),
      captureRun(gb, opts.log, opts.dataB, opts.checkpointEvery),
    ]);

    const divergentTicks: number[] = [];
    const n = Math.max(rawA.hashes.length, rawB.hashes.length);
    for (let i = 0; i < n; i++) {
      if (rawA.hashes[i] !== rawB.hashes[i]) divergentTicks.push(i);
    }
    const ticksA = new Set<number>(divergentTicks);
    const ticksB = new Set<number>(divergentTicks);
    if (rawA.hashes.length > 0) ticksA.add(rawA.hashes.length - 1);
    if (rawB.hashes.length > 0) ticksB.add(rawB.hashes.length - 1);

    const [statesA, statesB] = await Promise.all([
      collectNeededStates(ga, opts.log, rawA.hashes, [...ticksA], opts.dataA, opts.checkpointEvery),
      collectNeededStates(gb, opts.log, rawB.hashes, [...ticksB], opts.dataB, opts.checkpointEvery),
    ]);

    return buildWalkTree(
      { hashes: rawA.hashes, states: statesA, finalTick: opts.log.ticks.length, crashedAt: rawA.crashedAt },
      { hashes: rawB.hashes, states: statesB, finalTick: opts.log.ticks.length, crashedAt: rawB.crashedAt },
      { logName: opts.logName, opaquePaths },
    );
  } finally {
    await Promise.all([ga.close(), gb.close()]);
  }
}

export function formatWalkTree(tree: AssayStateTree): string {
  const lines = tree.leaves.map((l) => {
    const parts = [l.id];
    if (l.a !== undefined) parts.push(`a=${JSON.stringify(l.a)}`);
    if (l.b !== undefined) parts.push(`b=${JSON.stringify(l.b)}`);
    if (l.delta !== undefined) parts.push(`delta=${l.delta}`);
    if (l.rel_delta !== undefined) parts.push(`rel_delta=${l.rel_delta}`);
    return parts.join(' ');
  });
  return `${lines.join('\n')}\n`;
}

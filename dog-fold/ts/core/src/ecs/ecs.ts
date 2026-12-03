import { canonical } from '../sim/hash.ts';

export type EntityId = string;
export type Table<T> = Readonly<Record<EntityId, T>>;
export type Tables = Readonly<Record<string, Table<unknown>>>;

export interface EcsState<
  T extends Tables = Tables,
  G extends Record<string, unknown> = Record<string, unknown>,
> {
  readonly tick: number;
  readonly seed: number;
  readonly globals: G;
  readonly tables: T;
}

export interface PhaseRow {
  readonly kind: string;
  readonly stage: string;
  readonly ticksLeft: number;
  readonly payload?: Readonly<Record<string, unknown>>;
}

export interface SliceQuery {
  readonly ids?: readonly EntityId[];
  readonly tables?: readonly string[];
  readonly center?: readonly [number, number] | readonly [number, number, number];
  readonly radius?: number;
  readonly pos_table?: string;
  readonly changed_since_tick?: number;
}

function cmpId(a: EntityId, b: EntityId): number {
  return a < b ? -1 : a > b ? 1 : 0;
}

function fromEntriesSorted<T>(entries: readonly [EntityId, T][]): Table<T> {
  const out: Record<EntityId, T> = {};
  for (const [id, row] of [...entries].sort(([a], [b]) => cmpId(a, b))) {
    out[id] = row;
  }
  return out;
}

export function tableOf<T>(entries: Iterable<[EntityId, T]>): Table<T> {
  return fromEntriesSorted([...entries]);
}

export function idsOf<T>(table: Table<T>): readonly EntityId[] {
  return Object.keys(table).sort(cmpId);
}

export function setRow<T>(table: Table<T>, id: EntityId, row: T): Table<T> {
  const entries = Object.entries(table).filter(([k]) => k !== id);
  entries.push([id, row]);
  return fromEntriesSorted(entries);
}

export function deleteRow<T>(table: Table<T>, id: EntityId): Table<T> {
  if (!(id in table)) return table;
  return fromEntriesSorted(Object.entries(table).filter(([k]) => k !== id));
}

export function updateRow<T>(table: Table<T>, id: EntityId, fn: (row: T) => T): Table<T> {
  if (!(id in table)) return table;
  return setRow(table, id, fn(table[id]!));
}

export function join2<A, B>(
  t1: Table<A>,
  t2: Table<B>,
): readonly { readonly id: EntityId; readonly a: A; readonly b: B }[] {
  const out: { readonly id: EntityId; readonly a: A; readonly b: B }[] = [];
  for (const id of idsOf(t1)) {
    if (id in t2) out.push({ id, a: t1[id]!, b: t2[id]! });
  }
  return out;
}

export function join3<A, B, C>(
  t1: Table<A>,
  t2: Table<B>,
  t3: Table<C>,
): readonly { readonly id: EntityId; readonly a: A; readonly b: B; readonly c: C }[] {
  const out: { readonly id: EntityId; readonly a: A; readonly b: B; readonly c: C }[] = [];
  for (const id of idsOf(t1)) {
    if (id in t2 && id in t3) out.push({ id, a: t1[id]!, b: t2[id]!, c: t3[id]! });
  }
  return out;
}

export function leftJoin<A, B>(
  t1: Table<A>,
  t2: Table<B>,
): readonly { readonly id: EntityId; readonly a: A; readonly b: B | undefined }[] {
  const out: { readonly id: EntityId; readonly a: A; readonly b: B | undefined }[] = [];
  for (const id of idsOf(t1)) {
    out.push({ id, a: t1[id]!, b: id in t2 ? t2[id] : undefined });
  }
  return out;
}

export function advancePhases(
  table: Table<PhaseRow>,
  onReady: (id: EntityId, row: PhaseRow) => PhaseRow | null,
): Table<PhaseRow> {
  const entries: [EntityId, PhaseRow][] = [];
  for (const id of idsOf(table)) {
    const row = table[id]!;
    const left = Math.max(0, row.ticksLeft - 1);
    if (left === 0) {
      const next = onReady(id, { ...row, ticksLeft: 0 });
      if (next !== null) entries.push([id, next]);
    } else {
      entries.push([id, { ...row, ticksLeft: left }]);
    }
  }
  return fromEntriesSorted(entries);
}

function extractPoint(row: unknown): readonly [number, number, number] | null {
  if (Array.isArray(row) && row.length >= 2 && typeof row[0] === 'number' && typeof row[1] === 'number') {
    const z = typeof row[2] === 'number' ? row[2] : 0;
    return [row[0], row[1], z];
  }
  if (typeof row === 'object' && row !== null) {
    const r = row as Record<string, unknown>;
    if (typeof r.x === 'number' && typeof r.y === 'number') {
      const z = typeof r.z === 'number' ? r.z : 0;
      return [r.x, r.y, z];
    }
    if (Array.isArray(r.at)) return extractPoint(r.at);
    if (Array.isArray(r.pos)) return extractPoint(r.pos);
  }
  return null;
}

function isPlainRecord(v: unknown): v is Record<string, unknown> {
  return typeof v === 'object' && v !== null && !Array.isArray(v);
}

function sameVal(a: unknown, b: unknown): boolean {
  if (a === undefined || b === undefined) return a === b;
  return canonical(a) === canonical(b);
}

export function sliceState(state: unknown, query: SliceQuery, referenceState?: unknown): unknown {
  if (!isPlainRecord(state)) return state;
  if (!isPlainRecord(state.tables)) {
    if (referenceState === undefined || !isPlainRecord(referenceState)) return state;
    const out: Record<string, unknown> = {};
    for (const key of Object.keys(state).sort(cmpId)) {
      if (!sameVal(state[key], referenceState[key])) out[key] = state[key];
    }
    return out;
  }

  const tables = state.tables as Record<string, Record<string, unknown>>;
  const refObj = isPlainRecord(referenceState) ? referenceState : undefined;
  const refTables = refObj && isPlainRecord(refObj.tables) ? (refObj.tables as Record<string, Record<string, unknown>>) : undefined;
  const refGlobals = refObj && isPlainRecord(refObj.globals) ? refObj.globals : undefined;

  let allowedIds: Set<string> | null = query.ids ? new Set(query.ids) : null;
  if (query.center !== undefined && query.radius !== undefined) {
    const posTableName = query.pos_table ?? 'pos';
    const posTable = tables[posTableName];
    const spatial = new Set<string>();
    if (isPlainRecord(posTable)) {
      const cx = query.center[0];
      const cy = query.center[1];
      const cz = query.center[2] ?? 0;
      const r2 = query.radius * query.radius;
      for (const id of Object.keys(posTable)) {
        const pt = extractPoint(posTable[id]);
        if (!pt) continue;
        const dx = pt[0] - cx;
        const dy = pt[1] - cy;
        const dz = pt[2] - cz;
        if (dx * dx + dy * dy + dz * dz <= r2) spatial.add(id);
      }
    }
    allowedIds = allowedIds === null ? spatial : new Set([...allowedIds].filter((id) => spatial.has(id)));
  }

  const requestedTables = query.tables ? new Set(query.tables) : null;
  const outTables: Record<string, Record<string, unknown>> = {};
  for (const tName of Object.keys(tables).sort(cmpId)) {
    if (requestedTables !== null && !requestedTables.has(tName)) continue;
    const tbl = tables[tName];
    if (!isPlainRecord(tbl)) continue;
    const refTbl = refTables && isPlainRecord(refTables[tName]) ? refTables[tName] : undefined;
    const nextTbl: Record<string, unknown> = {};
    let count = 0;
    for (const id of Object.keys(tbl).sort(cmpId)) {
      if (allowedIds !== null && !allowedIds.has(id)) continue;
      if (refObj !== undefined && sameVal(tbl[id], refTbl?.[id])) continue;
      nextTbl[id] = tbl[id];
      count++;
    }
    if (refObj === undefined || requestedTables !== null || count > 0) {
      outTables[tName] = nextTbl;
    }
  }

  let outGlobals = state.globals;
  if (refGlobals && isPlainRecord(state.globals)) {
    const nextGlobals: Record<string, unknown> = {};
    for (const k of Object.keys(state.globals).sort(cmpId)) {
      if (!sameVal(state.globals[k], refGlobals[k])) {
        nextGlobals[k] = state.globals[k];
      }
    }
    outGlobals = nextGlobals;
  }

  const result: Record<string, unknown> = {};
  for (const k of Object.keys(state)) {
    if (k === 'tables') result.tables = outTables;
    else if (k === 'globals') result.globals = outGlobals;
    else result[k] = state[k];
  }
  return result;
}

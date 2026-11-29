import { existsSync, readFileSync } from 'node:fs';
import { InvalidData, type Problem } from './schema.ts';

export type DataScalar = number | string | boolean;

export interface DogData {
  readonly protocol: 'dog.data';
  readonly params?: Readonly<Record<string, DataScalar>>;
  readonly tables?: Readonly<Record<string, Readonly<Record<string, Readonly<Record<string, unknown>>>>>>;
}

function cmp(a: string, b: string): number {
  return a < b ? -1 : a > b ? 1 : 0;
}

function isPlain(v: unknown): v is Record<string, unknown> {
  return typeof v === 'object' && v !== null && !Array.isArray(v);
}

function canonicalizePlain<T>(value: T): T {
  if (Array.isArray(value)) return value.map(canonicalizePlain) as unknown as T;
  if (isPlain(value)) {
    const out: Record<string, unknown> = {};
    for (const key of Object.keys(value).sort(cmp)) {
      if (value[key] !== undefined) out[key] = canonicalizePlain(value[key]);
    }
    return out as T;
  }
  return value;
}

export function validateData(value: unknown): readonly Problem[] {
  if (!isPlain(value)) return [{ path: '(root)', expected: 'a dog.data object' }];
  const problems: Problem[] = [];
  if (value.protocol !== 'dog.data') problems.push({ path: 'protocol', expected: '"dog.data"' });
  for (const key of Object.keys(value)) {
    if (key !== 'protocol' && key !== 'params' && key !== 'tables') {
      problems.push({ path: key, expected: 'no such field' });
    }
  }
  if (value.params !== undefined) {
    if (!isPlain(value.params)) {
      problems.push({ path: 'params', expected: 'an object of scalar params' });
    } else {
      for (const [k, v] of Object.entries(value.params)) {
        const ok =
          (typeof v === 'number' && Number.isFinite(v)) ||
          typeof v === 'string' ||
          typeof v === 'boolean';
        if (!ok) problems.push({ path: `params.${k}`, expected: 'a finite number, string, or boolean' });
      }
    }
  }
  if (value.tables !== undefined) {
    if (!isPlain(value.tables)) {
      problems.push({ path: 'tables', expected: 'an object of tables' });
    } else {
      for (const [tName, tbl] of Object.entries(value.tables)) {
        if (!isPlain(tbl)) {
          problems.push({ path: `tables.${tName}`, expected: 'an object keyed by entity id' });
          continue;
        }
        for (const [rowId, row] of Object.entries(tbl)) {
          if (!isPlain(row)) {
            problems.push({ path: `tables.${tName}.${rowId}`, expected: 'a row object' });
          }
        }
      }
    }
  }
  return problems;
}

export function loadData(source: string | DogData): DogData {
  let raw: unknown;
  let label = 'inline data';
  if (typeof source === 'string') {
    label = source;
    if (!existsSync(source)) {
      throw new InvalidData(label, [{ path: '(file)', expected: 'an existing dog.data JSON file' }]);
    }
    try {
      raw = JSON.parse(readFileSync(source, 'utf8'));
    } catch (error) {
      throw new InvalidData(label, [{ path: '(json)', expected: error instanceof Error ? error.message : String(error) }]);
    }
  } else {
    raw = source;
  }
  const problems = validateData(raw);
  if (problems.length > 0) throw new InvalidData(label, problems);
  return canonicalizePlain(raw as DogData);
}

export function mergeData(base: DogData, override?: Partial<DogData>): DogData {
  if (!override) return canonicalizePlain(base);
  const params: Record<string, DataScalar> = { ...(base.params ?? {}), ...(override.params ?? {}) };
  const tables: Record<string, Record<string, Record<string, unknown>>> = {};
  for (const [tName, tbl] of Object.entries(base.tables ?? {})) {
    tables[tName] = {};
    for (const [id, row] of Object.entries(tbl)) tables[tName][id] = { ...row };
  }
  for (const [tName, tbl] of Object.entries(override.tables ?? {})) {
    if (!tables[tName]) tables[tName] = {};
    for (const [id, row] of Object.entries(tbl)) {
      tables[tName][id] = { ...(tables[tName][id] ?? {}), ...row };
    }
  }
  const merged: DogData = {
    protocol: 'dog.data',
    ...(Object.keys(params).length > 0 ? { params } : {}),
    ...(Object.keys(tables).length > 0 ? { tables } : {}),
  };
  return loadData(merged);
}

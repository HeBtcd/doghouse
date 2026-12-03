import { hash } from '../core/src/sim/hash.ts';

const MAX_PATHS = 50;

const record = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value);

const escape = (segment: string): string => segment.replace(/~/g, '~0').replace(/\//g, '~1');

const key = (path: string, segment: string | number): string =>
  path === '' ? `/${escape(String(segment))}` : `${path}/${escape(String(segment))}`;

export interface PathValueDiff {
  readonly path: string;
  readonly a: unknown;
  readonly b: unknown;
}

export function maskOpaquePaths(value: unknown, opaquePaths: readonly string[], curPath = ''): unknown {
  if (opaquePaths.length === 0) return value;
  if (opaquePaths.includes(curPath)) {
    return `sha256:${hash(value)}`;
  }
  if (Array.isArray(value)) {
    const prefix = `${curPath}/`;
    if (!opaquePaths.some((p) => p.startsWith(prefix))) return value;
    return value.map((item, idx) => maskOpaquePaths(item, opaquePaths, key(curPath, idx)));
  }
  if (record(value)) {
    const prefix = curPath === '' ? '/' : `${curPath}/`;
    if (!opaquePaths.some((p) => p === curPath || p.startsWith(prefix))) return value;
    const out: Record<string, unknown> = {};
    for (const k of Object.keys(value)) {
      out[k] = maskOpaquePaths(value[k], opaquePaths, key(curPath, k));
    }
    return out;
  }
  return value;
}

function walk(a: unknown, b: unknown, path: string, out: string[]): void {
  if (out.length >= MAX_PATHS || Object.is(a, b)) return;
  const aList = Array.isArray(a);
  const bList = Array.isArray(b);
  if (aList && bList) {
    const shared = Math.min(a.length, b.length);
    for (let i = 0; i < shared; i++) walk(a[i], b[i], key(path, i), out);
    for (let i = shared; i < Math.max(a.length, b.length) && out.length < MAX_PATHS; i++) out.push(key(path, i));
    return;
  }
  if (record(a) && record(b)) {
    for (const name of new Set([...Object.keys(a), ...Object.keys(b)])) walk(a[name], b[name], key(path, name), out);
    return;
  }
  out.push(path === '' ? '/' : path);
}

export function stateDiff(a: unknown, b: unknown): { paths: string[]; truncated: boolean } {
  const out: string[] = [];
  walk(a, b, '', out);
  return { paths: out.sort(), truncated: out.length >= MAX_PATHS };
}

function walkValues(a: unknown, b: unknown, path: string, out: PathValueDiff[], maxPaths: number): void {
  if (out.length >= maxPaths || Object.is(a, b)) return;
  if (Array.isArray(a) && Array.isArray(b)) {
    if (a.length === 0 && b.length === 0) return;
    const shared = Math.min(a.length, b.length);
    for (let i = 0; i < shared; i++) walkValues(a[i], b[i], key(path, i), out, maxPaths);
    for (let i = shared; i < a.length && out.length < maxPaths; i++) out.push({ path: key(path, i), a: a[i], b: undefined });
    for (let i = shared; i < b.length && out.length < maxPaths; i++) out.push({ path: key(path, i), a: undefined, b: b[i] });
    return;
  }
  if (record(a) && record(b)) {
    const keys = [...new Set([...Object.keys(a), ...Object.keys(b)])].sort();
    if (keys.length === 0) return;
    for (const name of keys) {
      if (out.length >= maxPaths) break;
      const hasA = name in a;
      const hasB = name in b;
      if (hasA && hasB) walkValues(a[name], b[name], key(path, name), out, maxPaths);
      else if (hasA) out.push({ path: key(path, name), a: a[name], b: undefined });
      else out.push({ path: key(path, name), a: undefined, b: b[name] });
    }
    return;
  }
  out.push({ path: path === '' ? '/' : path, a, b });
}

export function stateDiffValues(a: unknown, b: unknown, maxPaths = 1000): { diffs: PathValueDiff[]; truncated: boolean } {
  const out: PathValueDiff[] = [];
  walkValues(a, b, '', out, maxPaths);
  out.sort((x, y) => (x.path < y.path ? -1 : x.path > y.path ? 1 : 0));
  return { diffs: out, truncated: out.length >= maxPaths };
}

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { UsageError } from './measure.ts';
import type { Trace } from './trace.ts';

export function writeJson(path: string, value: unknown): void {
  mkdirSync(dirname(resolve(path)), { recursive: true });
  writeFileSync(path, `${JSON.stringify(value, null, 2)}\n`);
}

export function readJson<T>(path: string): T {
  let raw: string;
  try {
    raw = readFileSync(path, 'utf8');
  } catch {
    throw new UsageError(`no such file ${path}`);
  }
  try {
    return JSON.parse(raw) as T;
  } catch (e) {
    throw new UsageError(`${path} is not JSON: ${(e as Error).message}`);
  }
}

export function readTrace(path: string): Trace {
  const t = readJson<Trace>(path);
  if (!Array.isArray(t.ticks) || !t.summary || typeof t.summary.closure_ratio !== 'number') {
    throw new UsageError(`${path} is not a fisher trace`);
  }
  return t;
}

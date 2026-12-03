import { readdirSync, statSync } from 'node:fs';
import { basename, join, resolve } from 'node:path';
import type { DogData } from '../core/src/depot/data.ts';
import { ClientUsageError, loadLog } from './client.ts';
import { diffRuns, type DiffRunsResult } from './compare.ts';
import type { PathValueDiff } from './diff.ts';

export interface LogFile {
  readonly name: string;
  readonly path: string;
}

export interface BehaviorLogResult {
  readonly log: string;
  readonly identical: boolean;
  readonly first_divergent_tick: number | null;
  readonly ticks: number;
  readonly paths: readonly PathValueDiff[];
  readonly truncated: boolean;
  readonly opaque_paths: readonly string[];
  readonly error?: string;
}

export interface BehaviorReport {
  readonly a: string;
  readonly b: string;
  readonly logs: BehaviorLogResult[];
  readonly summary: {
    readonly total: number;
    readonly identical: number;
    readonly diverged: number;
  };
}

export function collectLogs(spec: string): LogFile[] {
  const root = resolve(spec);
  const st = statSync(root, { throwIfNoEntry: false });
  if (!spec.includes(',')) {
    if (!st) throw new ClientUsageError(`no such file or dir ${spec}`);
    if (st.isDirectory()) {
      return readdirSync(root)
        .filter((name) => name.endsWith('.json'))
        .sort()
        .map((name) => ({ name, path: join(root, name) }));
    }
  }
  const files = spec
    .split(',')
    .map((part) => part.trim())
    .filter(Boolean)
    .map((part) => ({ name: basename(part), path: resolve(part) }));
  if (files.length === 0) throw new ClientUsageError(`no logs in ${spec}`);
  for (const file of files) {
    if (!statSync(file.path, { throwIfNoEntry: false })?.isFile()) throw new ClientUsageError(`no such log file ${file.path}`);
  }
  return files;
}

function crashText(crash: DiffRunsResult['crash']): string | undefined {
  if (!crash) return undefined;
  const side = (value?: { readonly tick: number; readonly message: string }): string =>
    value ? `t${value.tick} ${value.message}` : 'ok';
  return `crash: a=${side(crash.a)} b=${side(crash.b)}`;
}

function resultFor(name: string, result: DiffRunsResult): BehaviorLogResult {
  const error = crashText(result.crash);
  return {
    log: name,
    identical: result.identical,
    first_divergent_tick: result.first_divergent_tick,
    ticks: result.ticks,
    paths: result.paths,
    truncated: result.truncated,
    opaque_paths: result.opaque_paths,
    ...(error ? { error } : {}),
  };
}

export async function behaviorReport(opts: {
  a: string;
  b: string;
  logs: string;
  dataA?: string | DogData;
  dataB?: string | DogData;
  checkpointEvery?: number;
}): Promise<BehaviorReport> {
  const files = collectLogs(opts.logs);
  if (files.length === 0) throw new ClientUsageError(`no .json logs in ${opts.logs}`);
  const results: BehaviorLogResult[] = [];
  for (const file of files) {
    const result = await diffRuns({
      a: opts.a,
      b: opts.b,
      log: loadLog(file.path),
      dataA: opts.dataA,
      dataB: opts.dataB,
      checkpointEvery: opts.checkpointEvery,
    });
    results.push(resultFor(file.name, result));
  }
  const diverged = results.filter((result) => !result.identical).length;
  return {
    a: opts.a,
    b: opts.b,
    logs: results,
    summary: { total: results.length, identical: results.length - diverged, diverged },
  };
}

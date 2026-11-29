import { spawn, type ChildProcess } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { createInterface, type Interface } from 'node:readline';
import { distOf, maxDeviation, splitHalfNull, type NullCheck } from './stats.ts';
import { buildTrace, type RawSample, type Trace } from './trace.ts';

export class UsageError extends Error {}

export interface DogLog {
  protocol: 'dog.log';
  game?: { id: string };
  seed: number;
  ticks: unknown[][];
  data?: unknown;
  hashes?: string[];
}

export function loadLog(path: string): DogLog {
  let raw: string;
  try {
    raw = readFileSync(path, 'utf8');
  } catch {
    throw new UsageError(`no such log file ${path}`);
  }
  let parsed: DogLog;
  try {
    parsed = JSON.parse(raw) as DogLog;
  } catch (e) {
    throw new UsageError(`${path} is not JSON: ${(e as Error).message}`);
  }
  if (parsed.protocol !== 'dog.log') {
    throw new UsageError(`${path}: protocol must be "dog.log" (got ${String((parsed as { protocol?: unknown }).protocol)})`);
  }
  if (!Number.isInteger(parsed.seed)) throw new UsageError(`${path}: missing seed`);
  if (!Array.isArray(parsed.ticks)) throw new UsageError(`${path}: missing ticks`);
  return parsed;
}

export function loadData(path: string): unknown {
  let raw: string;
  try {
    raw = readFileSync(path, 'utf8');
  } catch {
    throw new UsageError(`no such data file ${path}`);
  }
  try {
    return JSON.parse(raw);
  } catch (e) {
    throw new UsageError(`${path} is not JSON: ${(e as Error).message}`);
  }
}

function runShellOnce(command: string, cwd?: string): Promise<{ code: number; stdout: string; stderr: string; wall_ns: number }> {
  return new Promise((resolve, reject) => {
    const start = process.hrtime.bigint();
    const child = spawn(command, { shell: true, cwd, stdio: ['ignore', 'pipe', 'pipe'] });
    const outChunks: Buffer[] = [];
    const errChunks: Buffer[] = [];
    child.stdout.on('data', (c: Buffer) => outChunks.push(c));
    child.stderr.on('data', (c: Buffer) => errChunks.push(c));
    child.on('error', reject);
    child.on('exit', (code) => {
      const wall_ns = Number(process.hrtime.bigint() - start);
      resolve({
        code: code ?? 1,
        stdout: Buffer.concat(outChunks).toString('utf8'),
        stderr: Buffer.concat(errChunks).toString('utf8'),
        wall_ns,
      });
    });
  });
}

function parseStdoutSample(stdout: string): { total_ns?: number; parts?: Record<string, number> } {
  const lines = stdout
    .split(/\r?\n/)
    .map((l) => l.trim())
    .filter(Boolean);
  for (let i = lines.length - 1; i >= 0; i--) {
    const line = lines[i]!;
    if (!line.startsWith('{') || !line.endsWith('}')) continue;
    try {
      const obj = JSON.parse(line) as Record<string, unknown>;
      const out: { total_ns?: number; parts?: Record<string, number> } = {};
      if (typeof obj.total_ns === 'number' && Number.isFinite(obj.total_ns)) {
        out.total_ns = obj.total_ns;
      }
      if (obj.parts && typeof obj.parts === 'object' && !Array.isArray(obj.parts)) {
        const parts: Record<string, number> = {};
        for (const [k, v] of Object.entries(obj.parts as Record<string, unknown>)) {
          if (typeof v === 'number' && Number.isFinite(v)) parts[k] = v;
        }
        out.parts = parts;
      }
      return out;
    } catch {
      continue;
    }
  }
  return {};
}

export async function measureCommand(opts: {
  command: string;
  repeat: number;
  warmup?: number;
  clock?: 'wall' | 'inner';
  partsMode?: 'auto' | 'json' | 'none';
  cwd?: string;
}): Promise<Trace> {
  const repeat = Math.max(1, opts.repeat);
  const warmup = Math.max(0, opts.warmup ?? 0);
  const clock = opts.clock ?? 'wall';
  const partsMode = opts.partsMode ?? 'auto';

  for (let i = 0; i < warmup; i++) {
    const w = await runShellOnce(opts.command, opts.cwd);
    if (w.code !== 0) throw new Error(`warmup run failed (${w.code}): ${w.stderr.trim()}`);
  }

  const runs: RawSample[][] = [];
  for (let i = 0; i < repeat; i++) {
    const r = await runShellOnce(opts.command, opts.cwd);
    if (r.code !== 0) throw new Error(`command failed (${r.code}): ${r.stderr.trim()}`);
    const parsed = partsMode === 'none' ? {} : parseStdoutSample(r.stdout);
    if (partsMode === 'json' && !parsed.parts && parsed.total_ns === undefined) {
      throw new UsageError(`--parts json requested, but stdout contained no JSON timings`);
    }
    if (clock === 'inner' && parsed.total_ns === undefined) {
      throw new UsageError(`--clock inner requested, but stdout contained no numeric total_ns`);
    }
    const total_ns = clock === 'inner' ? parsed.total_ns! : r.wall_ns;
    runs.push([{ total_ns, ...(parsed.parts ? { parts: parsed.parts } : {}) }]);
  }

  return buildTrace(opts.command, 'command', runs);
}

interface Hello {
  protocol: string;
  caps: string[];
}

interface StepReply {
  tick: number;
  cost?: { total_ns: number; parts?: Record<string, number> };
}

class DogGameSession {
  private proc: ChildProcess;
  private rl: Interface;
  private queue: Promise<unknown> = Promise.resolve();
  private pending: ((line: string) => void)[] = [];
  private lines: string[] = [];
  private dead = false;

  constructor(command: string) {
    this.proc = spawn(command, { shell: true, stdio: ['pipe', 'pipe', 'inherit'] });
    this.rl = createInterface({ input: this.proc.stdout as NodeJS.ReadableStream, terminal: false });
    this.rl.on('line', (line) => {
      const waiter = this.pending.shift();
      if (waiter) waiter(line);
      else this.lines.push(line);
    });
    this.proc.on('exit', () => {
      for (const w of this.pending.splice(0)) w('');
      this.dead = true;
    });
  }

  private nextLine(): Promise<string> {
    const buffered = this.lines.shift();
    if (buffered !== undefined) return Promise.resolve(buffered);
    if (this.dead) return Promise.resolve('');
    return new Promise((resolve) => this.pending.push(resolve));
  }

  send<T>(req: Record<string, unknown>): Promise<T> {
    const run = this.queue.then(async () => {
      this.proc.stdin!.write(`${JSON.stringify(req)}\n`);
      const line = await this.nextLine();
      if (!line) throw new UsageError('game process exited without a reply');
      const res = JSON.parse(line) as { ok?: boolean; error?: { kind: string; message: string } };
      if (res.ok === false) {
        const err = res.error ?? { kind: 'crash', message: 'unknown' };
        throw new UsageError(`${err.kind}: ${err.message}`);
      }
      return res as T;
    });
    this.queue = run.then(() => undefined, () => undefined);
    return run;
  }

  async close(): Promise<void> {
    if (!this.dead) {
      try {
        await this.send({ op: 'bye' });
      } catch {
        this.proc.kill();
      }
    }
    this.rl.close();
  }
}

export async function recordDogGame(opts: {
  command: string;
  log: DogLog;
  logName?: string;
  repeat: number;
  warmup?: number;
  data?: unknown;
}): Promise<Trace> {
  const repeat = Math.max(1, opts.repeat);
  const warmup = Math.max(0, opts.warmup ?? 0);
  const session = new DogGameSession(opts.command);
  const data = opts.data ?? opts.log.data;

  try {
    const hello = await session.send<Hello>({ op: 'hello' });
    if (hello.protocol !== 'dog.game') {
      throw new UsageError(`game protocol must be "dog.game" (got ${String(hello.protocol)})`);
    }
    if (!Array.isArray(hello.caps) || !hello.caps.includes('cost')) {
      throw new UsageError(`game ${opts.command} lacks "cost" capability`);
    }

    const runOnce = async (): Promise<RawSample[]> => {
      await session.send({ op: 'reset', seed: opts.log.seed, ...(data !== undefined ? { data } : {}) });
      const samples: RawSample[] = [];
      for (const batch of opts.log.ticks) {
        const r = await session.send<StepReply>({ op: 'step', commands: batch ?? [] });
        const parts: Record<string, number> = {};
        for (const [k, v] of Object.entries(r.cost?.parts ?? {})) parts[k] = Number(v);
        samples.push({ total_ns: Number(r.cost?.total_ns ?? 0), parts });
      }
      return samples;
    };

    for (let w = 0; w < warmup; w++) await runOnce();
    const runs: RawSample[][] = [];
    for (let i = 0; i < repeat; i++) runs.push(await runOnce());
    return buildTrace(opts.command, 'dog.game', runs, opts.logName);
  } finally {
    await session.close();
  }
}

export interface FloorResult {
  source: string;
  mode: 'command' | 'dog.game';
  repeat: number;
  ticks: { tick: number; total_ns_max: number; residual_ns_max: number; parts: Record<string, number> }[];
  total_ns_max: number;
  summary_spread_ns: number;
  residual_spread_ns: number;
  recommended_floor_ns: number;
  null_test: NullCheck;
}

export function floorFromTrace(trace: Trace, rawTotals: readonly number[], rawResiduals: readonly number[][], rawTotalsPerTick: readonly number[][], rawPartsPerTick: Record<string, number[][]>, floorNs = 0): FloorResult {
  const ticks = trace.ticks.map((t, i) => {
    const parts: Record<string, number> = {};
    for (const [name, matrix] of Object.entries(rawPartsPerTick)) {
      if (matrix[i]) parts[name] = Math.round(maxDeviation(matrix[i]!));
    }
    return {
      tick: t.tick,
      total_ns_max: Math.round(maxDeviation(rawTotalsPerTick[i] ?? [])),
      residual_ns_max: Math.round(maxDeviation(rawResiduals[i] ?? [])),
      parts,
    };
  });
  const total_ns_max = Math.max(0, ...ticks.map((t) => t.total_ns_max));
  const recommended_floor_ns = Math.max(1, Math.ceil(total_ns_max), Math.ceil(trace.summary.total_ns.spread * 2));
  const checkFloor = floorNs > 0 ? floorNs : recommended_floor_ns;
  return {
    source: trace.source,
    mode: trace.mode,
    repeat: trace.repeat,
    ticks,
    total_ns_max,
    summary_spread_ns: Math.round(trace.summary.total_ns.spread),
    residual_spread_ns: Math.round(trace.summary.residual_ns.spread),
    recommended_floor_ns,
    null_test: splitHalfNull(rawTotals, checkFloor),
  };
}

export async function measureFloor(opts: {
  mode: 'command' | 'dog.game';
  command: string;
  repeat: number;
  warmup?: number;
  clock?: 'wall' | 'inner';
  partsMode?: 'auto' | 'json' | 'none';
  log?: DogLog;
  logName?: string;
  data?: unknown;
  floorNs?: number;
}): Promise<FloorResult> {
  const repeat = Math.max(2, opts.repeat);
  const runs: RawSample[][] = [];
  let source = opts.command;

  if (opts.mode === 'command') {
    const warmup = Math.max(0, opts.warmup ?? 0);
    const clock = opts.clock ?? 'wall';
    const partsMode = opts.partsMode ?? 'auto';
    for (let i = 0; i < warmup; i++) {
      const w = await runShellOnce(opts.command);
      if (w.code !== 0) throw new Error(`warmup run failed (${w.code}): ${w.stderr.trim()}`);
    }
    for (let i = 0; i < repeat; i++) {
      const r = await runShellOnce(opts.command);
      if (r.code !== 0) throw new Error(`command failed (${r.code}): ${r.stderr.trim()}`);
      const parsed = partsMode === 'none' ? {} : parseStdoutSample(r.stdout);
      const total_ns = clock === 'inner' && parsed.total_ns !== undefined ? parsed.total_ns : r.wall_ns;
      runs.push([{ total_ns, ...(parsed.parts ? { parts: parsed.parts } : {}) }]);
    }
  } else {
    if (!opts.log) throw new UsageError('dog.game floor requires --log');
    const warmup = Math.max(0, opts.warmup ?? 0);
    const session = new DogGameSession(opts.command);
    const data = opts.data ?? opts.log.data;
    try {
      const hello = await session.send<Hello>({ op: 'hello' });
      if (hello.protocol !== 'dog.game') {
        throw new UsageError(`game protocol must be "dog.game" (got ${String(hello.protocol)})`);
      }
      if (!Array.isArray(hello.caps) || !hello.caps.includes('cost')) {
        throw new UsageError(`game ${opts.command} lacks "cost" capability`);
      }
      const runOnce = async (): Promise<RawSample[]> => {
        await session.send({ op: 'reset', seed: opts.log!.seed, ...(data !== undefined ? { data } : {}) });
        const out: RawSample[] = [];
        for (const batch of opts.log!.ticks) {
          const r = await session.send<StepReply>({ op: 'step', commands: batch ?? [] });
          const parts: Record<string, number> = {};
          for (const [k, v] of Object.entries(r.cost?.parts ?? {})) parts[k] = Number(v);
          out.push({ total_ns: Number(r.cost?.total_ns ?? 0), parts });
        }
        return out;
      };
      for (let w = 0; w < warmup; w++) await runOnce();
      for (let i = 0; i < repeat; i++) runs.push(await runOnce());
    } finally {
      await session.close();
    }
  }

  const trace = buildTrace(source, opts.mode, runs, opts.logName);
  const stepCount = runs[0]?.length ?? 0;
  const runTotals = runs.map((run) => run.reduce((acc, s) => acc + s.total_ns, 0));
  const rawResiduals: number[][] = [];
  const rawTotalsPerTick: number[][] = [];
  const rawPartsPerTick: Record<string, number[][]> = {};
  for (let t = 0; t < stepCount; t++) {
    rawTotalsPerTick.push(runs.map((r) => r[t]!.total_ns));
    rawResiduals.push(runs.map((r) => {
      let sum = 0;
      for (const v of Object.values(r[t]!.parts ?? {})) sum += v;
      return r[t]!.total_ns - sum;
    }));
    const names = new Set<string>();
    for (const r of runs) for (const k of Object.keys(r[t]!.parts ?? {})) names.add(k);
    for (const name of names) {
      rawPartsPerTick[name] ??= [];
      rawPartsPerTick[name]![t] = runs.map((r) => r[t]!.parts?.[name] ?? 0);
    }
  }
  const res = floorFromTrace(trace, runTotals, rawResiduals, rawTotalsPerTick, rawPartsPerTick, opts.floorNs ?? 0);

  void distOf(runTotals);
  return res;
}

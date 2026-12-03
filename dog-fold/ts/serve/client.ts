import { spawn, type ChildProcess } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { createInterface, type Interface } from 'node:readline';
import type { DogData } from '../core/src/depot/data.ts';
import type { SliceQuery } from '../core/src/ecs/ecs.ts';

export class ClientUsageError extends Error {}
export class GameError extends Error {
  readonly kind: string;
  readonly tick?: number;
  constructor(kind: string, message: string, tick?: number) {
    super(`${kind}: ${message}`);
    this.kind = kind;
    this.tick = tick;
  }
}

export interface HelloReply {
  ok: true;
  protocol: string;
  game: { id: string; version: string };
  caps: string[];
  steps_per_second: number;
  actions: Record<string, unknown>[];
  assertions?: string[];
  goals?: string[];
  tables?: string[];
  opaque_paths?: string[];
}

export interface Cost {
  total_ns: number;
  parts?: Record<string, number>;
}

export interface TickReply {
  ok: true;
  tick: number;
  hash: string;
  obs?: unknown;
  cell?: string;
  cost?: Cost;
}

export interface RunReply {
  ok: true;
  tick: number;
  hashes: string[];
  cells?: string[];
  costs?: Cost[];
  obs?: unknown;
}

export interface DogLog {
  protocol: 'dog.log';
  game: { id: string; version: string };
  seed: number;
  data?: string | DogData;
  ticks: unknown[][];
  hashes?: string[];
  meta?: Record<string, unknown>;
}

export function loadLog(path: string): DogLog {
  if (!existsSync(path)) throw new ClientUsageError(`no such log file ${path}`);
  let raw: unknown;
  try {
    raw = JSON.parse(readFileSync(path, 'utf8'));
  } catch (error) {
    throw new ClientUsageError(`invalid log JSON ${path}: ${error instanceof Error ? error.message : String(error)}`);
  }
  const obj = raw as Record<string, unknown> | null;
  if (!obj || typeof obj !== 'object' || obj.protocol !== 'dog.log' || !Number.isInteger(obj.seed) || !Array.isArray(obj.ticks)) {
    throw new ClientUsageError(`invalid dog.log in ${path}`);
  }
  return obj as unknown as DogLog;
}

export class GameProc {
  private proc: ChildProcess;
  private rl: Interface;
  private queue: Promise<unknown> = Promise.resolve();
  private pending: ((line: string) => void)[] = [];
  private lines: string[] = [];
  private dead = false;
  private stderrBuf = '';
  hello!: HelloReply;

  constructor(command: string, cwd?: string) {
    this.proc = spawn(command, { shell: true, cwd, stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
    this.rl = createInterface({ input: this.proc.stdout as NodeJS.ReadableStream, terminal: false });
    this.rl.on('line', (line) => {
      const waiter = this.pending.shift();
      if (waiter) waiter(line);
      else this.lines.push(line);
    });
    this.proc.stderr?.on('data', (chunk: Buffer | string) => {
      this.stderrBuf += String(chunk);
    });
    this.proc.on('exit', () => {
      const waiters = this.pending.splice(0);
      for (const w of waiters) w('');
      this.dead = true;
    });
  }

  private nextLine(): Promise<string> {
    const buffered = this.lines.shift();
    if (buffered !== undefined) return Promise.resolve(buffered);
    if (this.dead) return Promise.resolve('');
    return new Promise((resolve) => {
      this.pending.push(resolve);
    });
  }

  get stderr(): string {
    return this.stderrBuf;
  }

  request(req: Record<string, unknown>, timeoutMs = 0): Promise<Record<string, unknown>> {
    const run = this.queue.then(async () => {
      this.proc.stdin!.write(`${JSON.stringify(req)}\n`);
      const linePromise = this.nextLine();
      let line: string;
      if (timeoutMs > 0) {
        let timer: NodeJS.Timeout | undefined;
        try {
          line = await Promise.race([
            linePromise,
            new Promise<string>((_resolve, reject) => {
              timer = setTimeout(() => {
                this.proc.kill();
                reject(new Error('request timeout'));
              }, timeoutMs);
            }),
          ]);
        } finally {
          if (timer) clearTimeout(timer);
        }
      } else {
        line = await linePromise;
      }
      if (!line) {
        const extra = this.stderrBuf.trim();
        throw new GameError('crash', extra ? `game process exited: ${extra}` : 'game process exited without a reply');
      }
      return JSON.parse(line) as Record<string, unknown>;
    });
    this.queue = run.then(
      () => undefined,
      () => undefined,
    );
    return run;
  }

  async send<T = Record<string, unknown>>(req: Record<string, unknown>, timeoutMs = 0): Promise<T> {
    const res = (await this.request(req, timeoutMs)) as Record<string, unknown> & {
      ok: boolean;
      error?: { kind: string; message: string; tick?: number };
    };
    if (res.ok === false) {
      const err = res.error ?? { kind: 'crash', message: 'unknown' };
      throw new GameError(err.kind, err.message, err.tick);
    }
    return res as T;
  }

  async connect(): Promise<HelloReply> {
    this.hello = await this.send<HelloReply>({ op: 'hello' });
    return this.hello;
  }

  reset(seed: number, opts: { checkpoint_every?: number; data?: string | DogData } = {}): Promise<TickReply> {
    return this.send<TickReply>({
      op: 'reset',
      seed,
      ...(opts.checkpoint_every !== undefined ? { checkpoint_every: opts.checkpoint_every } : {}),
      ...(opts.data !== undefined ? { data: opts.data } : {}),
    });
  }

  step(commands: unknown[]): Promise<TickReply> {
    return this.send<TickReply>({ op: 'step', commands });
  }

  run(ticks: unknown[][]): Promise<RunReply> {
    return this.send<RunReply>({ op: 'run', ticks });
  }

  seek(tick: number): Promise<TickReply> {
    return this.send<TickReply>({ op: 'seek', tick });
  }

  state(): Promise<{ ok: true; tick: number; state: unknown }> {
    return this.send({ op: 'state' });
  }

  slice(query: SliceQuery): Promise<{ ok: true; tick: number; hash: string; slice: unknown }> {
    return this.send({ op: 'slice', ...query });
  }

  snapshot(): Promise<{ ok: true; tick: number; hash: string; snapshot: unknown }> {
    return this.send({ op: 'snapshot' });
  }

  restore(snapshot: unknown): Promise<TickReply> {
    return this.send<TickReply>({ op: 'restore', snapshot });
  }

  assert(ids: string[]): Promise<{ ok: true; tick: number; results: { id: string; pass: boolean }[] }> {
    return this.send({ op: 'assert', ids });
  }

  async close(): Promise<void> {
    try {
      if (!this.dead) await this.send({ op: 'bye' }, 2000);
    } catch {}
    this.rl.close();
    this.proc.kill();
  }
}

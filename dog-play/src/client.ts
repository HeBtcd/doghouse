import { spawn, type ChildProcess } from 'node:child_process';
import { createInterface } from 'node:readline';

export class UsageError extends Error {}

export type Command = { kind: string; [k: string]: unknown };
export type Batch = Command[];

export interface Hello {
  protocol: 'dog.game';
  game: { id: string; version: string };
  caps: string[];
  steps_per_second: number;
  actions: Command[];
  assertions: string[];
  goals: string[];
  tables?: string[];
  opaque_paths?: string[];
}

export interface TickReply {
  ok: true;
  tick: number;
  hash: string;
  obs?: unknown;
  cell?: string;
  cost?: { total_ns: number; parts?: Record<string, number> };
}

export interface AssertResult {
  id: string;
  pass: boolean;
  message?: string;
  expected?: unknown;
  actual?: unknown;
}

type Pending = { resolve: (v: any) => void; reject: (e: Error) => void; timer?: NodeJS.Timeout };

export class GameClient {
  private proc: ChildProcess;
  private pending: Pending[] = [];
  private closed = false;
  stderr = '';

  constructor(cmd: string) {
    this.proc = spawn(cmd, { shell: true, stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
    const rl = createInterface({ input: this.proc.stdout! });
    rl.on('line', (line) => {
      const p = this.pending.shift();
      if (!p) return;
      if (p.timer) clearTimeout(p.timer);
      try {
        p.resolve(JSON.parse(line));
      } catch (e) {
        p.reject(e as Error);
      }
    });
    this.proc.stderr!.on('data', (d) => {
      this.stderr += d;
    });
    this.proc.on('exit', () => {
      this.closed = true;
      while (this.pending.length) this.pending.shift()!.reject(new Error('game exited'));
    });
  }

  request(req: object, timeoutMs = 15000): Promise<any> {
    return new Promise((resolve, reject) => {
      if (this.closed) return reject(new Error('game exited'));
      const p: Pending = { resolve, reject };
      if (timeoutMs > 0) {
        p.timer = setTimeout(() => {
          const i = this.pending.indexOf(p);
          if (i >= 0) this.pending.splice(i, 1);
          reject(new Error('request timeout'));
        }, timeoutMs);
      }
      this.pending.push(p);
      this.proc.stdin!.write(`${JSON.stringify(req)}\n`);
    });
  }

  async hello(): Promise<Hello> {
    const r = await this.request({ op: 'hello' });
    if (!r.ok) throw new Error(`hello failed: ${JSON.stringify(r.error)}`);
    if (r.protocol !== 'dog.game') {
      throw new UsageError(`game protocol must be "dog.game" (got ${String(r.protocol)})`);
    }
    return r as Hello;
  }

  async reset(seed: number, opts?: { data?: unknown; checkpoint_every?: number }): Promise<TickReply> {
    return this.okReq({
      op: 'reset',
      seed,
      ...(opts?.checkpoint_every !== undefined ? { checkpoint_every: opts.checkpoint_every } : {}),
      ...(opts?.data !== undefined ? { data: opts.data } : {}),
    });
  }

  async run(ticks: Batch[]): Promise<{ tick: number; hashes: string[]; cells?: string[]; obs?: unknown }> {
    const r = await this.request({ op: 'run', ticks }, Math.max(15000, ticks.length * 50));
    if (!r.ok) throw new GameError(r);
    return r;
  }

  async assert(ids: string[]): Promise<AssertResult[]> {
    const r = await this.request({ op: 'assert', ids });
    if (!r.ok) throw new GameError(r);
    return r.results as AssertResult[];
  }

  private async okReq(req: object): Promise<any> {
    const r = await this.request(req);
    if (!r.ok) throw new GameError(r);
    return r;
  }

  async replayFromReset(
    seed: number,
    ticks: Batch[],
    assertIds?: string[],
    data?: unknown,
  ): Promise<{ hashes: string[]; cells?: string[]; assert?: AssertResult[]; crashed?: string; initHash?: string }> {
    const init = await this.reset(seed, data !== undefined ? { data } : undefined);
    try {
      const r = await this.run(ticks);
      let assert: AssertResult[] | undefined;
      if (assertIds && assertIds.length) assert = await this.assert(assertIds);
      return { initHash: init.hash, hashes: r.hashes, cells: r.cells, assert };
    } catch (e) {
      if (e instanceof GameError) return { initHash: init.hash, hashes: [], crashed: `${e.kind}:${e.message}` };
      throw e;
    }
  }

  async close(): Promise<void> {
    if (!this.closed) {
      try {
        await this.request({ op: 'bye' }, 2000);
      } catch (err) {
        const message = err instanceof Error ? err.message : String(err);
        if (message !== 'game exited' && message !== 'request timeout') {
          this.stderr += `\n[close] bye failed: ${message}`;
        }
      }
    }
    if (!this.closed && this.proc.exitCode === null) {
      try {
        this.proc.kill();
      } catch (err) {
        const code = (err as NodeJS.ErrnoException).code;
        if (code !== 'ESRCH') {
          const message = err instanceof Error ? err.message : String(err);
          this.stderr += `\n[close] kill failed: ${message}`;
        }
      }
    }
  }
}

export class GameError extends Error {
  kind: string;
  tick?: number;
  constructor(r: any) {
    super(r.error?.message ?? 'game error');
    this.kind = r.error?.kind ?? 'crash';
    this.tick = r.error?.tick;
  }
}

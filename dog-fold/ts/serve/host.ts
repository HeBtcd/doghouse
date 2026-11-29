import { createInterface } from 'node:readline';
import { createServer } from 'node:net';
import type { Writable } from 'node:stream';
import { hash } from '../core/src/sim/hash.ts';
import { loadData, type DogData } from '../core/src/depot/data.ts';
import { sliceState, type SliceQuery } from '../core/src/ecs/ecs.ts';
import { stateDiff } from './diff.ts';

export interface AdapterAssertion {
  readonly id: string;
  readonly check: (state: unknown) => { pass: boolean; message?: string; expected?: unknown; actual?: unknown };
}

export interface SimAdapter {
  readonly game: { id: string; version: string };
  readonly stepsPerSecond: number;
  readonly actions: readonly unknown[];
  readonly goals: readonly string[];
  readonly tables?: readonly string[];
  readonly opaquePaths?: readonly string[];
  readonly init: (seed: number, data?: DogData) => unknown;
  readonly parts: readonly { name: string; run: (state: unknown, commands: readonly unknown[], data?: DogData) => unknown }[];
  readonly cell: (state: unknown) => string;
  readonly assertions: readonly AdapterAssertion[];
  readonly sources: () => readonly string[];
}

export type AdapterFactory = (reload: number) => Promise<SimAdapter>;

export interface Cost {
  total_ns: number;
  parts: Record<string, number>;
}

function freeze<T>(value: T): T {
  if (typeof value !== 'object' || value === null || Object.isFrozen(value)) return value;
  Object.freeze(value);
  for (const key of Object.keys(value)) freeze((value as Record<string, unknown>)[key]);
  return value;
}

const CAPS = ['seek', 'snapshot', 'state', 'slice', 'assert', 'cell', 'cost', 'data', 'reload'] as const;

const OPS: Record<string, { required: [string, string][]; optional: [string, string][] }> = {
  hello: { required: [], optional: [] },
  reset: { required: [['seed', 'number']], optional: [['checkpoint_every', 'number'], ['data', 'any']] },
  step: { required: [['commands', 'array']], optional: [] },
  run: { required: [['ticks', 'array']], optional: [] },
  seek: { required: [['tick', 'number']], optional: [] },
  snapshot: { required: [], optional: [] },
  restore: { required: [['snapshot', 'any']], optional: [] },
  state: { required: [], optional: [] },
  slice: { required: [], optional: [['ids', 'array'], ['tables', 'array'], ['center', 'array'], ['radius', 'number'], ['pos_table', 'string'], ['changed_since_tick', 'number']] },
  assert: { required: [['ids', 'array']], optional: [] },
  reload: { required: [], optional: [] },
  bye: { required: [], optional: [] },
};

interface Fold {
  state: unknown;
  states: unknown[];
  hashes: string[];
}

export class Session {
  adapter!: SimAdapter;
  log: unknown[][] = [];
  hashAt: string[] = [];
  current: unknown = null;
  seed = 0;
  data: DogData | undefined = undefined;
  live = false;
  reloadCount = 0;
  checkpointEvery = 64;
  checkpoints: { tick: number; state: unknown }[] = [];

  constructor(private readonly factory: AdapterFactory) {}

  tick(): number {
    return this.log.length;
  }

  private fold(commands: readonly unknown[]): { state: unknown; cost: Cost } {
    let state = this.current;
    const parts: Record<string, number> = {};
    const start = process.hrtime.bigint();
    const batch = freeze(commands);
    const frozenData = this.data !== undefined ? freeze(this.data) : undefined;
    for (const part of this.adapter.parts) {
      const at = process.hrtime.bigint();
      state = part.run(freeze(state), batch, frozenData);
      parts[part.name] = Number(process.hrtime.bigint() - at);
    }
    return { state, cost: { total_ns: Number(process.hrtime.bigint() - start), parts } };
  }

  private need(kind: string, message: string): { ok: false; error: { kind: string; message: string; tick?: number } } {
    return { ok: false, error: this.live ? { kind, message, tick: this.tick() } : { kind, message } };
  }

  private check(request: Record<string, unknown>): { ok: false; error: { kind: string; message: string } } | null {
    const op = request.op;
    if (typeof op !== 'string' || !(op in OPS)) return { ok: false, error: { kind: 'usage', message: `unknown op ${JSON.stringify(op)}` } };
    const spec = OPS[op];
    const allowed = new Set(['op', ...spec.required.map(([key]) => key), ...spec.optional.map(([key]) => key)]);
    const extra = Object.keys(request).find((key) => !allowed.has(key));
    if (extra) return { ok: false, error: { kind: 'usage', message: `${op} takes no field ${extra}` } };
    for (const [key, type] of spec.required) {
      const value = request[key];
      const bad = type === 'array' ? !Array.isArray(value) : type === 'number' ? typeof value !== 'number' || !Number.isFinite(value) : value === undefined;
      if (bad) return { ok: false, error: { kind: 'usage', message: `${op} needs ${key}` } };
    }
    return null;
  }

  private tickReply(extra: Record<string, unknown> = {}) {
    return { ok: true, tick: this.tick(), hash: this.hashAt[this.tick()], cell: this.adapter.cell(this.current), ...extra };
  }

  async handle(request: unknown): Promise<Record<string, unknown>> {
    if (typeof request !== 'object' || request === null || Array.isArray(request)) {
      return { ok: false, error: { kind: 'usage', message: 'request must be an object' } };
    }
    const invalid = this.check(request as Record<string, unknown>);
    if (invalid) return invalid;
    const req = request as Record<string, unknown>;
    const op = req.op as string;
    if (op === 'hello') {
      this.adapter ??= await this.factory(0);
      return {
        ok: true,
        protocol: 'dog.game',
        game: this.adapter.game,
        caps: [...CAPS],
        steps_per_second: this.adapter.stepsPerSecond,
        actions: this.adapter.actions,
        assertions: this.adapter.assertions.map((assertion) => assertion.id),
        goals: this.adapter.goals,
        ...(this.adapter.tables ? { tables: [...this.adapter.tables] } : {}),
        ...(this.adapter.opaquePaths ? { opaque_paths: [...this.adapter.opaquePaths] } : {}),
      };
    }
    if (op === 'frame') return this.need('unsupported', 'this host has no frame cap');
    if (!this.adapter) await this.handle({ op: 'hello' });
    switch (op) {
      case 'reset': {
        const seed = req.seed as number;
        if (!Number.isInteger(seed) || seed < 0 || seed > 0xffffffff) return this.need('usage', 'seed must be an integer in 0..4294967295');
        const every = req.checkpoint_every as number | undefined;
        if (every !== undefined && (!Number.isInteger(every) || every < 1)) return this.need('usage', 'checkpoint_every must be an integer >= 1');
        let nextData: DogData | undefined;
        if (req.data !== undefined) {
          if (typeof req.data !== 'string' && (typeof req.data !== 'object' || req.data === null || Array.isArray(req.data))) {
            return this.need('usage', 'data must be a file path or dog.data object');
          }
          try {
            nextData = loadData(req.data as string | DogData);
          } catch (error) {
            return this.need('usage', error instanceof Error ? error.message : String(error));
          }
        }
        this.seed = seed;
        this.data = nextData;
        this.checkpointEvery = every ?? 64;
        this.log = [];
        this.current = freeze(this.adapter.init(seed, this.data !== undefined ? freeze(this.data) : undefined));
        this.hashAt = [`sha256:${hash(this.current)}`];
        this.checkpoints = [{ tick: 0, state: this.current }];
        this.live = true;
        return this.tickReply();
      }
      case 'step': {
        if (!this.live) return this.need('usage', 'reset first');
        const commands = req.commands as unknown[];
        try {
          const { state, cost } = this.fold(commands);
          this.log.push(commands);
          this.current = state;
          this.hashAt.push(`sha256:${hash(state)}`);
          this.saveCheckpoint(this.tick(), state);
          return this.tickReply({ cost });
        } catch (error) {
          return this.need('crash', error instanceof Error ? error.message : String(error));
        }
      }
      case 'run': {
        if (!this.live) return this.need('usage', 'reset first');
        const ticks = req.ticks as unknown[][];
        for (const batch of ticks) if (!Array.isArray(batch)) return this.need('usage', 'every tick must be a batch');
        const hashes: string[] = [];
        const cells: string[] = [];
        const costs: Cost[] = [];
        try {
          for (const batch of ticks) {
            const { state, cost } = this.fold(batch);
            this.log.push(batch);
            this.current = state;
            const digest = `sha256:${hash(state)}`;
            this.hashAt.push(digest);
            hashes.push(digest);
            cells.push(this.adapter.cell(state));
            costs.push(cost);
            this.saveCheckpoint(this.tick(), state);
          }
          return { ok: true, tick: this.tick(), hashes, cells, costs };
        } catch (error) {
          return this.need('crash', error instanceof Error ? error.message : String(error));
        }
      }
      case 'seek': {
        if (!this.live) return this.need('usage', 'reset first');
        const tick = req.tick as number;
        if (!Number.isInteger(tick) || tick < 0 || tick > this.tick()) return this.need('usage', `tick must be an integer in 0..${this.tick()}`);
        this.log = this.log.slice(0, tick);
        const base = this.checkpoints.filter((cp) => cp.tick <= tick).at(-1)!;
        const folded = this.foldLog(this.adapter, this.log.slice(base.tick), base.state, base.tick, this.data);
        this.current = folded.state;
        this.hashAt = this.hashAt.slice(0, base.tick).concat(folded.hashes);
        this.checkpoints = this.checkpoints.filter((cp) => cp.tick <= tick);
        return this.tickReply();
      }
      case 'snapshot': {
        if (!this.live) return this.need('usage', 'reset first');
        const snapshot = JSON.parse(
          JSON.stringify({
            seed: this.seed,
            log: this.log,
            hashAt: this.hashAt,
            state: this.current,
            ...(this.data !== undefined ? { data: this.data } : {}),
          }),
        );
        return { ok: true, tick: this.tick(), hash: this.hashAt[this.tick()], snapshot };
      }
      case 'restore': {
        if (!this.live) return this.need('usage', 'reset first');
        const raw = req.snapshot as { seed?: unknown; log?: unknown; state?: unknown; hashAt?: unknown; data?: unknown };
        if (typeof raw !== 'object' || raw === null || !Array.isArray(raw.log) || !Array.isArray(raw.hashAt) || typeof raw.seed !== 'number') {
          return this.need('usage', 'snapshot is not one this host made');
        }
        const snapshot = JSON.parse(JSON.stringify(raw)) as { seed: number; log: unknown[][]; state: unknown; hashAt: string[]; data?: DogData };
        const nextData = snapshot.data !== undefined ? loadData(snapshot.data) : undefined;
        const theirs = snapshot.hashAt;
        if (theirs.length !== snapshot.log.length + 1 || `sha256:${hash(snapshot.state)}` !== theirs[snapshot.log.length]) {
          return this.need('usage', 'snapshot hash mismatch');
        }
        const sameSeed = snapshot.seed === this.seed;
        const sameData = JSON.stringify(nextData) === JSON.stringify(this.data);
        const kept = this.checkpoints.filter((cp) => sameSeed && sameData && cp.tick < theirs.length && this.hashAt[cp.tick] === theirs[cp.tick]);
        this.seed = snapshot.seed;
        this.data = nextData;
        this.log = snapshot.log;
        this.checkpoints = kept.length > 0 ? kept : [{ tick: 0, state: this.adapter.init(this.seed, this.data !== undefined ? freeze(this.data) : undefined) }];
        this.hashAt = theirs;
        this.current = snapshot.state;
        return this.tickReply();
      }
      case 'state': {
        if (!this.live) return this.need('usage', 'reset first');
        return { ok: true, tick: this.tick(), state: this.current };
      }
      case 'slice': {
        if (!this.live) return this.need('usage', 'reset first');
        if (req.ids !== undefined && (!Array.isArray(req.ids) || !req.ids.every((x) => typeof x === 'string'))) {
          return this.need('usage', 'ids must be an array of strings');
        }
        if (req.tables !== undefined && (!Array.isArray(req.tables) || !req.tables.every((x) => typeof x === 'string'))) {
          return this.need('usage', 'tables must be an array of strings');
        }
        if ((req.center !== undefined) !== (req.radius !== undefined)) {
          return this.need('usage', 'center and radius must be provided together');
        }
        if (req.center !== undefined) {
          if (!Array.isArray(req.center) || (req.center.length !== 2 && req.center.length !== 3) || !req.center.every((n) => typeof n === 'number' && Number.isFinite(n))) {
            return this.need('usage', 'center must be [x,y] or [x,y,z]');
          }
          if (typeof req.radius !== 'number' || !Number.isFinite(req.radius) || req.radius < 0) {
            return this.need('usage', 'radius must be a finite number >= 0');
          }
        }
        if (req.pos_table !== undefined && (typeof req.pos_table !== 'string' || req.pos_table.length === 0)) {
          return this.need('usage', 'pos_table must be a non-empty string');
        }
        let refState: unknown;
        if (req.changed_since_tick !== undefined) {
          const refTick = req.changed_since_tick as number;
          if (!Number.isInteger(refTick) || refTick < 0 || refTick > this.tick()) {
            return this.need('usage', `changed_since_tick must be an integer in 0..${this.tick()}`);
          }
          refState = refTick === this.tick() ? this.current : this.statesAt(refTick);
        }
        const query: SliceQuery = {
          ids: req.ids as string[] | undefined,
          tables: req.tables as string[] | undefined,
          center: req.center as [number, number] | [number, number, number] | undefined,
          radius: req.radius as number | undefined,
          pos_table: req.pos_table as string | undefined,
          changed_since_tick: req.changed_since_tick as number | undefined,
        };
        const slice = sliceState(this.current, query, refState);
        return { ok: true, tick: this.tick(), hash: this.hashAt[this.tick()], slice };
      }
      case 'assert': {
        if (!this.live) return this.need('usage', 'reset first');
        const ids = req.ids as unknown[];
        if (!ids.every((id) => typeof id === 'string')) return this.need('usage', 'ids must be strings');
        const known = new Map(this.adapter.assertions.map((assertion) => [assertion.id, assertion]));
        const unknown = ids.find((id) => !known.has(id as string));
        if (unknown !== undefined) return this.need('usage', `unknown assertion ${unknown}`);
        const results = (ids as string[]).map((id) => {
          const verdict = known.get(id)!.check(this.current);
          return { id, pass: verdict.pass, ...(verdict.message !== undefined ? { message: verdict.message } : {}), ...(verdict.expected !== undefined ? { expected: verdict.expected } : {}), ...(verdict.actual !== undefined ? { actual: verdict.actual } : {}) };
        });
        return { ok: true, tick: this.tick(), results };
      }
      case 'reload': {
        if (!this.live) return this.need('usage', 'reset first');
        try {
          const adapter = await this.factory(++this.reloadCount);
          const frozenData = this.data !== undefined ? freeze(this.data) : undefined;
          const folded = this.foldLog(adapter, this.log, adapter.init(this.seed, frozenData), 0, this.data, true);
          const stateAt = (i: number) => (i === this.tick() ? this.current : this.statesAt(i));
          let diverged_at: number | null = null;
          let paths: string[] | undefined;
          let paths_truncated: boolean | undefined;
          for (let i = 0; i < folded.hashes.length; i++) {
            if (folded.hashes[i] !== this.hashAt[i]) {
              diverged_at = i;
              const diff = stateDiff(stateAt(i), folded.states[i]);
              paths = diff.paths;
              paths_truncated = diff.truncated || undefined;
              break;
            }
          }
          this.adapter = adapter;
          this.current = folded.state;
          this.hashAt = folded.hashes;
          this.checkpoints = folded.checkpoints;
          return {
            ok: true,
            tick: this.tick(),
            hash: folded.hashes[this.tick()],
            version: adapter.game.version,
            diverged_at,
            ...(paths !== undefined ? { paths } : {}),
            ...(paths_truncated ? { paths_truncated } : {}),
          };
        } catch (error) {
          return this.need('crash', `reload failed: ${error instanceof Error ? error.message : String(error)}`);
        }
      }
      case 'bye': {
        this.live = false;
        return { ok: true, tick: this.tick(), hash: this.hashAt[this.tick()] ?? `sha256:${hash(null)}` };
      }
    }
    return this.need('usage', `unhandled op ${op}`);
  }

  private saveCheckpoint(tick: number, state: unknown): void {
    if (tick % this.checkpointEvery === 0) this.checkpoints.push({ tick, state });
  }

  private statesAt(tick: number): unknown {
    const base = this.checkpoints.filter((cp) => cp.tick <= tick).at(-1)!;
    return this.foldLog(this.adapter, this.log.slice(base.tick, tick), base.state, base.tick, this.data).state;
  }

  private foldLog(
    adapter: SimAdapter,
    log: readonly unknown[][],
    from: unknown,
    fromTick: number,
    data: DogData | undefined,
    checkpoint = false,
  ): Fold & { checkpoints: { tick: number; state: unknown }[] } {
    const states = [from];
    const hashes = [`sha256:${hash(from)}`];
    const checkpoints = checkpoint ? [{ tick: fromTick, state: from }] : [];
    const frozenData = data !== undefined ? freeze(data) : undefined;
    let state = from;
    for (const [at, batch] of log.entries()) {
      const frozen = freeze(batch);
      for (const part of adapter.parts) state = part.run(freeze(state), frozen, frozenData);
      states.push(state);
      hashes.push(`sha256:${hash(state)}`);
      if (checkpoint && (fromTick + at + 1) % this.checkpointEvery === 0) checkpoints.push({ tick: fromTick + at + 1, state });
    }
    return { state, states, hashes, checkpoints };
  }
}

export function serveStream(input: NodeJS.ReadableStream, output: Writable, session: Session): Promise<void> {
  const lines = createInterface({ input, terminal: false });
  let chain: Promise<void> = Promise.resolve();
  return new Promise((resolve) => {
    lines.on('line', (line) => {
      const trimmed = line.trim();
      if (!trimmed) return;
      chain = chain.then(async () => {
        let request: unknown;
        try {
          request = JSON.parse(trimmed);
        } catch {
          output.write(`${JSON.stringify({ ok: false, error: { kind: 'usage', message: 'line is not JSON' } })}\n`);
          return;
        }
        const reply = await session.handle(request);
        output.write(`${JSON.stringify(reply)}\n`);
        if ((request as { op?: string }).op === 'bye') {
          lines.close();
          resolve();
        }
      });
    });
    lines.on('close', () => resolve());
  });
}

export function serveTcp(port: number, factory: AdapterFactory, onReady: (port: number) => void): { close: () => void } {
  const server = createServer((socket) => {
    const session = new Session(factory);
    void serveStream(socket, socket, session);
  });
  server.listen(port, '127.0.0.1', () => onReady((server.address() as { port: number }).port));
  return { close: () => server.close() };
}

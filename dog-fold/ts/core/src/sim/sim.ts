export interface Sim<S, C, D = undefined> {
  readonly stepsPerSecond: number;
  readonly init: [D] extends [undefined] ? S : S | ((data?: D) => S);
  readonly step: (state: S, commands: readonly C[], data?: D) => S;
}

export type Log<C> = readonly (readonly C[])[];

export type Impurity = 'Math.random' | 'Date.now' | 'performance.now' | 'mutated its input';

export class ImpureStep extends Error {
  readonly impurity: Impurity;
  readonly tick: number;

  constructor(impurity: Impurity, tick: number) {
    super(`step at tick ${tick} ${impurity === 'mutated its input' ? impurity : `called ${impurity}`}`);
    this.impurity = impurity;
    this.tick = tick;
  }
}

function initOf<S, C, D>(sim: Sim<S, C, D>, data?: D): S {
  return typeof sim.init === 'function' ? (sim.init as (data?: D) => S)(data) : (sim.init as S);
}

function freeze<T>(value: T): T {
  if (typeof value !== 'object' || value === null || Object.isFrozen(value)) return value;
  Object.freeze(value);
  for (const key of Object.keys(value)) freeze((value as Record<string, unknown>)[key]);
  return value;
}

function guarded<T>(tick: number, run: () => T): T {
  const originals = { random: Math.random, now: Date.now, perf: globalThis.performance?.now };
  const refuse = (impurity: Impurity) => () => {
    throw new ImpureStep(impurity, tick);
  };
  Math.random = refuse('Math.random');
  Date.now = refuse('Date.now');
  if (globalThis.performance) globalThis.performance.now = refuse('performance.now');
  try {
    return run();
  } catch (error) {
    if (error instanceof TypeError && /read.only|frozen|not extensible|Cannot (assign|add|delete|define)/i.test(error.message)) throw new ImpureStep('mutated its input', tick);
    throw error;
  } finally {
    Math.random = originals.random;
    Date.now = originals.now;
    if (globalThis.performance && originals.perf) globalThis.performance.now = originals.perf;
  }
}

export function stepOnce<S, C, D = undefined>(sim: Sim<S, C, D>, state: S, commands: readonly C[], tick: number, data?: D): S {
  return freeze(guarded(tick, () => sim.step(freeze(state), freeze(commands), data !== undefined ? freeze(data) : data)));
}

export function replay<S, C, D = undefined>(sim: Sim<S, C, D>, from: S, log: Log<C>, fromTick: number, toTick: number, data?: D): S {
  let state = from;
  for (let tick = fromTick; tick < toTick; tick++) state = stepOnce(sim, state, log[tick] ?? [], tick, data);
  return state;
}

export function seek<S, C, D = undefined>(sim: Sim<S, C, D>, log: Log<C>, tick: number, data?: D): S {
  if (!Number.isInteger(tick) || tick < 0 || tick > log.length) throw new RangeError(`tick ${tick} is outside the log (0..${log.length})`);
  return replay(sim, freeze(initOf(sim, data)), log, 0, tick, data);
}

function canonical(value: unknown): string {
  if (Array.isArray(value)) return `[${value.map(canonical).join(',')}]`;
  if (typeof value === 'object' && value !== null) {
    const entries = Object.keys(value).sort().map((key) => `${JSON.stringify(key)}:${canonical((value as Record<string, unknown>)[key])}`);
    return `{${entries.join(',')}}`;
  }
  if (typeof value === 'number' && !Number.isFinite(value)) return `!number:${value}`;
  if (value === undefined) return '!undefined';
  return JSON.stringify(value) ?? '!null';
}

export function hashOf(state: unknown): string {
  const text = canonical(state);
  let high = 0x811c9dc5;
  let low = 0x01000193;
  for (let i = 0; i < text.length; i++) {
    const code = text.charCodeAt(i);
    high = Math.imul(high ^ code, 0x01000193) >>> 0;
    low = Math.imul(low ^ code, 0x5bd1e995) >>> 0;
  }
  return high.toString(16).padStart(8, '0') + low.toString(16).padStart(8, '0');
}

export interface Synctest {
  readonly ok: boolean;
  readonly tick: number;
  readonly direct: string;
  readonly halfway: string;
  readonly again: string;
}

export function synctest<S, C, D = undefined>(sim: Sim<S, C, D>, log: Log<C>, tick = log.length, data?: D): Synctest {
  const half = Math.floor(tick / 2);
  const direct = hashOf(seek(sim, log, tick, data));
  const halfwayState = JSON.parse(JSON.stringify(seek(sim, log, half, data))) as S;
  const halfway = hashOf(replay(sim, halfwayState, log, half, tick, data));
  const again = hashOf(seek(sim, log, tick, data));
  return { ok: direct === halfway && direct === again, tick, direct, halfway, again };
}

const DIFF_MAX = 50;

const diffRecord = (value: unknown): value is Record<string, unknown> => typeof value === 'object' && value !== null && !Array.isArray(value);

const diffKey = (path: string, segment: string | number): string =>
  `${path}/${String(segment).replace(/~/g, '~0').replace(/\//g, '~1')}`;

function diffWalk(a: unknown, b: unknown, path: string, out: string[]): void {
  if (out.length >= DIFF_MAX || Object.is(a, b)) return;
  if (Array.isArray(a) && Array.isArray(b)) {
    const shared = Math.min(a.length, b.length);
    for (let i = 0; i < shared; i++) diffWalk(a[i], b[i], diffKey(path, i), out);
    for (let i = shared; i < Math.max(a.length, b.length) && out.length < DIFF_MAX; i++) out.push(diffKey(path, i));
    return;
  }
  if (diffRecord(a) && diffRecord(b)) {
    for (const name of new Set([...Object.keys(a), ...Object.keys(b)])) diffWalk(a[name], b[name], diffKey(path, name), out);
    return;
  }
  out.push(path === '' ? '/' : path);
}

export function diffPaths(a: unknown, b: unknown): string[] {
  const out: string[] = [];
  diffWalk(a, b, '', out);
  return out.sort();
}

export interface ResumeMiss {
  readonly tick: number;
  readonly path: string;
  readonly resumed: string;
  readonly straight: string;
}

export interface SynctestEvery {
  readonly ok: boolean;
  readonly resumes: number;
  readonly first: ResumeMiss | null;
}

export function synctestEvery<S, C, D = undefined>(
  sim: Sim<S, C, D>,
  log: Log<C>,
  options: { stride?: number; roundTrip?: boolean; data?: D } = {},
): SynctestEvery {
  const stride = options.stride ?? (log.length <= 2000 ? 1 : Math.ceil(log.length / 2000));
  const roundTrip = options.roundTrip ?? true;
  if (!Number.isInteger(stride) || stride < 1) throw new RangeError(`stride must be an integer >= 1, got ${stride}`);
  const straight: S[] = [freeze(initOf(sim, options.data))];
  for (let tick = 0; tick < log.length; tick++) straight.push(stepOnce(sim, straight[tick], log[tick] ?? [], tick, options.data));
  let first: ResumeMiss | null = null;
  let resumes = 0;
  for (let start = 0; start < log.length && first === null; start += stride) {
    resumes++;
    const seedState = roundTrip ? (JSON.parse(JSON.stringify(straight[start])) as S) : straight[start];
    if (roundTrip && hashOf(seedState) !== hashOf(straight[start])) {
      first = {
        tick: start,
        path: diffPaths(seedState, straight[start])[0] ?? '/',
        resumed: hashOf(seedState),
        straight: hashOf(straight[start]),
      };
      break;
    }
    let resumed = seedState;
    for (let tick = start + 1; tick <= log.length; tick++) {
      resumed = stepOnce(sim, resumed, log[tick - 1] ?? [], tick - 1, options.data);
      if (hashOf(resumed) !== hashOf(straight[tick])) {
        first = { tick, path: diffPaths(resumed, straight[tick])[0] ?? '/', resumed: hashOf(resumed), straight: hashOf(straight[tick]) };
        break;
      }
    }
  }
  return { ok: first === null, resumes, first };
}

export interface Layer<M, I, O> {
  readonly init: M;
  readonly step: (memory: M, input: I) => M;
  readonly out: (memory: M) => O;
}

export interface Composed<S, M> {
  readonly sim: S;
  readonly layer: M;
}

export function contramap<M, I, J, O>(layer: Layer<M, I, O>, from: (input: J) => I): Layer<M, J, O> {
  return { init: layer.init, step: (memory, input) => layer.step(memory, from(input)), out: layer.out };
}

export function andThen<S, C, M, O>(sim: Sim<S, C>, layer: Layer<M, S, O>): Sim<Composed<S, M>, C> {
  return {
    stepsPerSecond: sim.stepsPerSecond,
    init: { sim: initOf(sim), layer: layer.init },
    step: (state, commands) => {
      const next = sim.step(state.sim, commands);
      return { sim: next, layer: layer.step(state.layer, next) };
    },
  };
}

export function outOf<S, M, O>(layer: Layer<M, S, O>, state: Composed<S, M>): O {
  return layer.out(state.layer);
}

export function foldLayer<M, I, O>(layer: Layer<M, I, O>, inputs: readonly I[]): M {
  return inputs.reduce((memory, input, tick) => guarded(tick, () => layer.step(freeze(memory), freeze(input))), freeze(layer.init));
}

export function windowed<M, I, O>(layer: Layer<M, I, O>, inputs: readonly I[], tick: number, warm: number): O {
  return layer.out(foldLayer(layer, inputs.slice(Math.max(0, tick - warm), tick)));
}

import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { loadData, mergeData, type DogData } from '../../core/src/depot/data.ts';
import {
  advancePhases,
  deleteRow,
  join2,
  setRow,
  tableOf,
  type EcsState,
  type PhaseRow,
  type Table,
} from '../../core/src/ecs/ecs.ts';

const HERE = dirname(fileURLToPath(import.meta.url));
export const DEFAULT_DATA_PATH = join(HERE, 'data.json');

export type PosRow = readonly [number, number, number];
export interface ActorRow {
  readonly stamina: number;
  readonly maxStamina: number;
  readonly bones: number;
}
export interface SolidRow {
  readonly kind: 'wall';
}
export interface CacheRow {
  readonly bones: number;
}
export interface GoalRow {
  readonly kind: 'exit';
}

export interface DogTables {
  readonly pos: Table<PosRow>;
  readonly actor: Table<ActorRow>;
  readonly solid: Table<SolidRow>;
  readonly cache: Table<CacheRow>;
  readonly goal: Table<GoalRow>;
  readonly phase: Table<PhaseRow>;
  readonly [key: string]: Table<unknown>;
}

export interface DogGlobals {
  readonly width: number;
  readonly height: number;
  readonly done: boolean;
  readonly score: number;
  readonly rng: number;
  readonly [key: string]: unknown;
}

export type DogState = EcsState<DogTables, DogGlobals>;

export type DogCommand =
  | { readonly kind: 'move'; readonly dir: 'n' | 's' | 'e' | 'w' }
  | { readonly kind: 'dig' }
  | { readonly kind: 'eat' }
  | { readonly kind: 'rest' }
  | { readonly kind: 'bark' };

const BASE_DATA: DogData = loadData(JSON.parse(readFileSync(DEFAULT_DATA_PATH, 'utf8')) as DogData);

export function defaultData(): DogData {
  return BASE_DATA;
}

function resolvedData(override?: DogData): DogData {
  return override ? mergeData(BASE_DATA, override) : BASE_DATA;
}

function numParam(data: DogData, key: string, fallback: number): number {
  const v = data.params?.[key];
  return typeof v === 'number' && Number.isFinite(v) ? v : fallback;
}

function boolParam(data: DogData, key: string, fallback: boolean): boolean {
  const v = data.params?.[key];
  return typeof v === 'boolean' ? v : fallback;
}

function nextSeed(x: number): number {
  let s = x >>> 0 || 1;
  s ^= s << 13;
  s ^= s >>> 17;
  s ^= s << 5;
  return s >>> 0;
}

function coordRow(row: Record<string, unknown>): PosRow {
  return [Number(row.x ?? 0), Number(row.y ?? 0), Number(row.z ?? 0)];
}

export function initDog(seed: number, override?: DogData): DogState {
  const data = resolvedData(override);
  const width = numParam(data, 'width', 6);
  const height = numParam(data, 'height', 6);
  const initStamina = numParam(data, 'initStamina', 6);
  const maxStamina = numParam(data, 'maxStamina', 10);

  const posEntries: [string, PosRow][] = [];
  const solidEntries: [string, SolidRow][] = [];
  const cacheEntries: [string, CacheRow][] = [];
  const goalEntries: [string, GoalRow][] = [];

  for (const [id, row] of Object.entries(data.tables?.spawn ?? {})) {
    posEntries.push([id, coordRow(row)]);
  }
  for (const [id, row] of Object.entries(data.tables?.solid ?? {})) {
    posEntries.push([id, coordRow(row)]);
    solidEntries.push([id, { kind: 'wall' }]);
  }
  for (const [id, row] of Object.entries(data.tables?.cache ?? {})) {
    posEntries.push([id, coordRow(row)]);
    cacheEntries.push([id, { bones: Number(row.bones ?? 1) }]);
  }
  for (const [id, row] of Object.entries(data.tables?.goal ?? {})) {
    posEntries.push([id, coordRow(row)]);
    goalEntries.push([id, { kind: 'exit' }]);
  }

  return {
    tick: 0,
    seed,
    globals: {
      width,
      height,
      done: false,
      score: 0,
      rng: nextSeed(seed),
    },
    tables: {
      pos: tableOf(posEntries),
      actor: tableOf([['dog', { stamina: initStamina, maxStamina, bones: 0 }]]),
      solid: tableOf(solidEntries),
      cache: tableOf(cacheEntries),
      goal: tableOf(goalEntries),
      phase: tableOf([]),
    },
  };
}

export function isOpen(state: DogState, x: number, y: number): boolean {
  if (x < 0 || y < 0 || x >= state.globals.width || y >= state.globals.height) return false;
  for (const row of join2(state.tables.pos, state.tables.solid)) {
    if (row.a[0] === x && row.a[1] === y) return false;
  }
  return true;
}

const DELTAS: Record<'n' | 's' | 'e' | 'w', readonly [number, number]> = {
  n: [0, -1],
  s: [0, 1],
  e: [1, 0],
  w: [-1, 0],
};

export function stepDog(state: DogState, commands: readonly DogCommand[], override?: DogData): DogState {
  const data = resolvedData(override);
  const moveCost = numParam(data, 'moveCost', 1);
  const restGain = numParam(data, 'restGain', 2);
  const eatGain = numParam(data, 'eatGain', 5);
  const digTicks = numParam(data, 'digTicks', 2);
  const capStamina = boolParam(data, 'capStamina', true);

  let pos = state.tables.pos;
  let actor = state.tables.actor;
  let cache = state.tables.cache;
  let phase = state.tables.phase;
  let rng = state.globals.rng;
  let score = state.globals.score;
  let done = state.globals.done;

  let dogPos = pos.dog ?? ([0, 0, 0] as PosRow);
  let dog = actor.dog ?? { stamina: 0, maxStamina: 10, bones: 0 };

  for (const cmd of commands) {
    rng = nextSeed(rng);
    switch (cmd.kind) {
      case 'move': {
        const d = DELTAS[cmd.dir];
        if (!d) throw new Error(`unknown dir ${String((cmd as { dir?: unknown }).dir)}`);
        const nx = dogPos[0] + d[0];
        const ny = dogPos[1] + d[1];
        if (dog.stamina >= moveCost && isOpen(state, nx, ny)) {
          dogPos = [nx, ny, 0];
          dog = { ...dog, stamina: dog.stamina - moveCost };
          pos = setRow(pos, 'dog', dogPos);
          actor = setRow(actor, 'dog', dog);
          for (const g of join2(pos, state.tables.goal)) {
            if (g.a[0] === nx && g.a[1] === ny) {
              done = true;
              score += 100;
            }
          }
        }
        break;
      }
      case 'rest': {
        const gained = Math.min(dog.maxStamina, dog.stamina + restGain);
        dog = { ...dog, stamina: gained };
        actor = setRow(actor, 'dog', dog);
        break;
      }
      case 'eat': {
        if (dog.bones <= 0) throw new Error('cannot eat with zero bones');
        const nextStamina = capStamina ? Math.min(dog.maxStamina, dog.stamina + eatGain) : dog.stamina + eatGain;
        dog = { ...dog, bones: dog.bones - 1, stamina: nextStamina };
        actor = setRow(actor, 'dog', dog);
        score += 10;
        break;
      }
      case 'dig': {
        if (!('dig_dog' in phase)) {
          phase = setRow(phase, 'dig_dog', {
            kind: 'dig',
            stage: 'channel',
            ticksLeft: digTicks,
            payload: { actorId: 'dog' },
          });
        }
        break;
      }
      case 'bark': {
        score += 1;
        break;
      }
    }
  }

  phase = advancePhases(phase, (_pid, row) => {
    if (row.kind === 'dig' && row.stage === 'channel') {
      const dPos = pos.dog;
      if (dPos) {
        for (const c of join2(pos, cache)) {
          if (c.a[0] === dPos[0] && c.a[1] === dPos[1] && c.b.bones > 0) {
            const left = c.b.bones - 1;
            cache = left > 0 ? setRow(cache, c.id, { bones: left }) : deleteRow(cache, c.id);
            const curDog = actor.dog!;
            actor = setRow(actor, 'dog', { ...curDog, bones: curDog.bones + 1 });
            score += 25;
            break;
          }
        }
      }
      return null;
    }
    return null;
  });

  return {
    tick: state.tick + 1,
    seed: state.seed,
    globals: {
      ...state.globals,
      done,
      score,
      rng,
    },
    tables: {
      pos,
      actor,
      solid: state.tables.solid,
      cache,
      goal: state.tables.goal,
      phase,
    },
  };
}

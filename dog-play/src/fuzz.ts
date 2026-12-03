import { GameClient, type AssertResult, type Batch, type Hello } from './client.js';
import { mulberry32, pick } from './rng.js';

export interface FuzzResult {
  failed: boolean;
  ticks: Batch[];
  hashes: string[];
  assertion?: AssertResult;
  crash?: string;
  stats: {
    runs: number;
    ticksSimulated: number;
    shrinkRatio?: number;
    shrinkTests?: number;
    originalLen?: number;
    minimalityVerified: boolean;
    uniqueCells: number;
  };
}

function sameTicks(a: Batch[], b: Batch[]): boolean {
  return JSON.stringify(a) === JSON.stringify(b);
}

async function testLog(
  g: GameClient,
  seed: number,
  ticks: Batch[],
  assertIds: string[],
  data?: unknown,
  seenCells?: Set<string>,
): Promise<{ fails: boolean; assertion?: AssertResult; crash?: string; hashes: string[] }> {
  const r = await g.replayFromReset(seed, ticks, assertIds, data);
  if (seenCells) {
    for (const c of r.cells ?? r.hashes) seenCells.add(c);
  }
  if (r.crashed) return { fails: true, crash: r.crashed, hashes: [] };
  const bad = (r.assert ?? []).find((a) => !a.pass);
  if (bad) return { fails: true, assertion: bad, hashes: r.hashes };
  return { fails: false, hashes: r.hashes };
}

export async function ddmin<T>(
  items: T[],
  test: (sub: T[]) => Promise<boolean>,
  stats: { tests: number },
): Promise<T[]> {
  let config = items.slice();
  const key = (c: T[]) => JSON.stringify(c);
  const cache = new Map<string, boolean>();
  const check = async (c: T[]): Promise<boolean> => {
    const k = key(c);
    const hit = cache.get(k);
    if (hit !== undefined) return hit;
    stats.tests++;
    const r = await test(c);
    cache.set(k, r);
    return r;
  };
  let n = 2;
  while (config.length >= 2) {
    const size = Math.ceil(config.length / n);
    const subsets: T[][] = [];
    for (let i = 0; i < n; i++) subsets.push(config.slice(i * size, (i + 1) * size));
    let reduced = false;
    for (const s of subsets) {
      if (s.length === config.length) continue;
      if (s.length > 0 && (await check(s))) {
        config = s;
        n = 2;
        reduced = true;
        break;
      }
    }
    if (reduced) continue;
    for (let i = 0; i < subsets.length; i++) {
      const comp = subsets.filter((_, j) => j !== i).flat();
      if (comp.length === config.length) continue;
      if (comp.length > 0 && (await check(comp))) {
        config = comp;
        n = Math.max(2, n - 1);
        reduced = true;
        break;
      }
    }
    if (reduced) continue;
    if (n >= config.length) break;
    n = Math.min(config.length, n * 2);
  }
  if (config.length === 1) return config;
  for (let i = 0; i < config.length; i++) {
    const c = config.filter((_, j) => j !== i);
    if (c.length && (await check(c))) {
      config = c;
      i = -1;
    }
  }
  return config;
}

async function shrink(
  g: GameClient,
  seed: number,
  ticks: Batch[],
  assertIds: string[],
  stats: { tests: number },
  data?: unknown,
): Promise<Batch[]> {
  const tickTest = async (sub: Batch[]) => (await testLog(g, seed, sub, assertIds, data)).fails;
  let minTicks = await ddmin(ticks, tickTest, stats);

  let changed = true;
  while (changed) {
    changed = false;
    for (let i = 0; i < minTicks.length; i++) {
      const cmds = minTicks[i]!;
      if (cmds.length < 2) continue;
      const reducedCmds = await ddmin(
        cmds.slice(),
        async (subCmds) => {
          const cand = minTicks.map((b, j) => (j === i ? (subCmds as Batch) : b));
          return tickTest(cand);
        },
        stats,
      );
      if (!sameTicks([cmds], [reducedCmds])) {
        minTicks = minTicks.map((b, j) => (j === i ? reducedCmds : b));
        changed = true;
      }
    }
  }
  return minTicks;
}

async function verifyMinimality(
  g: GameClient,
  seed: number,
  minTicks: Batch[],
  assertIds: string[],
  data?: unknown,
): Promise<boolean> {
  for (let i = 0; i < minTicks.length; i++) {
    const dropTick = minTicks.filter((_, j) => j !== i);
    if ((await testLog(g, seed, dropTick, assertIds, data)).fails) return false;
    const cmds = minTicks[i]!;
    if (cmds.length >= 2) {
      for (let k = 0; k < cmds.length; k++) {
        const subCmds = cmds.filter((_, j) => j !== k);
        const dropCmd = minTicks.map((b, j) => (j === i ? subCmds : b));
        if ((await testLog(g, seed, dropCmd, assertIds, data)).fails) return false;
      }
    } else if (cmds.length === 1) {
      const clearCmd = minTicks.map((b, j) => (j === i ? [] : b));
      if ((await testLog(g, seed, clearCmd, assertIds, data)).fails) return false;
    }
  }
  return true;
}

type Command = { kind: string };

export async function fuzz(opts: {
  game: string;
  assertIds: string[];
  budget: number;
  seed: number;
  maxLen?: number;
  data?: unknown;
}): Promise<{ result: FuzzResult; game: { id: string; version: string }; hello: Hello }> {
  const g = new GameClient(opts.game);
  const stats = { tests: 0 };
  const seenCells = new Set<string>();
  try {
    const hello = await g.hello();
    const rng = mulberry32(opts.seed);
    const maxLen = opts.maxLen ?? 120;
    let runs = 0;
    let simulated = 0;

    const gen = (): Batch[] => {
      const len = 1 + Math.floor(rng() * maxLen);
      const ticks: Batch[] = [];
      for (let i = 0; i < len; i++) {
        const r = rng();
        if (r < 0.25) ticks.push([]);
        else {
          const n = r < 0.75 ? 1 : 2;
          const batch: Command[] = [];
          for (let j = 0; j < n; j++) batch.push(pick(rng, hello.actions) as Command);
          ticks.push(batch as Batch);
        }
      }
      return ticks;
    };

    for (let i = 0; i < opts.budget; i++) {
      const ticks = gen();
      runs++;
      simulated += ticks.length;
      const t = await testLog(g, opts.seed, ticks, opts.assertIds, opts.data, seenCells);
      if (!t.fails) continue;
      const originalLen = ticks.length;
      const minTicks = await shrink(g, opts.seed, ticks, opts.assertIds, stats, opts.data);
      const re = await testLog(g, opts.seed, minTicks, opts.assertIds, opts.data);
      const minimalityVerified = re.fails && (await verifyMinimality(g, opts.seed, minTicks, opts.assertIds, opts.data));
      return {
        result: {
          failed: true,
          ticks: minTicks,
          hashes: re.hashes,
          assertion: re.assertion,
          crash: re.crash,
          stats: {
            runs,
            ticksSimulated: simulated,
            shrinkRatio: originalLen ? +(minTicks.length / originalLen).toFixed(4) : 1,
            shrinkTests: stats.tests,
            originalLen,
            minimalityVerified,
            uniqueCells: seenCells.size,
          },
        },
        game: hello.game,
        hello,
      };
    }
    return {
      result: {
        failed: false,
        ticks: [],
        hashes: [],
        stats: {
          runs,
          ticksSimulated: simulated,
          minimalityVerified: false,
          uniqueCells: seenCells.size,
        },
      },
      game: hello.game,
      hello,
    };
  } finally {
    await g.close();
  }
}

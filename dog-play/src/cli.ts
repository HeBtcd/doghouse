import { readFileSync, writeFileSync } from 'node:fs';
import { UsageError, type Batch } from './client.js';
import { sweep } from './explore.js';
import { fuzz } from './fuzz.js';
import { fuzzTree, sweepTree } from './tree.js';

function parseArgs(argv: string[]): Record<string, string | boolean> {
  const out: Record<string, string | boolean> = {};
  for (let i = 0; i < argv.length; i++) {
    const k = argv[i]!;
    if (!k.startsWith('--')) throw new UsageError(`unexpected argument ${k}`);
    const name = k.slice(2);
    const next = argv[i + 1];
    if (next === undefined || next.startsWith('--')) out[name] = true;
    else {
      out[name] = next;
      i++;
    }
  }
  return out;
}

function need(a: Record<string, string | boolean>, ...names: string[]): void {
  for (const n of names) {
    if (typeof a[n] !== 'string') throw new UsageError(`missing --${n}`);
  }
}

function readJsonFile(path: string, label: string): unknown {
  let raw: string;
  try {
    raw = readFileSync(path, 'utf8');
  } catch {
    throw new UsageError(`no such ${label} file ${path}`);
  }
  try {
    return JSON.parse(raw);
  } catch (e) {
    throw new UsageError(`${path} is not JSON: ${(e as Error).message}`);
  }
}

function loadLog(path: string): { seed: number; ticks: Batch[]; data?: unknown } {
  const j = readJsonFile(path, 'log') as { protocol?: unknown; seed?: unknown; ticks?: unknown; data?: unknown };
  if (j.protocol !== 'dog.log') throw new UsageError(`${path}: protocol must be "dog.log" (got ${String(j.protocol)})`);
  if (typeof j.seed !== 'number' || !Number.isInteger(j.seed)) throw new UsageError(`${path}: missing integer seed`);
  if (!Array.isArray(j.ticks)) throw new UsageError(`${path}: missing ticks array`);
  return { seed: j.seed, ticks: j.ticks as Batch[], data: j.data };
}

function parseValues(raw: string): (number | string | boolean)[] {
  return raw.split(',').map((s) => {
    const t = s.trim();
    if (t === 'true') return true;
    if (t === 'false') return false;
    const n = Number(t);
    return t !== '' && Number.isFinite(n) ? n : t;
  });
}

const HELP = `dog-play — seeded fuzzing and parameter sweep for dog.game

  dog-play fuzz  --game "<cmd>" --assert <ids> [--budget N] [--seed N] [--data <file>] [--tree-out <file>] [--out <log.json>]
  dog-play sweep --game "<cmd>" --log <file> --param <name> --values <v1,v2,...> [--assert <ids>] [--data <file>] [--tree-out <file>] [--out <json>]
exit codes: 0 complete, 2 internal error, 3 usage error
`;

function emitJson(outPath: string | boolean | undefined, payload: unknown): void {
  const s = `${JSON.stringify(payload, null, 2)}\n`;
  if (typeof outPath === 'string') writeFileSync(outPath, s);
  else process.stdout.write(s);
}

async function main(): Promise<number> {
  const sub = process.argv[2];
  if (!sub || sub === 'help' || process.argv.includes('--help')) {
    process.stdout.write(HELP);
    return 0;
  }
  const a = parseArgs(process.argv.slice(3));
  const data = typeof a.data === 'string' ? readJsonFile(a.data, 'data') : undefined;
  const seed = a.seed !== undefined ? Number(a.seed) : 0;

  switch (sub) {
    case 'fuzz': {
      need(a, 'game', 'assert');
      const { result, game } = await fuzz({
        game: String(a.game),
        assertIds: String(a.assert).split(',').filter(Boolean),
        budget: Number(a.budget ?? 200),
        seed,
        data,
      });
      const out = {
        protocol: 'dog.log',
        game,
        seed,
        ...(data !== undefined ? { data } : {}),
        ticks: result.ticks,
        hashes: result.hashes,
        meta: {
          report: 'dog-play.fuzz',
          ...result.stats,
          failed: result.failed,
          ...(result.assertion ? { assertion: result.assertion } : {}),
          ...(result.crash ? { crash: result.crash } : {}),
        },
      };
      emitJson(a.out, out);
      if (typeof a['tree-out'] === 'string') {
        writeFileSync(a['tree-out'], `${JSON.stringify(fuzzTree(result), null, 2)}\n`);
      }
      return 0;
    }
    case 'sweep': {
      need(a, 'game', 'log', 'param', 'values');
      const log = loadLog(String(a.log));
      const assertIds = typeof a.assert === 'string' ? a.assert.split(',').filter(Boolean) : undefined;
      const { result, game } = await sweep({
        game: String(a.game),
        seed: log.seed,
        ticks: log.ticks,
        param: String(a.param),
        values: parseValues(String(a.values)),
        assertIds,
        data: data ?? log.data,
      });
      emitJson(a.out, { game, seed: log.seed, ...result });
      if (typeof a['tree-out'] === 'string') {
        writeFileSync(a['tree-out'], `${JSON.stringify(sweepTree(result), null, 2)}\n`);
      }
      return 0;
    }
    default:
      throw new UsageError(`unknown subcommand ${sub}`);
  }
}

main()
  .then((code) => process.exit(code))
  .catch((e) => {
    if (e instanceof UsageError) {
      process.stderr.write(`error: ${e.message}\n${HELP}`);
      process.exit(3);
    }
    process.stderr.write(`${e instanceof Error ? (e.stack ?? e.message) : String(e)}\n`);
    process.exit(2);
  });

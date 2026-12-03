import { createWriteStream, existsSync, mkdirSync, statSync, writeFileSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { dirname, isAbsolute, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { register } from 'tsx/esm/api';
import { loadData } from '../core/src/depot/data.ts';
import { behaviorReport } from './behavior.ts';
import { bisect as bisectRevisions } from './bisect.ts';
import { ClientUsageError, loadLog } from './client.ts';
import { diffRuns } from './compare.ts';
import { Session, serveTcp, type AdapterFactory, type SimAdapter } from './host.ts';
import { formatWalkTree, walkRuns } from './walk.ts';

interface ScopedTsx {
  import: (specifier: string, parentURL: string) => Promise<unknown>;
}
const scoped = new Map<number, ScopedTsx>();
function scopeFor(reload: number): ScopedTsx {
  let scope = scoped.get(reload);
  if (!scope) {
    scope = register({ namespace: `dog-fold-${reload}` }) as unknown as ScopedTsx;
    scoped.set(reload, scope);
  }
  return scope;
}

const HELP = `usage:
  dog-fold serve <game> [--tcp <port>]
  dog-fold serve --module <path> [--tcp <port>]
  dog-fold watch <game> --log <file> [--data <file>]
  dog-fold watch --module <path> --log <file> [--data <file>]
  dog-fold diff --a "<cmd>" --b "<cmd>" --log <file> [--data-a <file>] [--data-b <file>] [--out <json>]
  dog-fold walk --a "<cmd>" --b "<cmd>" --log <file> [--data-a <file>] [--data-b <file>] [--out <tree.json>]
  dog-fold behavior --a "<cmd>" --b "<cmd>" --logs <files,comma|dir> --out <report.json> [--data-a <file>] [--data-b <file>] [--allow-divergence]
  dog-fold bisect --repo <path> --good <rev> --bad <rev> --game "<cmd with {dir}>" --log <file> [--assert <id> | --hash-at <tick> --expect <hash>]
games: dogrun`;

const HERE = dirname(fileURLToPath(import.meta.url));
export const ROOT = resolve(HERE, '..');

function usage(message?: string): number {
  if (message) process.stderr.write(`dog-fold: ${message}\n`);
  process.stderr.write(`${HELP}\n`);
  return 3;
}

function modulePath(name: string): string {
  if (isAbsolute(name) || name.startsWith('.')) return resolve(name);
  return resolve(ROOT, 'games', name, 'adapter.ts');
}

export function factoryFor(name: string): AdapterFactory {
  const target = modulePath(name);
  return async (reload: number): Promise<SimAdapter> => {
    const url = pathToFileURL(target).href;
    let module: { adapter?: () => SimAdapter };
    try {
      module = (await scopeFor(reload).import(url, fileURLToPath(import.meta.url))) as { adapter?: () => SimAdapter };
    } catch (error) {
      if (reload === 0) throw error;
      throw new Error(`cannot hot reload ${target}: ${error instanceof Error ? error.message : String(error)}`);
    }
    if (typeof module.adapter !== 'function') throw new Error(`${target} does not export adapter()`);
    const adapter = module.adapter();
    if (!adapter || typeof adapter.init !== 'function' || !Array.isArray(adapter.parts)) throw new Error(`${target} adapter is malformed`);
    return adapter;
  };
}

function sourcesOf(name: string, adapter: SimAdapter, extraData?: string): readonly string[] {
  const base = isAbsolute(name) || name.startsWith('.')
    ? [...adapter.sources()]
    : [...['adapter.ts', 'rules.ts', 'data.json'].map((file) => resolve(ROOT, 'games', name, file)).filter(existsSync), ...adapter.sources()];
  if (extraData && existsSync(extraData)) base.push(resolve(extraData));
  return [...new Set(base)];
}

function statSafe(path: string): number | null {
  try {
    return statSync(path).mtimeMs;
  } catch {
    return null;
  }
}

function writeJson(path: string, value: unknown): void {
  mkdirSync(dirname(resolve(path)), { recursive: true });
  writeFileSync(path, `${JSON.stringify(value, null, 2)}\n`);
}

function pump(
  enqueue: (task: () => Promise<void>) => void,
  session: Session,
  say: (line: Record<string, unknown>) => void,
  onBye?: () => void,
): Promise<never> {
  const lines = createInterface({ input: process.stdin, terminal: false });
  lines.on('line', (line) => {
    const trimmed = line.trim();
    if (!trimmed) return;
    enqueue(async () => {
      let request: unknown;
      try {
        request = JSON.parse(trimmed);
      } catch {
        say({ ok: false, error: { kind: 'usage', message: 'line is not JSON' } });
        return;
      }
      const reply = await session.handle(request);
      say(reply);
      if ((request as { op?: string }).op === 'bye') {
        onBye?.();
        process.exit(0);
      }
    });
  });
  return new Promise(() => lines.on('close', () => process.exit(0)));
}

export async function main(argv: string[]): Promise<number> {
  const [command, ...rest] = argv;
  if (!command || command === '--help' || command === 'help') {
    process.stdout.write(`${HELP}\n`);
    return command ? 0 : 3;
  }
  const flags: Record<string, string> = {};
  const bools = new Set<string>();
  const positional: string[] = [];
  for (let i = 0; i < rest.length; i++) {
    const arg = rest[i]!;
    if (arg.startsWith('--')) {
      const name = arg.slice(2);
      if (name === 'allow-divergence') {
        bools.add(name);
        continue;
      }
      const value = rest[i + 1];
      if (value === undefined || value.startsWith('--')) return usage(`${arg} needs a value`);
      flags[name] = value;
      i++;
    } else positional.push(arg);
  }

  if (command === 'behavior') {
    if (!flags.a || !flags.b || !flags.logs || !flags.out) return usage('behavior needs --a, --b, --logs, and --out');
    try {
      const dataA = flags['data-a'] !== undefined ? loadData(flags['data-a']) : undefined;
      const dataB = flags['data-b'] !== undefined ? loadData(flags['data-b']) : undefined;
      const report = await behaviorReport({ a: flags.a, b: flags.b, logs: flags.logs, dataA, dataB });
      for (const result of report.logs) {
        process.stderr.write(`${result.identical ? 'identical' : 'DIVERGED'} ${result.log}${result.first_divergent_tick !== null ? ` @tick ${result.first_divergent_tick}` : ''}\n`);
      }
      writeJson(flags.out, report);
      return report.summary.diverged > 0 && !bools.has('allow-divergence') ? 1 : 0;
    } catch (error) {
      if (error instanceof ClientUsageError) return usage(error.message);
      process.stderr.write(`dog-fold: ${error instanceof Error ? error.message : String(error)}\n`);
      return 2;
    }
  }

  if (command === 'bisect') {
    if (!flags.repo || !flags.good || !flags.bad || !flags.game || !flags.log) return usage('bisect needs --repo, --good, --bad, --game, and --log');
    try {
      const hashAt = flags['hash-at'] !== undefined ? Number(flags['hash-at']) : undefined;
      const result = await bisectRevisions({
        repo: flags.repo,
        good: flags.good,
        bad: flags.bad,
        gameTemplate: flags.game,
        log: loadLog(flags.log),
        assertId: flags.assert,
        hashAt,
        expectHash: flags.expect,
      });
      process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
      return 0;
    } catch (error) {
      if (error instanceof ClientUsageError) return usage(error.message);
      process.stderr.write(`dog-fold: ${error instanceof Error ? error.message : String(error)}\n`);
      return 2;
    }
  }

  if (command === 'diff' || command === 'walk') {
    if (!flags.a || !flags.b || !flags.log) return usage(`${command} needs --a, --b, and --log`);
    try {
      const log = loadLog(flags.log);
      const dataA = flags['data-a'] !== undefined ? loadData(flags['data-a']) : undefined;
      const dataB = flags['data-b'] !== undefined ? loadData(flags['data-b']) : undefined;
      if (command === 'diff') {
        const result = await diffRuns({ a: flags.a, b: flags.b, log, dataA, dataB });
        if (flags.out) writeJson(flags.out, result);
        else process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
        return 0;
      }
      const tree = await walkRuns({ a: flags.a, b: flags.b, log, logName: flags.log, dataA, dataB });
      if (flags.out) writeJson(flags.out, tree);
      else process.stdout.write(formatWalkTree(tree));
      return 0;
    } catch (error) {
      if (error instanceof ClientUsageError) return usage(error.message);
      process.stderr.write(`dog-fold: ${error instanceof Error ? error.message : String(error)}\n`);
      return 2;
    }
  }

  const game = flags.module ?? positional[0];
  if ((command !== 'serve' && command !== 'watch') || !game) return usage();
  const factory = factoryFor(game);
  let adapter: SimAdapter;
  try {
    adapter = await factory(0);
  } catch (error) {
    process.stderr.write(`dog-fold: cannot load ${game}: ${error instanceof Error ? error.message : String(error)}\n`);
    return 2;
  }

  const makeQueue = () => {
    let chain: Promise<void> = Promise.resolve();
    return (task: () => Promise<void>) => {
      chain = chain.then(task);
    };
  };

  if (command === 'serve') {
    if (flags.tcp !== undefined) {
      const port = Number(flags.tcp);
      if (!Number.isInteger(port) || port < 0 || port > 65535) return usage('--tcp needs a port');
      serveTcp(port, factory, (bound) => process.stderr.write(`dog-fold serving ${adapter.game.id} on tcp://127.0.0.1:${bound}\n`));
      return new Promise(() => {});
    }
    const session = new Session(factory);
    return pump(makeQueue(), session, (line) => process.stdout.write(`${JSON.stringify(line)}\n`));
  }

  const logPath = flags.log;
  if (!logPath) return usage('watch needs --log <file>');
  const session = new Session(factory);
  const enqueue = makeQueue();
  const sink = createWriteStream(logPath, { flags: 'a' });
  const say = (line: Record<string, unknown>) => {
    const text = `${JSON.stringify(line)}\n`;
    process.stdout.write(text);
    sink.write(text);
  };
  const stamps = new Map<string, number>();
  const changed = () => {
    let dirty = false;
    for (const file of sourcesOf(game, session.adapter ?? adapter, flags.data)) {
      const at = statSafe(file);
      if (at === null) continue;
      if (!stamps.has(file)) stamps.set(file, at);
      else if (stamps.get(file) !== at) {
        stamps.set(file, at);
        dirty = true;
      }
    }
    return dirty;
  };
  changed();
  const interval = setInterval(() => {
    if (!changed()) return;
    enqueue(async () => {
      say(await session.handle({ op: 'reload' }));
    });
  }, 200);
  say(await session.handle({ op: 'hello' }));
  return pump(enqueue, session, say, () => {
    clearInterval(interval);
    sink.end();
  });
}

#!/usr/bin/env node
import { diffTraces } from './diff.ts';
import { readTrace, writeJson } from './io.ts';
import { loadData, loadLog, measureCommand, measureFloor, recordDogGame, UsageError } from './measure.ts';
import { walkTraces } from './walk.ts';

const USAGE = `usage:
  fisher measure --cmd "<cmd>" [--repeat N] [--warmup N] [--clock wall|inner] [--parts auto|json|none] --out <trace.json>
  fisher record  --game "<cmd>" --log <file> [--data <file>] [--repeat N] [--warmup N] --out <trace.json>
  fisher floor   (--cmd "<cmd>" | --game "<cmd>" --log <file>) [--repeat N] [--warmup N] [--floor-ns N]
  fisher diff    --a <trace.json> --b <trace.json> [--floor-ns N] [--top K] --out <diff.json>
  fisher walk    --a <trace.json> --b <trace.json> [--floor-ns N] [--ticks] --out <tree.json>
exit codes: 0 measurement complete, 2 internal error, 3 usage error`;

type Flags = Record<string, string | boolean>;

function parse(argv: string[]): { command: string; flags: Flags } {
  const [command, ...rest] = argv;
  const known = ['measure', 'record', 'floor', 'diff', 'walk'];
  if (!command || !known.includes(command)) throw new UsageError(`unknown command ${command ?? ''}`);
  const flags: Flags = {};
  const boolFlags = new Set(['ticks']);
  for (let i = 0; i < rest.length; i++) {
    const key = rest[i]!;
    if (!key.startsWith('--')) throw new UsageError(`unexpected argument ${key}`);
    const name = key.slice(2);
    if (name in flags) throw new UsageError(`--${name} given twice`);
    if (boolFlags.has(name)) {
      flags[name] = true;
      continue;
    }
    const value = rest[++i];
    if (value === undefined) throw new UsageError(`${key} needs a value`);
    flags[name] = value;
  }
  return { command, flags };
}

function need(flags: Flags, ...names: string[]): void {
  for (const n of names) {
    if (typeof flags[n] !== 'string') throw new UsageError(`missing --${n}`);
  }
}

function str(flags: Flags, name: string): string | undefined {
  const v = flags[name];
  return typeof v === 'string' ? v : undefined;
}

function int(flags: Flags, name: string, dflt: number): number {
  const raw = str(flags, name);
  if (raw === undefined) return dflt;
  const v = Number(raw);
  if (!Number.isInteger(v) || v < 0) throw new UsageError(`--${name} must be a non-negative integer`);
  return v;
}

async function main(): Promise<number> {
  const { command, flags } = parse(process.argv.slice(2));
  switch (command) {
    case 'measure': {
      need(flags, 'cmd', 'out');
      const clock = (str(flags, 'clock') ?? 'wall') as 'wall' | 'inner';
      if (clock !== 'wall' && clock !== 'inner') throw new UsageError(`--clock must be wall or inner`);
      const partsMode = (str(flags, 'parts') ?? 'auto') as 'auto' | 'json' | 'none';
      if (partsMode !== 'auto' && partsMode !== 'json' && partsMode !== 'none') {
        throw new UsageError(`--parts must be auto, json, or none`);
      }
      const trace = await measureCommand({
        command: str(flags, 'cmd')!,
        repeat: int(flags, 'repeat', 5),
        warmup: int(flags, 'warmup', 1),
        clock,
        partsMode,
      });
      writeJson(str(flags, 'out')!, trace);
      return 0;
    }
    case 'record': {
      need(flags, 'game', 'log', 'out');
      const log = loadLog(str(flags, 'log')!);
      const dataPath = str(flags, 'data');
      const trace = await recordDogGame({
        command: str(flags, 'game')!,
        log,
        logName: str(flags, 'log')!,
        repeat: int(flags, 'repeat', 3),
        warmup: int(flags, 'warmup', 0),
        data: dataPath ? loadData(dataPath) : undefined,
      });
      writeJson(str(flags, 'out')!, trace);
      return 0;
    }
    case 'floor': {
      const cmd = str(flags, 'cmd');
      const game = str(flags, 'game');
      if (!cmd && !game) throw new UsageError('floor requires --cmd or --game --log');
      if (cmd && game) throw new UsageError('floor takes either --cmd or --game, not both');
      if (game) {
        need(flags, 'log');
        const log = loadLog(str(flags, 'log')!);
        const dataPath = str(flags, 'data');
        const res = await measureFloor({
          mode: 'dog.game',
          command: game,
          log,
          logName: str(flags, 'log')!,
          data: dataPath ? loadData(dataPath) : undefined,
          repeat: int(flags, 'repeat', 4),
          warmup: int(flags, 'warmup', 0),
          floorNs: int(flags, 'floor-ns', 0),
        });
        process.stdout.write(`${JSON.stringify(res, null, 2)}\n`);
        return 0;
      }
      const res = await measureFloor({
        mode: 'command',
        command: cmd!,
        repeat: int(flags, 'repeat', 6),
        warmup: int(flags, 'warmup', 1),
        floorNs: int(flags, 'floor-ns', 0),
      });
      process.stdout.write(`${JSON.stringify(res, null, 2)}\n`);
      return 0;
    }
    case 'diff': {
      need(flags, 'a', 'b', 'out');
      const a = readTrace(str(flags, 'a')!);
      const b = readTrace(str(flags, 'b')!);
      const report = diffTraces(a, b, int(flags, 'floor-ns', 0), int(flags, 'top', 20));
      writeJson(str(flags, 'out')!, report);
      return 0;
    }
    case 'walk': {
      need(flags, 'a', 'b', 'out');
      const a = readTrace(str(flags, 'a')!);
      const b = readTrace(str(flags, 'b')!);
      const tree = walkTraces(a, b, {
        floorNs: int(flags, 'floor-ns', 0),
        includeTicks: flags.ticks === true,
      });
      writeJson(str(flags, 'out')!, tree);
      return 0;
    }
    default:
      throw new UsageError(`unknown command ${command}`);
  }
}

main()
  .then((code) => {
    process.exitCode = code;
  })
  .catch((e) => {
    if (e instanceof UsageError) {
      process.stderr.write(`error: ${e.message}\n${USAGE}\n`);
      process.exitCode = 3;
    } else {
      process.stderr.write(`error: ${e instanceof Error ? (e.stack ?? e.message) : String(e)}\n`);
      process.exitCode = 2;
    }
  });

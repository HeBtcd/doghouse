import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { createInterface } from 'node:readline';

const args = process.argv.slice(2);
const option = (name) => {
  const index = args.indexOf(name);
  return index >= 0 ? args[index + 1] : undefined;
};
const dir = option('--dir') ?? process.cwd();
let speed = Number(option('--speed') ?? 0);
if (!Number.isInteger(speed) || speed <= 0) {
  try {
    speed = Number(JSON.parse(readFileSync(join(dir, 'rules.json'), 'utf8')).speed);
  } catch {
    speed = 1;
  }
}
if (!Number.isInteger(speed) || speed <= 0) speed = 1;

function canon(value) {
  if (value === null || typeof value !== 'object') return JSON.stringify(value);
  if (Array.isArray(value)) return `[${value.map(canon).join(',')}]`;
  return `{${Object.keys(value).sort().map((key) => `${JSON.stringify(key)}:${canon(value[key])}`).join(',')}}`;
}

function hashOf(state) {
  return `sha256:${createHash('sha256').update(canon(state)).digest('hex')}`;
}

let seed = 0;
let tick = 0;
let state = null;
let log = [];

function init(value) {
  return { tick: 0, seed: value, moved: false, player: { x: 0, y: 0 } };
}

function apply(commands) {
  for (const cmd of commands) {
    if (cmd.kind === 'move') {
      state.player.x += Number(cmd.dx ?? 0) * speed;
      state.player.y += Number(cmd.dy ?? 0) * speed;
      state.moved = true;
    } else if (cmd.kind !== 'noop') {
      throw new Error(`unknown command ${String(cmd.kind)}`);
    }
  }
  tick += 1;
  state.tick = tick;
  log.push(commands);
}

function reply(value) {
  process.stdout.write(`${JSON.stringify(value)}\n`);
}

const rl = createInterface({ input: process.stdin, terminal: false });
rl.on('line', (line) => {
  const trimmed = line.trim();
  if (!trimmed) return;
  let req;
  try {
    req = JSON.parse(trimmed);
  } catch (error) {
    reply({ ok: false, error: { kind: 'usage', message: `bad json ${error.message}` } });
    return;
  }
  try {
    switch (req.op) {
      case 'hello':
        reply({
          ok: true,
          protocol: 'dog.game',
          game: { id: 'bisect-fixture', version: `speed${speed}` },
          caps: ['state', 'seek', 'assert'],
          steps_per_second: 60,
          actions: [{ kind: 'move', dx: 1, dy: 0 }, { kind: 'noop' }],
          assertions: ['x_at_most_ticks'],
        });
        break;
      case 'reset':
        seed = req.seed;
        tick = 0;
        log = [];
        state = init(seed);
        reply({ ok: true, tick, hash: hashOf(state) });
        break;
      case 'step':
        apply(req.commands ?? []);
        reply({ ok: true, tick, hash: hashOf(state) });
        break;
      case 'run': {
        const hashes = [];
        for (const commands of req.ticks ?? []) {
          apply(commands);
          hashes.push(hashOf(state));
        }
        reply({ ok: true, tick, hashes });
        break;
      }
      case 'seek': {
        const target = req.tick;
        if (!Number.isInteger(target) || target < 0 || target > tick) {
          reply({ ok: false, error: { kind: 'usage', message: `cannot seek to ${String(target)}`, tick } });
          break;
        }
        const kept = log.slice(0, target);
        seed = state.seed;
        tick = 0;
        log = [];
        state = init(seed);
        for (const commands of kept) apply(commands);
        reply({ ok: true, tick, hash: hashOf(state) });
        break;
      }
      case 'state':
        reply({ ok: true, tick, state });
        break;
      case 'assert':
        reply({
          ok: true,
          tick,
          results: req.ids.map((id) => ({
            id,
            pass: id === 'x_at_most_ticks' ? state.player.x <= tick : false,
          })),
        });
        break;
      case 'bye':
        reply({ ok: true, tick });
        rl.close();
        process.exit(0);
        break;
      default:
        reply({ ok: false, error: { kind: 'unsupported', message: `unknown op ${String(req.op)}` } });
    }
  } catch (error) {
    reply({ ok: false, error: { kind: 'crash', message: error instanceof Error ? error.message : String(error), tick } });
  }
});

import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { join2 } from '../../core/src/ecs/ecs.ts';
import type { SimAdapter } from '../../serve/host.ts';
import {
  DEFAULT_DATA_PATH,
  initDog,
  isOpen,
  stepDog,
  type DogCommand,
  type DogState,
} from './rules.ts';

const HERE = dirname(fileURLToPath(import.meta.url));

export function adapter(): SimAdapter {
  const dog = (state: unknown) => state as DogState;
  return {
    game: { id: 'dogrun', version: '1' },
    stepsPerSecond: 1,
    actions: [
      { kind: 'move', dir: 'n' },
      { kind: 'move', dir: 's' },
      { kind: 'move', dir: 'e' },
      { kind: 'move', dir: 'w' },
      { kind: 'dig' },
      { kind: 'eat' },
      { kind: 'rest' },
      { kind: 'bark' },
    ],
    goals: ['goal.reached_exit'],
    tables: ['pos', 'actor', 'solid', 'cache', 'goal', 'phase'],
    init: (seed, data) => initDog(seed, data),
    parts: [
      {
        name: 'dogrun',
        run: (state, commands, data) => stepDog(dog(state), commands as readonly DogCommand[], data),
      },
    ],
    cell: (state) => {
      const s = dog(state);
      const p = s.tables.pos.dog ?? [0, 0, 0];
      const a = s.tables.actor.dog ?? { stamina: 0, maxStamina: 0, bones: 0 };
      return `${p[0]},${p[1]}|${a.stamina}|${a.bones}|${s.globals.done ? 'done' : 'run'}`;
    },
    assertions: [
      {
        id: 'state.valid',
        check: (state) => {
          const s = dog(state);
          const p = s.tables.pos.dog;
          const a = s.tables.actor.dog;
          if (!p || !isOpen(s, p[0], p[1])) {
            return { pass: false, message: 'dog is off the map or inside a wall', expected: 'open cell', actual: p };
          }
          if (!a || a.stamina < 0) {
            return { pass: false, message: 'stamina is negative', expected: 'stamina >= 0', actual: a?.stamina };
          }
          if (a.bones < 0) {
            return { pass: false, message: 'bones are negative', expected: 'bones >= 0', actual: a?.bones };
          }
          return { pass: true };
        },
      },
      {
        id: 'rules.stamina_capped',
        check: (state) => {
          const a = dog(state).tables.actor.dog;
          if (!a) return { pass: false, message: 'missing dog actor' };
          return a.stamina <= a.maxStamina
            ? { pass: true }
            : { pass: false, message: `stamina ${a.stamina} exceeds cap ${a.maxStamina}`, expected: a.maxStamina, actual: a.stamina };
        },
      },
      {
        id: 'goal.reached_exit',
        check: (state) => {
          const s = dog(state);
          const exitPos = join2(s.tables.pos, s.tables.goal)[0]?.a;
          return s.globals.done
            ? { pass: true }
            : { pass: false, message: 'dog did not reach exit', expected: exitPos, actual: s.tables.pos.dog };
        },
      },
      {
        id: 'dog.has_bone',
        check: (state) => {
          const a = dog(state).tables.actor.dog;
          return (a?.bones ?? 0) > 0
            ? { pass: true }
            : { pass: false, message: 'dog holds no bone', expected: '>0', actual: a?.bones ?? 0 };
        },
      },
    ],
    sources: () => [DEFAULT_DATA_PATH, join(HERE, 'rules.ts'), fileURLToPath(import.meta.url)],
  };
}

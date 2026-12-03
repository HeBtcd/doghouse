import { Session, type SimAdapter } from '../dog-fold/ts/serve/host.ts';

type DemoState = { tick: number; x: number; hp: number };

function batch(t: number): number[] {
  return t % 3 === 0 ? [] : [t, (t % 7) - 3];
}

const adapter: SimAdapter = {
  game: { id: 'oracle-demo', version: '1' },
  stepsPerSecond: 60,
  actions: [],
  goals: [],
  init: () => ({ tick: 0, x: 0, hp: 100 }),
  parts: [{
    name: 'demo',
    run: (state, commands) => {
      const s = state as DemoState;
      const dx = (commands as number[]).reduce((a, x) => a + x, 0);
      return { tick: s.tick + 1, x: s.x + dx, hp: s.tick % 5 === 0 ? s.hp - 1 : s.hp };
    },
  }],
  cell: () => '',
  assertions: [],
  sources: () => [],
};

const session = new Session(async () => adapter);
const ticks = Array.from({ length: 200 }, (_, t) => batch(t));
await session.handle({ op: 'hello' });
await session.handle({ op: 'reset', seed: 0, checkpoint_every: 64 });
await session.handle({ op: 'run', ticks });
const snap = (await session.handle({ op: 'snapshot' }) as { snapshot: unknown }).snapshot;
const direct = (await session.handle({ op: 'state' }) as { state: DemoState }).state;
await session.handle({ op: 'seek', tick: 137 });
const seek137 = (await session.handle({ op: 'state' }) as { state: DemoState }).state;
await session.handle({ op: 'restore', snapshot: snap });
await session.handle({ op: 'seek', tick: 70 });
const seek70 = (await session.handle({ op: 'state' }) as { state: DemoState }).state;
console.log(JSON.stringify({ synctestTrace: { direct200: direct, seek137, seek70 } }));

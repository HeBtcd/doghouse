import { describe, expect, it } from 'vitest';
import { hashOf, replay, seek, synctest, type Log } from '../sim/sim';
import { STILL, type Intent } from './body';
import { LEVEL } from './level';
import { raidSim, type Raid } from './raid';

const hold = (ticks: number, intent: Partial<Intent>): Log<Intent> => Array.from({ length: ticks }, () => [{ ...STILL, ...intent }]);

describe('the level', () => {
  const sim = raidSim(LEVEL);
  const leg = (from: Raid, wait: number, walk: Log<Intent>, until: (raid: Raid) => boolean) => {
    const log = [...hold(wait, {}), ...walk];
    let state = from;
    for (let i = 0; i < log.length; i++) {
      state = replay(sim, state, log, i, i + 1);
      if (state.phase === 'caught') return null;
      if (until(state)) return { state, log: log.slice(0, i + 1) };
    }
    return null;
  };
  const firstSafe = (from: Raid, walk: Log<Intent>, until: (raid: Raid) => boolean) => {
    for (let wait = 0; wait < 360; wait += 5) {
      const found = leg(from, wait, walk, until);
      if (found) return found;
    }
    return null;
  };

  it('can be beaten: some timing gets past the light, to the loot and back', () => {
    const there = firstSafe(sim.init, hold(1200, { forward: 1 }), (raid) => raid.carrying);
    expect(there).not.toBeNull();
    const back = firstSafe(there!.state, hold(1200, { forward: -1 }), (raid) => raid.phase === 'extracted');
    expect(back).not.toBeNull();
    const log = [...there!.log, ...back!.log];
    expect(seek(sim, log, log.length).phase).toBe('extracted');
  });

  it('cannot be beaten by walking straight there without waiting', () => {
    const walk = hold(1400, { forward: 1 });
    const states = Array.from({ length: walk.length }, (_, tick) => tick + 1).filter((tick) => tick % 20 === 0).map((tick) => seek(sim, walk, tick).phase);
    expect(states).toContain('caught');
  });

  it('passes synctest over a long mixed raid', () => {
    const log: Log<Intent> = Array.from({ length: 1800 }, (_, tick) => [{ forward: Math.sin(tick / 40), right: Math.cos(tick / 90) / 2, turn: (tick % 120) / 400, tilt: 0, jump: tick % 131 === 0 }]);
    const result = synctest(sim, log);
    expect(result.ok).toBe(true);
    expect(hashOf(seek(sim, log, 1800))).toBe(result.direct);
  });
});

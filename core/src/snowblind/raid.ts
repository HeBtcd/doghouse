import type { Sim } from '../sim/sim';
import { BODY_HALF, merged, runnerSim, STEPS_PER_SECOND, type Block, type Intent, type Run, type Vec3 } from './body';

export interface Searchlight {
  readonly name: string;
  readonly lamp: Vec3;
  readonly reach: number;
  readonly aimDegrees: number;
  readonly sweepDegrees: number;
  readonly periodTicks: number;
  readonly coneDegrees: number;
}

export interface Zone {
  readonly center: readonly [number, number];
  readonly half: readonly [number, number];
}

export interface Level {
  readonly blocks: readonly Block[];
  readonly start: Vec3;
  readonly camp: Zone;
  readonly loot: Vec3;
  readonly lights: readonly Searchlight[];
}

export type Phase = 'out' | 'caught' | 'extracted';

export interface Raid {
  readonly tick: number;
  readonly run: Run;
  readonly carrying: boolean;
  readonly phase: Phase;
}

export const PICKUP_REACH = 150;
export const GRACE_TICKS = STEPS_PER_SECOND;

export function spotOf(light: Searchlight, tick: number): Vec3 {
  const angle = ((light.aimDegrees + light.sweepDegrees * Math.sin((2 * Math.PI * tick) / light.periodTicks)) * Math.PI) / 180;
  return [light.lamp[0] + light.reach * Math.cos(angle), light.lamp[1] + light.reach * Math.sin(angle), 0];
}

export function crosses(from: Vec3, to: Vec3, block: Block): boolean {
  let enter = 0;
  let leave = 1;
  for (const axis of [0, 1, 2] as const) {
    const low = block.center[axis] - block.half[axis];
    const high = block.center[axis] + block.half[axis];
    const delta = to[axis] - from[axis];
    if (delta === 0) {
      if (from[axis] <= low || from[axis] >= high) return false;
      continue;
    }
    const [near, far] = [(low - from[axis]) / delta, (high - from[axis]) / delta].sort((a, b) => a - b);
    enter = Math.max(enter, near);
    leave = Math.min(leave, far);
    if (enter >= leave) return false;
  }
  return true;
}

const toward = (from: Vec3, to: Vec3): Vec3 => {
  const delta: Vec3 = [to[0] - from[0], to[1] - from[1], to[2] - from[2]];
  const length = Math.hypot(...delta);
  return [delta[0] / length, delta[1] / length, delta[2] / length];
};

export function lit(light: Searchlight, tick: number, at: Vec3): boolean {
  const axis = toward(light.lamp, spotOf(light, tick));
  const ray = toward(light.lamp, at);
  return axis[0] * ray[0] + axis[1] * ray[1] + axis[2] * ray[2] >= Math.cos((light.coneDegrees * Math.PI) / 180);
}

export function seenBy(level: Level, light: Searchlight, tick: number, at: Vec3): boolean {
  return lit(light, tick, at) && !level.blocks.some((block) => crosses(light.lamp, at, block));
}

const inside = (zone: Zone, at: Vec3) => Math.abs(at[0] - zone.center[0]) <= zone.half[0] && Math.abs(at[1] - zone.center[1]) <= zone.half[1];
const reaches = (at: Vec3, loot: Vec3) => Math.hypot(at[0] - loot[0], at[1] - loot[1]) <= PICKUP_REACH && at[2] - BODY_HALF[2] <= loot[2] + PICKUP_REACH;

export function raidSim(level: Level): Sim<Raid, Intent> {
  const move = runnerSim(level.blocks, level.start);
  const fresh = (tick: number): Raid => ({ tick, run: move.init, carrying: false, phase: 'out' });
  return {
    stepsPerSecond: move.stepsPerSecond,
    init: fresh(0),
    step(raid, intents) {
      const intent = merged(intents);
      const tick = raid.tick + 1;
      if (raid.phase !== 'out') return intent.jump ? fresh(tick) : { ...raid, tick };
      const run = move.step(raid.run, [intent]);
      const at = run.body.at;
      const carrying = raid.carrying || reaches(at, level.loot);
      const caught = tick > GRACE_TICKS && level.lights.some((light) => seenBy(level, light, tick, at));
      const phase: Phase = caught ? 'caught' : carrying && inside(level.camp, at) ? 'extracted' : 'out';
      return { tick, run, carrying, phase };
    },
  };
}

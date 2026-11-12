import type { Layer } from '../sim/sim';
import { STEPS_PER_SECOND, type Body } from './body';

export type Clip = 'idle' | 'walking' | 'running' | 'jump_start' | 'jump_loop' | 'jump_land';

export interface Pose {
  readonly clip: Clip;
  readonly seconds: number;
  readonly loop: boolean;
}

export const WALKING_SPEED = 50;
export const RUNNING_SPEED = 300;
export const RISING_SPEED = 100;
export const JUMP_SECONDS = 0.4;
export const LAND_SECONDS = 0.3;


export interface Gait {
  readonly body: Body | null;
  readonly inMode: number;
}

export const STILL_POSE: Pose = { clip: 'idle', seconds: 0, loop: true };

export const GAIT: Layer<Gait, Body, Pose> = {
  init: { body: null, inMode: 0 },
  step: (gait, body) => ({ body, inMode: gait.body !== null && gait.body.grounded === body.grounded ? gait.inMode + 1 : 0 }),
  out: (gait) => (gait.body === null ? STILL_POSE : poseOf(gait.body, gait.inMode)),
};

export function poseOf(body: Body, inMode: number): Pose {
  const seconds = inMode / STEPS_PER_SECOND;
  if (!body.grounded) {
    return body.velocity[2] > RISING_SPEED && seconds < JUMP_SECONDS ? { clip: 'jump_start', seconds, loop: false } : { clip: 'jump_loop', seconds, loop: true };
  }
  if (seconds < LAND_SECONDS) return { clip: 'jump_land', seconds, loop: false };
  const speed = Math.hypot(body.velocity[0], body.velocity[1]);
  const clip: Clip = speed < WALKING_SPEED ? 'idle' : speed < RUNNING_SPEED ? 'walking' : 'running';
  return { clip, seconds: seconds - LAND_SECONDS, loop: true };
}

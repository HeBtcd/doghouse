import type { Sim } from '../sim/sim';

export type Vec3 = readonly [number, number, number];

export interface Block {
  readonly name: string;
  readonly center: Vec3;
  readonly half: Vec3;
}

export interface Body {
  readonly at: Vec3;
  readonly velocity: Vec3;
  readonly grounded: boolean;
  readonly facing: number;
}

export interface View {
  readonly yaw: number;
  readonly pitch: number;
}

export interface Run {
  readonly body: Body;
  readonly view: View;
}

export interface Intent {
  readonly forward: number;
  readonly right: number;
  readonly turn: number;
  readonly tilt: number;
  readonly jump: boolean;
}

export const STEPS_PER_SECOND = 60;
export const BODY_HALF: Vec3 = [34, 34, 88];
const DT = 1 / STEPS_PER_SECOND;
const WALK_SPEED = 450;
const GROUND_ACCELERATION = 4000;
const AIR_ACCELERATION = 800;
const JUMP_SPEED = 520;
const GRAVITY = 980;
const TURN_DEGREES_PER_SECOND = 720;
const FACING_MIN_SPEED = 10;
const PITCH_RANGE = [-70, 20] as const;
const FALL_LIMIT = -2000;

const clamp = (value: number, low: number, high: number) => Math.max(low, Math.min(high, value));
const radians = (degrees: number) => (degrees * Math.PI) / 180;
const degrees = (angle: number) => (angle * 180) / Math.PI;

export const STILL: Intent = { forward: 0, right: 0, turn: 0, tilt: 0, jump: false };

export function merged(intents: readonly Intent[]): Intent {
  if (intents.length === 0) return STILL;
  return intents.reduce((sum, intent) => ({
    forward: clamp(sum.forward + intent.forward, -1, 1),
    right: clamp(sum.right + intent.right, -1, 1),
    turn: sum.turn + intent.turn,
    tilt: sum.tilt + intent.tilt,
    jump: sum.jump || intent.jump,
  }), { ...STILL });
}

function approach(current: number, target: number, by: number) {
  return current < target ? Math.min(target, current + by) : Math.max(target, current - by);
}

function wanted(intent: Intent, yaw: number): readonly [number, number] {
  const length = Math.hypot(intent.forward, intent.right);
  const scale = length > 1 ? WALK_SPEED / length : WALK_SPEED;
  const angle = radians(yaw);
  const [cos, sin] = [Math.cos(angle), Math.sin(angle)];
  return [(intent.forward * cos - intent.right * sin) * scale, (intent.forward * sin + intent.right * cos) * scale];
}

const overlaps = (at: Vec3, block: Block) => [0, 1, 2].every((axis) => Math.abs(at[axis] - block.center[axis]) < BODY_HALF[axis] + block.half[axis]);

interface Swept {
  readonly at: Vec3;
  readonly hit: boolean;
}

function sweep(level: readonly Block[], from: Vec3, axis: 0 | 1 | 2, distance: number): Swept {
  if (distance === 0) return { at: from, hit: false };
  const moved = from.map((value, index) => (index === axis ? value + distance : value)) as unknown as Vec3;
  const blocking = level.filter((block) => overlaps(moved, block));
  if (blocking.length === 0) return { at: moved, hit: false };
  const faces = blocking.map((block) => block.center[axis] - Math.sign(distance) * (block.half[axis] + BODY_HALF[axis]));
  const stop = distance > 0 ? Math.min(...faces) : Math.max(...faces);
  return { at: from.map((value, index) => (index === axis ? stop : value)) as unknown as Vec3, hit: true };
}

function turned(facing: number, velocity: Vec3): number {
  if (Math.hypot(velocity[0], velocity[1]) < FACING_MIN_SPEED) return facing;
  const target = degrees(Math.atan2(velocity[1], velocity[0]));
  const delta = ((target - facing + 540) % 360) - 180;
  return facing + clamp(delta, -TURN_DEGREES_PER_SECOND * DT, TURN_DEGREES_PER_SECOND * DT);
}

function stepped(level: readonly Block[], start: Vec3, run: Run, intent: Intent): Run {
  const view = { yaw: (run.view.yaw + intent.turn) % 360, pitch: clamp(run.view.pitch + intent.tilt, PITCH_RANGE[0], PITCH_RANGE[1]) };
  const { body } = run;
  const [wantX, wantY] = wanted(intent, view.yaw);
  const acceleration = (body.grounded ? GROUND_ACCELERATION : AIR_ACCELERATION) * DT;
  const jumping = body.grounded && intent.jump;
  let velocity: Vec3 = [approach(body.velocity[0], wantX, acceleration), approach(body.velocity[1], wantY, acceleration), (jumping ? JUMP_SPEED : body.velocity[2]) - GRAVITY * DT];
  const alongX = sweep(level, body.at, 0, velocity[0] * DT);
  const alongY = sweep(level, alongX.at, 1, velocity[1] * DT);
  const alongZ = sweep(level, alongY.at, 2, velocity[2] * DT);
  const landed = alongZ.hit && velocity[2] < 0;
  velocity = [alongX.hit ? 0 : velocity[0], alongY.hit ? 0 : velocity[1], alongZ.hit ? 0 : velocity[2]];
  if (alongZ.at[2] < FALL_LIMIT) return { body: { at: start, velocity: [0, 0, 0], grounded: false, facing: body.facing }, view };
  return { body: { at: alongZ.at, velocity, grounded: landed, facing: turned(body.facing, velocity) }, view };
}

export function runnerSim(level: readonly Block[], start: Vec3): Sim<Run, Intent> {
  return {
    stepsPerSecond: STEPS_PER_SECOND,
    init: { body: { at: start, velocity: [0, 0, 0], grounded: false, facing: 0 }, view: { yaw: 0, pitch: -15 } },
    step: (run, intents) => stepped(level, start, run, merged(intents)),
  };
}

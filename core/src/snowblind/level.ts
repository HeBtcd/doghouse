import { list, load, number, record, text, tuple, within, type Schema } from '../depot/schema';
import type { Level } from './raid';
import data from './level.json';

const vec3 = tuple(number, number, number);
const extent = tuple(within(0, 1e6), within(0, 1e6), within(0, 1e6));

export const LEVEL_SCHEMA: Schema<Level> = record({
  blocks: list(record({ name: text, center: vec3, half: extent })),
  start: vec3,
  camp: record({ center: tuple(number, number), half: tuple(within(0, 1e6), within(0, 1e6)) }),
  loot: vec3,
  lights: list(
    record({
      name: text,
      lamp: vec3,
      reach: within(0, 1e6),
      aimDegrees: number,
      sweepDegrees: within(0, 180),
      periodTicks: within(1, 1e6),
      coneDegrees: within(0.5, 60),
    }),
  ),
});

export const LEVEL_SOURCE = 'src/snowblind/level.json';
export const LEVEL: Level = load(LEVEL_SOURCE, LEVEL_SCHEMA, data);

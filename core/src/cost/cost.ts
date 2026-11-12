export interface Cost {
  readonly frames: number;
  readonly medianMs: number;
  readonly p95Ms: number;
  readonly spreadMs: number;
}

export type Direction = 'cheaper' | 'dearer' | 'same';

export interface CostDiff {
  readonly deltaMs: number;
  readonly noiseMs: number;
  readonly direction: Direction;
}

const MAD_TO_SIGMA = 1.4826;
const MEDIAN_ERROR_PER_SIGMA = 1.2533;
const SIGMAS = 4;

function quantile(sorted: readonly number[], q: number): number {
  const at = (sorted.length - 1) * q;
  const low = Math.floor(at);
  const high = Math.ceil(at);
  return sorted[low] + (sorted[high] - sorted[low]) * (at - low);
}

export function costOf(frameMs: readonly number[]): Cost {
  if (frameMs.length === 0) throw new RangeError('no frames were sampled');
  const sorted = [...frameMs].sort((a, b) => a - b);
  const medianMs = quantile(sorted, 0.5);
  const deviations = sorted.map((ms) => Math.abs(ms - medianMs)).sort((a, b) => a - b);
  return { frames: sorted.length, medianMs, p95Ms: quantile(sorted, 0.95), spreadMs: quantile(deviations, 0.5) * MAD_TO_SIGMA };
}

export function costDiff(before: Cost, after: Cost, floorMs = 0): CostDiff {
  const deltaMs = after.medianMs - before.medianMs;
  const error = (cost: Cost) => (MEDIAN_ERROR_PER_SIGMA * cost.spreadMs) / Math.sqrt(cost.frames);
  const noiseMs = Math.max(floorMs, SIGMAS * Math.hypot(error(before), error(after)));
  const direction: Direction = Math.abs(deltaMs) <= noiseMs ? 'same' : deltaMs < 0 ? 'cheaper' : 'dearer';
  return { deltaMs, noiseMs, direction };
}

export const cheaperFirst = (cost: Cost) => -cost.medianMs;

export function floorOf(repeats: readonly Cost[]): number {
  let widest = 0;
  for (let i = 0; i < repeats.length; i++) for (let j = i + 1; j < repeats.length; j++) widest = Math.max(widest, Math.abs(repeats[i].medianMs - repeats[j].medianMs));
  return widest;
}

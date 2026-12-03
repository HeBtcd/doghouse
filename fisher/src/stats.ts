const MAD_TO_SIGMA = 1.4826;
const MEDIAN_ERROR_PER_SIGMA = 1.2533;
const SIGMAS = 4;

function quantile(sorted: readonly number[], q: number): number {
  if (sorted.length === 0) return 0;
  const at = (sorted.length - 1) * q;
  const low = Math.floor(at);
  const high = Math.ceil(at);
  return sorted[low]! + (sorted[high]! - sorted[low]!) * (at - low);
}

export interface Dist {
  median: number;
  spread: number;
  n: number;
}

export interface NullCheck {
  even: Dist;
  odd: Dist;
  delta_ns: number;
  noise_ns: number;
  significant: boolean;
  skipped?: boolean;
}

export function distOf(samples: readonly number[]): Dist {
  if (samples.length === 0) return { median: 0, spread: 0, n: 0 };
  const sorted = [...samples].sort((a, b) => a - b);
  const median = quantile(sorted, 0.5);
  const dev = sorted.map((x) => Math.abs(x - median)).sort((a, b) => a - b);
  return { median, spread: quantile(dev, 0.5) * MAD_TO_SIGMA, n: sorted.length };
}

export function noiseOf(a: Dist, b: Dist, floor: number): number {
  const err = (d: Dist) => (MEDIAN_ERROR_PER_SIGMA * d.spread) / Math.sqrt(Math.max(1, d.n));
  return Math.max(floor, SIGMAS * Math.hypot(err(a), err(b)));
}

export function significant(a: Dist, b: Dist, floor: number): boolean {
  return Math.abs(b.median - a.median) > noiseOf(a, b, floor);
}

export function maxDeviation(samples: readonly number[]): number {
  if (samples.length === 0) return 0;
  const d = distOf(samples);
  return Math.max(...samples.map((x) => Math.abs(x - d.median)));
}

export function splitHalfNull(samples: readonly number[], floor: number): NullCheck {
  if (samples.length < 2) {
    const d = distOf(samples);
    return { even: d, odd: { median: 0, spread: 0, n: 0 }, delta_ns: 0, noise_ns: floor, significant: false, skipped: true };
  }
  const evenSamples: number[] = [];
  const oddSamples: number[] = [];
  for (let i = 0; i < samples.length; i++) {
    if (i % 2 === 0) evenSamples.push(samples[i]!);
    else oddSamples.push(samples[i]!);
  }
  const even = distOf(evenSamples);
  const odd = distOf(oddSamples);
  const noise_ns = noiseOf(even, odd, floor);
  const delta_ns = odd.median - even.median;
  return {
    even,
    odd,
    delta_ns,
    noise_ns,
    significant: Math.abs(delta_ns) > noise_ns,
  };
}

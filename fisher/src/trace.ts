import { distOf, type Dist } from './stats.ts';

export interface RawSample {
  total_ns: number;
  parts?: Record<string, number>;
}

export interface TickStat {
  tick: number;
  total_ns: Dist;
  parts: Record<string, Dist>;
  residual_ns: Dist;
}

export interface TraceSummary {
  total_ns: Dist;
  parts: Record<string, Dist>;
  residual_ns: Dist;
  closure_ratio: number;
}

export interface Trace {
  source: string;
  mode: 'command' | 'dog.game';
  repeat: number;
  ticks: TickStat[];
  summary: TraceSummary;
  log?: string;
}

export function residualOf(sample: RawSample): number {
  let partsSum = 0;
  for (const v of Object.values(sample.parts ?? {})) partsSum += v;
  return sample.total_ns - partsSum;
}

export function buildTrace(
  source: string,
  mode: 'command' | 'dog.game',
  runs: readonly (readonly RawSample[])[],
  logName?: string,
): Trace {
  const stepCount = runs.length > 0 ? runs[0]!.length : 0;
  const allPartNames = new Set<string>();
  for (const run of runs) {
    for (const s of run) {
      for (const k of Object.keys(s.parts ?? {})) allPartNames.add(k);
    }
  }
  const sortedParts = [...allPartNames].sort();

  const ticks: TickStat[] = [];
  for (let t = 0; t < stepCount; t++) {
    const totals = runs.map((r) => r[t]?.total_ns ?? 0);
    const residuals = runs.map((r) => residualOf(r[t] ?? { total_ns: 0 }));
    const parts: Record<string, Dist> = {};
    for (const name of sortedParts) {
      const present = runs.some((r) => name in (r[t]?.parts ?? {}));
      if (present) parts[name] = distOf(runs.map((r) => r[t]?.parts?.[name] ?? 0));
    }
    ticks.push({
      tick: t + 1,
      total_ns: distOf(totals),
      parts,
      residual_ns: distOf(residuals),
    });
  }

  const runTotals = runs.map((run) => run.reduce((acc, s) => acc + s.total_ns, 0));
  const runResiduals = runs.map((run) => run.reduce((acc, s) => acc + residualOf(s), 0));
  const runAbsResiduals = runs.map((run) => run.reduce((acc, s) => acc + Math.abs(residualOf(s)), 0));
  const summaryParts: Record<string, Dist> = {};
  for (const name of sortedParts) {
    summaryParts[name] = distOf(
      runs.map((run) => run.reduce((acc, s) => acc + (s.parts?.[name] ?? 0), 0)),
    );
  }
  const totalSummary = distOf(runTotals);
  const residualSummary = distOf(runResiduals);
  const absResidualMedian = distOf(runAbsResiduals).median;
  const closureRatio =
    Math.abs(totalSummary.median) > 1e-12
      ? absResidualMedian / Math.abs(totalSummary.median)
      : absResidualMedian > 0
        ? 1
        : 0;

  return {
    source,
    mode,
    repeat: runs.length,
    ticks,
    summary: {
      total_ns: totalSummary,
      parts: summaryParts,
      residual_ns: residualSummary,
      closure_ratio: closureRatio,
    },
    ...(logName ? { log: logName } : {}),
  };
}

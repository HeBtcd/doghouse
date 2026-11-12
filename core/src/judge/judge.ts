import { draw, type Seed } from '../sim/random';

export interface Address {
  readonly scene: string;
  readonly source: string;
  readonly tick: number;
}

export interface Candidate {
  readonly label: string;
  readonly address: Address;
  readonly evidence: string;
}

export type Ranking = readonly number[];

export interface Judge<Q> {
  readonly name: string;
  rank(question: Q, candidates: readonly Candidate[]): Promise<Ranking>;
}

export interface Verdict<Q> {
  readonly judge: string;
  readonly question: Q;
  readonly candidates: readonly Candidate[];
  readonly ranking: Ranking;
}

export class NotARanking extends Error {
  constructor(judge: string, ranking: Ranking, size: number) {
    super(`${judge} answered [${ranking.join(', ')}], which is not an order of ${size} candidates`);
  }
}

export function isRanking(ranking: Ranking, size: number): boolean {
  return ranking.length === size && new Set(ranking).size === size && ranking.every((index) => Number.isInteger(index) && index >= 0 && index < size);
}

function checked<Q>(judge: Judge<Q>): Judge<Q> {
  return {
    name: judge.name,
    async rank(question, candidates) {
      const ranking = await judge.rank(question, candidates);
      if (!isRanking(ranking, candidates.length)) throw new NotARanking(judge.name, ranking, candidates.length);
      return ranking;
    },
  };
}

export function shuffled(size: number, seed: Seed): readonly number[] {
  const order = Array.from({ length: size }, (_, index) => index);
  let next = seed;
  for (let i = size - 1; i > 0; i--) {
    const [unit, after] = draw(next);
    next = after;
    const j = Math.floor(unit * (i + 1));
    [order[i], order[j]] = [order[j], order[i]];
  }
  return order;
}

const ANONYMOUS: Address = { scene: '', source: '', tick: 0 };

export function blind<Q>(judge: Judge<Q>, seed: Seed): Judge<Q> {
  const inner = checked(judge);
  return {
    name: `blind(${judge.name})`,
    async rank(question, candidates) {
      const order = shuffled(candidates.length, seed);
      const shown = order.map((original, position) => ({ label: String.fromCharCode(65 + position), address: ANONYMOUS, evidence: candidates[original].evidence }));
      const ranking = await inner.rank(question, shown);
      return ranking.map((position) => order[position]);
    },
  };
}

export function shortlist<Q>(cheap: Judge<Q>, keep: number, expensive: Judge<Q>): Judge<Q> {
  const first = checked(cheap);
  const second = checked(expensive);
  return {
    name: `shortlist(${cheap.name}, ${keep}, ${expensive.name})`,
    async rank(question, candidates) {
      const coarse = await first.rank(question, candidates);
      if (candidates.length <= keep) return second.rank(question, candidates);
      const finalists = coarse.slice(0, keep);
      const fine = await second.rank(question, finalists.map((index) => candidates[index]));
      return [...fine.map((position) => finalists[position]), ...coarse.slice(keep)];
    },
  };
}

export function recorded<Q>(judge: Judge<Q>, keepVerdict: (verdict: Verdict<Q>) => void | Promise<void>): Judge<Q> {
  const inner = checked(judge);
  return {
    name: judge.name,
    async rank(question, candidates) {
      const ranking = await inner.rank(question, candidates);
      await keepVerdict({ judge: judge.name, question, candidates, ranking });
      return ranking;
    },
  };
}

export function byScore<Q>(name: string, scoreOf: (question: Q, candidate: Candidate) => number | Promise<number>): Judge<Q> {
  return {
    name,
    async rank(question, candidates) {
      const scores = await Promise.all(candidates.map((candidate) => scoreOf(question, candidate)));
      return candidates.map((_, index) => index).sort((a, b) => scores[b] - scores[a] || a - b);
    },
  };
}

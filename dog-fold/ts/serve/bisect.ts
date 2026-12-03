import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { ClientUsageError, GameProc, type DogLog } from './client.ts';
import { maskOpaquePaths, stateDiffValues, type PathValueDiff } from './diff.ts';

type TickCriterion =
  | { readonly kind: 'assert'; readonly id: string }
  | { readonly kind: 'hash'; readonly at: number; readonly expect: string }
  | { readonly kind: 'diverges'; readonly goodHashes: readonly string[] };

export interface BisectResult {
  readonly first_bad_commit: string;
  readonly first_bad_tick: number;
  readonly paths: readonly PathValueDiff[];
  readonly truncated: boolean;
  readonly opaque_paths: readonly string[];
  readonly commits_tested: number;
}

function git(repo: string, args: string[]): string {
  try {
    return execFileSync('git', ['-C', repo, ...args], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] }).trim();
  } catch (error) {
    const err = error as { stderr?: string | Buffer };
    const detail = typeof err.stderr === 'string' ? err.stderr.trim() : err.stderr?.toString().trim();
    throw new ClientUsageError(`git ${args[0]} failed: ${detail || (error instanceof Error ? error.message : String(error))}`);
  }
}

function revParse(repo: string, rev: string): string {
  return git(repo, ['rev-parse', '--verify', `${rev}^{commit}`]);
}

function commitsBetween(repo: string, good: string, bad: string): string[] {
  const out = git(repo, ['rev-list', '--reverse', `${good}..${bad}`]);
  return out ? out.split('\n').filter(Boolean) : [];
}

function isAncestor(repo: string, a: string, b: string): boolean {
  try {
    execFileSync('git', ['-C', repo, 'merge-base', '--is-ancestor', a, b], { stdio: 'ignore' });
    return true;
  } catch {
    return false;
  }
}

class Worktrees {
  private readonly base = mkdtempSync(join(tmpdir(), 'dog-fold-bisect-'));
  private readonly made: string[] = [];
  private seq = 0;

  constructor(private readonly repo: string) {}

  add(rev: string): string {
    const dir = join(this.base, String(this.seq));
    this.seq += 1;
    git(this.repo, ['worktree', 'add', '--detach', dir, rev]);
    this.made.push(dir);
    return dir;
  }

  removeAll(): void {
    for (const dir of this.made.splice(0)) {
      try {
        git(this.repo, ['worktree', 'remove', '--force', dir]);
      } catch {}
    }
    try {
      rmSync(this.base, { recursive: true, force: true });
    } catch {}
  }
}

function fill(template: string, dir: string): string {
  return template.split('{dir}').join(dir);
}

async function runHashes(g: GameProc, log: DogLog, upto: number): Promise<string[]> {
  const init = await g.reset(log.seed, { checkpoint_every: 64, data: log.data });
  const hashes = [init.hash];
  for (let i = 0; i < Math.min(upto, log.ticks.length); i++) {
    const reply = await g.step(log.ticks[i] ?? []);
    hashes.push(reply.hash);
  }
  return hashes;
}

async function firstAssertFailure(g: GameProc, log: DogLog, id: string): Promise<number | null> {
  let tick = 0;
  try {
    await g.reset(log.seed, { checkpoint_every: 64, data: log.data });
    for (let i = 0; i < log.ticks.length; i++) {
      tick = i + 1;
      await g.step(log.ticks[i] ?? []);
      const reply = await g.assert([id]);
      if (!reply.results[0]?.pass) return tick;
    }
    return null;
  } catch {
    return Math.max(tick, 1);
  }
}

async function failsCriterion(g: GameProc, log: DogLog, criterion: TickCriterion): Promise<boolean> {
  if (criterion.kind === 'assert') return (await firstAssertFailure(g, log, criterion.id)) !== null;
  try {
    if (criterion.kind === 'hash') {
      const hashes = await runHashes(g, log, criterion.at);
      return hashes[criterion.at] !== criterion.expect;
    }
    const hashes = await runHashes(g, log, log.ticks.length);
    if (hashes.length !== criterion.goodHashes.length) return true;
    return hashes.some((hash, index) => hash !== criterion.goodHashes[index]);
  } catch {
    return true;
  }
}

async function firstBadTick(g: GameProc, log: DogLog, criterion: TickCriterion): Promise<number> {
  if (criterion.kind === 'hash') return criterion.at;
  if (criterion.kind === 'assert') {
    const tick = await firstAssertFailure(g, log, criterion.id);
    if (tick === null) throw new ClientUsageError(`assert ${criterion.id} never fails on first bad commit`);
    return tick;
  }
  const hashes = await runHashes(g, log, log.ticks.length);
  const index = hashes.findIndex((hash, i) => hash !== criterion.goodHashes[i]);
  if (index < 0) throw new ClientUsageError('no divergent tick found on first bad commit');
  return index;
}

async function stateAt(g: GameProc, log: DogLog, tick: number): Promise<unknown> {
  await runHashes(g, log, tick);
  return (await g.state()).state;
}

async function withGame(template: string, worktrees: Worktrees, rev: string, fn: (g: GameProc) => Promise<string[]>): Promise<string[]> {
  const g = new GameProc(fill(template, worktrees.add(rev)));
  try {
    await g.connect();
    return await fn(g);
  } finally {
    await g.close();
  }
}

function validateOptions(opts: {
  assertId?: string;
  hashAt?: number;
  expectHash?: string;
  log: DogLog;
}): void {
  if (opts.assertId !== undefined && opts.assertId.length === 0) throw new ClientUsageError('--assert must not be empty');
  if (opts.assertId !== undefined && (opts.hashAt !== undefined || opts.expectHash !== undefined)) {
    throw new ClientUsageError('--assert cannot be combined with --hash-at or --expect');
  }
  if ((opts.hashAt === undefined) !== (opts.expectHash === undefined)) throw new ClientUsageError('--hash-at and --expect must be given together');
  if (opts.hashAt !== undefined) {
    if (!Number.isInteger(opts.hashAt) || opts.hashAt < 1) throw new ClientUsageError('--hash-at must be a positive integer');
    if (opts.hashAt > opts.log.ticks.length) throw new ClientUsageError(`--hash-at ${opts.hashAt} beyond log length ${opts.log.ticks.length}`);
  }
}

export async function bisect(opts: {
  repo: string;
  good: string;
  bad: string;
  gameTemplate: string;
  log: DogLog;
  assertId?: string;
  hashAt?: number;
  expectHash?: string;
}): Promise<BisectResult> {
  validateOptions(opts);
  if (!opts.gameTemplate.includes('{dir}')) throw new ClientUsageError('--game must contain {dir}');
  const good = revParse(opts.repo, opts.good);
  const bad = revParse(opts.repo, opts.bad);
  if (!isAncestor(opts.repo, good, bad)) throw new ClientUsageError(`${opts.good} is not an ancestor of ${opts.bad}`);
  const commits = commitsBetween(opts.repo, good, bad);
  if (commits.length === 0) throw new ClientUsageError('no commits between good and bad');

  const worktrees = new Worktrees(opts.repo);
  const tested = new Set<string>();
  const verdicts = new Map<string, boolean>();
  try {
    let criterion: TickCriterion;
    if (opts.assertId !== undefined) {
      criterion = { kind: 'assert', id: opts.assertId };
    } else if (opts.hashAt !== undefined && opts.expectHash !== undefined) {
      criterion = { kind: 'hash', at: opts.hashAt, expect: opts.expectHash };
    } else {
      let goodHashes: string[];
      try {
        goodHashes = await withGame(opts.gameTemplate, worktrees, good, (g) => runHashes(g, opts.log, opts.log.ticks.length));
      } catch (error) {
        throw new ClientUsageError(`good revision did not complete the log: ${error instanceof Error ? error.message : String(error)}`);
      }
      criterion = { kind: 'diverges', goodHashes };
    }

    const judge = async (rev: string): Promise<boolean> => {
      const memo = verdicts.get(rev);
      if (memo !== undefined) return memo;
      tested.add(rev);
      const g = new GameProc(fill(opts.gameTemplate, worktrees.add(rev)));
      try {
        await g.connect();
        const failed = await failsCriterion(g, opts.log, criterion);
        verdicts.set(rev, failed);
        return failed;
      } finally {
        await g.close();
      }
    };

    if (!(await judge(bad))) throw new ClientUsageError('bad revision does not fail the criterion');
    let lo = 0;
    let hi = commits.length - 1;
    while (lo < hi) {
      const mid = Math.floor((lo + hi) / 2);
      if (await judge(commits[mid]!)) hi = mid;
      else lo = mid + 1;
    }
    const firstBad = commits[lo]!;

    const badGame = new GameProc(fill(opts.gameTemplate, worktrees.add(firstBad)));
    try {
      await badGame.connect();
      const tick = await firstBadTick(badGame, opts.log, criterion);
      let paths: readonly PathValueDiff[] = [];
      let truncated = false;
      let opaquePaths: readonly string[] = [];
      if (criterion.kind !== 'hash') {
        const goodGame = new GameProc(fill(opts.gameTemplate, worktrees.add(good)));
        try {
          await goodGame.connect();
          const badState = await stateAt(badGame, opts.log, tick);
          const goodState = await stateAt(goodGame, opts.log, tick);
          opaquePaths = [...new Set([...(badGame.hello.opaque_paths ?? []), ...(goodGame.hello.opaque_paths ?? [])])].sort();
          const diff = stateDiffValues(maskOpaquePaths(goodState, opaquePaths), maskOpaquePaths(badState, opaquePaths), 200);
          paths = diff.diffs;
          truncated = diff.truncated;
        } finally {
          await goodGame.close();
        }
      }
      return {
        first_bad_commit: firstBad,
        first_bad_tick: tick,
        paths,
        truncated,
        opaque_paths: opaquePaths,
        commits_tested: tested.size,
      };
    } finally {
      await badGame.close();
    }
  } finally {
    worktrees.removeAll();
  }
}

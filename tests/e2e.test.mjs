import { after, describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { inflateSync } from 'node:zlib';

const TEST_DIR = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(TEST_DIR, '..');
const TSX_CLI = resolve(REPO_ROOT, 'node_modules/tsx/dist/cli.mjs');
const DOG_FOLD_CLI = resolve(REPO_ROOT, 'dog-fold/ts/serve/cli.mjs');
const DOG_PLAY_BIN = resolve(REPO_ROOT, 'dog-play/bin/dog-play.mjs');
const FISHER_CLI = resolve(REPO_ROOT, 'fisher/src/cli.ts');
const ASSAY_CLI = resolve(REPO_ROOT, 'assay/cli.ts');

const tmpRoot = mkdtempSync(join(tmpdir(), 'doghouse-e2e-'));
let caseSeq = 0;

after(() => {
  rmSync(tmpRoot, { recursive: true, force: true });
});

function makeCaseDir(name) {
  caseSeq += 1;
  const dir = join(tmpRoot, `${String(caseSeq).padStart(3, '0')}-${name}`);
  mkdirSync(dir, { recursive: true });
  return dir;
}

function runCmd(cmd, args, { cwd = REPO_ROOT, input } = {}) {
  const res = spawnSync(cmd, args, {
    cwd,
    input,
    encoding: 'utf8',
    maxBuffer: 64 * 1024 * 1024,
  });
  assert.ifError(res.error);
  return res;
}

function quoteWinArg(value) {
  return `"${value.replace(/"/g, '\\"')}"`;
}

function findCppCompiler() {
  if (process.platform === 'win32') {
    const programFiles = process.env.ProgramFiles;
    const root = programFiles ? join(programFiles, 'Microsoft Visual Studio') : null;
    if (root && existsSync(root)) {
      for (const version of readdirSync(root)) {
        const editionRoot = join(root, version);
        if (!existsSync(editionRoot)) continue;
        for (const edition of readdirSync(editionRoot)) {
          const vcvars = join(editionRoot, edition, 'VC/Auxiliary/Build/vcvars64.bat');
          if (existsSync(vcvars)) return { kind: 'msvc', vcvars };
        }
      }
    }
  }
  for (const cmd of ['clang++', 'g++', 'c++']) {
    const res = spawnSync(cmd, ['--version'], { encoding: 'utf8', stdio: 'ignore' });
    if (!res.error && res.status === 0) return { kind: 'posix', cmd };
  }
  return null;
}

function writeLog(dir, name, ticks) {
  const path = join(dir, name);
  writeFileSync(path, JSON.stringify({ protocol: 'dog.log', seed: 7, ticks }, null, 2));
  return path;
}

function crc32(buf) {
  let crc = 0xffffffff;
  for (const byte of buf) {
    crc ^= byte;
    for (let bit = 0; bit < 8; bit++) crc = (crc & 1) ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  return (crc ^ 0xffffffff) >>> 0;
}

function decodePng(buf) {
  assert.deepEqual([...buf.subarray(0, 8)], [137, 80, 78, 71, 13, 10, 26, 10]);
  let offset = 8;
  let width = 0;
  let height = 0;
  const idat = [];
  let ended = false;
  while (offset < buf.length) {
    const len = buf.readUInt32BE(offset);
    const type = buf.subarray(offset + 4, offset + 8).toString('ascii');
    const data = buf.subarray(offset + 8, offset + 8 + len);
    const crc = buf.readUInt32BE(offset + 8 + len);
    assert.equal(crc, crc32(Buffer.concat([Buffer.from(type, 'ascii'), data])), type);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      assert.equal(data[8], 8);
      assert.equal(data[9], 6);
    } else if (type === 'IDAT') {
      idat.push(data);
    } else if (type === 'IEND') {
      ended = true;
    }
    offset += 12 + len;
  }
  assert.equal(ended, true);
  return { width, height, raw: inflateSync(Buffer.concat(idat)) };
}

describe('doghouse TypeScript CLIs end-to-end', () => {
  it('dog-fold serve handles NDJSON session, seek determinism, and rejects unsupported frame', () => {
    const reqs = [
      { op: 'hello' },
      { op: 'reset', seed: 7 },
      { op: 'step', commands: [{ kind: 'move', dir: 'e' }] },
      { op: 'run', ticks: [[{ kind: 'move', dir: 'e' }], [{ kind: 'dig' }]] },
      { op: 'seek', tick: 0 },
      { op: 'run', ticks: [[{ kind: 'move', dir: 'e' }], [{ kind: 'move', dir: 'e' }], [{ kind: 'dig' }]] },
      { op: 'snapshot' },
      { op: 'state' },
      { op: 'assert', ids: ['state.valid'] },
      { op: 'frame', out_dir: 'x' },
      { op: 'bye' },
    ];
    const res = runCmd(process.execPath, [DOG_FOLD_CLI, 'serve', 'dogrun'], {
      input: `${reqs.map((r) => JSON.stringify(r)).join('\n')}\n`,
    });
    assert.equal(res.status, 0, res.stderr);
    const replies = res.stdout.trim().split(/\r?\n/).map((l) => JSON.parse(l));
    assert.equal(replies.length, reqs.length);
    assert.equal(replies[0].ok, true);
    assert.equal(replies[0].protocol, 'dog.game');
    assert.ok(!replies[0].caps.includes('frame'));
    assert.equal(replies[3].hash, replies[5].hash);
    assert.equal(replies[6].ok, true);
    assert.equal(replies[6].snapshot.seed, 7);
    assert.equal(replies[7].ok, true);
    assert.equal(replies[8].results[0].pass, true);
    assert.equal(replies[9].ok, false);
    assert.equal(replies[9].error.kind, 'usage');
    assert.equal(replies[10].ok, true);
  });

  it('dog-fold walk, dog-play sweep/fuzz, fisher record/floor/diff/walk, and assay validate/merge/check compose cleanly', () => {
    const dir = makeCaseDir('pipeline');
    const gameCmd = `${quoteWinArg(process.execPath)} ${quoteWinArg(DOG_FOLD_CLI)} serve dogrun`;
    const logPath = writeLog(dir, 'run.log.json', [
      [{ kind: 'move', dir: 'e' }],
      [{ kind: 'move', dir: 'e' }],
      [{ kind: 'dig' }],
      [{ kind: 'rest' }],
    ]);
    const dataBPath = join(dir, 'override.data.json');
    writeFileSync(dataBPath, JSON.stringify({ protocol: 'dog.data', params: { moveCost: 3 } }));

    const foldTreePath = join(dir, 'fold.tree.json');
    const walkRes = runCmd(process.execPath, [
      DOG_FOLD_CLI,
      'walk',
      '--a', gameCmd,
      '--b', gameCmd,
      '--log', logPath,
      '--data-b', dataBPath,
      '--out', foldTreePath,
    ]);
    assert.equal(walkRes.status, 0, walkRes.stderr);
    assert.equal(runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'validate', foldTreePath]).status, 0);

    const fuzzLog = join(dir, 'fuzz.log.json');
    const fuzzTree = join(dir, 'fuzz.tree.json');
    const fuzzRes = runCmd(process.execPath, [
      DOG_PLAY_BIN,
      'fuzz',
      '--game', gameCmd,
      '--assert', 'goal.reached_exit',
      '--budget', '6',
      '--seed', '1',
      '--out', fuzzLog,
      '--tree-out', fuzzTree,
    ]);
    assert.equal(fuzzRes.status, 0, fuzzRes.stderr);
    assert.equal(runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'validate', fuzzTree]).status, 0);

    const sweepOut = join(dir, 'sweep.json');
    const sweepTree = join(dir, 'sweep.tree.json');
    const sweepRes = runCmd(process.execPath, [
      DOG_PLAY_BIN,
      'sweep',
      '--game', gameCmd,
      '--log', logPath,
      '--param', 'moveCost',
      '--values', '1,3',
      '--out', sweepOut,
      '--tree-out', sweepTree,
    ]);
    assert.equal(sweepRes.status, 0, sweepRes.stderr);
    assert.equal(runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'validate', sweepTree]).status, 0);

    const traceA = join(dir, 'a.trace.json');
    const traceB = join(dir, 'b.trace.json');
    const recA = runCmd(process.execPath, [TSX_CLI, FISHER_CLI, 'record', '--game', gameCmd, '--log', logPath, '--repeat', '2', '--warmup', '0', '--out', traceA]);
    assert.equal(recA.status, 0, recA.stderr);
    const recB = runCmd(process.execPath, [TSX_CLI, FISHER_CLI, 'record', '--game', gameCmd, '--log', logPath, '--repeat', '2', '--warmup', '0', '--out', traceB]);
    assert.equal(recB.status, 0, recB.stderr);

    const diffPath = join(dir, 'fisher.diff.json');
    const diffRes = runCmd(process.execPath, [TSX_CLI, FISHER_CLI, 'diff', '--a', traceA, '--b', traceB, '--out', diffPath]);
    assert.equal(diffRes.status, 0, diffRes.stderr);
    const diffJson = JSON.parse(readFileSync(diffPath, 'utf8'));
    assert.ok(Array.isArray(diffJson.intervals));
    assert.equal('slower' in diffJson, false);
    assert.equal('faster' in diffJson, false);
    assert.equal('top' in diffJson, false);
    for (const iv of diffJson.intervals) {
      assert.equal('inconclusive' in iv, false);
    }

    const perfTree = join(dir, 'perf.tree.json');
    assert.equal(
      runCmd(process.execPath, [TSX_CLI, FISHER_CLI, 'walk', '--a', traceA, '--b', traceB, '--out', perfTree]).status,
      0,
    );
    assert.equal(runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'validate', perfTree]).status, 0);

    const mergedPath = join(dir, 'merged.tree.json');
    const mergeRes = runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'merge', '--prefix', fuzzTree, perfTree]);
    assert.equal(mergeRes.status, 0, mergeRes.stderr);
    writeFileSync(mergedPath, mergeRes.stdout);

    const skelRes = runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'skeleton', mergedPath]);
    assert.equal(skelRes.status, 0, skelRes.stderr);
    const attest = JSON.parse(skelRes.stdout);
    const merged = JSON.parse(readFileSync(mergedPath, 'utf8'));
    const byId = new Map(merged.leaves.map((l) => [l.id, l]));
    for (const claim of attest.claims) {
      const src = byId.get(claim.leaf);
      if (src.value !== undefined) {
        claim.kind = 'observed';
        claim.value = src.value;
      } else {
        const noiseAbs = src.noise?.abs ?? 0;
        const delta = src.delta ?? (src.b - src.a);
        if (Math.abs(delta) <= noiseAbs) {
          claim.kind = 'same';
        } else {
          claim.kind = 'delta';
          claim.direction = delta >= 0 ? 'up' : 'down';
          claim.delta = delta;
        }
      }
    }
    const attestPath = join(dir, 'attest.json');
    writeFileSync(attestPath, JSON.stringify(attest, null, 2));
    assert.equal(runCmd(process.execPath, [TSX_CLI, ASSAY_CLI, 'check', attestPath, mergedPath]).status, 0);
  });

  it('dog-fold behavior writes a batch multi-log divergence report and honors allow-divergence', () => {
    const dir = makeCaseDir('behavior');
    const logsDir = join(dir, 'logs');
    mkdirSync(logsDir, { recursive: true });
    const gameCmd = `${quoteWinArg(process.execPath)} ${quoteWinArg(DOG_FOLD_CLI)} serve dogrun`;
    const moveLog = writeLog(logsDir, '01-move.json', [
      [{ kind: 'move', dir: 's' }],
      [{ kind: 'move', dir: 's' }],
      [{ kind: 'move', dir: 's' }],
      [{ kind: 'move', dir: 's' }],
    ]);
    const restLog = writeLog(logsDir, '02-rest.json', [[{ kind: 'rest' }], [{ kind: 'rest' }]]);
    const dataBPath = join(dir, 'override.data.json');
    writeFileSync(dataBPath, JSON.stringify({ protocol: 'dog.data', params: { moveCost: 3 } }));
    const reportPath = join(dir, 'behavior.report.json');
    const args = [
      DOG_FOLD_CLI,
      'behavior',
      '--a', gameCmd,
      '--b', gameCmd,
      '--logs', logsDir,
      '--data-b', dataBPath,
      '--out', reportPath,
    ];
    const res = runCmd(process.execPath, args);
    assert.equal(res.status, 1, `${res.stdout}\n${res.stderr}`);
    assert.match(res.stderr, /DIVERGED 01-move\.json @tick 1/);
    assert.match(res.stderr, /identical 02-rest\.json/);
    const report = JSON.parse(readFileSync(reportPath, 'utf8'));
    assert.deepEqual(report.summary, { total: 2, identical: 1, diverged: 1 });
    assert.equal(report.logs.length, 2);
    const diverged = report.logs.find((entry) => entry.log === '01-move.json');
    const identical = report.logs.find((entry) => entry.log === '02-rest.json');
    assert.equal(diverged.identical, false);
    assert.equal(diverged.first_divergent_tick, 1);
    assert.ok(diverged.paths.some((entry) => entry.path === '/tables/actor/dog/stamina' && entry.a === 5 && entry.b === 3));
    assert.equal(identical.identical, true);
    assert.equal(identical.first_divergent_tick, null);
    const allowRes = runCmd(process.execPath, [...args, '--allow-divergence']);
    assert.equal(allowRes.status, 0, `${allowRes.stdout}\n${allowRes.stderr}`);
    const commaReportPath = join(dir, 'behavior.comma.report.json');
    const commaArgs = args.map((value, index) => (value === logsDir && args[index - 1] === '--logs' ? `${moveLog},${restLog}` : value));
    commaArgs[commaArgs.indexOf(reportPath)] = commaReportPath;
    const commaRes = runCmd(process.execPath, commaArgs);
    assert.equal(commaRes.status, 1, `${commaRes.stdout}\n${commaRes.stderr}`);
    assert.deepEqual(JSON.parse(readFileSync(commaReportPath, 'utf8')).summary, { total: 2, identical: 1, diverged: 1 });
  });

  it('dog-fold bisect uses temporary local worktrees for divergence, assertion, and hash criteria', () => {
    const dir = makeCaseDir('bisect');
    const repo = join(dir, 'repo');
    mkdirSync(repo, { recursive: true });
    const fixture = resolve(TEST_DIR, 'fixtures/bisect-game.mjs');
    writeFileSync(join(repo, 'game.mjs'), readFileSync(fixture));
    const gitCmd = (args) => {
      const res = runCmd('git', ['-C', repo, ...args]);
      assert.equal(res.status, 0, `${res.stdout}\n${res.stderr}`);
      return res.stdout.trim();
    };
    const commitAll = (label) => {
      gitCmd(['add', '.']);
      gitCmd(['-c', 'user.name=t', '-c', 'user.email=t@example.com', 'commit', '-m', label]);
      return gitCmd(['rev-parse', 'HEAD']);
    };
    gitCmd(['init', '-b', 'main']);
    writeFileSync(join(repo, 'rules.json'), JSON.stringify({ speed: 1 }));
    const good = commitAll('good');
    writeFileSync(join(repo, 'notes.txt'), 'one\n');
    commitAll('unrelated-before');
    writeFileSync(join(repo, 'rules.json'), JSON.stringify({ speed: 2 }));
    const firstBad = commitAll('speed-two');
    writeFileSync(join(repo, 'notes.txt'), 'two\n');
    commitAll('unrelated-after');
    writeFileSync(join(repo, 'rules.json'), JSON.stringify({ speed: 3 }));
    const bad = commitAll('speed-three');
    const logPath = writeLog(dir, 'bisect.log.json', [
      [{ kind: 'move', dx: 1, dy: 0 }],
      [{ kind: 'noop' }],
    ]);
    const template = `${quoteWinArg(process.execPath)} "{dir}/game.mjs" --dir "{dir}"`;
    const baseArgs = [
      DOG_FOLD_CLI,
      'bisect',
      '--repo', repo,
      '--good', good,
      '--bad', bad,
      '--game', template,
      '--log', logPath,
    ];

    const divergenceRes = runCmd(process.execPath, baseArgs);
    assert.equal(divergenceRes.status, 0, `${divergenceRes.stdout}\n${divergenceRes.stderr}`);
    const divergence = JSON.parse(divergenceRes.stdout);
    assert.equal(divergence.first_bad_commit, firstBad);
    assert.equal(divergence.first_bad_tick, 1);
    assert.equal(divergence.commits_tested, 3);
    assert.ok(divergence.paths.some((entry) => entry.path === '/player/x' && entry.a === 1 && entry.b === 2));

    const assertRes = runCmd(process.execPath, [...baseArgs, '--assert', 'x_at_most_ticks']);
    assert.equal(assertRes.status, 0, `${assertRes.stdout}\n${assertRes.stderr}`);
    const assertion = JSON.parse(assertRes.stdout);
    assert.equal(assertion.first_bad_commit, firstBad);
    assert.equal(assertion.first_bad_tick, 1);
    assert.ok(assertion.paths.some((entry) => entry.path === '/player/x' && entry.a === 1 && entry.b === 2));

    const probeRequests = [
      { op: 'reset', seed: 7 },
      { op: 'step', commands: [{ kind: 'move', dx: 1, dy: 0 }] },
      { op: 'bye' },
    ];
    const probe = runCmd(process.execPath, [fixture, '--speed', '1'], {
      input: `${probeRequests.map((req) => JSON.stringify(req)).join('\n')}\n`,
    });
    assert.equal(probe.status, 0, `${probe.stdout}\n${probe.stderr}`);
    const probeReplies = probe.stdout.trim().split(/\r?\n/).map((line) => JSON.parse(line));
    const hashRes = runCmd(process.execPath, [...baseArgs, '--hash-at', '1', '--expect', probeReplies[1].hash]);
    assert.equal(hashRes.status, 0, `${hashRes.stdout}\n${hashRes.stderr}`);
    const hash = JSON.parse(hashRes.stdout);
    assert.equal(hash.first_bad_commit, firstBad);
    assert.equal(hash.first_bad_tick, 1);
    assert.deepEqual(hash.paths, []);

    const worktrees = gitCmd(['worktree', 'list', '--porcelain']).split(/\r?\n/).filter((line) => line.startsWith('worktree '));
    assert.equal(worktrees.length, 1);
    assert.equal(worktrees[0].replace(/\\/g, '/'), `worktree ${repo}`.replace(/\\/g, '/'));
  });
});

describe('dog-fold C# and C++20 engine contracts end-to-end', () => {
  it('compiles and verifies Dog.Bridge.cs canonical hashing, honest hello caps, and unsupported frame fail-closed', () => {
    const dir = makeCaseDir('csharp-bridge');
    const csproj = join(dir, 'BridgeProbe.csproj');
    const csDir = resolve(REPO_ROOT, 'dog-fold/csharp/unity');
    writeFileSync(csproj, `<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net8.0</TargetFramework>
    <LangVersion>latest</LangVersion>
    <Nullable>enable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
    <TreatWarningsAsErrors>true</TreatWarningsAsErrors>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="${join(csDir, 'Dog.Sim.cs')}" Link="Dog.Sim.cs" />
    <Compile Include="${join(csDir, 'Dog.Reconcile.cs')}" Link="Dog.Reconcile.cs" />
    <Compile Include="${join(csDir, 'Dog.Capture.cs')}" Link="Dog.Capture.cs" />
    <Compile Include="${join(csDir, 'Dog.Bridge.cs')}" Link="Dog.Bridge.cs" />
  </ItemGroup>
</Project>
`);
    writeFileSync(join(dir, 'Program.cs'), `using System;
using System.Collections.Generic;
using Dog.Sim;

public readonly struct ProbeState { public readonly int V; public readonly bool Flip; public ProbeState(int v, bool flip) { V = v; Flip = flip; } }
public readonly struct ProbeCmd { }
public sealed class ProbeSim : ILinearSim<ProbeState, ProbeCmd, Unit>
{
    public int StepsPerSecond => 60;
    public ProbeState Init(in Unit data) => new ProbeState(1, false);
    public void Step(ref ProbeState state, ReadOnlySpan<ProbeCmd> commands, in Unit data) { }
    public ProbeState Clone(in ProbeState state) => state;
}

public static class Program
{
    private static DogBridgeSession<ProbeState, ProbeCmd, Unit> MakeSession(bool flipOrder)
    {
        var adapter = new DogGameBridgeAdapter<ProbeState, ProbeCmd, Unit>(
            "probe", "1", new ProbeSim(),
            (seed, d) => Unit.Value,
            j => default,
            c => DogJsonValue.Object(),
            s => flipOrder
                ? DogJsonValue.Object().Set("z", DogJsonValue.FromInt64(2)).Set("a", DogJsonValue.FromInt64(s.V))
                : DogJsonValue.Object().Set("a", DogJsonValue.FromInt64(s.V)).Set("z", DogJsonValue.FromInt64(2)),
            j => new ProbeState(1, false));
        return new DogBridgeSession<ProbeState, ProbeCmd, Unit>(adapter);
    }

    public static int Main()
    {
        var s1 = MakeSession(false);
        var s2 = MakeSession(true);
        var hello = s1.HandleLine("{\\"op\\":\\"hello\\"}", out _);
        if (hello.Contains("\\"frame\\"")) throw new Exception("unexpected frame cap: " + hello);
        var r1 = s1.HandleLine("{\\"op\\":\\"reset\\",\\"seed\\":1}", out _);
        var r2 = s2.HandleLine("{\\"op\\":\\"reset\\",\\"seed\\":1}", out _);
        if (r1 != r2) throw new Exception("non-canonical hash: " + r1 + " vs " + r2);
        var fr = s1.HandleLine("{\\"op\\":\\"frame\\",\\"out_dir\\":\\"x\\"}", out _);
        if (!fr.Contains("\\"unsupported\\"")) throw new Exception("expected unsupported frame: " + fr);
        return 0;
    }
}
`);
    const res = runCmd('dotnet', ['run', '--project', csproj, '-c', 'Release']);
    assert.equal(res.status, 0, `${res.stdout}\n${res.stderr}`);
  });

  it('compiles DogSim.h, DogReconcile.h, DogCapture.h, and DogBridge.h under C++20 /W4 /WX with ue-shim and executes bridge E2E', () => {
    const compiler = findCppCompiler();
    assert.ok(compiler, 'C++20 compiler required');
    const dir = makeCaseDir('cpp-bridge');
    const cppPath = join(dir, 'probe.cpp');
    const exePath = join(dir, process.platform === 'win32' ? 'probe.exe' : 'probe');
    const shimDir = resolve(REPO_ROOT, 'dog-fold/cpp/ue-shim');
    const ueDir = resolve(REPO_ROOT, 'dog-fold/cpp/ue');
    writeFileSync(cppPath, `#include <iostream>
#include <string>
#include "CoreMinimal.h"
#include "DogSim.h"
#include "DogReconcile.h"
#include "DogCapture.h"
#include "DogBridge.h"

struct FProbeState { int32 V = 1; };
struct FProbeCmd {};
struct FProbeSim : TDogLinearSim<FProbeState, FProbeCmd>
{
    static constexpr int32 StepsPerSecond = 60;
    FProbeState Init(const FDogUnit&) const { return FProbeState{1}; }
    void Step(FProbeState&, TConstArrayView<FProbeCmd>, const FDogUnit&) const {}
};

static TDogBridgeSession<FProbeSim> MakeSession(bool bFlip)
{
    TDogGameBridgeAdapter<FProbeSim> A;
    A.GameId = "probe";
    A.GameVersion = "1";
    A.ResolveData = [](int32, const FDogJsonValue*) { return FDogUnit{}; };
    A.DecodeCommand = [](const FDogJsonValue&) { return FProbeCmd{}; };
    A.EncodeCommand = [](const FProbeCmd&) { return FDogJsonValue::MakeObject(); };
    A.EncodeState = [bFlip](const FProbeState& S) {
        FDogJsonValue O = FDogJsonValue::MakeObject();
        if (bFlip) { O.Set("z", FDogJsonValue::MakeInt(2)); O.Set("a", FDogJsonValue::MakeInt(S.V)); }
        else { O.Set("a", FDogJsonValue::MakeInt(S.V)); O.Set("z", FDogJsonValue::MakeInt(2)); }
        return O;
    };
    A.DecodeState = [](const FDogJsonValue&) { return FProbeState{1}; };
    return TDogBridgeSession<FProbeSim>(std::move(A));
}

int main()
{
    auto S1 = MakeSession(false);
    auto S2 = MakeSession(true);
    bool bClose = false;
    const std::string Hello = S1.HandleLine("{\\"op\\":\\"hello\\"}", bClose);
    if (Hello.find("\\"frame\\"") != std::string::npos) return 1;
    const std::string R1 = S1.HandleLine("{\\"op\\":\\"reset\\",\\"seed\\":1}", bClose);
    const std::string R2 = S2.HandleLine("{\\"op\\":\\"reset\\",\\"seed\\":1}", bClose);
    if (R1 != R2) return 2;
    const std::string Fr = S1.HandleLine("{\\"op\\":\\"frame\\",\\"out_dir\\":\\"x\\"}", bClose);
    if (Fr.find("\\"unsupported\\"") == std::string::npos) return 3;
    return 0;
}
`);
    if (compiler.kind === 'msvc') {
      const batPath = join(dir, 'build.cmd');
      writeFileSync(batPath, `@echo off\r\ncall "${compiler.vcvars}" >nul\r\ncl /nologo /std:c++20 /EHsc /W4 /WX /I"${shimDir}" /I"${ueDir}" "${cppPath}" /Fe:"${exePath}" ws2_32.lib\r\n`);
      const buildRes = runCmd('cmd.exe', ['/d', '/c', batPath], { cwd: dir });
      assert.equal(buildRes.status, 0, `${buildRes.stdout}\n${buildRes.stderr}`);
    } else {
      const buildRes = runCmd(compiler.cmd, ['-std=c++20', '-Wall', '-Wextra', '-Werror', `-I${shimDir}`, `-I${ueDir}`, cppPath, '-o', exePath], { cwd: dir });
      assert.equal(buildRes.status, 0, `${buildRes.stdout}\n${buildRes.stderr}`);
    }
    const runRes = runCmd(exePath, [], { cwd: dir });
    assert.equal(runRes.status, 0, `${runRes.stdout}\n${runRes.stderr}`);
  });

  it('compiles DogView.h and verifies UE frame PNG files, crop, hidden keys, layer passes, and fail-closed frame source behavior', () => {
    const compiler = findCppCompiler();
    assert.ok(compiler, 'C++20 compiler required');
    const dir = makeCaseDir('cpp-view');
    const cppPath = join(dir, 'view_probe.cpp');
    const exePath = join(dir, process.platform === 'win32' ? 'view_probe.exe' : 'view_probe');
    const shimDir = resolve(REPO_ROOT, 'dog-fold/cpp/ue-shim');
    const ueDir = resolve(REPO_ROOT, 'dog-fold/cpp/ue');
    writeFileSync(cppPath, `#include <filesystem>
#include <iostream>
#include <string>
#include "CoreMinimal.h"
#include "DogSim.h"
#include "DogReconcile.h"
#include "DogCapture.h"
#include "DogBridge.h"
#include "DogView.h"

struct FProbeState { int32 V = 1; };
struct FProbeCmd {};
struct FProbeSim : TDogLinearSim<FProbeState, FProbeCmd>
{
    static constexpr int32 StepsPerSecond = 60;
    FProbeState Init(const FDogUnit&) const { return FProbeState{1}; }
    void Step(FProbeState&, TConstArrayView<FProbeCmd>, const FDogUnit&) const {}
};

static TDogGameBridgeAdapter<FProbeSim> MakeAdapter()
{
    TDogGameBridgeAdapter<FProbeSim> A;
    A.GameId = "probe";
    A.GameVersion = "1";
    A.ResolveData = [](int32, const FDogJsonValue*) { return FDogUnit{}; };
    A.DecodeCommand = [](const FDogJsonValue&) { return FProbeCmd{}; };
    A.EncodeCommand = [](const FProbeCmd&) { return FDogJsonValue::MakeObject(); };
    A.EncodeState = [](const FProbeState& S) {
        FDogJsonValue O = FDogJsonValue::MakeObject();
        O.Set("v", FDogJsonValue::MakeInt(S.V));
        return O;
    };
    A.DecodeState = [](const FDogJsonValue&) { return FProbeState{1}; };
    return A;
}

int main()
{
    {
        TDogPlayerBridge<FProbeSim> NoSource(MakeAdapter());
        bool Close = false;
        NoSource.HandleLine("{\\"op\\":\\"reset\\",\\"seed\\":1}", Close);
        const std::string NoCap = NoSource.HandleLine("{\\"op\\":\\"hello\\"}", Close);
        if (NoCap.find("\\"frame\\"") != std::string::npos) return 1;
        const std::string Missing = NoSource.HandleLine("{\\"op\\":\\"frame\\",\\"out_dir\\":\\"missing\\",\\"layers\\":[\\"color\\"]}", Close);
        if (Missing.find("\\"unsupported\\"") == std::string::npos) return 9;
    }

    TDogPlayerBridge<FProbeSim> Bridge(MakeAdapter());
    bool Hidden = false;
    int HideCalls = 0;
    int ShowCalls = 0;
    Bridge.HiddenKeys.Register("debug", [&Hidden, &HideCalls, &ShowCalls](bool bHide) {
        Hidden = bHide;
        if (bHide) ++HideCalls;
        else ++ShowCalls;
    });
    int ColorPasses = 0;
    int DepthPasses = 0;
    Bridge.FrameSource = [&ColorPasses, &DepthPasses](const FDogCaptureRequest& Req, EDogCaptureLayer Layer, FDogFrame& Out) {
        if (Layer == EDogCaptureLayer::Color) ++ColorPasses;
        if (Layer == EDogCaptureLayer::Depth) ++DepthPasses;
        Out.Width = Req.Width;
        Out.Height = Req.Height;
        Out.Pixels.SetNumUninitialized(Req.Width * Req.Height);
        for (int32 Y = 0; Y < Req.Height; ++Y)
        {
            for (int32 X = 0; X < Req.Width; ++X)
            {
                Out.Pixels[Y * Req.Width + X] = FColor{static_cast<uint8>(X), static_cast<uint8>(Y), static_cast<uint8>(Layer == EDogCaptureLayer::Depth ? 7 : 3), 255};
            }
        }
        return true;
    };
    bool Close = false;
    const std::string Reset = Bridge.HandleLine("{\\"op\\":\\"reset\\",\\"seed\\":1}", Close);
    if (Reset.find("\\"ok\\":true") == std::string::npos) return 2;
    const std::string Frame = Bridge.HandleLine("{\\"op\\":\\"frame\\",\\"out_dir\\":\\"frames\\",\\"width\\":4,\\"height\\":4,\\"layers\\":[\\"color\\",\\"depth\\"],\\"hidden_ids\\":[\\"debug\\"],\\"crop\\":{\\"x\\":1,\\"y\\":1,\\"width\\":2,\\"height\\":2}}", Close);
    if (Frame.find("\\"ok\\":true") == std::string::npos)
    {
        std::cerr << Frame;
        return 3;
    }
    if (Hidden || HideCalls != 1 || ShowCalls != 1) return 4;
    if (ColorPasses != 1 || DepthPasses != 1) return 5;
    if (!std::filesystem::exists(std::filesystem::path("frames") / "color.png")) return 6;
    if (!std::filesystem::exists(std::filesystem::path("frames") / "depth.png")) return 7;
    if (!std::filesystem::exists(std::filesystem::path("frames") / "manifest.json")) return 8;
    return 0;
}
`);
    if (compiler.kind === 'msvc') {
      const batPath = join(dir, 'build.cmd');
      writeFileSync(batPath, `@echo off\r\ncall "${compiler.vcvars}" >nul\r\ncl /nologo /std:c++20 /EHsc /W4 /WX /I"${shimDir}" /I"${ueDir}" "${cppPath}" /Fe:"${exePath}" ws2_32.lib\r\n`);
      const buildRes = runCmd('cmd.exe', ['/d', '/c', batPath], { cwd: dir });
      assert.equal(buildRes.status, 0, `${buildRes.stdout}\n${buildRes.stderr}`);
    } else {
      const buildRes = runCmd(compiler.cmd, ['-std=c++20', '-Wall', '-Wextra', '-Werror', `-I${shimDir}`, `-I${ueDir}`, cppPath, '-o', exePath], { cwd: dir });
      assert.equal(buildRes.status, 0, `${buildRes.stdout}\n${buildRes.stderr}`);
    }
    const runRes = runCmd(exePath, [], { cwd: dir });
    assert.equal(runRes.status, 0, `${runRes.stdout}\n${runRes.stderr}`);
    const manifest = JSON.parse(readFileSync(join(dir, 'frames', 'manifest.json'), 'utf8'));
    assert.equal(manifest.width, 2);
    assert.equal(manifest.height, 2);
    assert.deepEqual(manifest.layers, ['color', 'depth']);
    assert.deepEqual(manifest.hidden_keys, ['debug']);
    assert.equal(typeof manifest.files.color, 'string');
    assert.equal(typeof manifest.files.depth, 'string');
    for (const [name, blue] of [['color.png', 3], ['depth.png', 7]]) {
      const png = decodePng(readFileSync(join(dir, 'frames', name)));
      assert.equal(png.width, 2);
      assert.equal(png.height, 2);
      assert.equal(png.raw.length, 2 * (1 + 2 * 4));
      for (let y = 0; y < 2; y++) {
        const row = y * 9;
        assert.equal(png.raw[row], 0);
        for (let x = 0; x < 2; x++) {
          const at = row + 1 + x * 4;
          assert.deepEqual([...png.raw.subarray(at, at + 4)], [x + 1, y + 1, blue, 255]);
        }
      }
    }
  });
});

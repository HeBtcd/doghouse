import { after, describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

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
    const root = 'C:/Program Files/Microsoft Visual Studio';
    if (existsSync(root)) {
      for (const version of readdirSync(root)) {
        for (const edition of readdirSync(join(root, version))) {
          const vcvars = join(root, version, edition, 'VC/Auxiliary/Build/vcvars64.bat');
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
});

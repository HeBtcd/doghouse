import { after, describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const TEST_DIR = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(TEST_DIR, '..');
const TSX_CLI = resolve(REPO_ROOT, 'node_modules/tsx/dist/cli.mjs');
const tmpRoot = mkdtempSync(join(tmpdir(), 'doghouse-oracle-'));

after(() => rmSync(tmpRoot, { recursive: true, force: true }));

function runCmd(cmd, args, { cwd = REPO_ROOT } = {}) {
  const res = spawnSync(cmd, args, { cwd, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 });
  assert.ifError(res.error);
  return res;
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

function canonReconciler(trace) {
  return trace.map((step) => ({
    ...step,
    effects: [...step.effects].map((effect) => JSON.stringify(effect)).sort().map((x) => JSON.parse(x)),
  }));
}

function compareEngineProbe(oracle, probe, language) {
  assert.deepEqual(probe.logTrace, oracle.logTrace.full, `${language} log`);
  assert.deepEqual(canonReconciler(probe.reconcilerTrace), canonReconciler(oracle.reconcilerTrace), `${language} reconciler`);
  assert.deepEqual(probe.synctestTrace, {
    direct200: oracle.synctestTrace.direct200,
    seek137: oracle.synctestTrace.seek137,
    seek70: oracle.synctestTrace.seek70,
  }, `${language} synctest`);
}

describe('Lean dog-core oracle cross-language differential', () => {
  it('builds the Lean oracle and matches TS, C#, and C++ deterministic probes', () => {
    const proofsDir = resolve(REPO_ROOT, 'dog-fold/proofs');
    const build = runCmd('lake', ['build', 'dog-core-oracle'], { cwd: proofsDir });
    assert.equal(build.status, 0, `${build.stdout}\n${build.stderr}`);
    const oracleExe = join(proofsDir, '.lake/build/bin/dog-core-oracle.exe');
    const oracleRun = runCmd(oracleExe, [], { cwd: proofsDir });
    assert.equal(oracleRun.status, 0, `${oracleRun.stdout}\n${oracleRun.stderr}`);
    const oracle = JSON.parse(oracleRun.stdout);
    assert.equal(oracle.schema, 'dog-core-oracle-v1');
    assert.equal(oracle.chunkSize, 64);
    assert.equal(oracle.synctestTrace.syncMidOk, true);
    assert.equal(oracle.synctestTrace.syncStridedOk, true);

    const tsRun = runCmd(process.execPath, [TSX_CLI, join(TEST_DIR, 'oracle-probe.ts')]);
    assert.equal(tsRun.status, 0, `${tsRun.stdout}\n${tsRun.stderr}`);
    const tsProbe = JSON.parse(tsRun.stdout);
    assert.deepEqual(tsProbe.synctestTrace, {
      direct200: oracle.synctestTrace.direct200,
      seek137: oracle.synctestTrace.seek137,
      seek70: oracle.synctestTrace.seek70,
    }, 'TS protocol checkpoint seek');

    const csDir = join(tmpRoot, 'cs-oracle');
    mkdirSync(csDir, { recursive: true });
    const unityDir = resolve(REPO_ROOT, 'dog-fold/csharp/unity');
    const csproj = join(csDir, 'OracleProbe.csproj');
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
    <Compile Include="${join(unityDir, 'Dog.Sim.cs')}" Link="Dog.Sim.cs" />
    <Compile Include="${join(unityDir, 'Dog.Reconcile.cs')}" Link="Dog.Reconcile.cs" />
    <Compile Include="${join(TEST_DIR, 'oracle-probe.cs')}" Link="oracle-probe.cs" />
  </ItemGroup>
</Project>
`);
    const csRun = runCmd('dotnet', ['run', '--project', csproj, '-c', 'Release'], { cwd: csDir });
    assert.equal(csRun.status, 0, `${csRun.stdout}\n${csRun.stderr}`);
    compareEngineProbe(oracle, JSON.parse(csRun.stdout.trim().split(/\r?\n/).at(-1)), 'C#');

    const compiler = findCppCompiler();
    assert.ok(compiler, 'C++20 compiler required');
    const cppDir = join(tmpRoot, 'cpp-oracle');
    mkdirSync(cppDir, { recursive: true });
    const cppPath = resolve(TEST_DIR, 'oracle-probe.cpp');
    const exePath = join(cppDir, process.platform === 'win32' ? 'oracle_probe.exe' : 'oracle_probe');
    const shimDir = resolve(REPO_ROOT, 'dog-fold/cpp/ue-shim');
    const ueDir = resolve(REPO_ROOT, 'dog-fold/cpp/ue');
    if (compiler.kind === 'msvc') {
      const batPath = join(cppDir, 'build.cmd');
      writeFileSync(batPath, `@echo off\r\ncall "${compiler.vcvars}" >nul\r\ncl /nologo /std:c++20 /EHsc /W4 /WX /I"${shimDir}" /I"${ueDir}" "${cppPath}" /Fe:"${exePath}"\r\n`);
      const compile = runCmd('cmd.exe', ['/d', '/c', batPath], { cwd: cppDir });
      assert.equal(compile.status, 0, `${compile.stdout}\n${compile.stderr}`);
    } else {
      const compile = runCmd(compiler.cmd, ['-std=c++20', '-Wall', '-Wextra', '-Werror', `-I${shimDir}`, `-I${ueDir}`, cppPath, '-o', exePath], { cwd: cppDir });
      assert.equal(compile.status, 0, `${compile.stdout}\n${compile.stderr}`);
    }
    const cppRun = runCmd(exePath, [], { cwd: cppDir });
    assert.equal(cppRun.status, 0, `${cppRun.stdout}\n${cppRun.stderr}`);
    compareEngineProbe(oracle, JSON.parse(cppRun.stdout), 'C++');
  });
});

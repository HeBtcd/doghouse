import { existsSync, readFileSync, unlinkSync } from "node:fs";
import { parseArgs } from "node:util";
import {
  DEFAULT_TOL_ABS,
  DEFAULT_TOL_REL,
  check,
  diffValues,
  formatFailures,
  isValidTolerance,
  mergeTrees,
  parseStateTree,
  skeleton,
  snapshotValue,
  validateTree,
} from "./assay.ts";
import type { StateTree, Tolerance } from "./assay.ts";

class InputReader {
  private stdinUsed = false;

  readJson(filePath: string): unknown {
    let text: string;
    if (filePath === "-") {
      if (this.stdinUsed) {
        throw new Error("stdin `-` cannot be read more than once in a single invocation");
      }
      this.stdinUsed = true;
      text = readFileSync(0, "utf8");
    } else {
      try {
        text = readFileSync(filePath, "utf8");
      } catch (err) {
        throw new Error(`read ${filePath}: ${err instanceof Error ? err.message : String(err)}`);
      }
    }
    try {
      return JSON.parse(text);
    } catch (err) {
      throw new Error(`parse ${filePath}: ${err instanceof Error ? err.message : String(err)}`);
    }
  }

  readTree(filePath: string): StateTree {
    const raw = this.readJson(filePath);
    try {
      return parseStateTree(raw);
    } catch (err) {
      throw new Error(`parse ${filePath}: ${err instanceof Error ? err.message : String(err)}`);
    }
  }
}

function parseNumberFlag(raw: string | undefined, name: string): number | undefined {
  if (raw === undefined) return undefined;
  const val = Number(raw);
  if (raw.trim() === "" || Number.isNaN(val)) {
    throw new Error(`invalid value for --${name}: ${raw}`);
  }
  return val;
}

function optionalTolerance(
  absRaw: string | undefined,
  relRaw: string | undefined,
  label: string,
): Tolerance | undefined {
  const abs = parseNumberFlag(absRaw, `${label}-abs`);
  const rel = parseNumberFlag(relRaw, `${label}-rel`);
  if (abs === undefined && rel === undefined) return undefined;
  const tol: Tolerance = { abs: abs ?? 0, rel: rel ?? 0 };
  if (!isValidTolerance(tol)) {
    throw new Error(`${label} must have finite non-negative abs and rel`);
  }
  return tol;
}

function requiredTolerance(
  absRaw: string | undefined,
  relRaw: string | undefined,
  defaultAbs: number,
  defaultRel: number,
  label: string,
): Tolerance {
  const abs = parseNumberFlag(absRaw, `${label}-abs`) ?? defaultAbs;
  const rel = parseNumberFlag(relRaw, `${label}-rel`) ?? defaultRel;
  const tol: Tolerance = { abs, rel };
  if (!isValidTolerance(tol)) {
    throw new Error(`${label} must have finite non-negative abs and rel`);
  }
  return tol;
}

function loadMerged(reader: InputReader, paths: string[], prefix: boolean): StateTree {
  const trees = paths.map((p) => reader.readTree(p));
  if (trees.length === 1 && !prefix) {
    const tree = trees[0];
    const errs = validateTree(tree);
    if (errs.length > 0) {
      throw new Error(`invalid state tree: ${errs.join("; ")}`);
    }
    return tree;
  }
  const res = mergeTrees(trees, prefix || trees.length > 1);
  if (!res.ok) {
    throw new Error(`invalid state tree(s): ${res.errors.join("; ")}`);
  }
  return res.tree;
}

function normalizeFlagArgv(argv: string[]): string[] {
  
  const numericFlags = new Set(["--noise-abs", "--noise-rel", "--tol-abs", "--tol-rel"]);
  const out: string[] = [];
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (numericFlags.has(a) && i + 1 < argv.length) {
      out.push(`${a}=${argv[i + 1]}`);
      i++;
    } else {
      out.push(a);
    }
  }
  return out;
}

function usage(): string {
  return [
    "Usage: assay <COMMAND>",
    "",
    "Commands:",
    "  diff      <A> <B> [--source S] [--noise-abs N] [--noise-rel N] [--collapse-unchanged]",
    "  snapshot  <FILE> [--source S]",
    "  merge     <TREES>... [--prefix]",
    "  validate  <TREES>...",
    "  skeleton  <TREES>... [--prefix]",
    "  check     <ATTEST> <TREES>... [--prefix] [--tol-abs N] [--tol-rel N] [--noise-abs N] [--noise-rel N]",
    "  hook      <ATTEST> <TREES>... [--prefix] [--tol-abs N] [--tol-rel N] [--noise-abs N] [--noise-rel N] [--clean]",
  ].join("\n");
}

function run(argv: string[]): number {
  if (argv.length === 0 || argv[0] === "-h" || argv[0] === "--help") {
    console.log(usage());
    return 0;
  }

  const [sub, ...rest] = argv;
  if (rest.includes("-h") || rest.includes("--help")) {
    console.log(usage());
    return 0;
  }

  const normalized = normalizeFlagArgv(rest);
  const reader = new InputReader();

  switch (sub) {
    case "diff": {
      const { values, positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {
          source: { type: "string" },
          "noise-abs": { type: "string" },
          "noise-rel": { type: "string" },
          "collapse-unchanged": { type: "boolean", default: false },
        },
      });
      if (positionals.length !== 2) throw new Error("diff requires <A> <B>");
      const noise = optionalTolerance(values["noise-abs"], values["noise-rel"], "noise");
      const va = reader.readJson(positionals[0]);
      const vb = reader.readJson(positionals[1]);
      const tree = diffValues(va, vb, {
        source: values.source,
        noise,
        collapseUnchanged: values["collapse-unchanged"],
      });
      console.log(JSON.stringify(tree, null, 2));
      return 0;
    }

    case "snapshot": {
      const { values, positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {
          source: { type: "string" },
        },
      });
      if (positionals.length !== 1) throw new Error("snapshot requires <FILE>");
      const v = reader.readJson(positionals[0]);
      console.log(JSON.stringify(snapshotValue(v, values.source), null, 2));
      return 0;
    }

    case "merge": {
      const { values, positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {
          prefix: { type: "boolean", default: false },
        },
      });
      if (positionals.length < 1) throw new Error("merge requires at least one <TREE>");
      console.log(JSON.stringify(loadMerged(reader, positionals, values.prefix), null, 2));
      return 0;
    }

    case "validate": {
      const { positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {},
      });
      if (positionals.length < 1) throw new Error("validate requires at least one <TREE>");
      const allErrors: string[] = [];
      for (const p of positionals) {
        const tree = reader.readTree(p);
        for (const err of validateTree(tree)) {
          allErrors.push(`${p}: ${err}`);
        }
      }
      if (allErrors.length === 0) return 0;
      for (const err of allErrors) console.error(`assay: ${err}`);
      return 1;
    }

    case "skeleton": {
      const { values, positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {
          prefix: { type: "boolean", default: false },
        },
      });
      if (positionals.length < 1) throw new Error("skeleton requires at least one <TREE>");
      const merged = loadMerged(reader, positionals, values.prefix);
      console.log(JSON.stringify(skeleton(merged), null, 2));
      return 0;
    }

    case "check": {
      const { values, positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {
          prefix: { type: "boolean", default: false },
          "tol-abs": { type: "string" },
          "tol-rel": { type: "string" },
          "noise-abs": { type: "string" },
          "noise-rel": { type: "string" },
        },
      });
      if (positionals.length < 2) throw new Error("check requires <ATTEST> <TREES>...");
      const [attestPath, ...treePaths] = positionals;
      const tol = requiredTolerance(
        values["tol-abs"],
        values["tol-rel"],
        DEFAULT_TOL_ABS,
        DEFAULT_TOL_REL,
        "tolerance",
      );
      const fallbackNoise = optionalTolerance(values["noise-abs"], values["noise-rel"], "noise");
      const attest = reader.readJson(attestPath);
      const merged = loadMerged(reader, treePaths, values.prefix);
      const v = check(attest, merged, { tol, fallbackNoise });
      console.log(JSON.stringify(v, null, 2));
      return v.ok ? 0 : 1;
    }

    case "hook": {
      const { values, positionals } = parseArgs({
        args: normalized,
        allowPositionals: true,
        options: {
          prefix: { type: "boolean", default: false },
          "tol-abs": { type: "string" },
          "tol-rel": { type: "string" },
          "noise-abs": { type: "string" },
          "noise-rel": { type: "string" },
          clean: { type: "boolean", default: false },
        },
      });
      if (positionals.length < 2) throw new Error("hook requires <ATTEST> <TREES>...");
      const [attestPath, ...treePaths] = positionals;
      const tol = requiredTolerance(
        values["tol-abs"],
        values["tol-rel"],
        DEFAULT_TOL_ABS,
        DEFAULT_TOL_REL,
        "tolerance",
      );
      const fallbackNoise = optionalTolerance(values["noise-abs"], values["noise-rel"], "noise");
      const isStdin = attestPath === "-";
      if (!isStdin && !existsSync(attestPath)) {
        console.error(`assay: missing attestation ${attestPath}; generate slots with \`assay skeleton ...\``);
        return 2;
      }
      const attest = reader.readJson(attestPath);
      const merged = loadMerged(reader, treePaths, values.prefix);
      const v = check(attest, merged, { tol, fallbackNoise });
      if (v.ok) {
        if (values.clean && !isStdin) {
          try {
            unlinkSync(attestPath);
          } catch (err) {
            throw new Error(`remove ${attestPath}: ${err instanceof Error ? err.message : String(err)}`);
          }
        }
        console.log(JSON.stringify(v, null, 2));
        return 0;
      }
      console.error(formatFailures(v));
      return 2;
    }

    default:
      throw new Error(`unknown subcommand \`${sub}\``);
  }
}

try {
  process.exitCode = run(process.argv.slice(2));
} catch (err) {
  console.error(`assay: ${err instanceof Error ? err.message : String(err)}`);
  process.exitCode = 2;
}

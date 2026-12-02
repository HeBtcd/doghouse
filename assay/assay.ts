export const DEFAULT_TOL_ABS = 1e-6;
export const DEFAULT_TOL_REL = 0.05;

export interface Tolerance {
  abs: number;
  rel: number;
}

export const TOLERANCE_EXACT: Tolerance = { abs: 0, rel: 0 };
export const TOLERANCE_DEFAULT_CHECK: Tolerance = {
  abs: DEFAULT_TOL_ABS,
  rel: DEFAULT_TOL_REL,
};

export interface Leaf {
  id: string;
  node?: boolean;
  a?: unknown;
  b?: unknown;
  value?: unknown;
  delta?: number;
  rel_delta?: number;
  noise?: Tolerance;
  meta?: Record<string, unknown>;
}

export interface StateTree {
  source?: string;
  noise?: Tolerance;
  leaves: Leaf[];
  meta?: Record<string, unknown>;
}

export interface Contradiction {
  leaf: string;
  claimed: unknown;
  measured: unknown;
  reason: string;
}

export interface IndexedLeaf {
  leaf: unknown;
  index: number;
}

export interface InvalidClaim {
  leaf: unknown;
  index?: number;
  error: string;
}

export interface Verdict {
  ok: boolean;
  unvisited: string[];
  contradicted: Contradiction[];
  unknown: IndexedLeaf[];
  duplicate: IndexedLeaf[];
  invalid: InvalidClaim[];
}

export interface DiffOptions {
  source?: string;
  noise?: Tolerance;
  collapseUnchanged?: boolean;
}

export interface CheckOptions {
  tol: Tolerance;
  fallbackNoise?: Tolerance;
}

export const DEFAULT_CHECK_OPTIONS: CheckOptions = {
  tol: TOLERANCE_DEFAULT_CHECK,
};

const STATE_TREE_KEYS = new Set(["source", "noise", "leaves", "meta"]);
const LEAF_KEYS = new Set([
  "id",
  "node",
  "a",
  "b",
  "value",
  "delta",
  "rel_delta",
  "noise",
  "meta",
]);
const TOLERANCE_KEYS = new Set(["abs", "rel"]);

function isPlainObject(v: unknown): v is Record<string, unknown> {
  return typeof v === "object" && v !== null && !Array.isArray(v);
}

function hasOwn(obj: object, key: string): boolean {
  return Object.prototype.hasOwnProperty.call(obj, key);
}

export function escapePointer(seg: string): string {
  return seg.replace(/~/g, '~0').replace(/\//g, '~1');
}

function cmpStr(a: string, b: string): number {
  return a < b ? -1 : a > b ? 1 : 0;
}

export function isValidTolerance(tol: Tolerance): boolean {
  return (
    typeof tol.abs === "number" &&
    Number.isFinite(tol.abs) &&
    tol.abs >= 0 &&
    typeof tol.rel === "number" &&
    Number.isFinite(tol.rel) &&
    tol.rel >= 0
  );
}

export function toleranceThreshold(tol: Tolerance, reference: number): number {
  return Math.max(tol.abs, tol.rel * Math.abs(reference));
}

function parseRawTolerance(raw: unknown, ctx: string): Tolerance {
  if (!isPlainObject(raw)) {
    throw new Error(`${ctx} must be an object`);
  }
  for (const k of Object.keys(raw).sort(cmpStr)) {
    if (!TOLERANCE_KEYS.has(k)) {
      throw new Error(`unknown field \`${k}\` in ${ctx}`);
    }
  }
  const absVal = hasOwn(raw, "abs") ? raw.abs : 0;
  const relVal = hasOwn(raw, "rel") ? raw.rel : 0;
  if (typeof absVal !== "number") {
    throw new Error(`${ctx}.abs must be a number`);
  }
  if (typeof relVal !== "number") {
    throw new Error(`${ctx}.rel must be a number`);
  }
  return { abs: absVal, rel: relVal };
}

export function parseStateTree(raw: unknown): StateTree {
  if (!isPlainObject(raw)) {
    throw new Error("state tree must be a JSON object");
  }
  for (const k of Object.keys(raw).sort(cmpStr)) {
    if (!STATE_TREE_KEYS.has(k)) {
      throw new Error(`unknown field \`${k}\`, expected one of \`source\`, \`noise\`, \`leaves\`, \`meta\``);
    }
  }
  const tree: StateTree = { leaves: [] };
  if (hasOwn(raw, "source") && raw.source !== undefined) {
    if (typeof raw.source !== "string") {
      throw new Error("state tree `source` must be a string");
    }
    tree.source = raw.source;
  }
  if (hasOwn(raw, "noise") && raw.noise !== undefined) {
    tree.noise = parseRawTolerance(raw.noise, "tree.noise");
  }
  if (hasOwn(raw, "meta") && raw.meta !== undefined) {
    if (!isPlainObject(raw.meta)) {
      throw new Error("state tree `meta` must be an object");
    }
    tree.meta = raw.meta;
  }
  if (hasOwn(raw, "leaves") && raw.leaves !== undefined) {
    if (!Array.isArray(raw.leaves)) {
      throw new Error("state tree `leaves` must be an array");
    }
    tree.leaves = raw.leaves.map((item, idx) => {
      if (!isPlainObject(item)) {
        throw new Error(`leaves[${idx}] must be an object`);
      }
      for (const k of Object.keys(item).sort(cmpStr)) {
        if (!LEAF_KEYS.has(k)) {
          throw new Error(`unknown field \`${k}\` in leaves[${idx}]`);
        }
      }
      if (typeof item.id !== "string") {
        throw new Error(`leaves[${idx}] missing string field \`id\``);
      }
      const leaf: Leaf = { id: item.id };
      if (hasOwn(item, "node") && item.node !== undefined) {
        if (typeof item.node !== "boolean") {
          throw new Error(`leaves[${idx}].node must be a boolean`);
        }
        if (item.node) leaf.node = true;
      }
      if (hasOwn(item, "a")) leaf.a = item.a;
      if (hasOwn(item, "b")) leaf.b = item.b;
      if (hasOwn(item, "value")) leaf.value = item.value;
      if (hasOwn(item, "delta") && item.delta !== undefined) {
        if (typeof item.delta !== "number") {
          throw new Error(`leaves[${idx}].delta must be a number`);
        }
        leaf.delta = item.delta;
      }
      if (hasOwn(item, "rel_delta") && item.rel_delta !== undefined) {
        if (typeof item.rel_delta !== "number") {
          throw new Error(`leaves[${idx}].rel_delta must be a number`);
        }
        leaf.rel_delta = item.rel_delta;
      }
      if (hasOwn(item, "noise") && item.noise !== undefined) {
        leaf.noise = parseRawTolerance(item.noise, `leaves[${idx}].noise`);
      }
      if (hasOwn(item, "meta") && item.meta !== undefined) {
        if (!isPlainObject(item.meta)) {
          throw new Error(`leaves[${idx}].meta must be an object`);
        }
        leaf.meta = item.meta;
      }
      return leaf;
    });
  }
  return tree;
}

export function valuesEqual(a: unknown, b: unknown, tol: Tolerance): boolean {
  if (typeof a === "number" && typeof b === "number") {
    if (!Number.isFinite(a) || !Number.isFinite(b)) return false;
    if (tol.abs === 0 && tol.rel === 0 && a === b) return true;
    return Math.abs(a - b) <= toleranceThreshold(tol, Math.max(Math.abs(a), Math.abs(b)));
  }
  if (Array.isArray(a) && Array.isArray(b)) {
    return a.length === b.length && a.every((x, i) => valuesEqual(x, b[i], tol));
  }
  if (isPlainObject(a) && isPlainObject(b)) {
    const ka = Object.keys(a);
    const kb = Object.keys(b);
    return (
      ka.length === kb.length &&
      ka.every((k) => hasOwn(b, k) && valuesEqual(a[k], b[k], tol))
    );
  }
  return a === b;
}

function checkValueNumbersFinite(val: unknown, field: string, id: string, errors: string[]): void {
  if (typeof val === "number") {
    if (!Number.isFinite(val)) {
      errors.push(`leaf \`${id}\` ${field} contains non-finite number`);
    }
    return;
  }
  if (Array.isArray(val)) {
    for (const item of val) checkValueNumbersFinite(item, field, id, errors);
    return;
  }
  if (isPlainObject(val)) {
    for (const k of Object.keys(val)) checkValueNumbersFinite(val[k], field, id, errors);
  }
}

export function validateTree(tree: StateTree): string[] {
  const errors: string[] = [];
  if (tree.noise !== undefined && !isValidTolerance(tree.noise)) {
    errors.push("tree noise must have finite non-negative abs and rel");
  }
  const seen = new Set<string>();
  tree.leaves.forEach((leaf, idx) => {
    const label = leaf.id.length === 0 ? `leaves[${idx}]` : leaf.id;
    if (leaf.id.length === 0) {
      errors.push(`leaves[${idx}] has empty id`);
    } else if (seen.has(leaf.id)) {
      errors.push(`duplicate leaf id \`${leaf.id}\``);
    } else {
      seen.add(leaf.id);
    }

    const hasA = hasOwn(leaf, "a") && leaf.a !== undefined;
    const hasB = hasOwn(leaf, "b") && leaf.b !== undefined;
    const hasVal = hasOwn(leaf, "value") && leaf.value !== undefined;

    if (leaf.node) {
      if (hasA || hasB || hasVal || leaf.delta !== undefined || leaf.rel_delta !== undefined) {
        errors.push(`node leaf \`${label}\` must not carry a, b, value, delta, or rel_delta`);
      }
    } else if (hasVal && (hasA || hasB)) {
      errors.push(`leaf \`${label}\` cannot carry \`value\` alongside \`a\` or \`b\``);
    }

    if (leaf.delta !== undefined && !Number.isFinite(leaf.delta)) {
      errors.push(`leaf \`${label}\` delta must be finite`);
    }
    if (leaf.rel_delta !== undefined && !Number.isFinite(leaf.rel_delta)) {
      errors.push(`leaf \`${label}\` rel_delta must be finite`);
    }
    if (leaf.noise !== undefined && !isValidTolerance(leaf.noise)) {
      errors.push(`leaf \`${label}\` noise must have finite non-negative abs and rel`);
    }
    if (hasA) checkValueNumbersFinite(leaf.a, "a", label, errors);
    if (hasB) checkValueNumbersFinite(leaf.b, "b", label, errors);
    if (hasVal) checkValueNumbersFinite(leaf.value, "value", label, errors);
  });
  return errors;
}

export function leafIds(tree: StateTree): string[] {
  return tree.leaves.filter((l) => !l.node).map((l) => l.id);
}

export function prefixedTree(tree: StateTree): StateTree {
  if (!tree.source) {
    return { ...tree, leaves: tree.leaves.map((l) => ({ ...l })) };
  }
  const src = tree.source;
  return {
    ...tree,
    leaves: tree.leaves.map((l) => ({ ...l, id: `${src}:${l.id}` })),
  };
}

export function mergeTrees(
  trees: StateTree[],
  prefix: boolean,
): { ok: true; tree: StateTree } | { ok: false; errors: string[] } {
  const errors: string[] = [];
  trees.forEach((tree, idx) => {
    for (const e of validateTree(tree)) {
      errors.push(`tree[${idx}]: ${e}`);
    }
  });
  if (errors.length > 0) return { ok: false, errors };

  const leaves: Leaf[] = [];
  const seen = new Set<string>();
  for (const tree of trees) {
    const base = prefix ? prefixedTree(tree) : { ...tree, leaves: tree.leaves.map((l) => ({ ...l })) };
    for (const leaf of base.leaves) {
      if (leaf.noise === undefined && tree.noise !== undefined) {
        leaf.noise = tree.noise;
      }
      if (seen.has(leaf.id)) {
        errors.push(`duplicate leaf id \`${leaf.id}\` across merged trees`);
      } else {
        seen.add(leaf.id);
      }
      leaves.push(leaf);
    }
  }
  if (errors.length > 0) return { ok: false, errors };
  return { ok: true, tree: { leaves } };
}

export function escapePointerSegment(seg: string): string {
  return seg.replace(/~/g, "~0").replace(/\//g, "~1");
}

export function joinPointer(base: string, seg: string): string {
  return `${base}/${escapePointerSegment(seg)}`;
}

function leafId(path: string): string {
  return path.length === 0 ? "/" : path;
}

function makePairLeaf(path: string, a: unknown, b: unknown): Leaf {
  const leaf: Leaf = { id: leafId(path), a, b };
  if (typeof a === "number" && typeof b === "number" && Number.isFinite(a) && Number.isFinite(b)) {
    const d = b - a;
    leaf.delta = d === 0 ? 0 : d;
    if (Math.abs(a) > 1e-12) {
      leaf.rel_delta = d / Math.abs(a);
    } else if (d === 0) {
      leaf.rel_delta = 0;
    }
  }
  return leaf;
}

function walkDiff(
  path: string,
  a: unknown,
  b: unknown,
  opts: DiffOptions,
  tol: Tolerance,
  out: Leaf[],
): void {
  const bothNonEmptyObj = isPlainObject(a) && isPlainObject(b) && Object.keys(a).length > 0 && Object.keys(b).length > 0;
  const bothNonEmptyArr = Array.isArray(a) && Array.isArray(b) && a.length > 0 && b.length > 0;
  if (opts.collapseUnchanged && (bothNonEmptyObj || bothNonEmptyArr) && valuesEqual(a, b, tol)) {
    out.push(makePairLeaf(path, a, b));
    return;
  }

  if (bothNonEmptyObj) {
    const keys = Array.from(new Set([...Object.keys(a), ...Object.keys(b)])).sort(cmpStr);
    for (const k of keys) {
      const child = joinPointer(path, k);
      const inA = hasOwn(a, k);
      const inB = hasOwn(b, k);
      if (inA && inB) {
        walkDiff(child, a[k], b[k], opts, tol, out);
      } else if (inA) {
        out.push({ id: child, a: a[k] });
      } else if (inB) {
        out.push({ id: child, b: b[k] });
      }
    }
    return;
  }

  if (bothNonEmptyArr) {
    const maxLen = Math.max(a.length, b.length);
    for (let i = 0; i < maxLen; i++) {
      const child = joinPointer(path, String(i));
      const inA = i < a.length;
      const inB = i < b.length;
      if (inA && inB) {
        walkDiff(child, a[i], b[i], opts, tol, out);
      } else if (inA) {
        out.push({ id: child, a: a[i] });
      } else {
        out.push({ id: child, b: b[i] });
      }
    }
    return;
  }

  out.push(makePairLeaf(path, a, b));
}

export function diffValues(a: unknown, b: unknown, opts: DiffOptions = {}): StateTree {
  const leaves: Leaf[] = [];
  const tol = opts.noise ?? TOLERANCE_EXACT;
  walkDiff("", a, b, opts, tol, leaves);
  const tree: StateTree = { leaves };
  if (opts.source !== undefined) tree.source = opts.source;
  if (opts.noise !== undefined) tree.noise = opts.noise;
  return tree;
}

function walkSnapshot(path: string, v: unknown, out: Leaf[]): void {
  if (isPlainObject(v) && Object.keys(v).length > 0) {
    for (const k of Object.keys(v).sort(cmpStr)) {
      walkSnapshot(joinPointer(path, k), v[k], out);
    }
    return;
  }
  if (Array.isArray(v) && v.length > 0) {
    for (let i = 0; i < v.length; i++) {
      walkSnapshot(joinPointer(path, String(i)), v[i], out);
    }
    return;
  }
  out.push({ id: leafId(path), value: v });
}

export function snapshotValue(v: unknown, source?: string): StateTree {
  const leaves: Leaf[] = [];
  walkSnapshot("", v, leaves);
  const tree: StateTree = { leaves };
  if (source !== undefined) tree.source = source;
  return tree;
}

export function skeleton(tree: StateTree): { claims: Array<{ leaf: string }> } {
  return { claims: leafIds(tree).map((leaf) => ({ leaf })) };
}

export function skeletonMany(
  trees: StateTree[],
): { ok: true; value: { claims: Array<{ leaf: string }> } } | { ok: false; errors: string[] } {
  const merged = mergeTrees(trees, true);
  if (!merged.ok) return merged;
  return { ok: true, value: skeleton(merged.tree) };
}

type LeafState =
  | { kind: "same" }
  | { kind: "delta"; delta: number; relDelta: number | null }
  | { kind: "changed"; a: unknown; b: unknown }
  | { kind: "added"; b: unknown }
  | { kind: "removed"; a: unknown }
  | { kind: "observed"; value: unknown }
  | { kind: "absent" };

function classifyLeaf(leaf: Leaf, tree: StateTree, fallbackNoise?: Tolerance): LeafState {
  const effNoise = leaf.noise ?? tree.noise ?? fallbackNoise ?? TOLERANCE_EXACT;
  const hasA = hasOwn(leaf, "a") && leaf.a !== undefined;
  const hasB = hasOwn(leaf, "b") && leaf.b !== undefined;
  const hasVal = hasOwn(leaf, "value") && leaf.value !== undefined;

  if (hasA && hasB) {
    if (typeof leaf.a === "number" && typeof leaf.b === "number") {
      const effDelta = leaf.delta ?? leaf.b - leaf.a;
      let effRelDelta: number | null;
      if (leaf.rel_delta !== undefined) {
        effRelDelta = leaf.rel_delta;
      } else if (Math.abs(leaf.a) > 1e-12) {
        effRelDelta = effDelta / Math.abs(leaf.a);
      } else if (effDelta === 0) {
        effRelDelta = 0;
      } else {
        effRelDelta = null;
      }
      const refMag = Math.max(Math.abs(leaf.a), Math.abs(leaf.b));
      return Math.abs(effDelta) <= toleranceThreshold(effNoise, refMag)
        ? { kind: "same" }
        : { kind: "delta", delta: effDelta, relDelta: effRelDelta };
    }
    if (leaf.delta !== undefined) {
      return Math.abs(leaf.delta) <= toleranceThreshold(effNoise, Math.abs(leaf.delta))
        ? { kind: "same" }
        : { kind: "delta", delta: leaf.delta, relDelta: leaf.rel_delta ?? null };
    }
    return valuesEqual(leaf.a, leaf.b, effNoise)
      ? { kind: "same" }
      : { kind: "changed", a: leaf.a, b: leaf.b };
  }
  if (hasB) return { kind: "added", b: leaf.b };
  if (hasA) return { kind: "removed", a: leaf.a };
  if (hasVal) return { kind: "observed", value: leaf.value };
  return { kind: "absent" };
}

type Direction = "up" | "down";

type ParsedClaim =
  | { kind: "same" }
  | { kind: "absent" }
  | { kind: "delta"; direction: Direction; delta?: number; relDelta?: number }
  | { kind: "changed"; a: unknown; b: unknown }
  | { kind: "added"; b: unknown }
  | { kind: "removed"; a: unknown }
  | { kind: "observed"; value: unknown };

function allowedKeys(kind: string): string[] | null {
  switch (kind) {
    case "same":
    case "absent":
      return ["leaf", "kind"];
    case "delta":
      return ["leaf", "kind", "direction", "delta", "rel_delta"];
    case "changed":
      return ["leaf", "kind", "a", "b"];
    case "added":
      return ["leaf", "kind", "b"];
    case "removed":
      return ["leaf", "kind", "a"];
    case "observed":
      return ["leaf", "kind", "value"];
    default:
      return null;
  }
}

function parseFiniteNum(val: unknown, field: string, lid: string, idx: number): { ok: true; v: number } | { ok: false; err: InvalidClaim } {
  if (typeof val === "number" && Number.isFinite(val)) {
    return { ok: true, v: val };
  }
  return {
    ok: false,
    err: { leaf: lid, index: idx, error: `\`${field}\` must be a finite number` },
  };
}

function parseClaim(obj: Record<string, unknown>, lid: string, idx: number): { ok: true; claim: ParsedClaim } | { ok: false; err: InvalidClaim } {
  const kind = hasOwn(obj, "kind") && typeof obj.kind === "string" ? obj.kind : null;
  if (kind === null) {
    return { ok: false, err: { leaf: lid, index: idx, error: "claim missing string field `kind`" } };
  }
  const allowed = allowedKeys(kind);
  if (allowed === null) {
    return { ok: false, err: { leaf: lid, index: idx, error: `unknown claim kind \`${kind}\`` } };
  }
  for (const k of Object.keys(obj).sort(cmpStr)) {
    if (!allowed.includes(k)) {
      return { ok: false, err: { leaf: lid, index: idx, error: `unexpected key \`${k}\` for kind \`${kind}\`` } };
    }
  }
  switch (kind) {
    case "same":
      return { ok: true, claim: { kind: "same" } };
    case "absent":
      return { ok: true, claim: { kind: "absent" } };
    case "delta": {
      const dir = obj.direction;
      if (dir !== "up" && dir !== "down") {
        return { ok: false, err: { leaf: lid, index: idx, error: "delta claim requires `direction` of `up` or `down`" } };
      }
      let delta: number | undefined;
      if (hasOwn(obj, "delta")) {
        const res = parseFiniteNum(obj.delta, "delta", lid, idx);
        if (!res.ok) return res;
        delta = res.v;
      }
      let relDelta: number | undefined;
      if (hasOwn(obj, "rel_delta")) {
        const res = parseFiniteNum(obj.rel_delta, "rel_delta", lid, idx);
        if (!res.ok) return res;
        relDelta = res.v;
      }
      if (delta === undefined && relDelta === undefined) {
        return { ok: false, err: { leaf: lid, index: idx, error: "delta claim requires `delta` or `rel_delta`" } };
      }
      return { ok: true, claim: { kind: "delta", direction: dir, delta, relDelta } };
    }
    case "changed": {
      if (!hasOwn(obj, "a")) {
        return { ok: false, err: { leaf: lid, index: idx, error: "changed claim missing `a`" } };
      }
      if (!hasOwn(obj, "b")) {
        return { ok: false, err: { leaf: lid, index: idx, error: "changed claim missing `b`" } };
      }
      return { ok: true, claim: { kind: "changed", a: obj.a, b: obj.b } };
    }
    case "added":
      if (!hasOwn(obj, "b")) {
        return { ok: false, err: { leaf: lid, index: idx, error: "added claim missing `b`" } };
      }
      return { ok: true, claim: { kind: "added", b: obj.b } };
    case "removed":
      if (!hasOwn(obj, "a")) {
        return { ok: false, err: { leaf: lid, index: idx, error: "removed claim missing `a`" } };
      }
      return { ok: true, claim: { kind: "removed", a: obj.a } };
    case "observed":
      if (!hasOwn(obj, "value")) {
        return { ok: false, err: { leaf: lid, index: idx, error: "observed claim missing `value`" } };
      }
      return { ok: true, claim: { kind: "observed", value: obj.value } };
    default:
      return { ok: false, err: { leaf: lid, index: idx, error: `unknown claim kind \`${kind}\`` } };
  }
}

function signMatches(dir: Direction, v: number): boolean {
  return dir === "up" ? v > 0 : v < 0;
}

function checkDelta(
  lid: string,
  claimed: Extract<ParsedClaim, { kind: "delta" }>,
  measuredDelta: number,
  measuredRel: number | null,
  tol: Tolerance,
): Contradiction | null {
  const measuredDir: Direction = measuredDelta > 0 ? "up" : "down";
  if (claimed.direction !== measuredDir) {
    return { leaf: lid, claimed: claimed.direction, measured: measuredDir, reason: "direction mismatch" };
  }
  if (claimed.delta !== undefined) {
    if (!signMatches(claimed.direction, claimed.delta)) {
      return { leaf: lid, claimed: claimed.delta, measured: measuredDelta, reason: "delta sign conflicts with direction" };
    }
    if (Math.abs(claimed.delta - measuredDelta) > toleranceThreshold(tol, measuredDelta)) {
      return { leaf: lid, claimed: claimed.delta, measured: measuredDelta, reason: "delta outside tolerance" };
    }
  }
  if (claimed.relDelta !== undefined) {
    if (measuredRel === null) {
      return { leaf: lid, claimed: claimed.relDelta, measured: null, reason: "rel_delta is undefined when baseline is zero" };
    }
    if (!signMatches(claimed.direction, claimed.relDelta)) {
      return { leaf: lid, claimed: claimed.relDelta, measured: measuredRel, reason: "rel_delta sign conflicts with direction" };
    }
    if (Math.abs(claimed.relDelta - measuredRel) > toleranceThreshold(tol, measuredRel)) {
      return { leaf: lid, claimed: claimed.relDelta, measured: measuredRel, reason: "rel_delta outside tolerance" };
    }
  }
  return null;
}

function checkClaimAgainstState(
  lid: string,
  parsed: ParsedClaim,
  state: LeafState,
  tol: Tolerance,
): Contradiction | null {
  if (parsed.kind === "same" && state.kind === "same") return null;
  if (parsed.kind === "absent" && state.kind === "absent") return null;
  if (parsed.kind === "delta" && state.kind === "delta") {
    return checkDelta(lid, parsed, state.delta, state.relDelta, tol);
  }
  if (parsed.kind === "changed" && state.kind === "changed") {
    const aOk = valuesEqual(parsed.a, state.a, tol);
    const bOk = valuesEqual(parsed.b, state.b, tol);
    if (aOk && bOk) return null;
    const reason = !aOk && !bOk ? "a and b mismatch" : !aOk ? "a mismatch" : "b mismatch";
    return {
      leaf: lid,
      claimed: { a: parsed.a, b: parsed.b },
      measured: { a: state.a, b: state.b },
      reason,
    };
  }
  if (parsed.kind === "added" && state.kind === "added") {
    return valuesEqual(parsed.b, state.b, tol)
      ? null
      : { leaf: lid, claimed: parsed.b, measured: state.b, reason: "b mismatch" };
  }
  if (parsed.kind === "removed" && state.kind === "removed") {
    return valuesEqual(parsed.a, state.a, tol)
      ? null
      : { leaf: lid, claimed: parsed.a, measured: state.a, reason: "a mismatch" };
  }
  if (parsed.kind === "observed" && state.kind === "observed") {
    return valuesEqual(parsed.value, state.value, tol)
      ? null
      : { leaf: lid, claimed: parsed.value, measured: state.value, reason: "value mismatch" };
  }
  return { leaf: lid, claimed: parsed.kind, measured: state.kind, reason: "kind mismatch" };
}

function failInvalid(errors: Array<{ leaf: unknown; index?: number; error: string }>): Verdict {
  return {
    ok: false,
    unvisited: [],
    contradicted: [],
    unknown: [],
    duplicate: [],
    invalid: errors.map((e) =>
      e.index === undefined ? { leaf: e.leaf, error: e.error } : { leaf: e.leaf, index: e.index, error: e.error },
    ),
  };
}

export function check(attest: unknown, tree: StateTree, opts: CheckOptions = DEFAULT_CHECK_OPTIONS): Verdict {
  if (!isValidTolerance(opts.tol)) {
    return failInvalid([{ leaf: null, error: "check tolerance must be finite and non-negative" }]);
  }
  if (opts.fallbackNoise !== undefined && !isValidTolerance(opts.fallbackNoise)) {
    return failInvalid([{ leaf: null, error: "fallback noise must be finite and non-negative" }]);
  }
  const treeErrs = validateTree(tree);
  if (treeErrs.length > 0) {
    return failInvalid(treeErrs.map((e) => ({ leaf: null, error: `invalid state tree: ${e}` })));
  }

  if (!isPlainObject(attest)) {
    return failInvalid([{ leaf: null, error: "attestation must be a JSON object" }]);
  }

  const invalid: InvalidClaim[] = [];
  for (const k of Object.keys(attest).sort(cmpStr)) {
    if (k !== "claims") {
      invalid.push({ leaf: null, error: `unexpected top-level key \`${k}\`` });
    }
  }
  if (!hasOwn(attest, "claims") || !Array.isArray(attest.claims)) {
    invalid.push({ leaf: null, error: "claims must be an array" });
    return { ok: false, unvisited: [], contradicted: [], unknown: [], duplicate: [], invalid };
  }

  const measuredOrder: string[] = [];
  const measured = new Map<string, LeafState>();
  for (const leaf of tree.leaves) {
    if (!leaf.node) {
      measuredOrder.push(leaf.id);
      measured.set(leaf.id, classifyLeaf(leaf, tree, opts.fallbackNoise));
    }
  }

  const contradicted: Contradiction[] = [];
  const unknown: IndexedLeaf[] = [];
  const duplicate: IndexedLeaf[] = [];
  const seen = new Set<string>();

  attest.claims.forEach((rawClaim, idx) => {
    if (!isPlainObject(rawClaim)) {
      invalid.push({ leaf: null, index: idx, error: "claim must be a JSON object" });
      return;
    }
    const rawLeaf = hasOwn(rawClaim, "leaf") ? rawClaim.leaf : null;
    const lid = typeof rawLeaf === "string" && rawLeaf.length > 0 ? rawLeaf : null;
    if (lid === null || !measured.has(lid)) {
      unknown.push({ leaf: rawLeaf, index: idx });
      return;
    }
    if (seen.has(lid)) {
      duplicate.push({ leaf: lid, index: idx });
      return;
    }
    seen.add(lid);

    const parsed = parseClaim(rawClaim, lid, idx);
    if (!parsed.ok) {
      invalid.push(parsed.err);
      return;
    }
    const c = checkClaimAgainstState(lid, parsed.claim, measured.get(lid)!, opts.tol);
    if (c !== null) contradicted.push(c);
  });

  const unvisited = measuredOrder.filter((id) => !seen.has(id));
  const ok =
    unvisited.length === 0 &&
    contradicted.length === 0 &&
    unknown.length === 0 &&
    duplicate.length === 0 &&
    invalid.length === 0;

  return { ok, unvisited, contradicted, unknown, duplicate, invalid };
}

export function checkMany(
  attest: unknown,
  trees: StateTree[],
  opts: CheckOptions = DEFAULT_CHECK_OPTIONS,
): Verdict {
  const merged = mergeTrees(trees, true);
  if (!merged.ok) {
    return failInvalid(merged.errors.map((e) => ({ leaf: null, error: `invalid state tree: ${e}` })));
  }
  return check(attest, merged.tree, opts);
}

export function formatFailures(v: Verdict): string {
  const lines: string[] = [];
  if (v.unvisited.length > 0) {
    lines.push(`unvisited: ${v.unvisited.join(", ")}`);
  }
  for (const c of v.contradicted) {
    lines.push(
      `contradicted ${c.leaf}: claimed ${JSON.stringify(c.claimed)}, measured ${JSON.stringify(c.measured)} (${c.reason})`,
    );
  }
  for (const u of v.unknown) {
    lines.push(`unknown [${u.index}]: ${JSON.stringify(u.leaf)}`);
  }
  for (const d of v.duplicate) {
    lines.push(`duplicate [${d.index}]: ${JSON.stringify(d.leaf)}`);
  }
  for (const inv of v.invalid) {
    if (inv.index !== undefined) {
      lines.push(`invalid [${inv.index}] ${JSON.stringify(inv.leaf)}: ${inv.error}`);
    } else {
      lines.push(`invalid ${JSON.stringify(inv.leaf)}: ${inv.error}`);
    }
  }
  return lines.join("\n");
}

"""Intent matching, report assembly, crops, and terminal formatting."""
from __future__ import annotations

import fnmatch
import json
from pathlib import Path
from typing import Any

import numpy as np

from .buffers import BufferGroup, luminance


# ---------------------------------------------------------------------------
# Intent matching
# ---------------------------------------------------------------------------

def _who_matches(who_pattern: str, identity: str) -> bool:
    if who_pattern == "*":
        return True
    return fnmatch.fnmatchcase(identity, who_pattern)


def _in_matches(intent_in: str, change_in: str) -> bool:
    return intent_in == "any" or intent_in == change_in


def _how_matches(change_how: str, intent_how: str) -> bool:
    if intent_how == "any":
        return True
    return change_how == intent_how


def _magnitude_ok(change: dict[str, Any], intent: dict[str, Any]) -> bool:
    mag = float(change.get("magnitude", 0.0))
    if "min" in intent and intent["min"] is not None:
        if mag < float(intent["min"]):
            return False
    if "max" in intent and intent["max"] is not None:
        if mag > float(intent["max"]):
            return False
    return True


def change_matches(change: dict[str, Any], intent: dict[str, Any]) -> bool:
    return (
        _who_matches(intent.get("who", "*"), change.get("who", ""))
        and _in_matches(intent.get("in", "any"), change.get("in", ""))
        and _how_matches(change.get("how", ""), intent.get("how", "any"))
        and _magnitude_ok(change, intent)
    )


def match_intent(
    changes: list[dict[str, Any]],
    identities: list[dict[str, Any]],
    intent: dict[str, Any],
) -> tuple[list[dict[str, Any]], list[dict[str, Any]], list[dict[str, Any]]]:
    """Return (unexpected, missing, too_broad)."""
    entries = intent.get("changes", [])
    unexpected: list[dict[str, Any]] = []
    for change in changes:
        if not any(change_matches(change, e) for e in entries):
            unexpected.append(change)

    missing: list[dict[str, Any]] = []
    too_broad: list[dict[str, Any]] = []
    area_by_identity = {row["identity"]: float(row.get("area", 0)) for row in identities}
    for e in entries:
        matched = [c for c in changes if change_matches(c, e)]
        if not matched:
            missing.append(e)
        coverage = 0.0
        for identity, area in area_by_identity.items():
            if _who_matches(e.get("who", "*"), identity):
                coverage += area
        matched_identities = {c.get("who", "") for c in matched}
        matched_area = sum(area_by_identity.get(who, 0.0) for who in matched_identities)
        if coverage > 2.0 * matched_area:
            too_broad.append(e)
    return unexpected, missing, too_broad


# ---------------------------------------------------------------------------
# Report
# ---------------------------------------------------------------------------

def build_report(
    a: BufferGroup,
    b: BufferGroup,
    analysis: dict[str, Any],
    guard_failures: list[dict[str, Any]],
    observation_failures: list[dict[str, Any]],
    intent: dict[str, Any] | None,
    crop_paths: list[str],
    sampling_note: str | None,
) -> dict[str, Any]:
    changes = analysis["changes"]
    identities = analysis["identities"]
    unexpected: list[dict[str, Any]] = []
    missing: list[dict[str, Any]] = []
    too_broad: list[dict[str, Any]] = []
    if intent is not None:
        unexpected, missing, too_broad = match_intent(changes, identities, intent)

    ok = (
        not guard_failures
        and not observation_failures
        and not unexpected
        and not missing
        and not too_broad
    )
    _attach_sources(a, b, identities, changes, unexpected, missing, too_broad)
    return {
        "ok": ok,
        "guard_failures": guard_failures,
        "observation_failures": observation_failures,
        "sampling_note": sampling_note,
        "overview": analysis["overview"],
        "closure_residuals": analysis["closure_residuals"],
        "identities": identities,
        "changes": changes,
        "unexpected": unexpected,
        "missing": missing,
        "too_broad": too_broad,
        "crops": crop_paths,
    }


def sources_for(groups: list[BufferGroup], key: str) -> list[str]:
    """The manifest's sources for an identity or `light/<name>`, from the first group that has them."""
    for g in groups:
        found = (g.manifest.get("sources") or {}).get(key)
        if found:
            return list(found)
    return []


def _attach_sources(a: BufferGroup, b: BufferGroup, identities: list[dict[str, Any]], *item_lists) -> None:
    """Every identity row and report item gets the sources to edit: the identity's, the light's when the
    change is in a `light/<name>` component, and the post stack's when only `color` changed."""
    groups = [b, a]  # the version after the edit is the one the agent edits next
    by_name = {r["identity"]: r for r in identities}
    for row in identities:
        row["sources"] = sources_for(groups, row["identity"])
        changed = row.get("changed_buffers", [])
        also = [s for c in changed if c.startswith("light/") for s in sources_for(groups, c)]
        if "color" in changed and "linear" not in changed:
            also += sources_for(groups, "post")
        row["also"] = list(dict.fromkeys(also))
    names = list(by_name)

    def refs(item: dict[str, Any]) -> list[str]:
        who = [n for n in names if _who_matches(item.get("who", "*"), n)]
        out = [s for n in who for s in sources_for(groups, n)]
        comp = item.get("in", "")
        if comp.startswith("light/"):
            out += sources_for(groups, comp)
        if comp == "color" and all("linear" not in by_name.get(n, {}).get("changed_buffers", []) for n in who):
            out += sources_for(groups, "post")
        return list(dict.fromkeys(out))

    for items in item_lists:
        for item in items:
            item["sources"] = refs(item)


# ---------------------------------------------------------------------------
# Crops
# ---------------------------------------------------------------------------

def _srgb_from_linear(x: np.ndarray) -> np.ndarray:
    x = np.clip(np.asarray(x, dtype=np.float32), 0.0, None)
    return np.where(x <= 0.0031308, 12.92 * x, 1.055 * (x ** (1.0 / 2.4)) - 0.055)


def _diff_heatmap(d: np.ndarray) -> np.ndarray:
    d = np.clip(np.asarray(d, dtype=np.float32), 0.0, None)
    if d.max() <= 0:
        d = d * 0.0
    else:
        d = d / max(d.max(), 1e-6)
    # black -> red -> yellow -> white
    r = np.clip(d * 2.0, 0.0, 1.0)
    g = np.clip(d * 2.0 - 0.5, 0.0, 1.0)
    b = np.clip(d * 2.0 - 1.0, 0.0, 1.0)
    return np.stack([r, g, b], axis=-1)


def write_crops(
    a: BufferGroup,
    b: BufferGroup,
    identities: list[dict[str, Any]],
    out_dir: Path,
    margin: int = 8,
) -> list[str]:
    from PIL import Image

    out_dir.mkdir(parents=True, exist_ok=True)
    color_a = a.buffers.get("color")
    color_b = b.buffers.get("color")
    if color_a is None:
        return []
    color_a = np.asarray(color_a, dtype=np.float32)
    color_b = np.asarray(color_b, dtype=np.float32)
    if color_a.ndim == 2:
        color_a = np.repeat(color_a[:, :, None], 3, axis=2)
        color_b = np.repeat(color_b[:, :, None], 3, axis=2)
    elif color_a.shape[2] == 1:
        color_a = np.repeat(color_a, 3, axis=2)
        color_b = np.repeat(color_b, 3, axis=2)
    else:
        color_a = color_a[:, :, :3]
        color_b = color_b[:, :, :3]

    # The color buffer is display-encoded (sRGB); write it back directly.
    def to_bytes(rgb: np.ndarray) -> np.ndarray:
        x = np.clip(rgb, 0.0, 1.0)
        return (x * 255.0 + 0.5).astype(np.uint8)

    diff = np.abs(color_a - color_b).mean(axis=2)

    h, w = color_a.shape[:2]
    paths: list[str] = []
    for row in identities:
        if row.get("changed_area", 0) <= 0:
            continue
        # Bounding box of union mask: rebuild from labels is not available here,
        # so use the row's stored area via a cheap recomputation.
        name = row["identity"]
        # We don't have labels in this module; compute bounding box by asking
        # the caller?  Instead reconstruct from the id buffers.
        paths.append(_write_one_crop(a, b, name, out_dir, color_a, color_b, diff, to_bytes, margin))
    return [p for p in paths if p]


def _write_one_crop(
    a: BufferGroup,
    b: BufferGroup,
    name: str,
    out_dir: Path,
    color_a: np.ndarray,
    color_b: np.ndarray,
    diff: np.ndarray,
    to_bytes,
    margin: int,
) -> str | None:
    from PIL import Image

    id_a = a.buffers.get("id")
    id_b = b.buffers.get("id")
    if id_a is None or id_b is None:
        return None
    num_a = _name_to_num(a).get(name)
    num_b = _name_to_num(b).get(name)
    mask_a = id_a == num_a if num_a is not None else np.zeros(id_a.shape, dtype=bool)
    mask_b = id_b == num_b if num_b is not None else np.zeros(id_b.shape, dtype=bool)
    mask = mask_a | mask_b
    if not mask.any():
        return None
    ys, xs = np.where(mask)
    x0 = max(int(xs.min()) - margin, 0)
    x1 = min(int(xs.max()) + margin + 1, id_a.shape[1])
    y0 = max(int(ys.min()) - margin, 0)
    y1 = min(int(ys.max()) + margin + 1, id_a.shape[0])

    panel_a = color_a[y0:y1, x0:x1]
    panel_b = color_b[y0:y1, x0:x1]
    panel_d = diff[y0:y1, x0:x1]
    heat = _diff_heatmap(panel_d)
    sep = np.zeros((panel_a.shape[0], 2, 3), dtype=np.float32)
    triple = np.concatenate([panel_a, sep, panel_b, sep, heat], axis=1)
    img = Image.fromarray(to_bytes(triple), mode="RGB")
    safe = "".join(c if c.isalnum() or c in "-_()" else "_" for c in name)
    path = out_dir / f"{safe}.png"
    img.save(path, compress_level=1)
    return str(path)


def _name_to_num(group: BufferGroup) -> dict[str, int]:
    out: dict[str, int] = {}
    for num, name in group.ids.items():
        out.setdefault(str(name), int(num))
    out.setdefault("(空)", 0)
    return out


# ---------------------------------------------------------------------------
# Terminal formatting
# ---------------------------------------------------------------------------

def format_terminal(report: dict[str, Any], a: BufferGroup | None, b: BufferGroup | None, max_lines: int = 40) -> str:
    lines: list[str] = []
    if a is not None and b is not None:
        lines.append(f"state A={a.manifest.get('state')!r} B={b.manifest.get('state')!r}")
        lines.append(f"size A={a.manifest.get('size')} B={b.manifest.get('size')}")
    for g in report.get("guard_failures", []):
        lines.append(f"guard: {g.get('message', g)}")
    for o in report.get("observation_failures", []):
        lines.append(f"observation: {o.get('message', o)}")
    if report.get("sampling_note"):
        lines.append(report["sampling_note"])

    ov = report.get("overview", {})
    lines.append(f"changed fraction: {ov.get('changed_fraction', 0.0):.4f}")
    for name, val in ov.get("per_buffer_mean_abs_diff", {}).items():
        lines.append(f"  {name}: mean_abs_diff={val:.6f}")
    for resid in report.get("closure_residuals", []):
        lines.append(
            f"  compose {resid['into']} <- {resid['op']}({','.join(resid['of'])}): "
            f"mean_abs={resid['mean_abs']:.6f} max_abs={resid['max_abs']:.6f}"
            + (f" missing={resid['missing_components']}" if resid["missing_components"] else "")
        )

    identities = report.get("identities", [])
    changed_ids = [r for r in identities if r.get("changed_area", 0) > 0]
    for row in changed_ids:
        geo = ""
        if row.get("centroid_a") and row.get("centroid_b"):
            ca, cb = row["centroid_a"], row["centroid_b"]
            geo = f" centroid {ca[0]:.1f},{ca[1]:.1f}->{cb[0]:.1f},{cb[1]:.1f}"
        src = row.get("sources", [])[:1] + row.get("also", [])
        src = f" <- {', '.join(src)}" if src else ""
        lines.append(
            f"{row['identity']}: area={row['area']} changed={row['changed_area']}"
            f" ({row['changed_fraction']:.2%}) buffers={row['changed_buffers']} dirs={row['directions']}{geo}{src}"
        )

    if report.get("unexpected"):
        lines.append(f"unexpected: {len(report['unexpected'])}")
        for item in report["unexpected"][:5]:
            lines.append(f"  {_fmt_change(item)}")
    if report.get("missing"):
        lines.append(f"missing: {len(report['missing'])}")
        for item in report["missing"][:5]:
            lines.append(f"  {_fmt_change(item)}")
    if report.get("too_broad"):
        lines.append(f"too_broad: {len(report['too_broad'])}")
        for item in report["too_broad"][:5]:
            lines.append(f"  {_fmt_change(item)}")

    for p in report.get("crops", [])[:3]:
        lines.append(f"crop: {p}")
    if len(report.get("crops", [])) > 3:
        lines.append(f"  ... {len(report['crops']) - 3} more crops in report.json")

    if len(lines) > max_lines:
        lines = lines[: max_lines - 1] + [f"... {len(lines) - max_lines + 1} more lines in report.json"]
    return "\n".join(lines)


def _fmt_change(c: dict[str, Any]) -> str:
    src = f" <- {', '.join(c['sources'][:2])}" if c.get("sources") else ""
    return f"{c.get('who')}/{c.get('in')}/{c.get('how')} mag={c.get('magnitude', 0):.4f}{src}"

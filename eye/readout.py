"""Single-frame readout (`look`) and inspect-element (`probe`) on one buffer group."""
from __future__ import annotations

from pathlib import Path
from typing import Any

import numpy as np

from .analysis import _over_composite
from .buffers import BufferGroup, as_rgb_channels, luminance
from .direction import TEMPERATURE_MIN
from .report import _srgb_from_linear, sources_for

HUES = [(15, "red"), (45, "orange"), (70, "yellow"), (160, "green"), (200, "cyan"), (255, "blue"),
        (290, "purple"), (335, "magenta"), (360, "red")]


def _labels(group: BufferGroup) -> tuple[np.ndarray, list[str]]:
    """(H, W) index into the returned names, from the id buffer and ids.json."""
    ids = np.asarray(group.buffers["id"]).astype(np.int64)
    if ids.ndim == 3:
        ids = ids[:, :, 0]
    nums = np.unique(ids)
    names = [str(group.ids.get(int(k), "(空)" if k == 0 else f"#{int(k)}")) for k in nums]
    return np.searchsorted(nums, ids), names


def _components(group: BufferGroup) -> list[str]:
    """What adds up to `linear`: the compose declaration if there is one, else every light."""
    for entry in group.manifest.get("compose", []):
        if entry.get("into") == "linear" and entry.get("op") == "sum":
            return [c for c in entry.get("of", []) if c in group.buffers]
    return [n for n in group.buffers if n.startswith("light/")]


def _base(group: BufferGroup) -> np.ndarray:
    return as_rgb_channels(group.buffers["linear"] if "linear" in group.buffers else group.buffers["color"])


def _tone(rgb: np.ndarray) -> tuple[str, str]:
    r, g, b = (float(v) for v in rgb)
    mx, mn = max(r, g, b), min(r, g, b)
    if mx <= 1e-9 or (mx - mn) / mx < 0.05:
        hue = "neutral"
    else:
        d = mx - mn
        h = 60 * (((g - b) / d) % 6) if mx == r else 60 * ((b - r) / d + 2) if mx == g else 60 * ((r - g) / d + 4)
        hue = next(name for edge, name in HUES if h < edge)
    temp = "neutral"
    if max(r, b) >= TEMPERATURE_MIN:
        t = (r + 1e-6) / (b + 1e-6)
        temp = "warm" if t > 1.05 else "cool" if t < 0.95 else "neutral"
    return hue, temp


def _dominant(contrib: dict[str, float], top: int = 3) -> list[dict[str, Any]]:
    total = sum(max(v, 0.0) for v in contrib.values())
    ranked = sorted(contrib.items(), key=lambda kv: -kv[1])[:top]
    return [{"component": k, "share": (max(v, 0.0) / total) if total > 0 else 0.0} for k, v in ranked if v > 0]


def look(group: BufferGroup, top: int = 20) -> dict[str, Any]:
    labels, names = _labels(group)
    n, flat = len(names), labels.ravel()
    h, w = labels.shape
    base = _base(group)
    lum = luminance(base).ravel()
    area = np.bincount(flat, minlength=n)
    lum_sum = np.bincount(flat, weights=lum, minlength=n)
    rgb_sum = np.stack([np.bincount(flat, weights=base[..., c].ravel(), minlength=n) for c in range(3)], axis=1)
    comps = _components(group)
    comp_sum = {c: np.bincount(flat, weights=np.clip(luminance(as_rgb_channels(group.buffers[c])), 0, None).ravel(),
                               minlength=n) for c in comps}
    order = np.argsort(flat, kind="stable")
    starts = np.concatenate([[0], np.cumsum(area)])
    frame_mean = float(lum.mean())
    rows = []
    for i in np.argsort(-area, kind="stable"):
        if area[i] == 0:
            continue
        px = order[starts[i]:starts[i + 1]]
        ys, xs = px // w, px % w
        mean_rgb = rgb_sum[i] / area[i]
        hue, temp = _tone(mean_rgb)
        mean_lum = float(lum_sum[i] / area[i])
        rows.append({
            "identity": names[i],
            "bbox": [int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1],
            "area": int(area[i]),
            "fraction": float(area[i] / (h * w)),
            "luminance": mean_lum,
            "relative_to_frame": mean_lum / frame_mean if frame_mean > 0 else 0.0,
            "hue": hue,
            "temperature": temp,
            "dominant": _dominant({c: float(s[i]) for c, s in comp_sum.items()}),
            "sources": sources_for([group], names[i]),
        })
    return {
        "size": [w, h],
        "luminance": {"mean": frame_mean, "p5": float(np.percentile(lum, 5)),
                      "p50": float(np.percentile(lum, 50)), "p95": float(np.percentile(lum, 95))},
        "identities": rows,
        "lights": {c: sources_for([group], c) for c in comps if c.startswith("light/")},
        "top": top,
    }


def format_look(result: dict[str, Any], max_lines: int = 40) -> str:
    lum = result["luminance"]
    lines = [f"size {result['size'][0]}x{result['size'][1]}  luminance mean={lum['mean']:.4f} "
             f"p5={lum['p5']:.4f} p50={lum['p50']:.4f} p95={lum['p95']:.4f}"]
    rows = result["identities"]
    shown = rows[: min(result["top"], max_lines - 2)]
    for r in shown:
        dom = ", ".join(f"{d['component']} {d['share']:.0%}" for d in r["dominant"])
        src = f" <- {r['sources'][0]}" if r["sources"] else ""
        lines.append(f"{r['identity']}: bbox={r['bbox']} {r['fraction']:.1%} lum={r['luminance']:.4f} "
                     f"(x{r['relative_to_frame']:.2f}) {r['hue']}/{r['temperature']} [{dom}]{src}")
    rest = rows[len(shown):]
    if rest:
        lines.append(f"... {len(rest)} more identities, {sum(r['fraction'] for r in rest):.1%} of the frame")
    return "\n".join(lines)


def region_mask(group: BufferGroup, point: tuple[int, int] | None = None, rect: tuple[int, int, int, int] | None = None,
                who: str | None = None) -> np.ndarray:
    labels, names = _labels(group)
    mask = np.zeros(labels.shape, dtype=bool)
    if point is not None:
        mask[point[1], point[0]] = True
    elif rect is not None:
        x, y, w, h = rect
        mask[max(y, 0):y + h, max(x, 0):x + w] = True
    elif who is not None and who in names:
        mask = labels == names.index(who)
    return mask


def probe(group: BufferGroup, mask: np.ndarray) -> dict[str, Any]:
    labels, names = _labels(group)
    comps = _components(group)
    sel = labels[mask]
    counts = np.bincount(sel, minlength=len(names))
    identities = []
    for i in np.flatnonzero(counts):
        m = mask & (labels == i)
        contrib = {c: float(np.clip(luminance(as_rgb_channels(group.buffers[c])[m]), 0, None).sum()) for c in comps}
        total = sum(contrib.values())
        identities.append({
            "identity": names[i],
            "pixels": int(counts[i]),
            "components": [{"component": c, "luminance": v, "share": v / total if total > 0 else 0.0}
                           for c, v in sorted(contrib.items(), key=lambda kv: -kv[1])],
            "sources": sources_for([group], names[i]),
        })
    identities.sort(key=lambda r: -r["pixels"])
    closure = []
    for entry in group.manifest.get("compose", []):
        into, of = entry.get("into"), entry.get("of", [])
        if into not in group.buffers:
            continue
        present = [c for c in of if c in group.buffers]
        if entry.get("op") == "sum":
            composed = sum(as_rgb_channels(group.buffers[c])[mask].astype(np.float64) for c in present) \
                if present else np.zeros((int(mask.sum()), 3))
        elif entry.get("op") == "over":
            composed = _over_composite([group.buffers[c] for c in present])[mask].astype(np.float64)
        else:
            continue
        resid = as_rgb_channels(group.buffers[into])[mask].astype(np.float64) - composed
        closure.append({"into": into, "op": entry.get("op"), "of": list(of),
                        "missing_components": [c for c in of if c not in group.buffers],
                        "residual_mean": resid.mean(axis=0).tolist(), "residual_max_abs": float(np.abs(resid).max())})
    lights = [c["component"] for r in identities for c in r["components"]
              if c["component"].startswith("light/") and c["luminance"] > 0]
    out: dict[str, Any] = {
        "pixels": int(mask.sum()),
        "identities": identities,
        "closure": closure,
        "lights": {c: sources_for([group], c) for c in dict.fromkeys(lights)},
    }
    if mask.sum() == 1:
        y, x = (int(v[0]) for v in np.nonzero(mask))
        out["at"] = [x, y]
        out["identity"] = names[int(labels[y, x])]
        out["values"] = {k: np.atleast_1d(np.asarray(v)[y, x]).astype(float).tolist()
                         for k, v in group.buffers.items()}
    return out


def format_probe(result: dict[str, Any], max_lines: int = 40) -> str:
    lines = [f"{result['pixels']} pixels" + (f" at {result['at']}: {result['identity']}" if "at" in result else "")]
    for r in result["identities"][:8]:
        comps = ", ".join(f"{c['component']} {c['share']:.0%}" for c in r["components"][:3])
        lines.append(f"{r['identity']}: {r['pixels']} px [{comps}] <- {', '.join(r['sources']) or '(no source)'}")
    for c in result["closure"]:
        lines.append(f"compose {c['into']} <- {c['op']}: residual max_abs={c['residual_max_abs']:.6f}"
                     + (f" missing={c['missing_components']}" if c["missing_components"] else ""))
    for light, src in result["lights"].items():
        lines.append(f"{light} <- {', '.join(src) or '(no source)'}")
    return "\n".join(lines[:max_lines])


def write_probe_crops(group: BufferGroup, mask: np.ndarray, result: dict[str, Any], out_dir: Path) -> list[str]:
    """Native-resolution crops of the region: `color` and the two largest components."""
    from PIL import Image
    ys, xs = np.nonzero(mask)
    h, w = mask.shape
    pad = 8
    y0, y1 = max(int(ys.min()) - pad, 0), min(int(ys.max()) + 1 + pad, h)
    x0, x1 = max(int(xs.min()) - pad, 0), min(int(xs.max()) + 1 + pad, w)
    out_dir.mkdir(parents=True, exist_ok=True)
    names = ["color"]
    totals: dict[str, float] = {}
    for r in result["identities"]:
        for c in r["components"]:
            totals[c["component"]] = totals.get(c["component"], 0.0) + c["luminance"]
    names += [k for k, _ in sorted(totals.items(), key=lambda kv: -kv[1])[:2]]
    paths = []
    for name in names:
        arr = as_rgb_channels(group.buffers[name])[y0:y1, x0:x1]
        if name != "color":
            arr = _srgb_from_linear(arr / max(float(arr.max()), 1e-6))
        path = out_dir / f"{name.replace('/', '_')}.png"
        Image.fromarray((np.clip(arr, 0, 1) * 255).astype(np.uint8)).save(path, compress_level=1)
        paths.append(str(path))
    return paths

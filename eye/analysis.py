"""Diff analysis for the eye.

Everything here is vectorized with numpy.  Identity region statistics use
np.bincount over integer label images; a pixel may belong to one identity in
A and another in B, so union statistics are computed with
inclusion-exclusion over the A and B label arrays.
"""
from __future__ import annotations

from typing import Any

import numpy as np

from .buffers import BufferGroup, as_rgb_channels
from .direction import directions_from_means



class IdentityLayout:
    def __init__(self, a: BufferGroup, b: BufferGroup):
        names: list[str] = []
        seen: set[str] = set()

        def add(name: str) -> None:
            if name not in seen:
                seen.add(name)
                names.append(name)

        for v in a.ids.values():
            add(str(v))
        for v in b.ids.values():
            add(str(v))
        add("(空)")
        self.names = names
        self.index: dict[str, int] = {n: i for i, n in enumerate(names)}
        self.a_num = _name_to_num(a)
        self.b_num = _name_to_num(b)
        self.label_a = self._build_labels(a, self.a_num)
        self.label_b = self._build_labels(b, self.b_num)

    def _build_labels(self, group: BufferGroup, num: dict[str, int]) -> np.ndarray:
        id_arr = group.buffers.get("id")
        if id_arr is None:
            return np.full((group.height, group.width), -1, dtype=np.int32)
        id_arr = id_arr.astype(np.int64)
        label = np.full(id_arr.shape, -1, dtype=np.int32)
        for name, idx in self.index.items():
            n = num.get(name)
            if n is None:
                continue
            label[id_arr == n] = idx
        return label


def _name_to_num(group: BufferGroup) -> dict[str, int]:
    out: dict[str, int] = {}
    for num, name in group.ids.items():
        out.setdefault(str(name), int(num))
    out.setdefault("(空)", 0)
    return out


def _pixel_diff(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    a = np.asarray(a, dtype=np.float32)
    b = np.asarray(b, dtype=np.float32)
    d = np.abs(a - b)
    if d.ndim == 3:
        d = d.mean(axis=2)
    return d


def _stats(values: np.ndarray) -> dict[str, float]:
    v = np.asarray(values, dtype=np.float64).ravel()
    if v.size == 0:
        return {"p50": 0.0, "p99": 0.0, "p99_9": 0.0, "max": 0.0, "threshold": 0.0}
    return {
        "p50": float(np.percentile(v, 50)),
        "p99": float(np.percentile(v, 99)),
        "p99_9": float(np.percentile(v, 99.9)),
        "max": float(v.max()),
        "threshold": float(np.percentile(v, 99.9)),
    }


def compute_noise_floor(a: BufferGroup, b: BufferGroup) -> dict[str, Any]:
    layout = IdentityLayout(a, b)
    common = [n for n in a.buffer_names() if n in b.buffer_names() and n != "id"]

    buffers_out: dict[str, Any] = {}
    for name in common:
        buffers_out[name] = _stats(_pixel_diff(a.buffers[name], b.buffers[name]))

    identities_out: dict[str, Any] = {}
    for i, identity in enumerate(layout.names):
        region = (layout.label_a == i) | (layout.label_b == i)
        if not region.any():
            continue
        row: dict[str, Any] = {}
        for name in common:
            d = _pixel_diff(a.buffers[name], b.buffers[name])
            row[name] = _stats(d[region])
        identities_out[identity] = row

    return {"buffers": buffers_out, "identities": identities_out}


def _floor_threshold(floor: dict[str, Any] | None, buffer: str, identity: str) -> float:
    if not floor:
        return 0.0
    ident = floor.get("identities", {}).get(identity, {})
    entry = ident.get(buffer)
    if entry is not None:
        return float(entry.get("threshold", 0.0))
    entry = floor.get("buffers", {}).get(buffer)
    if entry is not None:
        return float(entry.get("threshold", 0.0))
    return 0.0


def analyze_diff(
    a: BufferGroup,
    b: BufferGroup,
    floor: dict[str, Any] | None = None,
) -> dict[str, Any]:
    layout = IdentityLayout(a, b)
    n = len(layout.names)
    h, w = a.height, a.width
    common_buffers = [x for x in a.buffer_names() if x in b.buffer_names() and x != "id"]

    dummy = n
    la = layout.label_a.ravel().astype(np.int64)
    lb = layout.label_b.ravel().astype(np.int64)
    la2 = np.where(la >= 0, la, dummy)
    lb2 = np.where(lb >= 0, lb, dummy)
    # One label per (identity in A, identity in B) pair: one bincount yields the per-identity sums over
    # A's regions, B's regions and their overlap (the diagonal).
    pair = la2 * (n + 1) + lb2

    def by_identity(weights: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        m = np.bincount(pair, weights=weights, minlength=(n + 1) ** 2).reshape(n + 1, n + 1).astype(np.float64)
        return m[:n, :].sum(axis=1), m[:, :n].sum(axis=0), np.diagonal(m)[:n].copy()

    count_a, count_b, count_same = by_identity()
    count_union = count_a + count_b - count_same

    # Pixel indices of each identity's region, for region means of the identities that changed.
    sizes_a, sizes_b = np.bincount(la2, minlength=n + 1), np.bincount(lb2, minlength=n + 1)
    small = np.int16 if n < np.iinfo(np.int16).max else np.int64  # 16-bit keys sort by radix
    order_a, order_b = np.argsort(la2.astype(small), kind="stable"), np.argsort(lb2.astype(small), kind="stable")
    starts_a, starts_b = np.concatenate([[0], np.cumsum(sizes_a)]), np.concatenate([[0], np.cumsum(sizes_b)])

    # Geometry centroids.
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float64)
    sumx_a, sumx_b, _ = by_identity(xs.ravel())
    sumy_a, sumy_b, _ = by_identity(ys.ravel())

    changes: list[dict[str, Any]] = []
    changed_buffers: dict[int, set[str]] = {}
    directions_by_identity: dict[int, list[str]] = {}

    pixel_diffs: dict[str, np.ndarray | None] = {}
    per_buffer_change: dict[str, float] = {}
    for name in common_buffers:
        if np.array_equal(a.buffers[name], b.buffers[name]):
            pixel_diffs[name] = None
            per_buffer_change[name] = 0.0
            continue
        d = _pixel_diff(a.buffers[name], b.buffers[name])
        pixel_diffs[name] = d
        per_buffer_change[name] = float(d.mean())
        sum_a, sum_b, sum_same = by_identity(d.ravel())
        sum_union = sum_a + sum_b - sum_same
        mean_union = np.divide(sum_union, count_union, out=np.zeros_like(sum_union), where=count_union > 0)

        passing: list[int] = []
        for i, identity in enumerate(layout.names):
            if count_union[i] <= 0:
                continue
            thr = _floor_threshold(floor, name, identity)
            if float(mean_union[i]) > thr:
                passing.append(i)

        if not passing:
            continue

        a_rgb = as_rgb_channels(a.buffers[name]).reshape(-1, 3)
        b_rgb = as_rgb_channels(b.buffers[name]).reshape(-1, 3)
        for i in passing:
            identity = layout.names[i]
            ia, ib = order_a[starts_a[i]:starts_a[i + 1]], order_b[starts_b[i]:starts_b[i + 1]]
            mean_a = a_rgb[ia].mean(axis=0, dtype=np.float64) if ia.size else np.zeros(3, dtype=np.float64)
            mean_b = b_rgb[ib].mean(axis=0, dtype=np.float64) if ib.size else np.zeros(3, dtype=np.float64)
            for how, magnitude in directions_from_means(mean_a, mean_b):
                changes.append({
                    "who": identity,
                    "in": name,
                    "how": how,
                    "magnitude": float(magnitude),
                    "area": float(count_union[i]),
                })
                changed_buffers.setdefault(i, set()).add(name)
                directions_by_identity.setdefault(i, []).append(how)

    geom = _geometry_items(layout, count_a, count_b, sumx_a, sumy_a, sumx_b, sumy_b)
    for item in geom:
        changes.append(item)
        i = layout.index[item["who"]]
        changed_buffers.setdefault(i, set()).add("id")
        directions_by_identity.setdefault(i, []).append(item["how"])

    # Per-pixel changed mask.
    nonid_changed = np.zeros((h, w), dtype=bool)
    for name in common_buffers:
        d = pixel_diffs[name]
        if d is None:
            continue
        thr = _floor_threshold(floor, name, "__overall__")
        nonid_changed |= d > thr
    changed_pixel = (layout.label_a != layout.label_b) | nonid_changed
    ch_a, ch_b, ch_same = by_identity(changed_pixel.ravel().astype(np.float64))
    changed_area = (ch_a + ch_b - ch_same).astype(np.int64)

    identities_out: list[dict[str, Any]] = []
    for i, name in enumerate(layout.names):
        area_a = int(count_a[i])
        area_b = int(count_b[i])
        if area_a == 0 and area_b == 0:
            continue
        ca = None
        cb = None
        if area_a > 0 and area_b > 0:
            ca = (float(sumx_a[i] / count_a[i]), float(sumy_a[i] / count_a[i]))
            cb = (float(sumx_b[i] / count_b[i]), float(sumy_b[i] / count_b[i]))
        identities_out.append({
            "identity": name,
            "area": int(count_union[i]),
            "area_a": area_a,
            "area_b": area_b,
            "changed_area": int(changed_area[i]),
            "changed_fraction": (int(changed_area[i]) / count_union[i]) if count_union[i] else 0.0,
            "centroid_a": ca,
            "centroid_b": cb,
            "changed_buffers": sorted(changed_buffers.get(i, set())),
            "directions": directions_by_identity.get(i, []),
        })

    total_pixels = h * w
    changed_fraction = float(changed_pixel.mean()) if total_pixels else 0.0

    return {
        "changes": changes,
        "identities": identities_out,
        "overview": {
            "changed_fraction": changed_fraction,
            "per_buffer_mean_abs_diff": per_buffer_change,
        },
        "closure_residuals": _closure_residuals(a, b),
        "layout_names": layout.names,
    }


def _geometry_items(
    layout: IdentityLayout,
    count_a: np.ndarray,
    count_b: np.ndarray,
    sumx_a: np.ndarray,
    sumy_a: np.ndarray,
    sumx_b: np.ndarray,
    sumy_b: np.ndarray,
) -> list[dict[str, Any]]:
    items: list[dict[str, Any]] = []
    for i, name in enumerate(layout.names):
        area_a = int(count_a[i])
        area_b = int(count_b[i])
        if area_a == 0 and area_b == 0:
            continue
        if area_a == 0 and area_b > 0:
            items.append({"who": name, "in": "id", "how": "appear",
                          "magnitude": float(area_b), "area": float(area_b)})
            continue
        if area_a > 0 and area_b == 0:
            items.append({"who": name, "in": "id", "how": "disappear",
                          "magnitude": float(area_a), "area": float(area_a)})
            continue
        # The empty background is not a semantic entity: its centroid moving
        # when a foreground object moves is not a semantic move.
        if name == "(空)":
            continue
        ca = (float(sumx_a[i] / count_a[i]), float(sumy_a[i] / count_a[i]))
        cb = (float(sumx_b[i] / count_b[i]), float(sumy_b[i] / count_b[i]))
        shift = float(np.hypot(cb[0] - ca[0], cb[1] - ca[1]))
        rel_area = (area_b - area_a) / max(area_a, 1)
        if abs(rel_area) > 0.005:
            items.append({"who": name, "in": "id", "how": "revealed" if rel_area > 0 else "covered",
                          "magnitude": abs(rel_area), "area": float(area_a + area_b)})
        elif shift > 0.5:
            items.append({"who": name, "in": "id", "how": "moved",
                          "magnitude": shift, "area": float(area_a + area_b)})
    return items


def _over_composite(bufs: list[np.ndarray]) -> np.ndarray:
    result_rgb: np.ndarray | None = None
    result_a: np.ndarray | None = None
    for buf in bufs:
        buf = np.asarray(buf, dtype=np.float32)
        if buf.ndim == 2:
            rgb = np.repeat(buf[:, :, None], 3, axis=2)
            alpha = np.ones(buf.shape, dtype=np.float32)
        elif buf.shape[2] >= 4:
            rgb = buf[:, :, :3]
            alpha = buf[:, :, 3:4]
        else:
            rgb = as_rgb_channels(buf)
            alpha = np.ones(buf.shape[:2] + (1,), dtype=np.float32)
        if result_rgb is None:
            result_rgb = rgb
            result_a = alpha
        else:
            result_rgb = rgb + (1.0 - alpha) * result_rgb
            result_a = alpha + (1.0 - alpha) * result_a
    if result_rgb is None:
        return np.zeros((1, 1, 3), dtype=np.float32)
    return result_rgb


def _closure_residuals(a: BufferGroup, b: BufferGroup) -> list[dict[str, Any]]:
    out: list[dict[str, Any]] = []
    for entry in a.manifest.get("compose", []):
        into = entry.get("into")
        op = entry.get("op")
        of = entry.get("of", [])
        if into not in a.buffers:
            continue
        target = as_rgb_channels(a.buffers[into])
        components = [a.buffers[x] for x in of if x in a.buffers]
        missing = [x for x in of if x not in a.buffers]
        if op == "sum":
            composed = sum((as_rgb_channels(c) for c in components)) if components else np.zeros_like(target)
        elif op == "over":
            composed = _over_composite(components)
            if composed.shape != target.shape:
                composed = np.zeros_like(target)
        else:
            continue
        resid = np.abs(composed - target)
        out.append({
            "into": into,
            "op": op,
            "of": list(of),
            "missing_components": missing,
            "mean_abs": float(resid.mean()) if resid.size else 0.0,
            "max_abs": float(resid.max()) if resid.size else 0.0,
        })
    return out

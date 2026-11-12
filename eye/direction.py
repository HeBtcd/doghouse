"""Numeric direction rules shared by the eye and documented in README.

Direction is determined from the mean color of an identity region before and
after, computed on linear-space buffers.  The rules are intentionally simple
and threshold-based so that carriers can predict them from their own geometry.

``directions_from_means`` reports brightness and temperature independently:
a light that turns warmer and dimmer is both ``darker`` and ``warmer``.  ``hue``
is a chroma shift off the warm/cool axis, reported only when temperature is not.
An empty list means no concrete direction (for example a pure geometry change
where the region's mean color did not change); callers then do not emit a
color-buffer change item, because the geometry is reported by the ``id``
buffer's ``revealed``/``covered``/``moved``.
"""
from __future__ import annotations

import numpy as np

BRIGHTNESS_REL = 0.01
TEMPERATURE_REL = 0.02
HUE_DEG = 10.0
SATURATION_MIN = 0.05
# Below this linear-space value both R and B are noise; the R/B ratio is meaningless.
TEMPERATURE_MIN = 1e-3


def directions_from_means(mean_a: np.ndarray, mean_b: np.ndarray) -> list[tuple[str, float]]:
    """(direction, magnitude) pairs for a linear RGB mean color change.  Magnitudes: relative
    luminance for brighter/darker, relative R/B ratio for warmer/cooler, degrees for hue."""
    eps = 1e-6
    a = np.asarray(mean_a, dtype=np.float64)
    b = np.asarray(mean_b, dtype=np.float64)

    def lum(v: np.ndarray) -> float:
        return float(0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2])

    out: list[tuple[str, float]] = []
    la, lb = lum(a), lum(b)
    rel_lum = (lb - la) / max(abs(la), eps)
    if abs(rel_lum) >= BRIGHTNESS_REL:
        out.append(("brighter" if rel_lum > 0 else "darker", abs(rel_lum)))

    ra, ba = float(a[0]), float(a[2])
    rb, bb = float(b[0]), float(b[2])
    if max(ra, ba, rb, bb) >= TEMPERATURE_MIN:
        ta, tb = (ra + eps) / (ba + eps), (rb + eps) / (bb + eps)
        rel_temp = (tb - ta) / max(abs(ta), eps)
        if abs(rel_temp) >= TEMPERATURE_REL:
            out.append(("warmer" if rel_temp > 0 else "cooler", abs(rel_temp)))
            return out

    def hue_deg(v: np.ndarray) -> float:
        r, g, bl = float(v[0]), float(v[1]), float(v[2])
        mx, mn = max(r, g, bl), min(r, g, bl)
        if mx - mn < 1e-9:
            return 0.0
        d = mx - mn
        if mx == r:
            h = 60.0 * (((g - bl) / d) % 6.0)
        elif mx == g:
            h = 60.0 * (((bl - r) / d) + 2.0)
        else:
            h = 60.0 * (((r - g) / d) + 4.0)
        return h

    ha, hb = hue_deg(a), hue_deg(b)
    mx_a = max(float(a[0]), float(a[1]), float(a[2]))
    mx_b = max(float(b[0]), float(b[1]), float(b[2]))
    mn_a = min(float(a[0]), float(a[1]), float(a[2]))
    mn_b = min(float(b[0]), float(b[1]), float(b[2]))
    sat_a = (mx_a - mn_a) / max(mx_a, eps)
    sat_b = (mx_b - mn_b) / max(mx_b, eps)
    hue_diff = abs(((hb - ha + 180.0) % 360.0) - 180.0)
    if min(sat_a, sat_b) >= SATURATION_MIN and hue_diff >= HUE_DEG:
        out.append(("hue", hue_diff))
    return out


def direction_matches(reported_how: str, intent_how: str) -> bool:
    if intent_how == "any":
        return True
    return reported_how == intent_how

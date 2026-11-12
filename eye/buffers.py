"""Buffer group reading for the eye.

A buffer group is a directory with a manifest.json and the files it lists.
This module only reads; it never writes.
"""
from __future__ import annotations

import json
import os
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np


# ---------------------------------------------------------------------------
# Errors
# ---------------------------------------------------------------------------

class BufferGroupError(Exception):
    """Base class for problems reading a buffer group."""


class UnreadableBuffer(BufferGroupError):
    """A declared buffer cannot be read (missing file or corrupt)."""


# ---------------------------------------------------------------------------
# PNG / EXR helpers
# ---------------------------------------------------------------------------

def _linear_from_srgb(x: np.ndarray) -> np.ndarray:
    """sRGB -> linear, working on float arrays in [0,1]."""
    x = np.asarray(x, dtype=np.float32)
    return np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4)


def read_png_float(path: Path) -> np.ndarray:
    """Read a PNG as a float32 array.

    Returns shape (H, W) for grayscale, (H, W, 3) for RGB, (H, W, 4) for RGBA.
    Values are normalized to [0, 1].
    """
    from PIL import Image

    try:
        im = Image.open(path)
        im.load()
    except Exception as exc:  # noqa: BLE001
        raise UnreadableBuffer(f"cannot read PNG {path}: {exc}") from exc

    arr = np.asarray(im)
    if arr.dtype == np.uint8:
        arr = arr.astype(np.float32) / 255.0
    elif arr.dtype == np.uint16:
        arr = arr.astype(np.float32) / 65535.0
    elif arr.dtype == np.float32 or arr.dtype == np.float64:
        arr = arr.astype(np.float32)
    else:
        raise UnreadableBuffer(f"unsupported PNG dtype {arr.dtype} in {path}")

    if arr.ndim == 2:
        arr = arr[:, :, None]
    return arr


def read_png_uint16(path: Path) -> np.ndarray:
    """Read a 16-bit (or 8-bit) grayscale PNG as uint16, shape (H, W)."""
    from PIL import Image

    try:
        im = Image.open(path)
        im.load()
    except Exception as exc:  # noqa: BLE001
        raise UnreadableBuffer(f"cannot read PNG {path}: {exc}") from exc

    arr = np.asarray(im)
    if arr.dtype == np.uint8:
        arr = arr.astype(np.uint16)
    elif arr.dtype == np.uint16:
        pass
    elif arr.dtype in (np.int32, np.int64):
        arr = arr.astype(np.uint16)
    else:
        raise UnreadableBuffer(f"unsupported id PNG dtype {arr.dtype} in {path}")
    if arr.ndim == 3:
        # If an RGB id slips through, take the first channel; ids are grayscale.
        arr = arr[:, :, 0]
    return arr


def read_exr_float(path: Path) -> np.ndarray:
    """Read an EXR as float32.

    Returns shape (H, W, C): C is 1 for a single channel, 3 for RGB,
    4 for RGBA. Multi-part files are not needed here; we read the first part.
    """
    import OpenEXR

    try:
        f = OpenEXR.File(str(path))
        channels = f.channels()
    except Exception as exc:  # noqa: BLE001
        raise UnreadableBuffer(f"cannot read EXR {path}: {exc}") from exc

    if not channels:
        raise UnreadableBuffer(f"EXR {path} has no channels")

    # Prefer a combined channel if the writer produced one.
    for key in ("RGBA", "RGB", "Y", "Z"):
        if key in channels:
            arr = np.asarray(channels[key].pixels)
            if arr.dtype != np.float32:
                arr = arr.astype(np.float32)
            if arr.ndim == 2:
                return arr[:, :, None]
            return arr

    # Reassemble separated R/G/B(/A) channels.
    names = list(channels.keys())
    parts = []
    for cname in ("R", "G", "B", "A"):
        if cname in channels:
            parts.append(np.asarray(channels[cname].pixels, dtype=np.float32))
    if parts:
        return np.stack(parts, axis=-1)

    # Fall back to the first channel.
    first = channels[names[0]]
    arr = np.asarray(first.pixels)
    if arr.dtype != np.float32:
        arr = arr.astype(np.float32)
    if arr.ndim == 2:
        return arr[:, :, None]
    return arr


def read_buffer_file(path: Path, spec: dict[str, Any]) -> np.ndarray:
    """Read a buffer file according to its manifest spec.

    `space` is not used for reading; it is informational.
    """
    fname = str(path)
    if fname.lower().endswith(".png"):
        # id buffers are integer; everything else is normalized float.
        return read_png_float(path)
    if fname.lower().endswith(".exr"):
        return read_exr_float(path)
    raise UnreadableBuffer(f"unsupported buffer file {path}")


def read_buffer(name: str, path: Path, spec: dict[str, Any]) -> np.ndarray:
    """Read a named buffer; ``id`` is read as an integer mask."""
    if name == "id":
        fname = str(path)
        if fname.lower().endswith(".png"):
            return read_png_uint16(path)
    return read_buffer_file(path, spec)


# ---------------------------------------------------------------------------
# Buffer group
# ---------------------------------------------------------------------------

@dataclass
class BufferGroup:
    directory: Path
    manifest: dict[str, Any]
    buffers: dict[str, np.ndarray] = field(default_factory=dict)
    ids: dict[int, str] = field(default_factory=dict)  # id number -> name

    @property
    def size(self) -> tuple[int, int]:
        s = self.manifest.get("size")
        return (int(s[0]), int(s[1]))

    @property
    def width(self) -> int:
        return self.size[0]

    @property
    def height(self) -> int:
        return self.size[1]

    def buffer_names(self) -> list[str]:
        return list(self.manifest.get("buffers", {}).keys())


def load_ids(manifest: dict[str, Any], directory: Path) -> dict[int, str]:
    """Load ids.json mapping number -> identity name."""
    buffers = manifest.get("buffers", {})
    id_spec = buffers.get("id", {})
    names_file = id_spec.get("names")
    if not names_file:
        return {}
    path = directory / names_file
    try:
        with open(path, "r", encoding="utf-8") as fh:
            raw = json.load(fh)
    except Exception as exc:  # noqa: BLE001
        raise UnreadableBuffer(f"cannot read ids file {path}: {exc}") from exc

    mapping: dict[int, str] = {}
    if isinstance(raw, dict):
        for key, value in raw.items():
            try:
                num = int(key)
            except (TypeError, ValueError):
                num = int(str(key))
            mapping[num] = str(value)
    elif isinstance(raw, list):
        for idx, value in enumerate(raw, start=1):
            mapping[idx] = str(value)
    return mapping


def load_manifest(directory: Path | str) -> dict[str, Any]:
    directory = Path(directory)
    manifest_path = directory / "manifest.json"
    try:
        with open(manifest_path, "r", encoding="utf-8") as fh:
            manifest = json.load(fh)
    except Exception as exc:  # noqa: BLE001
        raise BufferGroupError(f"cannot read manifest {manifest_path}: {exc}") from exc

    if manifest.get("eye") != "ygiah-eye/1":
        raise BufferGroupError(
            f"manifest eye is {manifest.get('eye')!r}, expected 'ygiah-eye/1'"
        )
    return manifest


def load_buffer_group(directory: Path | str) -> BufferGroup:
    directory = Path(directory)
    manifest = load_manifest(directory)

    buffers: dict[str, np.ndarray] = {}
    for name, spec in manifest.get("buffers", {}).items():
        file_name = spec.get("file")
        if not file_name:
            raise UnreadableBuffer(f"buffer {name!r} has no file in manifest")
        buffers[name] = read_buffer(name, directory / file_name, spec)

    ids = load_ids(manifest, directory)
    return BufferGroup(directory=directory, manifest=manifest, buffers=buffers, ids=ids)


# ---------------------------------------------------------------------------
# Small semantic helpers
# ---------------------------------------------------------------------------

def as_rgb_channels(arr: np.ndarray) -> np.ndarray:
    """Return an (H, W, 3) float32 RGB array from an (H, W, C) or (H, W)."""
    arr = np.asarray(arr)
    if arr.ndim == 2:
        out = np.repeat(arr[:, :, None].astype(np.float32), 3, axis=2)
        return out
    if arr.shape[2] == 1:
        return np.repeat(arr.astype(np.float32), 3, axis=2)
    if arr.shape[2] >= 3:
        out = arr[:, :, :3]
        if out.dtype != np.float32:
            out = out.astype(np.float32)
        return out
    return np.repeat(arr.astype(np.float32), 3, axis=2)


def luminance(rgb: np.ndarray) -> np.ndarray:
    """Linear luminance from an RGB float array (last axis is channel)."""
    rgb = np.asarray(rgb, dtype=np.float32)
    return (
        0.2126 * rgb[..., 0]
        + 0.7152 * rgb[..., 1]
        + 0.0722 * rgb[..., 2]
    )


def is_nearly_pure_color(color: np.ndarray) -> bool:
    """True when the color buffer is nearly a single color (unobserved)."""
    arr = np.asarray(color, dtype=np.float32)
    if arr.size == 0:
        return True
    rng = float(arr.max() - arr.min())
    return rng < (2.0 / 255.0)

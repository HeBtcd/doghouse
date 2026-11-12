#!/usr/bin/env python3
"""The eye: compare two buffer groups and report what changed.

Commands:
    look <A> [--top N] [--out <dir>]
    probe <A> (<x>,<y> | --rect x,y,w,h | --who <identity>) [--out <dir>]
    noise <A> <A2> --out <dir>
    diff <A> <B> [--floor <dir>/floor.json] [--expect <intent.json>] --out <dir>
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

_ROOT = Path(__file__).resolve().parents[1]
if str(_ROOT) not in sys.path:
    sys.path.insert(0, str(_ROOT))

from eye.buffers import (
    BufferGroup,
    UnreadableBuffer,
    load_buffer_group,
    load_manifest,
    read_buffer,
    is_nearly_pure_color,
)
from eye.analysis import analyze_diff, compute_noise_floor
from eye.report import build_report, format_terminal, write_crops
from eye.readout import format_look, format_probe, look, probe, region_mask, write_probe_crops


def _fail(msg: str, code: int = 1) -> int:
    print(msg, file=sys.stderr)
    return code


def _load_with_observation(dir_path: Path) -> tuple[BufferGroup | None, list[dict[str, Any]]]:
    """Load a group; collect observation failures instead of raising."""
    failures: list[dict[str, Any]] = []
    try:
        manifest = load_manifest(dir_path)
    except Exception as exc:  # noqa: BLE001
        return None, [{"message": str(exc)}]

    buffers: dict[str, Any] = {}
    for name, spec in manifest.get("buffers", {}).items():
        file_name = spec.get("file")
        if not file_name:
            failures.append({"message": f"buffer {name!r} has no file in manifest"})
            continue
        try:
            buffers[name] = read_buffer(name, dir_path / file_name, spec)
        except UnreadableBuffer as exc:
            failures.append({"message": f"unreadable buffer {name!r}: {exc}"})
        except Exception as exc:  # noqa: BLE001
            failures.append({"message": f"unreadable buffer {name!r}: {exc}"})

    if failures:
        return None, failures

    from eye.buffers import load_ids
    ids = load_ids(manifest, dir_path)
    group = BufferGroup(directory=dir_path, manifest=manifest, buffers=buffers, ids=ids)

    if "color" in buffers and is_nearly_pure_color(buffers["color"]):
        failures.append({"message": "color buffer is nearly pure (unobserved)"})
    return group, failures


def _guard_failures(ma: dict[str, Any], mb: dict[str, Any]) -> list[dict[str, Any]]:
    failures: list[dict[str, Any]] = []
    if ma.get("state") != mb.get("state"):
        failures.append({"message": f"state differs: {ma.get('state')!r} vs {mb.get('state')!r}"})
    if ma.get("size") != mb.get("size"):
        failures.append({"message": f"size differs: {ma.get('size')} vs {mb.get('size')}"})
    ba = list(ma.get("buffers", {}).keys())
    bb = list(mb.get("buffers", {}).keys())
    if ba != bb:
        failures.append({"message": f"buffer list differs: {ba} vs {bb}"})
    wa = ma.get("world")
    wb = mb.get("world")
    if wa is not None and wb is not None and wa != wb:
        failures.append({"message": f"world differs: {wa} vs {wb}"})
    return failures


def _sampling_note(ma: dict[str, Any], mb: dict[str, Any]) -> str | None:
    sa = ma.get("sampling")
    sb = mb.get("sampling")
    if sa is not None and sb is not None and sa != sb:
        return f"sampling differs: {sa} vs {sb}"
    return None


def cmd_noise(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(prog="eye noise")
    parser.add_argument("A")
    parser.add_argument("A2")
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)

    try:
        a = load_buffer_group(args.A)
        b = load_buffer_group(args.A2)
    except Exception as exc:  # noqa: BLE001
        return _fail(f"noise: {exc}")

    floor = compute_noise_floor(a, b)
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    with open(out_dir / "floor.json", "w", encoding="utf-8") as fh:
        json.dump(floor, fh, indent=2)

    lines: list[str] = []
    for name in a.buffer_names():
        if name == "id":
            continue
        stats = floor.get("buffers", {}).get(name)
        if stats:
            lines.append(
                f"{name}: p50={stats['p50']:.6f} p99={stats['p99']:.6f} "
                f"p99.9={stats['p99_9']:.6f} max={stats['max']:.6f}"
            )
    print("\n".join(lines))
    return 0


def cmd_diff(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(prog="eye diff")
    parser.add_argument("A")
    parser.add_argument("B")
    parser.add_argument("--floor")
    parser.add_argument("--expect")
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)

    # Load manifests for guards first.
    try:
        ma = load_manifest(args.A)
        mb = load_manifest(args.B)
    except Exception as exc:  # noqa: BLE001
        return _fail(f"diff: {exc}")

    guard_failures = _guard_failures(ma, mb)
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    if guard_failures:
        report = {
            "ok": False,
            "guard_failures": guard_failures,
            "observation_failures": [],
            "sampling_note": _sampling_note(ma, mb),
            "overview": {},
            "closure_residuals": [],
            "identities": [],
            "changes": [],
            "unexpected": [],
            "missing": [],
            "too_broad": [],
            "crops": [],
        }
        _write_report(out_dir, report)
        print(format_terminal(report, None, None))
        return 3

    a, obs_a = _load_with_observation(Path(args.A))
    b, obs_b = _load_with_observation(Path(args.B))
    observation_failures = obs_a + obs_b
    if a is None or b is None or observation_failures:
        report = {
            "ok": False,
            "guard_failures": [],
            "observation_failures": observation_failures,
            "sampling_note": _sampling_note(ma, mb),
            "overview": {},
            "closure_residuals": [],
            "identities": [],
            "changes": [],
            "unexpected": [],
            "missing": [],
            "too_broad": [],
            "crops": [],
        }
        _write_report(out_dir, report)
        print(format_terminal(report, None, None))
        return 2

    floor: dict[str, Any] | None = None
    if args.floor:
        with open(args.floor, "r", encoding="utf-8") as fh:
            floor = json.load(fh)

    intent: dict[str, Any] | None = None
    if args.expect:
        with open(args.expect, "r", encoding="utf-8") as fh:
            intent = json.load(fh)

    analysis = analyze_diff(a, b, floor)

    # Crops for identities that actually changed.
    changed_rows = [r for r in analysis["identities"] if r.get("changed_area", 0) > 0]
    crop_paths = write_crops(a, b, changed_rows, out_dir / "crops")

    report = build_report(
        a, b, analysis, [], observation_failures, intent, crop_paths, _sampling_note(ma, mb)
    )
    _write_report(out_dir, report)
    print(format_terminal(report, a, b))

    if report["unexpected"] or report["missing"] or report["too_broad"]:
        return 4
    return 0


def _load_one(path: str) -> tuple[BufferGroup | None, int]:
    group, failures = _load_with_observation(Path(path))
    if group is None or failures:
        for f in failures:
            print(f"observation: {f.get('message', f)}", file=sys.stderr)
        return None, 2
    return group, 0


def cmd_look(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(prog="eye look")
    parser.add_argument("A")
    parser.add_argument("--top", type=int, default=20)
    parser.add_argument("--out")
    args = parser.parse_args(argv)
    group, code = _load_one(args.A)
    if group is None:
        return code
    result = look(group, args.top)
    if args.out:
        Path(args.out).mkdir(parents=True, exist_ok=True)
        (Path(args.out) / "look.json").write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8")
    print(format_look(result))
    return 0


def cmd_probe(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(prog="eye probe")
    parser.add_argument("A")
    parser.add_argument("point", nargs="?")
    parser.add_argument("--rect")
    parser.add_argument("--who")
    parser.add_argument("--out")
    args = parser.parse_args(argv)
    group, code = _load_one(args.A)
    if group is None:
        return code
    point = tuple(int(v) for v in args.point.split(",")) if args.point else None
    rect = tuple(int(v) for v in args.rect.split(",")) if args.rect else None
    if sum(x is not None for x in (point, rect, args.who)) != 1:
        return _fail("probe: give exactly one of <x>,<y>, --rect, --who")
    mask = region_mask(group, point=point, rect=rect, who=args.who)
    if not mask.any():
        return _fail("probe: the region is empty or outside the frame")
    result = probe(group, mask)
    if args.out:
        out = Path(args.out)
        result["crops"] = write_probe_crops(group, mask, result, out / "crops")
        (out / "probe.json").write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8")
    print(format_probe(result))
    return 0


def _write_report(out_dir: Path, report: dict[str, Any]) -> None:
    with open(out_dir / "report.json", "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2)


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: eye.py <look|probe|noise|diff> ...", file=sys.stderr)
        return 1
    cmd = sys.argv[1]
    if cmd == "look":
        return cmd_look(sys.argv[2:])
    if cmd == "probe":
        return cmd_probe(sys.argv[2:])
    if cmd == "noise":
        return cmd_noise(sys.argv[2:])
    if cmd == "diff":
        return cmd_diff(sys.argv[2:])
    print(f"unknown command {cmd}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())

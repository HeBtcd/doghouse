#!/usr/bin/env python3
"""Generate pure-SVG logo, hero banners, and social previews for doghouse.

Pure Python 3 standard library; no external runtime dependencies.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT_DIR = Path(__file__).resolve().parent

# Exact Apple continuous squircle path (256x256 G2 superellipse).
TILE_D = (
    "M85.605,0L170.395,0C195.044,0 207.369,0 220.636,4.195C235.122,9.467 246.533,20.878 251.805,35.364"
    "C256,48.631 256,60.956 256,85.605L256,170.395C256,195.044 256,207.369 251.805,220.636"
    "C246.533,235.122 235.122,246.533 220.636,251.805C207.369,256 195.044,256 170.395,256"
    "L85.605,256C60.956,256 48.631,256 35.364,251.805C20.878,246.533 9.467,235.122 4.195,220.636"
    "C0,207.369 0,195.044 0,170.395L0,85.605C0,60.956 0,48.631 4.195,35.364"
    "C9.467,20.878 20.878,9.467 35.364,4.195C48.631,0 60.956,0 85.605,0Z"
)

# Cubic-Bezier standing hound silhouette (native bbox x in [34, 224], y in [41, 203]).
HOUND_D = (
    "M 62,130 "
    "C 52,126 42,118 35,108 "
    "C 32,103 37,98 43,101 "
    "C 52,106 60,113 74,113 "
    "C 96,113 122,111 142,106 "
    "C 150,104 155,95 157,80 "
    "C 159,66 158,53 161,44 "
    "C 163,39 170,40 173,47 "
    "C 177,55 180,66 184,72 "
    "C 188,75 198,77 216,80 "
    "C 223,81 225,89 218,93 "
    "C 208,97 195,97 184,101 "
    "C 177,104 176,118 175,134 "
    "C 174,154 174,175 174,194 "
    "C 174,200 168,203 162,203 "
    "C 157,203 155,198 155,193 "
    "C 155,174 154,158 152,150 "
    "C 146,154 134,154 120,152 "
    "C 104,150 91,148 83,152 "
    "C 78,155 77,168 74,194 "
    "C 73,200 67,203 61,203 "
    "C 56,203 55,197 56,191 "
    "C 58,171 58,151 62,130 Z"
)


def wrap_svg(w: int, h: int, inner: str, label: str = "doghouse") -> str:
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" '
        f'width="{w}" height="{h}" role="img" aria-label="{label}">\n'
        f"{inner}\n"
        f"</svg>\n"
    )


def hound_transform(paw_center_x: float, paw_y: float, scale: float) -> str:
    return f"translate({paw_center_x - 129.0 * scale:.2f}, {paw_y - 203.0 * scale:.2f}) scale({scale:.4f})"


def hound_bbox(cx: float, py: float, sc: float) -> tuple[float, float, float, float]:
    return (cx - 95.0 * sc, py - 162.0 * sc, cx + 95.0 * sc, py)


def build_logo() -> str:
    sc = 0.84
    tx_e, ty_e = 15, -6
    tx_m, ty_m = -9, 5
    gap_w = 8.5
    t_echo = f"translate({128 - 129 * sc + tx_e:.2f}, {128 - 122 * sc + ty_e:.2f}) scale({sc})"
    t_main = f"translate({128 - 129 * sc + tx_m:.2f}, {128 - 122 * sc + ty_m:.2f}) scale({sc})"
    inner = (
        "  <defs>\n"
        '    <linearGradient id="bg" x1="0.2" y1="0" x2="0.8" y2="1">\n'
        '      <stop offset="0%" stop-color="#FFFFFF"/>\n'
        '      <stop offset="100%" stop-color="#E7EBF1"/>\n'
        "    </linearGradient>\n"
        f'    <clipPath id="tile"><path d="{TILE_D}"/></clipPath>\n'
        '    <mask id="mask">\n'
        '      <rect width="256" height="256" fill="white"/>\n'
        f'      <path d="{HOUND_D}" transform="{t_main}" fill="black" stroke="black" '
        f'stroke-width="{gap_w / sc:.2f}" stroke-linejoin="round" stroke-linecap="round"/>\n'
        "    </mask>\n"
        "  </defs>\n"
        f'  <path d="{TILE_D}" fill="url(#bg)"/>\n'
        '  <g clip-path="url(#tile)">\n'
        f'    <path d="{HOUND_D}" transform="{t_echo}" fill="#FF3B00" mask="url(#mask)"/>\n'
        f'    <path d="{HOUND_D}" transform="{t_main}" fill="#141416"/>\n'
        "  </g>\n"
        f'  <path d="{TILE_D}" fill="none" stroke="#CBD3DF" stroke-width="4" clip-path="url(#tile)"/>'
    )
    return (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" '
        'width="256" height="256" fill="none" role="img" aria-label="doghouse">\n'
        f"{inner}\n"
        "</svg>\n"
    )


def build_banner(w: int, h: int, theme: str) -> str:
    is_dark = theme == "dark"
    bg = "#0C0E12" if is_dark else "#F5F7FA"
    main_col = "#F5F5F2" if is_dark else "#141416"
    trunk_col = "#2B313C" if is_dark else "#CBD3DF"
    tick_col = "#1E232B" if is_dark else "#DCE2EA"
    fork_col = "#FF3B00"
    pfx = f"dh-{w}-{theme[0]}-"

    if w == 1280:
        rail_y = 532
        upper_y = 248
        fork_x = 468
        fork_end_x = 695
        tick_step = 48
        tick_major = 22
        tick_minor = 10
        rail_sw = 3.0
        fork_sw = 4.0
        node_r = 9.0
        pre_ghosts = [(150, rail_y, 0.84, 0.13), (336, rail_y, 0.94, 0.27)]
        fork_ghosts = [(770, upper_y, 0.90, 0.28), (930, upper_y, 1.02, 0.56)]
        fork_hero = (1115, upper_y, 1.16)
        main_hero = (770, rail_y, 1.26)
        halo_w = 16.0
    else:
        rail_y = 286
        upper_y = 136
        fork_x = 318
        fork_end_x = 472
        tick_step = 32
        tick_major = 14
        tick_minor = 6
        rail_sw = 2.2
        fork_sw = 3.0
        node_r = 6.5
        pre_ghosts = [(102, rail_y, 0.45, 0.13), (226, rail_y, 0.50, 0.27)]
        fork_ghosts = [(528, upper_y, 0.48, 0.28), (640, upper_y, 0.55, 0.56)]
        fork_hero = (766, upper_y, 0.62)
        main_hero = (530, rail_y, 0.66)
        halo_w = 10.0

    mb = hound_bbox(*main_hero)
    fb = hound_bbox(*fork_hero)
    assert fb[3] < mb[1]
    assert fb[1] > 28

    ticks = []
    for i, x in enumerate(range(0, w + 1, tick_step)):
        th = tick_major if (i % 4 == 0) else tick_minor
        op = 0.95 if (i % 4 == 0) else 0.58
        ticks.append(
            f'  <line x1="{x}" y1="{rail_y + 11}" x2="{x}" y2="{rail_y + 11 + th}" '
            f'stroke="{tick_col}" stroke-width="1.5" stroke-opacity="{op:.2f}"/>'
        )
    page_guides = [
        f'  <line x1="{x}" y1="0" x2="{x}" y2="{rail_y}" stroke="{tick_col}" '
        f'stroke-width="1" stroke-opacity="0.34" stroke-dasharray="4,8"/>'
        for x in range(tick_step * 2, fork_x, tick_step * 2)
    ]

    c1x = fork_x + (fork_end_x - fork_x) * 0.50
    c2x = fork_x + (fork_end_x - fork_x) * 0.42
    fork_d = f"M {fork_x},{rail_y} C {c1x:.1f},{rail_y} {c2x:.1f},{upper_y} {fork_end_x},{upper_y} L {w + 10},{upper_y}"

    upper_ticks = [
        f'  <line x1="{x}" y1="{upper_y + 7}" x2="{x}" y2="{upper_y + 7 + (11 if (i % 4 == 0) else 5)}" '
        f'stroke="{fork_col}" stroke-width="1.4" stroke-opacity="0.40"/>'
        for i, x in enumerate(range(int(fork_end_x), w + 1, tick_step))
    ]

    if is_dark:
        glow = (
            "  <defs>\n"
            f'    <radialGradient id="{pfx}glow" cx="{fork_hero[0] / w:.2f}" cy="{upper_y / h:.2f}" r="0.34">'
            '<stop offset="0%" stop-color="#FF3B00" stop-opacity="0.11"/>'
            '<stop offset="100%" stop-color="#FF3B00" stop-opacity="0"/>'
            "</radialGradient>\n"
        )
    else:
        glow = "  <defs>\n"

    t_main_hero = hound_transform(*main_hero)
    t_fork_hero = hound_transform(*fork_hero)

    masks = (
        f'    <mask id="{pfx}mh">'
        f'<rect width="{w}" height="{h}" fill="white"/>'
        f'<path d="{HOUND_D}" transform="{t_main_hero}" fill="black" stroke="black" '
        f'stroke-width="{halo_w / main_hero[2]:.2f}" stroke-linejoin="round" stroke-linecap="round"/>'
        "</mask>\n"
        f'    <mask id="{pfx}fh">'
        f'<rect width="{w}" height="{h}" fill="white"/>'
        f'<path d="{HOUND_D}" transform="{t_fork_hero}" fill="black" stroke="black" '
        f'stroke-width="{(halo_w * 0.85) / fork_hero[2]:.2f}" stroke-linejoin="round" stroke-linecap="round"/>'
        "</mask>\n"
        "  </defs>\n"
    )

    pre_els = [
        f'  <path d="{HOUND_D}" transform="{hound_transform(cx, py, sc)}" fill="{main_col}" fill-opacity="{op:.2f}"/>'
        for cx, py, sc, op in pre_ghosts
    ]
    fork_ghost_els = [
        f'  <path d="{HOUND_D}" transform="{hound_transform(cx, py, sc)}" fill="{fork_col}" '
        f'fill-opacity="{op:.2f}" mask="url(#{pfx}mh)"/>'
        for cx, py, sc, op in fork_ghosts
    ]

    inner = (
        glow
        + masks
        + f'  <rect width="{w}" height="{h}" fill="{bg}"/>\n'
        + (f'  <rect width="{w}" height="{h}" fill="url(#{pfx}glow)"/>\n' if is_dark else "")
        + "\n".join(page_guides)
        + "\n"
        + "\n".join(ticks)
        + "\n"
        + "\n".join(upper_ticks)
        + "\n"
        + f'  <g mask="url(#{pfx}mh)">\n'
        + f'    <line x1="-10" y1="{rail_y}" x2="{w + 10}" y2="{rail_y}" stroke="{trunk_col}" stroke-width="{rail_sw}"/>\n'
        + f'    <g mask="url(#{pfx}fh)">\n'
        + f'      <path d="{fork_d}" fill="none" stroke="{fork_col}" stroke-width="{fork_sw}" stroke-linecap="round"/>\n'
        + "    </g>\n"
        + "  </g>\n"
        + f'  <circle cx="{fork_x}" cy="{rail_y}" r="{node_r}" fill="{bg}" stroke="{fork_col}" stroke-width="{fork_sw}"/>\n'
        + f'  <circle cx="{fork_x}" cy="{rail_y}" r="{node_r * 0.36:.1f}" fill="{fork_col}"/>\n'
        + "\n".join(pre_els)
        + "\n"
        + "\n".join(fork_ghost_els)
        + "\n"
        + f'  <path d="{HOUND_D}" transform="{t_fork_hero}" fill="{fork_col}"/>\n'
        + f'  <path d="{HOUND_D}" transform="{t_main_hero}" fill="{main_col}"/>'
    )
    return wrap_svg(w, h, inner)


def render_all() -> dict[str, str]:
    return {
        "logo.svg": build_logo(),
        "hero-dark.svg": build_banner(880, 336, "dark"),
        "hero-light.svg": build_banner(880, 336, "light"),
        "og-dark.svg": build_banner(1280, 640, "dark"),
        "og-light.svg": build_banner(1280, 640, "light"),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify on-disk SVGs match generated output byte-for-byte.",
    )
    args = parser.parse_args(argv)

    assets = render_all()
    if args.check:
        ok = True
        for name, content in assets.items():
            path = OUT_DIR / name
            if not path.exists():
                print(f"MISSING {name}", file=sys.stderr)
                ok = False
            elif path.read_text(encoding="utf-8") != content:
                print(f"DIFF {name}", file=sys.stderr)
                ok = False
            else:
                print(f"OK {name} ({len(content.encode('utf-8'))} B)")
        return 0 if ok else 1

    for name, content in assets.items():
        path = OUT_DIR / name
        path.write_text(content, encoding="utf-8")
        print(f"WROTE {name} ({len(content.encode('utf-8'))} B)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

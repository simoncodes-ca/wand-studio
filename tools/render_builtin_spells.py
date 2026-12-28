#!/usr/bin/env python3
"""Render golden-glow gesture illustrations for the built-in wand spells."""

import math
from pathlib import Path
import cairo
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
SPELLS_DIR = ROOT / "web/static/spells"
SIZE = 220
SCALE = 2  # Supersample 2x for crisp anti-aliasing
W = SIZE * SCALE

# Palette sampled from web/static/spells/expelliarmus.png
GLOW_COLOR = (246 / 255, 231 / 255, 189 / 255)
STROKE_COLOR = (250 / 255, 235 / 255, 192 / 255)
CORE_COLOR = (255 / 255, 248 / 255, 218 / 255)


def surface_to_pil(surface):
    data = surface.get_data()
    # Cairo FORMAT_ARGB32 is premultiplied BGRA on little-endian; convert to straight RGBA.
    buf = bytes(data)
    out = bytearray(len(buf))
    for i in range(0, len(buf), 4):
        b, g, r, a = buf[i], buf[i + 1], buf[i + 2], buf[i + 3]
        if a == 0:
            continue
        if a == 255:
            out[i], out[i + 1], out[i + 2], out[i + 3] = r, g, b, 255
        else:
            out[i] = min(255, (r * 255 + a // 2) // a)
            out[i + 1] = min(255, (g * 255 + a // 2) // a)
            out[i + 2] = min(255, (b * 255 + a // 2) // a)
            out[i + 3] = a
    return Image.frombytes("RGBA", (W, W), bytes(out))


def trim_tail(pts, dist):
    """Shorten a polyline from its end by `dist` pixels so the line cap stays inside the arrowhead."""
    remaining = dist
    trimmed = list(pts)
    while len(trimmed) > 2 and remaining > 0:
        ax, ay = trimmed[-2]
        bx, by = trimmed[-1]
        seg = math.hypot(bx - ax, by - ay)
        if seg <= remaining:
            trimmed.pop()
            remaining -= seg
        else:
            frac = (seg - remaining) / seg
            trimmed[-1] = (ax + (bx - ax) * frac, ay + (by - ay) * frac)
            remaining = 0
    if len(trimmed) == 2 and remaining > 0:
        ax, ay = trimmed[0]
        bx, by = trimmed[1]
        seg = math.hypot(bx - ax, by - ay)
        if seg > remaining:
            frac = (seg - remaining) / seg
            trimmed[1] = (ax + (bx - ax) * frac, ay + (by - ay) * frac)
    return trimmed


def draw_polyline(ctx, pts):
    ctx.move_to(*pts[0])
    for x, y in pts[1:]:
        ctx.line_to(x, y)


def draw_chevron(ctx, tip, angle_rad, length=34, wing=20, notch=10):
    """Draw a barbed arrowhead matching the Magic Caster Wand app icons."""
    cx, cy = tip
    ca, sa = math.cos(angle_rad), math.sin(angle_rad)
    # Direction pointing backward from tip
    bx, by = -ca, -sa
    px, py = -sa, ca  # perpendicular

    left_wing = (cx + bx * length + px * wing, cy + by * length + py * wing)
    right_wing = (cx + bx * length - px * wing, cy + by * length - py * wing)
    inner_notch = (cx + bx * (length - notch), cy + by * (length - notch))

    ctx.move_to(cx, cy)
    ctx.line_to(*left_wing)
    ctx.line_to(*inner_notch)
    ctx.line_to(*right_wing)
    ctx.close_path()
    ctx.fill()


def cubic_bezier(p0, p1, p2, p3, steps=40):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        mt = 1 - t
        x = mt**3 * p0[0] + 3 * mt**2 * t * p1[0] + 3 * mt * t**2 * p2[0] + t**3 * p3[0]
        y = mt**3 * p0[1] + 3 * mt**2 * t * p1[1] + 3 * mt * t**2 * p2[1] + t**3 * p3[1]
        pts.append((x, y))
    return pts


def render_spell(filename, polyline, mid_arrows=()):
    # Scale coordinates from 220-space to supersampled space
    pts = [(x * SCALE, y * SCALE) for x, y in polyline]

    def paint_geometry(color, width, alpha=1.0, dot_r=17.5, arrow_scale=1.0):
        surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, W)
        ctx = cairo.Context(surf)
        ctx.set_line_cap(cairo.LINE_CAP_ROUND)
        ctx.set_line_join(cairo.LINE_JOIN_ROUND)
        ctx.set_source_rgba(*color, alpha)

        # Shorten end by arc length so the round line cap stays cleanly inside the arrowhead
        end_ang = math.atan2(pts[-1][1] - pts[-2][1], pts[-1][0] - pts[-2][0])
        trimmed = trim_tail(pts, 22 * arrow_scale)

        draw_polyline(ctx, trimmed)
        ctx.set_line_width(width)
        ctx.stroke()

        # Start dot
        ctx.arc(pts[0][0], pts[0][1], dot_r, 0, math.tau)
        ctx.fill()

        # Mid-stroke directional chevrons
        for frac in mid_arrows:
            idx = max(1, min(len(pts) - 2, int(round(frac * (len(pts) - 1)))))
            ang = math.atan2(pts[idx + 1][1] - pts[idx - 1][1], pts[idx + 1][0] - pts[idx - 1][0])
            draw_chevron(ctx, pts[idx], ang, length=26 * arrow_scale, wing=17 * arrow_scale, notch=13 * arrow_scale)

        # End arrowhead
        draw_chevron(ctx, pts[-1], end_ang, length=38 * arrow_scale, wing=21 * arrow_scale, notch=11 * arrow_scale)
        return surface_to_pil(surf)

    wide_glow = paint_geometry(GLOW_COLOR, width=22, alpha=0.45, dot_r=21, arrow_scale=1.08).filter(
        ImageFilter.GaussianBlur(radius=14)
    )
    tight_glow = paint_geometry(GLOW_COLOR, width=16, alpha=0.55, dot_r=19, arrow_scale=1.03).filter(
        ImageFilter.GaussianBlur(radius=5)
    )
    body = paint_geometry(STROKE_COLOR, width=13, alpha=0.98, dot_r=17.5, arrow_scale=1.0)
    core = paint_geometry(CORE_COLOR, width=5.5, alpha=0.65, dot_r=12.5, arrow_scale=0.82).filter(
        ImageFilter.GaussianBlur(radius=1.2)
    )

    out = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    for layer in (wide_glow, tight_glow, body, core):
        out = Image.alpha_composite(out, layer)

    out = out.resize((SIZE, SIZE), Image.Resampling.LANCZOS)
    out.save(SPELLS_DIR / filename, "PNG", optimize=True)


def main():
    # 1. Protego: straight downward stroke
    render_spell("protego.png", [(110, 32), (110, 188)])

    # 2. Serpensortia: straight upward stroke
    render_spell("serpensortia.png", [(110, 188), (110, 32)])

    # 3. Lumos: inverted V (up-right, then down-right)
    lumos_pts = (
        [(50 + (110 - 50) * i / 20, 178 + (38 - 178) * i / 20) for i in range(21)]
        + [(110 + (170 - 110) * i / 20, 38 + (178 - 38) * i / 20) for i in range(1, 21)]
    )
    render_spell("lumos.png", lumos_pts, mid_arrows=(0.25,))

    # 4. Nox: arch up-right, curl back counterclockwise, sweep right-up
    nox_pts = (
        cubic_bezier((34, 154), (48, 72), (114, 58), (130, 88), 32)
        + cubic_bezier((130, 88), (102, 62), (76, 114), (92, 146), 28)[1:]
        + cubic_bezier((92, 146), (112, 176), (160, 152), (190, 108), 32)[1:]
    )
    render_spell("nox.png", nox_pts)

    # 5. Colovaria: inverted V peak then curved tail sweeping left and down
    colovaria_pts = (
        [(48 + (108 - 48) * i / 18, 134 + (32 - 134) * i / 18) for i in range(19)]
        + [(108 + (172 - 108) * i / 18, 32 + (134 - 32) * i / 18) for i in range(1, 19)]
        + cubic_bezier((172, 134), (132, 118), (94, 134), (88, 190), 28)[1:]
    )
    render_spell("colovaria.png", colovaria_pts)

    print("Rendered 5 golden built-in spell illustrations.")


if __name__ == "__main__":
    main()

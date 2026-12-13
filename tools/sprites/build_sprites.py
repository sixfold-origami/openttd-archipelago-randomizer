#!/usr/bin/env python3
"""Builds game/media/baseset/archipelago.grf, the game's own Archipelago sprites, from the images in src/.

Run with the Python that has nml installed (for example `uv tool run --from nml python build_sprites.py`).
Every sprite gets an 8bpp version in the DOS palette, which base graphics require, plus 32bpp versions
at 1x, 2x and 4x so it stays sharp at every interface scale.
"""

import math
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image
import nml.palette

HERE = Path(__file__).resolve().parent
OUTPUT = HERE.parent.parent / "game" / "media" / "baseset" / "archipelago.grf"

# Palette indices from here on are animated and must not be used for static pixels.
PALETTE_ANIMATED_START = 0xE3

# Tile-sized sprites are drawn from a tile's northern corner, like ground sprites.
TILE_W, TILE_H = 64, 31
TILE_XOFS = -31

# Star looks per Progressive Star Visibility level, as (fill, edge) target colours; None means no fill.
STAR_LOOKS = [
    (None, (16, 16, 16)),             # Level 0: a thin dark outline that is easy to overlook.
    ((232, 184, 16), (184, 120, 24)), # Level 1: dull yellow with an amber edge.
    ((252, 60, 252), (176, 32, 176)), # Level 2: bright magenta with a darker edge.
]
STAR_VARIANTS = [(10, 4, 0.0, False), (9, 4, 18.0, False), (8, 3, -10.0, True)]  # outer, inner, rotation, sparkles
# Per look: how much bigger than the first one it is, and the centre on the tile that leaves room for it.
STAR_SCALES = [1, 1, 2]
STAR_CENTRES = [(31, 18), (31, 18), (31, 16)]
SPARKLES = [(-14, -4), (14, -2), (-12, 6), (13, 7), (0, -12), (-6, -10), (7, -9), (-3, 10), (5, 10)]

ZOOMS = [("ZOOM_LEVEL_NORMAL", 1), ("ZOOM_LEVEL_IN_2X", 2), ("ZOOM_LEVEL_IN_4X", 4)]


def dos_palette():
    raw = nml.palette.raw_palette_data[0]
    return [tuple(raw[i:i + 3]) for i in range(0, 768, 3)]


def to_8bpp(image: Image.Image, palette) -> Image.Image:
    """Map an RGBA image onto the DOS palette, with index 0 for transparency."""
    out = Image.new("P", image.size, 0)
    flat = []
    for colour in palette:
        flat.extend(colour)
    out.putpalette(flat)
    candidates = range(1, PALETTE_ANIMATED_START)
    for y in range(image.height):
        for x in range(image.width):
            r, g, b, a = image.getpixel((x, y))
            if a < 128:
                continue
            best = min(candidates, key=lambda i: (palette[i][0] - r) ** 2 * 2 + (palette[i][1] - g) ** 2 * 4 + (palette[i][2] - b) ** 2 * 3)
            out.putpixel((x, y), best)
    return out


def nearest(palette, rgb):
    """The closest static, non-company palette index to an RGB colour."""
    company = range(0xC6, 0xCE)
    candidates = [i for i in range(1, PALETTE_ANIMATED_START) if i not in company]
    return min(candidates, key=lambda i: sum((a - b) ** 2 for a, b in zip(palette[i], rgb)))


def star_points(centre, outer, inner, rotation):
    cx, cy = centre
    points = []
    for k in range(10):
        radius = outer if k % 2 == 0 else inner
        angle = math.radians(rotation) - math.pi / 2 + k * math.pi / 5
        # Squash vertically so the star lies flat on the isometric tile.
        points.append((cx + radius * math.cos(angle), cy + radius * math.sin(angle) * 0.5 * 1.4))
    return points


def draw_star(palette, look, variant) -> Image.Image:
    from PIL import ImageDraw
    fill_rgb, edge_rgb = STAR_LOOKS[look]
    outer, inner, rotation, sparkles = STAR_VARIANTS[variant]
    scale, (cx, cy) = STAR_SCALES[look], STAR_CENTRES[look]
    image = Image.new("P", (TILE_W, TILE_H), 0)
    flat = []
    for colour in palette:
        flat.extend(colour)
    image.putpalette(flat)
    draw = ImageDraw.Draw(image)
    edge = nearest(palette, edge_rgb)
    fill = nearest(palette, fill_rgb) if fill_rgb is not None else None
    draw.polygon(star_points((cx, cy), outer * scale, inner * scale, rotation), fill=fill, outline=edge)
    if sparkles:
        for dx, dy in SPARKLES:
            x, y = cx + dx * scale, cy + (dy // 2 + (dy > 0)) * scale
            draw.rectangle([x, y, x + scale - 1, y + scale - 1], fill=fill if fill is not None else edge)
    return image


# Ruins: broken stone pillars on a scatter of rubble, drawn standing on the tile like a small building.
RUIN_W, RUIN_H = 64, 56
RUIN_YOFS = -(RUIN_H - TILE_H)
STONE_LIGHT, STONE_MID, STONE_DARK, MOSS = (188, 176, 152), (140, 130, 110), (92, 86, 74), (96, 116, 60)
# Per variant: pillars as (x on tile, y on tile, width, height), all in sprite pixels from the tile's top corner.
RUIN_VARIANTS = [
    [(18, 14, 6, 18), (30, 18, 6, 11), (42, 13, 6, 22)],
    [(22, 12, 8, 14), (38, 16, 6, 24)],
    [(14, 16, 5, 9), (26, 10, 6, 20), (36, 20, 5, 7), (45, 15, 6, 15)],
]


def draw_ruin(palette, variant) -> Image.Image:
    import random
    from PIL import ImageDraw
    rng = random.Random(variant)
    image = Image.new("P", (RUIN_W, RUIN_H), 0)
    flat = []
    for colour in palette:
        flat.extend(colour)
    image.putpalette(flat)
    draw = ImageDraw.Draw(image)
    light, mid, dark, moss = (nearest(palette, c) for c in (STONE_LIGHT, STONE_MID, STONE_DARK, MOSS))
    top = RUIN_H - TILE_H

    # Rubble scattered over the diamond of the tile.
    for _ in range(70):
        x, y = rng.randint(8, 56), rng.randint(6, 26)
        if abs(x - 32) / 32 + abs(y - 15.5) / 15.5 > 0.85:
            continue
        colour = rng.choice([light, mid, mid, dark, moss])
        draw.rectangle([x, top + y, x + rng.randint(0, 1), top + y], fill=colour)

    # Pillars, back to front so nearer ones overlap farther ones.
    for x, y, w, h in sorted(RUIN_VARIANTS[variant], key=lambda p: p[1]):
        base = top + y
        half = w // 2
        draw.rectangle([x, base - h, x + half - 1, base], fill=light)
        draw.rectangle([x + half, base - h, x + w - 1, base], fill=dark)
        # A broken, uneven top.
        for i in range(w):
            notch = rng.randint(0, 3)
            draw.line([x + i, base - h, x + i, base - h + notch], fill=0)
        draw.line([x, base - h + 3, x + w - 1, base - h + 3], fill=mid)
        if rng.random() < 0.6:
            draw.point((x + rng.randint(0, w - 1), base - rng.randint(1, h // 2)), fill=moss)
    return image


def main() -> int:
    palette = dos_palette()
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        base_lines, alt_blocks, star_lines = [], {zoom: [] for zoom, _ in ZOOMS}, []
        count = 0

        # Sprite 0: the toolbar logo, with sharp 32bpp versions for every interface scale.
        logo = Image.open(HERE / "src" / "archipelago_logo.png").convert("RGBA")
        size = 20
        to_8bpp(logo.resize((size, size), Image.LANCZOS), palette).save(tmp / "logo_8.png")
        base_lines.append(f'    [0, 0, {size}, {size}, 0, 0, "logo_8.png"]')
        for zoom, scale in ZOOMS:
            px = size * scale
            logo.resize((px, px), Image.LANCZOS).save(tmp / f"logo_32_{scale}x.png")
            alt_blocks[zoom].append(f'    [0, 0, {px}, {px}, 0, 0, "logo_32_{scale}x.png"]')
        count += 1

        # Sprites 1-9: stars, three variants for each visibility look.
        for look in range(len(STAR_LOOKS)):
            for variant in range(len(STAR_VARIANTS)):
                name = f"star_{look}_{variant}.png"
                draw_star(palette, look, variant).save(tmp / name)
                star_lines.append(f'    [0, 0, {TILE_W}, {TILE_H}, {TILE_XOFS}, 0, "{name}"]')
                count += 1

        # The block's default file is required by nml but every sprite names its own file anyway.
        # Sprites 10-12: ruins.
        ruin_lines = []
        for variant in range(len(RUIN_VARIANTS)):
            name = f"ruin_{variant}.png"
            draw_ruin(palette, variant).save(tmp / name)
            ruin_lines.append(f'    [0, 0, {RUIN_W}, {RUIN_H}, {TILE_XOFS}, {RUIN_YOFS}, "{name}"]')
            count += 1

        # Alternative sprites must cover a whole block, so sprites without them get a block of their own.
        nml_source = ['base_graphics archipelago_logo(0, "logo_8.png") {', *base_lines, "}"]
        for zoom, scale in ZOOMS:
            nml_source += [f"alternative_sprites(archipelago_logo, {zoom}, BIT_DEPTH_32BPP) {{", *alt_blocks[zoom], "}"]
        nml_source += [f'base_graphics archipelago_stars({len(base_lines)}, "star_0_0.png") {{', *star_lines, "}"]
        nml_source += [f'base_graphics archipelago_ruins({len(base_lines) + len(star_lines)}, "ruin_0.png") {{', *ruin_lines, "}"]
        (tmp / "archipelago.nml").write_text("\n".join(nml_source) + "\n")

        result = subprocess.run([sys.executable, "-W", "ignore", "-m", "nml.main", "--quiet", "--grf", str(OUTPUT), "archipelago.nml"], cwd=tmp)
        if result.returncode != 0:
            return result.returncode
        for look in range(len(STAR_LOOKS)):
            draw_star(palette, look, 0).convert("RGBA").resize((TILE_W * 4, TILE_H * 4), Image.NEAREST).save(HERE / f"preview_star_{look}.png")
        for variant in range(len(RUIN_VARIANTS)):
            draw_ruin(palette, variant).convert("RGBA").resize((RUIN_W * 4, RUIN_H * 4), Image.NEAREST).save(HERE / f"preview_ruin_{variant}.png")
    print(f"wrote {OUTPUT} ({count} sprites)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

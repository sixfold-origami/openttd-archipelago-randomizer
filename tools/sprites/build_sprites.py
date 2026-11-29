#!/usr/bin/env python3
"""Builds game/media/baseset/archipelago.grf, the game's own Archipelago sprites, from the images in src/.

Run with the Python that has nml installed (for example `uv tool run --from nml python build_sprites.py`).
Every sprite gets an 8bpp version in the DOS palette, which base graphics require, plus 32bpp versions
at 1x, 2x and 4x so it stays sharp at every interface scale.
"""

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

# Order matters: a sprite's position is its offset from SPR_ARCHIPELAGO_BASE in the game.
SPRITES = [
    ("toolbar_logo", "archipelago_logo.png", 20),
]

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


def main() -> int:
    palette = dos_palette()
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        base_lines, alt_blocks = [], {zoom: [] for zoom, _ in ZOOMS}
        for name, source, size in SPRITES:
            image = Image.open(HERE / "src" / source).convert("RGBA")
            to_8bpp(image.resize((size, size), Image.LANCZOS), palette).save(tmp / f"{name}_8.png")
            base_lines.append(f'    [0, 0, {size}, {size}, 0, 0, "{name}_8.png"]')
            for zoom, scale in ZOOMS:
                px = size * scale
                image.resize((px, px), Image.LANCZOS).save(tmp / f"{name}_32_{scale}x.png")
                alt_blocks[zoom].append(f'    [0, 0, {px}, {px}, 0, 0, "{name}_32_{scale}x.png"]')

        # The block's default file is required by nml but every sprite names its own file anyway.
        nml_source = [f'base_graphics archipelago_sprites(0, "{SPRITES[0][0]}_8.png") {{', *base_lines, "}"]
        for zoom, scale in ZOOMS:
            nml_source += [f"alternative_sprites(archipelago_sprites, {zoom}, BIT_DEPTH_32BPP) {{", *alt_blocks[zoom], "}"]
        (tmp / "archipelago.nml").write_text("\n".join(nml_source) + "\n")

        result = subprocess.run([sys.executable, "-m", "nml.main", "--quiet", "--grf", str(OUTPUT), "archipelago.nml"], cwd=tmp)
        if result.returncode != 0:
            return result.returncode
    print(f"wrote {OUTPUT} ({len(SPRITES)} sprites)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

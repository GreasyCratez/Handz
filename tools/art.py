"""Handz artwork that is not part of the rendered panel, drawn from code (Pillow + NumPy): the (invisible) puck of the touch pad, the ripples of a struck skin, and the Sounds mode tile's background, cut from our own renders.
"""
from functools import lru_cache
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

import panel
import panel_geom as G

HERE = Path(__file__).resolve().parent


@lru_cache(None)
def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(str(HERE / "fonts" / name), size)


def mark(z=40):
    """the XYPad's puck: nothing at all. The pad has no release event, so a visible puck would sit where the last touch was (or,
    at rest, on the frame of the table); the ring running out on the struck drum shows the touch instead."""
    return Image.new("RGBA", (z, z))


def ripples(z=None, s=3):
    """film strip: nothing, then a ring running out to the rim and fading"""
    z = z or G.PIC
    strip = Image.new("RGBA", (z, z * panel.LEVELS))
    for lv, (r, a, w) in enumerate(((48, 235, 6), (76, 175, 5), (103, 105, 4)), start=1):
        im = Image.new("RGBA", (z * s, z * s))
        d = ImageDraw.Draw(im)
        c = z * s / 2.0
        d.ellipse([c - (r + 3) * s, c - (r + 3) * s, c + (r + 3) * s, c + (r + 3) * s], outline=(60, 28, 14, a // 2), width=(w + 6) * s)
        d.ellipse([c - r * s, c - r * s, c + r * s, c + r * s], outline=(255, 248, 232, a), width=w * s)
        im = im.filter(ImageFilter.GaussianBlur(0.8 * s))
        strip.paste(im.resize((z, z), Image.LANCZOS), (0, lv * z))
    return strip


def tile_art(w=1080, h=440):
    """Background for the Sounds mode tile: conga, tabla and shaker on the clay table."""
    im = Image.new("RGBA", (w, h), G.CREAM + (255,))
    drums = Image.open(HERE / "chassis/drums.png").convert("RGBA")
    p = G.PIC
    for name, x, y, size in (("Djembe", -20, 30, 440), ("Tabla High", 660, -30, 440), ("Shaker", 360, 150, 330), ("Tambourine", 760, 230, 300)):
        n = panel.INSTR.index(name)
        im.alpha_composite(drums.crop((0, n * p, p, (n + 1) * p)).resize((size, size), Image.LANCZOS), (x, y))
    return im.convert("RGB")

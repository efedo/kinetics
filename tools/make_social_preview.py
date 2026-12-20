"""Draws docs/social-preview.png (1280 x 640), the picture GitHub shows for the
repository in topic lists and in links: the icon, the name and what the program
does, beside a fit the program made. Upload it under Settings > General >
Social preview.

Topic lists show the picture at the card's width (up to about 908 pixels) but
at most 275 pixels high, centred: at that width only rows 126 to 514 show, and
narrower cards show more. Everything is drawn between SAFE_TOP and
SAFE_BOTTOM, and only the background outside, so no card shows text cut
through. Link previews show the whole picture.

The pictures are screenshots the desktop program takes of itself (--screenshot),
so build it first (for example with the x64-release preset), then run from the
repository root:

    python tools/make_social_preview.py [--program PATH] [--shots DIR] [--out PATH]

--shots keeps the screenshots in DIR, and reuses any already there.
Needs Pillow. The text is set in Segoe UI (Windows), else DejaVu Sans.
"""

import argparse
import os
import pathlib
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from make_icon import raster  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
W, H = 1280, 640
SAFE_TOP, SAFE_BOTTOM = 136, 504

# Background: dark navy at the top left to dark teal at the bottom right, the
# icon's blue-to-teal in the dark.
BG_A, BG_B = (11, 19, 36), (8, 47, 52)
TEXT = (241, 245, 249)
MUTED = (148, 163, 184)
TEAL = (94, 234, 212)

# The screenshots, and the part of each that is shown: (left, top, right, bottom)
# in the screenshot's pixels. The crops follow the layout at these sizes.
COMPETITIVE = ["--import", "examples/inhibition_kinds/competitive.csv", "--model", "m", "--fit",
               "--tab", "results", "--size", "1200x1300", "--theme", "light"]
SHOTS = {"competitive": COMPETITIVE}
PLOT_CROP = ("competitive", (485, 540, 1155, 905))     # the graph and its residual strip
TABLE_CROP = ("competitive", (475, 216, 884, 327))     # the estimates with their intervals


def font(bold, size):
    """Segoe UI (semibold or regular) at this size, else DejaVu Sans."""
    from PIL import ImageFont
    for name in ["seguisb.ttf", "DejaVuSans-Bold.ttf"] if bold else ["segoeui.ttf", "DejaVuSans.ttf"]:
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    sys.exit("No font found (Segoe UI or DejaVu Sans)")


def take_screenshots(program, folder):
    env = dict(os.environ)
    if sys.platform == "win32":
        env["SDL_RENDER_DRIVER"] = "direct3d11"  # the software renderer draws table lines offset
    shots = {}
    for name, args in SHOTS.items():
        bmp = folder / f"{name}.bmp"
        if not bmp.exists():
            subprocess.run([str(program), *args, "--screenshot", str(bmp)], cwd=ROOT, env=env, check=True)
        shots[name] = Image.open(bmp).convert("RGB")
    return shots


def background():
    # A diagonal blend: a vertical ramp, turned 45 degrees and stretched.
    ramp = Image.linear_gradient("L").rotate(45, expand=True, resample=Image.BICUBIC)
    side = ramp.width
    ramp = ramp.crop((side // 4, side // 4, side * 3 // 4, side * 3 // 4)).resize((W, H), Image.BICUBIC)
    img = Image.composite(Image.new("RGBA", (W, H), BG_B + (255,)), Image.new("RGBA", (W, H), BG_A + (255,)), ramp)
    # Faint graph paper behind everything.
    grid = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    g = ImageDraw.Draw(grid)
    for x in range(0, W, 40):
        g.line([(x, 0), (x, H)], fill=(255, 255, 255, 9))
    for y in range(0, H, 40):
        g.line([(0, y), (W, y)], fill=(255, 255, 255, 9))
    img.alpha_composite(grid)
    return img


def card(img, picture, x, y, width, radius=14):
    """picture scaled to width, with rounded corners and a shadow, at (x, y)."""
    h = round(picture.height * width / picture.width)
    pic = picture.resize((width, h), Image.LANCZOS).convert("RGBA")
    pad = 48
    shadow = Image.new("RGBA", (width + 2 * pad, h + 2 * pad), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle([pad, pad + 10, pad + width, pad + h + 10], radius, fill=(0, 0, 0, 150))
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(18)), (x - pad, y - pad))
    mask = Image.new("L", (width, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, width - 1, h - 1], radius, fill=255)
    pic.putalpha(mask)
    img.alpha_composite(pic, (x, y))
    return h


def wasm_mark(d, x, y, s):
    """WebAssembly's mark, s pixels square at (x, y): a purple square with a
    notch in the top edge and "WA" in white."""
    d.rounded_rectangle([x, y, x + s, y + s], s // 8, fill=(101, 79, 240, 255))
    r = s * 0.2
    d.ellipse([x + s / 2 - r, y - r, x + s / 2 + r, y + r], fill=(0, 0, 0, 0))
    d.text((x + s / 2, y + s * 0.92), "WA", font=font(True, round(s * 0.42)), fill=(255, 255, 255, 255), anchor="ms")


def pill(d, x, y, text, f, mark=None):
    """A rounded label; returns its width. mark(d, x, y, size) draws an icon
    before the text."""
    pad, hgt, size = 18, 44, 22
    lead = size + 10 if mark else 0
    w = round(d.textlength(text, font=f)) + 2 * pad + lead
    d.rounded_rectangle([x, y, x + w, y + hgt], hgt // 2, fill=(255, 255, 255, 16), outline=TEAL + (110,), width=2)
    if mark:
        mark(d, x + pad, y + (hgt - size) // 2, size)
    d.text((x + pad + lead, y + hgt // 2), text, font=f, fill=TEXT, anchor="lm")
    return w


# What the 24 equations cover (core/models.cpp), under the labels.
MODELS = ["Michaelis–Menten, Hill, 8 inhibition and 3 activation",
          "models, two substrates, progress curves, pH, Arrhenius"]


def fitting_font(lines, bold, size, width):
    """The font at size, or smaller, in which every line fits in width."""
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    while size > 12 and max(probe.textlength(s, font=font(bold, size)) for s in lines) > width:
        size -= 1
    return font(bold, size)


def compose(shots):
    img = background()

    # Text and labels go on a layer of their own: drawn straight onto the
    # picture, translucent colours would replace what is under them.
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)

    # Right: a fit to four runs, with its estimates over the corner.
    def crop(spec):
        name, box = spec
        return shots[name].crop(box)

    card(img, crop(PLOT_CROP), 640, SAFE_TOP + 4, 600)
    card(img, crop(TABLE_CROP), 616, SAFE_TOP + 236, 340)  # covering the residual strip's label

    # Left, inside the band: the icon and name, what it does, that it needs
    # nothing installed, and what it fits.
    img.alpha_composite(raster(88), (64, SAFE_TOP + 4))
    d.text((170, SAFE_TOP + 48), "Kinetics", font=font(True, 84), fill=TEXT, anchor="lm")
    tagline = ["Fit enzyme kinetics data", "right in your browser."]
    tag = fitting_font(tagline, True, 36, 540)
    d.text((64, SAFE_TOP + 138), tagline[0], font=tag, fill=TEXT, anchor="ls")
    d.text((64, SAFE_TOP + 181), tagline[1], font=tag, fill=TEXT, anchor="ls")
    d.text((64, SAFE_TOP + 226), "Simple to use. Nothing to install.", font=font(True, 28), fill=TEAL, anchor="ls")
    x = 64
    for text, mark in [("24 models", None), ("Simple GUI", None), ("WebAssembly", wasm_mark)]:
        x += pill(d, x, SAFE_TOP + 248, text, font(False, 21), mark) + 12
    body = fitting_font(MODELS, False, 20, 540)
    for i, line in enumerate(MODELS):
        d.text((64, SAFE_TOP + 332 + 27 * i), line, font=body, fill=(203, 213, 225), anchor="ls")
    # Nothing is written outside the band: narrower cards crop less, and
    # would show it cut through.
    img.alpha_composite(layer)
    return img.convert("RGB")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    exe = "Kinetics.exe" if sys.platform == "win32" else "Kinetics"
    ap.add_argument("--program", default=str(ROOT / "out" / "build" / "x64-release" / exe))
    ap.add_argument("--shots", help="keep (and reuse) the screenshots in this folder")
    ap.add_argument("--out", default=str(ROOT / "docs" / "social-preview.png"))
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        folder = pathlib.Path(args.shots or tmp)
        folder.mkdir(parents=True, exist_ok=True)
        img = compose(take_screenshots(args.program, folder))
    img.save(args.out, optimize=True)
    print(f"Wrote {args.out} ({os.path.getsize(args.out) // 1024} KB)")


if __name__ == "__main__":
    main()

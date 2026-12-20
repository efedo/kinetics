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


def pill(d, x, y, text, f, check=False):
    """A rounded label; returns its width. check adds a tick in a teal disc."""
    pad, hgt = 18, 44
    lead = 30 if check else 0
    w = round(d.textlength(text, font=f)) + 2 * pad + lead
    d.rounded_rectangle([x, y, x + w, y + hgt], hgt // 2, fill=(255, 255, 255, 16), outline=TEAL + (110,), width=2)
    if check:
        cx, cy = x + pad + 10, y + hgt // 2
        d.ellipse([cx - 11, cy - 11, cx + 11, cy + 11], fill=(13, 148, 136, 255))
        d.line([(cx - 5, cy), (cx - 1, cy + 4), (cx + 6, cy - 5)], fill=(255, 255, 255, 255), width=3)
    d.text((x + pad + lead, y + hgt // 2), text, font=f, fill=TEXT, anchor="lm")
    return w


def fitting_font(lines, bold, size, width):
    """The font at size, or smaller, in which every line fits in width."""
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    while size > 12 and max(probe.textlength(s, font=font(bold, size)) for s in lines) > width:
        size -= 1
    return font(bold, size)


def compose(shots):
    img = background()

    # Right: a fit to four runs, with its estimates over the corner.
    def crop(spec):
        name, box = spec
        return shots[name].crop(box)

    card(img, crop(PLOT_CROP), 640, SAFE_TOP + 4, 600)
    card(img, crop(TABLE_CROP), 616, SAFE_TOP + 236, 340)  # covering the residual strip's label

    # Text and labels go on a layer of their own: drawn straight onto the
    # picture, translucent colours would replace what is under them.
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)

    # Left, inside the band: the icon and name, what it does, and that it
    # needs nothing installed.
    img.alpha_composite(raster(96), (64, SAFE_TOP + 10))
    d.text((180, SAFE_TOP + 58), "Kinetics", font=font(True, 88), fill=TEXT, anchor="lm")
    tagline = ["Fit enzyme kinetics data", "right in your browser."]
    tag = fitting_font(tagline, True, 38, 540)
    d.text((64, SAFE_TOP + 152), tagline[0], font=tag, fill=TEXT, anchor="ls")
    d.text((64, SAFE_TOP + 198), tagline[1], font=tag, fill=TEXT, anchor="ls")
    d.text((64, SAFE_TOP + 248), "Simple to use. Nothing to install.", font=font(True, 30), fill=TEAL, anchor="ls")
    small = fitting_font(["24 equations 95% intervals Model comparison" + " " * 16], False, 21, 500)
    x = 64
    for text in ["24 equations", "95% intervals", "Model comparison"]:
        x += pill(d, x, SAFE_TOP + 276, text, small) + 12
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

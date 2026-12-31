"""Draws the Kinetics icon: an amber saturation curve (Michaelis-Menten) rising
to a dashed Vmax line, with a few measured points in white, on a rounded
blue-to-teal tile that fills the whole square.

Writes, from one set of shapes:
  web/icon.svg                     the README logo, and the favicon:
  web/shell.html                   its <link rel="icon">, the SVG inlined
  source/app/kinetics.ico          the Windows program icon (16 to 256 pixels)

tools/make_social_preview.py puts the icon in the repository's social preview.

Run from the repository root:  python tools/make_icon.py [--preview DIR]
Needs Pillow.
"""

import argparse
import math
import pathlib
import urllib.parse

from PIL import Image, ImageDraw

SIZE = 512                      # the design's coordinate space
TOP, BOTTOM = "#2563eb", "#0f766e"  # gradient, top left to bottom right
CURVE = "#fcd34d"
RADIUS = 112                    # of the tile's corners
X0, X1, Y0, VMAX_Y = 100, 436, 420, 112  # axes: origin (X0, Y0), plateau line
AXIS_TOP = 76

# The curve's height at s (0 to 10): Michaelis-Menten with Km 1.4, scaled so
# that it would reach the plateau line at infinite s.
def curve_y(s):
    return Y0 - (Y0 - VMAX_Y) * s / (1.4 + s)

# n segments of the curve from s = 0 to 10, in design coordinates.
def curve_points(n=48):
    pts = []
    for i in range(n + 1):
        s = 10.0 * i / n
        pts.append((X0 + s * (X1 - X0) / 10.0, curve_y(s)))
    return pts

# Measured points: concentration and a small scatter about the curve.
DOTS = [(0.6, 26.0), (1.5, -28.0), (4.0, 26.0), (7.6, -22.0)]
DOT_R, HALO = 26, 11  # each point is ringed in the tile colour, apart from the curve
CURVE_W, AXIS_W, DASH_W = 40, 20, 14
DASH, GAP = 28, 22
SMALL = 24  # up to this many pixels, the curve and the axes only: the rest would blur into them


def dot_centres():
    return [(X0 + s * (X1 - X0) / 10.0, curve_y(s) + dy) for s, dy in DOTS]


def svg():
    path = " ".join(f"{'M' if i == 0 else 'L'}{x:.1f} {y:.1f}" for i, (x, y) in enumerate(curve_points()))
    dots = "".join(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{DOT_R + HALO / 2}"/>' for x, y in dot_centres())
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {SIZE} {SIZE}">'
        f'<style>@media (max-width:{SMALL}px){{.fine{{display:none}}}}</style>'
        f'<defs><linearGradient id="g" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="{SIZE}" y2="{SIZE}">'
        f'<stop offset="0" stop-color="{TOP}"/><stop offset="1" stop-color="{BOTTOM}"/></linearGradient></defs>'
        f'<rect width="{SIZE}" height="{SIZE}" rx="{RADIUS}" fill="url(#g)"/>'
        f'<path d="M{X0} {AXIS_TOP}V{Y0}H{X1}" fill="none" stroke="#fff" stroke-opacity=".45" '
        f'stroke-width="{AXIS_W}" stroke-linecap="round" stroke-linejoin="round"/>'
        f'<path class="fine" d="M{X0} {VMAX_Y}H{X1}" stroke="#fff" stroke-opacity=".5" stroke-width="{DASH_W}" '
        f'stroke-dasharray="{DASH} {GAP}"/>'
        f'<path d="{path}" fill="none" stroke="{CURVE}" stroke-width="{CURVE_W}" stroke-linecap="round" '
        f'stroke-linejoin="round"/>'
        f'<g class="fine" fill="#fff" stroke="url(#g)" stroke-width="{HALO}">{dots}</g></svg>\n'
    )


def hex_rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5))


def raster(px):
    """The icon at px pixels, drawn four times larger and reduced."""
    k = 4 * px / SIZE
    big = 4 * px
    a, b = hex_rgb(TOP), hex_rgb(BOTTOM)
    grad = Image.new("RGB", (big, big))
    gp = grad.load()
    for y in range(big):
        for x in range(big):
            t = (x + y) / (2.0 * (big - 1))
            gp[x, y] = tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))
    mask = Image.new("L", (big, big), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, big - 1, big - 1], radius=RADIUS * k, fill=255)
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    img.paste(grad, (0, 0), mask)

    over = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    d = ImageDraw.Draw(over)
    faint = (255, 255, 255, 115)
    axis = [(X0 * k, AXIS_TOP * k), (X0 * k, Y0 * k), (X1 * k, Y0 * k)]
    d.line(axis, fill=faint, width=round(AXIS_W * k), joint="curve")
    for x, y in (axis[0], axis[-1]):
        r = AXIS_W * k / 2
        d.ellipse([x - r, y - r, x + r, y + r], fill=faint)
    x = X0
    while x < X1 and px > SMALL:
        d.line([(x * k, VMAX_Y * k), (min(x + DASH, X1) * k, VMAX_Y * k)], fill=(255, 255, 255, 128),
               width=round(DASH_W * k))
        x += DASH + GAP
    img = Image.alpha_composite(img, over)

    d = ImageDraw.Draw(img)
    # The curve as a run of round stamps, which stays smooth where a thick
    # polyline would show its joints.
    r = CURVE_W * k / 2
    for x, y in curve_points(400):
        d.ellipse([x * k - r, y * k - r, x * k + r, y * k + r], fill=CURVE)
    if px > SMALL:
        for x, y in dot_centres():
            t = (x + y) / (2.0 * SIZE)  # the tile's colour here
            ring = tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))
            rr = (DOT_R + HALO) * k
            d.ellipse([x * k - rr, y * k - rr, x * k + rr, y * k + rr], fill=ring)
            rr = DOT_R * k
            d.ellipse([x * k - rr, y * k - rr, x * k + rr, y * k + rr], fill="white")
    return img.resize((px, px), Image.LANCZOS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", help="also write PNG previews to this folder")
    args = ap.parse_args()
    root = pathlib.Path(__file__).resolve().parent.parent
    (root / "web" / "icon.svg").write_text(svg(), encoding="utf-8", newline="\n")
    # The favicon, inlined in the page so that it needs no file of its own. The
    # old <link rel="icon"> line is replaced, after the <title> line; both must
    # start their lines. Quotes become ', and what a URL may not hold is percent-encoded.
    shell = root / "web" / "shell.html"
    uri = urllib.parse.quote(svg().strip().replace('"', "'"), safe="'/:=,;()@")
    link = f'<link rel="icon" type="image/svg+xml" href="data:image/svg+xml,{uri}">'
    lines = shell.read_text(encoding="utf-8").splitlines()
    lines = [ln for ln in lines if not ln.startswith('<link rel="icon"')]
    at = next(i for i, ln in enumerate(lines) if ln.startswith("<title>")) + 1
    lines.insert(at, link)
    shell.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    sizes = [16, 24, 32, 48, 64, 128, 256]
    images = [raster(s) for s in sizes]
    images[-1].save(root / "source" / "app" / "kinetics.ico", sizes=[(s, s) for s in sizes],
                    append_images=images[:-1])
    if args.preview:
        out = pathlib.Path(args.preview)
        out.mkdir(parents=True, exist_ok=True)
        for s, im in zip(sizes, images):
            im.save(out / f"icon-{s}.png")
        raster(512).save(out / "icon-512.png")
    print("Wrote web/icon.svg, the favicon in web/shell.html and source/app/kinetics.ico")


if __name__ == "__main__":
    main()

"""Draws the Windows installer's artwork from Aerion's own branding.

    python make_installer_art.py

Needs Pillow. Writes, next to this file:
  InstallerWelcome.bmp  164 x 314, the Welcome and Finish pages' side panel
  InstallerHeader.bmp   150 x 57,  the top-right image of the other pages
NSIS wants 24-bit BMPs at exactly these sizes. The colours are Theme's
(Source/UI/ThemeTokens.h); the header's background is the MUI_BGCOLOR set in
AerionLook.nsh, so the image melts into the header strip.
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = Path(__file__).resolve().parent
RES = HERE.parent.parent / "Resources"

BG_TOP = (0x1A, 0x20, 0x2A)
BG_BOTTOM = (0x08, 0x0A, 0x0E)
HEADER_BG = (0x11, 0x14, 0x1A)    # MUI_BGCOLOR
TEXT = (0xF0, 0xF4, 0xF8)
MUTED = (0x8A, 0x99, 0xA8)
ACCENT = (0x63, 0xB3, 0xED)
ACTIVE = (0x31, 0x82, 0xCE)

SCALE = 4   # drawn large, then reduced: smooth edges and text


def font(name, px):
    return ImageFont.truetype(str(RES / name), px * SCALE)


def icon(width):
    # The app icon's 256 px image: it has real transparency (the large artwork Aerion_Ico.png
    # has a checkerboard painted in).
    im = Image.open(RES / "Aerion_Ico.ico")
    im.size = max(im.info["sizes"])
    im = im.convert("RGBA")
    box = im.getbbox()                     # the drawn part, without empty margins
    im = im.crop(box)
    h = round(im.height * width / im.width)
    return im.resize((width, h), Image.LANCZOS)


def spaced(draw, xy_centre, text, fnt, fill, spacing):
    """Text with extra space between letters, centred on xy_centre."""
    widths = [draw.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + spacing * (len(text) - 1)
    x = xy_centre[0] - total / 2
    for ch, w in zip(text, widths):
        draw.text((x, xy_centre[1]), ch, font=fnt, fill=fill, anchor="lm")
        x += w + spacing


def welcome():
    W, H = 164 * SCALE, 314 * SCALE
    im = Image.new("RGB", (W, H))
    px = im.load()
    for y in range(H):
        t = y / (H - 1)
        row = tuple(round(a + (b - a) * t) for a, b in zip(BG_TOP, BG_BOTTOM))
        for x in range(W):
            px[x, y] = row

    # A soft blue glow behind the mark.
    glow = Image.new("L", (W, H), 0)
    ImageDraw.Draw(glow).ellipse((W * 0.12, H * 0.10, W * 0.88, H * 0.46), fill=70)
    glow = glow.filter(ImageFilter.GaussianBlur(28 * SCALE))
    im.paste(Image.new("RGB", (W, H), ACTIVE), (0, 0), glow)

    mark = icon(round(W * 0.62))
    im.paste(mark, ((W - mark.width) // 2, round(H * 0.13)), mark)

    d = ImageDraw.Draw(im)
    d.text((W / 2, H * 0.60), "AERION", font=font("Cinzel-Bold.ttf", 24), fill=TEXT, anchor="mm")
    spaced(d, (W / 2, H * 0.67), "DAW", font("Cinzel-SemiBold.ttf", 11), ACCENT, 9 * SCALE)
    d.line((W / 2 - 22 * SCALE, H * 0.715, W / 2 + 22 * SCALE, H * 0.715), fill=ACTIVE, width=SCALE)
    spaced(d, (W / 2, H * 0.93), "AETHOS STUDIO", font("Cinzel-Regular.ttf", 7), MUTED, 2 * SCALE)

    im.resize((164, 314), Image.LANCZOS).save(HERE / "InstallerWelcome.bmp")


def header():
    W, H = 150 * SCALE, 57 * SCALE
    im = Image.new("RGB", (W, H), HEADER_BG)
    mark = icon(round(46 * SCALE))
    if mark.height > H - 12 * SCALE:
        mark = mark.resize((round(mark.width * (H - 12 * SCALE) / mark.height), H - 12 * SCALE), Image.LANCZOS)
    d = ImageDraw.Draw(im)
    title = font("Cinzel-Bold.ttf", 15)
    text_w = d.textlength("AERION", font=title)
    gap = 6 * SCALE
    x = W - 8 * SCALE - text_w - gap - mark.width     # right-aligned, as MUI_HEADERIMAGE_RIGHT
    im.paste(mark, (round(x), (H - mark.height) // 2), mark)
    d.text((x + mark.width + gap, H * 0.44), "AERION", font=title, fill=TEXT, anchor="lm")
    d.text((x + mark.width + gap + text_w / 2, H * 0.70), "DAW", font=font("Cinzel-SemiBold.ttf", 7),
           fill=ACCENT, anchor="mm")
    im.resize((150, 57), Image.LANCZOS).save(HERE / "InstallerHeader.bmp")


if __name__ == "__main__":
    welcome()
    header()
    print("wrote", HERE / "InstallerWelcome.bmp", "and", HERE / "InstallerHeader.bmp")

"""ARDENLINK - genere l'icone Windows (.ico) du logo : losange en degrade dans un contour losange.
Usage : python make_icon.py ardenlink.ico   (necessite Pillow)"""
import sys
from PIL import Image, ImageDraw

def frame(size):
    s = size * 4                      # sur-echantillonnage pour l'anticrenelage
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    c, m = s / 2, s * 0.06
    h = s / 2 - m
    w = max(1, int(s * 0.055))
    d.polygon([(c, c - h), (c + h, c), (c, c + h), (c - h, c)], outline=(59, 130, 246, 255), width=w)
    k = h * 0.62
    grad = Image.new("RGBA", (s, s))
    gd = ImageDraw.Draw(grad)
    for y in range(s):                # degrade diagonal #4F8DF8 -> #1E5FD8
        t = y / s
        col = (int(0x4F + (0x1E - 0x4F) * t), int(0x8D + (0x5F - 0x8D) * t), int(0xF8 + (0xD8 - 0xF8) * t), 255)
        gd.line([(0, y), (s, y)], fill=col)
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).polygon([(c, c - k), (c + k, c), (c, c + k), (c - k, c)], fill=255)
    img.paste(grad, (0, 0), mask)
    return img.resize((size, size), Image.LANCZOS)

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "ardenlink.ico"
    sizes = [16, 24, 32, 48, 64, 128, 256]
    base = frame(256)
    base.save(out, sizes=[(n, n) for n in sizes])
    print("icone :", out)

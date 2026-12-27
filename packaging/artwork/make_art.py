# Unity Vocal Pro - Peace Audio Labs
# Genera el arte del instalador (imagenes del asistente de Windows + icono, fondo para macOS)
# con los colores de la linea Unity, el logo de la onda y una foto real del plugin.
#   python3 make_art.py <carpeta de fuentes> <logo png> <captura de la interfaz png> <carpeta de salida>
# Lo ejecuta CI (Pillow) despues de que UvpSnapshot dibuja la interfaz.
import os, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter

FONTS = os.path.join(sys.argv[1], "")
LOGO = sys.argv[2]
SHOT = sys.argv[3]
OUT = os.path.join(sys.argv[4], "")
os.makedirs(OUT, exist_ok=True)

BG_TOP, BG_BOT = (22, 27, 36), (7, 8, 12)      # negro grafito
TEXT = (233, 238, 246)
MINT, BLUE = (46, 242, 201), (58, 168, 255)

def font(name, px): return ImageFont.truetype(FONTS + name, int(round(px)))

def vgrad(w, h, top=BG_TOP, bot=BG_BOT):
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        t = y / max(1, h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)))
    return im

def glow(im, cx, cy, r, colour, alpha):
    layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
    ImageDraw.Draw(layer).ellipse([cx - r, cy - r, cx + r, cy + r], fill=colour + (alpha,))
    layer = layer.filter(ImageFilter.GaussianBlur(r * 0.6))
    im.paste(layer, (0, 0), layer)

def hgrad_fill(size, x0, x1, stops):
    w, h = size
    g = Image.new("RGB", (w, 1))
    for x in range(w):
        t = min(1, max(0, (x - x0) / max(1e-6, x1 - x0)))
        for i in range(len(stops) - 1):
            p0, c0 = stops[i]; p1, c1 = stops[i + 1]
            if t <= p1 or i == len(stops) - 2:
                u = 0 if p1 == p0 else min(1, max(0, (t - p0) / (p1 - p0)))
                g.putpixel((x, 0), tuple(int(c0[k] + (c1[k] - c0[k]) * u) for k in range(3)))
                break
    return g.resize((w, h))

def draw_gradient_mask(im, mask, x0, x1, stops):
    im.paste(hgrad_fill(im.size, x0, x1, stops), (0, 0), mask)

_logo_cache = {}
def wave(im, x, cy, w, glow_on=True):
    """Logo de la onda Unity (el PNG oficial), ancho w, centrado verticalmente en cy."""
    if "src" not in _logo_cache:
        src = Image.open(LOGO).convert("RGBA")
        _logo_cache["src"] = src.crop(src.getbbox())
    src = _logo_cache["src"]
    h = int(round(src.height * w / src.width))
    lg = src.resize((int(round(w)), h), Image.LANCZOS)
    px, py = int(round(x)), int(round(cy - h / 2))
    if glow_on:
        a = lg.getchannel("A")
        pad = int(w * 0.25)
        big = Image.new("L", (lg.width + 2 * pad, lg.height + 2 * pad), 0)
        big.paste(a, (pad, pad))
        big = big.filter(ImageFilter.GaussianBlur(w * 0.06)).point(lambda v: int(v * 0.55))
        m = Image.new("L", im.size, 0); m.paste(big, (px - pad, py - pad))
        draw_gradient_mask(im, m, x, x + w, [(0, BLUE), (1, MINT)])
    im.paste(lg, (px, py), lg)

def text_w(d, s, f, tracking=0.0):
    return sum(d.textlength(c, font=f) for c in s) + tracking * f.size * (len(s) - 1)

def text(d, xy, s, f, fill, tracking=0.0, anchor="l"):
    x, y = xy
    tw = text_w(d, s, f, tracking)
    if anchor == "c": x -= tw / 2
    elif anchor == "r": x -= tw
    for c in s:
        d.text((x, y), c, font=f, fill=fill)
        x += d.textlength(c, font=f) + tracking * f.size
    return tw

def wordmark(im, cx, y, px, stacked=False):
    """UNITY (blanco) + VOCAL PRO (menta): el logo de Unity Flow con VOCAL PRO en lugar de FLOW."""
    d = ImageDraw.Draw(im)
    fb, fr = font("Barlow-SemiBold.ttf", px), font("Barlow-Regular.ttf", px)
    tr = 0.1
    if stacked:
        text(d, (cx, y), "UNITY", fb, TEXT, tr, "c")
        badge(im, cx, y + px * 1.75, px * 5.6, px * 1.25, px=px * 0.62)
        return
    w1 = text_w(d, "UNITY", fb, tr); w2 = text_w(d, "VOCAL PRO", fr, tr)
    x = cx - (w1 + w2 + tr * px * 0.6) / 2
    text(d, (x, y), "UNITY", fb, TEXT, tr)
    text(d, (x + w1 + tr * px * 0.6, y), "VOCAL PRO", fr, MINT, tr)

def badge(im, cx, cy, w, h, label="VOCAL PRO", px=None, face="Barlow-SemiBold.ttf", track=0.18):
    """Franja con borde degradado azul -> menta y texto blanco (como el icono de UnityLink Studio)."""
    S = 4
    W, H = im.size
    x0, y0 = cx - w / 2, cy - h / 2
    rad = h * 0.28
    stroke = max(2, h * 0.075)
    inner = Image.new("L", (W, H), 0)
    ImageDraw.Draw(inner).rounded_rectangle([x0, y0, x0 + w, y0 + h], radius=rad, fill=255)
    dark = Image.new("RGB", (W, H), (11, 16, 22))
    im.paste(dark, (0, 0), inner)
    ring = Image.new("L", (W * S, H * S), 0)
    ImageDraw.Draw(ring).rounded_rectangle([x0 * S, y0 * S, (x0 + w) * S, (y0 + h) * S], radius=rad * S, outline=255, width=int(stroke * S))
    ring = ring.resize((W, H), Image.LANCZOS)
    g = ring.filter(ImageFilter.GaussianBlur(stroke * 1.5)).point(lambda v: int(v * 0.5))
    draw_gradient_mask(im, g, x0, x0 + w, [(0, BLUE), (1, MINT)])
    draw_gradient_mask(im, ring, x0, x0 + w, [(0, BLUE), (1, MINT)])
    d = ImageDraw.Draw(im)
    px = px or h * 0.5
    f = font(face, px)
    tw = text_w(d, label, f, track)
    asc, desc = f.getmetrics()
    text(d, (cx, cy - (asc + desc) / 2 + desc * 0.15), label, f, TEXT, track, "c")

def rule(im, cx, y, w):
    m = Image.new("L", im.size, 0)
    ImageDraw.Draw(m).rectangle([cx - w / 2, y, cx + w / 2, y + max(1, w / 60)], fill=255)
    draw_gradient_mask(im, m, cx - w / 2, cx + w / 2, [(0, BLUE), (1, MINT)])

def shot(im, cx, y, w):
    s = Image.open(SHOT).convert("RGB")
    h = int(round(s.height * w / s.width))
    s = s.resize((int(w), h), Image.LANCZOS)
    x = int(round(cx - w / 2))
    sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).rectangle([x + 2, y + 4, x + w + 2, y + h + 4], fill=(0, 0, 0, 200))
    sh = sh.filter(ImageFilter.GaussianBlur(max(2, w / 60)))
    im.paste(sh, (0, 0), sh)
    im.paste(s, (x, int(y)))
    ImageDraw.Draw(im).rectangle([x - 1, y - 1, x + w, y + h], outline=(52, 60, 74))
    return h

# ------------------------------------------------------------------ asistente de Windows (base 164 x 314)
def wizard(scale):
    W, H = int(round(164 * scale)), int(round(314 * scale))
    S = 3
    im = vgrad(W * S, H * S)
    u = scale * S
    glow(im, W * S / 2, 66 * u, 70 * u, MINT, 34)
    glow(im, W * S * 0.2, 300 * u, 60 * u, BLUE, 22)
    wave(im, 46 * u, 48 * u, 72 * u)
    wordmark(im, W * S / 2, 76 * u, 22 * u, stacked=True)
    d = ImageDraw.Draw(im)
    rule(im, W * S / 2, 138 * u, 30 * u)
    text(d, (W * S / 2, 145 * u), "PURE GAIN", font("Barlow-SemiBold.ttf", 9.5 * u), MINT, 0.3, "c")
    text(d, (W * S / 2, 159 * u), "VOCAL LEVELER", font("Barlow-SemiBold.ttf", 9.5 * u), MINT, 0.3, "c")
    shot(im, W * S / 2, 184 * u, 148 * u)
    text(d, (W * S / 2, 292 * u), "PEACE AUDIO LABS", font("Barlow-SemiBold.ttf", 10 * u), TEXT, 0.3, "c")
    return im.resize((W, H), Image.LANCZOS)

# ------------------------------------------------------------------ imagen pequena (base 55)
def small(size):
    S = 4
    im = vgrad(size * S, size * S)
    glow(im, size * S / 2, size * S / 2, size * S * 0.45, MINT, 26)
    wave(im, size * S * 0.13, size * S * 0.5, size * S * 0.74)
    return im.resize((size, size), Image.LANCZOS)

# ------------------------------------------------------------------ icono
def icon(size):
    S = 4
    n = size * S
    tile = vgrad(n, n)
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, n - 1, n - 1], radius=n * 0.22, fill=255)
    border = Image.new("L", (n, n), 0)
    ImageDraw.Draw(border).rounded_rectangle([n * 0.01, n * 0.01, n * 0.99, n * 0.99], radius=n * 0.21, outline=255, width=max(1, int(n * 0.012)))
    draw_gradient_mask(tile, border.point(lambda v: v // 3), 0, n, [(0, BLUE), (1, MINT)])
    wave(tile, n * 0.14, n * 0.5, n * 0.72)
    out = tile.convert("RGBA"); out.putalpha(mask)
    return out.resize((size, size), Image.LANCZOS)

# ------------------------------------------------------------------ icono completo (onda + franja VOCAL PRO)
def app_icon(size):
    S = 2
    n = size * S
    tile = vgrad(n, n, (24, 32, 42), (8, 10, 14))
    glow(tile, n * 0.5, n * 0.32, n * 0.35, MINT, 22)
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, n - 1, n - 1], radius=n * 0.2, fill=255)
    border = Image.new("L", (n, n), 0)
    ImageDraw.Draw(border).rounded_rectangle([n * 0.006, n * 0.006, n * 0.994, n * 0.994], radius=n * 0.2, outline=255, width=max(2, int(n * 0.012)))
    draw_gradient_mask(tile, border.point(lambda v: int(v * 0.6)), 0, n, [(0, BLUE), (1, MINT)])
    # franja mas grande y letra gruesa para que VOCAL PRO se lea tambien en el escritorio (48 px)
    wave(tile, n * 0.14, n * 0.36, n * 0.72)
    badge(tile, n * 0.5, n * 0.71, n * 0.80, n * 0.22, px=n * 0.125, face="Barlow-Bold.ttf", track=0.10)
    out = tile.convert("RGBA"); out.putalpha(mask)
    return out.resize((size, size), Image.LANCZOS)

# ------------------------------------------------------------------ fondo macOS (620 x 418 pt, @2x)
def mac_background():
    W, H = 1240, 836
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    cw, ch, cx0, cy0 = 340, 464, 28, 344
    S = 2
    card = vgrad(cw * S, ch * S).convert("RGBA")
    glow(card, cw * S / 2, 90 * S, 110 * S, MINT, 30)
    u = S
    wave(card, 112 * u, 70 * u, 116 * u)
    wordmark(card, cw * S / 2, 112 * u, 26 * u, stacked=True)
    d = ImageDraw.Draw(card)
    rule(card, cw * S / 2, 180 * u, 44 * u)
    text(d, (cw * S / 2, 190 * u), "PURE GAIN VOCAL LEVELER", font("Barlow-SemiBold.ttf", 12.5 * u), MINT, 0.22, "c")
    shot(card, cw * S / 2, 220 * u, 300 * u)
    text(d, (cw * S / 2, 434 * u), "PEACE AUDIO LABS", font("Barlow-SemiBold.ttf", 14 * u), TEXT, 0.28, "c")
    card = card.resize((cw, ch), Image.LANCZOS)
    mask = Image.new("L", (cw, ch), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, cw - 1, ch - 1], radius=30, fill=255)
    im.paste(card, (cx0, cy0), mask)
    return im

for sc, n in ((1, 164), (1.25, 205), (1.5, 246), (1.75, 287), (2, 328)):
    wizard(sc).save(OUT + f"win_wizard_{n}.bmp")
for n in (55, 69, 83, 96, 110):
    small(n).save(OUT + f"win_small_{n}.bmp")
app_icon(1024).save(OUT + "UnityVocalPro-Icono.png")
app_icon(256).save(OUT + "UnityVocalPro.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
mac_background().save(OUT + "mac_background.png")
print("ok")

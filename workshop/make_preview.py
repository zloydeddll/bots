# Workshop avatar in the style of the PvP LOG logo (dark olive background with faint log lines, vignette,
# film grain, big title, red corner ribbon with the author). Usage: python3 make_preview.py <kpk|psizone|metro|serverupdate|quest|bots> <outdir>
import math, random, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter

S = 1024
F_TITLE = "/usr/share/fonts/opentype/inter/InterDisplay-Bold.otf"
F_BLACK = "/usr/share/fonts/opentype/inter/Inter-ExtraBold.otf"
F_MONO = "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Bold.ttf"
RED = (214, 38, 32, 255)
AUTHOR = "ZloyDed.dll"

MOD = sys.argv[1]
OUT = sys.argv[2]
random.seed({"kpk": 11, "psizone": 23, "metro": 37, "serverupdate": 53, "quest": 61, "bots": 71}[MOD])


def background(lines_fn):
    bg = Image.new("RGB", (S, S))
    px = bg.load()
    cx, cy = S * 0.5, S * 0.42
    for y in range(S):
        for x in range(S):
            t = max(0.0, 1.0 - math.hypot(x - cx, y - cy) / (S * 0.75))
            px[x, y] = (int(10 + 30 * t), int(13 + 36 * t), int(11 + 24 * t))
    logs = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ld = ImageDraw.Draw(logs)
    mono = ImageFont.truetype(F_MONO, 19)
    y = 14
    while y < S:
        line, hot = lines_fn()
        col = (190, 60, 50, 46) if hot else (120, 170, 110, 34)
        ld.text((18, y), line, font=mono, fill=col)
        y += 30
    bg = Image.alpha_composite(bg.convert("RGBA"), logs)
    vig = Image.new("L", (S, S), 0)
    vd = ImageDraw.Draw(vig)
    for i in range(60):
        vd.ellipse([-260 + i * 6, -260 + i * 6, S + 260 - i * 6, S + 260 - i * 6], fill=int(i * 4.2))
    vig = vig.filter(ImageFilter.GaussianBlur(60))
    return Image.composite(bg, Image.new("RGBA", (S, S), (0, 0, 0, 255)), vig)


def ts():
    return f"[{random.randint(0,23):02}:{random.randint(0,59):02}:{random.randint(0,59):02}]"


NAMES = ["Сталкер", "Борода", "Мирек", "Клык", "Шрам", "Гоша", "Лис", "Док", "Тень", "Сыч"]


def lines_kpk():
    kind = random.choice(["ЧАТ ", "ЧАТ ", "МЕТКА", "ЗАДАН", "ГРУПП"])
    a = random.choice(NAMES)
    tail = {
        "ЧАТ ": random.choice(["кто у бара?", "выброс скоро, в укрытие", "продам аптечки", "сектор чист", "на связи"]),
        "МЕТКА": f"тайник · кв. {random.randint(10,140):03} {random.randint(10,140):03}",
        "ЗАДАН": random.choice(["зачистить АТП", "найти артефакт «Медуза»", "сопроводить учёного"]),
        "ГРУПП": random.choice(["Долг", "Свобода", "Одиночки", "НИИ", "ОКСОП"]) + " · онлайн " + str(random.randint(1, 12)),
    }[kind]
    return f"{ts()} {kind} | {a}: {tail}", kind == "ЗАДАН"


def lines_psi():
    lvl = random.randint(0, 100)
    a = random.choice(NAMES)
    kind = random.choice(["PSI", "PSI", "PSI", "PHANTOM", "ZONE"])
    if kind == "PSI":
        s = f"{ts()} PSI {lvl:3}% | {a} | field {random.random():.2f} | shock {random.randint(0,75)}"
    elif kind == "PHANTOM":
        s = f"{ts()} PHANTOM -> {a} | {random.randint(18,35)}m | hit -{random.randint(4,15)} hp"
    else:
        s = f"{ts()} ZONE #{random.randint(1,9)} | R {random.randint(50,400)}m | power {random.choice(['0.5','1','1.5','2'])}"
    return s, kind == "PHANTOM" or lvl > 85


def lines_metro():
    kind = random.choice(["LINE", "LINE", "CROSS", "TRAIN"])
    if kind == "LINE":
        s = f"{ts()} M{random.randint(1,9)} | {random.uniform(0.4,6):.1f} km | crossings {random.randint(0,3)} | <{random.randint(1000,14000)}, {random.randint(1000,14000)}>"
    elif kind == "CROSS":
        s = f"{ts()} M{random.randint(1,9)} x M{random.randint(1,9)} | {random.choice(['ring', 'T-junction', 'two exits'])}"
    else:
        s = f"{ts()} HANDCAR | {random.choice(NAMES)} | {random.randint(5,38)} km/h | trailer {random.choice(['cargo','passenger','barrel'])}"
    return s, kind == "CROSS"


def lines_update():
    kind = random.choice(["CHECK", "CHECK", "CHECK", "UPDATE", "WARN"])
    mid = random.randint(1559212036, 3899999999)
    if kind == "CHECK":
        s = f"{ts()} CHECK  | {random.randint(3,24)} mods | steam ok | up to date"
    elif kind == "UPDATE":
        s = f"{ts()} UPDATE | id {mid} | restart in {random.choice([60, 45, 30])} min"
    else:
        s = f"{ts()} WARN   | restart in {random.choice([60, 30, 15, 10, 5, 3, 1])} min | players {random.randint(1,60)}"
    return s, kind == "UPDATE"


def lines_quest():
    kind = random.choice(["TALK", "TALK", "TASK", "TASK", "DONE"])
    a = random.choice(NAMES)
    if kind == "TALK":
        s = f"{ts()} TALK | {a}: " + random.choice(["есть работа?", "кто ты такой?", "берусь", "до встречи", "насчёт задания"])
    elif kind == "TASK":
        s = f"{ts()} TASK | " + random.choice(["батарейки 9V", "посетить АТП", "убить заражённых", "найти флешку"]) + f" — {random.randint(0,14)} / 15"
    else:
        s = f"{ts()} DONE | {a} | награда: " + random.choice(["АКМ", "аптечка", "координаты тайника", "патроны 5.45"])
    return s, kind == "DONE"


def lines_bots():
    kind = random.choice(["PATROL", "PATROL", "SPOT", "FIRE", "KIA"])
    fac = random.choice(["MILITARY", "MONOLITH"])
    if kind == "PATROL":
        s = f"{ts()} {fac:8} | camp #{random.randint(1,9)} | patrol {random.randint(2,8)} | r {random.randint(20,60)}m"
    elif kind == "SPOT":
        s = f"{ts()} {fac:8} | contact: {random.choice(NAMES)} | {random.randint(30,90)}m | alert"
    elif kind == "FIRE":
        s = f"{ts()} {fac:8} | {random.choice(['rifleman', 'sniper', 'grenadier'])} -> {random.choice(NAMES)} | {random.randint(20,350)}m"
    else:
        s = f"{ts()} {fac:8} | KIA | respawn {random.choice([10, 15, 20, 30])} min"
    return s, kind in ("FIRE", "KIA")


# ---------------------------------------------------------------- emblems (centre 512, 380)

def glow_paste(bg, layer, blur=14):
    bg = Image.alpha_composite(bg, layer.filter(ImageFilter.GaussianBlur(blur)))
    return Image.alpha_composite(bg, layer)


def emblem_kpk(col):
    L = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(L)
    cx, cy = 512, 380
    w, h = 300, 420
    x0, y0 = cx - w // 2, cy - h // 2 + 20
    d.rounded_rectangle([x0, y0, x0 + w, y0 + h], radius=34, outline=col, width=12)
    d.line([x0 + w - 70, y0, x0 + w - 70, y0 - 70], fill=col, width=12)            # antenna
    d.ellipse([x0 + w - 82, y0 - 92, x0 + w - 58, y0 - 68], fill=col)
    sx0, sy0, sx1, sy1 = x0 + 34, y0 + 36, x0 + w - 34, y0 + 220
    d.rectangle([sx0, sy0, sx1, sy1], outline=col, width=6)                         # screen
    # map on the screen: grid, a route and a marker
    for i in range(1, 4):
        gx = sx0 + (sx1 - sx0) * i / 4
        gy = sy0 + (sy1 - sy0) * i / 4
        d.line([gx, sy0, gx, sy1], fill=col[:3] + (90,), width=2)
        d.line([sx0, gy, sx1, gy], fill=col[:3] + (90,), width=2)
    d.line([(sx0 + 20, sy1 - 30), (sx0 + 80, sy0 + 110), (sx0 + 150, sy0 + 130), (sx1 - 40, sy0 + 40)], fill=col, width=6)
    d.ellipse([sx1 - 56, sy0 + 24, sx1 - 24, sy0 + 56], outline=col, width=6)
    for r in range(3):                                                                # keypad
        for c in range(3):
            kx = x0 + 70 + c * 70
            ky = y0 + 262 + r * 46
            d.rounded_rectangle([kx - 22, ky - 14, kx + 22, ky + 14], radius=6, fill=col)
    return L


def emblem_psi(col):
    # the HUD brain (same drawing as source/gen_brain.py), outline + folds, scaled into the centre
    B = 1024
    m = Image.new("L", (B, B), 0)
    d = ImageDraw.Draw(m)
    def ell(cx, cy, rx, ry):
        d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=255)
    ell(500, 430, 330, 250); ell(300, 470, 190, 200); ell(690, 420, 200, 200); ell(560, 560, 270, 140)
    ell(420, 300, 200, 130); ell(640, 310, 180, 120); ell(720, 650, 140, 95)
    d.polygon([(560, 600), (640, 600), (650, 820), (590, 840), (560, 760)], fill=255)
    m = m.filter(ImageFilter.GaussianBlur(10)).point(lambda v: 255 if v > 128 else 0)
    f = Image.new("L", (B, B), 0)
    fd = ImageDraw.Draw(f)
    def wave(x0, y0, x1, y1, amp, n, w=16):
        pts = []
        for i in range(41):
            t = i / 40
            x = x0 + (x1 - x0) * t; y = y0 + (y1 - y0) * t
            nx, ny = -(y1 - y0), (x1 - x0); l = math.hypot(nx, ny) or 1
            o = math.sin(t * math.pi * n) * amp
            pts.append((x + nx / l * o, y + ny / l * o))
        fd.line(pts, fill=255, width=w, joint="curve")
    wave(540, 200, 470, 520, 22, 3, 20); wave(250, 560, 700, 520, 18, 4, 22); wave(200, 420, 420, 300, 20, 3)
    wave(170, 520, 400, 430, 18, 3); wave(330, 230, 380, 420, 14, 2); wave(600, 220, 650, 470, 18, 3)
    wave(700, 260, 840, 420, 16, 2); wave(660, 480, 860, 470, 14, 3); wave(340, 620, 660, 610, 14, 4)
    for i in range(4):
        y = 610 + i * 26
        wave(610, y, 840, y + 10, 6, 5, 10)
    from PIL import ImageChops
    f = ImageChops.multiply(f, m.filter(ImageFilter.MinFilter(41)))
    edge = ImageChops.subtract(m.filter(ImageFilter.MaxFilter(15)), m.filter(ImageFilter.MinFilter(9)))
    lines = ImageChops.lighter(edge, f)
    fill = m.point(lambda v: int(v * 0.22))
    alpha = ImageChops.lighter(lines, fill)
    bbox = m.getbbox()
    alpha = alpha.crop(bbox)
    scale = 470 / max(alpha.size)
    alpha = alpha.resize((int(alpha.width * scale), int(alpha.height * scale)), Image.LANCZOS)
    layer = Image.new("RGBA", alpha.size, col)
    layer.putalpha(alpha)
    L = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    L.paste(layer, (512 - layer.width // 2, 395 - layer.height // 2), layer)
    # psi waves around
    d2 = ImageDraw.Draw(L)
    for k, r in enumerate((265, 300)):
        for a0 in (200, 330):
            d2.arc([512 - r, 395 - r, 512 + r, 395 + r], a0, a0 + 40, fill=col[:3] + (180 - k * 60,), width=8)
    return L


def emblem_metro(col):
    # a metro sign: the letter M in a ring, a thin outer ring with tick marks like a dial
    L = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(L)
    cx, cy, R = 512, 380, 215
    d.ellipse([cx - R, cy - R, cx + R, cy + R], outline=col, width=16)
    r2 = R - 52
    d.ellipse([cx - r2, cy - r2, cx + r2, cy + r2], outline=col[:3] + (120,), width=4)
    for k in range(24):
        a = math.radians(k * 15)
        r0, r1 = R + 14, R + (40 if k % 6 == 0 else 26)
        d.line([cx + math.cos(a) * r0, cy + math.sin(a) * r0, cx + math.cos(a) * r1, cy + math.sin(a) * r1], fill=col, width=6 if k % 6 == 0 else 4)
    w = 28
    pts = [(cx - 100, cy + 92), (cx - 100, cy - 88), (cx, cy + 38), (cx + 100, cy - 88), (cx + 100, cy + 92)]
    d.line(pts, fill=col, width=w, joint="curve")
    for p in (pts[0], pts[-1]):
        d.ellipse([p[0] - w // 2, p[1] - w // 2, p[0] + w // 2, p[1] + w // 2], fill=col)
    return L


def emblem_update(col):
    # two circular arrows (refresh) around a download arrow
    L = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(L)
    cx, cy, R, w = 512, 380, 200, 26
    for a0 in (200, 20):
        d.arc([cx - R, cy - R, cx + R, cy + R], a0, a0 + 130, fill=col, width=w)
        a = math.radians(a0 + 130)
        tx, ty = cx + math.cos(a) * R, cy + math.sin(a) * R
        # arrow head pointing along the circle (clockwise)
        dx, dy = -math.sin(a), math.cos(a)
        nx, ny = math.cos(a), math.sin(a)
        L_ = 62
        d.polygon([(tx + dx * L_, ty + dy * L_), (tx + nx * 44 - dx * 6, ty + ny * 44 - dy * 6), (tx - nx * 44 - dx * 6, ty - ny * 44 - dy * 6)], fill=col)
    d.ellipse([cx - R + 58, cy - R + 58, cx + R - 58, cy + R - 58], outline=col[:3] + (110,), width=4)
    # download arrow
    d.rectangle([cx - 20, cy - 92, cx + 20, cy + 22], fill=col)
    d.polygon([(cx - 70, cy + 6), (cx + 70, cy + 6), (cx, cy + 82)], fill=col)
    d.rectangle([cx - 86, cy + 98, cx + 86, cy + 112], fill=col)
    return L


def emblem_quest(col):
    # a speech bubble with an exclamation mark (a quest giver)
    L = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(L)
    cx, cy = 512, 370
    w, h = 400, 290
    x0, y0 = cx - w // 2, cy - h // 2
    d.rounded_rectangle([x0, y0, x0 + w, y0 + h], radius=70, outline=col, width=16)
    # tail of the bubble
    d.polygon([(x0 + 95, y0 + h - 6), (x0 + 60, y0 + h + 85), (x0 + 175, y0 + h - 6)], fill=col)
    d.rectangle([x0 + 102, y0 + h - 22, x0 + 168, y0 + h - 4], fill=(0, 0, 0, 0))
    # exclamation mark
    d.rounded_rectangle([cx - 22, y0 + 52, cx + 22, y0 + 182], radius=16, fill=col)
    d.ellipse([cx - 25, y0 + 203, cx + 25, y0 + 253], fill=col)
    return L


def emblem_bots(col):
    # a scope reticle with range marks, a soldier silhouette (helmet + shoulders) in the centre
    L = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(L)
    cx, cy, R = 512, 380, 225
    d.ellipse([cx - R, cy - R, cx + R, cy + R], outline=col, width=16)
    r2 = R - 40
    d.ellipse([cx - r2, cy - r2, cx + r2, cy + r2], outline=col[:3] + (110,), width=4)
    for dx, dy, g in ((1, 0, 130), (-1, 0, 130), (0, 1, 160), (0, -1, 125)):
        d.line([cx + dx * (R + 34), cy + dy * (R + 34), cx + dx * g, cy + dy * g], fill=col, width=12)
    # soldier: helmet, head, shoulders
    hx, hy = cx, cy - 6
    d.chord([hx - 62, hy - 92, hx + 62, hy + 30], 180, 360, fill=col)          # helmet dome
    d.rectangle([hx - 74, hy - 32, hx + 74, hy - 20], fill=col)                # brim
    d.ellipse([hx - 40, hy - 22, hx + 40, hy + 52], fill=col)                  # face
    d.pieslice([hx - 110, hy + 46, hx + 110, hy + 220], 180, 360, fill=col)    # shoulders
    d.rectangle([hx - 110, hy + 128, hx + 110, hy + 136], fill=(0, 0, 0, 0))
    # the red dot
    d.ellipse([cx - 12, cy - 12, cx + 12, cy + 12], fill=(214, 38, 32, 255))
    return L


CFG = {
    "kpk": ("KPK", "PDA  ·  MAP  ·  FACTIONS", (150, 224, 120, 255), lines_kpk, emblem_kpk),
    "psizone": ("PSI ZONE", "FIELD  ·  PHANTOMS  ·  FEAR", (176, 132, 255, 255), lines_psi, emblem_psi),
    "metro": ("METRO", "RAILS  ·  TUNNELS  ·  LINES", (232, 178, 58, 255), lines_metro, emblem_metro),
    "quest": ("QUEST", "TALK  ·  TASKS  ·  REWARDS", (120, 214, 170, 255), lines_quest, emblem_quest),
    "bots": ("BOTS", "CAMPS  ·  PATROLS  ·  AMBUSH", (232, 112, 72, 255), lines_bots, emblem_bots),
    "serverupdate": ("SERVER UPDATE", "CHECK  ·  WARN  ·  RESTART", (88, 196, 230, 255), lines_update, emblem_update),
}

title, sub, col, lines_fn, emblem_fn = CFG[MOD]
bg = background(lines_fn)
bg = glow_paste(bg, emblem_fn(col))

d = ImageDraw.Draw(bg)
size = 168
title_font = ImageFont.truetype(F_BLACK, size)
while d.textlength(title, font=title_font) > S - 260:
    size -= 6
    title_font = ImageFont.truetype(F_BLACK, size)
tw = d.textlength(title, font=title_font)
tx, ty = (S - tw) / 2, 640 + (168 - size) * 0.6
shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
ImageDraw.Draw(shadow).text((tx + 6, ty + 8), title, font=title_font, fill=(0, 0, 0, 230))
bg = Image.alpha_composite(bg, shadow.filter(ImageFilter.GaussianBlur(6)))
d = ImageDraw.Draw(bg)
d.text((tx, ty), title, font=title_font, fill=(236, 232, 220, 255))
# no wider than the PvP LOG subtitle: the corner ribbon must not cover it
ssize = 44
sub_font = ImageFont.truetype(F_TITLE, ssize)
while d.textlength(sub, font=sub_font) > 500:
    ssize -= 2
    sub_font = ImageFont.truetype(F_TITLE, ssize)
sw = d.textlength(sub, font=sub_font)
d.text(((S - sw) / 2, 640 + 196), sub, font=sub_font, fill=col)

grain = Image.effect_noise((S, S), 22).convert("L")
grain = Image.merge("RGBA", (grain, grain, grain, Image.new("L", (S, S), 20)))
bg = Image.alpha_composite(bg, grain)

# the corner ribbon, exactly as on PvP LOG
band_w, band_h = 640, 84
band = Image.new("RGBA", (band_w, band_h), (0, 0, 0, 0))
bd = ImageDraw.Draw(band)
bd.rectangle([0, 0, band_w, band_h], fill=RED)
bd.rectangle([0, 5, band_w, 8], fill=(20, 16, 14, 120))
bd.rectangle([0, band_h - 9, band_w, band_h - 6], fill=(20, 16, 14, 120))
rib_font = ImageFont.truetype(F_MONO, 42)
rw = bd.textlength(AUTHOR, font=rib_font)
bbox = bd.textbbox((0, 0), AUTHOR, font=rib_font)
bd.text(((band_w - rw) / 2, (band_h - (bbox[3] - bbox[1])) / 2 - bbox[1]), AUTHOR, font=rib_font, fill=(245, 240, 230, 255))
rot = band.rotate(-45, expand=True, resample=Image.BICUBIC)
off = 150
px_, py_ = off - rot.width // 2, S - off - rot.height // 2
rib_shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
sh = Image.new("RGBA", rot.size, (0, 0, 0, 0))
sh.putalpha(rot.split()[3].point(lambda a: int(a * 0.7)))
rib_shadow.paste(sh, (px_ + 6, py_ + 6), sh)
bg = Image.alpha_composite(bg, rib_shadow.filter(ImageFilter.GaussianBlur(8)))
layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
layer.paste(rot, (px_, py_), rot)
bg = Image.alpha_composite(bg, layer)

out = bg.convert("RGB")
out.save(OUT + "/preview.jpg", quality=90, optimize=True)
out.resize((512, 512), Image.LANCZOS).save(OUT + "/preview_512.jpg", quality=92, optimize=True)
print("ok", MOD)

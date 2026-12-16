# Генератор графики для шутера: текстуры, спрайты, оружие, лицо, логотип.
# 0 = прозрачно, 1 = тёмный (чернила), 2 = светлый. Маска = всё, что не 0.
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import random, math, sys
random.seed(7)
OUT = sys.argv[1]
items = []  # (name, w, h, ink_bits, mask_bits or None)

def pack(img, val_fn):
    w, h = img.size; rb = (w + 7) // 8; out = []
    px = img.load()
    for y in range(h):
        for bx in range(rb):
            b = 0
            for k in range(8):
                x = bx * 8 + k
                if x < w and val_fn(px[x, y]): b |= 0x80 >> k
            out.append(b)
    return out

def outline(img):
    # светлая обводка вокруг фигуры — видно на тёмном фоне
    w, h = img.size; px = img.load(); res = img.copy(); r = res.load()
    for y in range(h):
        for x in range(w):
            if px[x, y] == 0:
                for dx, dy in ((1,0),(-1,0),(0,1),(0,-1)):
                    X, Y = x+dx, y+dy
                    if 0 <= X < w and 0 <= Y < h and px[X, Y] == 1:
                        r[x, y] = 2; break
    return res

def add_sprite(name, img, ol=True):
    if ol: img = outline(img)
    items.append((name, img.size[0], img.size[1], pack(img, lambda v: v == 1), pack(img, lambda v: v != 0)))
    return img

def add_tex(name, img):  # 1 = тёмная деталь
    items.append((name, img.size[0], img.size[1], pack(img, lambda v: v == 1), None))
    return img

def canvas(w, h): 
    im = Image.new("L", (w, h), 0); return im, ImageDraw.Draw(im)

sheet = []

# ---------------- текстуры 32x32 ----------------
def tex_brick():
    im, d = canvas(32, 32)
    for row in range(4):
        y = row * 8
        d.line((0, y, 31, y), fill=1)
        off = 0 if row % 2 == 0 else 8
        for x in range(off, 32, 16): d.line((x, y, x, y + 7), fill=1)
    for _ in range(26):
        x, y = random.randrange(32), random.randrange(32)
        if y % 8: d.point((x, y), fill=1)
    return im
def tex_tech():
    im, d = canvas(32, 32)
    d.rectangle((0, 0, 31, 31), outline=1)
    d.rectangle((3, 3, 28, 13), outline=1)
    d.rectangle((3, 18, 13, 28), outline=1)
    d.rectangle((18, 18, 28, 28), outline=1)
    for x in range(5, 27, 3): d.line((x, 6, x, 10), fill=1)
    for (x, y) in ((1, 1), (30, 1), (1, 30), (30, 30), (16, 16), (8, 23), (23, 23)): d.point((x, y), fill=1)
    d.line((0, 15, 31, 15), fill=1); d.line((0, 16, 31, 16), fill=1)
    return im
def tex_hell():
    im, d = canvas(32, 32)
    # органика: вены и черепок
    for k in range(5):
        x, y = random.randrange(32), random.randrange(32)
        pts = [(x, y)]
        for s in range(10):
            x = (x + random.choice((-2, -1, 1, 2))) % 32; y = (y + random.choice((1, 2, 3))) % 32
            pts.append((x, y))
        for a, b in zip(pts, pts[1:]):
            if abs(a[0]-b[0]) < 8 and abs(a[1]-b[1]) < 8: d.line((a, b), fill=1)
    d.ellipse((10, 8, 21, 19), outline=1)
    d.rectangle((13, 12, 14, 13), fill=1); d.rectangle((17, 12, 18, 13), fill=1)
    d.line((13, 17, 18, 17), fill=1); d.line((12, 19, 19, 22), fill=1)
    return im
def tex_door():
    im, d = canvas(32, 32)
    d.rectangle((0, 0, 31, 31), outline=1)
    d.rectangle((2, 2, 29, 29), outline=1)
    for y in range(6, 27, 5): d.line((5, y, 26, y), fill=1)
    d.rectangle((14, 0, 17, 31), fill=1)
    d.rectangle((24, 14, 26, 18), fill=1)
    return im
def tex_exit():
    im, d = canvas(32, 32)
    d.rectangle((0, 0, 31, 31), outline=1)
    d.rectangle((3, 3, 28, 12), fill=1)
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf", 9)
    d.text((4, 3), "EXIT", fill=0, font=f)
    # стрелка
    d.polygon([(8, 22), (18, 16), (18, 19), (25, 19), (25, 25), (18, 25), (18, 28)], fill=1)
    return im
textures = [("tex_brick", tex_brick()), ("tex_tech", tex_tech()), ("tex_hell", tex_hell()), ("tex_door", tex_door()), ("tex_exit", tex_exit())]
for n, im in textures: add_tex(n, im); sheet.append((n, im))

# ---------------- бес 24x32 ----------------
def imp(frame):
    im, d = canvas(24, 32)
    if frame in ("walk1", "walk2", "attack", "pain"):
        # голова, рога, глаза
        d.ellipse((8, 3, 15, 11), fill=1)
        d.line((9, 5, 6, 0), fill=1); d.line((14, 5, 17, 0), fill=1)
        d.point((10, 7), fill=2); d.point((13, 7), fill=2)
        d.line((10, 9, 13, 9), fill=2)
        # торс
        d.polygon([(6, 11), (17, 11), (16, 21), (7, 21)], fill=1)
        for y in (14, 17): d.line((9, y, 14, y), fill=2)
        # шипы на плечах
        d.point((6, 10), fill=1); d.point((17, 10), fill=1)
        if frame == "attack":
            d.line((7, 12, 4, 4), fill=1, width=2); d.line((16, 12, 19, 4), fill=1, width=2)
            d.ellipse((8, -1, 15, 5), fill=2, outline=1)
        else:
            sw = 1 if frame == "walk1" else -1
            d.line((6, 12, 3 + sw, 20), fill=1, width=2); d.line((17, 12, 20 + sw, 20), fill=1, width=2)
            d.point((2 + sw, 21), fill=1); d.point((4 + sw, 21), fill=1); d.point((19 + sw, 21), fill=1); d.point((21 + sw, 21), fill=1)
        if frame == "walk2":
            d.line((9, 21, 7, 31), fill=1, width=3); d.line((14, 21, 15, 31), fill=1, width=3)
        else:
            d.line((9, 21, 9, 31), fill=1, width=3); d.line((14, 21, 16, 31), fill=1, width=3)
        if frame == "pain":
            d.ellipse((8, 12, 15, 19), fill=2)
    elif frame == "die1":
        d.ellipse((5, 12, 12, 19), fill=1)
        d.polygon([(10, 16), (20, 18), (19, 26), (8, 24)], fill=1)
        d.line((10, 24, 6, 31), fill=1, width=3); d.line((16, 25, 21, 31), fill=1, width=3)
        d.point((8, 15), fill=2)
    else:  # die2 — лежит
        d.polygon([(1, 31), (4, 25), (12, 24), (22, 27), (23, 31)], fill=1)
        d.ellipse((2, 23, 8, 29), fill=1); d.line((3, 24, 1, 21), fill=1)
        d.line((6, 29, 18, 28), fill=2)
    return im
for f in ("walk1", "walk2", "attack", "pain", "die1", "die2"):
    sheet.append(("imp_" + f, add_sprite("imp_" + f, imp(f))))

# ---------------- громила 32x24 ----------------
def brute(frame):
    im, d = canvas(32, 24)
    if frame != "dead":
        d.ellipse((4, 2, 27, 19), fill=1)  # туша
        d.ellipse((9, 3, 22, 12), fill=1)
        d.point((12, 6), fill=2); d.point((19, 6), fill=2)
        jaw = 13 if frame == "bite" else 11
        d.rectangle((10, 9, 21, jaw + 2), fill=1)
        for x in range(10, 22, 2):
            d.point((x, 9), fill=2); d.point((x + 1, jaw + 2), fill=2)
        if frame == "bite": d.rectangle((11, 10, 20, jaw + 1), fill=2)
        d.line((4, 8, 1, 14), fill=1, width=3); d.line((27, 8, 30, 14), fill=1, width=3)
        o = 0 if frame == "walk1" else 2
        d.line((9, 18, 7 + o, 23), fill=1, width=4); d.line((22, 18, 24 - o, 23), fill=1, width=4)
    else:
        d.ellipse((3, 15, 28, 23), fill=1); d.line((8, 18, 24, 19), fill=2)
        d.point((10, 17), fill=2)
    return im
for f in ("walk1", "walk2", "bite", "dead"):
    sheet.append(("brute_" + f, add_sprite("brute_" + f, brute(f))))

# ---------------- оружие 40x24 ----------------
def pistol(fire):
    im, d = canvas(48, 34)
    o = 6  # место сверху под вспышку
    d.rectangle((20, o + 0, 27, o + 15), fill=1)          # затвор
    d.line((22, o + 1, 22, o + 13), fill=2)               # блик
    d.rectangle((23, o - 2, 24, o), fill=1)               # мушка
    d.polygon([(17, o + 13), (30, o + 13), (31, o + 19), (16, o + 19)], fill=1)
    # кисть, обхватившая рукоять
    d.polygon([(9, 33), (12, o + 18), (18, o + 15), (29, o + 15), (35, o + 18), (39, 33)], fill=2)
    d.line((14, o + 20, 34, o + 20), fill=1); d.line((13, o + 23, 35, o + 23), fill=1)
    d.line((12, o + 26, 36, o + 26), fill=1)
    d.line((24, o + 15, 24, o + 19), fill=1)
    if fire:
        d.polygon([(24, 0), (21, 4), (16, 2), (20, 6), (17, 9), (24, 7), (31, 9), (28, 6), (32, 2), (27, 4)], fill=2)
        d.point((24, 4), fill=1)
    return im
def shotgun(fire):
    im, d = canvas(48, 34)
    o = 6
    d.polygon([(15, o + 1), (22, o + 1), (21, o + 20), (13, o + 20)], fill=1)   # левый ствол
    d.polygon([(26, o + 1), (33, o + 1), (35, o + 20), (27, o + 20)], fill=1)   # правый ствол
    d.line((17, o + 3, 16, o + 18), fill=2); d.line((30, o + 3, 31, o + 18), fill=2)
    d.rectangle((16, o, 21, o + 1), fill=2); d.rectangle((27, o, 32, o + 1), fill=2)  # дула
    d.polygon([(10, o + 17), (38, o + 17), (40, 33), (8, 33)], fill=1)            # цевьё
    for y in (o + 20, o + 23, o + 26): d.line((12, y, 36, y), fill=2)
    d.polygon([(2, 33), (5, o + 20), (11, o + 19), (12, 33)], fill=2)             # руки
    d.polygon([(36, 33), (37, o + 19), (43, o + 20), (46, 33)], fill=2)
    if fire:
        d.ellipse((11, 0, 37, 10), fill=2); d.ellipse((19, 2, 29, 8), fill=1); d.ellipse((22, 3, 26, 7), fill=2)
    return im
def fist(punch):
    im, d = canvas(48, 34)
    y = 6 if punch else 16
    d.rounded_rectangle((14, y, 34, y + 13), 4, fill=2, outline=1)
    for x in (19, 24, 29): d.line((x, y, x, y + 6), fill=1)
    d.line((16, y + 9, 26, y + 9), fill=1)
    d.rectangle((17, y + 13, 31, 33), fill=2, outline=1)
    return im
for n, im in (("w_pistol", pistol(False)), ("w_pistol_f", pistol(True)), ("w_shotgun", shotgun(False)), ("w_shotgun_f", shotgun(True)), ("w_fist", fist(False)), ("w_fist_f", fist(True))):
    sheet.append((n, add_sprite(n, im)))

# ---------------- лицо 14x14 ----------------
def face(kind):
    im, d = canvas(14, 14)
    d.rounded_rectangle((1, 1, 12, 13), 4, fill=2, outline=1)
    d.chord((1, 0, 12, 8), 180, 360, fill=1)  # шлем
    look = {"left": -1, "right": 1}.get(kind, 0)
    if kind == "dead":
        for cx in (4, 9):
            d.line((cx - 1, 5, cx + 1, 7), fill=1); d.line((cx - 1, 7, cx + 1, 5), fill=1)
        d.line((4, 10, 9, 10), fill=1)
    else:
        d.point((4 + look, 6), fill=1); d.point((9 + look, 6), fill=1)
        if kind == "grin":
            d.line((3, 9, 10, 9), fill=1); d.line((4, 10, 9, 10), fill=1)
        elif kind == "hurt":
            d.line((4, 10, 9, 10), fill=1); d.point((10, 8), fill=1); d.point((2, 11), fill=1)
        else:
            d.line((5, 10, 8, 10), fill=1)
    return im
for k in ("normal", "left", "right", "grin", "hurt", "dead"):
    n = "face_" + k; im = face(k)
    items.append((n, 14, 14, pack(im, lambda v: v == 1), pack(im, lambda v: v != 0))); sheet.append((n, im))

# ---------------- предметы 16x16 ----------------
def medkit():
    im, d = canvas(16, 16); d.rectangle((1, 6, 14, 15), fill=2, outline=1)
    d.rectangle((6, 8, 9, 13), fill=1); d.rectangle((4, 10, 11, 11), fill=1); d.rectangle((5, 4, 10, 6), outline=1); return im
def ammo():
    im, d = canvas(16, 16); d.rectangle((2, 8, 13, 15), fill=1)
    for x in (4, 7, 10): d.rectangle((x, 3, x + 1, 8), fill=2, outline=1)
    d.line((3, 11, 12, 11), fill=2); return im
def gunpick():
    im, d = canvas(16, 16); d.line((0, 12, 15, 9), fill=1, width=2); d.polygon([(0, 11), (5, 12), (4, 15), (0, 15)], fill=1)
    d.line((6, 10, 15, 8), fill=2); return im
def fireball():
    im, d = canvas(10, 10); d.ellipse((0, 0, 9, 9), fill=1); d.ellipse((2, 2, 7, 7), fill=2); return im
for n, f in (("it_med", medkit), ("it_ammo", ammo), ("it_shotgun", gunpick), ("fireball", fireball)):
    sheet.append((n, add_sprite(n, f())))

# ---------------- логотип ----------------
f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 26)
im = Image.new("L", (96, 26), 0); d = ImageDraw.Draw(im)
w = d.textlength("ДУМ", font=f); d.text(((96 - w) / 2, -4), "ДУМ", fill=1, font=f)
# прорези как у металлических букв
px = im.load()
for y in (8, 15):
    for x in range(96):
        if px[x, y] == 1: px[x, y] = 2
add_sprite("logo", im); sheet.append(("logo", outline(im)))

# ---------------- вывод ----------------
with open(OUT + ".c", "w") as c, open(OUT + ".h", "w") as h:
    h.write("/* сгенерировано tools/doom_assets.py */\n#ifndef DOOM_ASSETS_H\n#define DOOM_ASSETS_H\n#include <stdint.h>\n\n")
    h.write("typedef struct { uint8_t w, h; const uint8_t *ink; const uint8_t *mask; } dsprite_t;\n\n")
    c.write('/* сгенерировано tools/doom_assets.py */\n#include "doom_assets.h"\n#include <stddef.h>\n\n')
    for name, w, hh, ink, mask in items:
        c.write(f"static const uint8_t {name}_ink[{len(ink)}] = {{{','.join(str(b) for b in ink)}}};\n")
        if mask: c.write(f"static const uint8_t {name}_mask[{len(mask)}] = {{{','.join(str(b) for b in mask)}}};\n")
        c.write(f"const dsprite_t {name} = {{{w}, {hh}, {name}_ink, {name + '_mask' if mask else 'NULL'}}};\n\n")
        h.write(f"extern const dsprite_t {name};\n")
    h.write("\n#endif\n")
    c.write("")
# лист для просмотра
S = 4; W = 560; x = y = 0; rowh = 0
big = Image.new("RGB", (W, 1400), (60, 70, 50)); 
for name, im in sheet:
    w, hh = im.size
    if x + w * S + 6 > W: x = 0; y += rowh + 6; rowh = 0
    pal = {0: (110, 125, 90), 1: (20, 32, 22), 2: (200, 210, 170)}
    for yy in range(hh):
        for xx in range(w):
            col = pal[im.getpixel((xx, yy))]
            for a in range(S):
                for b in range(S): big.putpixel((x + xx * S + a, y + yy * S + b), col)
    x += w * S + 6; rowh = max(rowh, hh * S)
big.crop((0, 0, W, y + rowh + 4)).save(OUT + "_sheet.png")
print("bytes:", sum(len(i[3]) + (len(i[4]) if i[4] else 0) for i in items))

"""ai-buddy lock-face mock (clean-room). White robot eyes in the spirit of FluxGarage RoboEyes
(GPL-3.0; NO code copied: geometry written from the README's description only), plus the
always-on minimalist B/W analog clock. 466x466 round AMOLED. Mirrors ab_lockface.c geometry."""
import math, sys
from PIL import Image, ImageDraw

S = 466; C = S // 2; SS = 4  # supersampling
W, K, G = (255, 255, 255), (0, 0, 0), (90, 90, 90)

def canvas():
    im = Image.new("RGB", (S * SS, S * SS), K); return im, ImageDraw.Draw(im)

def finish(im, name):
    im = im.resize((S, S), Image.LANCZOS)
    m = Image.new("L", (S, S), 0); ImageDraw.Draw(m).ellipse((0, 0, S - 1, S - 1), fill=255)
    out = Image.new("RGB", (S, S), (24, 24, 24)); out.paste(im, (0, 0), m); out.save(name); return out

def s(v): return int(round(v * SS))

def clock(name, hh=10, mm=9, ss=None):
    im, d = canvas(); r = C - 18
    for i in range(60):                       # ticks: 12 long, 48 dots
        a = math.radians(i * 6 - 90)
        if i % 5 == 0:
            r1, r2, w = r - 26, r, 5 if i % 15 == 0 else 3
            d.line([(s(C + r1 * math.cos(a)), s(C + r1 * math.sin(a))), (s(C + r2 * math.cos(a)), s(C + r2 * math.sin(a)))], fill=W, width=s(w))
        else:
            x, y = C + (r - 4) * math.cos(a), C + (r - 4) * math.sin(a)
            d.ellipse((s(x - 1.3), s(y - 1.3), s(x + 1.3), s(y + 1.3)), fill=G)
    def hand(angle, length, width, tail=18, col=W):
        a = math.radians(angle - 90)
        p1 = (s(C - tail * math.cos(a)), s(C - tail * math.sin(a))); p2 = (s(C + length * math.cos(a)), s(C + length * math.sin(a)))
        d.line([p1, p2], fill=col, width=s(width))
        for p in (p1, p2): d.ellipse((p[0] - s(width / 2), p[1] - s(width / 2), p[0] + s(width / 2), p[1] + s(width / 2)), fill=col)
    hand((hh % 12) * 30 + mm * 0.5, 112, 9)
    hand(mm * 6, 170, 6)
    if ss is not None: hand(ss * 6, 182, 2, 30, (200, 200, 200))
    d.ellipse((s(C - 9), s(C - 9), s(C + 9), s(C + 9)), fill=W); d.ellipse((s(C - 4), s(C - 4), s(C + 4), s(C + 4)), fill=K)
    return finish(im, name)

# eye model (px): width, height, radius, gap. Lids/cheeks are drawn in the background colour.
EW, EH, ER, GAP, EY = 118, 128, 30, 46, C - 6
KEEP = (0, 0, 0)

def heart(d, cx, cy, w, h):
    """Filled heart centred at (cx, cy): two circles + a triangle (clean-room)."""
    r = w / 4
    d.ellipse((s(cx - 2 * r), s(cy - h / 2), s(cx), s(cy - h / 2 + 2 * r)), fill=W)
    d.ellipse((s(cx), s(cy - h / 2), s(cx + 2 * r), s(cy - h / 2 + 2 * r)), fill=W)
    d.polygon([(s(cx - 2 * r + 1), s(cy - h / 2 + r * 1.15)), (s(cx + 2 * r - 1), s(cy - h / 2 + r * 1.15)), (s(cx), s(cy + h / 2))], fill=W)

def one_eye(d, i, x, y0, w, h, mood, open_):
    """Draw eye i (0 = left on screen) with top-left (x, y0), size (w, h)."""
    inner = x + w if i == 0 else x
    outer = x if i == 0 else x + w
    if mood == "heart":
        heart(d, x + w / 2, y0 + h / 2, w * 1.05, h * 0.95); return
    if mood == "closed_happy":                  # wink / laugh: upside-down U arc (^)
        cx, cy = x + w / 2, y0 + h * 0.62
        d.arc((s(cx - w / 2), s(cy - h * 0.42), s(cx + w / 2), s(cy + h * 0.42)), 200, 340, fill=W, width=s(16)); return
    hh = max(6, h * open_); yy = y0 + (h - hh) / 2
    r = w / 2 if mood == "surprised" else min(ER, hh / 2)
    d.rounded_rectangle((s(x), s(yy), s(x + w), s(yy + hh)), radius=s(min(r, hh / 2)), fill=W)
    if mood == "tired":
        d.polygon([(s(outer), s(yy - 1)), (s(inner), s(yy - 1)), (s(outer), s(yy + hh * 0.5))], fill=KEEP)
    if mood == "angry":
        d.polygon([(s(inner), s(yy - 1)), (s(outer), s(yy - 1)), (s(inner), s(yy + hh * 0.5))], fill=KEEP)
    if mood in ("happy", "soft", "joy"):        # cheeks push up from below
        k = {"happy": 0.48, "soft": 0.74, "joy": 0.40}[mood]
        top = yy + hh * k
        d.ellipse((s(x - w * 0.35), s(top), s(x + w * 1.35), s(top + hh * 1.6)), fill=KEEP)

def face(name=None, moods=("soft", "soft"), open_=(1.0, 1.0), look=(0, 0), scale=((1, 1), (1, 1)), dy=0, save=True):
    """Two eyes; per-eye mood/openness/scale. look = (dx, dy) gaze offset, dy = whole-face bounce."""
    im, d = canvas()
    for i in range(2):
        w, h = EW * scale[i][0], EH * scale[i][1]
        cx = (C - GAP / 2 - EW / 2 if i == 0 else C + GAP / 2 + EW / 2) + look[0]
        cy = EY + look[1] + dy
        one_eye(d, i, cx - w / 2, cy - h / 2, w, h, moods[i], open_[i])
    if not save:
        return im
    return finish(im, name)

def small(im):
    im = im.resize((S, S), Image.LANCZOS)
    m = Image.new("L", (S, S), 0); ImageDraw.Draw(m).ellipse((0, 0, S - 1, S - 1), fill=255)
    out = Image.new("RGB", (S, S), (24, 24, 24)); out.paste(im, (0, 0), m); return out

# ---------- stills ----------
stills = [
    clock("01-aod-clock.png"),
    clock("02-aod-clock-seconds.png", 3, 41, 22),
    face("03-face-default.png"),                                             # idle = soft smile (happy-leaning)
    face("04-face-blink.png", open_=(0.08, 0.08)),
    face("05-face-happy.png", ("happy", "happy")),
    face("06-face-tired.png", ("tired", "tired")),
    face("07-face-angry.png", ("angry", "angry")),
    face("08-face-look-left.png", look=(-40, 0)),
    face("09-face-laugh.png", ("closed_happy", "closed_happy"), dy=-10),
    face("10-face-wink.png", ("soft", "closed_happy")),
    face("11-face-heart-eyes.png", ("heart", "heart")),
    face("12-face-surprised.png", ("surprised", "surprised"), scale=((1.0, 0.92), (1.0, 0.92))),
    face("13-face-curious.png", ("default", "default"), look=(22, -34), scale=((0.86, 0.86), (1.14, 1.14))),
    face("14-face-joy-hop.png", ("joy", "joy"), dy=-28),
    face("15-face-playful-look.png", ("soft", "soft"), look=(46, -20), scale=((1.08, 1.0), (0.94, 0.94))),
    face("16-face-neutral.png", ("default", "default")),
]
sheet = Image.new("RGB", (S * 4 + 50, S * 4 + 50), (40, 40, 40))
for i, f in enumerate(stills): sheet.paste(f, (10 + (i % 4) * (S + 10), 10 + (i // 4) * (S + 10)))
sheet.save("lockface-contact-sheet.png")

# ---------- digital clock face (t986u) ----------
from PIL import ImageFont
FONT = "/usr/share/fonts/truetype/sand-box/google/Montserrat/Montserrat-VariableFont_wght.ttf"
def font(px, weight):
    f = ImageFont.truetype(FONT, s(px))
    try: f.set_variation_by_axes([weight])
    except Exception: pass
    return f

# layout (px on 466x466): digit column centred at x=176; hours box top y=78, minutes box bottom y=388
DIG_PX, DIG_W, DIG_CX, HOUR_Y, MIN_Y = 150, 640, 176, 82, 232
RCX = 336                                     # right column centre x
SUN = (255, 196, 61); CLOUD = (225, 231, 240)

def weather_icon(d, cx, cy, kind="partly", colour=True):
    sun = SUN if colour else W; cl = CLOUD if colour else W
    if kind in ("sun", "partly"):
        sx, sy, r = (cx - 10, cy - 12, 22) if kind == "partly" else (cx, cy, 26)
        for k in range(8):
            a = math.radians(k * 45)
            d.line([(s(sx + (r + 7) * math.cos(a)), s(sy + (r + 7) * math.sin(a))), (s(sx + (r + 15) * math.cos(a)), s(sy + (r + 15) * math.sin(a)))], fill=sun, width=s(5))
        d.ellipse((s(sx - r), s(sy - r), s(sx + r), s(sy + r)), fill=sun)
    if kind == "partly":
        bx, by = cx + 6, cy + 14                  # cloud: 3 circles + base, outlined in black for separation
        parts = [(bx - 20, by, 17), (bx + 2, by - 10, 22), (bx + 24, by + 2, 15)]
        for x, y, r in parts: d.ellipse((s(x - r - 4), s(y - r - 4), s(x + r + 4), s(y + r + 4)), fill=K)
        d.rounded_rectangle((s(bx - 40), s(by - 2), s(bx + 43), s(by + 19)), radius=s(10), fill=K)
        for x, y, r in parts: d.ellipse((s(x - r), s(y - r), s(x + r), s(y + r)), fill=cl)
        d.rounded_rectangle((s(bx - 36), s(by), s(bx + 39), s(by + 17)), radius=s(8), fill=cl)

def digital(name, hh="07", mm="28", date="12\u00b702", temp="24\u00b0", aod=False, seconds=None):
    im, d = canvas()
    big = font(DIG_PX, DIG_W)
    grey = (150, 150, 150) if aod else W        # AOD: thinner/dimmer digits to cut OLED power
    for txt, y in ((hh, HOUR_Y), (mm, MIN_Y)):
        d.text((s(DIG_CX), s(y)), txt, font=big if not aod else font(DIG_PX, 400), fill=W if not aod else (200, 200, 200), anchor="mt")
    if not aod:
        weather_icon(d, RCX, 168, "partly", True)
        small_f = font(32, 600)
        d.text((s(RCX), s(258)), date, font=small_f, fill=W, anchor="mm")
        d.text((s(RCX), s(306)), temp, font=small_f, fill=(170, 170, 170), anchor="mm")
        if seconds is not None:
            d.text((s(RCX), s(350)), seconds, font=font(22, 500), fill=(120, 120, 120), anchor="mm")
    else:
        d.text((s(RCX), s(258)), date, font=font(30, 400), fill=(150, 150, 150), anchor="mm")
    return finish(im, name)

digi = [
    digital("17-digital-clock.png"),
    digital("18-digital-clock-seconds.png", seconds=":41"),
    digital("19-digital-clock-aod.png", aod=True),
]
sheet2 = Image.new("RGB", (S * 4 + 50, S * 5 + 60), (40, 40, 40))
for i, f in enumerate(stills + digi): sheet2.paste(f, (10 + (i % 4) * (S + 10), 10 + (i // 4) * (S + 10)))
sheet2.save("lockface-contact-sheet.png")
print("ok digital")

# ---------- animations (GIF + frame strip) ----------
def anim(name, frames, ms):
    imgs = [small(face(save=False, **f)).resize((233, 233), Image.LANCZOS) for f in frames]
    imgs[0].save(f"anim-{name}.gif", save_all=True, append_images=imgs[1:], duration=ms, loop=0)
    strip = Image.new("RGB", (len(imgs) * 238 + 5, 243), (40, 40, 40))
    for i, im in enumerate(imgs): strip.paste(im, (5 + i * 238, 5))
    strip.save(f"anim-{name}-strip.png")

L = ("closed_happy", "closed_happy")
anim("laugh", [dict(moods=L, dy=d) for d in (0, -14, 0, -14, 0, -14, 0)] + [dict(moods=("happy", "happy"))], 110)
anim("idle-blink-wander", [dict()] * 3 + [dict(open_=(0.45, 0.45)), dict(open_=(0.08, 0.08)), dict(open_=(0.45, 0.45))]
     + [dict(look=(x, y)) for x, y in ((-12, 0), (-28, -6), (-28, -6), (-14, -3), (0, 0), (18, 8), (30, 10), (30, 10), (12, 4), (0, 0))], 120)
anim("joy-hop", [dict(moods=("joy", "joy"), dy=d, scale=((1 + q, 1 - q),) * 2) for d, q in ((0, 0.08), (-20, -0.04), (-34, -0.06), (-20, -0.04), (0, 0.10), (0, 0.0))], 90)
anim("playful-look-around", [dict(look=p, scale=sc) for p, sc in (
    ((0, 0), ((1, 1), (1, 1))), ((-44, -18), ((0.94, 0.94), (1.08, 1.0))), ((-44, -18), ((0.94, 0.94), (1.08, 1.0))),
    ((0, 0), ((1, 1), (1, 1))), ((44, -18), ((1.08, 1.0), (0.94, 0.94))), ((44, -18), ((1.08, 1.0), (0.94, 0.94))),
    ((0, 12), ((1, 1), (1, 1))))] + [dict(moods=("soft", "closed_happy")), dict()], 180)
anim("wink", [dict(), dict(moods=("soft", "soft"), open_=(1, 0.4)), dict(moods=("soft", "closed_happy")), dict(moods=("soft", "closed_happy")), dict(open_=(1, 0.4)), dict()], 120)
print("ok")

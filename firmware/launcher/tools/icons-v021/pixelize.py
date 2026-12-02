"""ai-buddy launcher 0.2.1: real logos redrawn as pixel art.
Majority vote per cell on a limited palette (hex taken from each logo), no AA, integer scale."""
import sys
from collections import Counter
from PIL import Image, ImageDraw
R = "logos-ref/"; OUT = "pixel-v021/"
G = int(sys.argv[1]) if len(sys.argv) > 1 else 28   # grid cells
K = 112 // G
def hx(h): h = h.lstrip("#"); return tuple(int(h[i:i+2], 16) for i in (0, 2, 4))
# name: (ref file, crop box in ref px or None=alpha bbox, palette, tile bg)
# INK: palette indices for thin strokes; a cell takes the ink if >= INK_T of its area is ink
INK = {"asistente": [2, 3, 4], "instinct": [1], "orca": [2, 3], "cue": [3]}
INK_T = 0.28
INK_TS = {"orca": 0.10}
SPEC = {
 "asistente": ("xiaozhi.png", None, ["#F5FBFF", "#FFFFFF", "#19C6E8", "#1498FF", "#1760FF"], "#F5FBFF"),
 "grokbot":   ("grokbot.png", None, ["#000000", "#FFFFFF", "#D4D4D4"], None),
 "cue":       ("cue.png", None, ["#FFFFFF", "#429DFA", "#F2F2F2", "#1F1F1F", "#D6D6D6"], None),
 "instinct":  ("instinct-apple-touch-icon.png", (40, 22, 140, 122), ["#F4EFEC", "#060A09"], "#F4EFEC"),
 "openbot":   ("openbot.png", None, ["#E1C1FD", "#CEAEED", "#B498CF", "#2B2330"], None),
 "orca":      ("orca.png", (58, 58, 454, 454), ["#000000", "#000000", "#B4B2B4", "#EDEDED"], "#000000"),
 "t3code":    ("t3codebeta.png", None, ["#000000", "#F8F8F9", "#B8B8B8", "#5E5E5E"], None),
}
def nearest(c, pal): return min(range(len(pal)), key=lambda i: sum((a-b)**2 for a, b in zip(c, pal[i])))
def pixelize(name):
    f, box, palh, bg = SPEC[name]; pal = [hx(h) for h in palh]
    im = Image.open(R + f).convert("RGBA")
    if box is None: box = im.getchannel("A").point(lambda a: 255 if a > 128 else 0).getbbox()
    im = im.crop(box); S = 16
    if bg:
        b = Image.new("RGBA", im.size, hx(bg) + (255,)); b.alpha_composite(im); im = b
    im = im.resize((G*S, G*S), Image.LANCZOS)
    px = im.load(); grid = []
    for gy in range(G):
        row = []
        for gx in range(G):
            votes = Counter()
            for y in range(gy*S, gy*S+S):
                for x in range(gx*S, gx*S+S):
                    r, g, b, a = px[x, y]
                    votes[-1 if a < 128 else nearest((r, g, b), pal)] += 1
            pick = votes.most_common(1)[0][0]
            ink = [(votes[i], i) for i in INK.get(name, []) if votes[i] >= INK_TS.get(name, INK_T)*S*S]
            if ink: pick = max(ink)[1]
            row.append(pick)
        grid.append(row)
    if name == "cue": cue_bubble(grid)
    if name == "instinct": instinct_head(grid)
    if name == "orca":  # logo bg is a soft top-to-bottom gradient: 2 hard bands, rest pure black
        for y in range(G):
            for x in range(G):
                if grid[y][x] in (0, 1) or min(x, y, G-1-x, G-1-y) < 2: grid[y][x] = 0
    return grid, pal, bg
# Cue! bubble re-lettered by hand: 5-row pixel lettering (the 4px-tall text cannot survive a vote)
CUE = ["CCC..........",
       "C...u.u..ee..!",
       "C...u.u.eeee.!",
       "C...u.u.e.....",
       "CCC..uu..ee..!"]
def cue_bubble(g):
    G_ = len(g); top = min(y for y in range(G_) for x in range(G_) if g[y][x] == 1)
    for y in range(top):
        for x in range(G_):
            if g[y][x] != -1: g[y][x] = 0
    x0, x1, y0, y1 = 5, 22, 2, 10
    for y in range(y0, y1+1):
        for x in range(x0, x1+1):
            corner = (y in (y0, y1) and x in (x0, x0+1, x1-1, x1)) or (y in (y0+1, y1-1) and x in (x0, x1))
            if corner: continue
            edge = y in (y0, y1) or x in (x0, x1) or (y in (y0+1, y1-1) and x in (x0+1, x1-1))
            g[y][x] = 4 if edge else 2
    for dy, row in enumerate(CUE):
        for dx, ch in enumerate(row):
            if ch != ".": g[y0+2+dy][x0+2+dx] = 3
def instinct_head(g):
    G_ = len(g); ys = [y for y in range(G_) if any(g[y][x] == 1 for x in range(G_))]
    top = ys[0]; xs = [x for y in range(top, top+6) for x in range(G_) if g[y][x] == 1]
    cx = (min(xs) + max(xs)) // 2
    for y in range(top, top+7):
        for x in range(cx-4, cx+5): g[y][x] = 0
    RING = [".####.", "#....#", "#....#", "#....#", ".####."]  # Instinct head: open ring, as in the logo
    for dy, r in enumerate(RING):
        for dx, ch in enumerate(r):
            if ch == "#": g[top+dy][cx-3+dx] = 1
    y = top+5
    while y < G_ and g[y][cx] != 1 and g[y][cx-1] != 1 and g[y][cx+1] != 1: g[y][cx] = 1; y += 1  # neck down to torso
def draw(grid, pal, bg):
    im = Image.new("RGBA", (112, 112), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    for y, row in enumerate(grid):
        for x, c in enumerate(row):
            if c >= 0: d.rectangle([x*K, y*K, x*K+K-1, y*K+K-1], fill=pal[c] + (255,))
    if bg:  # stepped squircle mask: corners cut on cell grid, no AA
        m = Image.new("L", (G, G), 0); ImageDraw.Draw(m).rounded_rectangle([0, 0, G-1, G-1], max(2, G*22//100), fill=255)
        m = m.resize((112, 112), Image.NEAREST); im.putalpha(Image.composite(im.getchannel("A"), m, m))
    return im
if __name__ == "__main__":
    for n in SPEC:
        g, p, b = pixelize(n); im = draw(g, p, b); im.save(f"{OUT}icon-{n}-g{G}.png")
        cols = {c for r in g for c in r if c >= 0}; print(n, "colors", len(cols))

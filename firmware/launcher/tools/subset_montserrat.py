#!/usr/bin/env python3
"""Lossless glyph subset of LVGL's built-in Montserrat 14/18/22 (lv_font_conv output, LVGL 9.5).

Keeps printable ASCII, U+00B0, U+2022 and the LV_SYMBOL_* glyphs the launcher draws at each size.
Glyph bitmaps, descriptors, kerning classes, the class-pair matrix and all font metrics are copied
verbatim; only glyph IDs, bitmap offsets and the cmaps are rebuilt. The output exports the original
font names from ai_buddy_apps/fonts. The launcher-specific Kconfig choice disables the stock objects.

Usage: subset_montserrat.py LVGL_SRC_FONT_DIR OUT_DIR   (generates, then verifies every glyph)
       subset_montserrat.py --verify LVGL_SRC_FONT_DIR OUT_DIR
Montserrat has no accented letters, so Spanish prose (accents, n tilde, inverted marks) is drawn with
the Hanken Grotesk subsets in components/ai_buddy_apps/fonts/; nothing outside the sets below is lost.
"""
import hashlib
import re
import sys
from pathlib import Path

# Pinned upstream inputs (managed_components/lvgl__lvgl/src/font, lvgl 9.5 per dependencies.lock)
SOURCES = {
    14: 'a050906a9d05b51d4678b8beecf41bdb353d161729c34fe9c930856a3036d353',
    18: 'cc3b22b9d8c7689d4250e319136d26f4808ed59da1ca753f06305d3f2ff22248',
    22: '43c3c6d4b39cb1884dbacec21c4cfee820466e39523acf082f9128e06e0899f0',
}
COMMON = list(range(0x20, 0x7F)) + [0xB0, 0x2022]          # ASCII, degree, bullet (password mask)
OK, CLOSE, LEFT, RIGHT, KEYBOARD, BACKSPACE, NEW_LINE = 0xF00C, 0xF00D, 0xF053, 0xF054, 0xF11C, 0xF55A, 0xF8A2
KEYBOARD_MAP = [OK, CLOSE, LEFT, RIGHT, KEYBOARD, BACKSPACE, NEW_LINE]   # lv_keyboard.c default maps
SYMBOLS = {
    # Settings confirmation label in both languages
    14: [OK],
    # Ajustes keyboard (lv_keyboard at 18)
    18: KEYBOARD_MAP,
    # Ajustes menu/rows/back/Wi-Fi/password, ring approval, music, escuchar
    22: [OK, LEFT, KEYBOARD, 0xF001, 0xF00B, 0xF021, 0xF028, 0xF03E, 0xF043, 0xF048, 0xF04B, 0xF04C,
                        0xF04D, 0xF051, 0xF06E, 0xF1EB],
}

DSC_RE = re.compile(r'\{\.bitmap_index = (\d+), \.adv_w = (\d+), \.box_w = (\d+), \.box_h = (\d+), '
                    r'\.ofs_x = (-?\d+), \.ofs_y = (-?\d+)\}')


def block(text, start):
    i = text.index(start)
    j = text.index('{', i) + 1
    k = text.index('\n};', j)
    return i, j, k


def strip_comments(s):
    return re.sub(r'/\*.*?\*/', '', s, flags=re.S)


def ints(s):
    return [int(x, 0) for x in re.findall(r'-?0x[0-9a-fA-F]+|-?\d+', strip_comments(s))]


def parse(text):
    f = {}
    _, j, k = block(text, 'glyph_bitmap[] = {')
    f['bitmap'] = bytes(ints(text[j:k]))
    _, j, k = block(text, 'glyph_dsc[] = {')
    f['dsc'] = [tuple(int(v) for v in m.groups()) for m in DSC_RE.finditer(text[j:k])]
    f['bpp'] = int(re.search(r'\.bpp = (\d+)', text)[1])
    assert f['bpp'] == 4 and '.bitmap_format = 0' in text and '.cmap_num = 2' in text, 'unknown layout'
    cm = re.findall(r'\.range_start = (\d+), \.range_length = (\d+), \.glyph_id_start = (\d+),\s*'
                    r'\.unicode_list = (\w+), \.glyph_id_ofs_list = NULL, \.list_length = (\d+), '
                    r'\.type = LV_FONT_FMT_TXT_CMAP_(\w+)', text)
    assert [c[5] for c in cm] == ['FORMAT0_TINY', 'SPARSE_TINY'], 'unknown cmap layout'
    cmap = {}
    s0, n0, g0 = int(cm[0][0]), int(cm[0][1]), int(cm[0][2])
    for i in range(n0):
        cmap[s0 + i] = g0 + i
    s1, g1 = int(cm[1][0]), int(cm[1][2])
    _, j, k = block(text, cm[1][3] + '[] = {')
    lst = ints(text[j:k])
    assert len(lst) == int(cm[1][4]) and lst == sorted(set(lst))
    assert all(0 <= offset < int(cm[1][1]) for offset in lst)
    for i, ofs in enumerate(lst):
        cmap[s1 + ofs] = g1 + i
    f['cmap'] = cmap
    for side in ('left', 'right'):
        _, j, k = block(text, f'kern_{side}_class_mapping[] = {{')
        f[side] = ints(text[j:k])
        assert len(f[side]) == len(f['dsc'])
    _, j, k = block(text, 'kern_class_values[] = {')
    f['pairs'] = ints(text[j:k])
    f['cnt'] = (int(re.search(r'\.left_class_cnt\s*= (\d+)', text)[1]),
                int(re.search(r'\.right_class_cnt\s*= (\d+)', text)[1]))
    f['tail'] = text[text.index('/*Collect the kern class'):].split('#endif /*#if LV_FONT_MONTSERRAT_')[0].rstrip() + '\n'
    return f


def glyph_bytes(f, gid):
    idx, _, w, h, _, _ = f['dsc'][gid]
    return f['bitmap'][idx: idx + (w * h * f['bpp'] + 7) // 8]


def alpha_mask(font, gid):
    """LVGL plain 4-bpp pixels are continuous high/low nibbles, including across rows."""
    _, _, width, height, _, _ = font['dsc'][gid]
    data = glyph_bytes(font, gid)
    assert len(data) == (width * height + 1) // 2
    return bytes(value * 17 for byte in data for value in (byte >> 4, byte & 15))[:width * height]


def fmt_list(vals, per=8):
    rows = [', '.join(vals[i:i + per]) for i in range(0, len(vals), per)]
    return ',\n'.join('    ' + r for r in rows)


def generate(text, size):
    f = parse(text)
    keep = sorted(set(COMMON) | set(SYMBOLS[size]))
    missing = [hex(c) for c in keep if c not in f['cmap']]
    assert not missing, f'size {size}: code points absent from the source: {missing}'
    ascii_ = [c for c in keep if c < 0x7F]
    assert ascii_ == list(range(0x20, 0x7F))
    sparse = [c for c in keep if c >= 0x7F]
    bmp, dsc, left, right = [], ['    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */'], [f['left'][0]], [f['right'][0]]
    pos = 0
    for c in keep:
        gid = f['cmap'][c]
        data = glyph_bytes(f, gid)
        _, adv, w, h, ox, oy = f['dsc'][gid]
        ch = chr(c) if 0x20 < c < 0x7F else ''
        ch = {'\\': '\\\\', '"': '\\"'}.get(ch, ch)
        bmp.append(f'    /* U+{c:04X} "{ch}" */')
        if data:
            bmp.append(fmt_list([hex(b) for b in data]) + ',')
        bmp.append('')
        dsc.append(f'    {{.bitmap_index = {pos}, .adv_w = {adv}, .box_w = {w}, .box_h = {h}, .ofs_x = {ox}, .ofs_y = {oy}}}')
        pos += len(data)
        left.append(f['left'][gid])
        right.append(f['right'][gid])
    while bmp and bmp[-1] == '':
        bmp.pop()
    bmp[-1] = bmp[-1].rstrip(',')
    head = text[:text.index('#ifdef LV_LVGL_H_INCLUDE_SIMPLE')] + '#include "lvgl.h"\n\n'
    head = head.replace(' * Opts:', f' * Subset (ai-buddy launcher 0.5.5, tools/subset_montserrat.py): {len(keep)} glyphs of the upstream file\n * Opts:', 1)
    out = [head,
           '/*Store the image of the glyphs*/\nstatic LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {\n',
           '\n'.join(bmp), '\n};\n\n/*---------------------\n *  GLYPH DESCRIPTION\n *--------------------*/\n\n',
           'static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n', ',\n'.join(dsc), '\n};\n\n',
           '/*---------------------\n *  CHARACTER MAPPING\n *--------------------*/\n\n',
           'static const uint16_t unicode_list_1[] = {\n', fmt_list([hex(c - sparse[0]) for c in sparse]), '\n};\n\n',
           '/*Collect the unicode lists and glyph_id offsets*/\nstatic const lv_font_fmt_txt_cmap_t cmaps[] = {\n    {\n',
           f'        .range_start = 32, .range_length = {len(ascii_)}, .glyph_id_start = 1,\n',
           '        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY\n    },\n    {\n',
           f'        .range_start = {sparse[0]}, .range_length = {sparse[-1] - sparse[0] + 1}, .glyph_id_start = {len(ascii_) + 1},\n',
           f'        .unicode_list = unicode_list_1, .glyph_id_ofs_list = NULL, .list_length = {len(sparse)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY\n    }}\n}};\n\n',
           '/*-----------------\n *    KERNING\n *----------------*/\n\n',
           '/*Map glyph_ids to kern left classes*/\nstatic const uint8_t kern_left_class_mapping[] = {\n', fmt_list([str(v) for v in left]), '\n};\n\n',
           '/*Map glyph_ids to kern right classes*/\nstatic const uint8_t kern_right_class_mapping[] = {\n', fmt_list([str(v) for v in right]), '\n};\n\n',
           '/*Kern values between classes*/\nstatic const int8_t kern_class_values[] = {\n', fmt_list([str(v) for v in f['pairs']]), '\n};\n\n',
           f['tail']]
    return ''.join(out), keep


def verify(old_text, new_text, keep):
    o, n = parse(old_text), parse(new_text)
    assert set(n['cmap']) == set(keep), 'new cmap domain differs from the manifest'
    assert n['pairs'] == o['pairs'] and n['cnt'] == o['cnt'] and n['tail'] == o['tail']
    for c in keep:
        go, gn = o['cmap'][c], n['cmap'][c]
        assert o['dsc'][go][1:] == n['dsc'][gn][1:], f'metrics differ at U+{c:04X}'
        assert glyph_bytes(o, go) == glyph_bytes(n, gn), f'bitmap differs at U+{c:04X}'
        assert alpha_mask(o, go) == alpha_mask(n, gn), f'alpha mask differs at U+{c:04X}'
        assert (o['left'][go], o['right'][go]) == (n['left'][gn], n['right'][gn]), f'kern class differs at U+{c:04X}'
    # every retained ordered pair (and next = 0) resolves to the same class-pair value
    rc = o['cnt'][1]
    def kern(f, a, b):
        la, rb = f['left'][f['cmap'][a]], (f['right'][f['cmap'][b]] if b else 0)
        return f['pairs'][(la - 1) * rc + (rb - 1)] if la and rb else 0
    pairs = 0
    for a in keep:
        for b in keep + [0]:
            assert kern(o, a, b) == kern(n, a, b), f'kerning differs at U+{a:04X},U+{b:04X}'
            pairs += 1
    return len(n['bitmap']), len(o['bitmap']), pairs


def main():
    args = sys.argv[1:]
    only_verify = args[:1] == ['--verify']
    if only_verify:
        args = args[1:]
    src, out = Path(args[0]), Path(args[1])
    out.mkdir(parents=True, exist_ok=True)
    for size in (14, 18, 22):
        name = f'lv_font_montserrat_{size}.c'
        raw = (src / name).read_bytes()
        assert hashlib.sha256(raw).hexdigest() == SOURCES[size], f'{name}: unpinned LVGL source'
        old = raw.decode()
        new, keep = generate(old, size)
        dst = out / f'ab_montserrat_{size}.c'
        if only_verify:
            assert dst.read_text() == new, f'{dst} is stale; regenerate'
        else:
            dst.write_text(new)
            assert generate(old, size)[0] == new        # deterministic
        nb, ob, pairs = verify(old, dst.read_text(), keep)
        print(f'{name}: {len(keep)} glyphs (was {len(parse(old)["cmap"])}), bitmap {ob} -> {nb} B, '
              f'alpha masks and {pairs} kerning pairs checked, OK')


if __name__ == '__main__':
    main()

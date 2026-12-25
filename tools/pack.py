"""Pack only selected source images, localized labels and ASCII glyph atlas."""
import json
from pathlib import Path
import struct
import sys
import zlib
from PIL import Image, ImageFont, ImageDraw
from art import fretboard, masthead
from catalog import unique, compile_catalog, SPRITE_KEYS

root, out = map(Path, sys.argv[1:])
fonts = Path('resources/fonts')
raw = Path('resources/i18n/en.json').read_bytes()
compile_catalog(raw)
strings = json.loads(raw, object_pairs_hook=unique)
art = {}


def face(name, size, weight):
    font = ImageFont.truetype(fonts / (name + '.ttf'), size)
    font.set_variation_by_axes([weight] if name == 'Oswald' else [weight, 100])
    return font


def source(name):
    paths = list(root.glob("0[1-8]*/" + name + ".png"))
    if len(paths) != 1:
        raise ValueError(f"Expected one {name}.png in {root}, found {len(paths)}")
    with Image.open(paths[0]) as image:
        return image.convert("RGBA")


def fit(img, size):
    return img.resize(size, Image.Resampling.LANCZOS)


def sprite(name, file, size):
    image = source(file)
    art[name] = fit(
        image.crop(image.getchannel('A').point(lambda a: 255 if a > 40 else 0).getbbox()),
        size,
    )


def lettering(value, name, size, weight):
    font = face(name, size, weight)
    box = font.getbbox(value)
    img = Image.new('RGBA', (box[2] - box[0] + 4, box[3] - box[1] + 4))
    ImageDraw.Draw(img).text((2 - box[0], 2 - box[1]), value, font=font, fill='white')
    return img


def build_atlas(name, size, weight):
    font = face(name, size, weight)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent + 4
    atlas_w = 512
    pad = 2
    x, y, row_h = pad, pad, 0
    glyphs = []
    drawn = []
    for code in range(32, 127):
        ch = chr(code)
        adv = max(1, int(round(font.getlength(ch))))
        box = font.getbbox(ch)
        if box is None or box[2] <= box[0] or box[3] <= box[1]:
            glyphs.append((0, 0, 0, 0, 0, 0, adv))
            continue
        gw = box[2] - box[0]
        gh = box[3] - box[1]
        if x + gw + pad > atlas_w:
            x = pad
            y += row_h + pad
            row_h = 0
        drawn.append((ch, x, y, box[0], box[1]))
        glyphs.append((x, y, gw, gh, box[0], box[1], adv))
        x += gw + pad
        if gh > row_h:
            row_h = gh
    atlas_h = y + row_h + pad
    img = Image.new('RGBA', (atlas_w, atlas_h))
    d = ImageDraw.Draw(img)
    for ch, gx, gy, bx0, by0 in drawn:
        d.text((gx - bx0, gy - by0), ch, font=font, fill='white')
    return img, glyphs, line_height, ascent


menu = 'launch status settings songs updates awards backup about'.split()
for key in SPRITE_KEYS:
    value = strings[key]
    if key in menu:
        img = lettering(value.upper(), 'Oswald', 38, 650)
    elif key in ('verified', 'checkFailed', 'pending', 'confirmTitle', 'noLaunch',
                 'reconnect', 'waiting', 'details', 'metrics'):
        img = lettering(value.upper(), 'Oswald', 36, 650)
    elif key in ('version', 'subtitle', 'detected', 'launcher', 'system'):
        img = lettering(value, 'Oswald', 26, 600)
    else:
        img = lettering(value, 'NotoSans', 21, 650)
    art['label_' + key] = img

art['bg'] = source('bg_main_1280x720')
sprite('panel', 'paper_panel_base', (528, 540))
sprite('strip', 'btn_normal', (450, 75))
sprite('selected', 'btn_selected', (512, 78))
sprite('tape', 'tape_corner_45', (108, 108))
sprite('rule', 'separator_torn_red', (442, 9))
sprite('pick', 'icon_selector_pick', (44, 46))
sprite('frets', 'emblem_rock_frets', (183, 58))
for name in ('a', 'b', 'plus', 'x', 'y'):
    sprite('button_' + name, 'icon_btn_' + name, (34, 34))
for name in ('ready_green', 'error_red', 'update_yellow'):
    sprite(name, 'status_' + name, (30, 30))
paper = art['panel'].crop((55, 62, 445, 465))
art['hero'] = fretboard(paper)
art['logo'] = masthead((strings['brand'], face('Oswald', 96, 700)), paper)
atlas_img, glyphs, line_height, ascent = build_atlas('NotoSans', 21, 650)
art['font_noto'] = atlas_img

with (out / 'art.bin').open('wb') as f:
    for img in art.values():
        data = zlib.compress(img.convert('RGBA').tobytes(), 5)
        f.write(struct.pack('<HHI', *img.size, len(data)))
        f.write(data)

glyph_rows = ',\n'.join(
    f'{{{gx},{gy},{gw},{gh},{xo},{yo},{adv}}}' for gx, gy, gw, gh, xo, yo, adv in glyphs
)
(out / 'art.hpp').write_text(
    '#pragma once\n#include <cstdint>\n'
    'enum class Art {\n' + ',\n'.join(art) + ',count};\n'
    'namespace ui {\n'
    'struct Glyph { uint16_t x, y, w, h; int16_t xoff, yoff, advance; };\n'
    f'inline constexpr int kFontLineHeight = {line_height};\n'
    f'inline constexpr int kFontAscent = {ascent};\n'
    'inline constexpr Glyph kFontGlyphs[95] = {\n' + glyph_rows + '\n};\n'
    '}\n',
    encoding='utf-8',
)
print('RGBA bytes', sum(im.width * im.height * 4 for im in art.values()))

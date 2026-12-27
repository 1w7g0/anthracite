"""Packs the unit list's pictures and fonts into build/anthracite_ui.dat.

Run once: python tools/uipack.py   (install.ps1 copies the result into the game folder)
It is made from the game's own files, so it is never put in git.

File: "CMUI0001", u32 width, height, pictures, fonts; per picture name[12], u16 x, y, width, height;
per font name[8], u16 cell width, cell height, u8[224] letter widths; then width x height pixels, RGBA.
"""
import os
import struct

import numpy as np
from PIL import Image, ImageDraw

import uiimages as ui
import uiskin

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

FONTS = {'title': 'font jv 9 bold aa', 'text': 'font jv 7 aa', 'msg': 'font modern 12 aa'}
ATLAS_WIDTH = 1024


def shape(draw):
    """A white 12 x 12 picture, drawn 16 times as large and shrunk, so that the edge is smooth."""
    large = Image.new('L', (12 * 16, 12 * 16))
    draw(ImageDraw.Draw(large))
    return ui.white(np.array(large.resize((12, 12), Image.BOX)))


def draw_dot(canvas):
    canvas.ellipse((56, 56, 136, 136), fill=255)


def draw_cross(line_width):
    def draw(canvas):
        centre, reach = 96, 48
        offset = line_width * 8 / 2 ** .5
        for side in (1, -1):
            canvas.polygon([
                (centre - reach - offset, centre - side * reach + side * offset),
                (centre - reach + offset, centre - side * reach - side * offset),
                (centre + reach + offset, centre + side * reach - side * offset),
                (centre + reach - offset, centre + side * reach + side * offset),
            ], fill=255)
    return draw


def popup_box():
    """The game's drop-down box: corners of 9 pixels, sides that can be stretched."""
    box = Image.new('RGBA', (32, 32), (17, 17, 17, 255))
    across, down = (9, 0, 23, 9), (0, 9, 9, 23)
    for name, place, crop in (('top', (9, 0), across), ('bottom', (9, 23), across),
                              ('left', (0, 9), down), ('right', (23, 9), down),
                              ('ul', (0, 0), None), ('ur', (23, 0), None),
                              ('ll', (0, 23), None), ('lr', (23, 23), None)):
        picture = ui.bmp('popup ' + name)
        box.paste(picture.crop(crop) if crop else picture, place)
    return box


def popup_highlight():
    highlight = Image.new('RGBA', (54, 22))
    for part, x in ((' left', 0), ('', 11), (' right', 43)):
        highlight.paste(ui.bmp('popup highlight' + part), (x, 0))
    return highlight


def collect_pictures():
    """{name in the file: picture}. The order is that of the file."""
    pictures = uiskin.pictures()
    pictures['form'] = ui.bmp('icon, formation')
    pictures['form-dim'] = ui.bmp('icon, formation dim')
    for name, picture in (('arr', ''), ('arr-h', ' rollover'), ('arr-d', ' down')):
        left_arrow = ui.bmp('roster left arrow' + picture)
        pictures[name + '-up'] = left_arrow.transpose(Image.ROTATE_270)
        pictures[name + '-dn'] = left_arrow.transpose(Image.ROTATE_90)
    pictures['box'] = popup_box()
    pictures['box-hi'] = popup_highlight()
    pictures['down'] = ui.bmp('popup arrow white')
    pictures['big'] = ui.bmp('large orange button')
    pictures['big-h'] = ui.bmp('large orange button rollover')
    pictures['big-d'] = ui.bmp('large orange button down')
    pictures['dot'] = shape(draw_dot)
    pictures['cross'] = shape(draw_cross(1.7))
    pictures['cross-b'] = shape(draw_cross(3.4))
    pictures['white'] = Image.new('RGBA', (4, 4), (255,) * 4)
    return pictures


def place_pictures(pictures):
    """Where each picture goes, and the height that takes: in rows, tallest first, with a gap against bleeding."""
    places = {}
    x = y = row_height = 0
    for name, picture in sorted(pictures.items(), key=lambda item: -item[1].height):
        if x + picture.width + 2 > ATLAS_WIDTH:
            x = 0
            y += row_height
            row_height = 0
        places[name] = (x, y)
        x += picture.width + 2
        row_height = max(row_height, picture.height + 2)

    height = 256
    while height < y + row_height:
        height *= 2
    return places, height


def main():
    pictures = collect_pictures()
    fonts = {}
    for name, game_name in FONTS.items():
        pictures['font-' + name], fonts[name] = ui.font(game_name)

    places, height = place_pictures(pictures)
    atlas = Image.new('RGBA', (ATLAS_WIDTH, height))
    for name, picture in pictures.items():
        atlas.paste(picture, places[name])

    path = ROOT + '/build/anthracite_ui.dat'
    with open(path, 'wb') as file:
        file.write(b'CMUI0001' + struct.pack('<4I', ATLAS_WIDTH, height, len(pictures), len(fonts)))
        for name, picture in pictures.items():
            file.write(struct.pack('<12s4H', name.encode(), *places[name], *picture.size))
        for name, measures in fonts.items():
            file.write(struct.pack('<8s2H224B', name.encode(), measures['cw'], measures['ch'], *measures['w']))
        file.write(atlas.tobytes())
    atlas.save(ROOT + '/build/anthracite_ui.png')
    print(len(pictures), 'pictures', ATLAS_WIDTH, height, os.path.getsize(path))


if __name__ == '__main__':
    main()

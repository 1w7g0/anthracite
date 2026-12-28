"""Makes build/anthracite_app6.dat: APP-6E map symbols for the game's icon types and for single kinds of unit.

Run once: python tools/app6.py   (install.ps1 copies the result into the game folder)
Run it again after changing the game's icon files. Needs milsymbol, see tools/app6_draw.js.
Which symbol stands for what: tools/app6_icons.txt and tools/app6_units.txt. Sheets to look at: build/app6/.
From the game's own pictures only one colour each is taken.

File: "CMA60003", u32 symbols, pictures, rules, marks
per picture   name[40], u16 symbol as friend, as enemy, u8 red, green, blue, 0
per rule      u8 'v' vehicle, 't' team or 'h' headquarters, u8 also for enemies, u16 symbol as friend, as enemy, 0,
              u32[2] icon types it is for (bits, 0 = all), text[120] lower case, "a;b;c"
per picture   u8 icon type
per symbol    u8 1 = the frame leaves room for size mark and staff
then the symbols and the marks (7 sizes of unit, each without and with staff), each at 128, 64, 32 .. 1 pixels square,
bottom row first, 2 bytes a pixel: how solid, how black.
The first three are for 64, 32 and 16 pixels on the screen: twice as fine as they are shown, and smoothed by one pixel
of the screen, so that they are clean at every size in between and wherever they stand.
"""
import json
import os
import re
import struct
import subprocess
from collections import Counter
from typing import NamedTuple

import numpy as np
from PIL import Image, ImageDraw

import brz
import uiimages as ui

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = ROOT + '/build/app6'
SIZES = (64, 32, 16)  # drawn one by one, so that lines stay whole pixels wide; smaller ones are averaged


# ---- drawing: distances to lines and outlines, turned into smooth edges. Everything is in pixels of the size drawn

class Pad:
    """A square to draw on, two points to a pixel. ink: how black each point is, 0 to 1."""

    def __init__(self, size):
        self.points = 2 * size
        middles = (np.arange(self.points) + .5) / 2
        self.x, self.y = np.meshgrid(middles, middles)
        self.ink = np.zeros((self.points, self.points))

    def distance(self, path):
        """From each point to a line through these."""
        nearest = np.full((self.points, self.points), 1e9)
        for (ax, ay), (bx, by) in zip(path, path[1:]):
            dx, dy = bx - ax, by - ay
            along = ((self.x - ax) * dx + (self.y - ay) * dy) / max(1e-9, dx * dx + dy * dy)
            along = np.clip(along, 0, 1)
            nearest = np.minimum(nearest, np.hypot(self.x - ax - along * dx, self.y - ay - along * dy))
        return nearest

    def inside(self, outline):
        """Distance to an outline: positive inside, negative outside."""
        if outline[0] != outline[-1]:
            outline = [*outline, outline[0]]
        is_inside = np.zeros((self.points, self.points), bool)
        for (ax, ay), (bx, by) in zip(outline, outline[1:]):
            if ay != by:
                crosses_row = (ay > self.y) != (by > self.y)
                is_inside ^= crosses_row & (self.x < (bx - ax) * (self.y - ay) / (by - ay) + ax)
        return np.where(is_inside, 1, -1) * self.distance(outline)

    def line(self, path, width):
        self.ink = np.maximum(self.ink, np.clip(width / 2 - self.distance(path) + .5, 0, 1))

    def fill(self, outline):
        self.ink = np.maximum(self.ink, np.clip(self.inside(outline) + .5, 0, 1))


def arc(cx, cy, rx, ry, start=0, end=360, steps=48):
    """Points on an ellipse, angles in degrees, clockwise from the right."""
    angles = [np.radians(start + (end - start) * i / steps) for i in range(steps + 1)]
    return [(cx + rx * np.cos(angle), cy + ry * np.sin(angle)) for angle in angles]


def bezier(start, *controls):
    """Points on a chain of cubic curves; three control points each, the last of them on the curve."""
    points = [start]
    for i in range(0, len(controls), 3):
        p0 = points[-1]
        p1, p2, p3 = controls[i:i + 3]
        for t in np.linspace(0, 1, 17)[1:]:
            points.append(tuple(
                (1 - t) ** 3 * p0[k] + 3 * (1 - t) ** 2 * t * p1[k] + 3 * (1 - t) * t * t * p2[k] + t ** 3 * p3[k]
                for k in (0, 1)))
    return points


# strokes of each letter in a square of 1, y downwards
LETTERS = {
    'H': [[(0, 0), (0, 1)], [(1, 0), (1, 1)], [(0, .5), (1, .5)]],
    'L': [[(0, 0), (0, 1), (1, 1)]],
    'I': [[(.5, 0), (.5, 1)]],
    'V': [[(0, 0), (.5, 1), (1, 0)]],
    'E': [[(1, 0), (0, 0), (0, 1), (1, 1)], [(0, .5), (.85, .5)]],
    'C': [[(1, .16), (.72, 0), (.28, 0), (0, .25), (0, .75), (.28, 1), (.72, 1), (1, .84)]],
    'D': [[(0, 0), (0, 1), (.6, 1), (1, .7), (1, .3), (.6, 0), (0, 0)]],
    'Q': [[(.3, 0), (.7, 0), (1, .28), (1, .72), (.7, 1), (.3, 1), (0, .72), (0, .28), (.3, 0)],
          [(.6, .62), (1.05, 1.1)]],
    '?': [[(0, .24), (.2, .03), (.5, -.03), (.8, .03), (1, .25), (.93, .42), (.5, .62), (.5, .74)],
          [(.5, 1), (.5, 1.001)]],
}


class Frame(NamedTuple):
    outline: list
    room: tuple  # left, top, right, bottom: where lines that touch the frame end
    top: float  # upper edge inside
    scale: float
    width: float  # of the outline


# the unknown frame in milsymbol's units, middle at 100, 100
UNKNOWN_FRAME = ((63, 63), (63, 20), (137, 20), (137, 63), (180, 63), (180, 137), (137, 137), (137, 180), (63, 180),
                 (63, 137), (20, 137), (20, 63), (63, 63))


def make_frame(kind, size, staff):
    """kind: 'friend', 'hostile' or 'unknown'. With a staff below it, a friendly frame moves up."""
    scale = size / 32
    margin = {64: 2, 32: 1, 16: 0}[size]
    width = {64: 4, 32: 2, 16: 1.25}[size]
    if kind == 'friend':
        if staff:
            top, bottom = {64: (4, 46), 32: (2, 23), 16: (0, 11)}[size]
        else:
            top, bottom = {64: (10, 54), 32: (5, 27), 16: (3, 14)}[size]
        outline = [(margin, top), (size - margin, top), (size - margin, bottom), (margin, bottom)]
        room = (margin + width, top + width, size - margin - width, bottom - width)
        return Frame(outline, room, top + width, scale, width)

    middle = size / 2
    outer = middle - margin
    if kind == 'hostile':
        inner = outer - width * 2 ** .5
        outline = [(middle, middle - outer), (middle + outer, middle), (middle, middle + outer),
                   (middle - outer, middle)]
        room = (middle - .6 * inner, middle - .4 * inner, middle + .6 * inner, middle + .4 * inner)
    else:
        inner = outer - width
        unit = outer / 69.25
        outline = bezier(*[(middle + (x - 100) * unit, middle + (y - 100) * unit) for x, y in UNKNOWN_FRAME])
        room = (middle - .66 * inner, middle - .5 * inner, middle + .66 * inner, middle + .5 * inner)
    return Frame(outline, room, middle - inner, scale, width)


class Sign:
    """What stands inside a frame, put together from the parts named in the tables.

    line, fill and oval take coordinates from the middle of the frame, in units of a symbol 32 pixels high.
    """

    def __init__(self, kind, size, parts):
        self.size = size
        self.parts = parts
        self.frame = make_frame(kind, size, 'hq' in parts)
        self.pad = Pad(size)
        self.left, self.top, self.right, self.bottom = self.frame.room
        self.cx = (self.left + self.right) / 2
        self.cy = (self.top + self.bottom) / 2
        self.width = {64: 4.4, 32: 2.3, 16: 1.45}[size]  # of lines
        self.wide = kind == 'friend'  # the other frames have less room
        self.half_room = 13 if self.wide else 9.5
        self.low = (self.bottom - self.cy) / self.frame.scale  # the frame's edge below the middle

        for part in parts:
            if part.startswith('text:'):
                self.label(part[5:])
            elif part in self.PARTS:
                self.PARTS[part](self)
            else:
                raise SystemExit('unknown part ' + part)

    def place(self, points):
        scale = self.frame.scale
        return [(self.cx + x * scale, self.cy + y * scale) for x, y in points]

    def line(self, *points, thickness=1):
        self.pad.line(self.place(points), self.width * thickness)

    def fill(self, points):
        self.pad.fill(self.place(points))

    def line_on_pad(self, *points):
        self.pad.line(points, self.width)

    def circle(self, x, y, radius, thickness=1):
        self.line(*arc(x, y, radius, radius), thickness=thickness)

    def disc(self, x, y, radius):
        self.fill(arc(x, y, radius, radius))

    def oval(self, rx, ry, y=0):
        straight = rx - ry
        self.line(*[(px + straight, py + y) for px, py in arc(0, 0, ry, ry, -90, 90)],
                  *[(px - straight, py + y) for px, py in arc(0, 0, ry, ry, 90, 270)],
                  (straight, y - ry))

    def text(self, text, half_height=5, y=0, advance=None):
        count = len(text)
        advance = advance or min(self.half_room * 2 / count, half_height * 1.95)
        letter_width = advance - (3.3 if self.size > 16 else 3.4)
        for i, letter in enumerate(text):
            x0 = -advance * count / 2 + advance * i + (advance - letter_width) / 2
            for stroke in LETTERS[letter]:
                self.line(*((x0 + u * letter_width, y - half_height + v * 2 * half_height) for u, v in stroke),
                          thickness=.95 if count > 2 else 1.05)

    def label(self, text):
        above_wheels = 'wheels' in self.parts
        if text == '?':
            self.text(text, 5.6, 0, 11)
        elif self.wide:
            self.text(text, 4.6, -2.6 if above_wheels else 0)
        else:
            self.text(text, 3.4, -1.6 if above_wheels else 0, 5.6)

    # -- parts that touch the frame

    def cross(self):
        self.line_on_pad((self.left, self.top), (self.right, self.bottom))
        self.line_on_pad((self.left, self.bottom), (self.right, self.top))

    def slash(self):
        self.line_on_pad((self.left, self.bottom), (self.right, self.top))

    def wedge(self):
        self.line_on_pad((self.left, self.bottom), (self.cx, self.frame.top), (self.right, self.bottom))

    def bar(self):
        x = self.left + (3.2 * self.frame.scale if self.wide else 0)
        self.line_on_pad((x, 0), (x, self.size))

    def dome(self):
        height = (self.bottom - self.top) * (.62 if self.wide else .8)
        self.line_on_pad(*arc(self.cx, self.bottom, (self.right - self.left) / 2, height, 180, 360))

    # -- parts in the middle

    def armour(self):
        self.oval(*((9.5, 5.2) if self.wide else (8.2, 4.3)))

    def high_armour(self):
        self.oval(*((8.5, 3.8, -2.2) if self.wide else (7.2, 3.3, -1.8)))

    def small_letter(self, letter):
        half_height = 2.3 if self.wide else 1.9
        half_width = 2.4 if letter == 'H' else 1.7
        for stroke in LETTERS[letter]:
            self.line(*((-half_width + u * 2 * half_width, -half_height + v * 2 * half_height) for u, v in stroke),
                      thickness=.85)

    def dot(self):
        self.disc(0, 0, 2.6 if 'oval' in self.parts else 3.8)

    def middle_dot(self):
        self.disc(0, 1.6, 1.7)

    def triangle(self):
        height = 7 if self.wide else 6
        self.line((-height * 1.1, height * .72), (0, -height), (height * 1.1, height * .72),
                  (-height * 1.1, height * .72))

    def wheels(self):
        y, x, radius = (self.low - 2.6, 6.5, 1.9) if self.wide else (self.low + 1.2, 3.8, 1.7)
        self.disc(-x, y, radius)
        self.disc(x, y, radius)

    def track(self):
        half = 9 if self.wide else 7.5
        self.oval(half, 2.8, 2)
        self.line((-half, -4.4), (half, -4.4))

    def spokes(self):
        radius = 7.2 if self.wide else 7
        self.circle(0, 0, radius)
        count = {64: 4, 32: 3, 16: 2}[self.size]
        for i in range(count):
            x = radius * np.cos(np.pi * i / count)
            y = radius * np.sin(np.pi * i / count)
            self.line((-x, -y), (x, y), thickness=.7)

    def bridge(self):
        half = 9 if self.wide else 7.5
        height = 4.2
        self.line((-half, height), (-half, -height), (half, -height), (half, height))
        self.line((0, -height), (0, height))

    def arrow(self, end=7.4):
        self.line((0, -7), (0, end))
        self.line((-3.6, -7.4 + 4.6), (0, -7), (3.6, -7.4 + 4.6))

    def machine_gun(self):
        self.arrow(7.4 - 1)
        self.line((-4.4, 7.4 - 1), (4.4, 7.4 - 1))

    def light_machine_gun(self):
        self.machine_gun()
        self.line((-3.4, 1.4), (3.4, 1.4))

    def grenade_launcher(self):
        self.arrow()
        self.circle(0, 2.2, 3.6)

    def mortar(self):
        self.arrow(2.2)
        self.circle(0, 7.4 - 2.6, 2.6)

    def gun(self):
        if 'v' in self.parts:
            self.line((0, -2 if self.wide else -3), (0, self.low), thickness=1.35)
        else:
            self.line((-2.2, -7), (-2.2, 5))
            self.line((2.2, -7), (2.2, 5))
            self.line((-6, 6), (6, 6))

    def flame(self):
        self.line((-1.5, 7.4), (-1.5, -3.6), (-.9, -5.9), (1, -6.9), (3, -5.9), (3.6, -3.6), (3.6, -1.8))

    def sniper(self):
        half = 11.5 if self.wide else 8
        self.line((-half, -4), (-4.4, -4))
        self.line((4.4, -4), (half, -4))
        self.line((0, -4), (0, 6.6))

    def bullet(self):
        self.line((-3.4, 5), (-3.4, -2.6), (-2.2, -5.4), (0, -7), (2.2, -5.4), (3.4, -2.6), (3.4, 5))
        self.line((-6, 5.6), (6, 5.6))

    def rings(self):
        gap, radius = (8, 2.5) if self.wide else (6.6, 2.1)
        for x in (-gap, 0, gap):
            self.circle(x, 0, radius, thickness=.85)

    def dots(self):
        gap = 8 if self.wide else 6.6
        for x in (-gap, 0, gap):
            self.disc(x, 0, 2.9)

    def wall(self):
        half = self.half_room - 1
        height = 3
        self.line((-half, height), (-half * .6, height), (-half * .6, -height), (-half * .2, -height),
                  (-half * .2, height), (half * .2, height), (half * .2, -height), (half * .6, -height),
                  (half * .6, height), (half, height))

    def wire(self):
        gap, half = (8.2, 2.9) if self.wide else (6.2, 1.9)
        for x in (-gap, 0, gap):
            self.line((x - half, -half), (x + half, half), thickness=.85)
            self.line((x - half, half), (x + half, -half), thickness=.85)

    def fort(self):
        half = self.half_room - 1.5
        self.line((-half, 4.4), (-half * .55, 4.4), (-half * .55, -4.4), (half * .55, -4.4), (half * .55, 4.4),
                  (half, 4.4))

    def shelter(self):
        half = self.half_room - 1.5
        self.line((-half, 4.8), (-half * .6, 4.8), (0, -5.4), (half * .6, 4.8), (half, 4.8))

    def headquarters(self):
        self.text('HQ', *((5.2, 0, 11.5) if self.wide else (3.6, 0, 7.2)))

    # as they are called in the tables
    PARTS = {
        'x': cross,
        'slash': slash,
        'v': wedge,
        'bar': bar,
        'dome': dome,
        'oval': armour,
        'highoval': high_armour,
        'H': lambda self: self.small_letter('H'),
        'L': lambda self: self.small_letter('L'),
        'dot': dot,
        'middot': middle_dot,
        'tri': triangle,
        'wheels': wheels,
        'track': track,
        'spokes': spokes,
        'bridge': bridge,
        'arrow': arrow,
        'mg': machine_gun,
        'lmg': light_machine_gun,
        'gl': grenade_launcher,
        'mortar': mortar,
        'gun': gun,
        'flame': flame,
        'sniper': sniper,
        'bullet': bullet,
        'rings': rings,
        'dots': dots,
        'wall': wall,
        'wire': wire,
        'fort': fort,
        'shelter': shelter,
        'hq': headquarters,
    }


def draw(kind, size, parts):
    """A symbol of our own: how solid and how black each point is."""
    sign = Sign(kind, size, parts)
    pad, frame = sign.pad, sign.frame
    depth = pad.inside(frame.outline)
    solid = np.clip(depth + .5, 0, 1)
    ink = np.maximum(pad.ink * np.clip(depth - frame.width / 2 + .5, 0, 1), np.clip(frame.width - depth + .5, 0, 1))
    if 'hq' in parts:  # the staff
        x = frame.width / 2 + min(point[0] for point in frame.outline)
        y = max(point[1] for point in frame.outline) if sign.wide else sign.cy
        distance = pad.distance([(x, y - frame.width / 2), (x, size)])
        staff = np.clip(frame.width / 2 - distance + .5, 0, 1)
        solid = np.maximum(solid, staff)
        ink = np.maximum(ink, staff)
    return np.dstack([solid, np.where(solid > 0, ink, 1)])


def finish(pictures):
    """Adds the smaller sizes down to one pixel, each half the last, and turns all into bytes."""
    while pictures[-1].shape[0] > 1:
        last = pictures[-1]
        pictures.append((last[::2, ::2] + last[1::2, ::2] + last[::2, 1::2] + last[1::2, 1::2]) / 4)
    return [np.round(np.clip(picture, 0, 1) * 255).astype('u1') for picture in pictures]


# ---- symbols from the library

def smooth(channel):
    """From eight times to twice the size: each point is the average of the 8 x 8 around it, a pixel of the screen."""
    count = channel.shape[0] // 4 + 1
    blocks = np.pad(channel, 2, mode='edge').reshape(count, 4, count, 4).mean((1, 3))
    return (blocks[1:, 1:] + blocks[:-1, 1:] + blocks[1:, :-1] + blocks[:-1, :-1]) / 4


def read_drawing(path):
    """A picture by app6_draw.js: white = the side's colour, black = lines."""
    pixels = np.array(Image.open(path).convert('RGBA')).astype(float) / 255
    solid = smooth(pixels[..., 3])
    light = smooth(pixels[..., 0] * pixels[..., 3]) / np.maximum(solid, 1e-6)
    return np.dstack([solid, np.where(solid > 0, 1 - np.clip(light, 0, 1), 1)])


def mark(unit_size, staff):
    """Above the frame how big the unit is, below it a headquarters' staff.

    With a black edge, and filled with a lighter tone of the side's colour (src/app6.h), so that they show on any ground.
    """
    pictures = []
    for size in SIZES:
        pad = Pad(size)
        # the frame's place in the picture, as app6_draw.js has it
        line_width = {64: 6.5, 32: 9.5, 16: 13}[size]
        half = 75 + line_width / 2 + 50 / size
        scale = size / (2 * half)
        frame_top = (half - 50 - line_width / 2) * scale
        frame_bottom = size - frame_top
        middle = size / 2
        edge = {64: 1.6, 32: 1.1, 16: .8}[size]
        radius = (frame_top + line_width * scale) / 2  # down to the inner edge of the frame's outline

        def dot(x, y):
            return radius - np.hypot(pad.x - x, pad.y - y)

        def box(x0, y0, x1, y1):
            return np.minimum(np.minimum(pad.x - x0, x1 - pad.x), np.minimum(pad.y - y0, y1 - pad.y))

        # one to three dots, or one or two bars
        shapes = []
        dots = {1: 1, 2: 1, 3: 2, 4: 3}.get(unit_size, 0)
        for i in range(dots):
            shapes.append(dot(middle + (i - (dots - 1) / 2) * (2 * radius - edge * .4), radius))
        for x in {5: (0,), 6: (-.9, .9)}.get(unit_size, ()):
            shapes.append(box(middle + x * radius - radius * .75, 0, middle + x * radius + radius * .75,
                              frame_top + edge))
        if staff:
            x = (half - 75 - line_width / 2) * scale
            shapes.append(box(x, frame_bottom - edge, x + 4.2 * edge, size + 9))

        solid = np.zeros((2 * size, 2 * size))
        colour = np.zeros((2 * size, 2 * size))
        for depth in shapes:
            solid = np.maximum(solid, np.clip(depth + .5, 0, 1))
            colour = np.maximum(colour, np.clip(depth - edge + .5, 0, 1))
        if unit_size == 1:  # a stroke through the dot
            stroke = pad.distance([(middle - radius, 2 * radius), (middle + radius, 0)])
            colour = colour * (1 - np.clip(edge * .5 - stroke + .5, 0, 1))
        pictures.append(np.dstack([solid, 1 - colour]))
    return finish(pictures)


# ---- the tables, and the game's pictures: names and colours

class Spec(NamedTuple):
    """What to draw."""
    unknown: bool  # the unknown frame, on either side
    code: tuple | None  # symbol set, main icon, upper and lower modifier; None: drawn here
    how: float | tuple  # size of the inner sign, or the parts it is made of


class IconType(NamedTuple):
    code: str
    spec: Spec
    why: str


class Rule(NamedTuple):
    what: str  # 'v' vehicle, 't' team, 'h' headquarters
    for_enemies: bool
    only: str  # icon types it is for
    words: str
    code: str
    spec: Spec
    why: str


class Icon(NamedTuple):
    """One of the game's pictures."""
    name: str
    side: str
    type: str
    state: int  # 1 normal, 2 selected


ICON_NAME = re.compile(r'icon ((?:usa |soviet )?(blue|red) (.+) ([12]))$')


def parse_spec(code, how):
    code = code.split()
    unknown = code[0] == '?'
    if unknown:
        code = code[1:]
    how = how.split()
    if how[0] == 'own':
        return Spec(unknown, None, tuple(how[1:]))
    code += ['00'] * (4 - len(code))
    return Spec(unknown, tuple(code), float(how[0]))


def table_lines(name):
    with open(ROOT + '/tools/' + name, encoding='utf8') as file:
        for line in file:
            if line.strip() and line[0] != '#':
                yield [field.strip() for field in line.split('|')]


def read_types():
    return {name: IconType(code, parse_spec(code, how), why) for name, code, how, why in table_lines('app6_icons.txt')}


def read_rules():
    return [Rule(what[0], what.endswith('+'), only, words.lower(), code, parse_spec(code, how), why)
            for what, only, words, code, how, why in table_lines('app6_units.txt')]


def read_icons():
    icons = []
    for file_name in brz.index():
        match = ICON_NAME.match(file_name[:-4])
        if match and file_name.endswith('.bmp'):
            icons.append(Icon(match[1], match[2], match[3], int(match[4])))
    return sorted(icons)


def main_colour(name):
    """The most common colour that is not black; of several about as common, the brightest."""
    pixels = np.array(ui.bmp('icon ' + name)).reshape(-1, 4).astype(int)
    pixels = pixels[(pixels[:, 3] > 128) & (pixels[:, :3].max(1) > 70)][:, :3]
    groups = pixels // 24
    counts = Counter(map(tuple, groups))
    most = max(counts.values())
    common = [group for group in counts if counts[group] > most * .4]
    best = max(common, key=max)  # the one with the strongest single channel
    return tuple(int(value) for value in np.median(pixels[(groups == best).all(1)], 0))


class IconRow(NamedTuple):
    icon: Icon
    friend: int  # number of the symbol
    enemy: int
    colour: tuple


class RuleRow(NamedTuple):
    rule: Rule
    friend: int
    enemy: int


class Symbols:
    """Numbers the different symbols in the order they are asked for."""

    def __init__(self):
        self.wanted = {}  # (frame, code, how): number

    def number(self, spec, side):
        key = ('unknown' if spec.unknown else side, spec.code, spec.how)
        return self.wanted.setdefault(key, len(self.wanted))

    def both(self, spec):
        return self.number(spec, 'friend'), self.number(spec, 'hostile')

    def draw(self):
        """All of them, in all sizes. Those with a code are drawn by app6_draw.js."""
        requests = []
        for (kind, code, how), number in self.wanted.items():
            if code:
                identity = {'friend': 3, 'hostile': 6, 'unknown': 1}[kind]
                digits = f'130{identity}{code[0]}0000{"".join(code[1:])}'
                requests.append({'file': str(number), 'code': digits, 'scale': how})
        with open(OUT + '/want.json', 'w') as file:
            json.dump(requests, file)
        subprocess.run(['node', ROOT + '/tools/app6_draw.js', OUT + '/want.json', OUT + '/raw'], check=True)

        drawn = []
        for (kind, code, how), number in self.wanted.items():
            if code:
                drawn.append(finish([read_drawing(f'{OUT}/raw/{number}_{size}.png') for size in SIZES]))
            else:
                drawn.append(finish([draw(kind, size, how) for size in SIZES]))
        return drawn

    def have_room(self):
        """Per symbol 1 if its frame leaves room for size mark and staff. Symbol set 15 is equipment."""
        return [int(kind == 'friend' and bool(code) and code[0] != '15') for kind, code, _ in self.wanted]


def pack_rule(row, type_names):
    rule = row.rule
    types = 0
    if rule.only != '-':
        for name in rule.only.split():
            types |= 1 << type_names.index(name.replace('+', ' '))
    words = rule.words.encode('latin1')
    assert len(words) < 120, rule.words
    return struct.pack('<2B3H2I120s', ord(rule.what), rule.for_enemies, row.friend, row.enemy, 0,
                       types & 0xffffffff, types >> 32, words)


def main():
    types = read_types()
    rules = read_rules()
    icons = read_icons()
    type_names = list(types)
    missing = {icon.type for icon in icons} - set(types)
    assert not missing, missing
    assert len(type_names) <= 64  # a rule has one bit for each

    os.makedirs(OUT, exist_ok=True)
    symbols = Symbols()
    icon_rows = [IconRow(icon, *symbols.both(types[icon.type].spec), main_colour(icon.name)) for icon in icons]
    type_symbols = {name: symbols.both(types[name].spec) for name in types}
    rule_rows = [RuleRow(rule, *symbols.both(rule.spec)) for rule in rules]
    drawn = symbols.draw()
    marks = [mark(unit_size, staff) for unit_size in range(7) for staff in (False, True)]

    path = ROOT + '/build/anthracite_app6.dat'
    with open(path, 'wb') as file:
        file.write(b'CMA60003' + struct.pack('<4I', len(drawn), len(icon_rows), len(rule_rows), len(marks)))
        for row in icon_rows:
            file.write(struct.pack('<40s2H4B', row.icon.name.encode(), row.friend, row.enemy, *row.colour, 0))
        for row in rule_rows:
            file.write(pack_rule(row, type_names))
        file.write(bytes(type_names.index(row.icon.type) for row in icon_rows))
        file.write(bytes(symbols.have_room()))
        for pictures in drawn + marks:
            for picture in pictures:
                file.write(picture[::-1].tobytes())
    print(len(icon_rows), 'pictures,', len(rule_rows), 'rules,', len(drawn), 'symbols,', os.path.getsize(path), 'bytes')

    draw_type_sheet(types, type_symbols, icon_rows, drawn)
    draw_unit_sheet(rule_rows, icon_rows, drawn)
    draw_mark_sheet(drawn[type_symbols['infantry'][0]], marks)


# ---- sheets to look at

GRASS, DARK_GROUND = (92, 104, 66), (58, 66, 48)
FRIEND_COLOUR, ENEMY_COLOUR, UNKNOWN_COLOUR = (18, 163, 246), (249, 59, 17), (143, 142, 96)


def paint(picture, colour):
    """A symbol in the colour of a side, as RGBA."""
    pixels = picture / 255.
    return np.dstack([np.round(np.array(colour) * (1 - pixels[..., 1:2])), pixels[..., 0] * 255]).astype('u1')


def put(sheet, pixels, x, y, zoom=1):
    picture = Image.fromarray(pixels, 'RGBA')
    if zoom > 1:
        picture = picture.resize((picture.width * zoom, picture.height * zoom), Image.NEAREST)
    sheet.paste(picture, (x, y), picture)


def at_size(pictures, colour, size):
    """About as the graphics card draws it: from the prepared size that is about twice as fine."""
    i = 0
    while i + 1 < len(pictures) and pictures[i].shape[0] / size > 2 * 2 ** .5:
        i += 1
    picture = Image.fromarray(paint(pictures[i], colour), 'RGBA')
    if picture.width != size:
        picture = picture.resize((size, size), Image.BILINEAR)
    return np.array(picture)


def put_group(sheet, x, y, pictures, colour):
    """A symbol as big as the game shows it, near and far, then large."""
    for size in (32, 24, 16):
        put(sheet, at_size(pictures, colour, size), x, y + (32 - size) // 2)
        x += size + 6
    put(sheet, paint(pictures[1], colour), x, y)
    put(sheet, at_size(pictures, colour, 26), x + 70, y, 2)


def with_mark(symbol, mark_):
    """A mark on a symbol, all sizes."""
    result = []
    for below, above in zip(symbol, mark_):
        below, above = below / 255., above / 255.
        solid = np.maximum(below[..., 0], above[..., 0])
        ink = below[..., 1] * (1 - above[..., 0]) + above[..., 1] * above[..., 0]
        result.append(np.round(np.dstack([solid, ink]) * 255).astype('u1'))
    return result


class SheetLine(NamedTuple):
    title: str
    code: str
    why: str
    friend: int
    enemy: int
    unknown: bool


def draw_sheet(name, lines, icon_rows, drawn):
    """Per line the symbol on both sides, and next to it the game's own pictures of that type."""
    sheet = Image.new('RGB', (1500, len(lines) * 74 + 8), GRASS)
    canvas = ImageDraw.Draw(sheet)
    for i, line in enumerate(lines):
        y = i * 74 + 6
        canvas.text((6, y + 8), line.title, fill='white')
        canvas.text((6, y + 24), line.code, fill=(220, 220, 190))
        put_group(sheet, 220, y, drawn[line.friend], UNKNOWN_COLOUR if line.unknown else FRIEND_COLOUR)
        if not line.unknown:
            put_group(sheet, 480, y, drawn[line.enemy], ENEMY_COLOUR)
        canvas.text((1010, y + 24), line.why[:80], fill='white')
        own = [row.icon for row in icon_rows if row.icon.type == line.title and row.icon.state == 1]
        for k, icon in enumerate(own[:3]):
            put(sheet, np.array(ui.bmp('icon ' + icon.name)), 750 + k * 70, y, 2)
    sheet.save(f'{OUT}/{name}.png')


def draw_type_sheet(types, type_symbols, icon_rows, drawn):
    lines = [SheetLine(name, type_.code, type_.why, *type_symbols[name], type_.spec.unknown)
             for name, type_ in types.items()]
    draw_sheet('types', lines, icon_rows, drawn)


def draw_unit_sheet(rule_rows, icon_rows, drawn):
    lines = [SheetLine(row.rule.words[:34], row.rule.code, row.rule.why, row.friend, row.enemy, False)
             for row in rule_rows]
    draw_sheet('units', lines, icon_rows, drawn)


def draw_mark_sheet(symbol, marks):
    """Every size of unit, above without and below with staff."""
    sheet = Image.new('RGB', (7 * 140, 300), DARK_GROUND)
    for i, mark_ in enumerate(marks):
        x, y = i // 2 * 140, i % 2 * 150
        pictures = with_mark(symbol, mark_)
        put(sheet, at_size(pictures, FRIEND_COLOUR, 32), x + 4, y + 4)
        put(sheet, at_size(pictures, FRIEND_COLOUR, 24), x + 40, y + 8)
        put(sheet, paint(pictures[1], FRIEND_COLOUR), x + 68, y + 4)
        put(sheet, at_size(pictures, FRIEND_COLOUR, 26), x + 4, y + 74, 2)
    sheet.save(OUT + '/marks.png')


if __name__ == '__main__':
    main()

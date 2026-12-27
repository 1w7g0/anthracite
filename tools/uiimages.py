"""Reads the pictures and fonts of the game's interface, for uipack.py and app6.py."""
import struct

import numpy as np
from PIL import Image

import brz

INDEX = brz.index()


def bmp(name):
    """A picture of the game. 32-bit files carry transparency, 24-bit ones use magenta for it."""
    data = brz.read(INDEX[name + '.bmp'])
    pixel_offset, = struct.unpack('<I', data[10:14])
    width, height, _, bits = struct.unpack('<iiHH', data[18:30])
    channels = bits // 8
    row_size = (width * channels + 3) & ~3

    pixels = np.frombuffer(data, 'u1', row_size * abs(height), pixel_offset).reshape(abs(height), row_size)
    pixels = pixels[:, :width * channels].reshape(abs(height), width, channels)
    if height > 0:  # stored bottom row first
        pixels = pixels[::-1]

    blue, green, red = pixels[..., 0], pixels[..., 1], pixels[..., 2]
    if channels == 4:
        alpha = pixels[..., 3]
    else:
        magenta = (red > 200) & (green < 60) & (blue > 200)
        alpha = np.where(magenta, 0, 255).astype('u1')
    return Image.fromarray(np.dstack([red, green, blue, alpha]).astype('u1'), 'RGBA')


def white(alpha):
    """A white picture with this transparency."""
    return Image.fromarray(np.dstack([np.full_like(alpha, 255)] * 3 + [alpha]), 'RGBA')


def font(name):
    """A font as white letters on nothing, and its measures: cell width 'cw' and height 'ch', letter widths 'w'.

    The game's picture has 16 x 14 cells, from character 32 on. Magenta fills what a letter leaves of its cell.
    """
    pixels = np.array(bmp(name)).astype(int)
    height, width = pixels.shape[:2]
    cell_width, cell_height = width // 16, height // 14
    empty = pixels[..., 3] == 0

    widths = []
    for i in range(16 * 14):
        x, y = i % 16 * cell_width, i // 16 * cell_height
        cell = empty[y:y + cell_height, x:x + cell_width]
        fixed_width = name == 'font monaco 12'
        widths.append(cell_width if fixed_width else int((~cell).all(0).sum()))

    # letters are dark on a light ground
    strength = np.where(empty, 0, 255 - pixels[..., :3].mean(2)).astype('u1')
    return white(strength), {'cw': cell_width, 'ch': cell_height, 'w': widths}

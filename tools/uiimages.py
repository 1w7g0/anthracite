"""Reads the pictures of the game's interface, for app6.py."""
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

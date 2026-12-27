"""The olive panel at the bottom of the battle screen, cut into pieces that can be drawn at any size. For uipack.py."""
import numpy as np
from PIL import Image

import uiimages as ui

EDGE = 6  # width of the panel's border in 'edge'


def panel_metal(panel):
    """The bare metal from above the portrait, mirrored so that it can be repeated downwards."""
    strip = np.array(panel.crop((24, 8, 280, 28))).astype(float)
    rows = strip[..., :3].mean((1, 2), keepdims=True)
    columns = strip[..., :3].mean((0, 2), keepdims=True)
    strip[..., :3] += 2 * strip[..., :3].mean() - rows - columns  # no gradient, or it would show as stripes
    half = Image.fromarray(strip.clip(0, 255).astype('u1'), 'RGBA')
    metal = Image.new('RGBA', (half.width, half.height * 2))
    metal.paste(half, (0, 0))
    metal.paste(half.transpose(Image.FLIP_TOP_BOTTOM), (0, half.height))
    return metal


def panel_edge(panel):
    """The panel's border round nothing. The right side is the left one mirrored: the game's panel goes on there."""
    top = 3
    size = 4 * EDGE
    edge = Image.new('RGBA', (size, size))
    left = Image.new('RGBA', (size // 2, size))
    left.paste(panel.crop((0, top, size // 2, top + size // 2)), (0, 0))
    left.paste(panel.crop((0, panel.height - size // 2, size // 2, panel.height)), (0, size // 2))
    edge.paste(left, (0, 0))
    edge.paste(left.transpose(Image.FLIP_LEFT_RIGHT), (size // 2, 0))
    edge.paste((0, 0, 0, 0), (EDGE, EDGE, size - EDGE, size - EDGE))
    return edge


def pictures():
    panel = ui.bmp('unit view background')
    result = {'metal': panel_metal(panel), 'edge': panel_edge(panel), 'well': panel.crop((21, 94, 114, 157))}
    for name, picture in (('tab', ''), ('tab-h', ' rollover'), ('tab-s', ' down')):
        result[name] = ui.bmp('command group selector' + picture)
    return result

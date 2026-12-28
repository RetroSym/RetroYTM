#!/usr/bin/env python3
"""Draws the two small previews of the interface chooser (modern.bmp, classic.bmp)."""
import os
from PIL import Image, ImageDraw
here = os.path.dirname(os.path.abspath(__file__))
S, K = 66, 8
def new():
    im = Image.new('RGB', (S * K, S * K), '#000000')
    d = ImageDraw.Draw(im)
    return im, lambda p, c: d.polygon([(x * K, y * K) for x, y in p], c), \
        lambda x, y, w, h, c, r=0: d.rounded_rectangle((x * K, y * K, (x + w) * K, (y + h) * K), r * K, c)
im, poly, box = new()               # Modern: cover flow, orange buttons, player bar
box(4, 4, 22, 7, '#f0a030', 3.5); box(29, 4, 16, 7, '#3a3a3e', 3.5)
poly([(2, 17), (16, 20), (16, 42), (2, 45)], '#7b4fa3'); poly([(64, 17), (50, 20), (50, 42), (64, 45)], '#2f8fa3')
box(18, 15, 30, 30, '#c4572f')
box(20, 48, 26, 2.5, '#e8e8e8'); box(0, 55, 66, 11, '#26262a'); box(3, 57, 7, 7, '#c4572f'); poly([(30, 57), (30, 64), (37, 60.5)], '#ffffff')
im.resize((S, S), Image.LANCZOS).save(here + '/modern.bmp')
im, poly, box = new()               # Classic: tabs, list rows, bottom bar
box(0, 0, 66, 10, '#3c3c3c'); box(0, 0, 22, 10, '#6a6a6a')
for i in range(3):
    y = 11 + i * 14
    box(2, y + 1.5, 11, 11, '#8a8a8a'); box(17, y + 2.5, 34, 3.5, '#ffffff'); box(17, y + 8, 22, 2.5, '#9a9a9a'); box(0, y + 14, 66, .4, '#333333')
box(0, 55, 66, 11, '#2a2a2a'); poly([(5, 60.5), (11, 57), (11, 64)], '#ffffff')
for i in range(3): box(54, 57.3 + i * 2.7, 8, 1.3, '#ffffff')
im.resize((S, S), Image.LANCZOS).save(here + '/classic.bmp')

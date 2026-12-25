#!/usr/bin/env python3
"""Draws the port's own title logo and mode banner into res/art.

Needs Pillow, numpy and opencv-python, and the free font Luckiest Guy (Apache 2.0):
    python3 tools/art/make_art.py LuckiestGuy.ttf
"""
import math
import pathlib
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

FONT = sys.argv[1]
OUT = pathlib.Path(__file__).resolve().parents[2] / "res" / "art"
SS = 3  # drawn this much larger, then scaled down


def rgb(text):
    return tuple(int(text[i : i + 2], 16) for i in (0, 2, 4))


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w * SS, h * SS
        self.color = np.zeros((self.h, self.w, 3), np.float32)  # premultiplied
        self.alpha = np.zeros((self.h, self.w, 1), np.float32)

    def put(self, mask, color):
        a = (mask.astype(np.float32) / 255)[..., None]
        color = np.asarray(color, np.float32)
        self.color = color * a + self.color * (1 - a)
        self.alpha = a + self.alpha * (1 - a)

    def save(self, name):
        full = np.concatenate([self.color, self.alpha * 255], 2)
        small = cv2.resize(full, (self.w // SS, self.h // SS), interpolation=cv2.INTER_AREA)
        a = np.maximum(small[..., 3:] / 255, 1e-4)
        small[..., :3] = small[..., :3] / a
        Image.fromarray(np.clip(small + 0.5, 0, 255).astype(np.uint8), "RGBA").save(OUT / name, optimize=True)


def grow(mask, r):
    r = int(round(r * SS))
    return cv2.dilate(mask, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1, 2 * r + 1)))


def shift(mask, x, y):
    return cv2.warpAffine(mask, np.float32([[1, 0, x * SS], [0, 1, y * SS]]), mask.shape[::-1])


def extrude(mask, x, y, steps=16):
    out = mask.copy()
    for i in range(1, steps + 1):
        out = np.maximum(out, shift(mask, x * i / steps, y * i / steps))
    return out


def gradient(canvas, top, bottom, stops):
    """Vertical colors between two heights."""
    t = np.clip((np.arange(canvas.h) / SS - top) / (bottom - top), 0, 1)
    xs = [s[0] for s in stops]
    cols = np.stack([np.interp(t, xs, [rgb(s[1])[c] for s in stops]) for c in range(3)], 1)
    return np.repeat(cols[:, None, :], canvas.w, 1)


def glyph(canvas, char, size, cx, cy, angle):
    """One letter, centered at cx, cy."""
    font = ImageFont.truetype(FONT, int(size * SS))
    box = font.getbbox(char)
    im = Image.new("L", (canvas.w, canvas.h), 0)
    ImageDraw.Draw(im).text((cx * SS - (box[0] + box[2]) / 2, cy * SS - (box[1] + box[3]) / 2), char, font=font, fill=255)
    return np.asarray(im.rotate(angle, Image.BICUBIC, center=(cx * SS, cy * SS)))


def word(canvas, text, size, left, right, height, tilt=lambda i: 0, bump=lambda i: 0, space=0.32):
    """Letters spread between left and right. height(t) is the middle line."""
    font = ImageFont.truetype(FONT, 1000)
    widths = [font.getbbox(c)[2] - font.getbbox(c)[0] if c != " " else space * 1000 for c in text]
    total = sum(widths) * size / 1000
    gap = (right - left - total) / (len(text) - 1)
    x, out = left, []
    for i, (c, w) in enumerate(zip(text, widths)):
        w = w * size / 1000
        if c != " ":
            mid = x + w / 2
            t = (mid - left) / (right - left)
            low = 0.17 if c == "'" else 0
            out.append(glyph(canvas, c, size * (1 + bump(i)), mid, height(t) - low * size, tilt(i)))
        x += w + gap
    return out


def star(canvas, cx, cy, r, turn=0, points=5, inner=0.5):
    im = Image.new("L", (canvas.w, canvas.h), 0)
    p = []
    for i in range(points * 2):
        a = math.radians(turn - 90 + i * 180 / points)
        q = r * (1 if i % 2 == 0 else inner) * SS
        p.append((cx * SS + q * math.cos(a), cy * SS + q * math.sin(a)))
    ImageDraw.Draw(im).polygon(p, fill=255)
    return grow(np.asarray(im), r * 0.08)


def logo():
    c = Canvas(1000, 344)
    first = word(c, "FRAPPER", 150, 58, 700, lambda t: 78 - 14 * math.sin(math.pi * t), lambda i: (6, -4, 4, -4, 4, -4, -6)[i],
                 lambda i: 0.08 if i == 0 else 0.0)
    second = word(c, "PARTY", 150, 176, 640, lambda t: 178 - 6 * math.sin(math.pi * t), lambda i: (5, -4, 4, -3, -6)[i],
                  lambda i: 0.08 if i == 0 else 0.0)
    four = glyph(c, "4", 330, 846, 138, -7)
    letters = first + second
    everything = np.maximum.reduce(letters + [four])

    # ribbon with folded ends
    def ribbon(offset):
        im = Image.new("L", (c.w, c.h), 0)
        d = ImageDraw.Draw(im)
        top = [(x, 246 + 8 * math.sin(math.pi * (x - 170) / 600) + offset) for x in range(170, 771, 6)]
        d.polygon([(x * SS, y * SS) for x, y in top + [(x, y + 66) for x, y in reversed(top)]], fill=255)
        ends = Image.new("L", (c.w, c.h), 0)
        d = ImageDraw.Draw(ends)
        for s, x0 in ((-1, 196), (1, 744)):
            d.polygon([(x * SS, (y + offset) * SS) for x, y in
                       ((x0, 262), (x0 + s * 96, 254), (x0 + s * 68, 288), (x0 + s * 96, 320), (x0, 322))], fill=255)
        return np.asarray(im), np.asarray(ends)

    body, ends = ribbon(0)
    whole = np.maximum(np.maximum(everything, body), ends)
    deep = extrude(whole, 0, 9)
    # one dark shape around everything
    c.put(grow(deep, 9), rgb("2A0B52"))
    c.put(ends, gradient(c, 254, 322, [(0, "0E8C93"), (1, "075A6C")]))
    c.put(grow(body, 3), rgb("2A0B52"))
    c.put(body, gradient(c, 246, 320, [(0, "4FF0DC"), (0.5, "18C3C4"), (1, "0A8FA6")]))
    c.put(cv2.bitwise_and(body, cv2.bitwise_not(shift(body, 0, 5))), rgb("C9FFF5"))
    # letters: thick side, white edge, colored face, light from above
    c.put(grow(extrude(everything, 0, 12), 7), rgb("2A0B52"))
    c.put(grow(extrude(everything, 0, 10), 3.5), rgb("7A1FB0"))
    c.put(grow(everything, 3.5), (255, 255, 255))
    faces = [
        (np.maximum.reduce(first), gradient(c, 10, 130, [(0, "FFF27A"), (0.45, "FFB21E"), (1, "FF5A1F")])),
        (np.maximum.reduce(second), gradient(c, 118, 226, [(0, "FFB3E6"), (0.45, "FF4FB0"), (1, "C81E9A")])),
        (four, gradient(c, 30, 250, [(0, "B8FFF2"), (0.4, "35D6F2"), (1, "2467F0")])),
    ]
    for mask, color in faces:
        c.put(mask, color)
        edge = cv2.bitwise_and(mask, cv2.bitwise_not(shift(mask, 2.5, 5)))
        c.put(edge // 10 * 7, (255, 255, 255))
        low = cv2.bitwise_and(mask, cv2.bitwise_not(shift(mask, -2, -5)))
        c.put(low // 10 * 3, rgb("5A0A5A"))
    small = word(c, "ULTRA EDITION", 62, 232, 708, lambda t: 280 + 8 * math.sin(math.pi * t), space=0.30)
    label = np.maximum.reduce(small)
    c.put(grow(extrude(label, 0, 4), 3.5), rgb("2A0B52"))
    c.put(label, gradient(c, 258, 306, [(0, "FFFFFF"), (0.55, "FFF7C2"), (1, "FFD84A")]))
    for x, y, r, turn in ((112, 186, 27, -12), (690, 176, 18, 14), (962, 40, 20, 10), (900, 300, 15, -15)):
        s = star(c, x, y, r, turn)
        c.put(grow(s, 5), rgb("2A0B52"))
        c.put(s, gradient(c, y - r, y + r, [(0, "FFFBC0"), (1, "FFC21A")]))
    c.save("title-logo.png")


def banner():
    c = Canvas(840, 144)

    def pill(inset):
        im = Image.new("L", (c.w, c.h), 0)
        i = inset * SS
        ImageDraw.Draw(im).rounded_rectangle((i, i, c.w - i, c.h - i), radius=c.h / 2 - i, fill=255)
        return np.asarray(im)

    c.put(pill(2), rgb("7D1240"))
    c.put(pill(5), gradient(c, 4, 140, [(0, "FFC2E2"), (0.4, "FF6FB5"), (1, "D93A88")]))
    c.put(pill(17), rgb("8A5A12"))
    inside = pill(20)
    c.put(inside, gradient(c, 18, 126, [(0, "C58A26"), (0.5, "EDBE5A"), (1, "D29A34")]))
    # quiet diagonal stripes
    yy, xx = np.mgrid[0 : c.h, 0 : c.w] / SS
    stripes = ((((xx + yy) % 28) < 14) * 46).astype(np.uint8)
    c.put(cv2.bitwise_and(stripes, inside), rgb("FFE9A8"))
    letters = word(c, "PULL UP TO MARIO'S", 80, 66, 774, lambda t: 72, lambda i: (3, -2, 3, -3)[i % 4], space=0.27)
    text = np.maximum.reduce(letters)
    c.put(grow(extrude(text, 0, 5), 6.5), rgb("6B0F3E"))
    c.put(grow(text, 4), (255, 255, 255))
    t = np.repeat((np.arange(c.w) / c.w)[None, :], c.h, 0)
    face = np.stack([np.interp(t, (0, 0.5, 1), [rgb(k)[i] for k in ("FF3B3B", "FF2E93", "B52BE0")]) for i in range(3)], 2)
    c.put(text, face)
    c.put(cv2.bitwise_and(text, cv2.bitwise_not(shift(text, 2, 4))) // 10 * 6, (255, 255, 255))
    c.save("mode-party.png")


OUT.mkdir(parents=True, exist_ok=True)
logo()
banner()

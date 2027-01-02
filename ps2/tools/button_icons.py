# OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
"""Draws the buttons of the controller, which the game puts into its texts.

`src/button_icons.h` gives each of them a letter, in the same order.
"""

import io
import re

import numpy
from PIL import Image, ImageDraw, ImageFont

FINE = 8  # drawn this much larger, for soft edges

EDGE, FACE, DARK = (150, 150, 160), (52, 52, 60), (30, 30, 36)
WHITE, GREY = (255, 255, 255), (112, 112, 122)
SIGNS = {
    "TRIANGLE": (80, 220, 175), "CIRCLE": (255, 105, 100),
    "CROSS": (135, 175, 255), "SQUARE": (245, 150, 215),
}
SIZE = 17


def read_names(header):
    """The names and letters of the icons, in the order of the letters."""
    with open(header, encoding="utf-8") as f:
        found = re.findall(r'^#define ICON_(\w+) "\\u([0-9A-Fa-f]{4})"', f.read(), re.MULTILINE)
    names = {name: chr(int(code, 16)) for name, code in found}
    if sorted(map(ord, names.values())) != list(range(0xe000, 0xe000 + len(names))):
        raise SystemExit(f"{header}: the letters have to follow each other from U+E000")
    return dict(sorted(names.items(), key=lambda item: item[1]))


class Canvas:
    """Measures are pixels of the finished picture."""

    def __init__(self, width, height):
        self.size = width, height
        self.image = Image.new("RGBA", (width * FINE, height * FINE), (*EDGE, 0))
        self.draw = ImageDraw.Draw(self.image)

    def disc(self, x, y, radius, color):
        self.draw.ellipse([round((x - radius) * FINE), round((y - radius) * FINE),
                           round((x + radius) * FINE) - 1, round((y + radius) * FINE) - 1],
                          fill=color)

    def box(self, left, top, right, bottom, radius, color):
        self.draw.rounded_rectangle([round(left * FINE), round(top * FINE),
                                     round(right * FINE) - 1, round(bottom * FINE) - 1],
                                    round(radius * FINE), fill=color)

    def line(self, points, width, color, closed=False):
        points = [(x * FINE, y * FINE) for x, y in points]
        if closed:
            points += points[:2]
        self.draw.line(points, fill=color, width=round(width * FINE), joint="curve")

    def shape(self, points, color):
        self.draw.polygon([(x * FINE, y * FINE) for x, y in points], fill=color)

    def text(self, font_data, text, size, x, y, color):
        font = ImageFont.truetype(io.BytesIO(font_data), size * FINE)
        box = font.getbbox(text, anchor="ls")
        self.draw.text((x * FINE - (box[0] + box[2]) / 2, y * FINE - (box[1] + box[3]) / 2),
                       text, font=font, fill=color, anchor="ls")

    def finish(self):
        """Smaller, without the colour of what is not there."""
        pixels = numpy.asarray(self.image).astype(numpy.float64)
        width, height = self.size
        alpha = pixels[:, :, 3:]
        parts = numpy.dstack([pixels[:, :, :3] * alpha, alpha])
        parts = parts.reshape(height, FINE, width, FINE, 4).mean(axis=(1, 3))
        color = parts[:, :, :3] / numpy.maximum(parts[:, :, 3:], 1e-6)
        out = numpy.dstack([color, parts[:, :, 3]])
        return Image.fromarray(out.round().astype(numpy.uint8), "RGBA")


def draw_sign(name):
    canvas = Canvas(SIZE, SIZE)
    middle, color = SIZE / 2, SIGNS[name]
    canvas.disc(middle, middle, middle, EDGE)
    canvas.disc(middle, middle, middle - 1, DARK)
    if name == "CIRCLE":
        canvas.disc(middle, middle, 5, color)
        canvas.disc(middle, middle, 3.2, DARK)
    elif name == "CROSS":
        r = 3.7
        for side in (-1, 1):
            canvas.line([(middle - r * side, middle - r), (middle + r * side, middle + r)], 1.9, color)
    elif name == "SQUARE":
        canvas.box(middle - 4.3, middle - 4.3, middle + 4.3, middle + 4.3, .4, color)
        canvas.box(middle - 2.6, middle - 2.6, middle + 2.6, middle + 2.6, 0, DARK)
    else:
        top, bottom, half = middle - 5.3, middle + 3.4, 5.1
        canvas.shape([(middle, top), (middle + half, bottom), (middle - half, bottom)], color)
        canvas.shape([(middle, top + 3.4), (middle + half - 2.8, bottom - 1.7),
                      (middle - half + 2.8, bottom - 1.7)], DARK)
    return canvas.finish()


def draw_plate(text, width, font_data, size):
    """L1, R2, Select and so on."""
    height = 15
    canvas = Canvas(width, height)
    canvas.box(0, 0, width, height, 4, EDGE)
    canvas.box(1, 1, width - 1, height - 1, 3, FACE)
    canvas.text(font_data, text, size, width / 2, height / 2, WHITE)
    return canvas.finish()


def draw_stick(text, font_data, pressed):
    """From above: with arrows it is moved, with a number it is pressed."""
    size = 19
    canvas = Canvas(size, size)
    middle = size / 2
    canvas.disc(middle, middle, middle, EDGE)
    canvas.disc(middle, middle, middle - 1, FACE if pressed else DARK)
    if pressed:
        canvas.text(font_data, text, 12, middle, middle, WHITE)
        return canvas.finish()
    canvas.disc(middle, middle, 5.2, GREY)
    canvas.disc(middle, middle, 4.9, FACE)
    canvas.text(font_data, text, 10, middle, middle, WHITE)
    far, near, half = middle - 1.6, middle - 3.9, 1.9
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        canvas.shape([(middle + dx * far, middle + dy * far),
                      (middle + dx * near + dy * half, middle + dy * near + dx * half),
                      (middle + dx * near - dy * half, middle + dy * near - dx * half)], WHITE)
    return canvas.finish()


def draw_cross(lit):
    """The d-pad, and which of its four ends is meant."""
    canvas = Canvas(SIZE, SIZE)
    middle, wide = SIZE / 2, 3.1
    for grow, color in ((1, EDGE), (0, DARK)):
        a, b = wide + grow, middle - 1 + grow
        canvas.box(middle - a, middle - b, middle + a, middle + b, 1 + grow, color)
        canvas.box(middle - b, middle - a, middle + b, middle + a, 1 + grow, color)
    far, near, half = middle - 1.5, 2.6, 2.5
    for name, dx, dy in (("UP", 0, -1), ("DOWN", 0, 1), ("LEFT", -1, 0), ("RIGHT", 1, 0)):
        canvas.shape([(middle + dx * far, middle + dy * far),
                      (middle + dx * near + dy * half, middle + dy * near + dx * half),
                      (middle + dx * near - dy * half, middle + dy * near - dx * half)],
                     WHITE if name in lit else GREY)
    return canvas.finish()


def draw(name, font_data):
    if name in SIGNS:
        return draw_sign(name)
    if name.startswith("DPAD"):
        return draw_cross(name.split("_")[1:] or ("UP", "DOWN", "LEFT", "RIGHT"))
    if name in ("LSTICK", "RSTICK"):
        return draw_stick(name[0], font_data, False)
    if name in ("L3", "R3"):
        return draw_stick(name, font_data, True)
    if name in ("SELECT", "START"):
        return draw_plate(name, 42 if name == "SELECT" else 37, font_data, 11)
    return draw_plate(name, 22, font_data, 13)

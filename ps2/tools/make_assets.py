#!/usr/bin/env python3
# OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
"""Packs OpenSpades' models, sounds and pictures into what the PS2 build reads.

Input:  Resources/ and pak000-Nonfree.pak (fetched by Resources/downloadpak.sh)
Output: assets.bin       every asset, one after another
        assets_gen.h     the list of them, and where each picture is in the sheet

Needs Pillow, numpy and ffmpeg, and adpenc from the PS2SDK.
"""

import argparse
import io
import os
import re
import struct
import subprocess
import sys
import tempfile
import zipfile

import numpy
from PIL import Image, ImageDraw, ImageFont

import button_icons

MODELS = [
    ("Arm", "Models/Player/Arm.kv6"),
    ("UpperArm", "Models/Player/UpperArm.kv6"),
    ("Spade", "Models/Weapons/Spade/Spade.kv6"),
    ("Block", "Models/Weapons/Block/Block2.kv6"),
    ("Grenade", "Models/Weapons/Grenade/Grenade.kv6"),
    ("RifleBody", "Models/Weapons/Rifle/WeaponNoMagazine.kv6"),
    ("RifleMagazine", "Models/Weapons/Rifle/Magazine.kv6"),
    ("RifleSight1", "Models/Weapons/Rifle/Sight1.kv6"),
    ("RifleSight2", "Models/Weapons/Rifle/Sight2.kv6"),
    ("SmgBody", "Models/Weapons/SMG/WeaponNoMagazine.kv6"),
    ("SmgMagazine", "Models/Weapons/SMG/Magazine.kv6"),
    ("SmgSight1", "Models/Weapons/SMG/Sight1.kv6"),
    ("SmgSight2", "Models/Weapons/SMG/Sight2.kv6"),
    ("SmgSight3", "Models/Weapons/SMG/Sight3.kv6"),
    ("ShotgunBody", "Models/Weapons/Shotgun/WeaponNoPump.kv6"),
    ("ShotgunPump", "Models/Weapons/Shotgun/Pump.kv6"),
    ("ShotgunSight1", "Models/Weapons/Shotgun/Sight1.kv6"),
    ("ShotgunSight2", "Models/Weapons/Shotgun/Sight2.kv6"),
    ("ShotgunShell", "Models/Weapons/Shotgun/Casing.kv6"),
    # other players
    ("Head", "Models/Player/Head.kv6"),
    ("Torso", "Models/Player/Torso.kv6"),
    ("TorsoCrouch", "Models/Player/TorsoCrouch.kv6"),
    ("Arms", "Models/Player/Arms.kv6"),
    ("Leg", "Models/Player/Leg.kv6"),
    ("LegCrouch", "Models/Player/LegCrouch.kv6"),
    ("Rifle", "Models/Weapons/Rifle/Weapon.kv6"),
    ("Smg", "Models/Weapons/SMG/Weapon.kv6"),
    ("Shotgun", "Models/Weapons/Shotgun/Weapon.kv6"),
    ("Base", "Models/MapObjects/CheckPoint.kv6"),
    ("Intel", "Models/MapObjects/Intel.kv6"),
]

# name, file, longest length in seconds. The SPU2 has 2 MiB for all of them.
SOUNDS = [
    ("BlockDestroy", "Misc/BlockDestroy", 1.6),
    ("BlockFall", "Misc/BlockFall", 1.4),
    ("FallHurt", "Player/FallHurt", 1),
    ("Flashlight", "Player/Flashlight", 1),
    ("Jump", "Player/Jump", 1),
    ("Land", "Player/Land", 1),
    ("WaterJump", "Player/WaterJump", 1.8),
    ("WaterLand", "Player/WaterLand", 2),
    *[(f"Footstep{i}", f"Player/Footstep{i}", 1) for i in range(1, 9)],
    *[(f"Run{i}", f"Player/Run{i}", 1) for i in range(1, 13)],
    *[(f"Wade{i}", f"Player/Wade{i}", 1.6) for i in range(1, 5)],
    ("DryFire", "Weapons/DryFire", 1),
    ("SwitchLocal", "Weapons/SwitchLocal", 1),
    ("RestockLocal", "Weapons/RestockLocal", 1),
    ("SwitchTool", "Weapons/Switch", 1),
    ("AimDownSight", "Weapons/AimDownSightLocal", 1),
    ("Build", "Weapons/Block/Build", 1),
    ("BlockRaise", "Weapons/Block/RaiseLocal", 1),
    ("GrenadeBounce", "Weapons/Grenade/Bounce", 1),
    ("GrenadeDebris", "Weapons/Grenade/Debris", 3),
    ("GrenadeDropWater", "Weapons/Grenade/DropWater", 1),
    ("GrenadeExplode1", "Weapons/Grenade/Explode1", 3),
    ("GrenadeExplode2", "Weapons/Grenade/Explode2", 3),
    ("GrenadeExplodeFar", "Weapons/Grenade/ExplodeFar", 2),
    ("GrenadeFire", "Weapons/Grenade/Fire", 1),
    ("GrenadeRaise", "Weapons/Grenade/RaiseLocal", 1),
    ("GrenadeThrow", "Weapons/Grenade/Throw", 1),
    ("GrenadeWaterExplode", "Weapons/Grenade/WaterExplode", 4),
    ("ImpactBlock", "Weapons/Impacts/Block", 1),
    *[(f"FleshLocal{i}", f"Weapons/Impacts/FleshLocal{i}", 1) for i in range(1, 5)],
    *[(f"Ricochet{i}", f"Weapons/Impacts/Ricochet{i}", 1) for i in range(1, 5)],
    *[(f"ImpactWater{i}", f"Weapons/Impacts/Water{i}", 1.2) for i in range(1, 5)],
    ("RifleFire", "Weapons/Rifle/FireLocal", 1),
    ("RifleFireStereo", "Weapons/Rifle/FireStereo", 1.5),
    ("RifleAmbienceSmall", "Weapons/Rifle/V2AmbienceSmall", 1.8),
    ("RifleAmbienceLarge", "Weapons/Rifle/V2AmbienceLarge", 2.2),
    ("RifleRaise", "Weapons/Rifle/RaiseLocal", 1),
    ("RifleReload", "Weapons/Rifle/ReloadLocal", 2.4),
    ("RifleShell", "Weapons/Rifle/ShellDrop1", .5),
    ("SmgShell", "Weapons/SMG/ShellDrop1", .5),
    *[(f"SmgFire{i}", f"Weapons/SMG/V2Local{i}", 1.2) for i in range(1, 5)],
    ("SmgAmbienceSmall", "Weapons/SMG/V2AmbienceSmall1", 1.5),
    ("SmgAmbienceLarge", "Weapons/SMG/V2AmbienceLarge1", 2),
    ("SmgRaise", "Weapons/SMG/RaiseLocal", 1),
    ("SmgReload", "Weapons/SMG/ReloadLocal", 2.5),
    ("ShotgunFire", "Weapons/Shotgun/FireLocal", 1),
    ("ShotgunFireStereo", "Weapons/Shotgun/FireStereo", 2),
    ("ShotgunAmbienceSmall", "Weapons/Shotgun/V2AmbienceSmall", 1.1),
    ("ShotgunAmbienceLarge", "Weapons/Shotgun/V2AmbienceLarge", 1.7),
    ("ShotgunRaise", "Weapons/Shotgun/RaiseLocal", 1.3),
    ("ShotgunReload", "Weapons/Shotgun/ReloadLocal", 1),
    ("ShotgunCock", "Weapons/Shotgun/CockLocal", 1),
    ("SpadeHitBlock", "Weapons/Spade/HitBlock", 1),
    ("SpadeMiss", "Weapons/Spade/Miss", 1),
    ("SpadeRaise", "Weapons/Spade/RaiseLocal", 1),
    ("SpadeHitPlayer", "Weapons/Spade/HitPlayer", 1),
    *[(f"Flesh{i}", f"Weapons/Impacts/Flesh{i}", 1) for i in range(1, 4)],
    ("Chat", "Feedback/Chat", 1),
    ("Ping", "Feedback/Alert", 1),
    ("HeadshotFeedback", "Feedback/HeadshotFeedback", 1),
    ("IntelPickedUp", "Feedback/CTF/PickedUp", 2),
    ("YourTeamCaptured", "Feedback/CTF/YourTeamCaptured", 3),
    ("EnemyCaptured", "Feedback/CTF/EnemyCaptured", 3),
    ("Win", "Feedback/Win", 5),
    ("Lose", "Feedback/Lose", 5),
]
# only the player who makes these hears them, or they are not in the world
NEVER_BEHIND_A_WALL = re.compile(
    r"Local$|Local\d$|Stereo$|Ambience|Raise$|^(Flashlight|AimDownSight|GrenadeFire|Chat|Ping|"
    r"HeadshotFeedback|IntelPickedUp|YourTeamCaptured|EnemyCaptured|Win|Lose)$")
SOUND_RATE = 24000
DULL_SOUND_RATE = 8000
# the last part of the sound memory is for the echo (ECHO_MEMORY), the first for audsrv
SOUND_MEMORY = 2048 * 1024 - 88 * 1024 - 0x5010
SHEET_SIZE = 256


class Sources:
    """Files of the pak first, then of Resources/, as the game itself does."""

    def __init__(self, resources, pak):
        self.resources = resources
        self.pak = zipfile.ZipFile(pak)
        self.names = set(self.pak.namelist())

    def read(self, name):
        if name in self.names:
            return self.pak.read(name)
        with open(os.path.join(self.resources, name), "rb") as f:
            return f.read()

    def image(self, name):
        return Image.open(io.BytesIO(self.read(name))).convert("RGBA")


def make_sound(sources, name, limit, adpenc, folder, dull=False):
    """A dull one is as from behind a wall: ALDevice's filter takes 20 dB from the high sounds."""
    source = os.path.join(folder, "in.opus")
    wave = os.path.join(folder, "out.wav")
    packed = os.path.join(folder, "out.adp")
    with open(source, "wb") as f:
        f.write(sources.read(f"Sounds/{name}.opus"))
    fade = min(0.25, limit / 4)
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-i", source, "-t", str(limit),
         # fades out only what is cut short
         "-af", f"afade=t=out:st={limit - fade}:d={fade}"
         + (",highshelf=f=5000:t=s:w=1:g=-20" if dull else ""),
         "-ac", "1", "-ar", str(DULL_SOUND_RATE if dull else SOUND_RATE), "-c:a", "pcm_s16le",
         "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", wave],
        check=True)
    subprocess.run([adpenc, wave, packed], check=True, stdout=subprocess.DEVNULL)
    with open(packed, "rb") as f:
        return f.read()


class Sheet:
    """One 256x256 picture with everything the display draws."""

    def __init__(self):
        self.image = Image.new("RGBA", (SHEET_SIZE, SHEET_SIZE), (255, 255, 255, 0))
        self.taken = numpy.zeros((SHEET_SIZE, SHEET_SIZE), dtype=numpy.int32)

    def add(self, picture):
        # A clear pixel all around, because the GS filters across the border. Neighbours
        # share it.
        w, h = picture.size
        # how much is taken above and left of each corner, and so in each possible place
        sums = numpy.pad(self.taken.cumsum(axis=0).cumsum(axis=1), ((1, 0), (1, 0)))
        full, tall, wide = sums[h + 2:, w + 2:], sums[:-h - 2, w + 2:], sums[h + 2:, :-w - 2]
        free = numpy.argwhere(full - tall - wide + sums[:-h - 2, :-w - 2] == 0)
        if not len(free):
            raise SystemExit("the picture sheet is full")
        y, x = map(int, free[0])  # the highest one
        self.taken[y + 1:y + h + 1, x + 1:x + w + 1] = 1
        self.image.paste(picture, (x + 1, y + 1))
        return x + 1, y + 1, w, h

    def pack(self):
        """8-bit indices, then a 256 colour table with alpha 0..0x80."""
        pixels = numpy.asarray(self.image).astype(numpy.int32).reshape(-1, 4)
        pixels[pixels[:, 3] == 0] = (255, 255, 255, 0)
        # text and icons are white with a soft edge: give those exact entries
        table = [(255, 255, 255, a) for a in range(0, 256, 4)] + [(255, 255, 255, 255)]
        white = {c: i for i, c in enumerate(table)}
        rest = pixels[~((pixels[:, :3] == 255).all(axis=1))]
        reduced = Image.fromarray(rest.astype(numpy.uint8).reshape(1, -1, 4), "RGBA").quantize(
            256 - len(white), method=Image.Quantize.FASTOCTREE)
        flat = reduced.getpalette("RGBA")
        table += [tuple(flat[i:i + 4]) for i in range(0, len(flat), 4)][:256 - len(white)]
        table += [(0, 0, 0, 0)] * (256 - len(table))
        colors = numpy.array(table, dtype=numpy.int32)
        unique, inverse = numpy.unique(pixels, axis=0, return_inverse=True)
        best = [int(((colors - c) ** 2).sum(axis=1).argmin()) for c in unique]
        indices = numpy.array(best, dtype=numpy.uint8)[inverse.reshape(-1)]
        packed = b"".join(struct.pack("4B", r, g, b, (a * 128 + 127) // 255)
                          for r, g, b, a in table)
        return indices.tobytes() + packed


def crop(picture, threshold=8):
    box = picture.getchannel("A").point(lambda a: 255 if a >= threshold else 0).getbbox()
    return picture.crop(box), box


def make_sheet(sources, buttons):
    sheet = Sheet()
    out = []

    def rect(name, r):
        out.append(f"\tconstexpr SheetRect {name} = {{{r[0]}, {r[1]}, {r[2]}, {r[3]}}};")

    # the text font (OpenSpades uses it at 16 pixels; a TV needs a little more)
    size, ascent = 18, 15
    font_data = sources.read("Gfx/Fonts/AlteDIN1451.ttf")
    font = ImageFont.truetype(io.BytesIO(font_data), size)
    glyphs = []
    # ASCII, and then what Western European languages need
    codes = [*range(32, 127), *range(0xa1, 0x100)]
    for code in codes:
        advance = max(1, round(font.getlength(chr(code))))
        glyph = Image.new("L", (advance + 2, 20), 0)
        ImageDraw.Draw(glyph).text((1, ascent), chr(code), font=font, fill=255, anchor="ls")
        box = glyph.getbbox()
        # signs that nobody types here do not get a place
        if not box or (0xa1 <= code < 0xc0 and chr(code) not in "¡¿ªº°«»") or chr(code) in "×÷":
            glyphs.append((0, 0, 0, 0, advance, 0, 0))
            continue
        glyph = glyph.crop(box)
        picture = Image.new("RGBA", glyph.size, (255, 255, 255, 0))
        picture.putalpha(glyph)
        glyphs.append((picture, advance, *box[:2]))
    # the high ones first, which leaves smaller gaps
    for i in sorted(range(len(glyphs)), key=lambda i: -glyphs[i][0].height if len(glyphs[i]) == 4 else 1):
        if len(glyphs[i]) == 4:
            picture, *rest = glyphs[i]
            glyphs[i] = (*sheet.add(picture), *rest)
    out.append("\tconstexpr int TextHeight = 20;")
    out.append("\t/** From \" \" to \"~\", and then from U+00A1 to U+00FF. */")
    out.append(f"\tconstexpr GlyphRect TextGlyphs[{len(codes)}] = {{")
    out += [f"\t\t{{{', '.join(map(str, g))}}}," for g in glyphs]
    out.append("\t};")

    # the big numbers (`squareDesignFont`), placed as in FontData.h
    big = sources.image("Gfx/Fonts/SquareFontBig.png")
    places = [(380, 4, 29), (409, 4, 18), (427, 4, 29), (456, 4, 29), (10, 52, 29),
              (39, 52, 29), (68, 52, 29), (97, 52, 29), (126, 52, 29), (155, 52, 29)]
    numbers = []
    for x, y, w in places:
        picture = big.crop((x, y + 12, x + w, y + 42))
        picture = Image.merge("RGBA", (*[Image.new("L", picture.size, 255)] * 3,
                                       picture.getchannel("A")))
        numbers.append((*sheet.add(picture), w - 10))
    out.append(f"\tconstexpr int NumberHeight = 30;")
    out.append("\tconstexpr GlyphRect NumberGlyphs[10] = {")
    out += [f"\t\t{{{x}, {y}, {w}, {h}, {a}}}," for x, y, w, h, a in numbers]
    out.append("\t};")

    sight, box = crop(sources.image("Gfx/Sight.tga"))
    if box[0] + box[2] != 64 or box[1] + box[3] != 64:
        sight = sources.image("Gfx/Sight.tga").crop((22, 22, 42, 42))
    rect("SightRect", sheet.add(sight))
    rect("HitRect", sheet.add(sources.image("Gfx/HitFeedback.png").crop((16, 16, 48, 48))))
    rect("PlayerRect", sheet.add(sources.image("Gfx/Map/Player.png")))
    rect("PaletteRect", sheet.add(sources.image("Gfx/Palette.png")))
    rect("BorderRect", sheet.add(sources.image("Gfx/MinimapBorder.png")))
    rect("AlertRect", sheet.add(sources.image("Gfx/AlertIcon.png")))

    def shrink(name, w, h):
        return sources.image(name).resize((w, h), Image.LANCZOS)

    rect("RifleBulletRect", sheet.add(shrink("Gfx/Bullet/7.62mm.png", 8, 32)))
    rect("SmgBulletRect", sheet.add(shrink("Gfx/Bullet/9mm.png", 6, 24)))
    rect("ShotgunBulletRect", sheet.add(shrink("Gfx/Bullet/12gauge.png", 32, 8)))

    # the wedge that shows where you look; the apex is the centre of the picture
    view = sources.image("Gfx/Map/View.png")
    rect("ViewRect", sheet.add(view.crop((50, 40, 150, 100)).resize((50, 30), Image.LANCZOS)))
    ball = sources.image("Gfx/Ball.png")
    rect("BallRect", sheet.add(ball.resize((32, 32), Image.LANCZOS)))
    # additive on the desktop: brightness becomes alpha
    ring = sources.image("Gfx/HurtRing2.png").crop((144, 24, 368, 84)).resize((112, 30), Image.LANCZOS)
    level = numpy.asarray(ring)[:, :, :3].max(axis=2)
    ring = Image.merge("RGBA", (Image.new("L", ring.size, 255), Image.new("L", ring.size, 0),
                                Image.new("L", ring.size, 0), Image.fromarray(level)))
    rect("HurtRingRect", sheet.add(ring))
    # the same for what a lens makes of the sun
    for name, path in (("FlareRingRect", "1.png"), ("FlareSpotRect", "2.png"),
                       ("FlareCircleRect", "3.png"), ("FlareStarRect", "4.jpg")):
        flare = sources.image(f"Gfx/LensFlare/{path}").resize((32, 32), Image.LANCZOS)
        color = numpy.asarray(flare)[:, :, :3].astype(numpy.float32)
        level = color.max(axis=2)
        color = color * 255 / numpy.maximum(level, 1)[:, :, None]
        # their backgrounds are not quite black
        level = numpy.maximum(level - 32, 0) * 255 / 223
        flare = numpy.dstack([color, level]).round().astype(numpy.uint8)
        rect(name, sheet.add(Image.fromarray(flare, "RGBA")))
    # what one can hold; from ZeroSpades
    for name in ("Spade", "Block", "Rifle", "SMG", "Shotgun", "Grenade"):
        icon, _ = crop(sources.image(f"Gfx/Hotbar/{name}.png"))
        rect(f"{name.capitalize()}IconRect", sheet.add(icon))
    # across a line, so that it has soft edges
    line = Image.new("RGBA", (4, 4), (255, 255, 255, 0))
    line.paste((255, 255, 255, 255), (0, 1, 4, 3))
    rect("LineRect", sheet.add(line))
    # somewhere fully white, for plain shapes
    rect("WhiteRect", sheet.add(Image.new("RGBA", (4, 4), (255, 255, 255, 255))))
    rect("BaseRect", sheet.add(sources.image("Gfx/Map/CommandPost.png")))
    rect("IntelRect", sheet.add(sources.image("Gfx/Map/Intel.png")))
    names = button_icons.read_names(buttons)
    out.append("\t/** From U+E000, in the order of button_icons.h. */")
    out.append(f"\tconstexpr SheetRect ButtonIcons[{len(names)}] = {{")
    out += [f"\t\t{{{', '.join(map(str, sheet.add(button_icons.draw(name, font_data))))}}},"
            for name in names]
    out.append("\t};")
    return sheet, out


def make_logo(sources):
    """32-bit pixels in GS order: it is too big for the sheet."""
    logo = numpy.asarray(sources.image("Gfx/Title/LogoSmall.png")).astype(numpy.uint16)
    logo[:, :, 3] = (logo[:, :, 3] * 128 + 127) // 255
    return logo.astype(numpy.uint8).tobytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--resources", required=True)
    parser.add_argument("--pak", required=True)
    parser.add_argument("--adpenc", required=True)
    parser.add_argument("--buttons", required=True, help="src/button_icons.h")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    sources = Sources(args.resources, args.pak)
    sheet, layout = make_sheet(sources, args.buttons)
    blobs = [sheet.pack(), make_logo(sources)]
    blobs += [sources.read(path) for _, path in MODELS]
    with tempfile.TemporaryDirectory() as folder:
        blobs += [make_sound(sources, path, limit, args.adpenc, folder)
                  for _, path, limit in SOUNDS]
        blobs += [b"" if NEVER_BEHIND_A_WALL.search(name)
                  else make_sound(sources, path, limit, args.adpenc, folder, dull=True)
                  for name, path, limit in SOUNDS]
    sounds = sum(len(b) for b in blobs[2 + len(MODELS):])
    if sounds > SOUND_MEMORY:
        sys.exit(f"{sounds} bytes of sounds do not fit into the console's sound memory")

    # "OSP2", count, then offset and size of each; everything 64-byte aligned
    position = (8 + len(blobs) * 8 + 63) & ~63
    table, body = b"OSP2" + struct.pack("<I", len(blobs)), b""
    for blob in blobs:
        table += struct.pack("<II", position + len(body), len(blob))
        body += blob + bytes(-len(blob) % 64)
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "assets.bin"), "wb") as f:
        f.write(table.ljust(position, b"\0") + body)
    sheet.image.save(os.path.join(args.out, "sheet.png"))

    lines = ["// Generated by tools/make_assets.py.", "#pragma once", "", "namespace ps2 {",
             "\tenum class ModelId {"]
    lines += [f"\t\t{name}," for name, _ in MODELS]
    lines += ["\t\tCount", "\t};", "\tenum class SoundId {"]
    lines += [f"\t\t{name}," for name, _, _ in SOUNDS]
    lines += ["\t\tCount", "\t};", ""]
    lines += ["\tstruct SheetRect {", "\t\tshort x, y, w, h;", "\t};",
              "\tstruct GlyphRect {", "\t\tshort x, y, w, h, advance;",
              "\t\t/** Where the picture is beside the place of the letter. */",
              "\t\tshort left = 0, top = 0;", "\t};",
              f"\tconstexpr int SheetSize = {SHEET_SIZE};"]
    lines += layout + ["} // namespace ps2", ""]
    with open(os.path.join(args.out, "assets_gen.h"), "w") as f:
        f.write("\n".join(lines))

    print(f"assets: {len(blobs)} files, sounds {sounds // 1024} KiB, "
          f"sheet filled by {100 * sheet.taken.mean():.0f}%")


if __name__ == "__main__":
    main()

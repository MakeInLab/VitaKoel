"""Ressources LiveArea et lecteur, PNG indexés sans dépendance externe."""
import math
import struct
import sys
import zlib
from pathlib import Path

version = "v" + sys.argv[1]
palette = bytearray()


def ramp(start, end, size):
    offset = len(palette) // 3
    for i in range(size):
        for a, b in zip(bytes.fromhex(start), bytes.fromhex(end)):
            palette.append(round(a + (b - a) * i / (size - 1)))
    return lambda v: offset + max(0, min(size - 1, round(v * (size - 1))))


plum = ramp("301d3f", "713855", 64)
record = ramp("121019", "473749", 48)
rose = ramp("ff90b3", "7953c8", 80)
white = ramp("bd92dd", "fffaff", 32)
ink = ramp("0d0e16", "10121b", 2)


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def write_png(name, w, h, pixel):
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        rows.extend(pixel(x, y) for x in range(w))
    Path(name).write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
        + chunk(b"PLTE", palette)
        + chunk(b"IDAT", zlib.compress(rows, 9))
        + chunk(b"IEND", b"")
    )


def rounded(x, y, w, h, radius):
    return max(0, abs(x + .5 - w/2) - w/2 + radius)**2 + max(0, abs(y + .5 - h/2) - h/2 + radius)**2 <= radius**2


def note(x, y):
    x, y = x * .985 - y * .174, y * .985 + x * .174
    return ((x+.49)**2 + ((y-.50)*1.13)**2 < .33**2 or
            (x-.43)**2 + ((y-.30)*1.13)**2 < .33**2 or
            (-.33 <= x <= -.16 and -.67 <= y <= .50) or
            (.59 <= x <= .76 and -.82 <= y <= .30) or
            (-.33 <= x <= .76 and -.74 <= y+.20*x <= -.45))


def vinyl(x, y, size):
    u, v = x / size, y / size
    r = math.hypot(u, v)
    if r > 1:
        return None
    if r < .311:
        if note(u*5.2, v*5.2):
            return white(1)
        return rose(.5 + 1.24*u + .65*v)
    if r < .38 or r > .992:
        return record(.03)
    ray = math.cos(2 * math.atan2(y, x) + 1.2)
    groove = (.5 + .5 * math.cos(150*r))**4
    return record(.25 + .16 * ray + .11 * ray**6 + .40 * groove)


def banner(x, y, with_vinyl=True):
    if not rounded(x, y, 716, 116, 16):
        return ink(0)
    disc = vinyl(x-578, y-52, 94) if with_vinyl else None
    return disc or plum(.11 + .66 * (x/716)**2 - .09*y/116)


# Tracés du lettrage du LiveArea. Le numéro vient de CMake comme le SFO.
glyphs = {
    "V": (8, "00 48 80"), "i": (1, "00 00,03 08"), "t": (4, "11 17 28 38,03 33"),
    "a": (6, "53 58,54 43 13 04 07 18 48 57"), "K": (7, "00 08,60 05,33 68"),
    "o": (6, "13 43 54 57 48 18 07 04 13"), "e": (6, "48 18 07 04 13 43 54 55 05"),
    "l": (2, "00 07 18"), "v": (6, "02 38 62"), ".": (1, "08 08"),
    "0": (6, "10 40 51 57 48 18 07 01 10"), "1": (4, "02 20 28,08 48"),
    "2": (6, "01 10 40 51 53 08 58"), "3": (6, "00 50 24 44 55 57 48 08"),
    "4": (6, "40 05 65,40 48"), "5": (6, "50 00 04 44 55 57 48 08"),
    "6": (6, "40 20 02 07 18 48 57 55 44 04"), "7": (6, "00 50 18"),
    "8": (6, "10 40 51 53 44 14 03 01 10,14 05 07 18 48 57 55 44"),
    "9": (6, "54 14 03 01 10 40 51 56 38 18"),
}


def lettering(label, x, y, scale):
    pixels = {}
    for c in label:
        width, paths = glyphs[c]
        for path in paths.split(","):
            points = [(x+int(p[0])*scale, y+int(p[1])*scale) for p in path.split()]
            for (a, b), (u, v) in zip(points, points[1:]):
                n = max(1, int(3*math.hypot(a-u, b-v)))
                radius = .72 * scale
                for i in range(n+1):
                    cx, cy = a+(u-a)*i/n, b+(v-b)*i/n
                    for xx in range(math.floor(cx-radius), math.ceil(cx+radius)+1):
                        for yy in range(math.floor(cy-radius), math.ceil(cy+radius)+1):
                            d = math.hypot(xx-cx, yy-cy)
                            if d < radius+.4:
                                pixels[xx, yy] = max(pixels.get((xx, yy), 0), white(radius+.35-d))
        x += (width+1.6)*scale
    return pixels, x


title, end = lettering("VitaKoel", 65, 66, 4.5)
badge = int(end + 10)
label, right = lettering(version, badge + 19, 72, 3)
title.update(label)


def background(x, y):
    if (x, y) in title:
        return title[x, y]
    if rounded(x-badge, y-60, right-badge+12, 49, 24):
        return rose(.77)
    disc = vinyl(x-660, y-306, 269)
    if disc is not None:
        return disc
    radius = math.hypot(x-660, y-306)
    if 280 < radius < 580 and radius % 29 < 1:
        return plum(.34 + .29*x/840)
    return plum(.03 + .71*(x/840)**2 + .16*y/500)


def logo(x, y, size):
    # Le même sillon et la même étiquette pour la bulle Vita et le menu.
    u, v = (x+.5)*2/size-1, (y+.5)*2/size-1
    r = math.hypot(u,v)
    if r >= .99:
        return ink(1) if size < 100 else plum(.32 + .3*u)
    if r > .94:
        return rose(.5+.32*u+.3*v)
    if r > .55:
        return record(.19+.11*math.cos(2*math.atan2(v,u)+1.2)+.55*(.5+.5*math.cos(49*r))**3)
    if r > .5:
        return record(.06)
    return white(1) if note(u*2.7,v*2.7) else rose(.5+.65*u+.5*v)


def startup(x, y):
    return vinyl(x-140, y-79, 128) or plum(.25)


write_png("icon0.png", 128, 128, lambda x, y: logo(x, y, 128))
write_png("logo.png", 46, 46, lambda x, y: logo(x, y, 46))
write_png("startup.png", 280, 158, startup)
write_png("banner.png", 716, 116, banner)
write_png("album-bg.png", 716, 116, lambda x, y: banner(x, y, False))
write_png("bg.png", 840, 500, background)

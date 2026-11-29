#!/usr/bin/env python3
"""Generate tests/text_fixture.hpp: a subset font plus what fontTools reads from it.

The C++ reader and rasteriser are checked against this at compile time. Parsing is
fontTools'; rasterising is a scanline nonzero-winding coverage computation that shares
no code or algorithm with src/text/raster.hpp, so agreement means something.
"""

import argparse
import io
import math
import pathlib

from fontTools import subset
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont

DEFAULT_FONT = "/usr/share/fonts/TTF/JetBrainsMonoNerdFontPropo-Regular.ttf"
PX = 16
# Simple, curved, many-contour, non-ASCII, composite, empty, and non-BMP (cmap format 12).
CODEPOINTS = "Ag%0\u00b0\u00e9 " + "\U000f0079\U000f0084\ue38d"
UNMAPPED = [ord("Z"), 0xFFFF, 0x10FFFF, 0x110000]
# Rows sampled per pixel; x coverage within a row is exact.
SUBROWS = 64
CURVE_STEPS = 32


def make_subset(path):
    font = TTFont(path)
    opts = subset.Options()
    opts.notdef_outline = True
    opts.drop_tables += ["GSUB", "GPOS", "GDEF", "PfEd"]
    opts.hinting = True  # keeps glyph instructions, which the reader has to skip
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=[ord(c) for c in CODEPOINTS])
    sub.subset(font)
    font.recalcTimestamp = False  # byte-identical output on every run
    buf = io.BytesIO()
    font.save(buf)
    return buf.getvalue()


def floor_div(a, b):
    return a // b


def ceil_div(a, b):
    return -((-a) // b)


class EdgePen(BasePen):
    """Flattens the outline into pixel-space edges (y down, origin at the bitmap corner)."""

    def __init__(self, glyphset, to_px):
        super().__init__(glyphset)
        self.to_px = to_px
        self.edges = []
        self.start = self.pen = None

    def _moveTo(self, p):
        self.start = self.pen = self.to_px(p)

    def _lineTo(self, p):
        q = self.to_px(p)
        self.edges.append((*self.pen, *q))
        self.pen = q

    def _qCurveToOne(self, c, p):
        c, p, a = self.to_px(c), self.to_px(p), self.pen
        prev = a
        for i in range(1, CURVE_STEPS + 1):
            t = i / CURVE_STEPS
            u = 1 - t
            q = (u * u * a[0] + 2 * u * t * c[0] + t * t * p[0], u * u * a[1] + 2 * u * t * c[1] + t * t * p[1])
            self.edges.append((*prev, *q))
            prev = q
        self.pen = p

    def _closePath(self):
        if self.pen != self.start:
            self.edges.append((*self.pen, *self.start))
        self.pen = self.start

    _endPath = _closePath


def coverage(edges, width, height):
    acc = [[0.0] * width for _ in range(height)]
    for row in range(height):
        for k in range(SUBROWS):
            y = row + (k + 0.5) / SUBROWS
            crossings = []
            for x0, y0, x1, y1 in edges:
                if y0 == y1 or not (min(y0, y1) <= y < max(y0, y1)):
                    continue
                crossings.append((x0 + (y - y0) * (x1 - x0) / (y1 - y0), 1 if y1 > y0 else -1))
            crossings.sort()
            winding = 0
            for (xa, d), (xb, _) in zip(crossings, crossings[1:]):
                winding += d
                if winding == 0 or xb <= xa:
                    continue
                for col in range(max(0, math.floor(xa)), min(width, math.ceil(xb))):
                    acc[row][col] += min(xb, col + 1) - max(xa, col)
    return [min(255, int(min(1.0, v / SUBROWS) * 255 + 0.5)) for r in acc for v in r]


def glyph_record(font, cp, units_per_em):
    gid_name = font.getBestCmap()[cp]
    gid = font.getGlyphID(gid_name)
    glyf = font["glyf"]
    coords, ends, flags = glyf[gid_name].getCoordinates(glyf)
    points = [(int(x), int(y), bool(f & 1)) for (x, y), f in zip(coords, flags)]
    rec = {"cp": cp, "id": gid, "advance": font["hmtx"][gid_name][0], "points": points, "ends": list(ends)}
    if not points:
        rec.update(left=0, top=0, width=0, height=0, alpha=[])
        return rec
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    left = floor_div(min(xs) * PX, units_per_em)
    right = ceil_div(max(xs) * PX, units_per_em)
    top = ceil_div(max(ys) * PX, units_per_em)
    bottom = floor_div(min(ys) * PX, units_per_em)
    width, height = right - left, top - bottom

    def to_px(p):
        return ((p[0] * PX - left * units_per_em) / units_per_em, (top * units_per_em - p[1] * PX) / units_per_em)

    pen = EdgePen(font.getGlyphSet(), to_px)
    glyf[gid_name].draw(pen, glyf)
    rec.update(left=left, top=top, width=width, height=height, alpha=coverage(pen.edges, width, height))
    return rec


def cpp_array(kind, name, items, per_line=16):
    lines = [", ".join(items[i : i + per_line]) for i in range(0, len(items), per_line)]
    body = ",\n    ".join(lines)
    return f"inline constexpr std::array<{kind}, {len(items)}> {name}{{{{\n    {body}}}}};\n"


def render(data, font_path):
    font = TTFont(io.BytesIO(data))
    upem = font["head"].unitsPerEm
    recs = [glyph_record(font, ord(c), upem) for c in CODEPOINTS]
    out = [
        f"// Generated by tools/text_fixture.py from {pathlib.Path(font_path).name}; do not edit.\n",
        "#pragma once\n\n#include <array>\n#include <cstdint>\n#include <span>\n\n",
        "namespace nbar::fixture {\n\n",
        "struct Point {\n  std::int32_t x;\n  std::int32_t y;\n  bool on;\n};\n\n",
        "struct Glyph {\n  char32_t codepoint;\n  std::uint16_t id;\n  std::uint16_t advance;\n"
        "  std::span<const Point> points;\n  std::span<const std::uint32_t> ends;\n"
        "  std::int32_t left;\n  std::int32_t top;\n  std::int32_t width;\n  std::int32_t height;\n"
        "  std::span<const std::uint8_t> alpha;\n};\n\n",
        f"inline constexpr std::uint16_t units_per_em = {upem};\n",
        f"inline constexpr std::uint16_t glyph_count = {font['maxp'].numGlyphs};\n",
        f"inline constexpr std::int32_t px = {PX};\n\n",
        cpp_array("std::uint8_t", "font", [f"0x{b:02x}" for b in data]),
    ]
    for i, r in enumerate(recs):
        pts = [f"{{{x}, {y}, {'true' if on else 'false'}}}" for x, y, on in r["points"]]
        out.append(cpp_array("Point", f"points_{i}", pts, 6))
        out.append(cpp_array("std::uint32_t", f"ends_{i}", [str(e) for e in r["ends"]]))
        out.append(cpp_array("std::uint8_t", f"alpha_{i}", [str(a) for a in r["alpha"]], max(1, r["width"])))
    rows = [
        f"{{U'\\U{r['cp']:08x}', {r['id']}, {r['advance']}, points_{i}, ends_{i}, "
        f"{r['left']}, {r['top']}, {r['width']}, {r['height']}, alpha_{i}}}"
        for i, r in enumerate(recs)
    ]
    out.append(cpp_array("Glyph", "glyphs", rows, 1))
    out.append(cpp_array("char32_t", "unmapped", [f"U'\\U{c:08x}'" if c <= 0x10FFFF else f"char32_t{{0x{c:x}}}" for c in UNMAPPED]))
    out.append("\n}  // namespace nbar::fixture\n")
    return "".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--font", default=DEFAULT_FONT)
    ap.add_argument("--out", default=pathlib.Path(__file__).parent.parent / "tests" / "text_fixture.hpp")
    args = ap.parse_args()
    pathlib.Path(args.out).write_text(render(make_subset(args.font), args.font))


if __name__ == "__main__":
    main()

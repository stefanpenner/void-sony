#!/usr/bin/env python3
"""
Generate compact 8-bit alpha-antialiased C99 font atlas for Hasselblad X2D II ("HUI").
Uses Inter v4.1 (SIL Open Font License 1.1) rasterized via Pillow into tight per-glyph
bounding-box alpha bitmaps with exact baseline metrics.
"""

import os
from PIL import Image, ImageDraw, ImageFont

FONT_DIR = "/Users/stef/src/ArcaneLantern/a1ii-work/fonts"
OUT_PATH = os.path.join(os.path.dirname(__file__), "..", "core", "hui_font_atlas.h")

FACES = [
    ("HUI_FONT_LABEL",    os.path.join(FONT_DIR, "Inter-SemiBold.ttf"),        16),
    ("HUI_FONT_BODY",     os.path.join(FONT_DIR, "Inter-SemiBold.ttf"),        20),
    ("HUI_FONT_VALUE_MD", os.path.join(FONT_DIR, "InterDisplay-SemiBold.ttf"), 28),
    ("HUI_FONT_VALUE_LG", os.path.join(FONT_DIR, "InterDisplay-SemiBold.ttf"), 56),
    ("HUI_FONT_TITLE",    os.path.join(FONT_DIR, "InterDisplay-SemiBold.ttf"), 34),
]

# Extra Unicode codepoints appended after ASCII 32..126
EXTRA_CODEPOINTS = [
    0x00B0,  # ° degree
    0x00B1,  # ± plus-minus
    0x00B7,  # · middle dot
    0x00D7,  # × multiplication
    0x2013,  # – en dash
    0x2014,  # — em dash
    0x2039,  # ‹ single left angle quote
    0x203A,  # › single right angle quote
    0x2190,  # ← left arrow
    0x2192,  # → right arrow
    0x2713,  # ✓ checkmark
    0x03B1,  # α alpha
]

CODEPOINTS = list(range(32, 127)) + EXTRA_CODEPOINTS


# Hero 56px face only ever renders short camera values (shutter, aperture, ISO, EV, Kelvin, AF, fps, modes).
# Skipping the ~29 unused ASCII punctuation/arrow symbols in ONLY the 56px face saves ~12.5 KB of .rodata
# with zero visual impact and brings the entire libHuiOverlay.so into 4 USB stage chunks!
HERO_KEEP_CPS = set(ord(c) for c in ' 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+-./:%"&?') | {
    0x00B0, 0x00B1, 0x00B7, 0x00D7,
}

# Compact 38px display-title face (uppercase + digits + basic camera delimiters) for primary sub-hero
# cards (e.g. Dual-Gain ISO LOW / HIGH) — bridges the 28px -> 56px modular gap while keeping libHuiOverlay.so
# comfortably inside 4 USB stage chunks.
TITLE_KEEP_CPS = set(ord(c) for c in ' 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-./:')


def rasterize_face(name, font_path, px_size):
    font = ImageFont.truetype(font_path, px_size)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent

    pad = px_size + 16
    canvas_w = px_size * 3 + 32
    canvas_h = px_size * 3 + 32
    base_x = pad
    base_y = pad + ascent

    glyphs = []
    alpha_bytes = bytearray()
    if name == "HUI_FONT_VALUE_LG":
        keep_set = HERO_KEEP_CPS
    elif name == "HUI_FONT_TITLE":
        keep_set = TITLE_KEEP_CPS
    else:
        keep_set = None

    for cp in CODEPOINTS:
        ch = chr(cp)
        adv = int(round(font.getlength(ch)))
        if adv < 1 and ch != " ":
            adv = px_size // 2

        if keep_set is not None and cp not in keep_set:
            glyphs.append({
                "offset": len(alpha_bytes),
                "w": 0,
                "h": 0,
                "xoff": 0,
                "yoff": 0,
                "advance": adv,
            })
            continue

        img = Image.new("L", (canvas_w, canvas_h), 0)
        draw = ImageDraw.Draw(img)
        try:
            draw.text((base_x, base_y), ch, fill=255, font=font, anchor="ls")
        except Exception:
            draw.text((base_x, base_y - ascent), ch, fill=255, font=font)

        bbox = img.getbbox()
        if bbox is None:
            glyphs.append({
                "offset": len(alpha_bytes),
                "w": 0,
                "h": 0,
                "xoff": 0,
                "yoff": 0,
                "advance": adv,
            })
            continue

        x0, y0, x1, y1 = bbox
        gw = x1 - x0
        gh = y1 - y0
        xoff = x0 - base_x
        yoff = y0 - base_y

        cropped = img.crop(bbox)
        raw = cropped.tobytes()
        offset = len(alpha_bytes)
        # Pack 4-bit antialiased alpha (2 pixels per byte: high nibble = even col, low nibble = odd col).
        # Lossless on Sony A1 II 4-bit RGBA4444 OSD and halves font .rodata + L1 cache footprint!
        row_bytes = (gw + 1) >> 1
        packed = bytearray(row_bytes * gh)
        for ry in range(gh):
            src_row = ry * gw
            dst_row = ry * row_bytes
            for rx in range(0, gw, 2):
                a0 = min(15, (raw[src_row + rx] + 8) >> 4)
                a1 = min(15, (raw[src_row + rx + 1] + 8) >> 4) if (rx + 1 < gw) else 0
                packed[dst_row + (rx >> 1)] = (a0 << 4) | a1
        alpha_bytes.extend(packed)

        glyphs.append({
            "offset": offset,
            "w": gw,
            "h": gh,
            "xoff": xoff,
            "yoff": yoff,
            "advance": adv,
        })

    return {
        "name": name,
        "px_size": px_size,
        "ascent": ascent,
        "descent": descent,
        "line_height": line_height,
        "glyphs": glyphs,
        "alpha": bytes(alpha_bytes),
    }


def lzss_compress(data: bytes) -> bytes:
    """Lazy-match 12-bit dist (1..4096) / 4-bit len (3..18) byte-aligned LZSS."""
    n = len(data)
    out = bytearray()
    heads = {}

    def find_best(idx: int):
        if idx + 3 > n:
            return 0, 0
        cand = heads.get(data[idx:idx + 3])
        if not cand:
            return 0, 0
        bl, bd = 0, 0
        lim = min(18, n - idx)
        for pos in reversed(cand[-128:]):
            dist = idx - pos
            if dist > 4096:
                break
            ml = 0
            while ml < lim and data[pos + ml] == data[idx + ml]:
                ml += 1
            if ml > bl:
                bl, bd = ml, dist
                if ml == 18:
                    break
        return bl, bd

    def add_pos(idx: int):
        if idx + 3 <= n:
            heads.setdefault(data[idx:idx + 3], []).append(idx)

    i = 0
    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            bl, bd = find_best(i)
            # Lazy match: if next byte yields a strictly longer match, emit literal first
            if 3 <= bl < 18 and i + 1 < n:
                nbl, _ = find_best(i + 1)
                if nbl > bl + 1:
                    bl = 0
            if bl >= 3:
                flags |= (1 << bit)
                d = bd - 1
                l = bl - 3
                out.append((d >> 4) & 0xFF)
                out.append(((d & 0x0F) << 4) | (l & 0x0F))
                for k in range(bl):
                    add_pos(i + k)
                i += bl
            else:
                out.append(data[i])
                add_pos(i)
                i += 1
        out[flag_pos] = flags
    return bytes(out)


def lzss_decompress(comp: bytes, raw_len: int) -> bytes:
    out = bytearray()
    i, n = 0, len(comp)
    while len(out) < raw_len and i < n:
        flags = comp[i]
        i += 1
        for bit in range(8):
            if len(out) >= raw_len or i >= n:
                break
            if flags & (1 << bit):
                b0 = comp[i]
                b1 = comp[i + 1]
                i += 2
                dist = ((b0 << 4) | (b1 >> 4)) + 1
                length = (b1 & 0x0F) + 3
                for _ in range(length):
                    out.append(out[-dist])
            else:
                out.append(comp[i])
                i += 1
    return bytes(out)


def main():
    faces_data = [rasterize_face(n, path, sz) for (n, path, sz) in FACES]
    raw_all = bytearray()
    face_offsets = []
    for f in faces_data:
        assert len(f["alpha"]) < 65536, f"{f['name']} exceeds uint16_t offset"
        face_offsets.append(len(raw_all))
        raw_all.extend(f["alpha"])

    comp = lzss_compress(bytes(raw_all))
    assert lzss_decompress(comp, len(raw_all)) == bytes(raw_all), "LZSS round-trip mismatch!"
    total_meta = sum(len(f["glyphs"]) * 8 for f in faces_data)

    os.makedirs(os.path.dirname(os.path.abspath(OUT_PATH)), exist_ok=True)
    with open(OUT_PATH, "w", encoding="utf-8") as out:
        out.write("/* AUTO-GENERATED by x2d_menu/tools/gen_font_atlas.py — DO NOT EDIT BY HAND */\n")
        out.write("/* Font: Inter v4.1 (SIL Open Font License 1.1), 4-bit alpha, LZSS-compressed in .rodata */\n")
        out.write("#ifndef HUI_FONT_ATLAS_H\n")
        out.write("#define HUI_FONT_ATLAS_H\n\n")
        out.write("#include <stdint.h>\n\n")
        out.write("#define HUI_FONT_PACKED_4BIT 1\n")
        out.write("#define HUI_FONT_LZSS        1\n")
        out.write("#define HUI_FONT_GLYPH_COUNT %d\n" % len(CODEPOINTS))
        out.write("#define HUI_FONT_COUNT %d\n" % len(faces_data))
        out.write("#define HUI_FONT_RAW_TOTAL %d\n" % len(raw_all))
        out.write("#define HUI_FONT_LZSS_SIZE %d\n\n" % len(comp))

        out.write("typedef enum {\n")
        for i, f in enumerate(faces_data):
            out.write("    %s = %d,\n" % (f["name"], i))
        out.write("} hui_font_id_t;\n\n")

        out.write("typedef struct {\n")
        out.write("    uint16_t offset;\n")
        out.write("    uint8_t  w;\n")
        out.write("    uint8_t  h;\n")
        out.write("    int8_t   xoff;\n")
        out.write("    int8_t   yoff;\n")
        out.write("    uint8_t  advance;\n")
        out.write("} hui_glyph_t;\n\n")

        out.write("typedef struct {\n")
        out.write("    uint8_t            px_size;\n")
        out.write("    uint8_t            ascent;\n")
        out.write("    uint8_t            descent;\n")
        out.write("    uint8_t            line_height;\n")
        out.write("    uint32_t           bmp_off;\n")
        out.write("    const hui_glyph_t *glyphs;\n")
        out.write("} hui_font_t;\n\n")

        out.write("static const uint16_t hui_extra_codepoints[%d] = {\n    " % len(EXTRA_CODEPOINTS))
        out.write(", ".join("0x%04X" % cp for cp in EXTRA_CODEPOINTS))
        out.write("\n};\n\n")

        out.write("#ifdef HUI_FONT_ATLAS_IMPLEMENTATION\n\n")

        out.write("static const uint8_t hui_font_lzss[%d] = {\n" % len(comp))
        for row in range(0, len(comp), 20):
            chunk = comp[row:row+20]
            out.write("    " + ",".join("%3d" % v for v in chunk) + ",\n")
        out.write("};\n\n")

        for i, f in enumerate(faces_data):
            out.write("static const hui_glyph_t hui_font_glyphs_%d[%d] = {\n" % (i, len(f["glyphs"])))
            for g in f["glyphs"]:
                out.write("    {%u,%u,%u,%d,%d,%u},\n" % (
                    g["offset"], g["w"], g["h"], g["xoff"], g["yoff"], g["advance"]
                ))
            out.write("};\n\n")

        out.write("static const hui_font_t hui_fonts[HUI_FONT_COUNT] = {\n")
        for i, f in enumerate(faces_data):
            out.write("    {%u, %u, %u, %u, %uU, hui_font_glyphs_%d},\n" % (
                f["px_size"], f["ascent"], f["descent"], f["line_height"], face_offsets[i], i
            ))
        out.write("};\n\n")
        out.write("#endif /* HUI_FONT_ATLAS_IMPLEMENTATION */\n")
        out.write("#endif /* HUI_FONT_ATLAS_H */\n")

    print(f"Generated {OUT_PATH} (Inter v4.1 / SIL OFL 1.1, LZSS round-trip verified)")
    print(f"  Glyphs per face: {len(CODEPOINTS)}")
    for f in faces_data:
        print(f"  {f['name']:18s}: px={f['px_size']:2d} asc={f['ascent']:2d} desc={f['descent']:2d} alpha={len(f['alpha']):6d} B")
    print(f"  Total .rodata: {(len(comp) + total_meta)/1024:.1f} KB (LZSS={len(comp)} B vs raw={len(raw_all)} B, meta={total_meta} B)")


if __name__ == "__main__":
    main()

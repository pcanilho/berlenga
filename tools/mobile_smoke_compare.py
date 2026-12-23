#!/usr/bin/env python3
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
"""Compares the Mobile smoke's stills with the Forward+ ones (tools/precheck.sh, #613).

    python3 tools/mobile_smoke_compare.py MOBILE_PREFIX FORWARD_PREFIX SHOT [SHOT...] [--min-psnr DB] [--max-dark F]

Each shot passes when the Mobile still is not mostly black (a pass that drew nothing) and its PSNR against the Forward+
still is at least --min-psnr. The two renderers do not match exactly (Mobile has no clustered lights, a lower precision
colour buffer and its own fog volume), so the threshold catches a missing pass, a black frame or a wrong colour space,
not small shading differences. No reference images are stored: Forward+ on the same build is the reference. A SHOT may be
A=B, still A of the first prefix against still B of the second.
"""
import argparse
import math
import sys
import zlib
import struct


def load_png(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat, w, h, ctype = 8, b"", 0, 0, 0
    while pos < len(data):
        n = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            if depth != 8 or ctype not in (2, 6):
                raise ValueError(f"{path}: only 8-bit RGB/RGBA")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    bpp = 3 if ctype == 2 else 4
    raw = zlib.decompress(idat)
    stride = w * bpp
    out = bytearray(h * stride)
    prev = bytearray(stride)
    for y in range(h):
        ft = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if ft == 1:
                line[x] = (line[x] + a) & 255
            elif ft == 2:
                line[x] = (line[x] + b) & 255
            elif ft == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 255
            elif ft == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    rgb = bytearray()
    for i in range(0, len(out), bpp):
        rgb += out[i:i + 3]
    return w, h, bytes(rgb)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mobile")
    ap.add_argument("forward")
    ap.add_argument("shots", nargs="+")
    ap.add_argument("--min-psnr", type=float, default=20.0)
    ap.add_argument("--max-dark", type=float, default=0.6, help="largest share of near-black pixels in a Mobile still")
    a = ap.parse_args()
    failed = 0
    for shot in a.shots:
        first, _, second = shot.partition("=")
        try:
            wm, hm, m = load_png(f"{a.mobile}_{first}.png")
            wf, hf, f = load_png(f"{a.forward}_{second or first}.png")
        except (OSError, ValueError) as e:
            print(f"MOBILE_SMOKE_COMPARE {shot} FAIL ({e})")
            failed += 1
            continue
        if (wm, hm) != (wf, hf):
            print(f"MOBILE_SMOKE_COMPARE {shot} FAIL (sizes {wm}x{hm} vs {wf}x{hf})")
            failed += 1
            continue
        se = sum((x - y) * (x - y) for x, y in zip(m, f))
        mse = se / len(m)
        psnr = 99.0 if mse == 0 else 10.0 * math.log10(255.0 * 255.0 / mse)
        dark = sum(1 for i in range(0, len(m), 3) if m[i] + m[i + 1] + m[i + 2] < 12) / (wm * hm)
        ok = psnr >= a.min_psnr and dark <= a.max_dark
        failed += 0 if ok else 1
        print(f"MOBILE_SMOKE_COMPARE {shot} {'PASS' if ok else 'FAIL'} psnr={psnr:.1f} dark={dark:.2f}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

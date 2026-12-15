#!/usr/bin/env python3
"""Generate Dionite's opaque 1024x1024 iOS app icon with no dependencies.

The icon is authored procedurally so the repository ships no third-party art.
It uses a shattered stone ring behind a faceted amber-gold crystal shard on a
deep indigo field. Output is RGB PNG (no alpha channel), as App Store icons
require.

Usage:
    python3 scripts/generate_app_icon.py [output.png]
"""
import math
import struct
import sys
import zlib

SIZE = 1024
PIX = 2.0 / SIZE  # one pixel in normalized [-1, 1] coordinates


def clamp(value, low=0.0, high=1.0):
    return low if value < low else high if value > high else value


def smoothstep(edge0, edge1, value):
    t = clamp((value - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)


def lerp(a, b, t):
    return a + (b - a) * t


def hash01(x, y):
    n = math.sin(x * 127.1 + y * 311.7) * 43758.5453123
    return n - math.floor(n)


def write_png(path, width, height, rgb):
    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    stride = width * 3
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw.extend(rgb[y * stride:(y + 1) * stride])
    png = bytearray(b"\x89PNG\r\n\x1a\n")
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as handle:
        handle.write(png)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else (
        "platforms/ios/Dionite/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png"
    )
    width = height = SIZE
    buf = bytearray(width * height * 3)

    # ---------------------------------------------------------------- backdrop
    for j in range(height):
        y = (j + 0.5) / height * 2.0 - 1.0
        row = j * width
        for i in range(width):
            x = (i + 0.5) / width * 2.0 - 1.0
            r = math.sqrt((x * 0.88) ** 2 + ((y + 0.05) * 0.72) ** 2)
            t = smoothstep(0.0, 1.18, r)
            r0 = lerp(24.0, 5.0, t)
            g0 = lerp(27.0, 6.0, t)
            b0 = lerp(50.0, 13.0, t)

            # Cool nebula wash top-left, faint warm floor bounce.
            n = math.exp(-((x + 0.42) ** 2 * 2.4 + (y + 0.46) ** 2 * 2.4))
            r0 += 16.0 * n
            g0 += 22.0 * n
            b0 += 44.0 * n
            fl = math.exp(-((x * 1.2) ** 2 + (y - 0.72) ** 2 * 3.2))
            r0 += 52.0 * fl
            g0 += 28.0 * fl
            b0 += 8.0 * fl

            # Deterministic film grain for a rich printed/painted finish.
            grain = (hash01(x * 31.7, y * 47.3) - 0.5) * 2.4
            r0 += grain
            g0 += grain
            b0 += grain

            idx = (row + i) * 3
            buf[idx] = int(clamp(r0, 0, 255))
            buf[idx + 1] = int(clamp(g0, 0, 255))
            buf[idx + 2] = int(clamp(b0, 0, 255))

    # --------------------------------------------------- warm halo behind jewel
    for j in range(height):
        y = (j + 0.5) / height * 2.0 - 1.0
        row = j * width
        for i in range(width):
            x = (i + 0.5) / width * 2.0 - 1.0
            dist = math.sqrt((x * 1.02) ** 2 + (y * 0.82) ** 2)
            if dist > 1.05:
                continue
            halo = math.exp(-dist * 3.4) * 0.58 + math.exp(-dist * 7.0) * 0.24
            if halo < 0.004:
                continue
            idx = (row + i) * 3
            buf[idx] = int(clamp(buf[idx] + 255.0 * halo * 0.95, 0, 255))
            buf[idx + 1] = int(clamp(buf[idx + 1] + 148.0 * halo * 0.95, 0, 255))
            buf[idx + 2] = int(clamp(buf[idx + 2] + 38.0 * halo * 0.95, 0, 255))

    # --------------------------------------------------------------- mountains
    for j in range(height):
        y = (j + 0.5) / height * 2.0 - 1.0
        if y < 0.57:
            continue
        row = j * width
        for i in range(width):
            x = (i + 0.5) / width * 2.0 - 1.0
            peak = 0.195 * math.exp(-((x - 0.73) / 0.19) ** 2)
            peak += 0.145 * math.exp(-((x + 0.64) / 0.15) ** 2)
            peak += 0.085 * math.exp(-((x + 0.88) / 0.11) ** 2)
            peak += 0.070 * math.exp(-((x - 0.90) / 0.12) ** 2)
            jag = 0.022 * abs(math.sin(x * 16.5 + 0.4)) + 0.012 * abs(math.sin(x * 37.0 + 1.3))
            ridge = 0.86 - peak - jag
            d = y - ridge
            if d <= -0.006:
                continue
            depth = clamp(d / 0.19)
            mr = lerp(11.0, 4.0, depth)
            mg = lerp(13.0, 5.0, depth)
            mb = lerp(27.0, 12.0, depth)
            cover = clamp(d / PIX + 0.5)
            rim = clamp(1.0 - abs(d + 0.001) / 0.008) * 0.55
            nr = mr + 46.0 * rim
            ng = mg + 48.0 * rim
            nb = mb + 82.0 * rim
            idx = (row + i) * 3
            br, bg, bb = buf[idx], buf[idx + 1], buf[idx + 2]
            buf[idx] = int(clamp(lerp(br, nr, cover), 0, 255))
            buf[idx + 1] = int(clamp(lerp(bg, ng, cover), 0, 255))
            buf[idx + 2] = int(clamp(lerp(bb, nb, cover), 0, 255))

    def convex_sdf(px, py, points):
        best = 1e9
        count = len(points)
        for k in range(count):
            ax, ay = points[k]
            bx, by = points[(k + 1) % count]
            ex = bx - ax
            ey = by - ay
            length = math.hypot(ex, ey)
            if length < 1e-9:
                continue
            dist = (ex * (py - ay) - ey * (px - ax)) / length
            if dist < best:
                best = dist
        return best

    def draw_line(a, b, width_n, red, green, blue, strength, mode="add"):
        ax, ay = a
        bx, by = b
        dx = bx - ax
        dy = by - ay
        length2 = dx * dx + dy * dy
        if length2 < 1e-10:
            return
        pad = width_n * 1.8 + PIX * 2
        i0 = max(0, int((min(ax, bx) - pad + 1.0) / 2.0 * width))
        i1 = min(width - 1, int((max(ax, bx) + pad + 1.0) / 2.0 * width) + 1)
        j0 = max(0, int((min(ay, by) - pad + 1.0) / 2.0 * height))
        j1 = min(height - 1, int((max(ay, by) + pad + 1.0) / 2.0 * height) + 1)
        for j in range(j0, j1 + 1):
            y = (j + 0.5) / height * 2.0 - 1.0
            row = j * width
            for i in range(i0, i1 + 1):
                x = (i + 0.5) / width * 2.0 - 1.0
                t = clamp(((x - ax) * dx + (y - ay) * dy) / length2)
                qx = ax + t * dx
                qy = ay + t * dy
                dist = math.hypot(x - qx, y - qy)
                if dist > width_n + PIX * 2:
                    continue
                core = clamp((width_n * 0.5 - dist) / PIX + 0.5)
                halo = math.exp(-(dist / (width_n * 0.9)) ** 2) * 0.35
                alpha = clamp(core * strength + halo * strength)
                if alpha <= 0.002:
                    continue
                idx = (row + i) * 3
                if mode == "add":
                    buf[idx] = int(clamp(buf[idx] + red * alpha, 0, 255))
                    buf[idx + 1] = int(clamp(buf[idx + 1] + green * alpha, 0, 255))
                    buf[idx + 2] = int(clamp(buf[idx + 2] + blue * alpha, 0, 255))
                else:
                    buf[idx] = int(clamp(lerp(buf[idx], red, alpha), 0, 255))
                    buf[idx + 1] = int(clamp(lerp(buf[idx + 1], green, alpha), 0, 255))
                    buf[idx + 2] = int(clamp(lerp(buf[idx + 2], blue, alpha), 0, 255))

    # ------------------------------------------------------ shattered stone ring
    ring_segments = [
        (8.0, 80.0, 0.630),
        (100.0, 172.0, 0.642),
        (188.0, 250.0, 0.618),
        (292.0, 352.0, 0.628),
    ]
    ring_r_outer = 0.67
    ring_t = 0.062
    for j in range(height):
        y = (j + 0.5) / height * 2.0 - 1.0
        row = j * width
        for i in range(width):
            x = (i + 0.5) / width * 2.0 - 1.0
            rr = math.hypot(x, y)
            if rr < ring_r_outer - ring_t - 0.03 or rr > ring_r_outer + ring_t + 0.05:
                continue
            deg = math.degrees(math.atan2(y, x)) % 360.0
            chosen_r = None
            for a0, a1, seg_r in ring_segments:
                if a0 <= deg <= a1:
                    chosen_r = seg_r
                    break
            if chosen_r is None:
                continue
            radial = rr - chosen_r
            edge = ring_t * 0.5 - abs(radial)
            if edge < -0.006:
                continue
            cover = clamp(edge / PIX + 0.5)

            # Lit from upper-left, with warm bounce from the crystal.
            light = clamp(0.46 - (x * 0.36 + y * 0.46))
            stone_r = lerp(15.0, 58.0, light)
            stone_g = lerp(15.0, 53.0, light)
            stone_b = lerp(24.0, 60.0, light)
            # Bevel lines on both edges catch the glow.
            bevel = clamp(1.0 - abs(abs(radial) - ring_t * 0.5) / 0.0065)
            warm = math.exp(-((x * 0.9) ** 2 + (y * 0.7) ** 2) * 1.5)
            hr = bevel * (86.0 + 78.0 * light) + warm * 22.0
            hg = bevel * (68.0 + 58.0 * light) + warm * 12.0
            hb = bevel * (38.0 + 30.0 * light) + warm * 4.0
            # Engraved grooves across the stone faces.
            groove = 0.5 + 0.5 * math.sin(math.radians(deg) * 18.0 + radial * 40.0)
            gr = stone_r + hr - groove * 4.0
            gg = stone_g + hg - groove * 4.0
            gb = stone_b + hb - groove * 3.0

            idx = (row + i) * 3
            br, bg, bb = buf[idx], buf[idx + 1], buf[idx + 2]
            buf[idx] = int(clamp(lerp(br, gr, cover), 0, 255))
            buf[idx + 1] = int(clamp(lerp(bg, gg, cover), 0, 255))
            buf[idx + 2] = int(clamp(lerp(bb, gb, cover), 0, 255))

    # A few stone chips broken off around the ring gaps.
    chips = [
        [(-0.22, -0.735), (-0.13, -0.70), (-0.20, -0.655)],
        [(0.14, -0.72), (0.21, -0.675), (0.12, -0.66)],
        [(0.615, 0.12), (0.675, 0.08), (0.64, 0.20)],
        [(-0.60, 0.22), (-0.66, 0.15), (-0.56, 0.13)],
    ]
    for chip in chips:
        xs = [p[0] for p in chip]
        ys = [p[1] for p in chip]
        i0 = max(0, int((min(xs) + 1.0) / 2.0 * width) - 2)
        i1 = min(width - 1, int((max(xs) + 1.0) / 2.0 * width) + 2)
        j0 = max(0, int((min(ys) + 1.0) / 2.0 * height) - 2)
        j1 = min(height - 1, int((max(ys) + 1.0) / 2.0 * height) + 2)
        for j in range(j0, j1 + 1):
            y = (j + 0.5) / height * 2.0 - 1.0
            row = j * width
            for i in range(i0, i1 + 1):
                x = (i + 0.5) / width * 2.0 - 1.0
                d = convex_sdf(x, y, chip)
                if d <= -PIX:
                    continue
                cover = clamp(d / PIX + 0.5)
                rim = clamp(1.0 - abs(d) / 0.008) * 0.6
                cr = 24.0 + 90.0 * rim
                cg = 21.0 + 74.0 * rim
                cb = 30.0 + 42.0 * rim
                idx = (row + i) * 3
                buf[idx] = int(clamp(lerp(buf[idx], cr, cover), 0, 255))
                buf[idx + 1] = int(clamp(lerp(buf[idx + 1], cg, cover), 0, 255))
                buf[idx + 2] = int(clamp(lerp(buf[idx + 2], cb, cover), 0, 255))

    # ------------------------------------------------------- floating minor shards
    def draw_shard(poly, inner, outer_col, ridge_from, ridge_to):
        xs = [p[0] for p in poly]
        ys = [p[1] for p in poly]
        i0 = max(0, int((min(xs) + 1.0) / 2.0 * width) - 3)
        i1 = min(width - 1, int((max(xs) + 1.0) / 2.0 * width) + 3)
        j0 = max(0, int((min(ys) + 1.0) / 2.0 * height) - 3)
        j1 = min(height - 1, int((max(ys) + 1.0) / 2.0 * height) + 3)
        mx = ridge_to[0]
        my = ridge_to[1]
        for j in range(j0, j1 + 1):
            y = (j + 0.5) / height * 2.0 - 1.0
            row = j * width
            for i in range(i0, i1 + 1):
                x = (i + 0.5) / width * 2.0 - 1.0
                d = convex_sdf(x, y, poly)
                if d <= -0.004:
                    continue
                cover = clamp(d / PIX + 0.5)
                side = 0.5 + 0.5 * clamp((x - mx) * 8.0)
                t = clamp(math.hypot(x - mx, y - my) / 0.11)
                cr = lerp(inner[0], outer_col[0], t) * (0.78 + 0.30 * side)
                cg = lerp(inner[1], outer_col[1], t) * (0.78 + 0.30 * side)
                cb = lerp(inner[2], outer_col[2], t) * (0.78 + 0.30 * side)
                idx = (row + i) * 3
                buf[idx] = int(clamp(lerp(buf[idx], cr, cover), 0, 255))
                buf[idx + 1] = int(clamp(lerp(buf[idx + 1], cg, cover), 0, 255))
                buf[idx + 2] = int(clamp(lerp(buf[idx + 2], cb, cover), 0, 255))
        # Bright ridge on the minor shard.
        draw_line(ridge_from, ridge_to, 0.0055, 255, 222, 148, 0.55)

    draw_shard(
        [(-0.60, -0.34), (-0.50, -0.18), (-0.58, -0.02), (-0.66, -0.20)],
        (255, 215, 128), (132, 62, 18), (-0.60, -0.34), (-0.58, -0.02),
    )
    draw_shard(
        [(0.52, 0.26), (0.63, 0.38), (0.545, 0.55), (0.46, 0.40)],
        (255, 202, 104), (124, 58, 18), (0.52, 0.26), (0.545, 0.55),
    )

    # ------------------------------------------------------------- main crystal
    outer = [
        (0.020, -0.600),  # A top
        (0.285, -0.235),  # B upper-right
        (0.425, 0.000),   # C right
        (0.275, 0.365),   # D lower-right
        (-0.025, 0.660),  # E bottom
        (-0.290, 0.345),  # F lower-left
        (-0.385, 0.020),  # G left
        (-0.255, -0.265), # H upper-left
    ]
    mid = (0.000, -0.010)
    facet_palette = [
        ((255, 242, 186), (226, 142, 46)),  # A-B
        ((255, 231, 154), (202, 112, 34)),  # B-C
        ((255, 203, 102), (180, 88, 24)),   # C-D
        ((248, 168, 72), (146, 66, 20)),    # D-E
        ((232, 142, 52), (128, 58, 18)),    # E-F
        ((254, 190, 88), (162, 78, 24)),    # F-G
        ((255, 219, 132), (188, 100, 30)),  # G-H
        ((255, 234, 164), (206, 118, 38)),  # H-A
    ]

    def facet_gradient(pair_index, x, y):
        inner, outcol = facet_palette[pair_index]
        va = outer[pair_index]
        vb = outer[(pair_index + 1) % len(outer)]
        max_d = max(math.hypot(va[0] - mid[0], va[1] - mid[1]),
                    math.hypot(vb[0] - mid[0], vb[1] - mid[1]))
        d = math.hypot(x - mid[0], y - mid[1])
        t = clamp(d / max_d) ** 1.25
        red = lerp(inner[0], outcol[0], t)
        green = lerp(inner[1], outcol[1], t)
        blue = lerp(inner[2], outcol[2], t)
        # Slight horizontal sheen across each facet.
        sheen = 0.06 * math.sin((x * 4.0 + y * 3.0) * 3.0 + pair_index)
        return red * (1.0 + sheen), green * (1.0 + sheen), blue * (1.0 + sheen)

    # Outer aura hugging the jewel. This lets the ring glow near the shard.
    xs = [p[0] for p in outer]
    ys = [p[1] for p in outer]
    i0 = max(0, int((min(xs) - 0.08 + 1.0) / 2.0 * width))
    i1 = min(width - 1, int((max(xs) + 0.08 + 1.0) / 2.0 * width))
    j0 = max(0, int((min(ys) - 0.08 + 1.0) / 2.0 * height))
    j1 = min(height - 1, int((max(ys) + 0.08 + 1.0) / 2.0 * height))
    for j in range(j0, j1 + 1):
        y = (j + 0.5) / height * 2.0 - 1.0
        row = j * width
        for i in range(i0, i1 + 1):
            x = (i + 0.5) / width * 2.0 - 1.0
            d = convex_sdf(x, y, outer)
            if d < -0.01 or d > 0.075:
                continue
            glow = max(0.0, 1.0 - max(d, 0.0) / 0.075)
            glow = glow * glow * 0.42
            idx = (row + i) * 3
            buf[idx] = int(clamp(buf[idx] + 255.0 * glow, 0, 255))
            buf[idx + 1] = int(clamp(buf[idx + 1] + 150.0 * glow, 0, 255))
            buf[idx + 2] = int(clamp(buf[idx + 2] + 42.0 * glow, 0, 255))

    for k in range(len(outer)):
        tri = [mid, outer[k], outer[(k + 1) % len(outer)]]
        txs = [p[0] for p in tri]
        tys = [p[1] for p in tri]
        ti0 = max(0, int((min(txs) + 1.0) / 2.0 * width) - 2)
        ti1 = min(width - 1, int((max(txs) + 1.0) / 2.0 * width) + 2)
        tj0 = max(0, int((min(tys) + 1.0) / 2.0 * height) - 2)
        tj1 = min(height - 1, int((max(tys) + 1.0) / 2.0 * height) + 2)
        for j in range(tj0, tj1 + 1):
            y = (j + 0.5) / height * 2.0 - 1.0
            row = j * width
            for i in range(ti0, ti1 + 1):
                x = (i + 0.5) / width * 2.0 - 1.0
                d = convex_sdf(x, y, tri)
                if d <= -PIX:
                    continue
                cover = clamp(d / PIX + 0.5)
                fr, fg, fb = facet_gradient(k, x, y)
                # Thin dark crease near each facet's cut edge.
                crease = clamp(1.0 - abs(d + PIX * 1.5) / (PIX * 2.2)) * 0.28
                fr *= 1.0 - crease
                fg *= 1.0 - crease
                fb *= 1.0 - crease
                idx = (row + i) * 3
                buf[idx] = int(clamp(lerp(buf[idx], fr, cover), 0, 255))
                buf[idx + 1] = int(clamp(lerp(buf[idx + 1], fg, cover), 0, 255))
                buf[idx + 2] = int(clamp(lerp(buf[idx + 2], fb, cover), 0, 255))

    # Facet ridge lines from the bright centre to every outer vertex.
    for k, vertex in enumerate(outer):
        draw_line(mid, vertex, 0.0085, 255, 232, 170, 0.38)
    # Stronger cut outline: lit on the upper-left, deep bronze on the lower-right.
    for k in range(len(outer)):
        a = outer[k]
        b = outer[(k + 1) % len(outer)]
        mx = (a[0] + b[0]) * 0.5
        my = (a[1] + b[1]) * 0.5
        lit = clamp(0.58 - (mx * 0.55 + my * 0.72))
        if lit > 0.34:
            draw_line(a, b, 0.012, 255, 237, 186, 0.55 * lit + 0.16)
        else:
            draw_line(a, b, 0.012, 46, 22, 8, 0.62, mode="blend")
            draw_line(a, b, 0.004, 255, 214, 140, 0.24)

    # Inner fire at the heart of the jewel.
    for j in range(height):
        y = (j + 0.5) / height * 2.0 - 1.0
        if abs(y - mid[1]) > 0.20:
            continue
        row = j * width
        for i in range(width):
            x = (i + 0.5) / width * 2.0 - 1.0
            if abs(x - mid[0]) > 0.16:
                continue
            d2 = (x - mid[0]) ** 2 * 1.5 + (y - mid[1]) ** 2
            core = math.exp(-d2 / 0.011) * 0.46 + math.exp(-d2 / 0.0018) * 0.52
            if core < 0.003:
                continue
            idx = (row + i) * 3
            buf[idx] = int(clamp(buf[idx] + 255.0 * core, 0, 255))
            buf[idx + 1] = int(clamp(buf[idx + 1] + 228.0 * core, 0, 255))
            buf[idx + 2] = int(clamp(buf[idx + 2] + 164.0 * core, 0, 255))

    # ------------------------------------------------------------ embers + stars
    ember_seed = 1701
    for index in range(38):
        # Deterministic LCG, kept local so the output never drifts.
        ember_seed = (1103515245 * ember_seed + 12345) & 0x7FFFFFFF
        u = (ember_seed % 10000) / 10000.0
        ember_seed = (1103515245 * ember_seed + 12345) & 0x7FFFFFFF
        v = (ember_seed % 10000) / 10000.0
        ember_seed = (1103515245 * ember_seed + 12345) & 0x7FFFFFFF
        size_s = (ember_seed % 10000) / 10000.0
        ex = -0.86 + u * 1.72
        ey = -0.86 + v * 1.36
        if abs(ex) < 0.30 and -0.62 < ey < 0.68:
            ex += 0.55 if ex >= 0 else -0.55
        radius = 0.006 + size_s * 0.010
        intensity = 0.42 + size_s * 0.5
        ii0 = max(0, int((ex - radius * 4 + 1.0) / 2.0 * width) - 1)
        ii1 = min(width - 1, int((ex + radius * 4 + 1.0) / 2.0 * width) + 1)
        jj0 = max(0, int((ey - radius * 4 + 1.0) / 2.0 * height) - 1)
        jj1 = min(height - 1, int((ey + radius * 4 + 1.0) / 2.0 * height) + 1)
        for j in range(jj0, jj1 + 1):
            y = (j + 0.5) / height * 2.0 - 1.0
            row = j * width
            for i in range(ii0, ii1 + 1):
                x = (i + 0.5) / width * 2.0 - 1.0
                d = math.hypot(x - ex, y - ey)
                if d > radius * 4:
                    continue
                d2 = (x - ex) ** 2 + (y - ey) ** 2
                core = math.exp(-d2 / (radius * radius * 0.35))
                halo = math.exp(-d2 / (radius * radius * 3.0)) * 0.5
                alpha = clamp((core + halo) * intensity)
                idx = (row + i) * 3
                buf[idx] = int(clamp(buf[idx] + 255.0 * alpha, 0, 255))
                buf[idx + 1] = int(clamp(buf[idx + 1] + 176.0 * alpha, 0, 255))
                buf[idx + 2] = int(clamp(buf[idx + 2] + 62.0 * alpha, 0, 255))

    def star(cx, cy, long_r, short_r, strength):
        i0 = max(0, int((cx - long_r + 1.0) / 2.0 * width) - 1)
        i1 = min(width - 1, int((cx + long_r + 1.0) / 2.0 * width) + 1)
        j0 = max(0, int((cy - long_r + 1.0) / 2.0 * height) - 1)
        j1 = min(height - 1, int((cy + long_r + 1.0) / 2.0 * height) + 1)
        for j in range(j0, j1 + 1):
            y = (j + 0.5) / height * 2.0 - 1.0
            row = j * width
            for i in range(i0, i1 + 1):
                x = (i + 0.5) / width * 2.0 - 1.0
                dx = abs(x - cx)
                dy = abs(y - cy)
                if dx > long_r or dy > long_r:
                    continue
                horizontal = math.exp(-dx / long_r * 4.0) * math.exp(-(dy / short_r) ** 2)
                vertical = math.exp(-dy / long_r * 4.0) * math.exp(-(dx / short_r) ** 2)
                glint = math.exp(-((dx * dx + dy * dy) / (short_r * short_r * 1.3)))
                alpha = clamp((horizontal + vertical) * strength + glint * strength * 1.1)
                if alpha < 0.003:
                    continue
                idx = (row + i) * 3
                buf[idx] = int(clamp(buf[idx] + 255.0 * alpha, 0, 255))
                buf[idx + 1] = int(clamp(buf[idx + 1] + 242.0 * alpha, 0, 255))
                buf[idx + 2] = int(clamp(buf[idx + 2] + 200.0 * alpha, 0, 255))

    star(0.325, -0.395, 0.105, 0.012, 0.62)
    star(-0.335, 0.305, 0.075, 0.009, 0.46)
    star(-0.570, -0.385, 0.052, 0.007, 0.36)

    # ------------------------------------------------------------------ vignette
    for j in range(height):
        y = (j + 0.5) / height * 2.0 - 1.0
        row = j * width
        for i in range(width):
            x = (i + 0.5) / width * 2.0 - 1.0
            r = math.sqrt((x * 0.82) ** 2 + (y * 0.82) ** 2)
            vig = 1.0 - 0.48 * smoothstep(0.58, 1.18, r)
            idx = (row + i) * 3
            buf[idx] = int(clamp(buf[idx] * vig, 0, 255))
            buf[idx + 1] = int(clamp(buf[idx + 1] * vig, 0, 255))
            buf[idx + 2] = int(clamp(buf[idx + 2] * vig, 0, 255))

    write_png(out, width, height, buf)
    print(f"wrote {out} ({width}x{height} RGB, no alpha)")


if __name__ == "__main__":
    main()

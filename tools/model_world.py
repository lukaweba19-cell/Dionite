"""Props, resource nodes, gems, buildings, vehicles, ships and creatures."""
import math

from model_builders import _hash, _rnd, _flip
from model_kit import (MAT_BARK, MAT_FABRIC, MAT_LEATHER, MAT_LEAVES, MAT_METAL,
                       MAT_NONE, MAT_ROCK, MAT_WOOD, Part, hex_rgb, make_box,
                       make_cone, make_cyl, make_gem, make_sphere, merge, shade,
                       transform)


def _main(part):
    return [part]


# ---------------------------------------------------------------------------
# World props (keys: prop:<id>)
# ---------------------------------------------------------------------------

PROP_IDS = ["boulder", "crystal_cluster", "pine", "pillar", "crate", "glowcap",
            "ruin_wall", "obelisk", "shrine", "banner", "chest", "brazier",
            "portal", "gold_coin", "loot_bundle",
            # Opening slice: starting camp, path, digging and Oakhaven town props.
            "camp_tent", "camp_crate", "signpost", "training_dummy", "path_marker",
            "dig_mound", "dig_hole", "town_gate", "town_well", "town_lantern",
            # World dressing: foliage, rocks, fences, storage and lantern posts.
            "grass_tuft", "flowers", "bush", "tree_oak", "tree_birch", "rock_small",
            "fence", "barrel", "crate_stack", "lantern_post"]


def build_prop(kind):
    part = Part("main", "main")
    if kind == "pine":
        trunk = (0.42, 0.30, 0.20)
        leaf = (0.16, 0.40, 0.22)
        # Tapered bark trunk with root flare, knots and layered branch skirts.
        part.place(make_cyl(0.20, 0.10, 1.55, seg=10, color=trunk, mat=MAT_BARK),
                   offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.30, 0.18, 0.22, seg=10, color=shade(trunk, 0.85), mat=MAT_BARK),
                   offset=(0.0, 0.0, 0.0))
        for k in range(5):
            a = k / 5.0 * math.tau
            part.place(make_cone(0.075, 0.26, seg=5, color=shade(trunk, 0.8), mat=MAT_BARK),
                       offset=(math.cos(a) * 0.22, 0.05, math.sin(a) * 0.22),
                       rot=(math.sin(a) * 0.9, 0.0, -math.cos(a) * 0.9))
        part.place(make_sphere(0.055, seg=7, rings=4, color=shade(trunk, 0.72), mat=MAT_BARK),
                   offset=(0.10, 0.55, 0.06))
        for k in range(7):
            a = k / 7.0 * math.tau
            part.place(make_cone(0.50 + 0.05 * (k % 2), 0.70, seg=7,
                                 color=shade(leaf, 0.82 + 0.12 * (k % 3)), mat=MAT_LEAVES),
                       offset=(math.cos(a) * 0.46, 1.35 + 0.10 * (k % 2), math.sin(a) * 0.46),
                       rot=(math.sin(a) * 0.75, 0.0, -math.cos(a) * 0.75))
        part.place(make_cone(0.72, 1.05, seg=11, color=leaf, mat=MAT_LEAVES),
                   offset=(0.0, 1.30, 0.0))
        part.place(make_cone(0.55, 0.96, seg=11, color=shade(leaf, 0.86), mat=MAT_LEAVES),
                   offset=(0.0, 1.98, 0.0))
        part.place(make_cone(0.40, 0.88, seg=10, color=shade(leaf, 1.08), mat=MAT_LEAVES),
                   offset=(0.0, 2.58, 0.0))
        part.place(make_cone(0.22, 0.55, seg=8, color=shade(leaf, 1.16), mat=MAT_LEAVES),
                   offset=(0.0, 3.22, 0.0))
        for k in range(4):
            part.place(make_cone(0.05, 0.26, seg=5, color=(0.55, 0.38, 0.20), mat=MAT_BARK),
                       offset=(math.cos(k * 1.57) * 0.11, 2.42 - 0.28 * k, math.sin(k * 1.57) * 0.11))
    elif kind == "boulder":
        rock = (0.44, 0.43, 0.44)
        part.place(make_sphere(0.50, seg=12, rings=8, color=rock, mat=MAT_ROCK),
                   offset=(0.0, 0.32, 0.0), scale=(1.0, 0.78, 0.90))
        part.place(make_sphere(0.30, seg=10, rings=6, color=shade(rock, 0.86), mat=MAT_ROCK),
                   offset=(0.38, 0.06, 0.14), scale=(1.0, 0.82, 0.95))
        part.place(make_sphere(0.24, seg=10, rings=6, color=shade(rock, 1.1), mat=MAT_ROCK),
                   offset=(-0.32, 0.04, -0.18), scale=(1.0, 0.85, 0.9))
        part.place(make_sphere(0.16, seg=9, rings=5, color=shade(rock, 0.92), mat=MAT_ROCK),
                   offset=(0.10, 0.60, -0.14), scale=(0.9, 0.7, 0.85))
        part.place(make_sphere(0.20, seg=9, rings=5, color=shade(rock, 1.05), mat=MAT_ROCK),
                   offset=(-0.12, 0.52, 0.30), scale=(1.0, 0.55, 0.8))
        for k in range(4):
            a = 0.7 + k * 1.3
            part.place(make_sphere(0.15 + 0.03 * (k % 2), seg=8, rings=4,
                                   color=shade((0.24, 0.36, 0.18), 0.85 + 0.15 * (k % 3)),
                                   mat=MAT_LEAVES),
                       offset=(math.cos(a) * 0.34, 0.50 + 0.05 * (k % 2), math.sin(a) * 0.30),
                       scale=(1.0, 0.42, 0.9))
    elif kind == "grass_tuft":
        base_cols = [(0.30, 0.52, 0.20), (0.38, 0.60, 0.22), (0.24, 0.44, 0.18),
                     (0.44, 0.58, 0.24), (0.33, 0.48, 0.16)]
        for k in range(11):
            a = k / 11.0 * math.tau + 0.4 * (k % 3)
            r = 0.06 + 0.14 * ((k * 7) % 5) / 5.0
            hh = 0.26 + 0.22 * ((k * 3) % 4) / 4.0
            part.place(make_cone(0.036 + 0.012 * (k % 3), hh, seg=5,
                                 color=shade(base_cols[k % 5], 0.9 + 0.08 * (k % 4)),
                                 mat=MAT_LEAVES),
                       offset=(math.cos(a) * r, 0.0, math.sin(a) * r),
                       rot=(math.sin(a) * 0.42, a, -math.cos(a) * 0.42))
    elif kind == "flowers":
        for k in range(5):
            a = k / 5.0 * math.tau + 0.3
            r = 0.07 + 0.10 * (k % 2)
            hh = 0.28 + 0.14 * (k % 3)
            col = [(0.95, 0.80, 0.30), (0.94, 0.54, 0.62), (0.86, 0.88, 0.98),
                   (0.96, 0.62, 0.28)][k % 4]
            part.place(make_cyl(0.014, 0.011, hh, seg=5, color=(0.30, 0.50, 0.20), mat=MAT_LEAVES),
                       offset=(math.cos(a) * r, 0.0, math.sin(a) * r))
            part.place(make_sphere(0.055, seg=7, rings=4, color=col, mat=MAT_NONE),
                       offset=(math.cos(a) * r, hh + 0.02, math.sin(a) * r),
                       scale=(1.0, 0.45, 1.0))
            part.place(make_sphere(0.026, seg=6, rings=4, color=(0.98, 0.86, 0.36), mat=MAT_NONE),
                       offset=(math.cos(a) * r, hh + 0.05, math.sin(a) * r))
        for k in range(4):
            a = k * 1.57 + 0.8
            part.place(make_sphere(0.07, seg=7, rings=4, color=(0.28, 0.48, 0.20), mat=MAT_LEAVES),
                       offset=(math.cos(a) * 0.18, 0.06, math.sin(a) * 0.18), scale=(1.0, 0.35, 1.0))
    elif kind == "bush":
        leaf = (0.22, 0.44, 0.20)
        for k in range(7):
            a = k / 7.0 * math.tau
            r = 0.20 + 0.10 * ((k * 5) % 3) / 2.0
            hh = 0.36 + 0.16 * (k % 3)
            part.place(make_sphere(0.32 + 0.05 * (k % 2), seg=10, rings=6,
                                   color=shade(leaf, 0.84 + 0.10 * (k % 3)), mat=MAT_LEAVES),
                       offset=(math.cos(a) * r, hh, math.sin(a) * r), scale=(1.0, 0.82, 1.0))
        part.place(make_sphere(0.38, seg=10, rings=6, color=shade(leaf, 1.06), mat=MAT_LEAVES),
                   offset=(0.0, 0.60, 0.0), scale=(1.0, 0.78, 1.0))
        for k in range(4):
            a = k * 1.57 + 0.5
            part.place(make_cyl(0.045, 0.03, 0.42, seg=7, color=(0.36, 0.26, 0.16), mat=MAT_BARK),
                       offset=(math.cos(a) * 0.14, 0.0, math.sin(a) * 0.14),
                       rot=(math.sin(a) * 0.35, 0.0, -math.cos(a) * 0.35))
        for k in range(5):
            a = k * 1.26
            part.place(make_sphere(0.045, seg=6, rings=4, color=(0.80, 0.22, 0.24), mat=MAT_NONE),
                       offset=(math.cos(a) * 0.36, 0.52 + 0.08 * (k % 2), math.sin(a) * 0.34))
    elif kind == "tree_oak":
        bark = (0.36, 0.27, 0.19)
        leaf = (0.22, 0.46, 0.20)
        part.place(make_cyl(0.34, 0.20, 2.05, seg=11, color=bark, mat=MAT_BARK),
                   offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.52, 0.30, 0.34, seg=11, color=shade(bark, 0.86), mat=MAT_BARK),
                   offset=(0.0, 0.0, 0.0))
        for k in range(6):
            a = k / 6.0 * math.tau
            part.place(make_cone(0.11, 0.42, seg=6, color=shade(bark, 0.8), mat=MAT_BARK),
                       offset=(math.cos(a) * 0.40, 0.06, math.sin(a) * 0.40),
                       rot=(math.sin(a) * 1.0, 0.0, -math.cos(a) * 1.0))
        for k in range(4):
            a = k / 4.0 * math.tau + 0.4
            part.place(make_cyl(0.12, 0.06, 1.25, seg=8, color=bark, mat=MAT_BARK),
                       offset=(math.cos(a) * 0.22, 1.62, math.sin(a) * 0.22),
                       rot=(math.sin(a) * 0.72, 0.0, -math.cos(a) * 0.72))
            part.place(make_sphere(0.62 + 0.08 * (k % 2), seg=12, rings=7,
                                   color=shade(leaf, 0.86 + 0.10 * (k % 3)), mat=MAT_LEAVES),
                       offset=(math.cos(a) * 0.98, 2.72 + 0.16 * (k % 2), math.sin(a) * 0.98),
                       scale=(1.0, 0.80, 1.0))
            part.place(make_sphere(0.42, seg=10, rings=6, color=shade(leaf, 1.10), mat=MAT_LEAVES),
                       offset=(math.cos(a) * 0.48, 2.42, math.sin(a) * 0.48), scale=(1.05, 0.8, 1.0))
        part.place(make_sphere(0.92, seg=14, rings=8, color=leaf, mat=MAT_LEAVES),
                   offset=(0.0, 3.32, 0.0), scale=(1.0, 0.80, 1.0))
        part.place(make_sphere(0.60, seg=12, rings=7, color=shade(leaf, 1.12), mat=MAT_LEAVES),
                   offset=(0.28, 3.78, -0.14), scale=(1.0, 0.78, 1.0))
    elif kind == "tree_birch":
        bark = (0.84, 0.82, 0.76)
        leaf = (0.42, 0.62, 0.24)
        part.place(make_cyl(0.17, 0.085, 3.10, seg=10, color=bark, mat=MAT_BARK),
                   offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.26, 0.16, 0.20, seg=10, color=shade(bark, 0.86), mat=MAT_BARK),
                   offset=(0.0, 0.0, 0.0))
        for k in range(7):
            a = k * 2.2
            yy = 0.40 + 0.36 * k
            part.place(make_box((0.11, 0.045, 0.03), color=(0.20, 0.18, 0.16), mat=MAT_BARK),
                       offset=(math.cos(a) * 0.125, yy, math.sin(a) * 0.125), rot=(0.0, -a + 1.57, 0.08))
        for k in range(5):
            a = k / 5.0 * math.tau + 0.6
            yy = 2.15 + 0.24 * k
            part.place(make_cyl(0.065, 0.03, 1.05, seg=7, color=shade(bark, 0.92), mat=MAT_BARK),
                       offset=(math.cos(a) * 0.10, yy, math.sin(a) * 0.10),
                       rot=(math.sin(a) * 0.85, 0.0, -math.cos(a) * 0.85))
            part.place(make_sphere(0.44 + 0.06 * (k % 2), seg=10, rings=6,
                                   color=shade(leaf, 0.88 + 0.10 * (k % 3)), mat=MAT_LEAVES),
                       offset=(math.cos(a) * 0.78, yy + 0.74, math.sin(a) * 0.78),
                       scale=(1.0, 0.82, 1.0))
        part.place(make_sphere(0.62, seg=12, rings=7, color=shade(leaf, 1.05), mat=MAT_LEAVES),
                   offset=(0.0, 3.62, 0.0), scale=(1.0, 0.82, 1.0))
        part.place(make_sphere(0.40, seg=10, rings=6, color=shade(leaf, 1.16), mat=MAT_LEAVES),
                   offset=(-0.14, 4.10, 0.12), scale=(1.0, 0.85, 1.0))
    elif kind == "rock_small":
        rock = (0.46, 0.45, 0.46)
        part.place(make_sphere(0.30, seg=10, rings=6, color=rock, mat=MAT_ROCK),
                   offset=(0.0, 0.16, 0.0), scale=(1.05, 0.70, 0.92))
        part.place(make_sphere(0.19, seg=9, rings=5, color=shade(rock, 0.86), mat=MAT_ROCK),
                   offset=(0.26, 0.08, 0.10), scale=(1.0, 0.72, 0.95))
        part.place(make_sphere(0.15, seg=9, rings=5, color=shade(rock, 1.10), mat=MAT_ROCK),
                   offset=(-0.22, 0.06, -0.12), scale=(1.0, 0.76, 0.9))
        part.place(make_box((0.12, 0.16, 0.10), color=shade(rock, 0.92), mat=MAT_ROCK),
                   offset=(0.06, 0.30, -0.06), rot=(0.2, 0.5, 0.15))
        part.place(make_sphere(0.16, seg=8, rings=4, color=(0.26, 0.38, 0.18), mat=MAT_LEAVES),
                   offset=(-0.10, 0.26, 0.12), scale=(1.0, 0.35, 0.9))
    elif kind == "fence":
        wood = (0.48, 0.35, 0.22)
        for sx in (-1.0, 0.0, 1.0):
            part.place(make_box((0.13, 1.02, 0.13), color=shade(wood, 0.94 + 0.04 * (sx > 0)),
                                mat=MAT_WOOD),
                       offset=(sx * 1.05, 0.51, 0.0))
            part.place(make_cone(0.10, 0.13, seg=4, color=shade(wood, 0.82), mat=MAT_WOOD),
                       offset=(sx * 1.05, 1.02, 0.0), rot=(0.0, 0.785, 0.0))
        for yy in (0.34, 0.74):
            part.place(make_box((2.24, 0.11, 0.06), color=wood, mat=MAT_WOOD),
                       offset=(0.0, yy, 0.085))
            part.place(make_box((2.24, 0.11, 0.06), color=shade(wood, 0.90), mat=MAT_WOOD),
                       offset=(0.0, yy, -0.085))
        part.place(make_box((0.06, 0.16, 0.20), color=(0.24, 0.22, 0.20), mat=MAT_METAL),
                   offset=(-1.05, 0.74, 0.0))
        part.place(make_box((0.06, 0.16, 0.20), color=(0.24, 0.22, 0.20), mat=MAT_METAL),
                   offset=(1.05, 0.74, 0.0))
    elif kind == "barrel":
        wood = (0.46, 0.32, 0.19)
        part.place(make_cyl(0.34, 0.30, 0.86, seg=14, color=wood, mat=MAT_WOOD),
                   offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.40, 0.36, 0.30, seg=14, color=shade(wood, 1.06), mat=MAT_WOOD),
                   offset=(0.0, 0.27, 0.0))
        part.place(make_cyl(0.36, 0.40, 0.30, seg=14, color=shade(wood, 0.94), mat=MAT_WOOD),
                   offset=(0.0, 0.56, 0.0))
        for yy in (0.08, 0.40, 0.77):
            part.place(make_cyl(0.375, 0.375, 0.06, seg=14, color=(0.27, 0.26, 0.27),
                                mat=MAT_METAL),
                       offset=(0.0, yy, 0.0))
        part.place(make_cyl(0.295, 0.295, 0.035, seg=14, color=shade(wood, 0.82), mat=MAT_WOOD),
                   offset=(0.0, 0.855, 0.0))
        part.place(make_sphere(0.045, seg=7, rings=4, color=(0.24, 0.23, 0.24), mat=MAT_METAL),
                   offset=(0.37, 0.48, 0.08))
    elif kind == "crate_stack":
        wood = (0.52, 0.39, 0.24)
        for i, (cx, cy, cz, rot) in enumerate([(0.0, 0.0, 0.0, 0.0),
                                               (0.88, 0.0, 0.26, 0.34),
                                               (0.28, 0.98, 0.10, -0.22)]):
            s = 0.86 if i < 2 else 0.62
            basec = shade(wood, 0.94 + 0.08 * (i % 2))
            part.place(make_box((s, s, s), color=basec, mat=MAT_WOOD),
                       offset=(cx, cy + s * 0.5, cz), rot=(0.0, rot, 0.0))
            for e in (-1.0, 1.0):
                part.place(make_box((s * 1.04, 0.09, s * 1.04), color=shade(basec, 0.74),
                                    mat=MAT_WOOD),
                           offset=(cx, cy + s * 0.5 + e * (s * 0.5 - 0.06), cz),
                           rot=(0.0, rot, 0.0))
                part.place(make_box((0.09, s * 1.02, s * 1.04), color=shade(basec, 0.80),
                                    mat=MAT_WOOD),
                           offset=(cx + e * (s * 0.5 - 0.05) * math.cos(rot),
                                   cy + s * 0.5,
                                   cz - e * (s * 0.5 - 0.05) * math.sin(rot)),
                           rot=(0.0, rot, 0.0))
            part.place(make_box((s * 1.03, 0.05, 0.03), color=(0.28, 0.27, 0.28), mat=MAT_METAL),
                       offset=(cx, cy + s * 0.5, cz + s * 0.51 * math.cos(rot)),
                       rot=(0.0, rot, 0.0))
    elif kind == "lantern_post":
        wood = (0.38, 0.28, 0.19)
        part.place(make_cyl(0.16, 0.11, 0.24, seg=9, color=shade(wood, 0.82), mat=MAT_WOOD),
                   offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.085, 0.07, 2.55, seg=9, color=wood, mat=MAT_WOOD),
                   offset=(0.0, 0.0, 0.0))
        part.place(make_box((0.72, 0.09, 0.09), color=shade(wood, 0.9), mat=MAT_WOOD),
                   offset=(0.32, 2.42, 0.0))
        part.place(make_cone(0.075, 0.26, seg=6, color=shade(wood, 0.8), mat=MAT_WOOD),
                   offset=(0.30, 2.36, 0.0), rot=(0.0, 0.0, 1.35))
        part.place(make_cyl(0.018, 0.018, 0.16, seg=6, color=(0.22, 0.22, 0.24), mat=MAT_METAL),
                   offset=(0.60, 2.26, 0.0))
        part.place(make_cone(0.14, 0.12, seg=8, color=(0.24, 0.23, 0.24), mat=MAT_METAL),
                   offset=(0.60, 2.28, 0.0))
        part.place(make_cyl(0.105, 0.105, 0.22, seg=8, color=(1.0, 0.78, 0.42), emissive=1.0,
                            mat=MAT_NONE),
                   offset=(0.60, 1.96, 0.0))
        for a in range(4):
            ang = a * 1.5708
            part.place(make_box((0.028, 0.24, 0.028), color=(0.22, 0.21, 0.22), mat=MAT_METAL),
                       offset=(0.60 + math.cos(ang) * 0.10, 2.08, math.sin(ang) * 0.10))
        part.place(make_cyl(0.13, 0.13, 0.05, seg=8, color=(0.24, 0.23, 0.24), mat=MAT_METAL),
                   offset=(0.60, 1.92, 0.0))
        part.place(make_cone(0.05, 0.16, seg=6, color=(0.24, 0.23, 0.24), mat=MAT_METAL),
                   offset=(0.60, 1.80, 0.0), rot=(math.pi, 0.0, 0.0))
        part.place(make_cyl(0.10, 0.10, 0.04, seg=9, color=(0.26, 0.26, 0.28), mat=MAT_METAL),
                   offset=(0.0, 0.26, 0.0))
    elif kind == "crystal_cluster":
        col = (0.35, 0.78, 0.98)
        for i, (x, z, r, h, tilt) in enumerate([
                (0.0, 0.0, 0.17, 1.30, 0.0), (0.24, 0.12, 0.12, 0.86, 0.28),
                (-0.22, 0.10, 0.11, 0.72, -0.30), (0.06, -0.22, 0.10, 0.62, 0.16)]):
            part.place(make_gem(r, h, shade(col, 0.85 + 0.1 * i), emissive=0.5, seg=6),
                       offset=(x, h * 0.45, z), rot=(tilt, i * 0.9, tilt * 0.6))
        part.place(make_cyl(0.36, 0.26, 0.14, seg=7, color=(0.28, 0.3, 0.38)), offset=(0.0, 0.0, 0.0))
    elif kind == "glowcap":
        stem = (0.84, 0.80, 0.68)
        cap = (0.36, 0.86, 0.80)
        part.place(make_cyl(0.075, 0.055, 0.46, seg=7, color=stem), offset=(0.0, 0.0, 0.0))
        part.place(make_sphere(0.30, seg=10, rings=5, color=cap, emissive=0.55),
                   offset=(0.0, 0.48, 0.0), scale=(1.0, 0.55, 1.0))
        part.place(make_sphere(0.05, seg=5, rings=3, color=(0.9, 1.0, 0.95), emissive=0.8),
                   offset=(0.12, 0.60, 0.06))
        part.place(make_cyl(0.045, 0.032, 0.24, seg=6, color=stem), offset=(0.24, 0.0, 0.12))
        part.place(make_sphere(0.15, seg=8, rings=4, color=shade(cap, 0.86), emissive=0.5),
                   offset=(0.24, 0.25, 0.12), scale=(1.0, 0.58, 1.0))
    elif kind == "pillar":
        stone = (0.58, 0.55, 0.50)
        part.place(make_box((0.92, 0.22, 0.92), color=shade(stone, 0.82)), offset=(0.0, 0.11, 0.0))
        part.place(make_cyl(0.36, 0.31, 1.54, seg=10, color=stone), offset=(0.0, 0.20, 0.0))
        for k in range(4):
            a = k / 4.0 * math.tau + 0.4
            part.place(make_cyl(0.045, 0.045, 1.46, seg=5, color=shade(stone, 0.86)),
                       offset=(math.cos(a) * 0.31, 0.24, math.sin(a) * 0.31))
        part.place(make_box((0.88, 0.24, 0.88), color=shade(stone, 1.08)), offset=(0.0, 1.86, 0.0))
        part.place(make_box((0.96, 0.08, 0.96), color=shade(stone, 0.92)), offset=(0.0, 2.02, 0.0))
        part.place(make_box((0.24, 0.30, 0.02), color=(0.42, 0.62, 0.30)), offset=(0.16, 1.10, 0.35))
    elif kind == "crate":
        wood = (0.48, 0.33, 0.18)
        part.place(make_box((0.80, 0.78, 0.80), color=wood), offset=(0.0, 0.39, 0.0))
        for x in (-0.33, 0.33):
            part.place(make_box((0.10, 0.82, 0.84), color=shade(wood, 0.66)), offset=(x, 0.39, 0.0))
        for y in (0.06, 0.72):
            part.place(make_box((0.84, 0.09, 0.84), color=(0.56, 0.56, 0.6)), offset=(0.0, y, 0.0))
        part.place(make_box((0.9, 0.08, 0.9), color=shade(wood, 1.14)), offset=(0.0, 0.80, 0.0))
        part.place(make_box((0.16, 0.16, 0.04), color=(0.8, 0.68, 0.3)), offset=(0.0, 0.45, 0.41))
    elif kind == "ruin_wall":
        stone = (0.46, 0.44, 0.42)
        part.place(make_box((1.25, 1.22, 0.34), color=stone), offset=(0.0, 0.61, 0.0))
        part.place(make_box((0.52, 1.68, 0.34), color=shade(stone, 0.90)), offset=(0.70, 0.84, 0.02))
        part.place(make_box((0.46, 0.76, 0.34), color=shade(stone, 1.08)), offset=(-0.62, 0.38, -0.02))
        part.place(make_box((0.64, 0.18, 0.42), color=shade(stone, 0.82)), offset=(-0.20, 1.31, 0.0))
        for i, (x, y) in enumerate([(-0.3, 0.32), (0.25, 0.86), (0.66, 0.4), (-0.56, 1.04)]):
            part.place(make_box((0.22, 0.16, 0.37), color=shade(stone, 1.12 if i % 2 else 0.9)),
                       offset=(x, y, 0.0))
        part.place(make_box((0.38, 0.22, 0.36), color=(0.28, 0.40, 0.24)), offset=(0.25, 1.74, 0.0))
    elif kind == "obelisk":
        stone = (0.16, 0.18, 0.28)
        glow = (0.62, 0.42, 1.0)
        part.place(make_box((0.66, 0.28, 0.66), color=shade(stone, 0.8)), offset=(0.0, 0.14, 0.0))
        part.place(make_cyl(0.25, 0.14, 1.46, seg=4, color=stone), offset=(0.0, 0.28, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_cone(0.16, 0.44, seg=4, color=shade(stone, 1.2)), offset=(0.0, 1.74, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        for y in (0.62, 0.98, 1.34):
            part.place(make_box((0.10, 0.20, 0.02), color=glow, emissive=0.9),
                       offset=(0.0, y, 0.205), rot=(0.0, 0.0, 0.0))
        part.place(make_box((0.38, 0.05, 0.38), color=glow, emissive=0.5), offset=(0.0, 0.10, 0.0))
    elif kind == "shrine":
        stone = (0.54, 0.52, 0.47)
        gold = (0.85, 0.68, 0.30)
        part.place(make_box((2.0, 0.24, 1.30), color=shade(stone, 0.86)), offset=(0.0, 0.12, 0.0))
        part.place(make_box((1.5, 0.14, 0.95), color=shade(stone, 1.06)), offset=(0.0, 0.31, 0.0))
        for x in (-0.74, 0.74):
            part.place(make_cyl(0.17, 0.145, 1.48, seg=9, color=stone), offset=(x, 0.24, 0.0))
            part.place(make_box((0.42, 0.12, 0.42), color=shade(stone, 0.8)), offset=(x, 0.30, 0.0))
            part.place(make_box((0.42, 0.12, 0.42), color=shade(stone, 1.08)), offset=(x, 1.66, 0.0))
        part.place(make_box((2.05, 0.26, 1.35), color=stone), offset=(0.0, 1.84, 0.0))
        part.place(make_box((1.70, 0.18, 1.02), color=gold), offset=(0.0, 2.05, 0.0))
        part.place(make_cone(0.48, 0.52, seg=4, color=shade(stone, 0.78)), offset=(0.0, 2.14, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_sphere(0.22, seg=10, rings=6, color=(1.0, 0.84, 0.5), emissive=0.9),
                   offset=(0.0, 1.22, 0.0))
    elif kind == "banner":
        wood = (0.40, 0.30, 0.20)
        cloth = (0.62, 0.16, 0.18)
        gold = (0.88, 0.72, 0.34)
        part.place(make_cyl(0.065, 0.05, 2.52, seg=7, color=wood), offset=(0.0, 0.0, 0.0))
        part.place(make_sphere(0.10, seg=7, rings=4, color=gold), offset=(0.0, 2.52, 0.0))
        part.place(make_cyl(0.035, 0.035, 0.80, seg=5, color=gold),
                   offset=(0.02, 2.34, 0.0), rot=(0.0, 0.0, -math.pi * 0.5))
        part.place(make_box((0.68, 1.08, 0.055), color=cloth), offset=(0.38, 1.78, 0.0))
        part.place(make_box((0.68, 0.10, 0.065), color=gold), offset=(0.38, 1.28, 0.0))
        part.place(make_box((0.68, 0.07, 0.065), color=gold), offset=(0.38, 2.29, 0.0))
        part.place(make_box((0.30, 0.30, 0.07), color=(1.0, 0.84, 0.5), emissive=0.8),
                   offset=(0.38, 1.84, 0.0), rot=(0.0, 0.0, math.pi * 0.25))
        part.place(make_cone(0.15, 0.26, seg=4, color=cloth), offset=(0.38, 1.24, 0.0),
                   rot=(math.pi, 0.0, 0.0))
    elif kind == "chest":
        wood = (0.50, 0.33, 0.17)
        band = (0.82, 0.66, 0.30)
        part.place(make_box((0.98, 0.48, 0.66), color=wood), offset=(0.0, 0.30, 0.0))
        for x in (-0.36, 0.36):
            part.place(make_box((0.10, 0.52, 0.70), color=band), offset=(x, 0.29, 0.0))
        part.place(make_box((1.02, 0.07, 0.70), color=shade(wood, 0.8)), offset=(0.0, 0.12, 0.0))
        part.place(make_cyl(0.34, 0.34, 0.98, seg=10, color=shade(wood, 1.12)),
                   offset=(0.49, 0.56, 0.0), rot=(0.0, 0.0, math.pi * 0.5))
        for x in (-0.36, 0.36):
            part.place(make_cyl(0.36, 0.36, 0.10, seg=10, color=band),
                       offset=(x + 0.05, 0.56, 0.0), rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_box((0.16, 0.18, 0.06), color=band), offset=(0.0, 0.48, 0.335))
        part.place(make_box((0.07, 0.09, 0.05), color=(0.2, 0.18, 0.16)), offset=(0.0, 0.45, 0.36))
        for x in (-0.40, 0.40):
            part.place(make_box((0.12, 0.08, 0.66), color=shade(wood, 0.72)), offset=(x, 0.04, 0.0))
    elif kind == "brazier":
        iron = (0.26, 0.25, 0.26)
        warm = (0.52, 0.34, 0.16)
        part.place(make_cyl(0.20, 0.13, 0.08, seg=8, color=shade(iron, 0.85)), offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.085, 0.07, 0.62, seg=7, color=iron), offset=(0.0, 0.06, 0.0))
        part.place(make_cyl(0.15, 0.17, 0.10, seg=8, color=shade(iron, 1.15)), offset=(0.0, 0.62, 0.0))
        part.place(make_cyl(0.36, 0.27, 0.24, seg=10, color=iron), offset=(0.0, 0.72, 0.0))
        part.place(make_cyl(0.38, 0.38, 0.05, seg=10, color=shade(iron, 1.25)), offset=(0.0, 0.94, 0.0))
        for k in range(5):
            a = k / 5.0 * math.tau
            part.place(make_sphere(0.09, seg=6, rings=4, color=(1.0, 0.48, 0.16), emissive=1.0),
                       offset=(math.cos(a) * 0.16, 0.96, math.sin(a) * 0.16))
        part.place(make_sphere(0.12, seg=7, rings=4, color=(1.0, 0.78, 0.32), emissive=1.1),
                   offset=(0.0, 0.99, 0.0))
        part.place(make_box((0.30, 0.06, 0.30), color=warm), offset=(0.0, 0.10, 0.0), rot=(0.0, 0.7, 0.0))
    elif kind == "portal":
        stone = (0.42, 0.41, 0.46)
        glow = (0.62, 0.36, 0.92)
        part.place(make_box((3.0, 0.16, 1.2), color=shade(stone, 0.78)), offset=(0.0, 0.08, 0.0))
        for x in (-1.0, 1.0):
            part.place(make_box((0.56, 2.62, 0.56), color=stone), offset=(x, 1.42, 0.0))
            part.place(make_box((0.76, 0.24, 0.76), color=shade(stone, 0.82)), offset=(x, 0.28, 0.0))
            part.place(make_box((0.18, 1.9, 0.03), color=glow, emissive=0.8), offset=(x, 1.48, 0.295))
            for y in (0.6, 1.1, 1.6, 2.1):
                part.place(make_box((0.68, 0.10, 0.68), color=shade(stone, 1.1)), offset=(x, y, 0.0))
        part.place(make_box((2.78, 0.52, 0.66), color=shade(stone, 1.06)), offset=(0.0, 2.98, 0.0))
        part.place(make_box((2.30, 0.14, 0.70), color=glow, emissive=0.6), offset=(0.0, 2.76, 0.0))
        part.place(make_cone(0.46, 0.62, seg=4, color=shade(stone, 0.84)), offset=(0.0, 3.24, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_gem(0.22, 0.46, glow, emissive=1.0, seg=6), offset=(0.0, 3.88, 0.0))
    elif kind == "camp_tent":
        canvas = (0.78, 0.74, 0.60)
        trim = (0.42, 0.50, 0.34)
        wood = (0.40, 0.28, 0.16)
        # A-frame ridge tent: two canvas slopes, ridge pole, pegs and bedroll.
        part.place(make_cyl(0.045, 0.04, 1.90, seg=6, color=wood), offset=(0.0, 0.06, 0.0),
                   rot=(0.0, 0.0, math.pi * 0.5))
        for s in (-1.0, 1.0):
            part.place(make_box((1.05, 0.055, 2.05), color=shade(canvas, 0.94 + 0.06 * (s > 0)), emissive=0.0),
                       offset=(s * 0.50, 0.62, 0.0), rot=(0.0, 0.0, s * 0.86))
            part.place(make_box((0.94, 0.045, 0.16), color=trim), offset=(s * 0.44, 0.52, 1.02),
                       rot=(0.0, 0.0, s * 0.86))
            part.place(make_cyl(0.03, 0.02, 0.55, seg=5, color=wood),
                       offset=(s * 1.02, 0.0, 1.02), rot=(0.0, 0.0, -s * 0.4))
            part.place(make_cyl(0.03, 0.02, 0.55, seg=5, color=wood),
                       offset=(s * 1.02, 0.0, -1.02), rot=(0.0, 0.0, -s * 0.4))
        part.place(make_box((0.72, 0.10, 1.70), color=(0.56, 0.62, 0.50)), offset=(0.0, 0.05, 0.0))
        part.place(make_cyl(0.14, 0.14, 0.82, seg=8, color=(0.62, 0.36, 0.28)),
                   offset=(0.0, 0.13, 0.72), rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_cyl(0.07, 0.07, 0.20, seg=7, color=(0.90, 0.86, 0.74)),
                   offset=(0.66, 0.02, -0.35), rot=(0.0, 0.0, math.pi * 0.5))
    elif kind == "camp_crate":
        wood = (0.46, 0.32, 0.18)
        iron = (0.34, 0.36, 0.40)
        part.place(make_box((0.86, 0.56, 0.72), color=wood), offset=(0.0, 0.28, 0.0))
        for x in (-0.36, 0.36):
            part.place(make_box((0.09, 0.60, 0.76), color=iron), offset=(x, 0.28, 0.0))
        part.place(make_box((0.90, 0.07, 0.76), color=shade(wood, 0.78)), offset=(0.0, 0.58, 0.0))
        part.place(make_box((0.90, 0.07, 0.42), color=shade(wood, 0.86)), offset=(0.0, 0.70, -0.52),
                   rot=(-0.9, 0.0, 0.0))
        part.place(make_cyl(0.05, 0.05, 0.84, seg=6, color=(0.74, 0.62, 0.40)),
                   offset=(-0.20, 0.62, 0.10), rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_cyl(0.06, 0.06, 0.60, seg=6, color=(0.74, 0.62, 0.40)),
                   offset=(0.26, 0.67, 0.06), rot=(0.0, 0.0, math.pi * 0.5))
        for k in range(3):
            part.place(make_box((0.20, 0.10, 0.20), color=(0.64, 0.58, 0.46) if k % 2 else (0.52, 0.62, 0.44)),
                       offset=(-0.28 + 0.28 * k, 0.66, -0.20))
    elif kind == "signpost":
        wood = (0.44, 0.30, 0.16)
        part.place(make_cyl(0.075, 0.06, 2.40, seg=7, color=wood), offset=(0.0, 0.0, 0.0))
        part.place(make_cone(0.09, 0.16, seg=6, color=shade(wood, 0.7)), offset=(0.0, 2.40, 0.0))
        part.place(make_box((1.05, 0.22, 0.06), color=(0.64, 0.46, 0.24)), offset=(0.42, 2.10, 0.04),
                   rot=(0.0, 0.0, 0.06))
        part.place(make_cone(0.13, 0.28, seg=4, color=(0.64, 0.46, 0.24)), offset=(0.96, 2.02, 0.04),
                   rot=(0.0, 0.0, -math.pi * 0.5), scale=(1.0, 1.0, 0.28))
        part.place(make_box((0.86, 0.20, 0.06), color=(0.56, 0.40, 0.22)), offset=(-0.40, 1.76, -0.03),
                   rot=(0.0, 0.0, -0.05))
        part.place(make_box((0.06, 0.30, 0.06), color=(0.20, 0.18, 0.16)), offset=(0.30, 1.96, 0.09))
        part.place(make_sphere(0.11, seg=7, rings=4, color=(1.0, 0.82, 0.42), emissive=0.9),
                   offset=(-0.52, 1.62, 0.10))
        part.place(make_box((0.16, 0.06, 0.16), color=(0.26, 0.24, 0.22)), offset=(-0.52, 1.72, 0.10))
    elif kind == "training_dummy":
        wood = (0.42, 0.28, 0.16)
        straw = (0.80, 0.68, 0.36)
        part.place(make_cyl(0.07, 0.06, 1.70, seg=7, color=wood), offset=(0.0, 0.0, 0.0))
        part.place(make_box((1.20, 0.10, 0.10), color=wood), offset=(0.0, 1.30, 0.0))
        part.place(make_sphere(0.30, seg=8, rings=5, color=straw), offset=(0.0, 1.12, 0.0),
                   scale=(0.9, 1.25, 0.8))
        part.place(make_cyl(0.30, 0.24, 0.12, seg=8, color=(0.72, 0.60, 0.30)), offset=(0.0, 0.92, 0.0))
        part.place(make_cyl(0.20, 0.22, 0.36, seg=8, color=(0.60, 0.48, 0.26)), offset=(0.0, 1.58, 0.0))
        part.place(make_sphere(0.21, seg=8, rings=5, color=(0.88, 0.84, 0.72)), offset=(0.0, 1.98, 0.0))
        for k in range(3):
            part.place(make_cyl(0.235, 0.235, 0.05, seg=8, color=(0.80, 0.24, 0.20)),
                       offset=(0.0, 1.68 + 0.11 * k, 0.0))
        for s in (-1.0, 1.0):
            for k in range(3):
                part.place(make_cone(0.035, 0.22, seg=4, color=straw),
                           offset=(s * (0.56 + 0.04 * k), 1.24, -0.08 + 0.08 * k),
                           rot=(0.0, 0.0, -s * 1.25))
        part.place(make_box((0.52, 0.10, 0.10), color=shade(wood, 0.8)), offset=(0.0, 0.08, 0.0))
        part.place(make_box((0.10, 0.10, 0.52), color=shade(wood, 0.8)), offset=(0.0, 0.08, 0.0))
    elif kind == "path_marker":
        stone = (0.52, 0.50, 0.46)
        wood = (0.40, 0.28, 0.16)
        part.place(make_cyl(0.24, 0.20, 0.22, seg=8, color=shade(stone, 0.86)), offset=(0.0, 0.0, 0.0))
        part.place(make_box((0.28, 1.18, 0.28), color=stone), offset=(0.0, 0.22, 0.0))
        part.place(make_box((0.36, 0.14, 0.36), color=shade(stone, 1.10)), offset=(0.0, 1.40, 0.0))
        part.place(make_cone(0.26, 0.26, seg=4, color=shade(stone, 0.78)), offset=(0.0, 1.54, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_gem(0.11, 0.30, (0.45, 0.90, 1.0), emissive=1.0, seg=6), offset=(0.0, 1.80, 0.0))
        part.place(make_cyl(0.035, 0.03, 0.86, seg=5, color=wood), offset=(0.30, 0.20, 0.0))
        part.place(make_box((0.42, 0.30, 0.035), color=(0.80, 0.56, 0.22)), offset=(0.52, 0.96, 0.0))
        part.place(make_box((0.42, 0.05, 0.045), color=(0.92, 0.82, 0.50), emissive=0.3), offset=(0.52, 1.08, 0.0))
    elif kind == "dig_mound":
        soil = (0.40, 0.31, 0.21)
        part.place(make_sphere(0.52, seg=10, rings=6, color=soil), offset=(0.0, 0.10, 0.0),
                   scale=(1.20, 0.42, 1.10))
        part.place(make_sphere(0.30, seg=8, rings=5, color=shade(soil, 1.18)), offset=(0.30, 0.10, 0.16),
                   scale=(1.0, 0.50, 0.9))
        part.place(make_sphere(0.24, seg=8, rings=5, color=shade(soil, 0.86)), offset=(-0.26, 0.08, -0.18),
                   scale=(1.0, 0.55, 1.0))
        for k, (x, z, r) in enumerate([(0.10, 0.28, 0.07), (-0.34, 0.12, 0.06), (0.40, -0.18, 0.05)]):
            part.place(make_sphere(r, seg=6, rings=4, color=(0.52, 0.52, 0.54)), offset=(x, 0.22, z))
        # wooden stake marking the soft soil
        part.place(make_cyl(0.035, 0.03, 0.62, seg=5, color=(0.44, 0.30, 0.16)), offset=(0.34, 0.14, -0.30))
        part.place(make_box((0.30, 0.22, 0.04), color=(0.86, 0.72, 0.40), emissive=0.3), offset=(0.34, 0.74, -0.30))
        part.place(make_cone(0.10, 0.22, seg=6, color=(0.62, 0.52, 0.34)), offset=(-0.24, 0.20, 0.26))
        part.place(make_cyl(0.045, 0.035, 0.80, seg=5, color=(0.44, 0.30, 0.16)), offset=(-0.24, 0.24, 0.26),
                   rot=(0.25, 0.0, -0.30))
    elif kind == "dig_hole":
        soil = (0.38, 0.29, 0.20)
        dark = (0.10, 0.09, 0.08)
        part.place(make_cyl(0.52, 0.44, 0.16, seg=10, color=dark), offset=(0.0, 0.0, 0.0))
        for k in range(6):
            a = k / 6.0 * math.tau
            part.place(make_sphere(0.20, seg=7, rings=4, color=shade(soil, 0.9 + 0.1 * (k % 2))),
                       offset=(math.cos(a) * 0.50, 0.10, math.sin(a) * 0.46),
                       scale=(1.0, 0.55, 1.0))
        part.place(make_cyl(0.30, 0.26, 0.05, seg=9, color=(0.16, 0.20, 0.24)), offset=(0.0, 0.02, 0.0))
        part.place(make_sphere(0.12, seg=7, rings=4, color=shade(soil, 1.15)), offset=(0.58, 0.12, 0.20))
        part.place(make_sphere(0.10, seg=6, rings=4, color=shade(soil, 0.85)), offset=(-0.52, 0.10, -0.30))
    elif kind == "town_gate":
        stone = (0.60, 0.58, 0.54)
        wood = (0.42, 0.28, 0.15)
        cloth = (0.42, 0.62, 0.30)
        gold = (0.88, 0.72, 0.34)
        for s in (-1.0, 1.0):
            part.place(make_box((1.10, 3.30, 1.10), color=stone), offset=(s * 2.70, 1.65, 0.0))
            part.place(make_box((1.34, 0.30, 1.34), color=shade(stone, 0.82)), offset=(s * 2.70, 0.15, 0.0))
            part.place(make_box((1.40, 0.36, 1.40), color=shade(stone, 1.10)), offset=(s * 2.70, 3.46, 0.0))
            for k in range(3):
                part.place(make_box((0.40, 0.34, 0.40), color=shade(stone, 1.02)),
                           offset=(s * (2.30 + 0.40 * k), 3.80, 0.42), rot=(0.0, 0.0, 0.0))
            part.place(make_box((0.12, 2.30, 0.16), color=shade(wood, 0.82)), offset=(s * 2.10, 0.0, 0.0))
            part.place(make_cone(0.10, 0.42, seg=4, color=shade(wood, 0.76)), offset=(s * 2.10, 2.30, 0.0))
            part.place(make_box((0.72, 0.94, 0.05), color=cloth), offset=(s * 2.70, 2.72, 0.60))
            part.place(make_sphere(0.14, seg=7, rings=4, color=gold, emissive=0.5), offset=(s * 2.70, 2.24, 0.63))
            part.place(make_sphere(0.16, seg=7, rings=4, color=(1.0, 0.82, 0.40), emissive=1.0),
                       offset=(s * 2.10, 3.10, 0.86))
            part.place(make_box((0.26, 0.07, 0.26), color=(0.20, 0.18, 0.16)), offset=(s * 2.10, 3.26, 0.86))
        part.place(make_box((5.40, 0.46, 0.86), color=shade(stone, 0.94)), offset=(0.0, 4.16, 0.0))
        part.place(make_box((4.10, 0.50, 0.90), color=shade(stone, 1.06)), offset=(0.0, 4.14, 0.02),
                   rot=(0.0, 0.0, 0.0))
        for k in range(5):
            part.place(make_box((0.40, 0.30, 0.94), color=shade(stone, 1.04)), offset=(-1.6 + 0.8 * k, 4.52, 0.0))
        for k in range(4):
            part.place(make_box((0.10, 0.60, 0.74), color=shade(gold, 0.92), emissive=0.3),
                       offset=(-1.05 + 0.70 * k, 3.82, 0.44))
        part.place(make_gem(0.26, 0.52, (0.55, 0.90, 1.0), emissive=0.8, seg=6), offset=(0.0, 5.02, 0.0))
        part.place(make_sphere(0.30, seg=8, rings=5, color=shade(stone, 0.80)), offset=(0.0, 4.66, 0.0))
    elif kind == "town_well":
        stone = (0.56, 0.54, 0.50)
        wood = (0.42, 0.28, 0.15)
        part.place(make_cyl(0.82, 0.78, 0.78, seg=12, color=stone), offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.62, 0.62, 0.10, seg=12, color=(0.14, 0.32, 0.42), emissive=0.15),
                   offset=(0.0, 0.74, 0.0))
        for k in range(10):
            a = k / 10.0 * math.tau
            part.place(make_box((0.30, 0.18, 0.22), color=shade(stone, 0.92 + 0.12 * (k % 2))),
                       offset=(math.cos(a) * 0.76, 0.84, math.sin(a) * 0.76), rot=(0.0, -a, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_cyl(0.08, 0.07, 2.10, seg=6, color=wood), offset=(s * 0.80, 0.0, 0.0))
        part.place(make_box((2.10, 0.14, 0.14), color=shade(wood, 0.82)), offset=(0.0, 2.04, 0.0))
        part.place(make_cyl(0.11, 0.11, 1.80, seg=8, color=shade(wood, 0.86)), offset=(-0.90, 1.72, 0.0),
                   rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_cyl(0.03, 0.03, 0.90, seg=5, color=(0.72, 0.64, 0.44)), offset=(0.20, 1.20, 0.0))
        part.place(make_cyl(0.16, 0.13, 0.30, seg=8, color=(0.48, 0.34, 0.20)), offset=(0.20, 0.92, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_box((1.10, 0.07, 0.96), color=(0.42, 0.32, 0.20)), offset=(s * 0.46, 2.34, 0.0),
                       rot=(0.0, 0.0, s * -0.66))
        part.place(make_cone(1.06, 0.62, seg=4, color=(0.36, 0.30, 0.24)), offset=(0.0, 2.30, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_sphere(0.12, seg=7, rings=4, color=(1.0, 0.84, 0.46), emissive=0.8), offset=(0.0, 2.96, 0.0))
    elif kind == "town_lantern":
        iron = (0.24, 0.25, 0.28)
        part.place(make_cyl(0.20, 0.15, 0.16, seg=8, color=shade(iron, 0.86)), offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.055, 0.045, 2.30, seg=7, color=iron), offset=(0.0, 0.16, 0.0))
        part.place(make_sphere(0.075, seg=7, rings=4, color=shade(iron, 1.2)), offset=(0.0, 2.48, 0.0))
        part.place(make_cyl(0.035, 0.03, 0.72, seg=6, color=iron), offset=(0.0, 2.30, 0.0),
                   rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_cone(0.026, 0.14, seg=5, color=iron), offset=(0.34, 2.18, 0.0), rot=(math.pi, 0.0, 0.0))
        part.place(make_cone(0.20, 0.16, seg=6, color=shade(iron, 0.9)), offset=(0.70, 2.14, 0.0))
        part.place(make_box((0.26, 0.34, 0.26), color=(1.0, 0.80, 0.42), emissive=1.0), offset=(0.70, 1.80, 0.0))
        part.place(make_box((0.32, 0.06, 0.32), color=iron), offset=(0.70, 2.12, 0.0))
        part.place(make_box((0.32, 0.06, 0.32), color=iron), offset=(0.70, 1.60, 0.0))
        for sx in (-1.0, 1.0):
            for sz in (-1.0, 1.0):
                part.place(make_box((0.04, 0.36, 0.04), color=iron), offset=(0.70 + sx * 0.13, 1.79, sz * 0.13))
    elif kind == "gold_coin":
        gold = (1.0, 0.80, 0.28)
        part.place(make_cyl(0.27, 0.27, 0.08, seg=14, color=gold, emissive=0.35),
                   offset=(0.0, -0.04, 0.0), rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_cyl(0.20, 0.20, 0.10, seg=12, color=shade(gold, 0.84), emissive=0.2),
                   offset=(0.0, -0.05, 0.0), rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_gem(0.10, 0.16, shade(gold, 1.12), emissive=0.6, seg=4),
                   offset=(0.0, 0.0, 0.03))
    else:  # loot_bundle
        part.place(make_box((0.46, 0.28, 0.50), color=(0.72, 0.60, 0.44)), offset=(0.0, 0.24, 0.0))
        part.place(make_box((0.48, 0.09, 0.52), color=(0.56, 0.44, 0.30)), offset=(0.0, 0.38, 0.0))
        part.place(make_box((0.10, 0.36, 0.54), color=(0.82, 0.68, 0.34)), offset=(0.0, 0.26, 0.0))
        part.place(make_sphere(0.11, seg=8, rings=5, color=(1.0, 0.92, 0.72), emissive=0.8),
                   offset=(0.0, 0.48, 0.0))
        return _main(part)
    return _main(part)


# ---------------------------------------------------------------------------
# Resource nodes (30): ores, rocks, wood and crystal outcrops
# ---------------------------------------------------------------------------


def build_node(row):
    nid = row["id"]
    cat = int(row.get("category", 0))
    name = str(row.get("name", ""))
    variant = _hash(nid) % 5
    r0, r1, r2 = _rnd(nid, 0), _rnd(nid, 1), _rnd(nid, 2)
    part = Part("main", "main")
    if cat == 0:  # timber: log stack / stump with growth
        wood = (0.42, 0.30, 0.18)
        leaf = (0.20, 0.46, 0.26)
        stump_h = 0.36 + 0.22 * r0
        part.place(make_cyl(0.34, 0.30, stump_h, seg=9, color=shade(wood, 0.9)), offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.29, 0.27, 0.04, seg=9, color=(0.72, 0.60, 0.42)), offset=(0.0, stump_h, 0.0))
        if r2 < 0.5:
            stem_h = 0.85 + 0.45 * r0
            part.place(make_cyl(0.10, 0.08, stem_h, seg=6, color=wood), offset=(0.0, 0.30, 0.0))
            part.place(make_cone(0.42 + 0.16 * r1, 0.72 + 0.48 * r2, seg=8, color=leaf),
                       offset=(0.0, 0.92 + 0.28 * r1, 0.0))
            part.place(make_cone(0.30 + 0.13 * r0, 0.56 + 0.18 * r1, seg=8, color=shade(leaf, 0.85)),
                       offset=(0.0, 1.42 + 0.25 * r0, 0.0))
        else:
            for k, (x, y, rot) in enumerate([(0.30, 0.10, 0.2), (-0.28, 0.10, -0.3), (0.04, 0.26, 0.05)]):
                part.place(make_cyl(0.11, 0.11, 0.58 + 0.22 * r1, seg=7, color=shade(wood, 0.9 + 0.1 * k)),
                           offset=(x, y + 0.10 * r0 * k, 0.14 * k),
                           rot=(0.0, 0.0, math.pi * 0.5 + rot + 0.2 * r2 * k))
    elif cat == 1:  # stone / rock outcrop
        rock = [(0.44, 0.44, 0.46), (0.40, 0.38, 0.40), (0.52, 0.50, 0.46), (0.26, 0.24, 0.30),
                (0.46, 0.42, 0.40)][variant]
        if name in ("Obsidian", "Runestone"):
            rock = shade(rock, 0.4) if name == "Obsidian" else (0.44, 0.48, 0.56)
        rs = 0.88 + 0.26 * r0
        part.place(make_sphere(0.46 * rs, seg=9, rings=6, color=rock), offset=(0.0, 0.30 * rs, 0.0),
                   scale=(1.0, 0.72 + 0.10 * r1, 0.86 + 0.08 * r2))
        part.place(make_sphere(0.30 * rs, seg=8, rings=5, color=shade(rock, 1.12)),
                   offset=(0.32 * rs, 0.02, 0.16 * rs))
        part.place(make_sphere(0.24 * rs, seg=7, rings=4, color=shade(rock, 0.86)),
                   offset=(-0.28 * rs, 0.04, -0.14 * rs))
        part.place(make_box((0.42 * rs, (0.48 + 0.22 * r2) * rs, 0.42 * rs), color=shade(rock, 0.94)),
                   offset=(0.1 * rs, 0.27 * rs, -0.16 * rs), rot=(0.1 + 0.25 * r1, 0.5 + 0.4 * r0, 0.08))
        if name == "Runestone":
            part.place(make_box((0.10, 0.30, 0.03), color=(0.55, 0.85, 1.0), emissive=0.9),
                       offset=(0.0, 0.52, 0.40))
        else:
            part.place(make_box((0.4, 0.05, 0.3), color=(0.24, 0.34, 0.2)), offset=(0.0, 0.55, 0.0),
                       rot=(0.0, 0.5, 0.0))
    elif cat == 2:  # ore vein in rock
        rock = (0.36, 0.36, 0.40)
        vein_colors = {"Copper": (0.90, 0.50, 0.24), "Iron": (0.62, 0.52, 0.48),
                       "Silver": (0.82, 0.86, 0.92), "Gold": (1.0, 0.80, 0.26),
                       "Mithril": (0.55, 0.85, 0.95)}
        vein = vein_colors.get(name.split()[0], (0.86, 0.64, 0.30))
        rs = 0.88 + 0.24 * r0
        part.place(make_sphere(0.48 * rs, seg=9, rings=6, color=rock), offset=(0.0, 0.32 * rs, 0.0),
                   scale=(1.0, 0.80 + 0.10 * r2, 0.82 + 0.12 * r1))
        part.place(make_sphere(0.30 * rs, seg=8, rings=5, color=shade(rock, 1.12)),
                   offset=(0.30 * rs, 0.04, 0.14 * rs))
        part.place(make_sphere(0.26 * rs, seg=8, rings=5, color=shade(rock, 0.86)),
                   offset=(-0.30 * rs, 0.06, 0.10 * rs))
        for k in range(5 + int(r1 * 4)):
            a = k * 1.26 + r2 * 2.0
            y = 0.18 + (k % 3) * 0.18 + 0.10 * r0
            part.place(make_gem(0.07 + 0.03 * r2, 0.18 + 0.08 * r0, vein, emissive=0.45, seg=5),
                       offset=(math.cos(a) * 0.34 * rs, y, math.sin(a) * 0.30 * rs),
                       rot=(0.4 * math.sin(a), k, 0.4 * math.cos(a)))
    elif cat == 3:  # crystal field (gems)
        crystals = [(0.45, 0.85, 1.0), (0.85, 0.42, 0.92), (0.98, 0.72, 0.30),
                    (0.42, 0.92, 0.55), (0.95, 0.5, 0.42)]
        col = crystals[variant]
        hs = 0.78 + 0.42 * r0
        part.place(make_cyl(0.38 + 0.08 * r1, 0.28 + 0.06 * r1, 0.14, seg=7, color=(0.28, 0.28, 0.36)),
                   offset=(0.0, 0.0, 0.0))
        for k, (x, z, h) in enumerate([(0.0, 0.0, 1.15), (0.26, 0.10, 0.78), (-0.22, 0.14, 0.66),
                                       (0.06, -0.24, 0.58)]):
            hh = h * hs * (0.9 + 0.2 * _rnd(nid, 3 + k))
            part.place(make_gem(0.13 - 0.012 * k + 0.02 * r2, hh, shade(col, 0.9 + 0.08 * k), emissive=0.6, seg=6),
                       offset=(x * (0.85 + 0.35 * r1), hh * 0.45 + 0.08, z * (0.85 + 0.35 * r2)),
                       rot=(0.2 * (k - 1) + 0.3 * r0, k * 0.8 + r2, 0.18 * k + 0.2 * r1))
    elif cat == 4:  # marsh herbs / reeds
        green = (0.30, 0.58, 0.30)
        reed = (0.48, 0.44, 0.24)
        for k in range(5 + int(r0 * 4)):
            a = k / 6.0 * math.tau + r1
            x, z = math.cos(a) * (0.20 + 0.08 * r2), math.sin(a) * (0.20 + 0.08 * r2)
            part.place(make_cyl(0.035, 0.02, 0.58 + 0.26 * r1 + 0.10 * (k % 3), seg=5,
                                color=shade(green, 0.85 + 0.08 * k)),
                       offset=(x, 0.0, z), rot=(0.16 * math.sin(a), 0.0, 0.16 * math.cos(a)))
            part.place(make_cone(0.08 + 0.03 * r2, 0.22 + 0.08 * r0, seg=5, color=shade(green, 1.05)),
                       offset=(x * 1.2, 0.38 + 0.10 * r0, z * 1.2),
                       rot=(0.3 * math.cos(a), 0.0, -0.3 * math.sin(a)))
        part.place(make_sphere(0.13 + 0.05 * r0, seg=7, rings=4, color=(0.82, 0.72, 0.38), emissive=0.25),
                   offset=(0.0, 0.40 + 0.12 * r1, 0.0))
        part.place(make_cyl(0.05, 0.04, 0.72 + 0.26 * r2, seg=5, color=reed), offset=(0.08, 0.0, -0.06))
        part.place(make_cyl(0.09, 0.07, 0.22, seg=6, color=(0.34, 0.24, 0.16)),
                   offset=(0.08, 0.72 + 0.26 * r2, -0.06))
    else:  # crater: ember rock
        rock = (0.24, 0.20, 0.20)
        ember = (1.0, 0.46, 0.16)
        rs = 0.86 + 0.26 * r0
        part.place(make_sphere(0.48 * rs, seg=9, rings=6, color=rock), offset=(0.0, 0.32 * rs, 0.0),
                   scale=(1.0, 0.74 + 0.12 * r1, 0.86 + 0.08 * r2))
        part.place(make_sphere(0.28 * rs, seg=8, rings=5, color=shade(rock, 1.25)),
                   offset=(0.3 * rs, 0.04, 0.16 * rs))
        part.place(make_cyl(0.20, 0.16, 0.14, seg=8, color=ember, emissive=0.9),
                   offset=(0.0, 0.60 * rs, 0.0))
        for k in range(4):
            a = k * 1.57 + 0.4 + r1
            part.place(make_gem(0.06, 0.16 + 0.10 * r2, ember, emissive=1.0, seg=5),
                       offset=(math.cos(a) * 0.28 * rs, 0.26 * rs, math.sin(a) * 0.24 * rs))
    # id-seeded ground detail (stones and sprouts) makes every node unique.
    acc = [(0.34, 0.42, 0.55), (0.78, 0.70, 0.32), (0.40, 0.72, 0.44), (0.62, 0.46, 0.78)][_hash(nid) % 4]
    for k in range(2 + int(r0 * 3)):
        a = r1 * 6.0 + k * 2.1
        rad = 0.44 + 0.20 * r2
        part.place(make_sphere(0.05 + 0.04 * r2, seg=6, rings=4, color=acc, emissive=0.2),
                   offset=(math.cos(a) * rad, 0.04, math.sin(a) * rad))
    return _main(part)


# ---------------------------------------------------------------------------
# Gems (12)
# ---------------------------------------------------------------------------


def build_gem_model(row):
    gid = str(row["id"])
    col = hex_rgb(row.get("color", "#ffd27a"))
    tier = int(row.get("tier", 1))
    h = _hash(gid)
    r0, r1, r2 = _rnd(gid, 0), _rnd(gid, 1), _rnd(gid, 2)
    part = Part("main", "main")
    cut = h % 6
    w = 0.12 + 0.08 * r0
    hgt = 0.24 + 0.26 * r1
    if cut == 0:  # brilliant cut: table, crown and pavilion
        part.place(make_cyl(w, w * 0.94, hgt * 0.14, seg=8, color=shade(col, 1.12), emissive=0.5),
                   offset=(0.0, hgt * 0.64, 0.0))
        part.place(make_cone(w * 0.94, hgt * 0.32, seg=8, color=shade(col, 1.2), emissive=0.55),
                   offset=(0.0, hgt * 0.64, 0.0))
        part.place(make_cone(w * 0.96, hgt * 0.64, seg=8, color=shade(col, 0.86), emissive=0.4),
                   offset=(0.0, hgt * 0.64, 0.0), rot=(math.pi, 0.0, 0.0))
    elif cut == 1:  # step cut: three stacked tiers
        for k, f in enumerate((1.0, 0.74, 0.48)):
            part.place(make_box((w * 1.7 * f, hgt * 0.24, w * 1.25 * f), color=shade(col, 0.82 + 0.14 * k),
                                emissive=0.35 + 0.1 * k),
                       offset=(0.0, hgt * 0.12 + hgt * 0.26 * k, 0.0))
        part.place(make_cone(w * 0.5, hgt * 0.24, seg=4, color=shade(col, 1.2), emissive=0.6),
                   offset=(0.0, hgt * 0.90, 0.0), rot=(0.0, math.pi * 0.25, 0.0))
    elif cut == 2:  # cabochon: smooth dome in a bezel
        part.place(make_sphere(w * 1.2, seg=12, rings=7, color=shade(col, 1.06), emissive=0.5),
                   offset=(0.0, hgt * 0.26, 0.0), scale=(1.0, 0.62 + 0.2 * r2, 1.18))
        part.place(make_cyl(w * 1.38, w * 1.30, hgt * 0.16, seg=10, color=(0.72, 0.68, 0.58)),
                   offset=(0.0, 0.0, 0.0))
    elif cut == 3:  # trilliant cut
        part.place(make_gem(w * 1.05, hgt * 0.78, col, emissive=0.55, seg=3),
                   offset=(0.0, hgt * 0.26, 0.0), rot=(0.0, r2 * 1.2, 0.0))
        part.place(make_cyl(w * 1.5, w * 1.4, hgt * 0.10, seg=3, color=shade(col, 0.7)),
                   offset=(0.0, 0.0, 0.0), rot=(0.0, r2 * 1.2, 0.0))
    elif cut == 4:  # baguette: tall narrow stones in a row
        part.place(make_box((w * 0.95, hgt * 0.95, w * 0.72), color=col, emissive=0.5),
                   offset=(0.0, hgt * 0.5, 0.0))
        for sd in (-1.0, 1.0):
            part.place(make_box((w * 0.55, hgt * (0.42 + 0.28 * r2), w * 0.60), color=shade(col, 1.12),
                                emissive=0.55),
                       offset=(sd * w * 0.86, hgt * 0.22, 0.0))
    else:  # pear / drop cut
        part.place(make_gem(w * 0.88, hgt * 0.72, col, emissive=0.55, seg=7),
                   offset=(0.0, hgt * 0.42, 0.0))
        part.place(make_cone(w * 0.62, hgt * (0.36 + 0.26 * r2), seg=7, color=shade(col, 1.14), emissive=0.6),
                   offset=(0.0, hgt * 0.62, 0.0))
    # Setting and prongs grow with the gem tier and vary per gem id.
    pr = w * (1.25 + 0.14 * r1)
    part.place(make_cyl(pr * 1.16, pr * 1.08, 0.06 + 0.02 * r0, seg=10, color=(0.26, 0.26, 0.32)),
               offset=(0.0, 0.0, 0.0))
    prongs = 4 + int(r2 * 3) + (tier % 3)
    for k in range(prongs):
        a = k / float(prongs) * math.tau + r0
        part.place(make_cyl(0.018 + 0.008 * r1, 0.014, hgt * (0.36 + 0.18 * r0), seg=5,
                            color=shade(col, 1.35), emissive=0.5),
                   offset=(math.cos(a) * pr, 0.02, math.sin(a) * pr))
    return _main(part)


# ---------------------------------------------------------------------------
# Buildings (120)
# ---------------------------------------------------------------------------


def build_building(row):
    bid = row["id"]
    cat = str(row.get("category", "Utility"))
    name = str(row.get("name", ""))
    lvl = int(row.get("levelReq", 1))
    h = _hash(bid)
    part = Part("main", "main")
    wood = hex_rgb(["#6b4a2e", "#7a5636", "#5c4028", "#8a6238"][h % 4])
    stone = hex_rgb(["#6e6c68", "#7a7872", "#5c5a58"][h % 3])
    roof = hex_rgb(["#8c3b2a", "#3f5d6b", "#4c6b3c", "#6b4c7a", "#8a6a2c"][(h >> 3) % 5])
    cream = (0.84, 0.80, 0.70)
    glowy = hex_rgb("#ffcf7a")
    size = 0.9 + 0.05 * min(lvl, 40)

    def pillar(x, z, y0, y1, r=0.09, col=wood):
        part.place(make_cyl(r, r * 0.9, y1 - y0, seg=6, color=col), offset=(x, y0, z))

    if bid == "struct_campfire":
        for k in range(4):
            a = k / 4.0 * math.tau + 0.3
            part.place(make_cyl(0.07, 0.06, 0.72, seg=6, color=shade(wood, 0.9)),
                       offset=(math.cos(a) * 0.22, 0.06, math.sin(a) * 0.22),
                       rot=(math.sin(a) * 1.2, 0.0, -math.cos(a) * 1.2))
        for k in range(5):
            a = k / 5.0 * math.tau
            part.place(make_sphere(0.10, seg=6, rings=4, color=(0.34, 0.32, 0.32)),
                       offset=(math.cos(a) * 0.36, 0.05, math.sin(a) * 0.36))
        part.place(make_cone(0.22, 0.56, seg=7, color=(1.0, 0.52, 0.16), emissive=1.0), offset=(0.0, 0.06, 0.0))
        part.place(make_cone(0.13, 0.44, seg=7, color=(1.0, 0.82, 0.38), emissive=1.1), offset=(0.0, 0.10, 0.0)    )
    elif bid == "struct_chest":
        part = build_prop("chest")[0]
        part.place(make_box((1.04, 0.09, 0.74), color=(0.44, 0.46, 0.52)), offset=(0.0, 0.55, 0.0))
        part.place(make_cone(0.12, 0.22, seg=5, color=(0.96, 0.78, 0.34), emissive=0.5),
                   offset=(0.0, 0.66, 0.0), rot=(math.pi, 0.0, 0.0))
        part.place(make_box((0.10, 0.30, 0.78), color=(0.78, 0.62, 0.28)), offset=(0.0, 0.44, 0.0))
    elif bid == "struct_workbench":
        part.place(make_box((1.6, 0.12, 0.8), color=wood), offset=(0.0, 0.84, 0.0))
        for x in (-0.68, 0.68):
            for z in (-0.30, 0.30):
                part.place(make_box((0.12, 0.82, 0.12), color=shade(wood, 0.8)), offset=(x, 0.41, z))
        part.place(make_box((1.5, 0.08, 0.66), color=shade(wood, 0.86)), offset=(0.0, 0.30, 0.0))
        part.place(make_box((0.34, 0.12, 0.16), color=(0.42, 0.44, 0.48)), offset=(0.34, 0.96, 0.0))
        pillar(0.64, 0.0, 0.90, 1.02, r=0.03)
        part.place(make_box((0.26, 0.08, 0.08), color=(0.72, 0.74, 0.78)), offset=(0.64, 1.02, 0.10))
        part.place(make_cyl(0.06, 0.05, 0.36, seg=6, color=shade(wood, 0.8)),
                   offset=(-0.5, 0.90, 0.12), rot=(0.0, 0.0, 0.3))
    elif bid == "struct_petbed":
        part.place(make_cyl(0.62, 0.58, 0.22, seg=12, color=(0.52, 0.34, 0.22)), offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(0.48, 0.46, 0.10, seg=12, color=(0.86, 0.62, 0.42)), offset=(0.0, 0.20, 0.0))
        part.place(make_box((0.86, 0.30, 0.14), color=(0.44, 0.28, 0.18)), offset=(0.0, 0.34, -0.50))
        part.place(make_sphere(0.14, seg=7, rings=4, color=(0.9, 0.84, 0.72)), offset=(0.34, 0.34, 0.26))
    elif bid == "struct_dock":
        for k in range(5):
            part.place(make_box((3.6, 0.12, 0.52), color=shade(wood, 0.82 + 0.05 * (k % 2))),
                       offset=(0.0, 0.36, -1.2 + k * 0.62))
        for x in (-1.6, -0.5, 0.6, 1.7):
            for z in (-1.45, 1.35):
                part.place(make_cyl(0.11, 0.10, 1.10, seg=6, color=shade(wood, 0.66)), offset=(x, 0.0, z))
        part.place(make_cyl(0.32, 0.30, 0.34, seg=8, color=(0.52, 0.40, 0.26)), offset=(1.5, 0.38, 0.8))
        part.place(make_box((0.9, 0.05, 0.16), color=(0.74, 0.70, 0.62)), offset=(0.9, 0.82, 1.3),
                   rot=(0.0, 0.2, 0.25))
    elif bid == "struct_blind":
        for x in (-0.6, 0.6):
            for z in (-0.6, 0.6):
                pillar(x, z, 0.0, 1.70)
        part.place(make_box((1.5, 0.10, 1.5), color=shade(wood, 0.82)), offset=(0.0, 1.32, 0.0))
        part.place(make_box((1.6, 0.12, 1.6), color=(0.52, 0.46, 0.28)), offset=(0.0, 1.74, 0.0))
        part.place(make_cone(1.05, 0.66, seg=4, color=(0.46, 0.40, 0.24)), offset=(0.0, 1.80, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_box((0.9, 0.42, 0.05), color=(0.30, 0.26, 0.16)), offset=(0.0, 0.9, 0.62))
    elif bid == "struct_lumberyard":
        part.place(make_box((2.6, 0.18, 1.9), color=shade(wood, 0.84)), offset=(0.0, 0.09, 0.0))
        for x in (-1.1, 1.1):
            pillar(x, -0.75, 0.16, 1.85, r=0.11)
        part.place(make_box((2.8, 0.14, 2.1), color=shade(roof, 0.9)), offset=(0.0, 1.86, 0.0),
                   rot=(0.12, 0.0, 0.0))
        for k in range(5):
            part.place(make_cyl(0.16, 0.16, 1.7, seg=8, color=shade(wood, 0.9 + 0.05 * (k % 2))),
                       offset=(-0.55 + 0.34 * (k % 3), 0.26 + 0.28 * (k // 3), 0.1),
                       rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_box((0.55, 0.12, 0.16), color=(0.62, 0.64, 0.68)), offset=(0.62, 0.26, 0.6))
    elif bid == "struct_quarry":
        part.place(make_box((2.6, 0.4, 2.2), color=shade(stone, 0.8)), offset=(0.0, 0.2, 0.0))
        for k, (x, z, s) in enumerate([(-0.7, 0.4, 0.6), (0.5, 0.3, 0.5), (0.1, -0.6, 0.7), (0.9, -0.4, 0.4)]):
            part.place(make_box((s, s, s), color=shade(stone, 0.95 + 0.06 * k)), offset=(x, 0.4 + s * 0.5, z),
                       rot=(0.0, k * 0.4, 0.0))
        pillar(0.9, 0.7, 0.4, 1.10, r=0.08, col=wood)
        part.place(make_box((0.56, 0.10, 0.12), color=(0.66, 0.68, 0.72)), offset=(0.9, 1.10, 0.78))
    elif bid == "struct_mine":
        part.place(make_box((2.0, 1.7, 0.4), color=shade(stone, 0.82)), offset=(0.0, 0.85, -0.2))
        part.place(make_box((1.0, 1.2, 0.44), color=(0.05, 0.05, 0.06)), offset=(0.0, 0.60, -0.02))
        for x in (-0.7, 0.7):
            pillar(x, 0.25, 0.0, 1.55, r=0.11)
        part.place(make_box((1.8, 0.16, 0.30), color=shade(wood, 0.86)), offset=(0.0, 1.56, 0.25))
        part.place(make_cyl(0.03, 0.03, 0.5, seg=4, color=(0.0, 0.0, 0.0)), offset=(0.5, 1.20, 0.30))
        part.place(make_sphere(0.09, seg=6, rings=4, color=glowy, emissive=1.0), offset=(0.5, 1.16, 0.30))
    elif bid == "struct_crystalarray":
        part.place(make_cyl(1.0, 0.85, 0.2, seg=8, color=(0.30, 0.30, 0.38)), offset=(0.0, 0.0, 0.0))
        col = hex_rgb("#5cc8ff")
        for k in range(3):
            a = k / 3.0 * math.tau
            x, z = math.cos(a) * 0.55, math.sin(a) * 0.55
            part.place(make_cyl(0.09, 0.07, 1.2, seg=6, color=(0.38, 0.38, 0.46)), offset=(x, 0.2, z))
            part.place(make_gem(0.20, 0.72, shade(col, 0.9 + 0.1 * k), emissive=0.8, seg=6),
                       offset=(x, 1.55, z))
        part.place(make_gem(0.24, 0.9, shade(col, 1.15), emissive=1.0, seg=6), offset=(0.0, 1.35, 0.0))
    elif bid == "struct_watchtower":
        part.place(make_cyl(1.05, 0.85, 2.6, seg=10, color=stone), offset=(0.0, 0.0, 0.0))
        for k in range(8):
            a = k / 8.0 * math.tau
            part.place(make_box((0.34, 0.34, 0.28), color=shade(stone, 1.06)),
                       offset=(math.cos(a) * 0.86, 2.72, math.sin(a) * 0.86), rot=(0.0, -a, 0.0))
        part.place(make_cyl(0.95, 0.95, 0.16, seg=10, color=shade(wood, 0.86)), offset=(0.0, 2.56, 0.0))
        part.place(make_cone(1.10, 0.95, seg=10, color=roof), offset=(0.0, 2.86, 0.0))
        for k in range(4):
            a = k / 4.0 * math.tau + 0.4
            part.place(make_box((0.22, 0.56, 0.05), color=(0.08, 0.08, 0.1)),
                       offset=(math.cos(a) * 0.86, 1.55, math.sin(a) * 0.86), rot=(0.0, -a, 0.0))
        part.place(make_box((0.42, 0.86, 0.07), color=hex_rgb("#a03a2a")), offset=(0.0, 1.35, 0.92))
    elif bid == "struct_trophyhall":
        part.place(make_box((3.4, 2.0, 2.6), color=shade(stone, 0.88)), offset=(0.0, 1.0, 0.0))
        for k in range(3):
            x = -1.25 + 1.25 * k
            part.place(make_cyl(0.16, 0.14, 2.0, seg=8, color=cream), offset=(x, 0.0, 1.12))
        part.place(make_box((3.6, 0.22, 2.84), color=shade(stone, 1.05)), offset=(0.0, 2.08, 0.0))
        part.place(make_box((3.0, 0.5, 2.2), color=roof), offset=(0.0, 2.44, 0.0))
        part.place(make_cone(1.7, 1.0, seg=4, color=shade(roof, 0.86)), offset=(0.0, 2.68, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        for x in (-0.9, 0.9):
            part.place(make_box((0.52, 0.95, 0.06), color=hex_rgb("#7a2a36")), offset=(x, 1.25, 1.33))
            part.place(make_sphere(0.13, seg=7, rings=4, color=(1.0, 0.82, 0.4), emissive=0.6),
                       offset=(x, 1.56, 1.36))
        part.place(make_box((0.54, 0.86, 0.08), color=(0.16, 0.10, 0.08)), offset=(0.0, 0.43, 1.32))
    else:
        # Generic structures by category with seeded variation.
        wall_h = (1.7 + 0.035 * min(lvl, 30)) * size * 0.85
        half = 1.2 * size
        if cat == "Comfort":
            part.place(make_box((half * 2, wall_h, half * 1.7), color=shade(cream, 0.92)),
                       offset=(0.0, wall_h * 0.5, 0.0))
            for x in (-half, half):
                for z in (-half * 0.85, half * 0.85):
                    part.place(make_box((0.22, wall_h, 0.22), color=shade(wood, 0.82)),
                               offset=(x * 0.96, wall_h * 0.5, z * 0.92))
            part.place(make_box((half * 2.06, 0.16, half * 1.76), color=shade(wood, 0.78)),
                       offset=(0.0, wall_h + 0.08, 0.0))
            part.place(make_cone(half * 1.55, wall_h * 0.72, seg=4, color=roof),
                       offset=(0.0, wall_h + 0.14, 0.0), rot=(0.0, math.pi * 0.25, 0.0))
            part.place(make_box((0.62, 1.16, 0.08), color=shade(wood, 0.6)), offset=(0.0, 0.58, half * 0.86))
            for x in (-half * 0.62, half * 0.62):
                part.place(make_box((0.50, 0.46, 0.06), color=glowy, emissive=0.5),
                           offset=(x, wall_h * 0.58, half * 0.86))
            part.place(make_box((0.36, 0.9, 0.36), color=stone), offset=(half * 0.55, wall_h + 0.72, -half * 0.45))
        elif cat == "Defence":
            part.place(make_cyl(half * 1.05, half * 0.9, wall_h * 1.25, seg=10, color=stone),
                       offset=(0.0, 0.0, 0.0))
            for k in range(7):
                a = k / 7.0 * math.tau
                part.place(make_box((0.36, 0.36, 0.30), color=shade(stone, 1.08)),
                           offset=(math.cos(a) * half * 0.88, wall_h * 1.25 + 0.16, math.sin(a) * half * 0.88),
                           rot=(0.0, -a, 0.0))
            part.place(make_box((0.5, 1.2, 0.14), color=shade(stone, 0.7)), offset=(0.0, 0.6, half * 0.92))
            part.place(make_box((0.16, 0.9, 0.16), color=wood), offset=(half * 0.8, wall_h * 1.25 + 0.42, 0.0))
            part.place(make_box((0.7, 0.46, 0.05), color=roof), offset=(half * 0.8 + 0.30, wall_h * 1.25 + 0.86, 0.0))
        elif cat == "Production":
            for x in (-half * 0.86, half * 0.86):
                for z in (-half * 0.6, half * 0.6):
                    part.place(make_box((0.18, wall_h, 0.18), color=shade(wood, 0.8)),
                               offset=(x, wall_h * 0.5, z))
            part.place(make_box((half * 2.2, 0.18, half * 1.7), color=roof),
                       offset=(0.0, wall_h + 0.09, 0.0), rot=(0.08, 0.0, 0.0))
            part.place(make_box((half * 1.5, 0.9, half * 1.0), color=shade(wood, 0.9)),
                       offset=(0.0, 0.45, 0.0))
            part.place(make_cyl(0.26, 0.22, wall_h * 0.8, seg=8, color=stone),
                       offset=(half * 0.5, wall_h, -half * 0.55))
            part.place(make_box((0.70, 0.14, 0.5), color=(0.46, 0.48, 0.52)), offset=(-0.3, 0.97, 0.25))
            part.place(make_sphere(0.16, seg=7, rings=4, color=(1.0, 0.58, 0.2), emissive=0.8),
                       offset=(half * 0.5, wall_h * 1.8 + 0.5, -half * 0.55))
            part.place(make_box((0.5, 0.34, 0.04), color=glowy, emissive=0.4),
                       offset=(-half * 0.35, wall_h * 0.7, half * 0.84))
        else:  # Utility
            if h % 2 == 0:
                part.place(make_cyl(0.95, 0.85, 0.95, seg=10, color=stone), offset=(0.0, 0.0, 0.0))
                part.place(make_cyl(0.72, 0.72, 0.07, seg=10, color=(0.20, 0.42, 0.56), emissive=0.2),
                           offset=(0.0, 0.90, 0.0))
                for x in (-0.80, 0.80):
                    part.place(make_cyl(0.075, 0.065, 1.75, seg=6, color=wood), offset=(x, 0.0, 0.0))
                part.place(make_box((2.0, 0.14, 1.2), color=roof), offset=(0.0, 1.78, 0.0))
                part.place(make_cone(1.15, 0.62, seg=4, color=shade(roof, 0.86)), offset=(0.0, 1.84, 0.0),
                           rot=(0.0, math.pi * 0.25, 0.0))
                part.place(make_cyl(0.04, 0.04, 0.9, seg=5, color=wood), offset=(0.86, 0.9, 0.42))
                part.place(make_sphere(0.14, seg=7, rings=4, color=glowy, emissive=0.9),
                           offset=(0.86, 1.80, 0.42))
            else:
                part.place(make_cyl(0.80, 0.72, 0.55, seg=9, color=stone), offset=(0.0, 0.0, 0.0))
                part.place(make_cyl(0.30, 0.34, 1.5, seg=8, color=shade(wood, 0.85)), offset=(0.0, 0.55, 0.0))
                part.place(make_box((1.1, 0.22, 0.22), color=roof), offset=(0.0, 1.95, 0.0))
                part.place(make_sphere(0.20, seg=8, rings=5, color=glowy, emissive=0.85),
                           offset=(0.0, 2.22, 0.0))
                part.place(make_cone(0.34, 0.36, seg=6, color=shade(roof, 0.8)),                     offset=(0.0, 2.40, 0.0))
    if bid.startswith("struct_breadth_"):
        # Per-structure seeded kit: chimney, lean-to, sign post, lanterns and
        # crates arranged at seeded positions so no two structures are alike.
        r0, r1, r2, r3, r4, r5 = (_rnd(bid, k) for k in range(6))
        half = 1.2 * size
        wall_h = (1.7 + 0.035 * min(lvl, 30)) * size * 0.85
        cx = (-half * 0.9 + half * 1.8 * r0)
        cz = (-half * 0.7 + half * 1.6 * r1)
        part.place(make_cyl(0.16 + 0.10 * r2, 0.13 + 0.08 * r2, 0.8 + 0.9 * r3, seg=7, color=stone),
                   offset=(cx, wall_h, cz))
        part.place(make_box((0.46 + 0.2 * r2, 0.12, 0.46 + 0.2 * r2), color=shade(roof, 0.8)),
                   offset=(cx, wall_h + 0.8 + 0.9 * r3, cz))
        s = 0.65 + 0.5 * r4
        side = -1.0 if r5 < 0.5 else 1.0
        part.place(make_box((1.2 * s, 0.10, 1.0 * s), color=shade(roof, 0.86)),
                   offset=(side * half * 1.55, wall_h * 0.52, 0.0), rot=(0.0, 0.0, side * 0.2))
        for px in (side * half * 1.2, side * half * 1.9):
            part.place(make_cyl(0.05, 0.05, wall_h * 0.52, seg=5, color=shade(wood, 0.8)),
                       offset=(px, 0.0, 0.0))
        part.place(make_cyl(0.04, 0.035, 1.0 + 0.8 * r1, seg=5, color=wood),
                   offset=(half * (0.5 + 0.4 * r0), wall_h, half * (0.4 + 0.4 * r2)))
        part.place(make_box((0.34 + 0.25 * r3, 0.24, 0.03), color=shade(roof, 1.18)),
                   offset=(half * (0.5 + 0.4 * r0), wall_h + 1.0 + 0.8 * r1, half * (0.4 + 0.4 * r2)))
        for k in range(2 + int(r4 * 3)):
            b = r5 * 5.0 + k * 2.3
            part.place(make_cyl(0.16 + 0.06 * r2, 0.14 + 0.05 * r2, 0.42 + 0.14 * r3, seg=7,
                                color=shade(wood, 0.72 + 0.08 * (k % 3))),
                       offset=(math.cos(b) * half * 1.25, 0.0, math.sin(b) * half * 1.25))
    return _main(part)


# ---------------------------------------------------------------------------
# Vehicles (18)
# ---------------------------------------------------------------------------


def _cart(h, name, wheels, roof, long_body=1.6, with_canopy=False, seed=""):
    part = Part("main", "main")
    wood = hex_rgb(["#6b4a2e", "#7a5636", "#5c4028"][h % 3])
    metal = (0.52, 0.54, 0.6)
    c0, c1, c2 = _rnd(seed, 0), _rnd(seed, 1), _rnd(seed, 2)
    long_body *= 0.86 + 0.28 * c0
    wheel_r = (0.30 if wheels == 4 else 0.38) * (0.84 + 0.22 * c1)
    part.place(make_box((1.05, 0.34, long_body), color=wood), offset=(0.0, 0.42, 0.0))
    part.place(make_box((1.10, 0.10, long_body + 0.06), color=shade(wood, 0.78)), offset=(0.0, 0.62, 0.0))
    for x in (-0.58, 0.58):
        for z in (-long_body * 0.32, long_body * 0.32):
            part.place(make_cyl(wheel_r, wheel_r, 0.10,
                                seg=12, color=shade(wood, 0.62)),
                       offset=(x + (0.05 if x > 0 else -0.05), 0.36, z), rot=(0.0, 0.0, math.pi * 0.5))
            part.place(make_cyl(0.10, 0.10, 0.16, seg=7, color=metal),
                       offset=(x + (0.1 if x > 0 else -0.1), 0.36, z), rot=(0.0, 0.0, math.pi * 0.5))
    part.place(make_box((0.08, 0.08, 0.7), color=shade(wood, 0.7)), offset=(0.0, 0.48, long_body * 0.5 + 0.34))
    part.place(make_box((0.76, 0.07, 0.07), color=shade(wood, 0.7)), offset=(0.0, 0.48, long_body * 0.5 + 0.62))
    if with_canopy:
        part.place(make_box((1.12, 0.10, long_body * 0.92), color=shade(roof, 0.85)),
                   offset=(0.0, 1.66, 0.0))
        for x in (-0.50, 0.50):
            for z in (-long_body * 0.42, long_body * 0.42):
                part.place(make_cyl(0.045, 0.045, 1.0, seg=5, color=shade(wood, 0.8)),
                           offset=(x, 0.66, z))
        for k in range(4):
            part.place(make_box((0.06, 0.42, long_body * 0.88), color=shade(roof, 0.95 + 0.05 * (k % 2))),
                       offset=(-0.42 + 0.28 * k, 1.42, 0.0))
    # seeded cargo and a tail pole so every cart/wagon differs.
    for k in range(1 + int(c2 * 3)):
        part.place(make_box((0.42 + 0.16 * c1, 0.36 + 0.20 * c2, 0.46 + 0.20 * c0),
                            color=shade(wood, 0.82 + 0.1 * (k % 2))),
                   offset=((-0.28 + 0.28 * k) * (0.9 + 0.2 * c0), 0.70,
                           (c2 - 0.5) * long_body * 0.4 * k))
    part.place(make_cyl(0.03, 0.03, 0.5 + 0.4 * c0, seg=5, color=shade(wood, 0.7)),
               offset=(0.48, 0.66, -long_body * 0.44))
    return _main(part)


def build_vehicle(row):
    vid = row["id"]
    cat = str(row.get("category", "Mount"))
    name = str(row.get("name", ""))
    h = _hash(vid)
    if cat == "Mount":
        family = "Drake" if "drake" in vid else ("Wolf" if "wolf" in vid else "Pony")
        color = hex_rgb(["#8a6a44", "#5a6270", "#3f6e58", "#7a4a3a"][h % 4])
        part = build_creature(family, color, 1.25, h % 4, vid)[0]
        # saddle and reins
        part.place(make_box((0.62, 0.14, 0.66), color=hex_rgb("#7a2e2a")), offset=(0.0, 1.06, -0.05))
        part.place(make_box((0.30, 0.20, 0.30), color=hex_rgb("#d8ac50")), offset=(0.0, 1.20, 0.22))
        part.place(make_box((0.10, 0.45, 0.10), color=hex_rgb("#3a2a20")), offset=(0.36, 0.78, -0.2))
        return _main(part)
    if cat == "Cart":
        return _cart(h, name, 2 if "handcart" in vid else 4,
                     hex_rgb(["#8c3b2a", "#3f5d6b", "#4c6b3c"][h % 3]),
                     long_body=1.3 if "handcart" in vid else (1.9 if "wagon" in vid else 2.3),
                     with_canopy=("caravan" in vid or "breadth_1" in vid or "breadth_5" in vid), seed=vid)
    if cat == "Boat":
        part = Part("main", "main")
        hull = hex_rgb(["#6b4a2e", "#5c4028", "#4a3a2c"][h % 3])
        trim = hex_rgb(["#c8ccd8", "#d8ac50", "#a03a2a"][h % 3])
        part.place(make_box((2.2, 0.42, 3.6), color=hull), offset=(0.0, 0.32, 0.0))
        part.place(make_cone(1.0, 1.0, seg=4, color=hull), offset=(0.0, 0.12, 1.8),
                   rot=(-math.pi * 0.5, 0.0, math.pi * 0.25), scale=(1.1, 0.42, 1.0))
        part.place(make_box((2.26, 0.10, 3.7), color=trim), offset=(0.0, 0.55, 0.0))
        if "raft" in vid:
            part = Part("main", "main")
            for k in range(6):
                part.place(make_cyl(0.20, 0.20, 3.4, seg=8, color=shade(hull, 0.86 + 0.06 * (k % 3))),
                           offset=(-1.0 + k * 0.40, 0.22, 0.0), rot=(math.pi * 0.5, 0.0, 0.0))
            for z in (-1.2, 0.0, 1.2):
                part.place(make_box((2.6, 0.10, 0.16), color=shade(hull, 0.7)), offset=(0.0, 0.48, z))
            part.place(make_cyl(0.055, 0.05, 1.8, seg=6, color=shade(hull, 0.8)), offset=(0.8, 0.48, -0.4))
            part.place(make_box((0.04, 0.8, 0.9), color=(0.86, 0.84, 0.76)), offset=(0.86, 1.30, -0.36))
        elif "sailboat" in vid or "steamship" in vid:
            mast_h = 2.6 if "sailboat" in vid else 2.0
            part.place(make_cyl(0.10, 0.07, mast_h, seg=7, color=shade(hull, 0.8)), offset=(0.0, 0.5, 0.1))
            part.place(make_box((0.06, mast_h * 0.72, 1.7), color=(0.90, 0.88, 0.80)),
                       offset=(0.0, 0.5 + mast_h * 0.60, -0.55))
            part.place(make_box((0.08, 0.06, 1.86), color=shade(hull, 0.72)), offset=(0.0, 0.52 + mast_h * 0.96, -0.55))
            part.place(make_cyl(0.34, 0.30, 0.9, seg=9, color=trim), offset=(0.0, 0.54, -1.2))
            part.place(make_cyl(0.24, 0.22, 0.6, seg=9, color=shade(trim, 0.7)), offset=(0.0, 1.44, -1.2))
            if "steamship" in vid:
                part.place(make_cyl(0.20, 0.17, 1.0, seg=8, color=shade(trim, 0.55)), offset=(0.6, 0.95, -0.6))
        else:
            part.place(make_box((0.14, 0.55, 1.9), color=shade(hull, 0.8)), offset=(1.06, 0.42, 0.0))
            part.place(make_box((0.14, 0.55, 1.9), color=shade(hull, 0.8)), offset=(-1.06, 0.42, 0.0))
            for s in (-1.0, 1.0):
                part.place(make_cyl(0.045, 0.045, 1.8, seg=5, color=shade(hull, 0.78)),
                           offset=(s * 0.86, 0.60, 0.0), rot=(math.pi * 0.5, 0.0, 0.0))
        b0, b1 = _rnd(vid, 0), _rnd(vid, 1)
        part.place(make_box((0.34 + 0.20 * b1, 0.26 + 0.14 * b0, 0.42 + 0.20 * b1), color=shade(trim, 0.8)),
                   offset=(-0.4 + 0.8 * b0, 0.60 + 0.08 * b1, -0.9 + 1.8 * b1))
        part.place(make_cyl(0.035, 0.03, 1.2 + 0.8 * b0, seg=5, color=shade(hull, 0.75)),
                   offset=(1.12 * (1.0 if b0 > 0.5 else -1.0), 0.50, 1.2 + 0.5 * b1))
        return _main(part)
    # Air
    part = Part("main", "main")
    if "glider" in vid or "breadth_3" in vid:
        frame = hex_rgb("#c8b070")
        cloth = hex_rgb(["#d8d2c0", "#7a4a3a", "#3f6b8a"][h % 3])
        part.place(make_box((4.6, 0.08, 1.2), color=cloth), offset=(0.0, 1.38, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_box((2.0, 0.07, 0.9), color=cloth), offset=(s * 1.1, 1.42, 0.0),
                       rot=(0.0, 0.0, s * -0.22))
        part.place(make_cyl(0.05, 0.05, 2.4, seg=5, color=frame), offset=(-1.2, 1.38, 0.0),
                   rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_box((0.72, 0.34, 1.15), color=frame), offset=(0.0, 0.94, 0.0))
        part.place(make_box((0.08, 0.55, 0.08), color=frame), offset=(0.0, 1.12, 0.0))
        part.place(make_cyl(0.12, 0.12, 0.7, seg=7, color=shade(frame, 0.72)),
                   offset=(0.0, 1.06, -0.82), rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_box((0.05, 0.9, 0.5), color=cloth), offset=(0.0, 1.42, -1.28))
    else:
        env = hex_rgb(["#cfa85a", "#8a4a3a", "#4a6b8a"][h % 3])
        wood = hex_rgb("#6b4a2e")
        part.place(make_sphere(1.15, seg=12, rings=7, color=env), offset=(0.0, 2.25, 0.0),
                   scale=(1.0, 1.12, 1.55))
        for k in range(4):
            a = k / 4.0 * math.tau + 0.6
            part.place(make_box((0.22, 0.95, 0.08), color=hex_rgb("#7a2e2a")),
                       offset=(math.cos(a) * 1.05, 2.25, math.sin(a) * 1.55), rot=(0.0, -a, 0.0))
        part.place(make_box((1.1, 0.62, 1.8), color=wood), offset=(0.0, 0.72, 0.0))
        part.place(make_box((1.16, 0.10, 1.9), color=shade(wood, 0.8)), offset=(0.0, 1.06, 0.0))
        for x in (-0.48, 0.48):
            for z in (-0.75, 0.75):
                part.place(make_cyl(0.035, 0.035, 0.55, seg=5, color=shade(wood, 0.65)), offset=(x, 1.06, z))
        part.place(make_box((0.06, 0.7, 1.2), color=env), offset=(0.0, 2.25, -1.95))
        part.place(make_box((1.5, 0.06, 0.55), color=env), offset=(0.0, 2.25, -1.95))
        part.place(make_sphere(0.20, seg=8, rings=5, color=(1.0, 0.85, 0.5), emissive=0.9),
                   offset=(0.0, 0.72, 0.95))
    a0, a1, a2 = _rnd(vid, 0), _rnd(vid, 1), _rnd(vid, 2)
    wood = hex_rgb("#6b4a2e")
    part.place(make_box((0.5 + 0.4 * a0, 0.42 + 0.2 * a1, 0.6 + 0.3 * a2), color=shade(wood, 0.78)),
               offset=(0.0, 1.22, -0.8 - 0.4 * a0))
    part.place(make_cyl(0.025, 0.02, 0.9 + 0.5 * a2, seg=5, color=shade(wood, 0.65)),
               offset=(0.52 + 0.2 * a1, 1.06, 0.5 + 0.3 * a0))
    part.place(make_box((0.36, 0.22, 0.03), color=hex_rgb(["#c8402a", "#e0b040", "#3a8a8a"][int(a1 * 3) % 3])),
               offset=(0.52 + 0.2 * a1, 1.94 + 0.5 * a2, 0.5 + 0.3 * a0))
    return _main(part)


# ---------------------------------------------------------------------------
# Ship stages (6 modules of the player's rocket)
# ---------------------------------------------------------------------------


def build_ship(sid):
    part = Part("main", "main")
    hull = (0.82, 0.84, 0.88)
    dark = (0.24, 0.26, 0.32)
    accent = (0.9, 0.48, 0.18)
    glow = (0.45, 0.86, 1.0)
    if sid == "ship_hull":
        part.place(make_cyl(0.78, 0.72, 1.35, seg=12, color=hull), offset=(0.0, 0.28, 0.0))
        part.place(make_cyl(0.74, 0.50, 0.42, seg=12, color=shade(hull, 0.9)), offset=(0.0, 1.63, 0.0))
        part.place(make_cyl(0.52, 0.30, 0.16, seg=12, color=dark), offset=(0.0, 1.99, 0.0))
        part.place(make_cyl(0.80, 0.80, 0.08, seg=12, color=accent), offset=(0.0, 0.86, 0.0))
        part.place(make_cyl(0.80, 0.80, 0.05, seg=12, color=accent), offset=(0.0, 1.40, 0.0))
        for k in range(3):
            a = k / 3.0 * math.tau + 0.5
            part.place(make_box((0.10, 0.72, 0.62), color=accent),
                       offset=(math.cos(a) * 0.86, 0.30, math.sin(a) * 0.86), rot=(0.0, -a + math.pi * 0.5, 0.0))
        for k in range(4):
            a = k / 4.0 * math.tau + 0.3
            part.place(make_box((0.22, 0.26, 0.05), color=glow, emissive=0.8),
                       offset=(math.cos(a) * 0.70, 1.16, math.sin(a) * 0.70), rot=(0.0, -a + math.pi * 0.5, 0.0))
        part.place(make_box((0.30, 0.95, 0.08), color=dark), offset=(0.0, 0.86, 0.76))
        part.place(make_box((0.20, 0.32, 0.04), color=glow, emissive=0.6), offset=(0.0, 1.10, 0.81))
    elif sid == "ship_engine":
        part.place(make_cyl(0.66, 0.74, 0.70, seg=12, color=dark), offset=(0.0, 0.20, 0.0))
        part.place(make_cyl(0.55, 0.42, 0.42, seg=12, color=shade(dark, 1.25)), offset=(0.0, 0.90, 0.0))
        for k in range(3):
            a = k / 3.0 * math.tau + 0.4
            x, z = math.cos(a) * 0.34, math.sin(a) * 0.34
            part.place(make_cyl(0.20, 0.24, 0.34, seg=10, color=(0.55, 0.57, 0.64)), offset=(x, 0.10, z))
            part.place(make_cyl(0.24, 0.15, 0.22, seg=10, color=shade(accent, 0.8)), offset=(x, -0.12, z))
            part.place(make_cyl(0.15, 0.11, 0.10, seg=10, color=glow, emissive=1.0), offset=(x, -0.14, z))
        part.place(make_cyl(0.74, 0.74, 0.10, seg=12, color=accent), offset=(0.0, 0.70, 0.0))
        for k in range(4):
            a = k / 4.0 * math.tau
            part.place(make_cyl(0.055, 0.055, 0.75, seg=6, color=(0.62, 0.64, 0.70)),
                       offset=(math.cos(a) * 0.58, 0.30, math.sin(a) * 0.58))
    elif sid == "ship_life":
        part.place(make_box((1.20, 0.86, 0.86), color=shade(hull, 0.9)), offset=(0.0, 0.54, 0.0))
        for x in (-0.34, 0.34):
            part.place(make_cyl(0.26, 0.26, 0.94, seg=10, color=(0.42, 0.68, 0.72)),
                       offset=(x, 0.20, 0.62))
            part.place(make_sphere(0.26, seg=9, rings=5, color=shade((0.42, 0.68, 0.72), 1.12)),
                       offset=(x, 1.14, 0.62), scale=(1.0, 0.55, 1.0))
        for k in range(4):
            part.place(make_box((0.28, 0.05, 0.06), color=dark), offset=(-0.30 + 0.20 * k, 0.80, 0.44))
        part.place(make_box((0.84, 0.20, 0.05), color=glow, emissive=0.9), offset=(0.0, 0.58, 0.445))
        part.place(make_cyl(0.10, 0.08, 0.32, seg=7, color=accent), offset=(0.0, 0.94, -0.18))
        part.place(make_cyl(0.22, 0.16, 0.10, seg=8, color=dark), offset=(0.0, 1.24, -0.18))
    elif sid == "ship_cargo":
        part.place(make_box((1.36, 0.96, 1.04), color=shade(hull, 0.86)), offset=(0.0, 0.54, 0.0))
        for k in range(3):
            part.place(make_box((0.34, 0.70, 0.86), color=shade(accent, 0.8 + 0.1 * k)),
                       offset=(-0.44 + 0.44 * k, 0.50, 0.58))
            part.place(make_box((0.36, 0.08, 0.88), color=dark), offset=(-0.44 + 0.44 * k, 0.88, 0.58))
        for x in (-0.60, 0.60):
            part.place(make_box((0.10, 1.0, 1.08), color=dark), offset=(x, 0.54, 0.0))
        part.place(make_box((1.42, 0.12, 1.10), color=accent), offset=(0.0, 1.06, 0.0))
        part.place(make_box((0.28, 0.16, 0.04), color=glow, emissive=0.8), offset=(0.0, 0.16, 0.54))
    elif sid == "ship_gear":
        part.place(make_box((1.10, 0.40, 1.10), color=dark), offset=(0.0, 0.62, 0.0))
        for k in range(3):
            a = k / 3.0 * math.tau + 0.5
            x, z = math.cos(a) * 0.62, math.sin(a) * 0.62
            part.place(make_box((0.14, 0.72, 0.14), color=(0.55, 0.57, 0.64)),
                       offset=(x * 1.12, 0.20, z * 1.12), rot=(math.sin(a) * 0.35, 0.0, -math.cos(a) * 0.35))
            part.place(make_cyl(0.30, 0.26, 0.08, seg=10, color=shade(accent, 0.8)),
                       offset=(x * 1.5, 0.0, z * 1.5))
            part.place(make_cyl(0.08, 0.08, 0.42, seg=7, color=(0.62, 0.64, 0.70)),
                       offset=(x * 0.94, 0.46, z * 0.94), rot=(math.sin(a) * 0.35, 0.0, -math.cos(a) * 0.35))
        part.place(make_cyl(0.36, 0.30, 0.22, seg=10, color=shade(hull, 0.9)), offset=(0.0, 0.80, 0.0))
        part.place(make_box((0.46, 0.04, 0.06), color=glow, emissive=0.8), offset=(0.0, 0.84, 0.34))
    else:  # ship_systems
        part.place(make_box((1.0, 0.82, 0.9), color=shade(hull, 0.86)), offset=(0.0, 0.50, 0.0))
        part.place(make_box((0.9, 0.16, 0.8), color=dark), offset=(0.0, 0.98, 0.0))
        part.place(make_sphere(0.30, seg=10, rings=6, color=glow, emissive=1.0), offset=(0.0, 1.24, 0.0))
        for k in range(3):
            a = k / 3.0 * math.tau
            part.place(make_box((0.06, 0.36, 0.20), color=dark),
                       offset=(math.cos(a) * 0.34, 1.24, math.sin(a) * 0.34), rot=(0.0, -a, 0.0))
        part.place(make_cyl(0.045, 0.030, 0.86, seg=6, color=(0.62, 0.64, 0.70)), offset=(0.44, 1.0, -0.28))
        part.place(make_cone(0.42, 0.30, seg=10, color=(0.78, 0.80, 0.86)),
                   offset=(0.44, 1.86, -0.28), rot=(2.35, 0.0, 0.0))
        part.place(make_sphere(0.07, seg=6, rings=4, color=glow, emissive=1.0), offset=(0.44, 1.98, -0.44))
        part.place(make_box((0.05, 0.40, 0.05), color=accent), offset=(-0.42, 1.28, -0.20))
        part.place(make_sphere(0.07, seg=6, rings=4, color=(1.0, 0.5, 0.3), emissive=1.0),
                   offset=(-0.42, 1.70, -0.20))
        part.place(make_box((0.62, 0.42, 0.05), color=(0.16, 0.24, 0.36)), offset=(0.0, 0.54, 0.46))
        for i in range(3):
            part.place(make_box((0.48, 0.05, 0.04), color=glow, emissive=0.8), offset=(-0.02, 0.44 + 0.13 * i, 0.49))
    return _main(part)


# ---------------------------------------------------------------------------
# Creatures: pets (48), animals (60), quarry (30)
# ---------------------------------------------------------------------------

CREATURE_KINDS = {
    "Wolf": "mammal", "Cat": "mammal", "Fox": "mammal", "Bear": "mammal",
    "Boar": "mammal", "Deer": "mammal", "Hare": "mammal", "Ox": "mammal",
    "Ram": "mammal", "Pony": "mammal", "Beast": "mammal", "Drake": "drake",
    "Raptor": "raptor", "Lizard": "lizard", "Serpent": "serpent",
    "Owl": "bird", "Falcon": "bird", "Phoenix": "phoenix", "Moth": "moth",
    "Crab": "crab", "Turtle": "turtle", "Beetle": "beetle",
    "Sprite": "sprite", "Wisp": "wisp", "Golem": "golem",
}

FAMILY_COLORS = {
    "Wolf": "#7d8494", "Cat": "#b8844a", "Fox": "#c86a2a", "Bear": "#6b4a32",
    "Boar": "#7a5a44", "Deer": "#a87c52", "Hare": "#b8ada0", "Ox": "#6a5a4a",
    "Ram": "#c0b8a8", "Pony": "#9a7248", "Beast": "#6a5a48", "Drake": "#3f7a6a",
    "Raptor": "#a07a3a", "Lizard": "#4a8a4a", "Serpent": "#3f7a5a", "Owl": "#8a7458",
    "Falcon": "#6a7a8a", "Phoenix": "#d86a2a", "Moth": "#b8a07a", "Crab": "#c04a3a",
    "Turtle": "#5a8a5a", "Beetle": "#4a4a6a", "Sprite": "#7ad8ff", "Wisp": "#c89aff",
    "Golem": "#7a7a86",
}


def build_creature(family, color, size, variant, seed_text=""):
    """One-part creature model. Returns [Part('main','main')].

    ``seed_text`` (the entity id) drives proportions, spotting and a crest so
    that every pet/animal/quarry entry has its own geometry.
    """
    name = str(family)
    kind = CREATURE_KINDS.get(name, "mammal")
    base = hex_rgb(color) if not isinstance(color, (tuple, list)) else color
    pick = (_hash(seed_text) % 4) if seed_text else (variant % 4)
    accent = hex_rgb(["#e8d8b0", "#ffd27a", "#9ae8ff", "#ff9ad8"][pick])
    dark = shade(base, 0.58)
    s = float(size)
    part = Part("main", "main")

    def body_mammal():
        part.place(make_sphere(0.42, seg=10, rings=6, color=base), offset=(0.0, 0.68, 0.0),
                   scale=(0.80, 0.80, 1.42))
        part.place(make_sphere(0.28, seg=9, rings=5, color=shade(base, 0.9)), offset=(0.0, 0.82, 0.52),
                   scale=(0.86, 0.90, 1.0))
        part.place(make_sphere(0.24, seg=9, rings=5, color=base), offset=(0.0, 1.02, 0.74),
                   scale=(0.92, 0.88, 1.08))
        part.place(make_box((0.18, 0.14, 0.24), color=shade(base, 0.82)), offset=(0.0, 0.96, 0.94))
        part.place(make_sphere(0.055, seg=6, rings=4, color=(0.1, 0.1, 0.12)), offset=(0.0, 0.99, 1.06))
        for sd in (-1.0, 1.0):
            part.place(make_sphere(0.032, seg=5, rings=3, color=accent, emissive=0.9),
                       offset=(sd * 0.115, 1.08, 0.88))
            if name in ("Deer", "Ram"):
                part.place(make_cone(0.04, 0.32, seg=5, color=shade(accent, 0.8)),
                           offset=(sd * 0.13, 1.12, 0.74), rot=(0.0, 0.0, -sd * 0.45))
                if name == "Deer":
                    part.place(make_cone(0.03, 0.22, seg=5, color=shade(accent, 0.8)),
                               offset=(sd * 0.24, 1.30, 0.74), rot=(0.0, 0.0, -sd * 0.9))
            elif name == "Hare":
                part.place(make_cone(0.055, 0.34, seg=5, color=base),
                           offset=(sd * 0.10, 1.20, 0.72), rot=(0.0, 0.0, -sd * 0.16))
            else:
                part.place(make_cone(0.075, 0.20, seg=5, color=shade(base, 0.84)),
                           offset=(sd * 0.14, 1.12, 0.72), rot=(0.0, 0.0, -sd * 0.42))
        if name == "Boar":
            for sd in (-1.0, 1.0):
                part.place(make_cone(0.035, 0.16, seg=4, color=accent),
                           offset=(sd * 0.07, 0.92, 1.02), rot=(0.4, 0.0, sd * 0.2))
        if name == "Cat" or name == "Fox" or name == "Wolf":
            legs = [(-0.24, 0.42, 0.42), (0.24, 0.42, 0.42), (-0.24, 0.42, -0.36), (0.24, 0.42, -0.36)]
            for i, (x, y, z) in enumerate(legs):
                part.place(make_cyl(0.085, 0.07, 0.52, seg=6, color=shade(base, 0.86 if i < 2 else 0.76)),
                           offset=(x, 0.0, z))
                part.place(make_box((0.16, 0.09, 0.22), color=dark), offset=(x, 0.02, z + 0.04))
        else:
            legs = [(-0.22, 0.44, 0.40), (0.22, 0.44, 0.40), (-0.22, 0.44, -0.34), (0.22, 0.44, -0.34)]
            for i, (x, y, z) in enumerate(legs):
                part.place(make_cyl(0.10, 0.085, 0.50, seg=6, color=shade(base, 0.82 if i < 2 else 0.72)),
                           offset=(x, 0.0, z))
                part.place(make_box((0.18, 0.10, 0.24), color=dark), offset=(x, 0.02, z + 0.04))
        # tail
        if name == "Fox":
            part.place(make_cone(0.16, 0.62, seg=7, color=shade(base, 1.1)),
                       offset=(0.0, 0.76, -0.54), rot=(-2.2, 0.0, 0.0))
        else:
            part.place(make_cone(0.075, 0.48, seg=6, color=dark),
                       offset=(0.0, 0.72, -0.52), rot=(-1.95, 0.0, 0.0))
        if name in ("Pony", "Bear", "Ox"):
            part.place(make_sphere(0.34, seg=8, rings=5, color=shade(base, 0.94)),
                       offset=(0.0, 0.94, -0.20), scale=(0.72, 0.40, 1.0))

    if kind == "mammal":
        body_mammal()
    elif kind in ("drake", "raptor"):
        part.place(make_sphere(0.44, seg=10, rings=6, color=base), offset=(0.0, 0.90, 0.0),
                   scale=(0.78, 0.74, 1.55))
        part.place(make_cyl(0.16, 0.12, 0.64, seg=7, color=base),
                   offset=(0.0, 1.04, 0.42), rot=(-0.75, 0.0, 0.0))
        part.place(make_box((0.30, 0.22, 0.44), color=shade(base, 0.9)), offset=(0.0, 1.46, 0.82))
        for sd in (-1.0, 1.0):
            part.place(make_cone(0.06, 0.32, seg=5, color=accent),
                       offset=(sd * 0.12, 1.56, 0.72), rot=(-0.5, 0.0, -sd * 0.3))
            part.place(make_sphere(0.04, seg=5, rings=3, color=(1.0, 0.7, 0.2), emissive=1.0),
                       offset=(sd * 0.14, 1.52, 0.96))
            if kind == "drake":
                part.place(make_box((0.95, 0.06, 0.62), color=shade(base, 0.78)),
                           offset=(sd * 0.62, 1.10, -0.05), rot=(0.0, 0.0, sd * 0.35))
                part.place(make_box((0.65, 0.05, 0.44), color=shade(base, 0.68)),
                           offset=(sd * 1.02, 1.28, -0.22), rot=(0.0, 0.0, sd * 0.65))
            else:
                part.place(make_cone(0.16, 0.44, seg=6, color=shade(base, 0.8)),
                           offset=(sd * 0.26, 1.16, 0.20), rot=(0.6, 0.0, -sd * 0.45))
        for i, (x, z) in enumerate([(-0.24, 0.36), (0.24, 0.36), (-0.24, -0.38), (0.24, -0.38)]):
            part.place(make_cyl(0.11, 0.085, 0.66, seg=6, color=shade(base, 0.8)),
                       offset=(x, 0.0, z))
            part.place(make_box((0.20, 0.10, 0.28), color=dark), offset=(x, 0.02, z + 0.06))
            for c in (-1.0, 0.0, 1.0):
                part.place(make_cone(0.028, 0.10, seg=4, color=accent),
                           offset=(x + c * 0.06, 0.0, z + 0.20), rot=(1.4, 0.0, 0.0))
        for k in range(4):
            part.place(make_cone(0.07, 0.42, seg=6, color=dark),
                       offset=(0.0, 1.24, 0.12 - 0.30 * k), rot=(0.25, 0.0, 0.0))
        part.place(make_cone(0.14, 1.10, seg=7, color=shade(base, 0.86)),
                   offset=(0.0, 0.82, -0.52), rot=(-1.65, 0.0, 0.0))
        for k in range(3):
            part.place(make_cone(0.07, 0.26, seg=5, color=accent),
                       offset=(0.0, 0.72 - 0.12 * k, -1.28 - 0.24 * k), rot=(-1.75, 0.0, 0.0))
    elif kind in ("lizard", "serpent"):
        n = 7 if kind == "serpent" else 5
        for k in range(n):
            t = k / float(n - 1)
            z = 0.94 - 1.90 * t
            x = math.sin(t * 5.2) * (0.34 if kind == "serpent" else 0.14)
            r = 0.30 - 0.14 * t
            part.place(make_sphere(r, seg=9, rings=5, color=shade(base, 0.86 + 0.14 * (k % 2))),
                       offset=(x, 0.34 + 0.10 * math.cos(t * 6.0) + 0.08 * (1.0 - t), z),
                       scale=(1.0, 0.84, 1.18))
        hx = math.sin(0.0) * 0.34
        part.place(make_sphere(0.26, seg=9, rings=5, color=base), offset=(hx, 0.62, 1.04),
                   scale=(0.9, 0.76, 1.22))
        part.place(make_box((0.22, 0.14, 0.28), color=shade(base, 0.86)), offset=(hx, 0.58, 1.30))
        for sd in (-1.0, 1.0):
            part.place(make_sphere(0.036, seg=5, rings=3, color=accent, emissive=0.9),
                       offset=(hx + sd * 0.11, 0.70, 1.14))
        if kind == "serpent":
            part.place(make_box((0.62, 0.10, 0.46), color=shade(base, 0.76)),
                       offset=(hx, 0.68, 1.18), rot=(0.25, 0.0, 0.0))
        else:
            for sd in (-1.0, 1.0):
                for z in (0.30, -0.42):
                    part.place(make_cyl(0.075, 0.06, 0.32, seg=6, color=dark),
                               offset=(sd * 0.30, 0.0, z), rot=(0.0, 0.0, -sd * 0.35))
                part.place(make_sphere(0.036, seg=5, rings=3, color=accent, emissive=0.8),
                           offset=(sd * 0.18, 0.84, 0.94))
        part.place(make_cone(0.10, 0.40, seg=6, color=dark), offset=(0.0, 0.40, -1.02), rot=(-1.6, 0.0, 0.0))
    elif kind in ("bird", "phoenix"):
        fire = kind == "phoenix"
        body_col = hex_rgb("#d85a2a") if fire else base
        part.place(make_sphere(0.32, seg=9, rings=6, color=body_col), offset=(0.0, 0.86, 0.0),
                   scale=(0.86, 0.90, 1.25))
        part.place(make_sphere(0.21, seg=9, rings=5, color=shade(body_col, 1.08)),
                   offset=(0.0, 1.26, 0.34))
        part.place(make_cone(0.085, 0.26, seg=6, color=hex_rgb("#e8b03a") if fire else accent),
                   offset=(0.0, 1.22, 0.48), rot=(math.pi * 0.5, 0.0, 0.0))
        for sd in (-1.0, 1.0):
            part.place(make_sphere(0.036, seg=5, rings=3, color=accent, emissive=0.9),
                       offset=(sd * 0.10, 1.32, 0.46))
            part.place(make_box((0.86, 0.07, 0.56), color=shade(body_col, 0.78 if not fire else 1.05)),
                       offset=(sd * 0.58, 0.94, 0.0),
                       rot=(0.0, 0.0, sd * (0.48 if fire else 0.25)))
            if fire:
                part.place(make_cone(0.10, 0.66, seg=5, color=(1.0, 0.5, 0.16), emissive=0.9),
                           offset=(sd * 0.92, 1.24, -0.08), rot=(0.0, 0.0, -sd * 0.9))
                for k in range(3):
                    part.place(make_cone(0.08, 0.50, seg=5, color=(1.0, 0.62, 0.2), emissive=0.9),
                               offset=(-0.16 + 0.16 * k, 0.72, -0.44), rot=(-1.9 + 0.2 * k, 0.0, 0.0))
            part.place(make_cyl(0.035, 0.03, 0.46, seg=5, color=hex_rgb("#d8a03a")),
                       offset=(sd * 0.14, 0.0, 0.04))
            part.place(make_box((0.16, 0.05, 0.24), color=hex_rgb("#d8a03a")), offset=(sd * 0.14, 0.02, 0.10))
        if not fire:
            for k in range(3):
                part.place(make_box((0.16, 0.05, 0.46), color=shade(body_col, 0.72)),
                           offset=(-0.14 + 0.14 * k, 0.82, -0.46), rot=(-0.25, (k - 1) * 0.2, 0.0))
        else:
            for k in range(4):
                part.place(make_cone(0.07, 0.36, seg=5, color=(1.0, 0.78, 0.3), emissive=1.0),
                           offset=(0.0, 1.48, 0.20 - 0.10 * k), rot=(0.25 * k, 0.0, 0.0))
    elif kind == "moth":
        part.place(make_sphere(0.20, seg=8, rings=5, color=shade(base, 0.8)), offset=(0.0, 1.10, 0.0),
                   scale=(0.8, 1.3, 0.9))
        for sd in (-1.0, 1.0):
            part.place(make_box((0.86, 0.05, 0.72), color=base),
                       offset=(sd * 0.58, 1.26, 0.06), rot=(0.15, 0.0, sd * 0.35))
            part.place(make_box((0.62, 0.045, 0.52), color=shade(base, 0.8)),
                       offset=(sd * 0.46, 0.98, 0.0), rot=(0.1, 0.0, sd * 0.55))
            part.place(make_sphere(0.11, seg=6, rings=4, color=accent, emissive=0.5),
                       offset=(sd * 0.58, 1.29, 0.10))
            part.place(make_sphere(0.032, seg=5, rings=3, color=accent, emissive=0.9),
                       offset=(sd * 0.055, 1.38, 0.16))
            part.place(make_cone(0.02, 0.36, seg=4, color=dark),
                       offset=(sd * 0.06, 1.46, 0.06), rot=(0.3, 0.0, -sd * 0.35))
    elif kind in ("crab", "turtle", "beetle"):
        shell = base if kind != "turtle" else hex_rgb("#4a7a4a")
        part.place(make_sphere(0.52, seg=10, rings=6, color=shell), offset=(0.0, 0.46, 0.0),
                   scale=(1.05, 0.62, 1.20))
        if kind == "turtle":
            for k in range(5):
                part.place(make_box((0.14, 0.05, 0.44), color=shade(shell, 0.7)),
                           offset=(-0.32 + 0.16 * k, 0.72, 0.0))
        elif kind == "beetle":
            part.place(make_box((0.05, 0.04, 0.96), color=shade(shell, 0.55)), offset=(0.0, 0.77, 0.0))
            part.place(make_cone(0.075, 0.34, seg=5, color=shade(shell, 0.5)),
                       offset=(0.0, 0.66, 0.62), rot=(0.35, 0.0, 0.0))
        part.place(make_sphere(0.20, seg=8, rings=5, color=shade(base, 0.86)),
                   offset=(0.0, 0.46, 0.58), scale=(1.0, 0.8, 1.0))
        for sd in (-1.0, 1.0):
            part.place(make_sphere(0.036, seg=5, rings=3, color=accent, emissive=0.9),
                       offset=(sd * 0.10, 0.54, 0.72))
        if kind == "crab":
            for sd in (-1.0, 1.0):
                part.place(make_cyl(0.07, 0.06, 0.42, seg=6, color=shade(base, 0.84)),
                           offset=(sd * 0.44, 0.36, 0.30), rot=(0.0, 0.0, sd * -0.8))
                part.place(make_sphere(0.17, seg=7, rings=4, color=shade(base, 1.06)),
                           offset=(sd * 0.70, 0.44, 0.42), scale=(0.9, 0.7, 1.25))
                for z in (-0.34, 0.04):
                    part.place(make_cyl(0.05, 0.04, 0.28, seg=5, color=dark),
                               offset=(sd * 0.42, 0.0, z), rot=(0.0, 0.0, -sd * 0.9))
        else:
            for sd in (-1.0, 1.0):
                for z in (-0.34, 0.30):
                    part.place(make_cyl(0.075, 0.06, 0.28, seg=6, color=dark),
                               offset=(sd * 0.40, 0.0, z), rot=(0.0, 0.0, -sd * 0.7))
    elif kind in ("sprite", "wisp"):
        part.place(make_sphere(0.28, seg=10, rings=6, color=base, emissive=1.0), offset=(0.0, 0.92, 0.0))
        part.place(make_sphere(0.16, seg=8, rings=5, color=shade(base, 1.2), emissive=1.2),
                   offset=(0.0, 0.92, 0.0))
        for k in range(4):
            a = k / 4.0 * math.tau
            part.place(make_gem(0.07, 0.26, accent, emissive=1.0, seg=5),
                       offset=(math.cos(a) * 0.42, 0.92 + 0.14 * (k % 2), math.sin(a) * 0.42))
        for sd in (-1.0, 1.0):
            part.place(make_sphere(0.045, seg=6, rings=4, color=(0.1, 0.1, 0.14)),
                       offset=(sd * 0.10, 0.99, 0.24))
        part.place(make_cone(0.18, 0.44, seg=6, color=shade(base, 0.9), emissive=0.6),
                   offset=(0.0, 0.62, 0.0), rot=(math.pi, 0.0, 0.0))
    else:  # golem / unknown
        rock = base
        part.place(make_box((0.86, 0.82, 0.62), color=rock), offset=(0.0, 0.90, 0.0))
        part.place(make_box((0.42, 0.34, 0.42), color=shade(rock, 0.86)), offset=(0.0, 1.46, 0.04))
        part.place(make_box((0.62, 0.16, 0.48), color=shade(rock, 1.1)), offset=(0.0, 1.34, 0.0))
        for sd in (-1.0, 1.0):
            part.place(make_box((0.32, 0.78, 0.38), color=shade(rock, 0.9)),
                       offset=(sd * 0.60, 0.84, 0.06), rot=(0.0, 0.0, sd * 0.12))
            part.place(make_sphere(0.24, seg=7, rings=4, color=shade(rock, 0.8)),
                       offset=(sd * 0.68, 0.36, 0.10))
            part.place(make_box((0.30, 0.52, 0.40), color=shade(rock, 0.82)),
                       offset=(sd * 0.26, 0.26, 0.0))
            part.place(make_sphere(0.05, seg=6, rings=4, color=accent, emissive=1.0),
                       offset=(sd * 0.11, 1.48, 0.25))
        part.place(make_gem(0.14, 0.36, accent, emissive=1.0, seg=6), offset=(0.0, 0.94, 0.34))

    if seed_text:
        # Entity-seeded markings, crest and proportions give each creature its
        # own silhouette and pattern.
        r0, r1, r2 = _rnd(seed_text, 0), _rnd(seed_text, 1), _rnd(seed_text, 2)
        spot_col = accent if (_hash(seed_text) % 2) else shade(base, 1.22)
        n_spots = 2 + int(r0 * 3)
        for k in range(n_spots):
            t = (k + 0.5) / float(n_spots)
            part.place(make_sphere(0.07 + 0.05 * r1, seg=6, rings=4, color=spot_col, emissive=0.25),
                       offset=((0.15 + 0.13 * r2) * (1.0 if k % 2 else -1.0), 0.88 - 0.05 * k,
                               0.34 - 0.46 * t),
                       scale=(0.9, 0.42, 1.15))
        part.place(make_cone(0.05 + 0.05 * r2, 0.24 + 0.36 * r1, seg=5, color=shade(base, 0.72 + 0.1 * r0)),
                   offset=(0.0, 1.06 + 0.12 * r0, 0.08 - 0.22 * r2), rot=(-0.3 - 0.45 * r1, 0.0, 0.0))
        res = _scaled([part], s * (0.93 + 0.14 * r1))
        q = res[0]
        sx, sy, sz = 0.93 + 0.15 * r0, 0.95 + 0.11 * r1, 0.93 + 0.15 * r2
        q.verts = [(v[0] * sx, v[1] * sy, v[2] * sz, v[3], v[4], v[5], v[6], v[7],
                    v[8], v[9], v[10], v[11], v[12]) for v in q.verts]
        return res
    return _scaled([part], s)


def _scaled(parts, s):
    out = []
    for p in parts:
        q = Part(p.name, p.role)
        q.verts = [(v[0] * s, v[1] * s, v[2] * s, v[3], v[4], v[5], v[6], v[7],
                    v[8], v[9], v[10], v[11], v[12]) for v in p.verts]
        q.idx = list(p.idx)
        out.append(q)
    return out

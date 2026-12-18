"""Sculpted hero builder (reference model for Dionite).

Builds a curved, multi-part armoured adventurer with a sculpted face, open-face
helmet, layered breastplate, folded cloak, shaped arms and legs with articulated
fingers, knee cops, greaves and boots.  Geometry comes from model_smooth.py so
every surface is lofted/lathed/swept with smooth normals and metre UVs.

Runtime pivots (see docs/MODEL-PIPELINE.md):
  torso  pivot at waist, y = 0, shoulders near y = +0.54
  head   pivot at neck,  y = 0, crown near y = +0.47
  arm_l/arm_r  pivot at shoulder, hanging to about y = -0.75
  leg_l/leg_r  pivot at hip, sole near y = -0.80
"""
import math

import model_smooth as sm
from model_kit import (MAT_FABRIC, MAT_LEATHER, MAT_METAL, MAT_NONE, Part,
                       hex_rgb, shade)
from model_sculpt import (add, add_pair, band, brighten, clamp, ell, gauss,
                          interp_keys, mixc, smoothstep)

HUMANOID_ROLES = ("torso", "head", "arm_l", "arm_r", "leg_l", "leg_r")


def _palette(spec):
    return {
        "primary": hex_rgb(spec.get("primary", "#5d6c8a")),
        "secondary": hex_rgb(spec.get("secondary", "#333a4c")),
        "metal": hex_rgb(spec.get("metal", "#b9c0ce")),
        "accent": hex_rgb(spec.get("accent", "#d8a94e")),
        "glow": hex_rgb(spec.get("glow", "#ffd88a")),
        "skin": hex_rgb(spec.get("skin", "#d2a37c")),
        "cloak": hex_rgb(spec.get("cloak", spec.get("secondary", "#7a2e36"))),
        # Cabochon jewels: a saturated stone that stays coloured under full sun
        # (pale glow tints blow out to white after the tonemap).
        "jewel": hex_rgb(spec.get("jewel", "#24638f")),
        "bulk": float(spec.get("bulk", 1.0)),
    }


# ---------------------------------------------------------------------------
# Torso: body, breastplate, cloak, cowl, belt, tunic, tassets, tabard
# ---------------------------------------------------------------------------


def _build_torso(torso, p, seed_text):
    prim, sec, metal, accent = p["primary"], p["secondary"], p["metal"], p["accent"]
    glow, cloak, b = p["glow"], p["cloak"], p["bulk"]
    jewel = p["jewel"]
    metal_dark = shade(metal, 0.66)
    dark_leather = shade(sec, 0.5)

    # ---- Torso under-suit -------------------------------------------------
    spine = [(0.0, -0.17, 0.0), (0.0, -0.04, 0.0), (0.0, 0.10, 0.004),
             (0.0, 0.25, 0.012), (0.0, 0.39, 0.016), (0.0, 0.50, 0.008),
             (0.0, 0.585, -0.004), (0.0, 0.625, 0.0)]

    def body_sec(t):
        k = interp_keys([
            (0.00, {"rx": 0.205 * b, "ry": 0.150 * b, "exp": 2.1}),
            (0.15, {"rx": 0.190 * b, "ry": 0.140 * b, "exp": 2.1}),
            (0.34, {"rx": 0.200 * b, "ry": 0.146 * b, "exp": 2.1}),
            (0.55, {"rx": 0.250 * b, "ry": 0.172 * b, "exp": 2.15}),
            (0.76, {"rx": 0.305 * b, "ry": 0.196 * b, "exp": 2.2}),
            (0.90, {"rx": 0.330 * b, "ry": 0.188 * b, "exp": 2.2}),
            (0.97, {"rx": 0.235 * b, "ry": 0.152 * b, "exp": 2.0}),
            (1.00, {"rx": 0.115, "ry": 0.112, "exp": 2.0}),
        ], t)
        return k

    add(torso, sm.loft(spine, body_sec, seg=28, steps=5, ref=(0.0, 0.0, 1.0)),
        sec, MAT_FABRIC,
        color_fn=lambda x, y, z: mixc(sec, shade(sec, 0.78), clamp(0.5 - y * 0.8)))

    # ---- Sculpted breastplate shell ---------------------------------------
    plate_spine = [(0.0, 0.175, 0.006), (0.0, 0.27, 0.012), (0.0, 0.39, 0.018),
                   (0.0, 0.49, 0.010), (0.0, 0.555, 0.0)]

    def plate_sec(t):
        return interp_keys([
            (0.00, {"rx": 0.228 * b, "ry": 0.160 * b, "exp": 2.3}),
            (0.30, {"rx": 0.270 * b, "ry": 0.190 * b, "exp": 2.4}),
            (0.62, {"rx": 0.316 * b, "ry": 0.218 * b, "exp": 2.45}),
            (0.84, {"rx": 0.334 * b, "ry": 0.198 * b, "exp": 2.35}),
            (1.00, {"rx": 0.255 * b, "ry": 0.150 * b, "exp": 2.2}),
        ], t)

    plate = sm.loft(plate_spine, plate_sec, seg=32, steps=5, ref=(0.0, 0.0, 1.0))

    def plate_warp(x, y, z):
        front = smoothstep(0.02, 0.12, z)
        # central keel ridge
        z += 0.017 * gauss(x, 0.0, 0.048) * front * smoothstep(0.20, 0.30, y) * (1.0 - smoothstep(0.50, 0.56, y))
        # paired pectoral swells
        for sx in (-1.0, 1.0):
            bulge = gauss(x, sx * 0.115 * b, 0.070) * gauss(y, 0.405, 0.075)
            z += 0.014 * bulge * front
            x += sx * 0.010 * bulge
        # taper waist and broaden the collar flare
        x *= 1.0 + 0.035 * smoothstep(0.28, 0.45, y) * (1.0 - smoothstep(0.50, 0.56, y))
        return (x, y, z)

    plate = sm.warp(plate, plate_warp)
    add(torso, plate, metal, MAT_METAL,
        color_fn=lambda x, y, z: mixc(shade(metal, 0.72), brighten(metal, 1.10),
                                      clamp((y - 0.18) / 0.34) * 0.75 + clamp(z * 2.0) * 0.25))

    # Keel strip down the breastplate front
    add(torso, sm.sweep([(0.0, 0.20, 0.176 * b), (0.0, 0.31, 0.214 * b),
                         (0.0, 0.42, 0.238 * b), (0.0, 0.525, 0.212 * b)],
                        [(0.022, 0.012), (0.026, 0.014), (0.026, 0.014), (0.018, 0.010)],
                        seg=10, steps=3),
        brighten(metal, 1.14), MAT_METAL)

    # Spine ridge down the back
    add(torso, sm.sweep([(0.0, 0.22, -0.168 * b), (0.0, 0.34, -0.204 * b),
                         (0.0, 0.48, -0.195 * b)],
                        [(0.022, 0.012), (0.026, 0.014), (0.020, 0.011)], seg=10, steps=3),
        shade(metal, 0.8), MAT_METAL)

    # Chest emblem: gold bezel with glowing cabochon and wing plates
    ell(torso, (0.0, 0.405, 0.232 * b), (0.060, 0.076, 0.020), accent, MAT_METAL,
        seg=22, rings=12, crease=50)
    ell(torso, (0.0, 0.405, 0.246 * b), (0.036, 0.050, 0.022), jewel, MAT_NONE,
        emissive=0.16, seg=20, rings=12,
        color_fn=lambda x, y, z: mixc(shade(jewel, 1.35), shade(jewel, 0.55),
                                      clamp(math.hypot((x - 0.0) * 1.1, (y - 0.415) * 1.0) * 14.0)))
    for s in (-1.0, 1.0):
        ell(torso, (s * 0.098, 0.462, 0.214 * b), (0.062, 0.020, 0.014), accent,
            MAT_METAL, rot=(0.0, 0.0, s * 0.42), seg=16, rings=8)
        ell(torso, (s * 0.095, 0.350, 0.222 * b), (0.048, 0.016, 0.012), accent,
            MAT_METAL, rot=(0.0, 0.0, s * -0.38), seg=14, rings=8)

    # Gorget around the neck with a gold rim
    gorget = sm.lathe(sm.smooth_profile([(0.152, 0.525), (0.150, 0.560),
                                         (0.132, 0.598), (0.112, 0.630)], 4),
                      seg=28, sz=0.92, center=(0.0, 0.0, 0.0))
    add(torso, gorget, metal_dark, MAT_METAL,
        color_fn=lambda x, y, z: mixc(metal_dark, metal, clamp((y - 0.53) / 0.1)))
    band(torso, 0.60, 0.137, 0.132, 0.014, accent, MAT_METAL, seg=28)
    band(torso, 0.532, 0.158, 0.150, 0.013, accent, MAT_METAL, seg=28)

    # ---- Folded cloak (cape) ----------------------------------------------
    cloak_spine = [(0.0, 0.585, -0.060), (0.0, 0.50, -0.115), (0.0, 0.40, -0.160),
                   (0.0, 0.20, -0.205), (0.0, -0.08, -0.250), (0.0, -0.32, -0.300),
                   (0.0, -0.50, -0.340)]

    def cloak_sec(t):
        rx = 0.155 + 0.315 * smoothstep(0.02, 0.42, t) + 0.10 * smoothstep(0.40, 0.95, t)
        ry = 0.018 + 0.006 * t
        amp = 0.010 + 0.040 * smoothstep(0.10, 0.85, t)
        folds = 3.5 + 1.0 * t
        phase = 1.4 * t

        def point(theta, tt):
            a = rx * math.cos(theta)
            b_ = ry * math.sin(theta) + amp * math.sin(a / max(rx, 0.05) * folds * math.pi + phase)
            return (a, b_)

        return {"rx": rx, "ry": ry, "point": point}

    cloak_geo = sm.loft(cloak_spine, cloak_sec, seg=40, steps=5, ref=(0.0, 0.0, 1.0))

    def cloak_warp(x, y, z):
        hem = smoothstep(-0.26, -0.50, y)
        y += 0.045 * hem * math.sin(x * 26.0 + 0.7)
        # curl the side edges slightly forward so it wraps the shoulders
        z += 0.10 * (x / 0.47) ** 2 * smoothstep(0.42, 0.56, y)
        return (x, y, z)

    cloak_geo = sm.warp(cloak_geo, cloak_warp)
    add(torso, cloak_geo, cloak, MAT_FABRIC,
        color_fn=lambda x, y, z: shade(cloak, 0.62 + 0.42 * clamp((y + 0.52) / 1.08))
        if y < 0.45 else mixc(shade(cloak, 0.8), shade(cloak, 1.12), clamp(z * 4.0 + 0.5)))

    # Mantle roll around the shoulders and back of the neck
    mantle_pts = [(-0.305 * b, 0.515, 0.02), (-0.315 * b, 0.570, -0.090),
                  (-0.20 * b, 0.600, -0.180), (0.0, 0.610, -0.220),
                  (0.20 * b, 0.600, -0.180), (0.315 * b, 0.570, -0.090),
                  (0.305 * b, 0.515, 0.02)]
    add(torso, sm.sweep(mantle_pts,
                        [(0.056, 0.056), (0.070, 0.066), (0.080, 0.072),
                         (0.084, 0.074), (0.080, 0.072), (0.070, 0.066),
                         (0.056, 0.056)], seg=14, steps=4, ref=(0.0, 0.0, 1.0)),
        shade(cloak, 0.92), MAT_FABRIC,
        color_fn=lambda x, y, z: mixc(shade(cloak, 0.7), shade(cloak, 1.05), clamp(y - 0.5) * 5.0))

    # Ring-mail collar roll under the mantle
    for k in range(1, 9):
        a = -0.85 + k * 0.2125
        cx = math.sin(a) * 0.30 * b
        cz = -math.cos(a) * 0.175
        ell(torso, (cx, 0.505, cz), (0.045, 0.045, 0.038), shade(cloak, 0.62),
            MAT_FABRIC, seg=12, rings=7)

    # Cloak clasps and chain across the upper chest
    for s in (-1.0, 1.0):
        ell(torso, (s * 0.185 * b, 0.525, 0.168 * b), (0.040, 0.040, 0.018), accent,
            MAT_METAL, seg=18, rings=10)
        ell(torso, (s * 0.185 * b, 0.525, 0.181 * b), (0.020, 0.020, 0.012), jewel,
            MAT_NONE, emissive=0.12, seg=14, rings=8)
    add(torso, sm.sweep([(-0.185 * b, 0.512, 0.176 * b), (-0.09, 0.478, 0.212 * b),
                         (0.0, 0.462, 0.226 * b), (0.09, 0.478, 0.212 * b),
                         (0.185 * b, 0.512, 0.176 * b)],
                        [0.008, 0.009, 0.009, 0.009, 0.008], seg=8, steps=3),
        accent, MAT_METAL)

    # ---- Belt, buckle, pouches --------------------------------------------
    belt = sm.lathe([(0.985, -0.008), (1.016, 0.004), (1.016, 0.058), (0.985, 0.072)],
                    seg=36, sx=0.224 * b, sz=0.158 * b, center=(0.0, 0.004, 0.0))
    add(torso, belt, dark_leather, MAT_LEATHER, crease=48)
    band(torso, 0.062, 0.228 * b, 0.160 * b, 0.010, accent, MAT_METAL, seg=36)
    # Buckle: layered rounded diamond with gem
    ell(torso, (0.0, 0.036, 0.166 * b), (0.060, 0.072, 0.022), accent, MAT_METAL,
        seg=20, rings=12, crease=50)
    ell(torso, (0.0, 0.036, 0.180 * b), (0.033, 0.043, 0.016), jewel, MAT_NONE,
        emissive=0.12, seg=16, rings=9)
    for s in (-1.0, 1.0):
        ell(torso, (s * 0.096 * b, 0.030, 0.160 * b), (0.022, 0.052, 0.014), accent,
            MAT_METAL, seg=14, rings=8)
    # Hip pouches with flaps and studs
    ell(torso, (0.198 * b, -0.040, 0.075), (0.058, 0.068, 0.044), shade(sec, 0.72),
        MAT_LEATHER, rot=(0.05, 0.35, 0.0), seg=18, rings=10)
    ell(torso, (0.198 * b, -0.002, 0.086), (0.052, 0.028, 0.036), dark_leather,
        MAT_LEATHER, rot=(0.05, 0.35, 0.0), seg=14, rings=8)
    ell(torso, (0.204 * b, -0.006, 0.115), (0.016, 0.016, 0.010), accent, MAT_METAL,
        seg=12, rings=6)
    ell(torso, (-0.205 * b, -0.060, 0.040), (0.048, 0.060, 0.038), shade(sec, 0.68),
        MAT_LEATHER, rot=(0.0, -0.45, 0.0), seg=18, rings=10)
    ell(torso, (-0.205 * b, -0.026, 0.050), (0.044, 0.024, 0.030), dark_leather,
        MAT_LEATHER, rot=(0.0, -0.45, 0.0), seg=14, rings=8)

    # ---- Tunic skirt with pleats ------------------------------------------
    skirt_spine = [(0.0, 0.015, 0.0), (0.0, -0.10, 0.004), (0.0, -0.24, 0.010),
                   (0.0, -0.37, 0.016)]

    def skirt_sec(t):
        rx = 0.212 * b + 0.100 * t
        rz = 0.152 * b + 0.078 * t

        def point(theta, tt):
            pleat = 1.0 + 0.075 * math.cos(7.0 * theta + 1.2 * tt) * (0.35 + 0.65 * tt)
            return (rx * math.cos(theta) * pleat, rz * math.sin(theta) * pleat)

        return {"rx": rx, "ry": rz, "point": point}

    skirt = sm.loft(skirt_spine, skirt_sec, seg=40, steps=4, ref=(0.0, 0.0, 1.0))

    def skirt_warp(x, y, z):
        hem = smoothstep(-0.24, -0.37, y)
        y += 0.012 * hem * math.sin(x * 22.0 + 0.4) + 0.010 * hem * math.sin(z * 18.0)
        return (x, y, z)

    skirt = sm.warp(skirt, skirt_warp)
    add(torso, skirt, sec, MAT_FABRIC,
        color_fn=lambda x, y, z: mixc(shade(sec, 1.06), shade(sec, 0.74), clamp(-y * 2.2)))

    # ---- Tassets: shaped steel thigh plates with gold trim ----------------
    for s in (-1.0, 1.0):
        tasset = sm.loft([(s * 0.150 * b, 0.005, 0.098), (s * 0.180 * b, -0.125, 0.118),
                          (s * 0.212 * b, -0.300, 0.128)],
                         lambda t, s=s: {"rx": 0.108 * b - 0.012 * t,
                                         "ry": 0.030 * b, "exp": 4.2},
                         seg=24, steps=4, ref=(0.0, 0.0, 1.0))
        add(torso, tasset, metal, MAT_METAL,
            color_fn=lambda x, y, z: mixc(shade(metal, 0.86), brighten(metal, 1.10), clamp(z * 6.0 + 0.35)))
        ell(torso, (s * 0.200 * b, -0.302, 0.142), (0.074, 0.020, 0.014), accent, MAT_METAL,
            rot=(0.0, 0.0, s * 0.10), seg=16, rings=8)
        ell(torso, (s * 0.150 * b, -0.292, 0.150), (0.022, 0.022, 0.012), jewel, MAT_NONE,
            emissive=0.10, seg=12, rings=6)
        # rear leather flap
        ell(torso, (s * 0.205 * b, -0.170, -0.125), (0.085, 0.165, 0.028), dark_leather,
            MAT_LEATHER, rot=(-0.06, 0.0, s * 0.08), seg=18, rings=10)

    # ---- Front and back tabards -------------------------------------------
    front_tab = sm.loft([(0.0, 0.0, 0.174 * b), (0.0, -0.15, 0.196 * b),
                         (0.0, -0.32, 0.216 * b), (0.0, -0.46, 0.230 * b)],
                        lambda t: {"rx": 0.062 + 0.022 * t, "ry": 0.012, "exp": 5.0},
                        seg=20, steps=4, ref=(0.0, 0.0, 1.0))

    def tab_warp(x, y, z):
        hem = smoothstep(-0.36, -0.46, y)
        y += 0.010 * hem * math.sin(x * 20.0)
        z += 0.008 * hem
        return (x, y, z)

    tab_col = shade(cloak, 0.95)
    front_tab = sm.warp(front_tab, tab_warp)
    add(torso, front_tab, tab_col, MAT_FABRIC,
        color_fn=lambda x, y, z: mixc(shade(tab_col, 1.06), shade(tab_col, 0.72), clamp(-y * 1.8)))
    add(torso, sm.sweep([(-0.050, 0.0, -0.168 * b), (-0.050, -0.18, -0.212 * b),
                         (-0.056, -0.38, -0.268 * b)],
                        [(0.010, 0.007), (0.010, 0.007), (0.008, 0.006)], seg=6, steps=3),
        accent, MAT_FABRIC)
    add(torso, sm.sweep([(0.050, 0.0, -0.168 * b), (0.050, -0.18, -0.212 * b),
                         (0.056, -0.38, -0.268 * b)],
                        [(0.010, 0.007), (0.010, 0.007), (0.008, 0.006)], seg=6, steps=3),
        accent, MAT_FABRIC)
    # gold hem bars on the tabards
    for sy in (1.0, -1.0):
        pts = []
        for k in range(5):
            x = -0.082 + 0.041 * k
            zc = (0.232 if sy > 0 else -0.274) + (0.010 if sy > 0 else -0.012)
            yc = (-0.462 if sy > 0 else -0.382) + 0.012 * math.cos(k / 4.0 * math.pi)
            pts.append((x, yc, zc))
        add(torso, sm.sweep(pts, [0.011, 0.013, 0.014, 0.013, 0.011], seg=8, steps=2, ref=(0.0, 0.0, 1.0)),
            accent, MAT_METAL)
    ell(torso, (0.0, -0.20, 0.216 * b), (0.030, 0.040, 0.012), accent, MAT_METAL,
        seg=16, rings=8)
    ell(torso, (0.0, -0.20, 0.226 * b), (0.016, 0.023, 0.010), jewel, MAT_NONE,
        emissive=0.12, seg=12, rings=6)
    back_tab = sm.loft([(0.0, 0.0, -0.160 * b), (0.0, -0.15, -0.202 * b),
                        (0.0, -0.32, -0.240 * b)],
                       lambda t: {"rx": 0.070 + 0.018 * t, "ry": 0.011, "exp": 5.0},
                       seg=20, steps=4, ref=(0.0, 0.0, 1.0))
    add(torso, sm.warp(back_tab, tab_warp), shade(cloak, 0.82), MAT_FABRIC)

    # ---- Layered pauldrons (built right, mirrored to left) ----------------
    dome_prof = sm.smooth_profile([(0.0, 0.156), (0.052, 0.150), (0.102, 0.128),
                                   (0.142, 0.092), (0.164, 0.052), (0.176, 0.020),
                                   (0.176, 0.0), (0.164, -0.012)], 3)
    dome = sm.lathe(dome_prof, seg=28, sz=1.08)
    rim = sm.torus((0.0, 0.002, 0.0), 0.174, 0.188, 0.016, seg=28, tube_seg=8)
    crest = sm.sweep([(0.0, 0.143, 0.0), (0.075, 0.172, 0.0), (0.155, 0.128, 0.0),
                      (0.200, 0.060, 0.0)],
                     [(0.020, 0.026), (0.030, 0.036), (0.030, 0.036), (0.020, 0.024)],
                     seg=10, steps=3, ref=(0.0, 0.0, 1.0))
    pauldron_r = sm.merge_geo([dome, rim, crest])
    pauldron_r = sm.xform_geo(pauldron_r, rot=(0.0, 0.0, -0.40),
                              offset=(0.340 * b, 0.605, 0.0))
    for s in (-1.0, 1.0):
        g = pauldron_r if s > 0 else sm.mirror_x(pauldron_r)
        add(torso, g, metal, MAT_METAL,
            color_fn=lambda x, y, z: mixc(shade(metal, 0.76), brighten(metal, 1.12), clamp((y - 0.50) * 3.0 + z * 2.0)))
    for s in (-1.0, 1.0):
        # rolled gold rim around the pauldron edge (separate so it keeps its own colour)
        rim_r = sm.torus((0.0, 0.0, 0.0), 0.176, 0.190, 0.016, seg=28, tube_seg=8)
        rim_r = sm.xform_geo(rim_r, rot=(0.0, 0.0, -0.40), offset=(s * 0.340 * b, 0.605, 0.0))
        add(torso, rim_r, accent, MAT_METAL)
        # shoulder crest in gold
        crest_r = sm.sweep([(0.0, 0.150, 0.0), (0.070, 0.184, 0.0), (0.140, 0.150, 0.0),
                            (0.185, 0.088, 0.0)],
                           [(0.016, 0.022), (0.024, 0.030), (0.024, 0.030), (0.014, 0.020)],
                           seg=10, steps=3, ref=(0.0, 0.0, 1.0))
        crest_r = sm.xform_geo(crest_r, rot=(0.0, 0.0, -0.40), offset=(s * 0.340 * b, 0.605, 0.0))
        add(torso, crest_r, accent, MAT_METAL)
        # layered lower lames hugging the upper arm
        ell(torso, (s * 0.420 * b, 0.505, 0.0), (0.098, 0.080, 0.112), shade(metal, 0.86),
            MAT_METAL, rot=(0.0, 0.0, s * -0.30), seg=22, rings=12)
        ell(torso, (s * 0.452 * b, 0.438, 0.0), (0.078, 0.068, 0.094), shade(metal, 0.74),
            MAT_METAL, rot=(0.0, 0.0, s * -0.26), seg=20, rings=10)
        for k in range(3):
            ang = 0.55 + k * 0.5
            ell(torso, (s * (0.33 + 0.07 * k) * b, 0.655 - 0.035 * k, 0.135 - 0.075 * k),
                (0.018, 0.018, 0.014), brighten(metal, 1.25), MAT_METAL, seg=12, rings=6)

    # Sheathed sword on the right hip
    side = 1.0
    add(torso, sm.sweep([(side * 0.275 * b, 0.04, -0.05), (side * 0.305 * b, -0.16, -0.075),
                         (side * 0.320 * b, -0.40, -0.095)],
                        [(0.030, 0.018), (0.034, 0.020), (0.016, 0.012)], seg=10, steps=3, ref=(0.0, 0.0, 1.0)),
        dark_leather, MAT_LEATHER)
    ell(torso, (side * 0.295 * b, -0.012, -0.055), (0.030, 0.050, 0.030), accent, MAT_METAL,
        seg=14, rings=8)
    add(torso, sm.sweep([(side * 0.280 * b, 0.055, -0.05), (side * 0.300 * b, 0.16, -0.06)],
                        [(0.022, 0.018), (0.020, 0.016)], seg=10, steps=3), dark_leather, MAT_LEATHER)
    ell(torso, (side * 0.302 * b, 0.185, -0.062), (0.030, 0.030, 0.026), accent, MAT_METAL,
        seg=14, rings=8)
    # Belt charm (seeded per character)
    if seed_text:
        import hashlib
        h = int(hashlib.sha256(seed_text.encode()).hexdigest()[:8], 16)
        side = -1.0 if h % 2 else 1.0
        ccol = [accent, glow, metal][(h >> 3) % 3]
        ell(torso, (side * 0.142 * b, -0.075, 0.168 * b), (0.030, 0.036, 0.016), ccol,
            MAT_METAL, seg=14, rings=8)
        ell(torso, (side * 0.142 * b, -0.075, 0.180 * b), (0.016, 0.020, 0.010), jewel,
            MAT_NONE, emissive=0.10, seg=12, rings=6)


# ---------------------------------------------------------------------------
# Head: sculpted face, eyes, brows, hair and open-face helmet
# ---------------------------------------------------------------------------


def _warp_face(x, y, z):
    """Sculpt facial planes into the head lathe (nose, brow, sockets, lips)."""
    # jaw taper toward the chin
    if y < 0.17:
        x *= 1.0 - 0.20 * smoothstep(0.17, 0.06, y)
    zf = z - 0.006
    front = smoothstep(-0.02, 0.05, zf)
    if zf > 0.0:
        nx = gauss(x, 0.0, 0.032)
        # nose bridge and tip with flared nostrils
        zf += 0.020 * nx * gauss(y, 0.255, 0.050)
        nose = gauss(y, 0.196, 0.034)
        zf += (0.054 * nx + 0.030 * gauss(x, 0.0, 0.058)) * nose
        # brow ridge
        zf += 0.019 * gauss(y, 0.307, 0.020) * gauss(x, 0.0, 0.105)
        # eye sockets
        for ex in (0.058, -0.058):
            zf -= 0.016 * gauss(x, ex, 0.027) * gauss(y, 0.270, 0.023)
        # cheekbones and under-eye hollow
        for ex in (0.094, -0.094):
            zf += 0.011 * gauss(x, ex, 0.034) * gauss(y, 0.214, 0.030)
            zf -= 0.005 * gauss(x, ex * 0.82, 0.030) * gauss(y, 0.238, 0.020)
        # lips, mouth crease and philtrum
        zf += 0.011 * gauss(y, 0.149, 0.010) * gauss(x, 0.0, 0.046)
        zf += 0.010 * gauss(y, 0.126, 0.011) * gauss(x, 0.0, 0.040)
        zf -= 0.007 * gauss(y, 0.1375, 0.0045) * gauss(x, 0.0, 0.048)
        zf -= 0.004 * gauss(y, 0.172, 0.012) * gauss(x, 0.0, 0.018)
        # chin forward
        zf += 0.018 * gauss(y, 0.082, 0.022) * gauss(x, 0.0, 0.050) * front
        # temple flattening
        zf -= 0.005 * gauss(y, 0.30, 0.04) * gauss(abs(x), 0.125, 0.02)
    return (x, y, zf + 0.006)


def _build_head(head, p):
    metal, accent, prim = p["metal"], p["accent"], p["primary"]
    skin, glow = p["skin"], p["glow"]
    hair = shade(p["secondary"], 0.45)
    metal_dark = shade(metal, 0.68)
    dark_leather = shade(p["secondary"], 0.5)

    # ---- Skull and face (one smooth sculpted surface) ---------------------
    prof = sm.smooth_profile([(0.0, 0.045), (0.055, 0.052), (0.092, 0.078),
                              (0.112, 0.118), (0.128, 0.165), (0.139, 0.220),
                              (0.143, 0.275), (0.137, 0.325), (0.120, 0.370),
                              (0.092, 0.410), (0.052, 0.440), (0.0, 0.455)], 3)
    face = sm.lathe(prof, seg=40, sx=0.93, sz=1.04, center=(0.0, 0.0, 0.006))
    face = sm.warp(face, _warp_face)

    def skin_col(x, y, z):
        base = skin
        # darker under-jaw and inside the mouth corner, lighter on cheeks / nose
        shade_k = 1.0
        shade_k -= 0.16 * smoothstep(0.11, 0.05, y)
        shade_k += 0.07 * gauss(x, 0.0, 0.03) * gauss(y, 0.20, 0.03)
        shade_k += 0.05 * gauss(y, 0.26, 0.09) * smoothstep(0.02, 0.12, z)
        col = shade(base, shade_k)
        # lips slightly rosier
        lips = gauss(y, 0.138, 0.011) * gauss(x, 0.0, 0.04) * smoothstep(0.05, 0.14, z)
        col = mixc(col, (min(1.0, col[0] * 1.02), col[1] * 0.72, col[2] * 0.70), lips * 0.55)
        # dark mouth crease
        crease = gauss(y, 0.1375, 0.0035) * gauss(x, 0.0, 0.043) * smoothstep(0.06, 0.14, z)
        col = mixc(col, (0.20, 0.11, 0.10), crease * 0.8)
        # brows shaded hair colour stays on the mesh, eyebrows are separate sweeps
        return col

    add(head, face, skin, MAT_NONE, color_fn=skin_col)

    # neck column from the gorget into the jaw
    neck = sm.lathe(sm.smooth_profile([(0.095, 0.005), (0.088, 0.055), (0.084, 0.10)], 3),
                    seg=24, sx=1.0, sz=0.96, center=(0.0, 0.0, 0.008))
    add(head, neck, skin, MAT_NONE, color_fn=lambda x, y, z: shade(skin, 0.86 + 0.10 * clamp(y * 8.0)))

    # ---- Eyes -------------------------------------------------------------
    for s in (-1.0, 1.0):
        ex = s * 0.058
        # Deep-set eyes: small muted sclera, a coloured iris and a large dark
        # pupil that fills most of the opening, under a lower upper lid.
        ell(head, (ex, 0.267, 0.150), (0.018, 0.0135, 0.012), (0.74, 0.70, 0.64), MAT_NONE,
            seg=18, rings=10)
        iris_col = mixc(p["jewel"], (0.14, 0.12, 0.10), 0.40)
        ell(head, (ex * 0.97, 0.266, 0.159), (0.0100, 0.0098, 0.0060), iris_col, MAT_NONE,
            emissive=0.0, seg=14, rings=8)
        ell(head, (ex * 0.97, 0.266, 0.1635), (0.0056, 0.0058, 0.0040), (0.04, 0.035, 0.03),
            MAT_NONE, seg=10, rings=6)
        ell(head, (ex * 0.97 - 0.0030, 0.2695, 0.1665), (0.0017, 0.0017, 0.0012), (0.95, 0.95, 0.95),
            MAT_NONE, seg=8, rings=5)
        # upper eyelid fold
        add(head, sm.sweep([(ex - 0.026, 0.274, 0.148), (ex, 0.2805, 0.160),
                            (ex + 0.026, 0.273, 0.148)],
                           [0.0065, 0.009, 0.0065], seg=8, steps=3),
            shade(skin, 0.82), MAT_NONE)
        # lower lid
        add(head, sm.sweep([(ex - 0.023, 0.2565, 0.150), (ex, 0.2535, 0.158),
                            (ex + 0.023, 0.2565, 0.150)],
                           [0.0045, 0.005, 0.0045], seg=8, steps=3),
            shade(skin, 0.88), MAT_NONE)
        # eyebrow
        add(head, sm.sweep([(ex - 0.029 * (1.0 if s > 0 else -1.0), 0.300, 0.156),
                            (ex, 0.309, 0.170),
                            (ex + 0.030 * (1.0 if s > 0 else -1.0), 0.301, 0.155)],
                           [0.007, 0.0085, 0.005], seg=8, steps=3),
            hair, MAT_NONE)
        # ears tucked under the helmet
        ell(head, (s * 0.134, 0.225, -0.004), (0.018, 0.040, 0.027), shade(skin, 0.94),
            MAT_NONE, rot=(0.0, 0.0, s * 0.12), seg=14, rings=8)
        ell(head, (s * 0.141, 0.225, 0.002), (0.008, 0.022, 0.014), shade(skin, 0.72),
            MAT_NONE, seg=10, rings=6)

    # ---- Hair cap at the back and nape ------------------------------------
    ell(head, (0.0, 0.285, -0.050), (0.138, 0.128, 0.122), hair, MAT_NONE, seg=22, rings=12,
        color_fn=lambda x, y, z: mixc(shade(hair, 0.8), shade(hair, 1.15), clamp((y - 0.18) * 3.0)))
    for k in range(5):
        a = -0.5 + 0.25 * k
        add(head, sm.sweep([(math.sin(a) * 0.09, 0.15, -0.105 - math.cos(a) * 0.02),
                            (math.sin(a) * 0.105, 0.085, -0.105),
                            (math.sin(a) * 0.10, 0.045, -0.09)],
                           [0.030, 0.024, 0.008], seg=8, steps=2, ref=(0.0, 0.0, 1.0)),
            shade(hair, 0.92), MAT_NONE)

    # short sculpted beard along the jawline and chin
    beard_pts_r = [(0.0, 0.062, 0.128), (0.045, 0.072, 0.128), (0.086, 0.100, 0.104),
                   (0.108, 0.135, 0.076), (0.112, 0.175, 0.046)]
    for s in (-1.0, 1.0):
        pts = [(s * x, y, z) for x, y, z in beard_pts_r]
        add(head, sm.sweep(pts, [(0.020, 0.018), (0.024, 0.022), (0.022, 0.020),
                                 (0.016, 0.016), (0.008, 0.010)],
                           seg=10, steps=3, ref=(0.0, 0.0, 1.0)),
            mixc(hair, shade(hair, 1.25), 0.35), MAT_NONE,
            color_fn=lambda x, y, z: mixc(shade(hair, 0.7), shade(hair, 1.2), clamp((y - 0.05) * 6.0)))
    ell(head, (0.0, 0.088, 0.148), (0.038, 0.030, 0.020), shade(hair, 1.05), MAT_NONE, seg=16, rings=9)
    add(head, sm.sweep([(0.0, 0.070, 0.150), (0.0, 0.030, 0.140), (0.0, -0.005, 0.124)],
                       [0.030, 0.024, 0.006], seg=10, steps=3, ref=(0.0, 0.0, 1.0)),
        hair, MAT_NONE)
    # moustache
    for s in (-1.0, 1.0):
        add(head, sm.sweep([(s * 0.006, 0.160, 0.176), (s * 0.032, 0.155, 0.166),
                            (s * 0.052, 0.143, 0.142)],
                           [0.010, 0.010, 0.005], seg=8, steps=3), hair, MAT_NONE)

    # ---- Open-face helmet -------------------------------------------------
    # dome cap with a flared brow
    dome_prof = sm.smooth_profile([(0.156, 0.0), (0.162, 0.022), (0.160, 0.062),
                                   (0.146, 0.102), (0.120, 0.137), (0.080, 0.160),
                                   (0.034, 0.172), (0.0, 0.176)], 3)
    dome = sm.lathe(dome_prof, seg=36, sx=0.97, sz=1.03, center=(0.0, 0.335, 0.0))

    def helm_col(x, y, z):
        top = clamp((y - 0.335) / 0.18)
        side_hi = clamp(z * 2.5 + 0.45)
        return mixc(mixc(shade(metal, 0.62), metal, top * 0.85), brighten(metal, 1.12), side_hi * 0.35)

    add(head, dome, metal, MAT_METAL, color_fn=helm_col)
    # brow band with gold rim and leather liner
    band(head, 0.352, 0.160, 0.170, 0.017, accent, MAT_METAL, seg=36)
    band(head, 0.333, 0.153, 0.162, 0.012, shade(dark_leather, 0.9), MAT_LEATHER, seg=36)
    # a raised mid-rib around the dome
    band(head, 0.425, 0.136, 0.145, 0.010, shade(metal, 1.12), MAT_METAL, seg=32)

    # cheek guards hugging the face, with gold front trim
    cheek_spine = [(0.124, 0.340, 0.030), (0.133, 0.270, 0.060),
                   (0.126, 0.190, 0.086), (0.105, 0.112, 0.100)]
    for s in (-1.0, 1.0):
        pts = [(s * x, y, z) for x, y, z in cheek_spine]
        plate = sm.loft(pts, lambda t: {"rx": 0.021 - 0.004 * t, "ry": 0.088 - 0.048 * t,
                                        "exp": 3.0, "side": 0.0, "up": 0.0},
                        seg=20, steps=4, ref=(0.0, 0.0, 1.0))
        add(head, plate, metal, MAT_METAL, color_fn=helm_col)
        trim = sm.sweep([(s * 0.140, 0.328, 0.118), (s * 0.142, 0.255, 0.120),
                         (s * 0.134, 0.180, 0.120), (s * 0.114, 0.106, 0.112)],
                        [0.009, 0.010, 0.009, 0.007], seg=8, steps=3)
        add(head, trim, accent, MAT_METAL)
        # hinge boss and rivets
        ell(head, (s * 0.143, 0.326, 0.058), (0.020, 0.020, 0.020), accent, MAT_METAL,
            seg=14, rings=8)
        for yy in (0.285, 0.215, 0.160):
            ell(head, (s * 0.136, yy, 0.095), (0.010, 0.010, 0.010), brighten(metal, 1.25),
                MAT_METAL, seg=10, rings=6)

    # nasal guard
    add(head, sm.sweep([(0.0, 0.348, 0.176), (0.0, 0.305, 0.196), (0.0, 0.258, 0.211),
                        (0.0, 0.226, 0.215)],
                       [(0.021, 0.011), (0.023, 0.011), (0.019, 0.010), (0.012, 0.008)],
                       seg=12, steps=3, ref=(0.0, 0.0, 1.0)),
        brighten(metal, 1.05), MAT_METAL)
    ell(head, (0.0, 0.222, 0.218), (0.014, 0.014, 0.010), accent, MAT_METAL, seg=12, rings=6)

    # swept crest fin over the crown
    add(head, sm.sweep([(0.0, 0.388, 0.150), (0.0, 0.448, 0.104), (0.0, 0.492, 0.030),
                        (0.0, 0.496, -0.050), (0.0, 0.458, -0.128), (0.0, 0.392, -0.172)],
                       [(0.030, 0.014), (0.046, 0.017), (0.052, 0.018), (0.050, 0.018),
                        (0.038, 0.015), (0.024, 0.012)],
                       seg=12, steps=4, ref=(1.0, 0.0, 0.0)),
        prim, MAT_FABRIC,
        color_fn=lambda x, y, z: mixc(shade(prim, 0.68), brighten(prim, 1.12), clamp((y - 0.39) * 9.0)))
    add(head, sm.sweep([(0.0, 0.382, 0.160), (0.0, 0.444, 0.114), (0.0, 0.494, 0.034),
                        (0.0, 0.500, -0.048), (0.0, 0.462, -0.130), (0.0, 0.394, -0.176)],
                       [(0.011, 0.020), (0.013, 0.022), (0.014, 0.022), (0.014, 0.022),
                        (0.012, 0.020), (0.010, 0.016)],
                       seg=10, steps=4, ref=(1.0, 0.0, 0.0)),
        accent, MAT_METAL)
    # small gold wing ornaments on the helmet sides
    for s in (-1.0, 1.0):
        ell(head, (s * 0.150, 0.372, 0.030), (0.018, 0.050, 0.040), accent, MAT_METAL,
            rot=(0.0, 0.0, s * 0.55), seg=14, rings=8)
        ell(head, (s * 0.166, 0.392, 0.020), (0.012, 0.036, 0.028), brighten(accent, 1.06),
            MAT_METAL, rot=(0.0, 0.0, s * 0.75), seg=12, rings=7)


# ---------------------------------------------------------------------------
# Arms: right-side geometry is built around the shoulder and mirrored for left
# ---------------------------------------------------------------------------


def _build_arm(p, side):
    """Return a list of (geo, color, mat, emissive, color_fn) for one arm."""
    prim, sec, metal, accent = p["primary"], p["secondary"], p["metal"], p["accent"]
    dark_leather = shade(sec, 0.5)
    parts = []

    sleeve_col = shade(sec, 0.95)
    # shoulder pad filler
    parts.append((sm.ellipsoid((0.100, 0.102, 0.102), seg=20, rings=12, center=(0.0, 0.0, 0.0)),
                  sleeve_col, MAT_FABRIC, 0.0, None))
    # upper sleeve (cloth in the darker tunic tone, not the bare armour tint)
    sleeve = sm.loft([(0.0, 0.03, 0.0), (0.0, -0.10, 0.006), (0.0, -0.25, 0.008),
                      (0.0, -0.305, 0.010)],
                     lambda t: interp_keys([
                         (0.0, {"rx": 0.096, "ry": 0.098, "exp": 2.1}),
                         (0.35, {"rx": 0.093, "ry": 0.097, "exp": 2.15}),
                         (0.75, {"rx": 0.086, "ry": 0.090, "exp": 2.2}),
                         (1.0, {"rx": 0.082, "ry": 0.086, "exp": 2.2}),
                     ], t), seg=24, steps=4, ref=(0.0, 0.0, 1.0))
    parts.append((sleeve, sleeve_col, MAT_FABRIC, 0.0,
                  lambda x, y, z: mixc(shade(sleeve_col, 1.05), shade(sleeve_col, 0.72), clamp(-y * 2.2))))
    # sleeve cuff
    parts.append((sm.torus((0.0, -0.252, 0.008), 0.089, 0.093, 0.013, seg=26, tube_seg=8),
                  accent, MAT_FABRIC, 0.0, None))
    # elbow couter and side disc
    parts.append((sm.ellipsoid((0.085, 0.088, 0.102), seg=24, rings=14, center=(0.0, -0.318, -0.006)),
                  metal, MAT_METAL, 0.0,
                  lambda x, y, z: mixc(shade(metal, 0.80), brighten(metal, 1.10), clamp(0.5 + z * 4.0) * 0.6)))
    parts.append((sm.ellipsoid((0.024, 0.070, 0.072), seg=18, rings=10, center=(0.082, -0.318, -0.006)),
                  brighten(metal, 1.08), MAT_METAL, 0.0, None))
    parts.append((sm.torus((0.0, -0.318, -0.006), 0.090, 0.104, 0.012, seg=26, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    parts.append((sm.ellipsoid((0.016, 0.016, 0.016), seg=12, rings=7, center=(0.100, -0.318, -0.006)),
                  accent, MAT_METAL, 0.0, None))
    # vambrace with an outer ridge
    vam = sm.loft([(0.0, -0.335, 0.0), (0.0, -0.44, 0.0), (0.0, -0.565, 0.0),
                   (0.0, -0.602, 0.0)],
                  lambda t: interp_keys([
                      (0.0, {"rx": 0.084, "ry": 0.090, "exp": 2.3}),
                      (0.45, {"rx": 0.078, "ry": 0.084, "exp": 2.35}),
                      (0.88, {"rx": 0.062, "ry": 0.069, "exp": 2.3}),
                      (1.0, {"rx": 0.058, "ry": 0.064, "exp": 2.2}),
                  ], t), seg=24, steps=4, ref=(0.0, 0.0, 1.0))

    def vam_warp(x, y, z):
        outer = smoothstep(0.01, 0.06, x)
        x += 0.012 * outer * gauss(y, -0.47, 0.13)
        z += 0.006 * gauss(y, -0.42, 0.11) * smoothstep(0.0, 0.05, z)
        return (x, y, z)

    vam = sm.warp(vam, vam_warp)
    parts.append((vam, metal, MAT_METAL, 0.0,
                  lambda x, y, z: mixc(shade(metal, 0.72), brighten(metal, 1.14), clamp((x + 0.05) * 6.0) * 0.55 + clamp(-y - 0.34) * 0.45)))
    parts.append((sm.torus((0.0, -0.352, 0.0), 0.089, 0.096, 0.011, seg=26, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    parts.append((sm.torus((0.0, -0.574, 0.0), 0.066, 0.071, 0.013, seg=26, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    parts.append((sm.ellipsoid((0.014, 0.014, 0.014), seg=12, rings=7, center=(0.086, -0.43, 0.0)),
                  brighten(metal, 1.25), MAT_METAL, 0.0, None))

    # gloved hand: palm, back-of-hand guard, four fingers and thumb
    palm = sm.loft([(0.0, -0.596, 0.0), (0.0, -0.635, 0.012), (0.0, -0.672, 0.022)],
                   lambda t: {"rx": 0.034 - 0.004 * t, "ry": 0.048 + 0.007 * t, "exp": 3.2},
                   seg=20, steps=4, ref=(0.0, 0.0, 1.0))
    parts.append((palm, dark_leather, MAT_LEATHER, 0.0,
                  lambda x, y, z: mixc(shade(dark_leather, 1.08), shade(dark_leather, 0.78), clamp(-y * 2.0 - 1.0))))
    parts.append((sm.ellipsoid((0.016, 0.030, 0.050), seg=16, rings=9, center=(0.032, -0.650, 0.020)),
                  metal, MAT_METAL, 0.0, None))
    for zi in (-0.036, -0.012, 0.012, 0.036):
        finger = sm.sweep([(0.006, -0.664, zi), (0.000, -0.706, zi + 0.004),
                           (-0.014, -0.744, zi + 0.012)],
                          [0.0125, 0.012, 0.0085], seg=9, steps=3,
                          ref=(0.0, 0.0, 1.0))
        parts.append((finger, dark_leather, MAT_LEATHER, 0.0, None))
    thumb = sm.sweep([(-0.008, -0.624, 0.040), (-0.020, -0.652, 0.066),
                      (-0.030, -0.682, 0.076)],
                     [0.015, 0.014, 0.009], seg=9, steps=3, ref=(0.0, 0.0, 1.0))
    parts.append((thumb, dark_leather, MAT_LEATHER, 0.0, None))
    return parts


# ---------------------------------------------------------------------------
# Legs: right leg built around the hip and mirrored for the left
# ---------------------------------------------------------------------------


def _build_leg(p, side):
    prim, sec, metal, accent = p["primary"], p["secondary"], p["metal"], p["accent"]
    dark_leather = shade(sec, 0.5)
    parts = []
    # hip filler
    parts.append((sm.ellipsoid((0.110, 0.112, 0.116), seg=22, rings=12, center=(0.0, 0.0, 0.0)),
                  sec, MAT_FABRIC, 0.0, None))
    # trousers thigh
    thigh = sm.loft([(0.0, 0.03, 0.0), (0.0, -0.10, 0.006), (0.0, -0.24, 0.004),
                     (0.0, -0.35, 0.0)],
                    lambda t: interp_keys([
                        (0.0, {"rx": 0.110, "ry": 0.116, "exp": 2.2}),
                        (0.35, {"rx": 0.108, "ry": 0.112, "exp": 2.25}),
                        (0.72, {"rx": 0.096, "ry": 0.099, "exp": 2.2}),
                        (1.0, {"rx": 0.083, "ry": 0.086, "exp": 2.2}),
                    ], t), seg=24, steps=4, ref=(0.0, 0.0, 1.0))

    def thigh_warp(x, y, z):
        z += 0.009 * gauss(y, -0.14, 0.08) * smoothstep(0.0, 0.05, z)
        return (x, y, z)

    thigh = sm.warp(thigh, thigh_warp)
    parts.append((thigh, sec, MAT_FABRIC, 0.0,
                  lambda x, y, z: mixc(shade(sec, 1.06), shade(sec, 0.74), clamp(-y * 2.0))))
    # cuisse plate wrapping the thigh with a front ridge
    cuisse = sm.loft([(0.0, -0.070, 0.006), (0.0, -0.170, 0.010), (0.0, -0.300, 0.004)],
                     lambda t: interp_keys([
                         (0.0, {"rx": 0.116, "ry": 0.122, "exp": 2.4}),
                         (0.45, {"rx": 0.110, "ry": 0.114, "exp": 2.45}),
                         (1.0, {"rx": 0.094, "ry": 0.094, "exp": 2.35}),
                     ], t), seg=24, steps=4, ref=(0.0, 0.0, 1.0))

    def cuisse_warp(x, y, z):
        z += 0.008 * gauss(x, 0.0, 0.05) * smoothstep(0.02, 0.10, z)
        x += 0.007 * smoothstep(0.02, 0.09, x) * gauss(y, -0.16, 0.12)
        return (x, y, z)

    cuisse = sm.warp(cuisse, cuisse_warp)
    parts.append((cuisse, metal, MAT_METAL, 0.0,
                  lambda x, y, z: mixc(shade(metal, 0.72), brighten(metal, 1.12), clamp((z * 5.0) + 0.25 + (x * 4.0)) * 0.65 + clamp((y + 0.30) * 2.0) * 0.35)))
    parts.append((sm.torus((0.0, -0.074, 0.006), 0.117, 0.123, 0.013, seg=28, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    parts.append((sm.torus((0.0, -0.298, 0.004), 0.096, 0.096, 0.012, seg=28, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    parts.append((sm.torus((0.0, -0.390, -0.006), 0.086, 0.092, 0.012, seg=28, tube_seg=8),
                  dark_leather, MAT_LEATHER, 0.0, None))
    # knee cop with side boss and gold stud
    parts.append((sm.ellipsoid((0.090, 0.094, 0.088), seg=24, rings=14, center=(0.004, -0.386, 0.046)),
                  metal, MAT_METAL, 0.0,
                  lambda x, y, z: mixc(shade(metal, 0.78), brighten(metal, 1.12), clamp(z * 6.0) * 0.7)))
    parts.append((sm.ellipsoid((0.024, 0.072, 0.074), seg=18, rings=10, center=(0.088, -0.386, 0.036)),
                  brighten(metal, 1.08), MAT_METAL, 0.0, None))
    parts.append((sm.ellipsoid((0.016, 0.016, 0.016), seg=12, rings=7, center=(0.108, -0.386, 0.036)),
                  accent, MAT_METAL, 0.0, None))
    # greave over the shin and calf
    greave = sm.loft([(0.0, -0.430, 0.0), (0.0, -0.500, -0.006), (0.0, -0.620, -0.002),
                      (0.0, -0.710, 0.0)],
                     lambda t: interp_keys([
                         (0.0, {"rx": 0.086, "ry": 0.094, "exp": 2.4}),
                         (0.30, {"rx": 0.083, "ry": 0.100, "exp": 2.45}),
                         (0.70, {"rx": 0.070, "ry": 0.082, "exp": 2.4}),
                         (1.0, {"rx": 0.059, "ry": 0.063, "exp": 2.3}),
                     ], t), seg=24, steps=4, ref=(0.0, 0.0, 1.0))

    def greave_warp(x, y, z):
        z += 0.009 * gauss(x, 0.0, 0.04) * smoothstep(0.02, 0.08, z)
        x += 0.007 * smoothstep(0.02, 0.07, x) * gauss(y, -0.47, 0.08)
        return (x, y, z)

    greave = sm.warp(greave, greave_warp)
    parts.append((greave, metal, MAT_METAL, 0.0,
                  lambda x, y, z: mixc(shade(metal, 0.70), brighten(metal, 1.12), clamp(z * 5.0 + 0.2 + x * 4.0) * 0.7 + clamp((y + 0.71) * 2.5) * 0.3)))
    parts.append((sm.torus((0.0, -0.436, 0.0), 0.088, 0.096, 0.013, seg=28, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    parts.append((sm.torus((0.0, -0.702, 0.0), 0.062, 0.067, 0.012, seg=28, tube_seg=8),
                  accent, MAT_METAL, 0.0, None))
    # boot: sole slab, upper, heel counter, steel toe cap, ankle cuff and straps
    sole = sm.loft([(0.0, -0.778, -0.095), (0.0, -0.779, 0.0), (0.0, -0.780, 0.10),
                    (0.0, -0.781, 0.19), (0.0, -0.781, 0.222)],
                   lambda t: interp_keys([
                       (0.0, {"rx": 0.064, "ry": 0.022, "exp": 4.0}),
                       (0.35, {"rx": 0.080, "ry": 0.021, "exp": 4.2}),
                       (0.65, {"rx": 0.086, "ry": 0.020, "exp": 4.2}),
                       (0.88, {"rx": 0.077, "ry": 0.019, "exp": 3.6}),
                       (1.0, {"rx": 0.050, "ry": 0.015, "exp": 3.0}),
                   ], t), seg=24, steps=4, ref=(0.0, 1.0, 0.0))
    parts.append((sole, (0.10, 0.09, 0.08), MAT_LEATHER, 0.0, None))
    upper = sm.loft([(0.0, -0.735, -0.088), (0.0, -0.740, -0.020), (0.0, -0.746, 0.070),
                     (0.0, -0.751, 0.160), (0.0, -0.752, 0.200)],
                    lambda t: interp_keys([
                        (0.0, {"rx": 0.062, "ry": 0.046, "exp": 2.6}),
                        (0.30, {"rx": 0.075, "ry": 0.049, "exp": 2.6}),
                        (0.62, {"rx": 0.080, "ry": 0.045, "exp": 2.5}),
                        (0.88, {"rx": 0.072, "ry": 0.036, "exp": 2.4}),
                        (1.0, {"rx": 0.054, "ry": 0.024, "exp": 2.3}),
                    ], t), seg=24, steps=4, ref=(0.0, 1.0, 0.0))
    parts.append((upper, dark_leather, MAT_LEATHER, 0.0,
                  lambda x, y, z: mixc(shade(dark_leather, 1.08), shade(dark_leather, 0.72), clamp(-y * 4.0 - 2.4))))
    parts.append((sm.ellipsoid((0.058, 0.052, 0.046), seg=18, rings=10, center=(0.0, -0.728, -0.076)),
                  shade(dark_leather, 0.8), MAT_LEATHER, 0.0, None))
    parts.append((sm.ellipsoid((0.071, 0.040, 0.060), seg=20, rings=12, center=(0.0, -0.752, 0.166)),
                  metal, MAT_METAL, 0.0,
                  lambda x, y, z: mixc(shade(metal, 0.74), brighten(metal, 1.12), clamp(y * 14.0 + 11.0) * 0.6 + clamp(z * 4.0) * 0.3)))
    parts.append((sm.torus((0.0, -0.708, 0.004), 0.067, 0.076, 0.017, seg=26, tube_seg=8),
                  dark_leather, MAT_LEATHER, 0.0, None))
    parts.append((sm.torus((0.0, -0.724, 0.004), 0.070, 0.080, 0.010, seg=26, tube_seg=8),
                  accent, MAT_LEATHER, 0.0, None))
    strap = sm.sweep([(-0.076, -0.736, 0.046), (-0.040, -0.707, 0.046), (0.0, -0.699, 0.046),
                      (0.040, -0.707, 0.046), (0.076, -0.736, 0.046)],
                     [(0.013, 0.019), (0.012, 0.020), (0.012, 0.020), (0.012, 0.020), (0.013, 0.019)],
                     seg=10, steps=3, ref=(0.0, 0.0, 1.0))
    parts.append((strap, dark_leather, MAT_LEATHER, 0.0, None))
    parts.append((sm.ellipsoid((0.018, 0.020, 0.015), seg=14, rings=8, center=(0.050, -0.700, 0.070)),
                  accent, MAT_METAL, 0.0, None))
    return parts


def build_sculpted_hero(spec, seed_text="player"):
    """Build the detailed, sculpted six-part hero. Returns [Part] in role order."""
    p = _palette(spec)
    parts = {name: Part(name, name) for name in HUMANOID_ROLES}
    torso, head = parts["torso"], parts["head"]
    _build_torso(torso, p, seed_text)
    _build_head(head, p)
    for geo, color, mat, emis, colfn in _build_arm(p, 1.0):
        add(parts["arm_r"], geo, color, mat, emis, None, colfn)
        add(parts["arm_l"], sm.mirror_x(geo), color, mat, emis, None, colfn)
    for geo, color, mat, emis, colfn in _build_leg(p, 1.0):
        add(parts["leg_r"], geo, color, mat, emis, None, colfn)
        add(parts["leg_l"], sm.mirror_x(geo), color, mat, emis, None, colfn)
    return [parts[name] for name in HUMANOID_ROLES]

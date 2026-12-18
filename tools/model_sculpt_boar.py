"""Sculpted opening boar (reference model for Dionite).

A curved, muscular wild boar built with model_smooth.py: one continuous lofted
torso with a shoulder hump and belly, a sculpted head with brow, jowls,
nostril disc, lower jaw, curved tusks, eyes, leaf ears, a dense bristle mane,
four jointed legs with cloven hooves and a tufted tail.  It faces +Z with its
hooves on y = 0 and is split into the six quadruped rig parts (torso, head,
leg_l, leg_r, leg_bl, leg_br) around the pivots in BOAR_RIG so the runtime can
pose its limbs, head and torso for the hop stride and the bite lunge.
"""
import math

import model_smooth as sm
from model_kit import (MAT_FABRIC, MAT_LEATHER, MAT_METAL, MAT_NONE, Part,
                       hex_rgb, shade)
from model_sculpt import (add, band, clamp, ell, gauss, interp_keys, mixc,
                          smoothstep)


def _boar_palette():
    # Deep woodland browns: the outdoor sun, ACES tonemap and the leather
    # albedo all lift the hide, so the base palette stays dark and warm.
    return {
        "hide": hex_rgb("#523a28"),
        "hide_dark": hex_rgb("#2b1c13"),
        "belly": hex_rgb("#7d6146"),
        "bristle": hex_rgb("#1d1510"),
        "bristle_hi": hex_rgb("#42311f"),
        "tusk": hex_rgb("#efe6cc"),
        "hoof": hex_rgb("#15110e"),
        "nose": hex_rgb("#3e2c23"),
        "leather": hex_rgb("#241810"),
        "brass": hex_rgb("#c8963c"),
    }


# Rig pivots in model space (hooves on y = 0, facing +Z).  The runtime
# opening-mob rig in GameRuntime.cpp uses the same numbers, multiplied by the
# instance scale; each part's vertices are stored relative to its pivot.
BOAR_RIG = {
    "torso": (0.0, 0.90, -0.10),
    "head": (0.0, 0.98, 0.62),
    "leg_l": (-0.265, 0.80, 0.30),
    "leg_r": (0.265, 0.80, 0.30),
    "leg_bl": (-0.275, 0.80, -0.56),
    "leg_br": (0.275, 0.80, -0.56),
}
BOAR_ROLES = ("torso", "head", "leg_l", "leg_r", "leg_bl", "leg_br")


def _recenter(part, pivot):
    """Store part vertices relative to its rig pivot (model-space sculpting)."""
    px, py, pz = pivot
    part.verts = [(v[0] - px, v[1] - py, v[2] - pz) + tuple(v[3:]) for v in part.verts]
    return part


def _hide_grad(p, x, y, z):
    """Back darker, belly lighter, legs / snout shaded naturally."""
    k = clamp((y - 0.55) / 0.75)
    col = mixc(shade(p["belly"], 1.02), p["hide"], smoothstep(0.05, 0.8, k))
    col = mixc(col, p["hide_dark"], smoothstep(0.72, 1.15, k) * 0.65)
    # slightly warmer / darker toward the rump and lower legs
    col = mixc(col, shade(col, 0.82), smoothstep(-0.35, -0.95, z) * 0.35)
    col = mixc(col, shade(col, 0.86), clamp((0.35 - y) * 2.2) * 0.5)
    return col


def _bristle(main, base, length, lean, side_tilt, p, base_r=0.040, seg=7,
             color_k=1.0):
    """One curved tapered bristle from base (x, y, z) leaning back (-Z)."""
    bx, by, bz = base
    dx = side_tilt
    pts = [
        (bx, by, bz),
        (bx + dx * length * 0.30, by + length * 0.55, bz - lean * length * 0.28),
        (bx + dx * length * 0.60, by + length * 0.86, bz - lean * length * 0.66),
        (bx + dx * length * 0.72, by + length * 0.96, bz - lean * length * 1.00),
    ]
    rr = [(base_r, base_r * 0.88), (base_r * 0.78, base_r * 0.68),
          (base_r * 0.42, base_r * 0.36), (0.0025, 0.0025)]
    geo = sm.sweep(pts, rr, seg=seg, steps=2, ref=(0.0, 0.0, 1.0))
    dark, hi = shade(p["bristle"], color_k), shade(p["bristle_hi"], color_k)

    def col(x, y, z):
        t = clamp((y - by) / max(length, 1e-4))
        return mixc(dark, hi, smoothstep(0.15, 1.0, t) * 0.85)

    add(main, geo, dark, MAT_LEATHER, color_fn=col)


def _build_body(main, p):
    spine = [(0.0, 0.860, -0.92), (0.0, 0.870, -0.60), (0.0, 0.900, -0.20),
             (0.0, 0.930, 0.18), (0.0, 0.925, 0.45), (0.0, 0.910, 0.62)]

    def body_sec(t):
        return interp_keys([
            (0.00, {"rx": 0.185, "ry": 0.200, "up": 0.020, "exp": 2.2}),
            (0.12, {"rx": 0.300, "ry": 0.295, "up": 0.010, "exp": 2.25}),
            (0.34, {"rx": 0.362, "ry": 0.385, "up": 0.000, "exp": 2.3}),
            (0.58, {"rx": 0.402, "ry": 0.436, "up": 0.022, "exp": 2.3}),
            (0.76, {"rx": 0.388, "ry": 0.425, "up": 0.030, "exp": 2.3}),
            (0.90, {"rx": 0.345, "ry": 0.360, "up": 0.018, "exp": 2.2}),
            (1.00, {"rx": 0.292, "ry": 0.282, "up": 0.000, "exp": 2.15}),
        ], t)

    body = sm.loft(spine, body_sec, seg=40, steps=5, ref=(0.0, 1.0, 0.0))

    def body_warp(x, y, z):
        # belly sag between the legs
        sag = gauss(z, 0.0, 0.34) * smoothstep(0.88, 0.62, y)
        y -= 0.075 * sag
        # shoulder muscle swells at the sides
        for sx in (-1.0, 1.0):
            bulge = gauss(z, 0.18, 0.22) * gauss(y, 0.88, 0.22) * smoothstep(0.10, 0.30, sx * x)
            x += sx * 0.026 * bulge
        # haunch swell at the rear
        for sx in (-1.0, 1.0):
            bulge = gauss(z, -0.62, 0.22) * gauss(y, 0.78, 0.22) * smoothstep(0.08, 0.26, sx * x)
            x += sx * 0.030 * bulge
        # subtle hide ripple so the flank catches highlights
        r = math.sqrt(x * x + (y - 0.92) ** 2)
        if r > 0.2:
            ripple = 0.006 * math.sin(z * 17.0 + y * 9.0) + 0.004 * math.sin(z * 31.0 - y * 14.0)
            x += x * ripple * 2.0
            y += (y - 0.92) * ripple * 1.5
        return (x, y, z)

    body = sm.warp(body, body_warp)
    add(main, body, p["hide"], MAT_LEATHER, color_fn=lambda x, y, z: _hide_grad(p, x, y, z))

    # heavy shoulder hump mass blending into the neck
    ell(main, (0.0, 0.960, 0.24), (0.315, 0.330, 0.300), p["hide"], MAT_LEATHER,
        seg=26, rings=14, color_fn=lambda x, y, z: _hide_grad(p, x, y, z))
    # rump mass
    ell(main, (0.0, 0.850, -0.72), (0.305, 0.305, 0.255), p["hide"], MAT_LEATHER,
        seg=24, rings=14, color_fn=lambda x, y, z: _hide_grad(p, x, y, z))


def _build_head(main, p):
    hide, belly, tusk = p["hide"], p["belly"], p["tusk"]
    hide_mid = shade(hide, 0.94)
    hide_dark = p["hide_dark"]

    # ---- Neck stump tucked inside the chest -------------------------------
    # The translation-only rig thrusts and dips the head for the bite; this
    # collar stays buried in the torso through the whole move so no seam opens.
    neck = sm.loft([(0.0, 0.965, 0.22), (0.0, 0.975, 0.42), (0.0, 0.985, 0.62)],
                   lambda t: interp_keys([
                       (0.0, {"rx": 0.225, "ry": 0.220, "exp": 2.25}),
                       (0.5, {"rx": 0.245, "ry": 0.238, "exp": 2.25}),
                       (1.0, {"rx": 0.262, "ry": 0.250, "exp": 2.25}),
                   ], t), seg=28, steps=5, ref=(0.0, 1.0, 0.0))
    add(main, neck, hide, MAT_LEATHER, color_fn=lambda x, y, z: _hide_grad(p, x, y, z))

    # ---- Skull, cheeks and muzzle: one continuous loft --------------------
    spine = [(0.0, 1.010, 0.58), (0.0, 0.995, 0.78), (0.0, 0.955, 0.98),
             (0.0, 0.915, 1.17), (0.0, 0.885, 1.35), (0.0, 0.870, 1.47),
             (0.0, 0.864, 1.525)]

    def head_sec(t):
        return interp_keys([
            (0.00, {"rx": 0.255, "ry": 0.242, "up": 0.000, "exp": 2.25}),
            (0.20, {"rx": 0.272, "ry": 0.236, "up": 0.006, "exp": 2.25}),
            (0.40, {"rx": 0.236, "ry": 0.205, "up": -0.004, "exp": 2.3}),
            (0.62, {"rx": 0.190, "ry": 0.164, "up": -0.014, "exp": 2.3}),
            (0.82, {"rx": 0.162, "ry": 0.150, "up": -0.020, "exp": 2.35}),
            (0.94, {"rx": 0.155, "ry": 0.147, "up": -0.020, "exp": 2.35}),
            (1.00, {"rx": 0.124, "ry": 0.114, "up": -0.020, "exp": 2.3}),
        ], t)

    head = sm.loft(spine, head_sec, seg=36, steps=5, ref=(0.0, 1.0, 0.0))

    def head_warp(x, y, z):
        # cheeks / jowls bulge above the jaw hinge
        for sx in (-1.0, 1.0):
            jowl = gauss(z, 0.86, 0.13) * gauss(y, 0.87, 0.10) * smoothstep(0.04, 0.22, sx * x)
            x += sx * 0.038 * jowl
            y -= 0.016 * jowl
        # forehead planes and a defined snout bridge
        if z > 0.85:
            t = smoothstep(0.85, 1.20, z)
            if y > 0.93:
                y -= 0.020 * t * gauss(x, 0.0, 0.11)
            x *= 1.0 - 0.06 * t * smoothstep(0.86, 1.38, z)
        # nose flare just behind the disc
        if z > 1.32:
            k = smoothstep(1.32, 1.48, z)
            y += (y - 0.86) * 0.10 * k
            x += x * 0.10 * k
        # slight snout wrinkle ridges
        wrinkle = 0.005 * math.sin(z * 46.0) * smoothstep(1.10, 1.25, z) * (1.0 - smoothstep(1.42, 1.50, z))
        if y > 0.86:
            y += wrinkle
        return (x, y, z)

    head = sm.warp(head, head_warp)

    def head_col(x, y, z):
        base = _hide_grad(p, x, y, z)
        # darker forehead and snout bridge
        base = mixc(base, hide_dark, gauss(x, 0.0, 0.13) * smoothstep(0.82, 1.05, z) * smoothstep(0.95, 1.05, y) * 0.45)
        # lighter cheek / jowl underside
        base = mixc(base, shade(belly, 1.02), smoothstep(0.95, 0.76, y) * smoothstep(0.70, 0.95, z) * 0.45)
        # dark bruising around the eye socket
        for sx in (-1.0, 1.0):
            base = mixc(base, hide_dark, gauss(x, sx * 0.156, 0.055) * gauss(y, 1.035, 0.050) * gauss(z, 1.11, 0.06) * 0.65)
        return base

    add(main, head, hide, MAT_LEATHER, color_fn=head_col)

    # ---- Nose disc with nostrils ------------------------------------------
    disc_prof = sm.smooth_profile([(0.150, -0.045), (0.160, -0.010), (0.164, 0.018),
                                   (0.152, 0.047), (0.118, 0.066), (0.064, 0.078),
                                   (0.0, 0.081)], 3)
    disc = sm.lathe(disc_prof, seg=32, sx=1.07, sz=0.82)
    disc = sm.xform_geo(disc, rot=(math.pi * 0.5, 0.0, 0.0),
                        offset=(0.0, 0.866, 1.462))
    add(main, disc, p["nose"], MAT_LEATHER,
        color_fn=lambda x, y, z: mixc(p["nose"], shade(p["nose"], 0.62), clamp((z - 1.47) * 8.0) * 0.6 + clamp(-y * 2.0 + 1.3) * 0.2))
    # ring of hide right behind the disc
    add(main, sm.torus((0.0, 0.866, 1.452), 0.163, 0.133, 0.017, seg=30, tube_seg=8),
        shade(hide, 0.78), MAT_LEATHER)
    for s in (-1.0, 1.0):
        ell(main, (s * 0.060, 0.879, 1.548), (0.029, 0.036, 0.014), (0.09, 0.065, 0.055),
            MAT_NONE, rot=(0.0, s * 0.20, 0.0), seg=16, rings=9)
        ell(main, (s * 0.060, 0.879, 1.556), (0.016, 0.022, 0.008), (0.03, 0.02, 0.02),
            MAT_NONE, seg=12, rings=7)
    # philtrum groove in the nose disc
    add(main, sm.sweep([(0.0, 0.842, 1.552), (0.0, 0.866, 1.556), (0.0, 0.892, 1.552)],
                       [(0.008, 0.006), (0.010, 0.007), (0.008, 0.006)], seg=8, steps=3),
        shade(p["nose"], 0.55), MAT_NONE)

    # ---- Lower jaw and mouth line -----------------------------------------
    jaw = sm.loft([(0.0, 0.800, 0.82), (0.0, 0.776, 1.02), (0.0, 0.750, 1.22),
                   (0.0, 0.736, 1.38), (0.0, 0.742, 1.470)],
                  lambda t: interp_keys([
                      (0.0, {"rx": 0.205, "ry": 0.086, "exp": 2.3}),
                      (0.35, {"rx": 0.178, "ry": 0.072, "exp": 2.3}),
                      (0.68, {"rx": 0.132, "ry": 0.056, "exp": 2.3}),
                      (0.90, {"rx": 0.104, "ry": 0.044, "exp": 2.25}),
                      (1.0, {"rx": 0.084, "ry": 0.034, "exp": 2.2}),
                  ], t), seg=28, steps=4, ref=(0.0, 1.0, 0.0))
    add(main, jaw, shade(belly, 0.95), MAT_LEATHER,
        color_fn=lambda x, y, z: mixc(shade(belly, 1.02), shade(hide, 0.82), clamp((y - 0.70) * 8.0) * 0.55))
    for s in (-1.0, 1.0):
        add(main, sm.sweep([(s * 0.185, 0.812, 0.92), (s * 0.170, 0.802, 1.10),
                            (s * 0.140, 0.790, 1.28), (s * 0.104, 0.776, 1.43),
                            (s * 0.070, 0.766, 1.50)],
                           [0.016, 0.015, 0.013, 0.011, 0.008], seg=9, steps=3),
            (0.20, 0.13, 0.11), MAT_NONE)
        # lower lip edge
        add(main, sm.sweep([(s * 0.165, 0.745, 0.95), (s * 0.150, 0.722, 1.12),
                            (s * 0.122, 0.700, 1.28), (s * 0.088, 0.700, 1.43)],
                           [0.028, 0.025, 0.020, 0.014], seg=10, steps=3),
            shade(belly, 0.86), MAT_LEATHER)

    # ---- Tusks (big curved lower pair, shorter upper warts) ---------------
    def tusk_col(x, y, z):
        t = clamp((z - 1.28) * 2.4)
        return mixc((0.66, 0.57, 0.40), (0.97, 0.94, 0.84), smoothstep(0.0, 0.7, t))

    for s in (-1.0, 1.0):
        big = [(s * 0.150, 0.775, 1.300), (s * 0.188, 0.800, 1.360),
               (s * 0.224, 0.876, 1.404), (s * 0.245, 0.966, 1.420),
               (s * 0.246, 1.048, 1.404)]
        add(main, sm.sweep(big, [0.052, 0.046, 0.038, 0.027, 0.006], seg=14, steps=4,
                           ref=(0.0, 0.0, 1.0)), tusk, MAT_NONE, color_fn=tusk_col)
        # tusk root collar
        ell(main, (s * 0.155, 0.782, 1.318), (0.058, 0.050, 0.040), shade(belly, 0.82),
            MAT_LEATHER, seg=16, rings=9)
        small = [(s * 0.182, 0.955, 1.268), (s * 0.212, 0.996, 1.310),
                 (s * 0.230, 1.042, 1.334)]
        add(main, sm.sweep(small, [0.034, 0.024, 0.005], seg=12, steps=3, ref=(0.04, 0.0, 1.0)),
            shade(tusk, 0.92), MAT_NONE, color_fn=tusk_col)

    # ---- Ears: leaf-shaped blades with inner ear --------------------------
    ear_spine = [(0.205, 1.118, 0.790), (0.262, 1.175, 0.782),
                 (0.322, 1.214, 0.752), (0.372, 1.236, 0.712)]

    def ear_sec(t):
        return interp_keys([
            (0.0, {"rx": 0.070, "ry": 0.030, "exp": 2.2}),
            (0.35, {"rx": 0.096, "ry": 0.028, "exp": 2.3}),
            (0.72, {"rx": 0.078, "ry": 0.019, "exp": 2.2}),
            (1.0, {"rx": 0.020, "ry": 0.006, "exp": 2.0}),
        ], t)

    for s in (-1.0, 1.0):
        pts = [(s * x, y, z) for x, y, z in ear_spine]
        ear = sm.loft(pts, ear_sec, seg=24, steps=4, ref=(0.0, 1.0, 0.0))
        add(main, ear, shade(hide, 0.88), MAT_LEATHER,
            color_fn=lambda x, y, z: mixc(shade(hide, 0.7), shade(hide, 1.08), clamp((y - 1.12) * 4.0)))
        inner = sm.xform_geo(ear, offset=(-s * 0.014, 0.004, 0.022), scale=(0.82, 0.86, 0.7))
        add(main, inner, (0.50, 0.33, 0.27), MAT_LEATHER,
            color_fn=lambda x, y, z: mixc((0.42, 0.26, 0.22), (0.62, 0.42, 0.34), clamp((y - 1.14) * 5.0)))
        # tuft of bristles inside the ear
        for k in range(3):
            _bristle(main, (s * (0.24 + 0.03 * k), 1.17 + 0.015 * k, 0.78 - 0.02 * k),
                     0.07 + 0.02 * k, -0.4, s * (0.5 + 0.25 * k), p, base_r=0.014, seg=6)

    # ---- Eyes and heavy brows ---------------------------------------------
    for s in (-1.0, 1.0):
        ell(main, (s * 0.146, 1.036, 1.088), (0.044, 0.040, 0.036), hide_dark, MAT_LEATHER,
            seg=18, rings=10)
        ell(main, (s * 0.157, 1.036, 1.118), (0.031, 0.029, 0.027), (0.075, 0.055, 0.045),
            MAT_NONE, seg=20, rings=12)
        ell(main, (s * 0.165, 1.038, 1.143), (0.017, 0.018, 0.012), (0.85, 0.55, 0.18),
            MAT_NONE, emissive=0.45, seg=16, rings=9)
        ell(main, (s * 0.168, 1.038, 1.152), (0.008, 0.011, 0.006), (0.03, 0.02, 0.02),
            MAT_NONE, seg=12, rings=7)
        ell(main, (s * 0.171, 1.046, 1.150), (0.004, 0.004, 0.003), (0.95, 0.92, 0.84),
            MAT_NONE, emissive=0.3, seg=8, rings=5)
        # upper lid ridge / brow
        add(main, sm.sweep([(s * 0.196, 1.078, 1.008), (s * 0.176, 1.094, 1.080),
                            (s * 0.120, 1.098, 1.146)],
                           [(0.036, 0.030), (0.034, 0.028), (0.022, 0.018)], seg=12, steps=3),
            shade(hide, 0.78), MAT_LEATHER)
        add(main, sm.sweep([(s * 0.186, 1.068, 1.020), (s * 0.170, 1.080, 1.082),
                            (s * 0.126, 1.088, 1.138)],
                           [0.018, 0.016, 0.010], seg=9, steps=3),
            hide_dark, MAT_LEATHER)
        # cheek crease under the eye
        add(main, sm.sweep([(s * 0.196, 0.962, 0.960), (s * 0.172, 0.940, 1.060),
                            (s * 0.140, 0.924, 1.150)],
                           [0.022, 0.020, 0.013], seg=10, steps=3),
            shade(hide, 0.80), MAT_LEATHER)
        # snout warts
        ell(main, (s * 0.156, 0.955, 1.215), (0.026, 0.024, 0.028), shade(hide, 0.9),
            MAT_LEATHER, seg=14, rings=8)
        ell(main, (s * 0.150, 0.928, 1.300), (0.019, 0.017, 0.020), shade(hide, 0.86),
            MAT_LEATHER, seg=12, rings=7)


# ---------------------------------------------------------------------------
# Legs, hooves, mane, tail and harness
# ---------------------------------------------------------------------------


def _leg(main, p, x, z_top, front=True):
    hide = p["hide"]
    dark = p["hoof"]
    if front:
        # Shoulder -> forearm -> forward knee -> slim cannon -> fetlock -> pastern
        spine = [(x, 0.820, z_top + 0.00), (x, 0.640, z_top + 0.050),
                 (x, 0.480, z_top + 0.062), (x, 0.330, z_top + 0.005),
                 (x, 0.145, z_top + 0.012), (x, 0.092, z_top + 0.040)]
        radii = [(0.152, 0.170), (0.110, 0.126), (0.090, 0.100),
                 (0.065, 0.073), (0.081, 0.086), (0.061, 0.067)]
        haunch = ((x * 0.78, 0.750, z_top - 0.02), (0.176, 0.268, 0.228))
    else:
        # Haunch -> thigh -> angled hock -> slim cannon -> fetlock -> pastern
        spine = [(x, 0.830, z_top - 0.00), (x, 0.660, z_top - 0.095),
                 (x, 0.495, z_top - 0.190), (x, 0.325, z_top - 0.118),
                 (x, 0.145, z_top - 0.076), (x, 0.092, z_top - 0.040)]
        radii = [(0.158, 0.178), (0.123, 0.143), (0.089, 0.101),
                 (0.063, 0.073), (0.079, 0.084), (0.060, 0.066)]
        haunch = ((x * 0.80, 0.765, z_top - 0.02), (0.192, 0.292, 0.246))
    leg = sm.sweep(spine, radii, seg=22, steps=5, ref=(0.0, 1.0, 0.0), exp=2.25)

    def leg_col(vx, vy, vz):
        col = _hide_grad(p, vx, vy, vz)
        # darker toward the hoof (stocking)
        return mixc(col, shade(hide, 0.55), smoothstep(0.34, 0.08, vy) * 0.7)

    add(main, leg, hide, MAT_LEATHER, color_fn=leg_col)
    ell(main, haunch[0], haunch[1], hide, MAT_LEATHER, seg=26, rings=14,
        color_fn=lambda vx, vy, vz: _hide_grad(p, vx, vy, vz))
    # knee / hock bulge (sits inside the leg so there is no ball seam)
    ell(main, (x, 0.480 if front else 0.495, z_top + (0.062 if front else -0.190)),
        (0.046, 0.055, 0.045), shade(hide, 0.92), MAT_LEATHER, seg=16, rings=9)
    # fetlock tuft
    zf = z_top + (0.012 if front else -0.076)
    for k in range(3):
        _bristle(main, (x + (k - 1) * 0.030, 0.160, zf - 0.070), 0.10 + 0.015 * k,
                 0.25, (k - 1) * 0.25, p, base_r=0.018, seg=6)
    # cloven hoof: two toes with a dark cleft, sole flat on y = 0
    zh = z_top + (0.058 if front else -0.046)
    for s in (-1.0, 1.0):
        tx = x + s * 0.039
        toe = sm.sweep([(tx, 0.096, zh - 0.006), (tx + s * 0.003, 0.048, zh + 0.006),
                        (tx + s * 0.006, 0.0, zh + 0.016)],
                       [(0.039, 0.058), (0.046, 0.068), (0.050, 0.080)],
                       seg=18, steps=3, ref=(0.0, 1.0, 0.0), exp=3.4)
        add(main, toe, dark, MAT_NONE,
            color_fn=lambda vx, vy, vz: mixc(dark, (0.15, 0.12, 0.10), smoothstep(0.09, 0.01, vy) * 0.55))
    # dewclaws at the back of the fetlock
    for s in (-1.0, 1.0):
        add(main, sm.sweep([(x + s * 0.036, 0.128, zf - 0.068), (x + s * 0.042, 0.088, zf - 0.092),
                            (x + s * 0.044, 0.062, zf - 0.104)],
                           [0.016, 0.014, 0.006], seg=9, steps=3),
            shade(dark, 1.1), MAT_NONE)


def _build_mane(torso, head, p):
    # centre line of the crest from forehead over the hump to the rump
    # Crest starts behind the forehead (between the ears) so no stray spikes
    # sit above the eyes; it runs over the hump down to the rump.  Bristles
    # rooted on the neck/head side follow the head part so the bite does not
    # leave them floating; the rest ride the torso.
    crest = [(0.88, 1.275), (0.80, 1.300), (0.70, 1.328), (0.60, 1.350),
             (0.48, 1.368), (0.36, 1.385), (0.22, 1.380), (0.08, 1.350),
             (-0.06, 1.312), (-0.20, 1.272), (-0.34, 1.228), (-0.48, 1.185),
             (-0.62, 1.140), (-0.76, 1.085), (-0.88, 1.030)]
    samples = sm.catmull(crest, samples=3)
    nz = samples[0][0] - samples[-1][0]
    # centre mohawk row: sunk into the crest so no base seam shows
    n = 19
    for i in range(n):
        f = i / (n - 1) * (len(samples) - 1)
        k = min(len(samples) - 2, int(f))
        u = f - k
        z = samples[k][0] + (samples[k + 1][0] - samples[k][0]) * u
        y = samples[k][1] + (samples[k + 1][1] - samples[k][1]) * u - 0.060
        t = i / (n - 1)
        length = 0.060 + 0.285 * math.sin(min(1.0, t * 1.16) * math.pi) ** 0.72
        if t > 0.80:
            length *= 0.62 + 0.38 * (1.0 - t) / 0.20
        jitter = math.sin(i * 2.7) * 0.026
        _bristle(head if z >= 0.62 else torso,
                 (0.012 * math.sin(i * 2.1), y, z), length + jitter,
                 0.74 + 0.16 * math.sin(i * 1.3), 0.10 * math.sin(i * 1.9), p,
                 base_r=0.044 + 0.008 * math.sin(t * math.pi),
                 seg=8, color_k=1.0 + 0.12 * math.sin(i * 3.1))
    # Dense flanking rows: three tucked rows per side make one thick brush
    # crest instead of a thin comb of spikes.
    z_front = samples[0][0]
    for s in (-1.0, 1.0):
        for row, (xoff, lscale, count, zspan, zshift) in enumerate(
                ((0.042, 0.64, 14, 1.18, 0.000), (0.084, 0.52, 12, 1.18, 0.030),
                 (0.132, 0.36, 9, 0.86, 0.060))):
            for i in range(count):
                t = i / (count - 1.0)
                z = z_front - zshift - t * zspan + 0.018 * math.sin(i * 2.4)
                kk = min(len(samples) - 2, max(0, int((z_front - z) / nz * (len(samples) - 1))))
                yk = samples[kk][1] - 0.072 - row * 0.024
                length = (0.085 + 0.175 * math.sin(min(1.0, t * 1.22) * math.pi) ** 0.7) * lscale
                _bristle(head if z >= 0.62 else torso,
                         (s * xoff * (0.9 + 0.25 * t), yk, z), length, 0.76,
                         s * (0.26 + 0.14 * row) * (0.85 + 0.22 * math.sin(i * 1.9)), p,
                         base_r=(0.033 if row == 0 else (0.030 if row == 1 else 0.027)), seg=7,
                         color_k=0.92 + 0.10 * math.sin(i * 2.3 + row))
        # cheek and jowl ruff
        for i in range(6):
            t = i / 5.0
            _bristle(head, (s * (0.205 - 0.045 * t), 0.950 - 0.105 * t, 0.80 - 0.10 * t),
                     0.11 - 0.03 * t, 0.35, s * 0.60, p, base_r=0.027, seg=6, color_k=0.9)


def _build_tail(main, p):
    add(main, sm.sweep([(0.0, 0.955, -0.925), (0.0, 0.900, -1.030),
                        (0.0, 0.800, -1.095), (0.0, 0.690, -1.090)],
                       [0.038, 0.032, 0.025, 0.018], seg=12, steps=4),
        p["hide"], MAT_LEATHER, color_fn=lambda x, y, z: _hide_grad(p, x, y, z))
    for k in range(7):
        a = (k - 3) / 3.0
        _bristle(main, (a * 0.020, 0.690, -1.090), 0.135 + 0.025 * math.cos(a * 1.4),
                 0.35, a * 0.55, p, base_r=0.022, seg=6, color_k=0.95)


def _build_harness(main, p):
    leather, brass = p["leather"], p["brass"]
    collar = sm.torus((0.0, 0.0, 0.0), 0.392, 0.392, 0.044, seg=40, tube_seg=10)
    collar = sm.xform_geo(collar, rot=(math.pi * 0.5 + 0.10, 0.0, 0.0), offset=(0.0, 0.955, 0.470))
    add(main, collar, leather, MAT_LEATHER,
        color_fn=lambda x, y, z: mixc(shade(leather, 0.72), shade(leather, 1.25), clamp((y - 0.56) * 1.4) * 0.6 + clamp(-z * -1.0 + 0.5) * 0.2))
    # brass studs around the visible front of the collar
    for k in range(9):
        th = -1.05 + k * 0.2625
        cx = math.sin(th) * 0.405
        cy = 0.955 - math.cos(th) * 0.400
        cz = 0.482 + 0.020 * math.sin(th * 2.0) ** 2
        ell(main, (cx, cy, cz), (0.022, 0.022, 0.016), brass, MAT_METAL, seg=14, rings=8)
    # second band behind the shoulders
    band2 = sm.torus((0.0, 0.0, 0.0), 0.382, 0.405, 0.030, seg=36, tube_seg=8)
    band2 = sm.xform_geo(band2, rot=(math.pi * 0.5 + 0.16, 0.0, 0.0), offset=(0.0, 0.955, 0.20))
    add(main, band2, shade(leather, 0.92), MAT_LEATHER)
    for k in range(3):
        th = -0.45 + k * 0.45
        ell(main, (math.sin(th) * 0.382, 0.955 - math.cos(th) * 0.405, 0.248),
            (0.018, 0.018, 0.013), brass, MAT_METAL, seg=12, rings=7)
    # hanging medallion on the chest
    ell(main, (0.0, 0.648, 0.470), (0.060, 0.066, 0.022), brass, MAT_METAL, seg=20, rings=10)
    ell(main, (0.0, 0.648, 0.486), (0.030, 0.034, 0.014), (0.50, 0.30, 0.16), MAT_LEATHER,
        seg=14, rings=8)
    add(main, sm.sweep([(0.0, 0.760, 0.475), (0.0, 0.700, 0.486), (0.0, 0.662, 0.470)],
                       [0.012, 0.012, 0.010], seg=8, steps=3), shade(leather, 0.8), MAT_LEATHER)


def build_sculpted_boar():
    """Build the detailed sculpted opening boar as six rigged quadruped parts."""
    p = _boar_palette()
    parts = {role: Part(role, role) for role in BOAR_ROLES}
    torso, head = parts["torso"], parts["head"]
    _build_body(torso, p)
    _build_head(head, p)
    _leg(parts["leg_l"], p, -0.265, 0.30, front=True)
    _leg(parts["leg_r"], p, 0.265, 0.30, front=True)
    _leg(parts["leg_bl"], p, -0.275, -0.56, front=False)
    _leg(parts["leg_br"], p, 0.275, -0.56, front=False)
    _build_mane(torso, head, p)
    _build_tail(torso, p)
    _build_harness(torso, p)
    for role, part in parts.items():
        _recenter(part, BOAR_RIG[role])
    return [parts[role] for role in BOAR_ROLES]


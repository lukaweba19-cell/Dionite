"""Sculpted Oathblade: the Crusader hero's held longsword.

Built with model_smooth.py as the reference weapon: a beveled, fullered diamond
blade, curved gold crossguard with sapphire cabochons, wire-bound crimson grip
and a faceted pommel.  Origin is the grip centre (the palm); the blade runs
mostly along +Y (leaning 14 degrees outward in +X so it clears the pauldron)
and the flat of the blade faces +Z so the runtime's held-item placement (hand
point + hero yaw, no extra rotation) shows it upright in hand.
"""
import math

import model_smooth as sm
from model_kit import (MAT_LEATHER, MAT_METAL, MAT_NONE, Part, hex_rgb, shade)
from model_sculpt import (add, clamp, ell, gauss, interp_keys, mixc, smoothstep)


def _oath_palette():
    return {
        "steel": hex_rgb("#c6ccd8"),
        "steel_hi": hex_rgb("#e8ecf4"),
        "steel_dk": hex_rgb("#7c8494"),
        "gold": hex_rgb("#d4ad58"),
        "gold_hi": hex_rgb("#f0d488"),
        "gold_dk": hex_rgb("#8a6a2c"),
        "wrap": hex_rgb("#4f151b"),
        "wrap_hi": hex_rgb("#7a2a30"),
        "jewel": hex_rgb("#24638f"),
        "jewel_hi": hex_rgb("#4aa0d8"),
    }


def _gold_col(p, x, y, z):
    return mixc(shade(p["gold"], 0.70), p["gold_hi"],
                clamp(0.32 + z * 6.0 + (y - 0.085) * 2.2))


def _build_blade(main, p):
    spine = [(0.0, 0.085, 0.0), (0.0, 0.30, 0.0), (0.0, 0.62, 0.0),
             (0.0, 0.92, 0.0), (0.0, 1.10, 0.0), (0.0, 1.18, 0.0)]
    keys = [
        (0.00, {"w": 0.060, "h": 0.0155, "full": 0.0}),
        (0.07, {"w": 0.070, "h": 0.0172, "full": 0.70}),
        (0.34, {"w": 0.065, "h": 0.0158, "full": 0.85}),
        (0.58, {"w": 0.061, "h": 0.0148, "full": 0.72}),
        (0.72, {"w": 0.057, "h": 0.0138, "full": 0.24}),
        (0.82, {"w": 0.051, "h": 0.0122, "full": 0.0}),
        (0.90, {"w": 0.041, "h": 0.0102, "full": 0.0}),
        (0.96, {"w": 0.026, "h": 0.0072, "full": 0.0}),
        (0.99, {"w": 0.011, "h": 0.0036, "full": 0.0}),
        (1.00, {"w": 0.0012, "h": 0.0010, "full": 0.0}),
    ]

    def section(t):
        k = interp_keys(keys, t)
        w, h, full = k["w"], k["h"], k["full"]

        def point(th, tt):
            c, s = math.cos(th), math.sin(th)
            denom = abs(c) + abs(s)
            a = w * c / denom
            b = h * s / denom
            # Fuller channel down the centre of both flat faces.
            if full > 0.0:
                groove = math.exp(-(a / (0.34 * w + 1e-6)) ** 2)
                b *= 1.0 - full * 0.44 * groove
            return (a, b)

        return {"point": point, "rx": w, "ry": h}

    geo = sm.loft(spine, section, seg=24, ref=(0.0, 0.0, 1.0), steps=20)

    def blade_col(x, y, z):
        ax = abs(x)
        edge = smoothstep(0.022, 0.062, ax)
        tip = smoothstep(0.92, 1.16, y)
        col = mixc(shade(p["steel_dk"], 0.95), p["steel"], smoothstep(0.12, 0.72, y))
        col = mixc(col, p["steel_hi"], edge * 0.55)
        col = mixc(col, p["steel_hi"], tip * 0.38)
        groove = gauss(x, 0.0, 0.021) * smoothstep(0.10, 0.28, y) * (1.0 - smoothstep(0.70, 0.86, y))
        col = mixc(col, p["steel_dk"], groove * 0.55)
        return col

    # MAT_NONE keeps the blade on the vertex-colour/steel shading path: the
    # metal photo texture used for the hero's gold plate would otherwise turn
    # the polished steel into the same hammered gold leaf as the armour.
    add(main, geo, p["steel"], MAT_NONE, crease=34.0, color_fn=blade_col)


def _build_guard(main, p):
    gold, gold_hi = p["gold"], p["gold_hi"]
    col = lambda x, y, z: _gold_col(p, x, y, z)

    # Central boss and collars around the blade root.
    ell(main, (0.0, 0.088, 0.0), (0.040, 0.042, 0.038), gold, MAT_METAL,
        seg=22, rings=12, color_fn=col)
    add(main, sm.torus((0.0, 0.120, 0.0), 0.037, 0.030, 0.0095, seg=26, tube_seg=8),
        gold_hi, MAT_METAL)
    add(main, sm.torus((0.0, 0.058, 0.0), 0.028, 0.026, 0.009, seg=24, tube_seg=8),
        shade(gold, 0.84), MAT_METAL)

    # Curved quillons sweeping forward and curling up into leaf finials.
    pts = [(0.0, 0.086, 0.0), (0.050, 0.080, 0.006), (0.108, 0.068, 0.018),
           (0.168, 0.066, 0.024), (0.218, 0.084, 0.018), (0.248, 0.126, 0.002),
           (0.256, 0.166, -0.014)]
    radii = [(0.021, 0.030), (0.022, 0.032), (0.020, 0.030), (0.017, 0.025),
             (0.013, 0.019), (0.008, 0.012), (0.003, 0.004)]
    quillon = sm.sweep(pts, radii, seg=16, steps=14, ref=(0.0, 0.0, 1.0))
    for s in (-1.0, 1.0):
        g = quillon if s > 0 else sm.mirror_x(quillon)
        add(main, g, gold, MAT_METAL, color_fn=col)
        # upward-curled leaf tip
        leaf_pts = [(s * 0.250, 0.146, -0.008), (s * 0.272, 0.182, -0.024),
                    (s * 0.282, 0.220, -0.046)]
        add(main, sm.sweep(leaf_pts, [(0.011, 0.015), (0.010, 0.013), (0.003, 0.004)],
                           seg=10, steps=6), gold_hi, MAT_METAL)

    # Sapphire cabochons set in gold bezels on both faces of the guard.
    for s in (-1.0, 1.0):
        bez = sm.torus((0.0, 0.0, 0.0), 0.021, 0.024, 0.006, seg=20, tube_seg=7)
        bez = sm.xform_geo(bez, rot=(math.pi * 0.5, 0.0, 0.0),
                           offset=(0.0, 0.088, s * 0.038))
        add(main, bez, gold_hi, MAT_METAL)
        ell(main, (0.0, 0.088, s * 0.037), (0.015, 0.018, 0.009), p["jewel"], MAT_NONE,
            emissive=0.18, seg=18, rings=10,
            color_fn=lambda x, y, z: mixc(p["jewel"], p["jewel_hi"],
                                          clamp(0.25 + (y - 0.075) * 9.0)))


def _build_grip(main, p):
    wrap, wrap_hi = p["wrap"], p["wrap_hi"]
    spine = [(0.0, -0.122, 0.0), (0.0, -0.060, 0.0), (0.0, 0.0, 0.0),
             (0.0, 0.048, 0.0), (0.0, 0.082, 0.0)]

    def sec(t):
        return interp_keys([
            (0.00, {"rx": 0.025, "ry": 0.022, "exp": 2.3}),
            (0.25, {"rx": 0.029, "ry": 0.024, "exp": 2.4}),
            (0.55, {"rx": 0.027, "ry": 0.023, "exp": 2.4}),
            (0.82, {"rx": 0.025, "ry": 0.022, "exp": 2.3}),
            (1.00, {"rx": 0.023, "ry": 0.021, "exp": 2.3}),
        ], t)

    geo = sm.loft(spine, sec, seg=20, ref=(0.0, 0.0, 1.0), steps=8)

    def grip_col(x, y, z):
        return mixc(shade(wrap, 0.68), wrap_hi, clamp(0.38 + z * 9.0 + x * 4.0))

    add(main, geo, wrap, MAT_LEATHER, color_fn=grip_col)
    # Leather wrap ridges spiralling up the grip.
    for i in range(6):
        y = -0.100 + i * 0.034
        rib = sm.torus((0.0, 0.0, 0.0), 0.0278, 0.0238, 0.0062, seg=22, tube_seg=7)
        rib = sm.xform_geo(rib, rot=(0.26, 0.0, 0.0), offset=(0.0, y, 0.0))
        add(main, rib, wrap_hi if i % 2 == 0 else shade(wrap, 0.80), MAT_LEATHER)
    # Gold ferrules above and below the wrap.
    add(main, sm.torus((0.0, 0.070, 0.0), 0.026, 0.023, 0.0085, seg=24, tube_seg=8),
        p["gold_hi"], MAT_METAL)
    add(main, sm.torus((0.0, -0.114, 0.0), 0.026, 0.023, 0.0085, seg=24, tube_seg=8),
        p["gold"], MAT_METAL)


def _build_pommel(main, p):
    gold, gold_hi = p["gold"], p["gold_hi"]
    prof = [(0.0, -0.060), (0.020, -0.056), (0.040, -0.040), (0.052, -0.018),
            (0.054, 0.004), (0.048, 0.026), (0.032, 0.042), (0.024, 0.052)]
    geo = sm.lathe(prof, seg=12, sx=1.0, sy=1.0, sz=0.82, center=(0.0, -0.168, 0.0))

    def pom_col(x, y, z):
        return mixc(shade(gold, 0.68), gold_hi,
                    clamp(0.30 + (y + 0.168) * 7.0 + z * 5.0))

    add(main, geo, gold, MAT_METAL, crease=40.0, color_fn=pom_col)
    add(main, sm.torus((0.0, -0.168, 0.0), 0.051, 0.042, 0.008, seg=26, tube_seg=8),
        gold_hi, MAT_METAL)
    for s in (-1.0, 1.0):
        bez = sm.torus((0.0, 0.0, 0.0), 0.021, 0.023, 0.006, seg=20, tube_seg=7)
        bez = sm.xform_geo(bez, rot=(math.pi * 0.5, 0.0, 0.0),
                           offset=(0.0, -0.168, s * 0.044))
        add(main, bez, gold_hi, MAT_METAL)
        ell(main, (0.0, -0.168, s * 0.043), (0.015, 0.018, 0.009), p["jewel"], MAT_NONE,
            emissive=0.20, seg=18, rings=10)


def _tilt_outward(part, deg):
    """Lean the blade away from the body (+X) about the grip origin."""
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    verts = []
    for v in part.verts:
        x, y, z, nx, ny, nz = v[0], v[1], v[2], v[3], v[4], v[5]
        verts.append((x * c + y * s, -x * s + y * c, z,
                      nx * c + ny * s, -nx * s + ny * c, nz) + tuple(v[6:]))
    part.verts = verts


def build_sculpted_oathblade():
    """Build the hero's sculpted held sword as one 'main' Part (grip at origin)."""
    p = _oath_palette()
    main = Part("main", "main")
    _build_blade(main, p)
    _build_guard(main, p)
    _build_grip(main, p)
    _build_pommel(main, p)
    # Held upright beside the pauldron the blade would hide behind the shoulder;
    # leaning it 14 degrees outward clears the armour in the close-up and gives
    # the attack/cast silhouette a readable sword line.
    _tilt_outward(main, 14.0)
    return [main]

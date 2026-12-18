"""Category builders for the Dionite 3D model pipeline.

Each builder returns a list of Part objects (see tools/model_kit.py) in local
model space, metres, +Y up, +Z forward, feet on y=0. Character models use
rigid parts whose pivots match the runtime rig:

  humanoid: torso (waist y=0), head (neck y=0), arm_l/arm_r (shoulder y=0,
            hanging to -0.62), leg_l/leg_r (hip y=0, hanging to -0.80)
  beast:    torso (centre y=0), head (neck), leg_l/leg_r (front hips),
            leg_bl/leg_br (rear hips), legs hanging to -0.50
"""
import hashlib
import math

from model_kit import (Part, hex_rgb, make_box, make_cone, make_cyl, make_gem,
                       make_sphere, merge, mix, shade, transform)

HUMANOID_ROLES = ("torso", "head", "arm_l", "arm_r", "leg_l", "leg_r")
BEAST_ROLES = ("torso", "head", "leg_l", "leg_r", "leg_bl", "leg_br")


def _hash(text):
    return int(hashlib.sha256(str(text).encode()).hexdigest()[:8], 16)


def _rnd(text, i=0):
    h = int(hashlib.sha256(f"{text}:{i}".encode()).hexdigest()[:8], 16)
    return (h % 10000) / 10000.0


def _flip(geom):
    """Turn an upward +Y mesh into a downward-hanging one (y -> -y)."""
    return transform(geom, rot=(math.pi, 0.0, 0.0))


# ---------------------------------------------------------------------------
# Humanoid characters
# ---------------------------------------------------------------------------


def _add_headgear(head, gear, p, bulk):
    primary, secondary, metal = p["primary"], p["secondary"], p["metal"]
    accent, glow, skin = p["accent"], p["glow"], p["skin"]
    if gear == "helm":
        head.place(make_sphere(0.195, seg=10, rings=6, color=metal), offset=(0.0, 0.27, 0.0),
                   scale=(1.0, 1.0, 1.02))
        head.place(make_box((0.24, 0.17, 0.06), color=shade(metal, 0.72)),
                   offset=(0.0, 0.23, 0.15))
        head.place(make_box((0.19, 0.035, 0.035), color=glow, emissive=1.0),
                   offset=(0.0, 0.245, 0.185))
        head.place(make_box((0.055, 0.16, 0.34), color=accent), offset=(0.0, 0.40, -0.01))
        head.place(make_sphere(0.045, seg=6, rings=4, color=glow, emissive=0.7),
                   offset=(0.0, 0.30, 0.20))
    elif gear == "hood":
        head.place(make_cyl(0.245, 0.06, 0.44, seg=9, color=primary, sz=0.95),
                   offset=(0.0, 0.13, -0.03), rot=(-0.16, 0.0, 0.0))
        head.place(make_sphere(0.18, seg=9, rings=5, color=shade(primary, 0.42)),
                   offset=(0.0, 0.25, -0.03), scale=(1.0, 1.0, 0.8))
        head.place(make_box((0.24, 0.05, 0.03), color=accent), offset=(0.0, 0.115, 0.135))
    elif gear == "hat":
        head.place(make_cyl(0.36, 0.30, 0.045, seg=12, color=shade(primary, 0.8)),
                   offset=(0.0, 0.37, 0.0))
        head.place(make_cyl(0.175, 0.02, 0.46, seg=10, color=primary),
                   offset=(0.02, 0.41, -0.02), rot=(0.0, 0.0, -0.16))
        head.place(make_cyl(0.19, 0.185, 0.06, seg=10, color=accent), offset=(0.0, 0.41, 0.0))
        head.place(make_sphere(0.04, seg=6, rings=4, color=glow, emissive=0.9),
                   offset=(-0.09, 0.58, 0.09))
    elif gear == "crown":
        head.place(make_cyl(0.175, 0.175, 0.11, seg=10, color=metal), offset=(0.0, 0.38, 0.0))
        for i in range(6):
            a = i / 6.0 * math.tau
            head.place(make_cone(0.045, 0.13, seg=4, color=accent, emissive=0.15),
                       offset=(math.cos(a) * 0.16, 0.48, math.sin(a) * 0.16))
        head.place(make_gem(0.055, 0.11, glow, emissive=0.8, seg=6), offset=(0.0, 0.51, 0.15))
    elif gear == "antlers":
        head.place(make_cyl(0.23, 0.10, 0.34, seg=8, color=primary), offset=(0.0, 0.15, -0.04))
        for s in (-1.0, 1.0):
            head.place(make_cone(0.045, 0.34, seg=5, color=secondary),
                       offset=(s * 0.14, 0.42, 0.0), rot=(0.0, 0.0, -s * 0.55))
            head.place(make_cone(0.032, 0.22, seg=5, color=secondary),
                       offset=(s * 0.25, 0.57, 0.0), rot=(0.0, 0.0, -s * 0.9))
            head.place(make_cone(0.026, 0.16, seg=4, color=secondary),
                       offset=(s * 0.22, 0.60, -0.05), rot=(-0.5, 0.0, -s * 0.3))
    elif gear == "horns":
        for s in (-1.0, 1.0):
            head.place(make_cone(0.075, 0.30, seg=6, color=accent),
                       offset=(s * 0.16, 0.36, 0.0), rot=(0.0, 0.0, -s * 0.75))
            head.place(make_cone(0.05, 0.20, seg=6, color=accent),
                       offset=(s * 0.32, 0.52, 0.0), rot=(0.0, 0.0, s * 0.25))
    elif gear == "bald":
        head.place(make_sphere(0.06, seg=6, rings=4, color=secondary), offset=(0.0, 0.43, -0.02))
        head.place(make_cone(0.11, 0.20, seg=6, color=secondary),
                   offset=(0.0, 0.08, 0.10), rot=(math.pi, 0.0, 0.0))
        for s in (-1.0, 1.0):
            head.place(make_box((0.08, 0.025, 0.03), color=secondary),
                       offset=(s * 0.065, 0.36, 0.12), rot=(0.0, 0.0, s * 0.2))
    elif gear == "mask":
        head.place(make_cyl(0.245, 0.10, 0.34, seg=9, color=primary), offset=(0.0, 0.15, -0.03))
        for s in (-1.0, 1.0):
            head.place(make_cyl(0.052, 0.052, 0.10, seg=8, color=metal),
                       offset=(s * 0.06, 0.13, 0.15), rot=(math.pi * 0.5, 0.0, 0.0))
            head.place(make_cyl(0.06, 0.06, 0.035, seg=8, color=glow, emissive=1.0),
                       offset=(s * 0.06, 0.13, 0.25), rot=(math.pi * 0.5, 0.0, 0.0))
        head.place(make_box((0.20, 0.05, 0.04), color=shade(metal, 0.6)),
                   offset=(0.0, 0.22, 0.165))
    elif gear == "tricorn":
        head.place(make_cyl(0.40, 0.34, 0.05, seg=12, color=shade(primary, 0.72)),
                   offset=(0.0, 0.38, 0.0))
        for a in (-0.5, 0.0, 0.5):
            head.place(make_box((0.42, 0.07, 0.14), color=shade(primary, 0.72)),
                       offset=(math.sin(a) * 0.20, 0.42, math.cos(a) * 0.12),
                       rot=(0.0, a, 0.0))
        head.place(make_cone(0.06, 0.30, seg=5, color=accent),
                   offset=(0.14, 0.42, -0.02), rot=(-0.35, 0.0, -0.25))
        head.place(make_box((0.22, 0.06, 0.03), color=accent), offset=(0.0, 0.36, 0.16))
    elif gear == "goggles":
        head.place(make_sphere(0.185, seg=9, rings=5, color=shade(secondary, 0.8)),
                   offset=(0.0, 0.29, -0.01), scale=(1.0, 0.72, 1.0))
        for s in (-1.0, 1.0):
            head.place(make_cyl(0.062, 0.062, 0.05, seg=8, color=metal),
                       offset=(s * 0.07, 0.29, 0.14), rot=(math.pi * 0.5, 0.0, 0.0))
            head.place(make_sphere(0.045, seg=7, rings=4, color=glow, emissive=0.9),
                       offset=(s * 0.07, 0.31, 0.19))
        head.place(make_box((0.24, 0.04, 0.04), color=shade(metal, 0.65)), offset=(0.0, 0.33, 0.13))
    elif gear == "skull":
        head.place(make_cyl(0.25, 0.08, 0.40, seg=8, color=shade(primary, 0.55)),
                   offset=(0.0, 0.14, -0.04), rot=(-0.12, 0.0, 0.0))
        head.place(make_box((0.10, 0.045, 0.03), color=shade(secondary, 0.4)),
                   offset=(0.0, 0.085, 0.13))
    elif gear == "cracked":
        head.place(make_sphere(0.20, seg=10, rings=6, color=metal), offset=(0.0, 0.27, 0.0))
        head.place(make_box((0.04, 0.22, 0.03), color=glow, emissive=1.0),
                   offset=(0.06, 0.30, 0.17), rot=(0.0, 0.0, 0.35))
        head.place(make_box((0.03, 0.15, 0.03), color=glow, emissive=0.9),
                   offset=(-0.05, 0.24, 0.175), rot=(0.0, 0.0, -0.5))
        for s in (-1.0, 1.0):
            head.place(make_cone(0.05, 0.26, seg=5, color=accent),
                       offset=(s * 0.17, 0.34, 0.0), rot=(0.0, 0.0, -s * 0.9))
    elif gear == "void":
        head.place(make_cyl(0.27, 0.07, 0.50, seg=9, color=shade(primary, 0.6)),
                   offset=(0.0, 0.10, -0.05), rot=(-0.18, 0.0, 0.0))
        head.place(make_sphere(0.125, seg=8, rings=5, color=shade(secondary, 0.35)),
                   offset=(0.0, 0.26, 0.05), scale=(1.0, 1.0, 0.8))
        head.place(make_sphere(0.06, seg=7, rings=4, color=glow, emissive=1.2),
                   offset=(0.0, 0.27, 0.14))
        for s in (-1.0, 1.0):
            head.place(make_sphere(0.022, seg=5, rings=3, color=glow, emissive=1.2),
                       offset=(s * 0.06, 0.29, 0.145))
    elif gear == "tophat":
        head.place(make_cyl(0.30, 0.28, 0.035, seg=12, color=shade(primary, 0.35)),
                   offset=(0.0, 0.37, 0.0))
        head.place(make_cyl(0.17, 0.19, 0.26, seg=10, color=shade(primary, 0.35)),
                   offset=(0.0, 0.40, 0.0))
        head.place(make_cyl(0.195, 0.195, 0.05, seg=10, color=accent), offset=(0.0, 0.42, 0.0))
    else:  # bare
        head.place(make_sphere(0.18, seg=9, rings=5, color=shade(secondary, 0.8)),
                   offset=(0.0, 0.30, -0.02), scale=(1.0, 0.75, 1.0))


def build_humanoid(spec, seed_text=""):
    """Build a 6-part articulated humanoid. Returns [Part] in HUMANOID_ROLES.

    ``seed_text`` (the entity id) adds a per-entity belt charm so that no two
    characters share identical geometry even when they wear the same outfit.
    """
    p = {
        "primary": hex_rgb(spec.get("primary", "#6b7a99")),
        "secondary": hex_rgb(spec.get("secondary", "#363c4c")),
        "metal": hex_rgb(spec.get("metal", "#9ca3b4")),
        "accent": hex_rgb(spec.get("accent", "#d8ac50")),
        "glow": hex_rgb(spec.get("glow", "#ffd27a")),
        "skin": hex_rgb(spec.get("skin", "#d0a27c")),
        "cloak": hex_rgb(spec.get("cloak", spec.get("secondary", "#363c4c"))),
    }
    bulk = float(spec.get("bulk", 1.0))
    gear = spec.get("headgear", "helm")
    shoulders = spec.get("shoulders", "plate")
    robe = bool(spec.get("robe", False))
    cape = bool(spec.get("cape", False))
    backpack = spec.get("backpack")
    primary, secondary, metal = p["primary"], p["secondary"], p["metal"]
    accent, glow, skin = p["accent"], p["glow"], p["skin"]

    parts = {name: Part(name, name) for name in HUMANOID_ROLES}
    torso, head = parts["torso"], parts["head"]

    # ---- torso (pivot at the waist, y = 0) --------------------------------
    torso.place(make_cyl(0.215 * bulk, 0.255 * bulk, 0.20, seg=8, color=secondary, sz=0.72),
                offset=(0.0, -0.05, 0.0))
    torso.place(make_cyl(0.255 * bulk, 0.315 * bulk, 0.50, seg=8, color=primary, sz=0.68),
                offset=(0.0, 0.10, 0.0))
    torso.place(make_box((0.36 * bulk, 0.24, 0.07), color=secondary),
                offset=(0.0, 0.42, 0.16 * bulk))
    torso.place(make_box((0.11, 0.11, 0.035), color=glow, emissive=0.8),
                offset=(0.0, 0.45, 0.205 * bulk))
    torso.place(make_box((0.47 * bulk, 0.075, 0.29 * bulk), color=shade(secondary, 0.72)),
                offset=(0.0, 0.015, 0.0))
    torso.place(make_box((0.10, 0.095, 0.045), color=accent), offset=(0.0, 0.015, 0.155 * bulk))
    torso.place(make_cyl(0.075, 0.065, 0.10, seg=6, color=skin), offset=(0.0, 0.58, 0.0))

    if robe:
        torso.place(make_cyl(0.36 * bulk, 0.24 * bulk, 0.46, seg=8, color=primary, sz=0.78),
                    offset=(0.0, -0.46, 0.0))
        torso.place(make_cyl(0.365 * bulk, 0.35 * bulk, 0.06, seg=8, color=accent, sz=0.78),
                    offset=(0.0, -0.46, 0.0))
        torso.place(make_box((0.15, 0.42, 0.035), color=accent), offset=(0.0, -0.22, 0.175 * bulk))
    else:
        torso.place(make_box((0.23, 0.40, 0.035), color=accent), offset=(0.0, -0.20, 0.15 * bulk))
        torso.place(make_box((0.23, 0.05, 0.04), color=glow, emissive=0.25),
                    offset=(0.0, -0.39, 0.15 * bulk))

    for s in (-1.0, 1.0):
        if shoulders == "plate":
            torso.place(make_sphere(0.16 * bulk, seg=9, rings=5, color=metal),
                        offset=(s * 0.37 * bulk, 0.57, 0.0), scale=(1.05, 0.9, 1.0))
            torso.place(make_box((0.22 * bulk, 0.05, 0.24 * bulk), color=accent),
                        offset=(s * 0.42 * bulk, 0.57, 0.0))
        elif shoulders == "fur":
            torso.place(make_sphere(0.19 * bulk, seg=8, rings=5, color=shade(primary, 0.82)),
                        offset=(s * 0.35 * bulk, 0.59, 0.0))
            for k in range(3):
                torso.place(make_cone(0.05, 0.15, seg=5, color=shade(primary, 0.7)),
                            offset=(s * (0.34 + 0.07 * k) * bulk, 0.66, -0.06 + 0.06 * k),
                            rot=(0.0, 0.0, -s * (0.4 + 0.25 * k)))
        elif shoulders == "spikes":
            torso.place(make_sphere(0.155 * bulk, seg=8, rings=5, color=metal),
                        offset=(s * 0.37 * bulk, 0.57, 0.0))
            for k, tilt in enumerate((0.25, 0.65)):
                torso.place(make_cone(0.05, 0.24, seg=5, color=accent),
                            offset=(s * (0.40 + 0.05 * k) * bulk, 0.62, 0.0),
                            rot=(0.0, 0.0, -s * tilt))
        else:
            torso.place(make_sphere(0.13 * bulk, seg=8, rings=5, color=secondary),
                        offset=(s * 0.36 * bulk, 0.57, 0.0))

    if cape:
        torso.place(make_box((0.62 * bulk, 1.0, 0.05), color=p["cloak"]),
                    offset=(0.0, 0.10, -0.23 * bulk), rot=(0.18, 0.0, 0.0))
        torso.place(make_box((0.66 * bulk, 0.07, 0.08), color=accent),
                    offset=(0.0, 0.58, -0.17 * bulk))
    if backpack == "quiver":
        torso.place(make_cyl(0.065, 0.07, 0.42, seg=7, color=shade(secondary, 0.7)),
                    offset=(-0.16, 0.28, -0.22 * bulk), rot=(0.22, 0.0, -0.28))
        for k in range(3):
            torso.place(make_cone(0.022, 0.11, seg=4, color=accent),
                        offset=(-0.25 + 0.05 * k, 0.64, -0.26 * bulk), rot=(0.22, 0.0, -0.28))
    elif backpack == "pack":
        torso.place(make_box((0.32, 0.36, 0.16), color=shade(secondary, 0.85)),
                    offset=(0.0, 0.38, -0.25 * bulk))
        torso.place(make_cyl(0.07, 0.07, 0.34, seg=7, color=accent),
                    offset=(0.0, 0.60, -0.25 * bulk), rot=(0.0, 0.0, math.pi * 0.5))
        torso.place(make_box((0.22, 0.08, 0.06), color=glow, emissive=0.4),
                    offset=(0.0, 0.24, -0.33 * bulk))
    elif backpack == "flasks":
        for k, col in enumerate((glow, (0.5, 0.85, 0.95), (0.95, 0.55, 0.85))):
            torso.place(make_cyl(0.055, 0.045, 0.22, seg=7, color=col, emissive=0.55),
                        offset=(-0.13 + 0.13 * k, 0.26, -0.23 * bulk))
            torso.place(make_cyl(0.03, 0.03, 0.06, seg=6, color=metal),
                        offset=(-0.13 + 0.13 * k, 0.48, -0.23 * bulk))
    elif backpack == "tank":
        torso.place(make_cyl(0.115, 0.115, 0.38, seg=9, color=metal),
                    offset=(0.0, 0.28, -0.28 * bulk))
        torso.place(make_cyl(0.12, 0.10, 0.06, seg=9, color=accent),
                    offset=(0.0, 0.66, -0.28 * bulk))
        torso.place(make_box((0.07, 0.22, 0.03), color=glow, emissive=0.9),
                    offset=(0.0, 0.40, -0.40 * bulk))
        torso.place(make_cyl(0.025, 0.025, 0.30, seg=5, color=shade(metal, 0.7)),
                    offset=(0.12, 0.50, -0.26 * bulk))
    if spec.get("vines"):
        for s in (-1.0, 1.0):
            torso.place(make_cone(0.05, 0.45, seg=5, color=shade(secondary, 0.85)),
                        offset=(s * 0.30 * bulk, 0.30, -0.24 * bulk), rot=(0.4, 0.0, -s * 0.5))
    if spec.get("tentacles"):
        for k in range(3):
            torso.place(make_cone(0.06, 0.42, seg=6, color=shade(secondary, 0.55)),
                        offset=(-0.20 + 0.20 * k, 0.06, -0.28),
                        rot=(0.9, 0.0, (k - 1) * 0.35))

    # ---- head (pivot at the neck) -----------------------------------------
    head.place(make_cyl(0.075, 0.065, 0.12, seg=6, color=skin), offset=(0.0, 0.0, 0.0))
    head.place(make_sphere(0.175, seg=10, rings=6, color=skin), offset=(0.0, 0.25, 0.0),
               scale=(1.0, 1.08, 0.95))
    for s in (-1.0, 1.0):
        head.place(make_box((0.052, 0.045, 0.035), color=glow, emissive=1.0),
                   offset=(s * 0.062, 0.275, 0.155))
    if spec.get("ears"):
        for s in (-1.0, 1.0):
            head.place(make_cone(0.05, 0.20, seg=5, color=skin),
                       offset=(s * 0.15, 0.28, 0.0), rot=(0.0, 0.0, -s * 1.15))
    _add_headgear(head, gear, p, bulk)

    # ---- arms (pivot at the shoulder, hanging down) ------------------------
    for name in ("arm_l", "arm_r"):
        arm = parts[name]
        arm.place(make_sphere(0.105 * bulk, seg=8, rings=5, color=shade(primary, 0.9)),
                  offset=(0.0, 0.0, 0.0))
        arm.add(transform(make_cyl(0.085, 0.075, 0.28, seg=7, color=primary),
                          offset=(0.0, -0.02, 0.0), rot=(math.pi, 0.0, 0.0)))
        arm.add(transform(make_cyl(0.088, 0.08, 0.24, seg=7, color=metal),
                          offset=(0.0, -0.30, 0.0), rot=(math.pi, 0.0, 0.0)))
        arm.place(make_box((0.20, 0.055, 0.20), color=accent), offset=(0.0, -0.32, 0.0))
        arm.place(make_sphere(0.08, seg=8, rings=5, color=skin), offset=(0.0, -0.59, 0.0))

    # ---- legs (pivot at the hip, hanging down) -----------------------------
    for name in ("leg_l", "leg_r"):
        leg = parts[name]
        leg.add(transform(make_cyl(0.105, 0.095, 0.36, seg=7, color=secondary),
                          offset=(0.0, -0.02, 0.0), rot=(math.pi, 0.0, 0.0)))
        leg.place(make_sphere(0.088, seg=8, rings=5, color=metal), offset=(0.0, -0.39, 0.03))
        leg.add(transform(make_cyl(0.088, 0.08, 0.31, seg=7, color=shade(secondary, 0.9)),
                          offset=(0.0, -0.42, 0.0), rot=(math.pi, 0.0, 0.0)))
        leg.place(make_box((0.21, 0.085, 0.24), color=accent), offset=(0.0, -0.61, 0.005))
        leg.place(make_box((0.20, 0.15, 0.31), color=shade(metal, 0.62)),
                  offset=(0.0, -0.725, 0.045))
        leg.place(make_box((0.21, 0.06, 0.12), color=shade(metal, 0.85)),
                  offset=(0.0, -0.79, 0.14))
    if seed_text:
        h = _hash(seed_text)
        r0, r1 = _rnd(seed_text, 0), _rnd(seed_text, 1)
        side = -1.0 if h % 2 else 1.0
        charm_col = [accent, glow, metal, shade(primary, 1.2)][(h >> 3) % 4]
        cx = side * (0.28 + 0.10 * r0) * bulk
        torso.place(make_sphere(0.050 + 0.022 * r1, seg=6, rings=4, color=charm_col, emissive=0.35),
                    offset=(cx, -0.02, 0.16 * bulk))
        torso.place(make_cone(0.026 + 0.020 * r0, 0.12 + 0.12 * r1, seg=4, color=charm_col),
                    offset=(cx, -0.13 - 0.04 * r1, 0.16 * bulk), rot=(math.pi, 0.0, 0.0))
    return [parts[name] for name in HUMANOID_ROLES]


# ---------------------------------------------------------------------------
# Beast (quadruped) — six articulated parts
# ---------------------------------------------------------------------------


def build_beast(spec):
    p = {
        "primary": hex_rgb(spec.get("primary", "#4a3d5e")),
        "secondary": hex_rgb(spec.get("secondary", "#2a2438")),
        "glow": hex_rgb(spec.get("glow", "#ff66d8")),
        "accent": hex_rgb(spec.get("accent", "#c8c8d8")),
    }
    bulk = float(spec.get("bulk", 1.0))
    parts = {name: Part(name, name) for name in BEAST_ROLES}
    torso, head = parts["torso"], parts["head"]
    primary, secondary, glow = p["primary"], p["secondary"], p["glow"]

    torso.place(make_sphere(0.34, seg=10, rings=6, color=primary), offset=(0.0, 0.0, -0.05),
                scale=(0.82 * bulk, 0.82 * bulk, 1.72 * bulk))
    torso.place(make_sphere(0.27, seg=9, rings=5, color=shade(primary, 0.86)),
                offset=(0.0, 0.05, 0.34 * bulk), scale=(0.86, 0.9, 1.0))
    for k in range(5):
        z = 0.34 - 0.18 * k
        torso.place(make_cone(0.055, 0.20 + 0.03 * k, seg=5, color=secondary),
                    offset=(0.0, 0.24 * bulk, z * bulk), rot=(-0.25, 0.0, 0.0))
    torso.add(transform(make_cyl(0.085, 0.02, 0.62, seg=6, color=secondary),
                        offset=(0.0, 0.06, -0.50 * bulk), rot=(-2.15, 0.0, 0.0)))
    for s in (-1.0, 1.0):
        torso.place(make_box((0.05, 0.10, 0.44), color=glow, emissive=0.6),
                    offset=(s * 0.26 * bulk, 0.06, -0.04), rot=(0.0, 0.0, s * 0.2))

    head.place(make_sphere(0.22, seg=10, rings=6, color=primary), offset=(0.0, 0.06, 0.06),
               scale=(1.0 * bulk, 0.86, 1.14))
    head.place(make_box((0.20 * bulk, 0.14, 0.24), color=shade(primary, 0.88)),
               offset=(0.0, 0.0, 0.28))
    head.place(make_sphere(0.05, seg=6, rings=4, color=glow, emissive=1.2),
               offset=(0.0, 0.04, 0.41))
    for s in (-1.0, 1.0):
        head.place(make_sphere(0.042, seg=7, rings=4, color=glow, emissive=1.1),
                   offset=(s * 0.12, 0.13, 0.16))
        head.place(make_cone(0.055, 0.26, seg=5, color=secondary),
                   offset=(s * 0.13, 0.20, 0.04), rot=(-0.35, 0.0, -s * 0.55))
        head.place(make_cone(0.03, 0.10, seg=4, color=p["accent"]),
                   offset=(s * 0.11, -0.07, 0.30), rot=(math.pi, 0.0, 0.0))

    for name in ("leg_l", "leg_r", "leg_bl", "leg_br"):
        leg = parts[name]
        leg.add(transform(make_cyl(0.10 * bulk, 0.085 * bulk, 0.24, seg=7, color=primary),
                          offset=(0.0, 0.0, 0.0), rot=(math.pi, 0.0, 0.0)))
        leg.place(make_sphere(0.085 * bulk, seg=7, rings=4, color=shade(primary, 0.8)),
                  offset=(0.0, -0.24, 0.02))
        leg.add(transform(make_cyl(0.08 * bulk, 0.065 * bulk, 0.22, seg=7, color=secondary),
                          offset=(0.0, -0.26, 0.0), rot=(math.pi, 0.0, 0.0)))
        leg.place(make_box((0.17, 0.09, 0.26), color=shade(secondary, 0.8)),
                  offset=(0.0, -0.455, 0.05))
        for k in (-1.0, 0.0, 1.0):
            leg.place(make_cone(0.028, 0.10, seg=4, color=p["accent"]),
                      offset=(k * 0.055, -0.44, 0.17), rot=(1.35, 0.0, 0.0))
    return [parts[name] for name in BEAST_ROLES]


# ---------------------------------------------------------------------------
# Weapons, tools and rods (grip at the origin)
# ---------------------------------------------------------------------------


def build_weapon(wid, row):
    """90 weapon bases. Guns point +Z; staves/bows/crossbows stand along +Y."""
    kind = str(row.get("weaponKind", "Pistol"))
    h = _hash(wid)
    metal_choices = ["#8e95a6", "#b9c0cc", "#7d6b58", "#5f6b7a", "#c9b37a", "#9aa7a0"]
    wood_choices = ["#6b4a2e", "#7a5636", "#4f3826", "#8a5a34"]
    metal = hex_rgb(metal_choices[h % len(metal_choices)])
    wood = hex_rgb(wood_choices[(h >> 4) % len(wood_choices)])
    accent = hex_rgb(row.get("projColor", "#ffd27a"))
    dark = (0.14, 0.15, 0.18)
    scale = 0.9 + 0.25 * _rnd(wid, 1)
    part = Part("main", "main")

    if kind in ("Pistol", "SMG", "Shotgun", "Rifle", "Launcher", "Cannon"):
        length = {"Pistol": 0.34, "SMG": 0.46, "Shotgun": 0.72, "Rifle": 0.86,
                  "Launcher": 0.80, "Cannon": 1.05}[kind] * scale
        thick = {"Pistol": 0.10, "SMG": 0.11, "Shotgun": 0.12, "Rifle": 0.11,
                 "Launcher": 0.17, "Cannon": 0.24}[kind] * scale
        # receiver / body in front of the grip
        part.place(make_box((thick, thick * 1.1, length * 0.62), color=metal),
                   offset=(0.0, 0.0, length * 0.18))
        part.place(make_box((thick * 0.9, thick * 0.7, length * 0.25), color=dark),
                   offset=(0.0, thick * 0.72, length * 0.12))
        # grip, stock, barrel
        part.place(make_box((thick * 0.6, 0.18 * scale, thick * 0.72), color=dark),
                   offset=(0.0, -0.11 * scale, -0.03), rot=(-0.22, 0.0, 0.0))
        if kind in ("Rifle", "Shotgun", "Launcher", "Cannon"):
            part.place(make_box((thick * 0.72, thick * 0.75, length * 0.30), color=wood),
                       offset=(0.0, -0.02 * scale, -length * 0.28), rot=(0.08, 0.0, 0.0))
        barrel_r = thick * (0.26 if kind != "Cannon" else 0.42)
        part.place(make_cyl(barrel_r, barrel_r * 0.86, length * 0.55, seg=8, color=metal),
                   offset=(0.0, thick * 0.15, length * 0.42), rot=(math.pi * 0.5, 0.0, 0.0))
        if kind in ("SMG", "Rifle"):
            part.place(make_box((thick * 0.45, 0.20 * scale, thick * 0.55), color=metal),
                       offset=(0.0, -0.16 * scale, length * 0.14))
        if kind == "Shotgun":
            part.place(make_cyl(barrel_r * 0.8, barrel_r * 0.8, length * 0.42, seg=7, color=dark),
                       offset=(0.0, thick * 0.15 + barrel_r * 1.7, length * 0.42),
                       rot=(math.pi * 0.5, 0.0, 0.0))
        if kind in ("Launcher", "Cannon"):
            part.place(make_cyl(thick * 0.62, thick * 0.52, 0.16 * scale, seg=10, color=dark),
                       offset=(0.0, 0.0, length * 0.90), rot=(math.pi * 0.5, 0.0, 0.0))
            part.place(make_sphere(0.045 * scale, seg=7, rings=4, color=accent, emissive=0.9),
                       offset=(0.0, thick * 0.72, length * 0.10))
        elif kind in ("Pistol", "SMG"):
            part.place(make_box((thick * 0.34, 0.035, thick * 1.0), color=accent, emissive=0.5),
                       offset=(0.0, thick * 0.76, length * 0.08))
        else:
            part.place(make_box((thick * 0.36, 0.26 * scale, thick * 0.36), color=metal),
                       offset=(0.0, thick * 0.92, length * 0.16))
        part.place(make_sphere(0.028 * scale, seg=5, rings=3, color=accent, emissive=0.8),
                   offset=(0.0, thick * 0.2, length * 0.80))
    elif kind in ("Staff", "Wand"):
        is_staff = kind == "Staff"
        length = (1.15 if is_staff else 0.62) * scale
        r = 0.032 * scale if is_staff else 0.026 * scale
        part.place(make_cyl(r, r * 0.86, length, seg=7, color=wood),
                   offset=(0.0, -length * 0.45, 0.0))
        if is_staff:
            for y in (-0.30, -0.14, length * 0.30):
                part.place(make_cyl(r * 1.5, r * 1.5, 0.035, seg=7, color=metal), offset=(0.0, y, 0.0))
            part.place(make_cyl(0.075 * scale, 0.03 * scale, 0.12 * scale, seg=6, color=metal),
                       offset=(0.0, length * 0.55, 0.0))
            part.place(make_gem(0.085 * scale, 0.24 * scale, accent, emissive=0.9, seg=7),
                       offset=(0.0, length * 0.55 + 0.20 * scale, 0.0))
            for s in (-1.0, 1.0):
                part.place(make_cone(0.03, 0.18 * scale, seg=4, color=metal),
                           offset=(s * 0.06 * scale, length * 0.55 + 0.02, 0.0),
                           rot=(0.0, 0.0, -s * 0.5))
        else:
            part.place(make_cyl(0.045 * scale, 0.045 * scale, 0.05, seg=7, color=metal),
                       offset=(0.0, length * 0.52, 0.0))
            part.place(make_gem(0.055 * scale, 0.16 * scale, accent, emissive=1.0, seg=6),
                       offset=(0.0, length * 0.55 + 0.07, 0.0))
    elif kind == "Bow":
        # recurve bow: grip, two tilted limbs, string and tips standing upright
        part.place(make_cyl(0.035 * scale, 0.035 * scale, 0.26 * scale, seg=7, color=dark),
                   offset=(0.0, -0.13 * scale, 0.05 * scale))
        for s in (1.0, -1.0):
            part.place(make_cyl(0.026 * scale, 0.018 * scale, 0.42 * scale, seg=6, color=wood),
                       offset=(0.0, s * 0.12 * scale, 0.05 * scale),
                       rot=(0.0, 0.0, math.pi + s * 0.16))
            part.place(make_cone(0.024 * scale, 0.16 * scale, seg=5, color=accent),
                       offset=(0.0, s * 0.54 * scale, -0.06 * scale),
                       rot=(0.35, 0.0, s * 0.10 if s > 0 else math.pi + 0.10))
        part.place(make_cyl(0.007 * scale, 0.007 * scale, 1.08 * scale, seg=4, color=(0.92, 0.9, 0.84)),
                   offset=(0.0, -0.54 * scale, -0.11 * scale))
    elif kind == "Crossbow":
        part.place(make_box((0.07 * scale, 0.09 * scale, 0.66 * scale), color=wood),
                   offset=(0.0, 0.02, 0.10 * scale), rot=(0.06, 0.0, 0.0))
        part.place(make_box((0.055 * scale, 0.13 * scale, 0.08 * scale), color=dark),
                   offset=(0.0, -0.06 * scale, -0.16 * scale), rot=(-0.3, 0.0, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_box((0.34 * scale, 0.045 * scale, 0.07 * scale), color=metal),
                       offset=(s * 0.20 * scale, 0.07, 0.36 * scale), rot=(0.0, s * -0.16, 0.0))
            part.place(make_box((0.16 * scale, 0.035 * scale, 0.05 * scale), color=accent),
                       offset=(s * 0.40 * scale, 0.05, 0.30 * scale), rot=(0.0, s * -0.42, 0.0))
        part.place(make_cyl(0.008 * scale, 0.008 * scale, 0.74 * scale, seg=4, color=(0.92, 0.9, 0.84)),
                   offset=(0.0, 0.085, 0.32 * scale), rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_box((0.045 * scale, 0.045 * scale, 0.36 * scale), color=metal),
                   offset=(0.0, 0.11, 0.34 * scale))
    else:  # generic melee fallback
        part.place(make_cyl(0.035 * scale, 0.03 * scale, 0.24 * scale, seg=6, color=wood),
                   offset=(0.0, -0.14 * scale, 0.0))
        part.place(make_box((0.30 * scale, 0.07 * scale, 0.09 * scale), color=metal),
                   offset=(0.0, 0.11 * scale, 0.0))
        part.place(make_box((0.11 * scale, 0.86 * scale, 0.045 * scale), color=metal, emissive=0.2),
                   offset=(0.0, 0.56 * scale, 0.0))
        part.place(make_cone(0.065 * scale, 0.16 * scale, seg=4, color=metal),
                   offset=(0.0, 0.98 * scale, 0.0))
    # Entity-seeded wrap and rail detail so no two weapons share geometry.
    r0, r1, r2 = _rnd(wid, 2), _rnd(wid, 3), _rnd(wid, 4)
    wrap_col = shade(metal, 0.55 + 0.25 * r0)
    if kind in ("Pistol", "SMG", "Shotgun", "Rifle", "Launcher", "Cannon"):
        part.place(make_cyl(0.036 + 0.016 * r1, 0.036 + 0.016 * r1, 0.05 + 0.03 * r2, seg=7,
                            color=wrap_col),
                   offset=(0.0, -0.11 * scale, -0.03), rot=(-0.22, 0.0, 0.0))
        part.place(make_box((0.05 + 0.05 * r2, 0.05 + 0.04 * r0, 0.14 + 0.14 * r1),
                            color=shade(metal, 0.72)),
                   offset=(0.0, thick * (0.86 + 0.12 * r0), length * (0.10 + 0.22 * r2)))
    else:
        part.place(make_cyl(0.045 + 0.020 * r0, 0.045 + 0.020 * r0, 0.05 + 0.03 * r1, seg=8,
                            color=wrap_col),
                   offset=(0.0, -0.16 * scale - 0.10 * r2, 0.0))
        part.place(make_sphere(0.030 + 0.020 * r1, seg=5, rings=3, color=accent, emissive=0.5),
                   offset=(0.05 * scale * (0.5 - r2), 0.02 + 0.26 * r0 * scale, 0.0))
    return [part]


def build_shovel():
    """The opening-slice shovel: D-grip, long ash shaft, ferrule and spade."""
    wood = hex_rgb("#8a6238")
    steel = hex_rgb("#b9c0cc")
    dark = hex_rgb("#4a4038")
    accent = hex_rgb("#d8ac50")
    part = Part("main", "main")
    # shaft rises from the grip at y = -0.30 to the blade at y = +1.02
    part.place(make_cyl(0.036, 0.030, 1.30, seg=7, color=wood), offset=(0.0, -0.30, 0.0))
    # D-grip
    part.place(make_cyl(0.030, 0.030, 0.34, seg=6, color=dark),
               offset=(-0.17, -0.62, 0.0), rot=(0.0, 0.0, math.pi * 0.5))
    for s in (-1.0, 1.0):
        part.place(make_cyl(0.032, 0.030, 0.26, seg=6, color=dark),
                   offset=(s * 0.17, -0.36, 0.0))
    part.place(make_box((0.34, 0.07, 0.08), color=dark), offset=(0.0, -0.30, 0.0))
    # ferrule and step
    part.place(make_cyl(0.052, 0.048, 0.14, seg=8, color=steel), offset=(0.0, 0.86, 0.0))
    part.place(make_box((0.24, 0.05, 0.07), color=steel), offset=(0.0, 0.72, 0.0))
    # spade blade: slightly curved plate with a pointed tip and shoulder ridges
    part.place(make_box((0.38, 0.44, 0.045), color=steel), offset=(0.0, 1.20, 0.0))
    part.place(make_cone(0.19, 0.28, seg=4, color=shade(steel, 1.08), emissive=0.10),
               offset=(0.0, 0.98, 0.0), rot=(math.pi, 0.0, math.pi * 0.25), scale=(1.0, 1.0, 0.18))
    part.place(make_box((0.08, 0.36, 0.06), color=shade(steel, 0.82)), offset=(0.0, 1.22, 0.03))
    part.place(make_cyl(0.02, 0.02, 0.06, seg=5, color=accent), offset=(0.10, 1.44, 0.045),
               rot=(math.pi * 0.5, 0.0, 0.0))
    part.place(make_cyl(0.02, 0.02, 0.06, seg=5, color=accent), offset=(-0.10, 1.44, 0.045),
               rot=(math.pi * 0.5, 0.0, 0.0))
    part.place(make_cyl(0.045, 0.045, 0.06, seg=7, color=accent), offset=(0.0, -0.02, 0.0))
    return [part]


def build_tool(tid, family, tier):
    """20 gathering tools: family 0 axe, 1 pickaxe, 2 sickle, 3 chisel; tier 1..5."""
    tier = max(1, min(5, int(tier)))
    metals = [hex_rgb(c) for c in ("#b07a4a", "#9aa3b0", "#c8ccd4", "#a7d8c8", "#e8d27a")]
    metal = metals[tier - 1]
    glow = hex_rgb("#fff2b0") if tier >= 4 else metal
    wood = hex_rgb("#7a5636")
    dark = (0.2, 0.17, 0.14)
    s = 0.92 + 0.05 * tier
    part = Part("main", "main")
    # shaft from the grip up
    part.place(make_cyl(0.036 * s, 0.032 * s, 0.86 * s, seg=7, color=wood),
               offset=(0.0, -0.24 * s, 0.0))
    part.place(make_cyl(0.046 * s, 0.046 * s, 0.09, seg=7, color=dark), offset=(0.0, -0.06, 0.0))
    if family == 0:  # axe
        part.place(make_box((0.40 * s, 0.34 * s, 0.08 * s), color=metal),
                   offset=(0.20 * s, 0.50 * s, 0.0), rot=(0.0, 0.0, -0.18))
        part.place(make_cone(0.17 * s, 0.24 * s, seg=5, color=metal, emissive=0.15 * (tier >= 4)),
                   offset=(0.40 * s, 0.64 * s, 0.0), rot=(0.0, 0.0, -1.4), scale=(0.5, 1.0, 1.0))
        part.place(make_box((0.14 * s, 0.18 * s, 0.11 * s), color=dark),
                   offset=(0.02 * s, 0.52 * s, 0.0))
    elif family == 1:  # pickaxe
        part.place(make_box((0.20 * s, 0.13 * s, 0.12 * s), color=dark),
                   offset=(0.0, 0.58 * s, 0.0))
        for sd in (-1.0, 1.0):
            part.place(make_box((0.36 * s, 0.085 * s, 0.085 * s), color=metal),
                       offset=(sd * 0.24 * s, 0.56 * s, 0.0), rot=(0.0, 0.0, sd * 0.42))
            part.place(make_cone(0.06 * s, 0.22 * s, seg=5, color=metal, emissive=0.15 * (tier >= 4)),
                       offset=(sd * 0.44 * s, 0.47 * s, 0.0), rot=(0.0, 0.0, sd * 1.95))
    elif family == 2:  # sickle
        part.place(make_box((0.14 * s, 0.13 * s, 0.11 * s), color=dark),
                   offset=(0.0, 0.62 * s, 0.0))
        for k in range(4):
            ang = 0.2 + k * 0.36
            part.place(make_box((0.035 * s, 0.34 * s, 0.075 * s), color=metal,
                                emissive=0.15 * (tier >= 4)),
                       offset=(0.10 * s + math.sin(ang) * 0.30 * s, 0.66 * s + math.cos(ang) * 0.16 * s, 0.0),
                       rot=(0.0, 0.0, -0.9 - k * 0.42))
    else:  # chisel
        part.place(make_box((0.16 * s, 0.14 * s, 0.13 * s), color=dark),
                   offset=(0.0, 0.60 * s, 0.0))
        part.place(make_cone(0.085 * s, 0.34 * s, seg=4, color=metal, emissive=0.2 * (tier >= 4)),
                   offset=(0.0, 0.66 * s, 0.0))
        part.place(make_cyl(0.075 * s, 0.075 * s, 0.07, seg=8, color=metal), offset=(0.0, 0.93 * s, 0.0))
    if tier >= 4:
        part.place(make_sphere(0.045 * s, seg=6, rings=4, color=glow, emissive=0.9),
                   offset=(0.0, -0.20, 0.05))
    return [part]


def build_rod(rid, row):
    """12 fishing rods: a long pole, reel and glowing tip."""
    h = _hash(rid)
    tier = int(row.get("tier", (h % 5) + 1))
    wood_choices = [hex_rgb(c) for c in ("#6b4a2e", "#8a6a3a", "#3f6b58", "#3a4a6b",
                                         "#7a4a8a", "#b9a35a", "#4a7a8a", "#c0c4d0")]
    wood = wood_choices[(tier + h) % len(wood_choices)]
    metal = hex_rgb("#c8ccd8")
    accent = hex_rgb(["#7ee8ff", "#ffd27a", "#b58cff", "#8dffb0"][h % 4])
    r0, r1, r2 = _rnd(rid, 0), _rnd(rid, 1), _rnd(rid, 2)
    length = 1.10 + 0.10 * r0 + 0.04 * tier
    part = Part("main", "main")
    part.place(make_cyl(0.028, 0.012, length, seg=7, color=wood), offset=(0.0, -0.30, 0.0))
    part.place(make_cyl(0.038, 0.038, 0.16, seg=7, color=(0.2, 0.17, 0.14)), offset=(0.0, -0.18, 0.0))
    part.place(make_cyl(0.075, 0.075, 0.055, seg=9, color=metal),
               offset=(0.10, 0.02, 0.0), rot=(0.0, 0.0, math.pi * 0.5))
    part.place(make_sphere(0.045, seg=6, rings=4, color=accent, emissive=0.9),
               offset=(0.0, length - 0.30, 0.0))
    for k in range(2):
        part.place(make_cyl(0.02, 0.02, 0.035, seg=5, color=metal),
                   offset=(0.0, 0.10 + 0.42 * k, 0.0))
    part.place(make_cyl(0.006, 0.006, length * 0.9, seg=4, color=(0.9, 0.9, 0.86)),
               offset=(0.06, -0.28, 0.05))
    part.place(make_sphere(0.032, seg=5, rings=3, color=metal),
               offset=(0.06, -0.28 + length * 0.9, 0.05))
    for k in range(2 + int(r1 * 3)):
        part.place(make_cyl(0.032, 0.032, 0.030, seg=6, color=metal),
                   offset=(0.0, 0.16 + 0.34 * k + 0.10 * r2, 0.0))
    part.place(make_sphere(0.026 + 0.014 * r2, seg=6, rings=4, color=accent, emissive=0.4),
               offset=(0.0, -0.30 + 0.55 * r1, 0.055))
    return [part]

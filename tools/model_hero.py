"""Detailed hero, NPC and opening-mob character builders for Dionite.

The humanoid is a 6-part articulated rig (torso, head, arm_l, arm_r, leg_l,
leg_r) with layered clothing, shaped limbs, a face with eyes/nose/brow/mouth,
gear (pack, belt, sword or tool, pouches) and materials assigned per surface
so the renderer lights it with photo albedo + normal + roughness.

Every part keeps the runtime pivots documented in docs/MODEL-PIPELINE.md:
  torso at the waist (y = 0), head at the neck, arms at the shoulders hanging
  to about -0.62, legs at the hips hanging to -0.80.
"""
import math

from model_kit import (MAT_FABRIC, MAT_LEATHER, MAT_LEAVES, MAT_METAL, MAT_NONE, MAT_WOOD,
                       Part, hex_rgb, make_box, make_cone, make_cyl, make_gem,
                       make_sphere, shade)

HUMANOID_ROLES = ("torso", "head", "arm_l", "arm_r", "leg_l", "leg_r")


def _hash(text):
    import hashlib
    return int(hashlib.sha256(str(text).encode()).hexdigest()[:8], 16)


def _rnd(text, i=0):
    import hashlib
    h = int(hashlib.sha256(f"{text}:{i}".encode()).hexdigest()[:8], 16)
    return (h % 10000) / 10000.0


def _headgear(head, gear, p, bulk):
    """Layered headgear: helmet, hood, hat, crown, antlers, horns, mask, ..."""
    primary, secondary, metal = p["primary"], p["secondary"], p["metal"]
    accent, glow, skin = p["accent"], p["glow"], p["skin"]
    dark = shade(secondary, 0.45)
    if gear == "helm":
        head.place(make_sphere(0.198, seg=16, rings=10, color=metal, mat=MAT_METAL),
                   offset=(0.0, 0.275, 0.0), scale=(1.0, 1.0, 1.04))
        head.place(make_cyl(0.205, 0.190, 0.055, seg=16, color=shade(metal, 0.74), mat=MAT_METAL),
                   offset=(0.0, 0.215, 0.0), scale=(1.0, 1.0, 1.02))
        head.place(make_box((0.235, 0.145, 0.06), color=shade(metal, 0.78), mat=MAT_METAL),
                   offset=(0.0, 0.235, 0.155), rot=(-0.10, 0.0, 0.0))
        head.place(make_box((0.185, 0.032, 0.04), color=glow, emissive=1.0, mat=MAT_NONE),
                   offset=(0.0, 0.252, 0.185))
        for s in (-1.0, 1.0):
            head.place(make_box((0.045, 0.185, 0.17), color=metal, mat=MAT_METAL),
                       offset=(s * 0.155, 0.175, 0.045), rot=(0.0, 0.0, s * 0.12))
            head.place(make_sphere(0.022, seg=7, rings=4, color=accent, mat=MAT_METAL),
                       offset=(s * 0.185, 0.255, 0.12))
        head.place(make_box((0.060, 0.185, 0.36), color=accent, mat=MAT_METAL),
                   offset=(0.0, 0.405, -0.01))
        head.place(make_sphere(0.050, seg=9, rings=6, color=glow, emissive=0.7, mat=MAT_NONE),
                   offset=(0.0, 0.305, 0.205))
    elif gear == "hood":
        head.place(make_cyl(0.25, 0.07, 0.46, seg=14, color=primary, sz=0.95, mat=MAT_FABRIC),
                   offset=(0.0, 0.11, -0.035), rot=(-0.16, 0.0, 0.0))
        head.place(make_sphere(0.19, seg=14, rings=8, color=shade(primary, 0.44), mat=MAT_FABRIC),
                   offset=(0.0, 0.255, -0.035), scale=(1.0, 1.0, 0.80))
        make_torus_ring(head, 0.21, 0.045, 0.115, primary, MAT_FABRIC)
        head.place(make_box((0.25, 0.05, 0.035), color=accent, mat=MAT_FABRIC),
                   offset=(0.0, 0.108, 0.15))
        head.place(make_cone(0.09, 0.26, seg=7, color=shade(primary, 0.8), mat=MAT_FABRIC),
                   offset=(0.0, 0.44, -0.22), rot=(-1.15, 0.0, 0.0))
    elif gear == "hat":
        head.place(make_cyl(0.37, 0.30, 0.045, seg=16, color=shade(primary, 0.8), mat=MAT_FABRIC),
                   offset=(0.0, 0.37, 0.0))
        head.place(make_cyl(0.175, 0.02, 0.48, seg=14, color=primary, mat=MAT_FABRIC),
                   offset=(0.02, 0.405, -0.02), rot=(0.0, 0.0, -0.16))
        head.place(make_cyl(0.19, 0.18, 0.065, seg=14, color=accent, mat=MAT_FABRIC),
                   offset=(0.0, 0.405, 0.0))
        head.place(make_sphere(0.042, seg=8, rings=5, color=glow, emissive=0.9, mat=MAT_NONE),
                   offset=(-0.09, 0.585, 0.09))
    elif gear == "crown":
        head.place(make_cyl(0.185, 0.175, 0.115, seg=16, color=metal, mat=MAT_METAL),
                   offset=(0.0, 0.375, 0.0))
        for i in range(7):
            a = i / 7.0 * math.tau
            head.place(make_cone(0.045, 0.15, seg=5, color=accent, mat=MAT_METAL),
                       offset=(math.cos(a) * 0.165, 0.48, math.sin(a) * 0.165))
            head.place(make_sphere(0.024, seg=6, rings=4, color=glow, emissive=0.6, mat=MAT_NONE),
                       offset=(math.cos(a) * 0.165, 0.635, math.sin(a) * 0.165))
        head.place(make_gem(0.06, 0.12, glow, emissive=0.8, seg=6), offset=(0.0, 0.50, 0.16))
    elif gear == "antlers":
        head.place(make_cyl(0.235, 0.10, 0.34, seg=14, color=primary, mat=MAT_LEATHER),
                   offset=(0.0, 0.15, -0.04))
        for s in (-1.0, 1.0):
            head.place(make_cone(0.05, 0.36, seg=6, color=secondary, mat=MAT_WOOD),
                       offset=(s * 0.14, 0.42, 0.0), rot=(0.0, 0.0, -s * 0.55))
            head.place(make_cone(0.034, 0.24, seg=6, color=secondary, mat=MAT_WOOD),
                       offset=(s * 0.25, 0.57, 0.0), rot=(0.0, 0.0, -s * 0.9))
            head.place(make_cone(0.028, 0.18, seg=5, color=secondary, mat=MAT_WOOD),
                       offset=(s * 0.22, 0.60, -0.05), rot=(-0.5, 0.0, -s * 0.3))
            head.place(make_cone(0.026, 0.14, seg=5, color=secondary, mat=MAT_WOOD),
                       offset=(s * 0.35, 0.74, 0.0), rot=(0.0, 0.0, -s * 1.20))
        head.place(make_box((0.11, 0.06, 0.05), color=accent, mat=MAT_METAL),
                   offset=(0.0, 0.39, 0.14))
    elif gear == "horns":
        for s in (-1.0, 1.0):
            head.place(make_sphere(0.075, seg=9, rings=6, color=shade(secondary, 0.7), mat=MAT_LEATHER),
                       offset=(s * 0.155, 0.36, 0.0))
            head.place(make_cone(0.080, 0.30, seg=8, color=accent, mat=MAT_LEATHER),
                       offset=(s * 0.17, 0.38, 0.0), rot=(0.0, 0.0, -s * 0.75))
            head.place(make_cone(0.055, 0.22, seg=7, color=shade(accent, 1.08), mat=MAT_LEATHER),
                       offset=(s * 0.33, 0.54, 0.0), rot=(0.0, 0.0, s * 0.25))
    elif gear == "bald":
        head.place(make_sphere(0.068, seg=9, rings=6, color=secondary, mat=MAT_LEATHER),
                   offset=(0.0, 0.435, -0.02))
        for k in range(3):
            head.place(make_cone(0.045, 0.13, seg=5, color=shade(secondary, 0.8), mat=MAT_LEATHER),
                       offset=(0.0, 0.44, 0.03 - 0.045 * k), rot=(-0.35, 0.0, 0.0))
    elif gear == "mask":
        head.place(make_cyl(0.25, 0.10, 0.35, seg=14, color=primary, mat=MAT_FABRIC),
                   offset=(0.0, 0.14, -0.035))
        for s in (-1.0, 1.0):
            head.place(make_cyl(0.056, 0.056, 0.10, seg=10, color=metal, mat=MAT_METAL),
                       offset=(s * 0.064, 0.13, 0.155), rot=(math.pi * 0.5, 0.0, 0.0))
            head.place(make_cyl(0.064, 0.064, 0.04, seg=10, color=glow, emissive=1.0, mat=MAT_NONE),
                       offset=(s * 0.064, 0.13, 0.255), rot=(math.pi * 0.5, 0.0, 0.0))
            head.place(make_cyl(0.05, 0.05, 0.06, seg=9, color=accent, mat=MAT_METAL),
                       offset=(s * 0.064, 0.13, 0.075), rot=(math.pi * 0.5, 0.0, 0.0))
        head.place(make_box((0.21, 0.055, 0.05), color=shade(metal, 0.6), mat=MAT_METAL),
                   offset=(0.0, 0.225, 0.16))
        head.place(make_cyl(0.10, 0.085, 0.15, seg=10, color=shade(primary, 0.8), mat=MAT_FABRIC),
                   offset=(0.0, 0.10, 0.10), rot=(0.45, 0.0, 0.0), scale=(1.0, 1.0, 0.9))
    elif gear == "tricorn":
        head.place(make_cyl(0.41, 0.34, 0.05, seg=16, color=shade(primary, 0.72), mat=MAT_FABRIC),
                   offset=(0.0, 0.385, 0.0))
        for a in (-0.55, 0.0, 0.55):
            head.place(make_box((0.43, 0.07, 0.15), color=shade(primary, 0.72), mat=MAT_FABRIC),
                       offset=(math.sin(a) * 0.20, 0.425, math.cos(a) * 0.12),
                       rot=(0.0, a, 0.0))
        head.place(make_box((0.24, 0.05, 0.035), color=accent, mat=MAT_FABRIC),
                   offset=(0.0, 0.365, 0.165))
        head.place(make_cone(0.06, 0.30, seg=6, color=accent, mat=MAT_FABRIC),
                   offset=(0.14, 0.42, -0.02), rot=(-0.35, 0.0, -0.25))
    elif gear == "goggles":
        head.place(make_sphere(0.19, seg=14, rings=8, color=shade(secondary, 0.8), mat=MAT_LEATHER),
                   offset=(0.0, 0.295, -0.012), scale=(1.0, 0.74, 1.0))
        for s in (-1.0, 1.0):
            head.place(make_cyl(0.068, 0.068, 0.055, seg=12, color=metal, mat=MAT_METAL),
                       offset=(s * 0.072, 0.29, 0.14), rot=(math.pi * 0.5, 0.0, 0.0))
            head.place(make_sphere(0.050, seg=10, rings=6, color=glow, emissive=0.9, mat=MAT_NONE),
                       offset=(s * 0.072, 0.305, 0.19), scale=(1.0, 0.9, 0.55))
        head.place(make_box((0.26, 0.04, 0.045), color=shade(metal, 0.65), mat=MAT_METAL),
                   offset=(0.0, 0.33, 0.13))
        head.place(make_cyl(0.20, 0.20, 0.035, seg=14, color=dark, mat=MAT_LEATHER),
                   offset=(0.0, 0.315, 0.01), rot=(math.pi * 0.5, 0.0, 0.0))
    elif gear == "skull":
        head.place(make_cyl(0.255, 0.09, 0.40, seg=14, color=shade(primary, 0.55), mat=MAT_FABRIC),
                   offset=(0.0, 0.14, -0.045), rot=(-0.12, 0.0, 0.0))
        head.place(make_sphere(0.11, seg=12, rings=7, color=(0.86, 0.83, 0.74), mat=MAT_NONE),
                   offset=(0.0, 0.36, 0.10), scale=(1.0, 0.9, 0.8))
        for s in (-1.0, 1.0):
            head.place(make_sphere(0.032, seg=8, rings=5, color=(0.08, 0.07, 0.07), mat=MAT_NONE),
                       offset=(s * 0.05, 0.365, 0.165))
        head.place(make_box((0.085, 0.04, 0.035), color=shade(secondary, 0.4), mat=MAT_LEATHER),
                   offset=(0.0, 0.085, 0.135))
    elif gear == "cracked":
        head.place(make_sphere(0.205, seg=16, rings=10, color=metal, mat=MAT_METAL),
                   offset=(0.0, 0.275, 0.0))
        head.place(make_box((0.045, 0.24, 0.035), color=glow, emissive=1.0, mat=MAT_NONE),
                   offset=(0.06, 0.31, 0.175), rot=(0.0, 0.0, 0.35))
        head.place(make_box((0.035, 0.16, 0.035), color=glow, emissive=0.9, mat=MAT_NONE),
                   offset=(-0.05, 0.24, 0.18), rot=(0.0, 0.0, -0.5))
        for s in (-1.0, 1.0):
            head.place(make_cone(0.055, 0.28, seg=7, color=accent, mat=MAT_METAL),
                       offset=(s * 0.17, 0.34, 0.0), rot=(0.0, 0.0, -s * 0.9))
    elif gear == "void":
        head.place(make_cyl(0.275, 0.07, 0.52, seg=14, color=shade(primary, 0.6), mat=MAT_FABRIC),
                   offset=(0.0, 0.09, -0.05), rot=(-0.18, 0.0, 0.0))
        head.place(make_sphere(0.13, seg=12, rings=7, color=shade(secondary, 0.35), mat=MAT_NONE),
                   offset=(0.0, 0.26, 0.05), scale=(1.0, 1.0, 0.8))
        head.place(make_sphere(0.065, seg=9, rings=6, color=glow, emissive=1.2, mat=MAT_NONE),
                   offset=(0.0, 0.27, 0.145))
        for s in (-1.0, 1.0):
            head.place(make_sphere(0.024, seg=6, rings=4, color=glow, emissive=1.2, mat=MAT_NONE),
                       offset=(s * 0.062, 0.295, 0.15))
            head.place(make_cone(0.04, 0.26, seg=6, color=secondary, mat=MAT_LEATHER),
                       offset=(s * 0.17, 0.30, -0.02), rot=(0.0, 0.0, -s * 1.0))
    elif gear == "tophat":
        head.place(make_cyl(0.31, 0.28, 0.035, seg=16, color=shade(primary, 0.35), mat=MAT_FABRIC),
                   offset=(0.0, 0.375, 0.0))
        head.place(make_cyl(0.17, 0.19, 0.27, seg=14, color=shade(primary, 0.35), mat=MAT_FABRIC),
                   offset=(0.0, 0.40, 0.0))
        head.place(make_cyl(0.196, 0.196, 0.052, seg=14, color=accent, mat=MAT_FABRIC),
                   offset=(0.0, 0.42, 0.0))
    # bare / ears: hair cap only (added by the caller)
    return head


def make_torus_ring(part, major_r, tube_r, y, color, mat, seg=16, tube_seg=8):
    """Horizontal cloth roll around the neck/hood (a ring of small spheres)."""
    for k in range(seg):
        a = k / float(seg) * math.tau
        part.place(make_sphere(tube_r, seg=tube_seg, rings=5, color=color, mat=mat),
                   offset=(math.cos(a) * major_r, y, math.sin(a) * major_r * 0.82),
                   scale=(1.0, 0.85, 1.0))


def build_humanoid(spec, seed_text=""):
    """Detailed 6-part articulated humanoid. Returns [Part] in HUMANOID_ROLES."""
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
    belt_item = spec.get("belt")
    primary, secondary, metal = p["primary"], p["secondary"], p["metal"]
    accent, glow, skin, cloak = p["accent"], p["glow"], p["skin"], p["cloak"]
    dark_leather = shade(secondary, 0.55)
    metal_dark = shade(metal, 0.68)
    hair = shade(spec.get("hair", secondary), 0.55)
    b = bulk

    parts = {name: Part(name, name) for name in HUMANOID_ROLES}
    torso, head = parts["torso"], parts["head"]

    # =====================================================================
    # TORSO (pivot at the waist, y = 0; world y = 0.74 * s)
    # =====================================================================
    torso.place(make_cyl(0.235 * b, 0.255 * b, 0.20, seg=14, color=secondary, sz=0.72, mat=MAT_FABRIC),
                offset=(0.0, -0.10, 0.0))
    torso.place(make_sphere(0.22 * b, seg=12, rings=7, color=secondary, mat=MAT_FABRIC),
                offset=(0.0, -0.06, 0.0), scale=(1.08, 0.78, 0.74))
    # Waist sash, belt with buckle and hip pouches
    torso.place(make_cyl(0.262 * b, 0.262 * b, 0.075, seg=14, color=dark_leather, sz=0.76, mat=MAT_LEATHER),
                offset=(0.0, -0.005, 0.0))
    torso.place(make_cyl(0.268 * b, 0.268 * b, 0.022, seg=14, color=accent, sz=0.77, mat=MAT_METAL),
                offset=(0.0, 0.030, 0.0))
    torso.place(make_box((0.12, 0.10, 0.055), color=accent, mat=MAT_METAL),
                offset=(0.0, 0.012, 0.205 * b))
    torso.place(make_gem(0.045, 0.085, glow, emissive=0.45, seg=6),
                offset=(0.0, 0.012, 0.238 * b))
    for s in (-1.0, 1.0):
        torso.place(make_box((0.115, 0.14, 0.085), color=shade(secondary, 0.72), mat=MAT_LEATHER),
                    offset=(s * 0.255 * b, -0.035, 0.065), rot=(0.0, s * 0.35, 0.0))
        torso.place(make_box((0.12, 0.045, 0.095), color=dark_leather, mat=MAT_LEATHER),
                    offset=(s * 0.258 * b, 0.03, 0.068), rot=(0.0, s * 0.35, 0.0))
        torso.place(make_sphere(0.022, seg=7, rings=4, color=accent, mat=MAT_METAL),
                    offset=(s * 0.285 * b, 0.026, 0.11))

    # Abdomen and ribcage
    torso.place(make_cyl(0.238 * b, 0.262 * b, 0.17, seg=14, color=secondary, sz=0.70, mat=MAT_FABRIC),
                offset=(0.0, 0.045, 0.0))
    torso.place(make_cyl(0.262 * b, 0.325 * b, 0.32, seg=16, color=primary, sz=0.69, mat=MAT_FABRIC),
                offset=(0.0, 0.16, 0.0))
    # Cuirass shell over the chest with shaped rim and emblem
    torso.place(make_cyl(0.272 * b, 0.332 * b, 0.255, seg=16, color=metal, sz=0.71, mat=MAT_METAL),
                offset=(0.0, 0.205, 0.004))
    torso.place(make_cyl(0.335 * b, 0.322 * b, 0.045, seg=16, color=metal_dark, sz=0.73, mat=MAT_METAL),
                offset=(0.0, 0.445, 0.004))
    torso.place(make_cyl(0.268 * b, 0.270 * b, 0.035, seg=16, color=metal_dark, sz=0.72, mat=MAT_METAL),
                offset=(0.0, 0.175, 0.004))
    torso.place(make_box((0.055, 0.24, 0.035), color=shade(metal, 1.10), mat=MAT_METAL),
                offset=(0.0, 0.335, 0.235 * b), rot=(-0.10, 0.0, 0.0))
    torso.place(make_gem(0.062, 0.125, glow, emissive=0.55, seg=6),
                offset=(0.0, 0.345, 0.255 * b))
    for s in (-1.0, 1.0):
        torso.place(make_box((0.15, 0.035, 0.035), color=accent, mat=MAT_METAL),
                    offset=(s * 0.115 * b, 0.40, 0.215 * b), rot=(0.0, s * -0.35, s * 0.16))
    # Gorget and neck
    torso.place(make_cyl(0.185 * b, 0.135, 0.075, seg=14, color=metal_dark, sz=0.82, mat=MAT_METAL),
                offset=(0.0, 0.495, 0.0))
    torso.place(make_cyl(0.10, 0.085, 0.055, seg=12, color=accent, sz=0.9, mat=MAT_METAL),
                offset=(0.0, 0.545, 0.0))
    torso.place(make_cyl(0.078, 0.070, 0.13, seg=12, color=skin, mat=MAT_LEATHER),
                offset=(0.0, 0.555, 0.0))

    # Shoulder mantle: layered pauldrons with rims and rivets
    for s in (-1.0, 1.0):
        if shoulders == "plate":
            torso.place(make_sphere(0.165 * b, seg=12, rings=7, color=metal, mat=MAT_METAL),
                        offset=(s * 0.365 * b, 0.545, 0.0), scale=(1.08, 0.88, 1.02))
            torso.place(make_sphere(0.135 * b, seg=12, rings=6, color=shade(metal, 0.86), mat=MAT_METAL),
                        offset=(s * 0.46 * b, 0.50, 0.0), scale=(1.05, 0.72, 1.05))
            torso.place(make_box((0.235 * b, 0.045, 0.255 * b), color=accent, mat=MAT_METAL),
                        offset=(s * 0.41 * b, 0.51, 0.0), rot=(0.0, 0.0, s * -0.24))
            torso.place(make_cone(0.050, 0.14, seg=6, color=accent, mat=MAT_METAL),
                        offset=(s * 0.50 * b, 0.56, 0.0), rot=(0.0, 0.0, s * -0.55))
            for k in range(3):
                torso.place(make_sphere(0.020, seg=6, rings=4, color=shade(metal, 1.2), mat=MAT_METAL),
                            offset=(s * (0.33 + 0.06 * k) * b, 0.63 - 0.02 * k, 0.09 - 0.05 * k))
        elif shoulders == "fur":
            torso.place(make_sphere(0.195 * b, seg=12, rings=7, color=shade(primary, 0.82), mat=MAT_FABRIC),
                        offset=(s * 0.355 * b, 0.565, 0.0), scale=(1.05, 0.9, 1.05))
            torso.place(make_sphere(0.155 * b, seg=11, rings=6, color=shade(primary, 0.70), mat=MAT_FABRIC),
                        offset=(s * 0.45 * b, 0.52, -0.02), scale=(1.0, 0.8, 1.0))
            for k in range(4):
                torso.place(make_cone(0.052, 0.17, seg=6, color=shade(primary, 0.62), mat=MAT_FABRIC),
                            offset=(s * (0.32 + 0.075 * k) * b, 0.68, -0.10 + 0.07 * k),
                            rot=(0.0, 0.0, -s * (0.35 + 0.24 * k)))
            torso.place(make_cyl(0.03, 0.02, 0.10, seg=6, color=accent, mat=MAT_METAL),
                        offset=(s * 0.31 * b, 0.58, 0.14), rot=(0.3, 0.0, 0.0))
        elif shoulders == "spikes":
            torso.place(make_sphere(0.155 * b, seg=12, rings=6, color=metal, mat=MAT_METAL),
                        offset=(s * 0.37 * b, 0.55, 0.0), scale=(1.05, 0.88, 1.02))
            for k, tilt in enumerate((0.25, 0.65, 1.02)):
                torso.place(make_cone(0.048, 0.24 - 0.03 * k, seg=6, color=accent, mat=MAT_METAL),
                            offset=(s * (0.40 + 0.045 * k) * b, 0.60, 0.0),
                            rot=(0.0, 0.0, -s * tilt))
            torso.place(make_box((0.20 * b, 0.04, 0.22 * b), color=metal_dark, mat=MAT_METAL),
                        offset=(s * 0.40 * b, 0.50, 0.0), rot=(0.0, 0.0, s * -0.2))
        else:
            torso.place(make_sphere(0.135 * b, seg=12, rings=6, color=secondary, mat=MAT_FABRIC),
                        offset=(s * 0.36 * b, 0.555, 0.0), scale=(1.0, 0.92, 1.0))
            torso.place(make_cyl(0.14 * b, 0.125 * b, 0.05, seg=12, color=accent, mat=MAT_LEATHER,
                                 sz=0.85),
                        offset=(s * 0.365 * b, 0.50, 0.0))

    # Tassets (armour skirt plates) or robe
    if not robe:
        for s in (-1.0, 1.0):
            torso.place(make_box((0.145 * b, 0.30, 0.055), color=metal, mat=MAT_METAL),
                        offset=(s * 0.235 * b, -0.205, 0.085), rot=(0.08, s * 0.25, s * 0.10))
            torso.place(make_box((0.15 * b, 0.045, 0.06), color=accent, mat=MAT_METAL),
                        offset=(s * 0.25 * b, -0.35, 0.085), rot=(0.08, s * 0.25, s * 0.10))
            torso.place(make_box((0.14 * b, 0.26, 0.05), color=dark_leather, mat=MAT_LEATHER),
                        offset=(s * 0.24 * b, -0.19, -0.075), rot=(-0.08, s * -0.25, s * 0.08))
        torso.place(make_box((0.215 * b, 0.42, 0.032), color=primary, mat=MAT_FABRIC),
                    offset=(0.0, -0.225, 0.165 * b), rot=(0.06, 0.0, 0.0))
        torso.place(make_box((0.235 * b, 0.045, 0.04), color=accent, mat=MAT_FABRIC),
                    offset=(0.0, -0.44, 0.15 * b), rot=(0.06, 0.0, 0.0))
        torso.place(make_gem(0.05, 0.095, accent, emissive=0.25, seg=6),
                    offset=(0.0, -0.21, 0.19 * b))
        torso.place(make_box((0.24 * b, 0.36, 0.035), color=secondary, mat=MAT_FABRIC),
                    offset=(0.0, -0.20, -0.155 * b), rot=(-0.06, 0.0, 0.0))
    else:
        torso.place(make_cyl(0.38 * b, 0.255 * b, 0.48, seg=16, color=primary, sz=0.80, mat=MAT_FABRIC),
                    offset=(0.0, -0.47, 0.0))
        torso.place(make_cyl(0.39 * b, 0.375 * b, 0.065, seg=16, color=accent, sz=0.82, mat=MAT_FABRIC),
                    offset=(0.0, -0.47, 0.0))
        torso.place(make_cyl(0.30 * b, 0.26 * b, 0.20, seg=16, color=shade(primary, 0.82), sz=0.78,
                             mat=MAT_FABRIC),
                    offset=(0.0, -0.24, 0.0))
        torso.place(make_box((0.15, 0.44, 0.035), color=accent, mat=MAT_FABRIC),
                    offset=(0.0, -0.24, 0.19 * b), rot=(0.05, 0.0, 0.0))
        for s in (-1.0, 1.0):
            torso.place(make_box((0.05, 0.42, 0.035), color=glow, emissive=0.18, mat=MAT_NONE),
                        offset=(s * 0.09, -0.25, 0.195 * b), rot=(0.05, 0.0, 0.0))

    # Cloak: curved panels wrapping shoulders, mantle roll, clasp and trim
    if cape:
        torso.place(make_box((0.60 * b, 0.95, 0.05), color=cloak, mat=MAT_FABRIC),
                    offset=(0.0, 0.05, -0.225 * b), rot=(0.16, 0.0, 0.0))
        for s in (-1.0, 1.0):
            torso.place(make_box((0.20 * b, 0.88, 0.05), color=shade(cloak, 0.88), mat=MAT_FABRIC),
                        offset=(s * 0.35 * b, 0.10, -0.14 * b), rot=(0.14, s * 0.55, s * 0.05))
            torso.place(make_box((0.06, 0.94, 0.07), color=accent, mat=MAT_FABRIC),
                        offset=(s * 0.305 * b, 0.05, -0.225 * b), rot=(0.16, 0.0, 0.0))
        torso.place(make_cyl(0.085, 0.07, 0.52 * b, seg=10, color=shade(cloak, 1.05), mat=MAT_FABRIC),
                    offset=(-0.26 * b, 0.565, -0.10), rot=(0.0, 0.0, math.pi * 0.5))
        torso.place(make_box((0.66 * b, 0.07, 0.09), color=accent, mat=MAT_FABRIC),
                    offset=(0.0, 0.575, -0.185 * b))
        for s in (-1.0, 1.0):
            torso.place(make_sphere(0.045, seg=8, rings=5, color=accent, mat=MAT_METAL),
                        offset=(s * 0.17 * b, 0.50, 0.165 * b))
            torso.place(make_cyl(0.012, 0.012, 0.16, seg=6, color=accent, mat=MAT_METAL),
                        offset=(s * 0.17 * b, 0.40, 0.19 * b))

    # Backpacks
    if backpack == "quiver":
        torso.place(make_cyl(0.068, 0.075, 0.44, seg=10, color=shade(secondary, 0.7), mat=MAT_LEATHER),
                    offset=(-0.16, 0.25, -0.24 * b), rot=(0.22, 0.0, -0.28))
        torso.place(make_cyl(0.078, 0.078, 0.045, seg=10, color=accent, mat=MAT_LEATHER),
                    offset=(-0.19, 0.63, -0.30 * b), rot=(0.22, 0.0, -0.28))
        for k in range(3):
            torso.place(make_cone(0.024, 0.12, seg=5, color=accent, mat=MAT_METAL),
                        offset=(-0.25 + 0.05 * k, 0.66, -0.28 * b), rot=(0.22, 0.0, -0.28))
            torso.place(make_box((0.045, 0.05, 0.015), color=shade(primary, 0.9), mat=MAT_FABRIC),
                        offset=(-0.27 + 0.05 * k, 0.73, -0.26 * b), rot=(0.22, 0.0, -0.28))
        torso.place(make_box((0.045, 0.52, 0.03), color=dark_leather, mat=MAT_LEATHER),
                    offset=(0.10, 0.34, 0.165 * b), rot=(0.0, 0.0, -0.38))
    elif backpack == "pack":
        torso.place(make_sphere(0.20 * b, seg=12, rings=7, color=shade(secondary, 0.85), mat=MAT_LEATHER),
                    offset=(0.0, 0.33, -0.265 * b), scale=(0.95, 1.08, 0.72))
        torso.place(make_box((0.30 * b, 0.15, 0.10), color=shade(secondary, 0.68), mat=MAT_LEATHER),
                    offset=(0.0, 0.455, -0.30 * b), rot=(0.20, 0.0, 0.0))
        torso.place(make_box((0.08, 0.06, 0.04), color=accent, mat=MAT_METAL),
                    offset=(0.0, 0.43, -0.365 * b))
        torso.place(make_cyl(0.075, 0.075, 0.40 * b, seg=10, color=(0.52, 0.40, 0.28), mat=MAT_FABRIC),
                    offset=(-0.20 * b, 0.615, -0.255 * b), rot=(0.0, 0.0, math.pi * 0.5))
        for s in (-1.0, 1.0):
            torso.place(make_cyl(0.030, 0.030, 0.11, seg=8, color=dark_leather, mat=MAT_LEATHER),
                        offset=(s * 0.17 * b, 0.615, -0.255 * b), rot=(0.0, 0.0, math.pi * 0.5))
            torso.place(make_box((0.055, 0.50, 0.028), color=dark_leather, mat=MAT_LEATHER),
                        offset=(s * 0.165 * b, 0.36, 0.165 * b), rot=(0.0, 0.0, s * 0.10))
            torso.place(make_box((0.055, 0.50, 0.028), color=dark_leather, mat=MAT_LEATHER),
                        offset=(s * 0.165 * b, 0.42, -0.165 * b), rot=(0.0, 0.0, s * 0.10))
        torso.place(make_box((0.14, 0.14, 0.08), color=shade(secondary, 0.72), mat=MAT_LEATHER),
                    offset=(0.0, 0.22, -0.365 * b))
        torso.place(make_sphere(0.03, seg=7, rings=4, color=glow, emissive=0.7, mat=MAT_NONE),
                    offset=(0.11 * b, 0.25, -0.39 * b))
    elif backpack == "flasks":
        for k, col in enumerate((glow, (0.5, 0.85, 0.95), (0.95, 0.55, 0.85))):
            torso.place(make_cyl(0.058, 0.048, 0.22, seg=9, color=col, emissive=0.40, mat=MAT_NONE),
                        offset=(-0.13 + 0.13 * k, 0.24, -0.24 * b))
            torso.place(make_cyl(0.032, 0.032, 0.07, seg=8, color=metal, mat=MAT_METAL),
                        offset=(-0.13 + 0.13 * k, 0.46, -0.24 * b))
            torso.place(make_sphere(0.036, seg=7, rings=4, color=(0.6, 0.45, 0.3), mat=MAT_LEATHER),
                        offset=(-0.13 + 0.13 * k, 0.54, -0.24 * b))
        torso.place(make_box((0.36 * b, 0.06, 0.10), color=dark_leather, mat=MAT_LEATHER),
                    offset=(0.0, 0.20, -0.24 * b))
    elif backpack == "tank":
        for k, sx in enumerate((-0.11, 0.11)):
            torso.place(make_cyl(0.095, 0.095, 0.40, seg=12, color=metal, mat=MAT_METAL),
                        offset=(sx, 0.22, -0.28 * b))
            torso.place(make_sphere(0.095, seg=12, rings=6, color=metal, mat=MAT_METAL),
                        offset=(sx, 0.62, -0.28 * b), scale=(1.0, 0.6, 1.0))
            torso.place(make_cyl(0.10, 0.09, 0.05, seg=12, color=accent, mat=MAT_METAL),
                        offset=(sx, 0.42, -0.28 * b))
        torso.place(make_box((0.30 * b, 0.32, 0.16), color=dark_leather, mat=MAT_LEATHER),
                    offset=(0.0, 0.32, -0.24 * b))
        torso.place(make_cyl(0.022, 0.022, 0.30, seg=7, color=shade(metal, 0.75), mat=MAT_METAL),
                    offset=(0.14, 0.50, -0.22 * b), rot=(0.3, 0.0, -0.5))
        torso.place(make_cyl(0.05, 0.05, 0.035, seg=10, color=accent, mat=MAT_METAL),
                    offset=(-0.16, 0.46, -0.26 * b), rot=(0.0, 0.0, math.pi * 0.5))
        torso.place(make_sphere(0.038, seg=8, rings=5, color=glow, emissive=0.85, mat=MAT_NONE),
                    offset=(0.0, 0.36, -0.33 * b))
        for s in (-1.0, 1.0):
            torso.place(make_box((0.05, 0.46, 0.028), color=dark_leather, mat=MAT_LEATHER),
                        offset=(s * 0.16 * b, 0.36, 0.165 * b), rot=(0.0, 0.0, s * 0.1))

    # Belt gear: sheathed sword or smith hammer on the hip
    if belt_item == "hammer" or seed_text.startswith("townnpc:brann"):
        side = 1.0
        torso.place(make_cyl(0.026, 0.024, 0.42, seg=8, color=(0.46, 0.33, 0.20), mat=MAT_WOOD),
                    offset=(side * 0.27 * b, -0.10, -0.02), rot=(0.24, 0.0, side * 0.22))
        torso.place(make_box((0.15, 0.095, 0.10), color=metal_dark, mat=MAT_METAL),
                    offset=(side * 0.30 * b, 0.10, 0.045), rot=(0.24, 0.0, side * 0.22))
    elif belt_item == "potion" or seed_text.startswith("townnpc:mara"):
        side = -1.0
        torso.place(make_cyl(0.052, 0.045, 0.15, seg=9, color=(0.42, 0.80, 0.62), emissive=0.30, mat=MAT_NONE),
                    offset=(side * 0.27 * b, -0.14, 0.075))
        torso.place(make_cyl(0.028, 0.028, 0.05, seg=7, color=dark_leather, mat=MAT_LEATHER),
                    offset=(side * 0.27 * b, 0.0, 0.075))
    elif belt_item == "sword" or seed_text.startswith(("player", "class:", "enemy:", "townnpc:aldric", "townnpc:vex")):
        side = 1.0
        torso.place(make_box((0.055, 0.58, 0.09), color=dark_leather, mat=MAT_LEATHER),
                    offset=(side * 0.285 * b, -0.25, -0.06), rot=(0.28, 0.0, side * 0.14))
        torso.place(make_box((0.07, 0.055, 0.11), color=accent, mat=MAT_METAL),
                    offset=(side * 0.30 * b, 0.055, 0.02), rot=(0.28, 0.0, side * 0.14))
        torso.place(make_cyl(0.028, 0.026, 0.19, seg=8, color=dark_leather, mat=MAT_LEATHER),
                    offset=(side * 0.29 * b, 0.075, 0.035), rot=(0.28, 0.0, side * 0.14))
        torso.place(make_sphere(0.036, seg=8, rings=5, color=accent, mat=MAT_METAL),
                    offset=(side * 0.31 * b, 0.25, 0.10), rot=(0.28, 0.0, side * 0.14))

    if spec.get("vines"):
        for s in (-1.0, 1.0):
            torso.place(make_cone(0.05, 0.48, seg=6, color=shade(secondary, 0.85), mat=MAT_LEAVES),
                        offset=(s * 0.30 * b, 0.28, -0.25 * b), rot=(0.4, 0.0, -s * 0.5))
            for k in range(3):
                torso.place(make_sphere(0.06, seg=7, rings=4, color=(0.32, 0.58, 0.28), mat=MAT_LEAVES),
                            offset=(s * (0.24 + 0.06 * k) * b, 0.16 + 0.13 * k, -0.22 * b))
    if spec.get("tentacles"):
        for k in range(4):
            torso.place(make_cone(0.065, 0.46, seg=7, color=shade(secondary, 0.55), mat=MAT_LEATHER),
                        offset=(-0.24 + 0.16 * k, 0.04, -0.29 * b),
                        rot=(0.9, 0.0, (k - 1.5) * 0.28))
            torso.place(make_sphere(0.045, seg=6, rings=4, color=glow, emissive=0.6, mat=MAT_NONE),
                        offset=(-0.24 + 0.16 * k, 0.22, -0.42 * b))

    # =====================================================================
    # HEAD (pivot at the neck; world y = 1.36 * s)
    # =====================================================================
    head.place(make_cyl(0.085, 0.078, 0.10, seg=12, color=skin, mat=MAT_LEATHER),
               offset=(0.0, 0.0, 0.0))
    head.place(make_sphere(0.178, seg=16, rings=10, color=skin, mat=MAT_LEATHER),
               offset=(0.0, 0.255, 0.0), scale=(0.97, 1.06, 0.99))
    head.place(make_sphere(0.118, seg=12, rings=8, color=skin, mat=MAT_LEATHER),
               offset=(0.0, 0.140, 0.040), scale=(1.06, 0.80, 1.0))
    head.place(make_sphere(0.055, seg=8, rings=5, color=skin, mat=MAT_LEATHER),
               offset=(0.0, 0.085, 0.105), scale=(1.1, 0.8, 0.9))
    for s in (-1.0, 1.0):
        head.place(make_sphere(0.062, seg=9, rings=6, color=shade(skin, 1.02), mat=MAT_LEATHER),
                   offset=(s * 0.088, 0.205, 0.098), scale=(0.9, 0.8, 0.8))
        head.place(make_sphere(0.052, seg=9, rings=6, color=shade(skin, 0.96), mat=MAT_LEATHER),
                   offset=(s * 0.166, 0.235, -0.005), scale=(0.45, 1.0, 0.80))
        head.place(make_sphere(0.044, seg=9, rings=6, color=shade(skin, 0.80), mat=MAT_LEATHER),
                   offset=(s * 0.064, 0.268, 0.135), scale=(1.05, 0.82, 0.55))
        head.place(make_sphere(0.034, seg=9, rings=6, color=(0.95, 0.94, 0.90), mat=MAT_NONE),
                   offset=(s * 0.064, 0.266, 0.148), scale=(1.0, 0.78, 0.72))
        head.place(make_sphere(0.020, seg=8, rings=5,
                               color=glow if gear in ("mask", "void", "goggles") else shade(hair, 0.9),
                               emissive=0.9 if gear in ("mask", "void", "goggles") else 0.0,
                               mat=MAT_NONE),
                   offset=(s * 0.064, 0.266, 0.170), scale=(1.0, 0.95, 0.6))
        head.place(make_box((0.075, 0.018, 0.026), color=hair, mat=MAT_LEATHER),
                   offset=(s * 0.066, 0.305, 0.152), rot=(0.0, 0.0, s * -0.16))
    head.place(make_box((0.195, 0.028, 0.050), color=shade(skin, 0.86), mat=MAT_LEATHER),
               offset=(0.0, 0.303, 0.130), rot=(-0.12, 0.0, 0.0))
    head.place(make_box((0.046, 0.095, 0.070), color=shade(skin, 0.96), mat=MAT_LEATHER),
               offset=(0.0, 0.232, 0.160), rot=(-0.20, 0.0, 0.0))
    head.place(make_sphere(0.034, seg=8, rings=5, color=skin, mat=MAT_LEATHER),
               offset=(0.0, 0.192, 0.186), scale=(1.05, 0.80, 0.85))
    head.place(make_box((0.082, 0.016, 0.024), color=shade(skin, 0.45), mat=MAT_NONE),
               offset=(0.0, 0.152, 0.158))
    head.place(make_box((0.060, 0.016, 0.022), color=shade(skin, 1.08), mat=MAT_LEATHER),
               offset=(0.0, 0.132, 0.156))
    if gear in ("bare", "hood", "bald", "goggles", "antlers", "ears"):
        head.place(make_sphere(0.184, seg=14, rings=8, color=hair, mat=MAT_LEATHER),
                   offset=(0.0, 0.282, -0.028), scale=(1.0, 0.92, 1.0))
        for k in range(3):
            head.place(make_sphere(0.055, seg=8, rings=5, color=shade(hair, 1.1), mat=MAT_LEATHER),
                       offset=(-0.09 + 0.09 * k, 0.345, 0.095), scale=(1.1, 0.8, 0.8))
    if spec.get("ears"):
        for s in (-1.0, 1.0):
            head.place(make_cone(0.055, 0.22, seg=7, color=skin, mat=MAT_LEATHER),
                       offset=(s * 0.155, 0.27, -0.01), rot=(0.0, 0.0, -s * 1.15))
    _headgear(head, gear, p, bulk)

    # =====================================================================
    # ARMS (pivot at the shoulder, hanging to -0.62)
    # =====================================================================
    for name in ("arm_l", "arm_r"):
        arm = parts[name]
        side = -1.0 if name == "arm_l" else 1.0
        arm.place(make_sphere(0.112 * b, seg=12, rings=7, color=shade(primary, 0.9), mat=MAT_FABRIC),
                  offset=(0.0, 0.0, 0.0), scale=(1.0, 0.95, 1.0))
        arm.add(transform_geom(make_cyl(0.094 * b, 0.080 * b, 0.27, seg=12, color=primary, mat=MAT_FABRIC),
                               (0.0, -0.02, 0.0), (math.pi, 0.0, 0.0)))
        arm.place(make_cyl(0.089 * b, 0.089 * b, 0.035, seg=12, color=accent, mat=MAT_FABRIC),
                  offset=(0.0, -0.245, 0.0))
        arm.place(make_sphere(0.090 * b, seg=11, rings=6, color=metal, mat=MAT_METAL),
                  offset=(0.0, -0.305, -0.012), scale=(1.0, 0.92, 1.05))
        arm.place(make_cone(0.042, 0.11, seg=6, color=accent, mat=MAT_METAL),
                  offset=(0.0, -0.285, -0.085), rot=(-1.9, 0.0, 0.0))
        arm.add(transform_geom(make_cyl(0.090 * b, 0.074 * b, 0.255, seg=12, color=metal, mat=MAT_METAL),
                               (0.0, -0.325, 0.0), (math.pi, 0.0, 0.0)))
        for yy in (-0.345, -0.535):
            arm.place(make_cyl(0.094 * b, 0.090 * b, 0.028, seg=12, color=accent, mat=MAT_METAL),
                      offset=(0.0, yy, 0.0))
        arm.place(make_box((0.045, 0.20, 0.03), color=shade(metal, 1.10), mat=MAT_METAL),
                  offset=(side * 0.070 * b, -0.43, 0.0))
        arm.place(make_sphere(0.020, seg=6, rings=4, color=shade(metal, 1.25), mat=MAT_METAL),
                  offset=(side * 0.075 * b, -0.38, 0.02))
        arm.place(make_box((0.092 * b, 0.095, 0.062), color=dark_leather, mat=MAT_LEATHER),
                  offset=(0.0, -0.588, 0.010))
        arm.place(make_sphere(0.062 * b, seg=9, rings=5, color=metal, mat=MAT_METAL),
                  offset=(0.0, -0.560, 0.0), scale=(0.95, 0.55, 0.95))
        for k in range(3):
            arm.place(make_box((0.024, 0.080, 0.050), color=shade(dark_leather, 1.05), mat=MAT_LEATHER),
                      offset=(-0.030 + 0.030 * k, -0.672, 0.022), rot=(0.28, 0.0, 0.0))
        arm.place(make_box((0.028, 0.068, 0.048), color=dark_leather, mat=MAT_LEATHER),
                  offset=(side * 0.056, -0.605, 0.030), rot=(0.1, 0.0, side * 0.55))

    # =====================================================================
    # LEGS (pivot at the hip, hanging to -0.80)
    # =====================================================================
    for name in ("leg_l", "leg_r"):
        leg = parts[name]
        side = -1.0 if name == "leg_l" else 1.0
        leg.place(make_sphere(0.112 * b, seg=12, rings=7, color=secondary, mat=MAT_FABRIC),
                  offset=(0.0, -0.015, 0.0), scale=(1.0, 0.95, 1.0))
        leg.add(transform_geom(make_cyl(0.110 * b, 0.094 * b, 0.34, seg=12, color=secondary, mat=MAT_FABRIC),
                               (0.0, -0.02, 0.0), (math.pi, 0.0, 0.0)))
        leg.place(make_box((0.185 * b, 0.25, 0.055), color=metal, mat=MAT_METAL),
                  offset=(0.0, -0.185, 0.085))
        leg.place(make_box((0.075, 0.24, 0.11), color=metal, mat=MAT_METAL),
                  offset=(side * 0.088 * b, -0.18, 0.010), rot=(0.0, 0.0, side * -0.06))
        leg.place(make_cyl(0.104 * b, 0.104 * b, 0.032, seg=12, color=dark_leather, mat=MAT_LEATHER),
                  offset=(0.0, -0.30, 0.0))
        leg.place(make_sphere(0.092 * b, seg=12, rings=7, color=metal, mat=MAT_METAL),
                  offset=(0.0, -0.375, 0.022), scale=(1.0, 0.95, 1.05))
        leg.place(make_box((0.085, 0.13, 0.05), color=shade(metal, 1.08), mat=MAT_METAL),
                  offset=(0.0, -0.365, 0.088), rot=(0.18, 0.0, 0.0))
        leg.place(make_cone(0.038, 0.11, seg=6, color=accent, mat=MAT_METAL),
                  offset=(side * 0.090 * b, -0.36, 0.02), rot=(0.0, 0.0, side * -1.45))
        leg.add(transform_geom(make_cyl(0.090 * b, 0.075 * b, 0.30, seg=12, color=metal, mat=MAT_METAL),
                               (0.0, -0.405, 0.0), (math.pi, 0.0, 0.0)))
        leg.place(make_box((0.075, 0.26, 0.045), color=shade(metal, 1.10), mat=MAT_METAL),
                  offset=(0.0, -0.55, 0.078), rot=(0.05, 0.0, 0.0))
        leg.place(make_cyl(0.086 * b, 0.084 * b, 0.028, seg=12, color=dark_leather, mat=MAT_LEATHER),
                  offset=(0.0, -0.50, 0.0))
        leg.place(make_cyl(0.084 * b, 0.082 * b, 0.045, seg=12, color=dark_leather, mat=MAT_LEATHER),
                  offset=(0.0, -0.695, 0.0))
        leg.place(make_box((0.195 * b, 0.15, 0.275), color=dark_leather, mat=MAT_LEATHER),
                  offset=(0.0, -0.715, 0.045))
        leg.place(make_sphere(0.098 * b, seg=12, rings=6, color=metal, mat=MAT_METAL),
                  offset=(0.0, -0.725, 0.168), scale=(1.0, 0.78, 1.0))
        leg.place(make_box((0.215 * b, 0.035, 0.335), color=(0.14, 0.12, 0.11), mat=MAT_LEATHER),
                  offset=(0.0, -0.783, 0.050))
        leg.place(make_box((0.180 * b, 0.075, 0.085), color=shade(dark_leather, 0.85), mat=MAT_LEATHER),
                  offset=(0.0, -0.75, -0.085))
        for yy in (-0.675, -0.745):
            leg.place(make_box((0.200 * b, 0.024, 0.285), color=shade(dark_leather, 0.8), mat=MAT_LEATHER),
                      offset=(0.0, yy, 0.045))
            leg.place(make_sphere(0.022, seg=6, rings=4, color=accent, mat=MAT_METAL),
                      offset=(side * 0.100 * b, yy, 0.10))

    if seed_text:
        h = _hash(seed_text)
        r0, r1 = _rnd(seed_text, 0), _rnd(seed_text, 1)
        side = -1.0 if h % 2 else 1.0
        charm_col = [accent, glow, metal, shade(primary, 1.2)][(h >> 3) % 4]
        cx = side * (0.28 + 0.10 * r0) * b
        torso.place(make_sphere(0.050 + 0.022 * r1, seg=8, rings=5, color=charm_col, emissive=0.30,
                                mat=MAT_NONE),
                    offset=(cx, -0.06, 0.185 * b))
        torso.place(make_cone(0.026 + 0.020 * r0, 0.12 + 0.12 * r1, seg=5, color=charm_col,
                              mat=MAT_METAL),
                    offset=(cx, -0.17 - 0.04 * r1, 0.185 * b), rot=(math.pi, 0.0, 0.0))
    return [parts[name] for name in HUMANOID_ROLES]


def transform_geom(geom, offset, rot):
    from model_kit import transform
    return transform(geom, offset=offset, rot=rot)


# ---------------------------------------------------------------------------
# Opening-slice tutorial mobs (dedicated multi-segment creatures)
# ---------------------------------------------------------------------------

def build_opening_mob(mid):
    """Bespoke 3D mob models for the opening slice: armoured boar, scavenger."""
    part = Part("main", "main")
    if mid == "boar":
        hide = hex_rgb("#7a5a42")
        belly = hex_rgb("#a88a68")
        bristle = hex_rgb("#3a2a1e")
        tusk = hex_rgb("#efe6cc")
        hoof = hex_rgb("#231d1a")
        # torso barrel, shoulders, belly, rump
        part.place(make_sphere(0.50, seg=16, rings=10, color=hide, mat=MAT_LEATHER),
                   offset=(0.0, 0.86, 0.0), scale=(0.86, 0.86, 1.45))
        part.place(make_sphere(0.42, seg=14, rings=8, color=shade(hide, 0.92), mat=MAT_LEATHER),
                   offset=(0.0, 0.94, 0.46), scale=(0.92, 0.96, 1.0))
        part.place(make_sphere(0.36, seg=14, rings=8, color=belly, mat=MAT_LEATHER),
                   offset=(0.0, 0.72, 0.06), scale=(0.86, 0.72, 1.35))
        part.place(make_sphere(0.40, seg=14, rings=8, color=shade(hide, 0.88), mat=MAT_LEATHER),
                   offset=(0.0, 0.84, -0.46), scale=(0.90, 0.92, 0.95))
        # dorsal bristle mane
        for k in range(9):
            z = 0.66 - 0.15 * k
            hh = 0.20 + 0.06 * math.sin(k * 1.1)
            part.place(make_cone(0.065, hh, seg=6, color=shade(bristle, 1.0 + 0.12 * (k % 3)), mat=MAT_LEATHER),
                       offset=(0.0, 1.20 - 0.02 * abs(k - 3), z), rot=(-0.30, 0.0, 0.0))
        for s in (-1.0, 1.0):
            for k in range(5):
                part.place(make_cone(0.045, 0.14, seg=5, color=bristle, mat=MAT_LEATHER),
                           offset=(s * 0.20, 1.10, 0.52 - 0.24 * k), rot=(-0.22, 0.0, s * 0.42))
        # head: skull, cheeks, snout, nose disc, jaw, tusks, ears, eyes
        part.place(make_sphere(0.32, seg=16, rings=10, color=shade(hide, 0.96), mat=MAT_LEATHER),
                   offset=(0.0, 0.98, 0.92), scale=(0.94, 0.90, 1.06))
        part.place(make_sphere(0.24, seg=12, rings=8, color=shade(hide, 1.04), mat=MAT_LEATHER),
                   offset=(0.0, 0.90, 1.10), scale=(1.0, 0.82, 1.0))
        part.place(make_cyl(0.175, 0.150, 0.30, seg=14, color=shade(belly, 0.92), mat=MAT_LEATHER),
                   offset=(0.0, 0.86, 1.16), rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_cyl(0.155, 0.150, 0.05, seg=14, color=shade(hide, 0.55), mat=MAT_LEATHER),
                   offset=(0.0, 0.86, 1.44), rot=(math.pi * 0.5, 0.0, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_sphere(0.045, seg=8, rings=5, color=(0.08, 0.07, 0.07), mat=MAT_NONE),
                       offset=(s * 0.085, 0.89, 1.46), scale=(1.0, 1.2, 0.5))
            part.place(make_box((0.14, 0.09, 0.26), color=shade(belly, 0.80), mat=MAT_LEATHER),
                       offset=(s * 0.07, 0.74, 1.24), rot=(0.10, s * 0.12, 0.0))
            part.place(make_cone(0.050, 0.30, seg=7, color=tusk, mat=MAT_NONE),
                       offset=(s * 0.18, 0.75, 1.30), rot=(-0.25, 0.0, s * -0.55))
            part.place(make_cone(0.032, 0.18, seg=6, color=shade(tusk, 0.92), mat=MAT_NONE),
                       offset=(s * 0.25, 0.96, 1.31), rot=(-0.15, 0.0, s * 0.55))
            part.place(make_box((0.10, 0.06, 0.05), color=shade(hide, 0.72), mat=MAT_LEATHER),
                       offset=(s * 0.095, 0.70, 1.35))
            part.place(make_cone(0.095, 0.24, seg=7, color=shade(hide, 0.86), mat=MAT_LEATHER),
                       offset=(s * 0.22, 1.13, 0.82), rot=(-0.25, 0.0, s * -0.78), scale=(0.55, 1.0, 1.0))
            part.place(make_sphere(0.045, seg=8, rings=5, color=(0.06, 0.05, 0.05), mat=MAT_NONE),
                       offset=(s * 0.13, 1.03, 1.14), scale=(1.0, 0.9, 0.6))
            part.place(make_sphere(0.014, seg=6, rings=4, color=(0.95, 0.80, 0.45), emissive=0.8, mat=MAT_NONE),
                       offset=(s * 0.155, 1.04, 1.165))
            part.place(make_sphere(0.12, seg=10, rings=6, color=hide, mat=MAT_LEATHER),
                       offset=(s * 0.24, 0.92, 0.86), scale=(0.7, 0.95, 0.95))
        # legs: stout legs with haunch, knee, fetlock, cloven hooves
        for sx in (-1.0, 1.0):
            for zc in (0.56, -0.52):
                lx = sx * 0.29
                part.place(make_sphere(0.19, seg=12, rings=7, color=shade(hide, 0.94), mat=MAT_LEATHER),
                           offset=(lx, 0.72, zc), scale=(0.80, 0.95, 0.95))
                part.place(make_cyl(0.115, 0.095, 0.30, seg=12, color=hide, mat=MAT_LEATHER),
                           offset=(lx, 0.42, zc + 0.02))
                part.place(make_sphere(0.105, seg=10, rings=6, color=shade(hide, 0.88), mat=MAT_LEATHER),
                           offset=(lx, 0.415, zc + 0.03))
                part.place(make_cyl(0.085, 0.072, 0.26, seg=12, color=shade(hide, 0.90), mat=MAT_LEATHER),
                           offset=(lx, 0.16, zc + 0.01))
                part.place(make_sphere(0.080, seg=9, rings=5, color=shade(hide, 0.82), mat=MAT_LEATHER),
                           offset=(lx, 0.165, zc + 0.02))
                for hx in (-0.035, 0.035):
                    part.place(make_box((0.060, 0.13, 0.125), color=hoof, mat=MAT_NONE),
                               offset=(lx + hx, 0.0, zc + 0.055))
                part.place(make_cyl(0.090, 0.090, 0.03, seg=12, color=(0.30, 0.24, 0.18), mat=MAT_LEATHER),
                           offset=(lx, 0.13, zc + 0.012))
        part.place(make_cyl(0.035, 0.028, 0.34, seg=8, color=hide, mat=MAT_LEATHER),
                   offset=(0.0, 0.94, -0.76), rot=(-2.35, 0.0, 0.0))
        part.place(make_sphere(0.075, seg=9, rings=6, color=bristle, mat=MAT_LEATHER),
                   offset=(0.0, 0.78, -1.02), scale=(0.75, 1.35, 0.75))
    else:  # scavenger: hunched plumed biped raider
        feather = hex_rgb("#5a4a3e")
        plume = hex_rgb("#2f5a4a")
        belly = hex_rgb("#b8a488")
        beak = hex_rgb("#e0b04a")
        dark = hex_rgb("#221c18")
        part.place(make_sphere(0.34, seg=16, rings=10, color=feather, mat=MAT_LEATHER),
                   offset=(0.0, 0.95, 0.0), scale=(0.86, 1.05, 1.20), rot=(0.28, 0.0, 0.0))
        part.place(make_sphere(0.28, seg=14, rings=8, color=belly, mat=MAT_LEATHER),
                   offset=(0.0, 0.86, 0.16), scale=(0.80, 0.95, 1.0))
        # tail fan
        for k in range(5):
            a = -0.5 + 0.25 * k
            part.place(make_box((0.11, 0.045, 0.62), color=shade(plume, 0.85 + 0.08 * (k % 2)), mat=MAT_FABRIC),
                       offset=(math.sin(a) * 0.18, 0.84, -0.52), rot=(-0.62, a, 0.0))
            part.place(make_cone(0.065, 0.16, seg=5, color=shade(feather, 0.85), mat=MAT_FABRIC),
                       offset=(math.sin(a) * 0.30, 0.68, -0.78), rot=(-2.2, a, 0.0))
        # folded wings: layered covert and flight feathers
        for s in (-1.0, 1.0):
            part.place(make_sphere(0.20, seg=12, rings=7, color=shade(feather, 0.88), mat=MAT_FABRIC),
                       offset=(s * 0.30, 1.00, 0.02), scale=(0.55, 1.15, 1.15), rot=(0.25, 0.0, s * 0.2))
            for k in range(4):
                part.place(make_box((0.07, 0.14, 0.46 - 0.05 * k), color=shade(plume, 1.0 - 0.08 * k), mat=MAT_FABRIC),
                           offset=(s * (0.36 + 0.015 * k), 0.92 - 0.11 * k, -0.10 - 0.04 * k),
                           rot=(0.35, s * 0.10, s * -0.12))
            for k in range(3):
                part.place(make_box((0.09, 0.06, 0.22), color=shade(feather, 1.10), mat=MAT_FABRIC),
                           offset=(s * (0.34 - 0.02 * k), 1.10 - 0.07 * k, 0.08), rot=(0.1, s * 0.15, s * -0.3))
        # neck: curved series of shrinking spheres with ruff
        for k in range(4):
            t = k / 3.0
            part.place(make_sphere(0.155 - 0.035 * t, seg=12, rings=7, color=shade(plume, 0.95 + 0.05 * t), mat=MAT_FABRIC),
                       offset=(0.0, 1.20 + 0.20 * t, 0.04 + 0.15 * t))
        for k in range(7):
            a = k / 7.0 * math.tau
            part.place(make_cone(0.050, 0.16, seg=5, color=shade(feather, 1.15), mat=MAT_FABRIC),
                       offset=(math.cos(a) * 0.14, 1.24, 0.06 + math.sin(a) * 0.14),
                       rot=(math.sin(a) * 0.9, 0.0, -math.cos(a) * 0.9))
        # head, brow crest, two-part beak, eyes
        part.place(make_sphere(0.185, seg=14, rings=9, color=feather, mat=MAT_LEATHER),
                   offset=(0.0, 1.46, 0.24), scale=(0.92, 0.94, 1.15))
        part.place(make_cone(0.085, 0.34, seg=9, color=beak, mat=MAT_LEATHER),
                   offset=(0.0, 1.42, 0.36), rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_cone(0.070, 0.26, seg=9, color=shade(beak, 0.86), mat=MAT_LEATHER),
                   offset=(0.0, 1.385, 0.36), rot=(math.pi * 0.5 + 0.10, 0.0, 0.0))
        part.place(make_cone(0.070, 0.12, seg=8, color=dark, mat=MAT_NONE),
                   offset=(0.0, 1.41, 0.68), rot=(math.pi * 0.5, 0.0, 0.0))
        for k in range(4):
            part.place(make_cone(0.040, 0.22 - 0.03 * k, seg=5, color=plume, mat=MAT_FABRIC),
                       offset=(0.0, 1.60 - 0.015 * k, 0.14 - 0.05 * k), rot=(-0.55 - 0.12 * k, 0.0, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_sphere(0.045, seg=9, rings=6, color=(0.96, 0.94, 0.86), mat=MAT_NONE),
                       offset=(s * 0.10, 1.50, 0.33), scale=(1.0, 0.9, 0.7))
            part.place(make_sphere(0.024, seg=8, rings=5, color=(0.98, 0.62, 0.16), emissive=0.85, mat=MAT_NONE),
                       offset=(s * 0.105, 1.50, 0.362))
            part.place(make_box((0.085, 0.03, 0.05), color=dark, mat=MAT_LEATHER),
                       offset=(s * 0.10, 1.545, 0.325), rot=(0.0, 0.0, s * -0.22))
        # legs: feathered thigh, scaly shank, three-toed talons with rear spur
        for s in (-1.0, 1.0):
            lx = s * 0.18
            part.place(make_sphere(0.17, seg=12, rings=7, color=shade(feather, 0.92), mat=MAT_FABRIC),
                       offset=(lx, 0.70, 0.04), scale=(0.9, 1.05, 1.0))
            part.place(make_cyl(0.095, 0.075, 0.30, seg=12, color=shade(beak, 0.62), mat=MAT_LEATHER),
                       offset=(lx, 0.44, 0.02))
            part.place(make_sphere(0.090, seg=10, rings=6, color=shade(beak, 0.70), mat=MAT_LEATHER),
                       offset=(lx, 0.45, 0.02))
            part.place(make_cyl(0.075, 0.060, 0.34, seg=12, color=shade(beak, 0.55), mat=MAT_LEATHER),
                       offset=(lx, 0.10, 0.02))
            for k in range(3):
                a = -0.45 + 0.45 * k
                part.place(make_box((0.070, 0.060, 0.26), color=shade(beak, 0.52), mat=MAT_LEATHER),
                           offset=(lx + math.sin(a) * 0.09, 0.035, 0.15), rot=(0.0, a, 0.0))
                part.place(make_cone(0.042, 0.13, seg=6, color=dark, mat=MAT_NONE),
                           offset=(lx + math.sin(a) * 0.17, 0.035, 0.27), rot=(math.pi * 0.5, a, 0.0))
            part.place(make_cone(0.040, 0.13, seg=6, color=dark, mat=MAT_NONE),
                       offset=(lx, 0.035, -0.08), rot=(-math.pi * 0.5, 0.0, 0.0))
            part.place(make_cyl(0.082, 0.082, 0.03, seg=12, color=plume, mat=MAT_FABRIC),
                       offset=(lx, 0.25, 0.02))
        # scavenger belt with pouch and stolen trinket
        part.place(make_cyl(0.33, 0.33, 0.07, seg=14, color=dark, mat=MAT_LEATHER),
                   offset=(0.0, 0.98, 0.02), rot=(0.20, 0.0, 0.0), scale=(1.0, 1.0, 0.86))
        part.place(make_box((0.14, 0.14, 0.09), color=shade(feather, 0.8), mat=MAT_LEATHER),
                   offset=(0.27, 0.92, 0.10), rot=(0.0, 0.0, 0.25))
        part.place(make_sphere(0.05, seg=8, rings=5, color=(0.95, 0.80, 0.35), emissive=0.55, mat=MAT_NONE),
                   offset=(0.0, 0.99, 0.33))
    return [part]

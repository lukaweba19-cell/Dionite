"""Hand-sculpted reference models for Dionite: the hero and the opening boar.

The builders here use model_smooth.py (lofts, sweeps, lathes, tori, warps and
smooth normals) instead of the primitive kit, so the silhouettes are curved
and the surface detail lives in the mesh itself.  They are the reference
quality bar for the rest of the library.

Exports:
  build_sculpted_hero(spec, seed_text="player") -> [Part] in HUMANOID_ROLES
  build_sculpted_boar()                         -> [Part] with role "main"

The hero keeps the runtime pivots documented in docs/MODEL-PIPELINE.md:
  torso at the waist (y = 0), head at the neck, arms at the shoulders hanging
  to about -0.70, legs at the hips with the sole at -0.80.  The boar is a
  single "main" part facing +Z with its hooves on y = 0, so the existing
  runtime hop / lunge / bite animation drives it unchanged.
"""
import math

import model_smooth as sm
from model_kit import (MAT_FABRIC, MAT_LEATHER, MAT_METAL, MAT_NONE, Part,
                       mix, shade)

TAU = math.pi * 2.0


def clamp(x, a=0.0, b=1.0):
    return a if x < a else (b if x > b else x)


def smoothstep(a, b, x):
    if a == b:
        return 0.0 if x < a else 1.0
    t = clamp((x - a) / (b - a))
    return t * t * (3.0 - 2.0 * t)


def gauss(x, center, sigma):
    d = (x - center) / max(sigma, 1e-6)
    return math.exp(-d * d)


def mixc(a, b, t):
    t = clamp(t)
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


def brighten(c, k):
    return (clamp(c[0] * k), clamp(c[1] * k), clamp(c[2] * k))


def interp_keys(keys, t):
    """Piecewise-linear interpolation of a list of (t, dict) section keys."""
    if t <= keys[0][0]:
        return dict(keys[0][1])
    for i in range(len(keys) - 1):
        t0, a = keys[i]
        t1, b = keys[i + 1]
        if t <= t1:
            u = (t - t0) / max(1e-9, t1 - t0)
            out = {}
            for k in set(a) | set(b):
                if k in a and k in b and isinstance(a[k], (int, float)) and isinstance(b[k], (int, float)):
                    out[k] = a[k] + (b[k] - a[k]) * u
                else:
                    out[k] = a[k] if u < 0.5 and k in a else b.get(k, a.get(k))
            return out
    return dict(keys[-1][1])


def add(part, geo, color, mat, emissive=0.0, crease=None, color_fn=None):
    """Bake raw smooth geometry and append it to a model_kit Part."""
    verts, idx = sm.bake(geo, color=color, mat=mat, emissive=emissive,
                         crease_deg=crease, color_fn=color_fn)
    if verts:
        part.add((verts, idx))
    return part


def add_pair(part_r, part_l, geo_side, color, mat, emissive=0.0, crease=None,
             color_fn=None):
    """Add right-side geometry to both arm/leg parts (left is mirrored)."""
    add(part_r, geo_side, color, mat, emissive, crease, color_fn)
    add(part_l, sm.mirror_x(geo_side), color, mat, emissive, crease, color_fn)


def band(part, y, rx, rz, tube_r, color, mat, z=0.0, x=0.0, seg=32, tube_seg=8):
    add(part, sm.torus((x, y, z), rx, rz, tube_r, seg=seg, tube_seg=tube_seg),
        color, mat)


def ell(part, center, radii, color, mat, emissive=0.0, seg=20, rings=12,
        rot=(0.0, 0.0, 0.0), color_fn=None, crease=None):
    geo = sm.ellipsoid(radii=radii, seg=seg, rings=rings)
    if rot != (0.0, 0.0, 0.0):
        geo = sm.xform_geo(geo, rot=rot)
    geo = sm.xform_geo(geo, offset=center)
    add(part, geo, color, mat, emissive=emissive, crease=crease, color_fn=color_fn)


def build_sculpted_hero(spec, seed_text="player"):
    """Lazy wrapper so the hero module can import the shared helpers above."""
    from model_sculpt_hero import build_sculpted_hero as _build
    return _build(spec, seed_text)


def build_sculpted_boar():
    from model_sculpt_boar import build_sculpted_boar as _build
    return _build()


def build_sculpted_oathblade():
    from model_sculpt_weapon import build_sculpted_oathblade as _build
    return _build()

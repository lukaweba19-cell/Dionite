"""Oakhaven town buildings for the opening slice of Dionite.

Every building is its own bespoke low-poly structure (no shared template):
the hall, the market stalls, the forge, the mechanic's workshop, the archive,
two distinct cottages and the caravan stable.
"""
import math

from model_kit import (Part, hex_rgb, make_box, make_cone, make_cyl, make_gem,
                       make_sphere, shade)


def _frame(part, w, h, d, posts, color, y0=0.0, inset=0.0):
    hw, hd = w * 0.5 - inset, d * 0.5 - inset
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            part.place(make_box((posts, h, posts), color=color),
                       offset=(sx * hw, y0, sz * hd))


def build_town_building(bid):
    part = Part("main", "main")
    stone = hex_rgb("#8a857c")
    stone_dark = hex_rgb("#5f5b54")
    stone_light = hex_rgb("#b0aa9c")
    timber = hex_rgb("#6b4a2e")
    timber_dark = hex_rgb("#4a3220")
    plaster = hex_rgb("#d8cdb4")
    tile_red = hex_rgb("#8c3b2a")
    tile_blue = hex_rgb("#3f5d6b")
    tile_green = hex_rgb("#4c6b3c")
    thatch = hex_rgb("#b09050")
    gold = hex_rgb("#d8ac50")
    glow = hex_rgb("#ffd27a")
    iron = hex_rgb("#3a3c42")

    if bid == "town_hall":
        w, d = 11.0, 8.0
        # plinth and front steps
        part.place(make_box((w + 1.2, 0.50, d + 1.2), color=stone_dark), offset=(0.0, 0.0, 0.0))
        for k in range(3):
            part.place(make_box((4.2 - 0.5 * k, 0.18, 0.55), color=stone_light),
                       offset=(0.0, 0.08 + 0.18 * k, d * 0.5 + 1.25 - 0.36 * k))
        # main hall walls and clerestory
        part.place(make_box((w, 4.4, d), color=stone), offset=(0.0, 0.50, 0.0))
        part.place(make_box((w - 1.8, 2.0, d - 1.6), color=stone_light), offset=(0.0, 5.40, 0.0))
        # columned portico
        for k in range(4):
            x = -3.3 + 2.2 * k
            part.place(make_cyl(0.34, 0.30, 4.2, seg=10, color=stone_light), offset=(x, 0.50, d * 0.5 + 0.55))
            part.place(make_box((0.86, 0.22, 0.86), color=stone_dark), offset=(x, 0.50, d * 0.5 + 0.55))
            part.place(make_box((0.86, 0.26, 0.86), color=stone_dark), offset=(x, 4.72, d * 0.5 + 0.55))
        part.place(make_box((w - 1.0, 0.40, 1.30), color=stone_dark), offset=(0.0, 5.10, d * 0.5 + 0.55))
        part.place(make_box((w - 2.4, 0.34, 1.0), color=tile_red), offset=(0.0, 5.56, d * 0.5 + 0.55))
        # double doors and tall windows
        for s in (-1.0, 1.0):
            part.place(make_box((1.05, 2.7, 0.10), color=timber_dark), offset=(s * 0.56, 1.85, d * 0.5 + 0.06))
            part.place(make_box((0.12, 2.7, 0.14), color=gold), offset=(s * 1.08, 1.85, d * 0.5 + 0.07))
            for k in range(3):
                x = s * (3.3 + 0.0 * k)
                part.place(make_box((1.0, 2.0, 0.08), color=glow, emissive=0.45),
                           offset=(x, 2.55, d * 0.5 + 0.05))
                part.place(make_box((1.24, 0.16, 0.14), color=stone_light), offset=(x, 3.62, d * 0.5 + 0.06))
                part.place(make_box((1.24, 0.16, 0.14), color=stone_light), offset=(x, 1.48, d * 0.5 + 0.06))
        part.place(make_box((1.0, 2.0, 0.08), color=glow, emissive=0.45), offset=(0.0, 6.1, d * 0.5 - 0.76))
        # grand gable roof
        part.place(make_cone(7.4, 3.4, seg=4, color=tile_red), offset=(0.0, 6.0, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0), scale=(1.0, 1.0, 0.72))
        part.place(make_box((8.0, 0.20, 0.24), color=gold), offset=(0.0, 6.32, d * 0.5 - 0.5))
        # clock tower
        part.place(make_box((2.4, 4.6, 2.4), color=stone_light), offset=(-w * 0.5 + 1.4, 5.5, 0.0))
        part.place(make_box((2.9, 0.30, 2.9), color=stone_dark), offset=(-w * 0.5 + 1.4, 10.0, 0.0))
        make_octagon_clock(part, -w * 0.5 + 1.4, 10.9, 0.0)
        part.place(make_cone(2.3, 2.6, seg=8, color=tile_blue), offset=(-w * 0.5 + 1.4, 11.6, 0.0))
        part.place(make_cyl(0.05, 0.04, 1.2, seg=5, color=gold), offset=(-w * 0.5 + 1.4, 14.1, 0.0))
        part.place(make_cone(0.26, 0.42, seg=6, color=gold), offset=(-w * 0.5 + 1.4, 15.2, 0.0))
        # corner banners
        for s in (-1.0, 1.0):
            part.place(make_box((0.8, 2.4, 0.06), color=(0.30, 0.52, 0.28)),
                       offset=(s * (w * 0.5 - 1.0), 3.2, d * 0.5 + 0.08))
            part.place(make_sphere(0.18, seg=8, rings=5, color=gold, emissive=0.5),
                       offset=(s * (w * 0.5 - 1.0), 3.9, d * 0.5 + 0.12))
    elif bid == "town_market":
        # two open stalls under striped awnings with goods and a central sign
        for stall, sx in enumerate((-2.6, 2.6)):
            base_x = sx
            part.place(make_box((4.2, 0.95, 2.2), color=timber), offset=(base_x, 0.475, 0.0))
            part.place(make_box((4.4, 0.14, 2.4), color=timber_dark), offset=(base_x, 1.0, 0.0))
            for px in (-1.9, 1.9):
                for pz in (-0.95, 0.95):
                    part.place(make_cyl(0.09, 0.08, 2.9, seg=6, color=timber_dark),
                               offset=(base_x + px, 0.0, pz))
            stripe_a = tile_red if stall == 0 else tile_blue
            stripe_b = plaster
            for k in range(6):
                part.place(make_box((0.78, 0.10, 3.0), color=stripe_a if k % 2 == 0 else stripe_b),
                           offset=(base_x - 1.95 + 0.78 * k, 3.06 - 0.10 * (k % 2), 0.0),
                           rot=(0.0, 0.0, 0.24 if stall == 0 else -0.24))
            part.place(make_box((4.6, 0.12, 0.12), color=timber_dark), offset=(base_x, 2.86, 1.35))
            for k in range(4):
                part.place(make_cone(0.24, 1.05, seg=5, color=stripe_a),
                           offset=(base_x - 1.5 + 1.0 * k, 2.86, 1.44), rot=(math.pi, 0.0, 0.0),
                           scale=(1.0, 1.0, 0.35))
            # goods on the counter
            for k in range(5):
                ox = base_x - 1.5 + 0.75 * k
                col = (0.80, 0.36, 0.22) if (k + stall) % 3 == 0 else (0.86, 0.72, 0.30) if (k + stall) % 3 == 1 else (0.36, 0.62, 0.34)
                part.place(make_sphere(0.16, seg=7, rings=4, color=col), offset=(ox, 1.22, 0.45))
                part.place(make_box((0.42, 0.10, 0.34), color=timber_dark), offset=(ox, 1.10, 0.45))
            for k in range(2):
                part.place(make_cyl(0.26, 0.24, 0.62, seg=9, color=timber_dark),
                           offset=(base_x - 1.2 + 2.4 * k, 0.0, -1.6))
                part.place(make_cyl(0.28, 0.28, 0.06, seg=9, color=iron), offset=(base_x - 1.2 + 2.4 * k, 0.60, -1.6))
            part.place(make_box((0.72, 0.60, 0.62), color=shade(timber, 0.86)),
                       offset=(base_x + 1.3, 1.36, -0.55))
            part.place(make_sphere(0.13, seg=7, rings=4, color=glow, emissive=1.0),
                       offset=(base_x, 2.78, 1.60))
        # central sign post with hanging crest
        part.place(make_cyl(0.11, 0.09, 3.6, seg=7, color=timber_dark), offset=(0.0, 0.0, 0.9))
        part.place(make_box((2.6, 0.12, 0.12), color=timber_dark), offset=(0.0, 3.34, 0.9))
        part.place(make_box((1.5, 0.74, 0.08), color=(0.30, 0.52, 0.28)), offset=(0.0, 2.85, 1.0))
        part.place(make_gem(0.22, 0.44, gold, emissive=0.6, seg=6), offset=(0.0, 2.85, 1.10))
        part.place(make_cone(0.30, 0.46, seg=6, color=tile_red), offset=(0.0, 4.02, 0.9))
    elif bid == "town_forge":
        # stone forge with a tall chimney, glowing furnace, anvil and tools
        part.place(make_box((6.4, 3.0, 5.2), color=stone_dark), offset=(0.0, 1.5, 0.0))
        part.place(make_box((6.8, 0.4, 5.6), color=stone), offset=(0.0, 0.2, 0.0))
        part.place(make_box((6.6, 0.3, 5.4), color=stone_light), offset=(0.0, 3.1, 0.0))
        # lean-to roof over the open smithy bay
        part.place(make_box((7.2, 0.20, 3.2), color=iron), offset=(0.0, 3.55, 3.6), rot=(0.42, 0.0, 0.0))
        for s in (-1.0, 1.0):
            part.place(make_cyl(0.14, 0.12, 3.3, seg=7, color=timber_dark), offset=(s * 3.1, 0.0, 4.7))
        # furnace mouth on the front wall
        part.place(make_box((2.2, 1.9, 0.5), color=(0.16, 0.14, 0.14)), offset=(-1.6, 1.55, 2.75))
        part.place(make_box((1.5, 1.3, 0.14), color=(1.0, 0.52, 0.18), emissive=1.0), offset=(-1.6, 1.35, 2.96))
        part.place(make_sphere(0.42, seg=8, rings=5, color=(1.0, 0.72, 0.28), emissive=1.1),
                   offset=(-1.6, 1.10, 3.02), scale=(1.0, 0.7, 0.6))
        part.place(make_box((2.6, 0.34, 0.7), color=stone), offset=(-1.6, 2.62, 2.92))
        # chimney with cap and ember ring
        part.place(make_cyl(0.62, 0.50, 4.4, seg=9, color=stone), offset=(1.9, 3.1, -1.0))
        part.place(make_box((1.5, 0.26, 1.5), color=stone_light), offset=(1.9, 7.48, -1.0))
        part.place(make_sphere(0.36, seg=7, rings=4, color=(1.0, 0.46, 0.16), emissive=0.9),
                   offset=(1.9, 7.86, -1.0))
        # anvil on a stump outside the bay
        part.place(make_cyl(0.44, 0.38, 0.70, seg=9, color=shade(timber, 0.8)), offset=(2.6, 0.0, 4.9))
        part.place(make_box((0.90, 0.26, 0.36), color=iron), offset=(2.6, 0.83, 4.9))
        part.place(make_box((0.34, 0.28, 0.30), color=iron), offset=(2.6, 0.70, 4.9))
        part.place(make_cone(0.20, 0.42, seg=4, color=iron), offset=(3.18, 0.83, 4.9),
                   rot=(0.0, 0.0, -math.pi * 0.5), scale=(1.0, 1.0, 0.38))
        # tool rack and quench trough
        part.place(make_cyl(0.07, 0.06, 2.3, seg=6, color=timber), offset=(-3.0, 0.0, 4.6))
        part.place(make_box((0.12, 0.12, 2.0), color=timber), offset=(-3.0, 2.05, 3.7))
        for k in range(3):
            part.place(make_cyl(0.035, 0.030, 0.85, seg=5, color=timber_dark),
                       offset=(-3.0, 1.55, 3.1 + 0.6 * k))
            part.place(make_box((0.30, 0.26, 0.06), color=iron),
                       offset=(-3.0, 2.30, 3.1 + 0.6 * k))
        part.place(make_box((1.8, 0.70, 0.9), color=timber), offset=(-1.9, 0.45, 5.3))
        part.place(make_box((1.56, 0.10, 0.70), color=(0.24, 0.46, 0.56), emissive=0.15),
                   offset=(-1.9, 0.74, 5.3))
        # side window and forge sign
        part.place(make_box((0.10, 1.2, 1.2), color=glow, emissive=0.5), offset=(3.22, 2.0, 0.6))
        part.place(make_box((1.9, 0.72, 0.08), color=timber_dark), offset=(0.2, 3.55, 2.84))
        part.place(make_box((1.5, 0.36, 0.10), color=(1.0, 0.66, 0.24), emissive=0.7), offset=(0.2, 3.55, 2.90))
    elif bid == "town_workshop":
        # timber garage with a ribbed roller door, hoist beam and fuel tank
        part.place(make_box((6.0, 3.4, 5.0), color=timber), offset=(0.0, 1.7, 0.0))
        _frame(part, 6.0, 3.4, 5.0, 0.34, timber_dark)
        part.place(make_box((6.5, 0.26, 5.5), color=stone_dark), offset=(0.0, 3.52, 0.0))
        part.place(make_box((6.7, 0.18, 5.7), color=tile_blue), offset=(0.0, 3.72, 0.0), rot=(0.06, 0.0, 0.0))
        # roller door opening with horizontal slats
        part.place(make_box((3.2, 0.10, 0.12), color=iron), offset=(0.0, 3.16, 2.55))
        for k in range(6):
            part.place(make_box((3.0, 0.36, 0.07), color=shade(iron, 0.86 + 0.06 * (k % 2))),
                       offset=(0.0, 0.18 + 0.38 * k, 2.53 - 0.012 * k))
        part.place(make_box((0.10, 2.5, 0.14), color=timber_dark), offset=(-1.6, 1.25, 2.55))
        part.place(make_box((0.10, 2.5, 0.14), color=timber_dark), offset=(1.6, 1.25, 2.55))
        # hoist beam + pulley + hanging crate hook
        part.place(make_box((0.26, 0.26, 2.8), color=timber_dark), offset=(0.0, 3.86, 3.6))
        part.place(make_cyl(0.055, 0.055, 0.7, seg=6, color=iron), offset=(0.0, 3.5, 4.7))
        part.place(make_cyl(0.26, 0.26, 0.12, seg=10, color=iron), offset=(0.0, 3.24, 4.7),
                   rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_cyl(0.03, 0.03, 1.35, seg=5, color=timber_dark), offset=(0.0, 1.92, 4.7))
        part.place(make_box((0.90, 0.10, 0.10), color=iron), offset=(0.0, 1.88, 4.7))
        for s in (-1.0, 1.0):
            part.place(make_cone(0.10, 0.30, seg=5, color=iron), offset=(s * 0.40, 1.98, 4.7),
                       rot=(0.0, 0.0, s * 2.5))
        part.place(make_box((0.86, 0.62, 0.70), color=shade(timber, 0.82)), offset=(0.0, 1.20, 4.7))
        # fuel tank with hose and gauge
        part.place(make_cyl(0.62, 0.62, 1.9, seg=11, color=(0.34, 0.52, 0.46)), offset=(4.3, 0.62, -0.4),
                   rot=(0.0, 0.0, math.pi * 0.5))
        for k in (-1.0, 1.0):
            part.place(make_cyl(0.66, 0.66, 0.10, seg=11, color=iron), offset=(4.3 + 0.7 * k, 0.62, -0.4),
                       rot=(0.0, 0.0, math.pi * 0.5))
            part.place(make_box((0.20, 0.66, 1.10), color=iron), offset=(4.3 + 0.7 * k, 0.0, -0.4))
        part.place(make_sphere(0.20, seg=8, rings=5, color=glow, emissive=0.8), offset=(5.24, 0.62, -0.4))
        part.place(make_cyl(0.045, 0.04, 1.4, seg=6, color=(0.20, 0.20, 0.22)), offset=(4.9, 0.95, 0.3),
                   rot=(0.6, 0.0, -0.3))
        # workbench and engine block outside
        part.place(make_box((1.8, 0.14, 0.8), color=timber_dark), offset=(-3.8, 0.98, 1.2))
        for sx in (-0.75, 0.75):
            for sz in (-0.3, 0.3):
                part.place(make_box((0.12, 0.92, 0.12), color=timber), offset=(-3.8 + sx, 0.46, 1.2 + sz))
        part.place(make_box((0.9, 0.62, 0.7), color=(0.42, 0.44, 0.48)), offset=(-3.8, 1.36, 1.2))
        part.place(make_cyl(0.14, 0.14, 0.46, seg=8, color=gold), offset=(-4.10, 1.62, 1.2))
        part.place(make_cyl(0.14, 0.14, 0.46, seg=8, color=gold), offset=(-3.50, 1.62, 1.2))
        part.place(make_box((0.8, 0.34, 0.7), color=(0.56, 0.44, 0.30)), offset=(-3.8, 0.17, 2.6))
        part.place(make_cyl(0.24, 0.24, 0.2, seg=9, color=iron), offset=(-4.2, 0.40, 2.62),
                   rot=(0.0, 0.0, math.pi * 0.5))
        # window with warm light + sign plaque
        part.place(make_box((0.10, 1.0, 1.2), color=glow, emissive=0.5), offset=(3.04, 2.2, 0.9))
        part.place(make_box((0.12, 0.18, 1.5), color=timber_dark), offset=(3.02, 2.84, 0.9))
        part.place(make_box((1.8, 0.70, 0.08), color=tile_blue), offset=(0.0, 4.02, 2.58))
        part.place(make_cyl(0.20, 0.20, 0.10, seg=9, color=gold, emissive=0.4), offset=(0.0, 4.32, 2.62),
                   rot=(math.pi * 0.5, 0.0, 0.0))
    elif bid == "town_archive":
        # domed rotunda with columns, a roof telescope and tall arched windows
        part.place(make_cyl(3.4, 3.2, 0.50, seg=14, color=stone_dark), offset=(0.0, 0.0, 0.0))
        part.place(make_cyl(2.9, 2.7, 3.3, seg=14, color=plaster), offset=(0.0, 0.50, 0.0))
        part.place(make_cyl(3.15, 3.05, 0.34, seg=14, color=stone_light), offset=(0.0, 3.80, 0.0))
        # dome
        part.place(make_sphere(2.9, seg=14, rings=8, color=tile_blue), offset=(0.0, 4.10, 0.0),
                   scale=(1.0, 0.72, 1.0))
        part.place(make_cyl(0.34, 0.28, 0.70, seg=8, color=stone_light), offset=(0.0, 6.04, 0.0))
        part.place(make_cone(0.40, 0.54, seg=8, color=gold), offset=(0.0, 6.74, 0.0))
        part.place(make_gem(0.16, 0.36, (0.62, 0.86, 1.0), emissive=0.8, seg=6), offset=(0.0, 7.42, 0.0))
        # telescope angled from the dome
        part.place(make_cyl(0.16, 0.12, 2.2, seg=9, color=gold), offset=(1.2, 5.42, 0.6),
                   rot=(0.55, 0.0, -0.85))
        part.place(make_cyl(0.21, 0.19, 0.34, seg=9, color=timber_dark), offset=(2.46, 6.24, 1.52),
                   rot=(0.55, 0.0, -0.85))
        part.place(make_box((0.4, 0.3, 0.4), color=iron), offset=(1.05, 5.30, 0.52))
        # ring of columns and tall windows around the drum
        for k in range(8):
            a = k / 8.0 * math.tau + 0.39
            cx, cz = math.cos(a) * 3.25, math.sin(a) * 3.25
            part.place(make_cyl(0.22, 0.19, 3.5, seg=8, color=stone_light), offset=(cx, 0.50, cz))
            part.place(make_box((0.62, 0.20, 0.62), color=stone), offset=(cx, 0.50, cz))
            part.place(make_box((0.62, 0.22, 0.62), color=stone), offset=(cx, 3.82, cz))
        for k in range(4):
            a = k / 4.0 * math.tau + 0.39 + math.tau / 8.0
            part.place(make_box((0.60, 1.80, 0.10), color=glow, emissive=0.45),
                       offset=(math.cos(a) * 2.78, 2.10, math.sin(a) * 2.78), rot=(0.0, -a + math.pi * 0.5, 0.0))
        # entrance with steps, door and archive banner
        part.place(make_box((1.85, 5.2, 0.24), color=stone_light), offset=(0.0, 0.5, 2.4))
        part.place(make_box((3.6, 0.7, 0.6), color=stone), offset=(0.0, 0.0, 3.3))
        part.place(make_box((3.0, 0.5, 0.4), color=stone_light), offset=(0.0, 0.6, 3.1))
        part.place(make_box((1.5, 2.5, 0.12), color=timber_dark), offset=(0.0, 2.1, 3.42))
        part.place(make_box((0.10, 2.4, 0.16), color=gold), offset=(0.0, 2.1, 3.46))
        part.place(make_box((2.6, 0.10, 2.2), color=timber_dark), offset=(0.0, 3.78, 3.5), rot=(0.16, 0.0, 0.0))
        # bookshelf and reading lectern out front
        part.place(make_box((1.0, 1.3, 0.36), color=timber), offset=(-2.2, 0.85, 3.5))
        for k in range(4):
            part.place(make_box((0.80, 0.20, 0.05), color=(0.66, 0.30, 0.24) if k % 2 else (0.28, 0.42, 0.62)),
                       offset=(-2.2, 0.42 + 0.30 * k, 3.70))
        part.place(make_cyl(0.09, 0.07, 1.2, seg=6, color=timber_dark), offset=(2.3, 0.0, 3.6))
        part.place(make_box((0.8, 0.10, 0.55), color=timber), offset=(2.3, 1.24, 3.6), rot=(-0.45, 0.0, 0.0))
        part.place(make_box((0.62, 0.08, 0.46), color=plaster, emissive=0.2), offset=(2.3, 1.36, 3.62), rot=(-0.45, 0.0, 0.0))
        part.place(make_sphere(0.22, seg=8, rings=5, color=glow, emissive=0.9), offset=(2.3, 1.54, 3.78))
    elif bid == "town_house_a":
        # tall two-storey timber-and-plaster cottage with dormer and chimney
        part.place(make_box((5.2, 4.4, 4.4), color=plaster), offset=(0.0, 2.2, 0.0))
        _frame(part, 5.2, 4.4, 4.4, 0.30, timber)
        part.place(make_box((5.4, 0.26, 4.6), color=stone), offset=(0.0, 2.25, 0.0))
        part.place(make_box((5.6, 0.30, 4.8), color=stone_dark), offset=(0.0, 0.15, 0.0))
        for k in range(2):
            for s in (-1.0, 1.0):
                part.place(make_box((1.0, 1.1, 0.08), color=glow, emissive=0.4),
                           offset=(s * 1.25, 1.15 + 2.0 * k, 2.22))
                part.place(make_box((1.24, 0.14, 0.14), color=timber_dark), offset=(s * 1.25, 1.78 + 2.0 * k, 2.24))
        # steep roof with tiles and front cross gable
        part.place(make_cone(4.4, 2.9, seg=4, color=tile_red), offset=(0.0, 4.4, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0), scale=(1.0, 1.0, 0.88))
        part.place(make_box((2.4, 2.0, 2.2), color=plaster), offset=(0.0, 4.6, 1.25))
        part.place(make_cone(1.9, 1.5, seg=4, color=tile_red), offset=(0.0, 5.5, 1.25),
                   rot=(0.0, math.pi * 0.25, 0.0), scale=(1.0, 1.0, 0.5))
        part.place(make_box((0.8, 0.8, 0.08), color=glow, emissive=0.4), offset=(0.0, 5.0, 2.37))
        # door with step and porch lamp
        part.place(make_box((0.95, 1.9, 0.12), color=timber_dark), offset=(0.0, 1.10, 2.25))
        part.place(make_box((1.2, 0.18, 0.5), color=stone), offset=(0.0, 0.10, 2.45))
        part.place(make_sphere(0.11, seg=7, rings=4, color=glow, emissive=0.9), offset=(0.78, 2.05, 2.30))
        # chimney
        part.place(make_box((0.7, 2.2, 0.7), color=stone), offset=(1.85, 5.0, -0.9))
        part.place(make_box((0.9, 0.20, 0.9), color=stone_dark), offset=(1.85, 6.18, -0.9))
        # flower boxes
        for s in (-1.0, 1.0):
            part.place(make_box((1.14, 0.18, 0.26), color=timber), offset=(s * 1.25, 0.55, 2.32))
            for k in range(3):
                part.place(make_sphere(0.10, seg=6, rings=4, color=(0.86, 0.42, 0.50) if k % 2 else (0.94, 0.80, 0.36)),
                           offset=(s * (0.96 + 0.29 * k), 0.72, 2.36))
    elif bid == "town_house_b":
        # long low stone cottage with thatch hip roof, arched door and porch
        part.place(make_box((6.6, 2.6, 4.0), color=stone), offset=(0.0, 1.3, 0.0))
        for k in range(4):
            part.place(make_box((0.96, 0.36, 0.10), color=shade(stone_light, 0.94 + 0.08 * (k % 2))),
                       offset=(-2.3 + 1.5 * k, 2.05, 2.02))
        part.place(make_box((6.9, 0.28, 4.3), color=stone_dark), offset=(0.0, 0.14, 0.0))
        # thatch hip roof (layered cones)
        part.place(make_cone(4.6, 2.3, seg=4, color=thatch), offset=(0.0, 2.6, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0), scale=(1.0, 1.0, 0.66))
        part.place(make_cone(3.4, 1.2, seg=4, color=shade(thatch, 0.86)), offset=(0.0, 3.86, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0), scale=(1.0, 1.0, 0.66))
        part.place(make_cyl(0.05, 0.04, 0.9, seg=5, color=timber_dark), offset=(-2.2, 4.95, 0.0))
        # arched doorway (stacked blocks) and porch
        for k, wid in enumerate((1.2, 1.0, 0.7)):
            part.place(make_box((wid, 0.62, 0.14), color=timber_dark), offset=(1.6, 1.9 + 0.60 * k, 2.06))
        part.place(make_box((1.2, 1.3, 0.14), color=timber_dark), offset=(1.6, 0.65, 2.06))
        for s in (-1.0, 1.0):
            part.place(make_cyl(0.08, 0.07, 2.2, seg=6, color=timber), offset=(1.6 + s * 0.86, 0.0, 2.62))
        part.place(make_box((2.3, 0.12, 1.0), color=tile_green), offset=(1.6, 2.26, 2.55), rot=(0.2, 0.0, 0.0))
        # rounded windows with shutters
        for k in range(2):
            x = -2.2 + 1.45 * k
            part.place(make_box((0.74, 0.86, 0.08), color=glow, emissive=0.4), offset=(x, 1.45, 2.02))
            for s in (-1.0, 1.0):
                part.place(make_box((0.22, 0.94, 0.06), color=tile_green), offset=(x + s * 0.52, 1.45, 2.06))
            part.place(make_box((1.02, 0.12, 0.14), color=stone_light), offset=(x, 1.94, 2.04))
        # woodpile and water barrel beside the door
        for k in range(3):
            for j in range(2 - k):
                part.place(make_cyl(0.13, 0.13, 0.8, seg=7, color=shade(timber, 0.92 + 0.08 * (k % 2))),
                           offset=(-3.5 + 0.26 * j + 0.13 * k, 0.13, 2.5 + 0.13 * k),
                           rot=(math.pi * 0.5, 0.0, 0.0))
        part.place(make_cyl(0.34, 0.30, 0.78, seg=10, color=timber), offset=(3.2, 0.0, 2.5))
        for y in (0.18, 0.60):
            part.place(make_cyl(0.36, 0.36, 0.07, seg=10, color=iron), offset=(3.2, y, 2.5))
        part.place(make_box((0.6, 0.6, 0.5), color=stone), offset=(-2.9, 0.2, -2.2))
    elif bid == "town_stable":
        # open three-bay timber stable with hay loft, trough, cart wheel and vane
        for sx in (-3.0, -1.0, 1.0, 3.0):
            for sz in (-2.0, 2.0):
                part.place(make_box((0.24, 2.9, 0.24), color=timber), offset=(sx, 1.45, sz))
        for k in range(3):
            x = -2.0 + 2.0 * k
            part.place(make_box((0.16, 2.6, 0.16), color=timber_dark), offset=(x, 1.3, -2.0))
            part.place(make_box((1.76, 0.16, 0.16), color=timber_dark), offset=(x, 1.4, 2.0))
        # long asymmetric roof
        part.place(make_box((7.0, 0.18, 4.8), color=tile_green), offset=(0.0, 3.12, -0.2), rot=(0.24, 0.0, 0.0))
        part.place(make_box((7.2, 0.14, 0.3), color=timber_dark), offset=(0.0, 3.60, -2.2))
        part.place(make_box((6.6, 0.16, 2.0), color=thatch), offset=(0.0, 3.74, -0.6), rot=(0.24, 0.0, 0.0))
        # hay loft front and ladder
        part.place(make_box((2.6, 1.2, 0.16), color=timber), offset=(0.0, 3.9, 1.2))
        part.place(make_box((2.2, 0.9, 0.10), color=(0.10, 0.10, 0.10)), offset=(0.0, 3.9, 1.30))
        for k in range(5):
            part.place(make_box((0.50, 0.10, 0.08), color=(0.86, 0.72, 0.32)), offset=(-1.0 + 0.5 * k, 3.3 + 0.06 * (k % 2), 1.44))
        for s in (-1.0, 1.0):
            part.place(make_cyl(0.05, 0.05, 2.4, seg=5, color=timber_dark), offset=(1.5 + s * 0.22, 0.0, 2.6), rot=(-0.35, 0.0, 0.0))
        for k in range(6):
            part.place(make_box((0.60, 0.06, 0.08), color=timber), offset=(1.5, 0.3 + 0.34 * k, 2.88 - 0.11 * k))
        # stall barriers, hay bales feed and water trough
        for k in range(2):
            x = -2.0 + 2.0 * k
            part.place(make_box((0.10, 0.10, 3.9), color=timber_dark), offset=(x, 1.15, 0.0))
            part.place(make_box((0.10, 1.15, 0.10), color=timber), offset=(x, 0.58, 0.0))
        part.place(make_box((2.6, 0.80, 0.80), color=(0.80, 0.68, 0.34)), offset=(-2.0, 0.40, -2.6))
        part.place(make_box((2.8, 0.10, 0.96), color=timber_dark), offset=(-2.0, 0.82, -2.6))
        part.place(make_box((1.8, 0.10, 0.80), color=(0.86, 0.74, 0.38)), offset=(2.4, 1.15, -2.2), rot=(0.0, 0.2, 0.0))
        part.place(make_box((2.4, 0.50, 0.9), color=timber_dark), offset=(0.0, 0.25, 3.0))
        part.place(make_box((2.16, 0.08, 0.68), color=(0.24, 0.46, 0.56), emissive=0.12), offset=(0.0, 0.50, 3.0))
        # cart wheel leaning on the back wall and a weather vane
        part.place(make_cyl(0.62, 0.62, 0.12, seg=14, color=timber_dark), offset=(3.4, 0.62, -1.0),
                   rot=(0.0, 0.0, math.pi * 0.5))
        part.place(make_cyl(0.14, 0.14, 0.18, seg=8, color=iron), offset=(3.5, 0.62, -1.0),
                   rot=(0.0, 0.0, math.pi * 0.5))
        for k in range(6):
            a = k / 6.0 * math.tau
            part.place(make_box((0.07, 0.06, 1.18), color=timber),
                       offset=(3.42, 0.62 + math.cos(a) * 0.0, -1.0), rot=(a, 0.0, 0.0))
        part.place(make_cyl(0.04, 0.03, 1.1, seg=5, color=iron), offset=(0.0, 4.62, 0.0))
        part.place(make_box((0.06, 0.34, 0.82), color=gold, emissive=0.3), offset=(0.0, 5.62, 0.0))
        part.place(make_cone(0.16, 0.34, seg=4, color=gold, emissive=0.3), offset=(0.0, 5.62, 0.62),
                   rot=(-math.pi * 0.5, 0.0, 0.0))
        part.place(make_box((0.24, 0.18, 0.24), color=iron), offset=(0.0, 5.50, -0.2))
    else:
        # Fallback never expected: plain shed so the file is still a valid model.
        part.place(make_box((4.0, 3.0, 4.0), color=stone), offset=(0.0, 1.5, 0.0))
        part.place(make_cone(3.4, 1.8, seg=4, color=tile_red), offset=(0.0, 3.0, 0.0),
                   rot=(0.0, math.pi * 0.25, 0.0))
        part.place(make_box((1.0, 1.9, 0.1), color=timber_dark), offset=(0.0, 1.0, 2.02))
    return [part]


def make_octagon_clock(part, x, y, z):
    """Round clock face mounted on the hall tower."""
    stone_light = hex_rgb("#b0aa9c")
    iron = hex_rgb("#3a3c42")
    gold = hex_rgb("#d8ac50")
    part.place(make_cyl(0.95, 0.95, 0.26, seg=14, color=stone_light), offset=(x, y - 0.13, z),
               rot=(math.pi * 0.5, 0.0, 0.0))
    part.place(make_cyl(0.78, 0.78, 0.06, seg=14, color=(0.94, 0.90, 0.78), emissive=0.2),
               offset=(x, y - 0.13, z + 0.16), rot=(math.pi * 0.5, 0.0, 0.0))
    part.place(make_box((0.07, 0.52, 0.05), color=iron), offset=(x, y + 0.08, z + 0.22))
    part.place(make_box((0.36, 0.07, 0.05), color=iron), offset=(x + 0.13, y - 0.10, z + 0.23))
    part.place(make_sphere(0.10, seg=7, rings=4, color=gold), offset=(x, y - 0.10, z + 0.26))

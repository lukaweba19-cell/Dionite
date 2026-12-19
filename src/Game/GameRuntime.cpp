// ============================================================================
// Dionite — GameRuntime implementation.
//
// Owns one full play session: boots a campaign (or continues a save), builds a
// procedural dungeon for the current region/stage, spawns enemies and a boss,
// runs combat / loot / quests / progression / endgame every tick, and finally
// flattens the world into the pure-C snapshot consumed by the platform
// renderer (Swift + Metal on iOS).
// ============================================================================
#include "Game/GameRuntime.h"

#include <filesystem>

#include "Progression/Skills/SkillLibrary.h"
#include "Core/Content/CatalogData.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <fstream>
#include <functional>

using json = nlohmann::json;

namespace dionite::game {
namespace {

// ---------------------------------------------------------------------------
// Colour helpers — DIInstance::rgba is byte-order R,G,B,A in memory.
// ---------------------------------------------------------------------------
constexpr uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xFF000000u;
}
constexpr uint8_t ch(uint32_t c, int i) { return (uint8_t)((c >> (i * 8)) & 0xFFu); }
constexpr uint32_t withAlpha(uint32_t c, uint8_t a) {
    return (c & 0x00FFFFFFu) | ((uint32_t)a << 24);
}
uint32_t shade(uint32_t c, float k) {
    auto cl = [](float v) { return (uint8_t)std::max(0.f, std::min(255.f, v)); };
    return rgb(cl(ch(c, 0) * k), cl(ch(c, 1) * k), cl(ch(c, 2) * k));
}
void unpackRgb(uint32_t c, float out[3]) {
    out[0] = ch(c, 0) / 255.f;
    out[1] = ch(c, 1) / 255.f;
    out[2] = ch(c, 2) / 255.f;
}
// "#rrggbb" -> packed rgb (alpha 0xFF)
uint32_t parseHex(const std::string& s, uint32_t fallback = 0xFFFFFFFFu) {
    if (s.size() < 7 || s[0] != '#') return fallback;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    };
    uint32_t r = (uint32_t)(nib(s[1]) * 16 + nib(s[2]));
    uint32_t g = (uint32_t)(nib(s[3]) * 16 + nib(s[4]));
    uint32_t b = (uint32_t)(nib(s[5]) * 16 + nib(s[6]));
    return rgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

uint64_t weatherMix(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
float weather01(uint64_t v) {
    return (float)((weatherMix(v) >> 11) * (1.0 / 9007199254740992.0));
}

DIInstance mkInst(float x, float y, float z, float rotY,
                  float sx, float sy, float sz,
                  uint32_t rgba, float emissive, uint32_t mesh, uint32_t flags,
                  float phase = 0.f, uint32_t tex = 0u,
                  float slopeU = 0.f, float slopeV = 0.f, float slopeUV = 0.f) {
    DIInstance in{};
    in.x = x; in.y = y; in.z = z;
    in.rotY = rotY;
    in.sx = sx; in.sy = sy; in.sz = sz;
    in.emissive = emissive;
    in.rgba = rgba;
    in.mesh = mesh;
    in.flags = flags;
    in.phase = phase;
    in.pad0 = tex;
    in.pad1 = slopeU; in.pad2 = slopeV; in.pad3 = slopeUV;
    return in;
}

// -- Surface textures (assets/art, bound by GameRenderer) --------------------
// Only ground and wall surfaces are textured. Characters, mobs, props, tools,
// pickups and effects are untextured 3D primitives built in code below.
constexpr uint32_t kTexGroundVerdant = 0u;
constexpr uint32_t kTexWallStone = 5u;

uint32_t groundTexForRegion(int region) {
    return kTexGroundVerdant + (uint32_t)std::max(0, std::min(4, region));
}

uint32_t groundTexForBiome(const std::string& biomeId) {
    if (biomeId == "ashen_wastes" || biomeId == "shattered_isles") return 1u;
    if (biomeId == "sunken_crypts" || biomeId == "misty_marshes" ||
        biomeId == "crystal_caverns") return 2u;
    if (biomeId == "frozen_spire") return 3u;
    if (biomeId == "sky_citadel") return 4u;
    return kTexGroundVerdant;
}

DIInstance mkSoftShadow(float x, float y, float z, float width, float depth,
                        uint8_t alpha = 110) {
    return mkInst(x, y, z, 0.f, width, 1.f, depth,
                  withAlpha(rgb(0, 0, 0), alpha), 0.f,
                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC);
}

// ---------------------------------------------------------------------------
// 3D world builders.
// Every character, mob, tool, prop and pickup is assembled from real 3D
// primitives (box / capsule / sphere / cone / cylinder). The runtime never
// emits DI_MESH_SPRITE or DI_FLAG_BILLBOARD instances; the only flat quads
// left are ground surfaces and soft ground decals (shadows / rune rings).
// ---------------------------------------------------------------------------
struct FigurePalette {
    uint32_t skin = 0;
    uint32_t cloth = 0;
    uint32_t clothDark = 0;
    uint32_t trim = 0;
    uint32_t metal = 0;
    uint32_t glow = 0;
    bool cloak = false;
    bool horns = false;
    bool quadruped = false;
    bool bulk = false;
};

/// Push one primitive at a local (yaw-rotated) offset from an anchor point.
void pushPart(std::vector<DIInstance>& out, float x, float y, float z, float yaw,
              float lx, float ly, float lz, float sx, float sy, float sz,
              uint32_t rgba, float emissive, uint32_t mesh,
              uint32_t flags = 0u) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    out.push_back(mkInst(x + lx * c + lz * s, y + ly, z - lx * s + lz * c,
                         yaw, sx, sy, sz, rgba, emissive, mesh, flags));
}

// ---------------------------------------------------------------------------
// Model-backed rendering helpers.
// Every content entity resolves to a generated model part mesh (mesh id
// DI_MODEL_MESH_BASE + index in the registry). Characters are articulated by
// placing each model part at its rig pivot with the walk/attack/cast/swing
// offsets; the primitive builders below stay as a documented fallback for
// models that are not present (boot fails before that can happen for content).
// ---------------------------------------------------------------------------
int modelMeshId(const models::Registry* reg, const std::string& modelId, const char* role) {
    return reg ? reg->meshIdFor(modelId, role) : -1;
}

float distXZ(const math::Vec3& a, const math::Vec3& b) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

void pushModelMesh(std::vector<DIInstance>& out, int meshId,
                   float x, float y, float z, float yaw,
                   float sx, float sy, float sz, float emissiveAdd = 0.f,
                   uint32_t tint = 0xFFFFFFFFu, float phase = 0.f) {
    if (meshId < models::kMeshBase) return;
    out.push_back(mkInst(x, y, z, yaw, sx, sy, sz, tint, emissiveAdd,
                         (uint32_t)meshId, 0u, phase));
}

void pushModelLocal(std::vector<DIInstance>& out, int meshId,
                    float x, float y, float z, float yaw,
                    float lx, float ly, float lz,
                    float sx, float sy, float sz, float emissiveAdd = 0.f,
                    uint32_t tint = 0xFFFFFFFFu, float phase = 0.f) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    pushModelMesh(out, meshId, x + lx * c + lz * s, y + ly, z - lx * s + lz * c,
                  yaw, sx, sy, sz, emissiveAdd, tint, phase);
}

// Emits a model-backed humanoid or beast figure. Returns false when the
// model or one of its rig parts is absent so the caller can use the fallback.
bool pushFigureModel(std::vector<DIInstance>& out, const models::Registry* reg,
                     const math::Vec3& pos, float yaw, float scale,
                     float walkPhase, float walkBlend, float attack, float cast,
                     float swing, bool quadruped, const std::string& modelId,
                     const std::string& heldId, float flash) {
    if (!reg || modelId.empty()) return false;
    const float s = scale;
    const float stride = std::sin(walkPhase) * walkBlend;
    const float bob = std::fabs(std::sin(walkPhase)) * 0.045f * s * walkBlend;
    const float x = pos.x, y = pos.y, z = pos.z;
    if (quadruped) {
        const int torso = modelMeshId(reg, modelId, "torso");
        const int head = modelMeshId(reg, modelId, "head");
        const int legL = modelMeshId(reg, modelId, "leg_l");
        const int legR = modelMeshId(reg, modelId, "leg_r");
        const int legBL = modelMeshId(reg, modelId, "leg_bl");
        const int legBR = modelMeshId(reg, modelId, "leg_br");
        if (torso < 0 || head < 0 || legL < 0 || legR < 0 || legBL < 0 || legBR < 0) {
            return false;
        }
        pushModelLocal(out, torso, x, y, z, yaw, 0.f, 0.74f * s + bob, 0.f,
                       s, s, s, flash);
        pushModelLocal(out, head, x, y, z, yaw, 0.f, 0.86f * s + bob, 0.52f * s,
                       s, s, s, flash);
        const int legs[4] = { legL, legR, legBL, legBR };
        const float legX[4] = { -0.20f, 0.20f, -0.20f, 0.20f };
        const float legZ[4] = { 0.34f, 0.34f, -0.36f, -0.36f };
        const float sign[4] = { 1.f, -1.f, -1.f, 1.f };
        for (int i = 0; i < 4; ++i) {
            const float off = stride * 0.16f * sign[i];
            const float lift = std::max(0.f, std::sin(walkPhase +
                (sign[i] > 0.f ? 0.f : 3.14159f))) * 0.10f * walkBlend;
            pushModelLocal(out, legs[i], x, y, z, yaw, legX[i] * s, 0.52f * s + lift,
                           (legZ[i] + off) * s, s, s, s, flash);
        }
        if (attack > 0.f) {
            pushPart(out, x, y + bob, z, yaw, 0.f, 0.92f * s, 0.92f * s + attack * 0.25f * s,
                     0.30f * s, 0.30f * s, 0.30f * s, rgb(255, 120, 220), 0.8f,
                     DI_MESH_SPHERE, DI_FLAG_UNLIT);
        }
        return true;
    }
    const int torso = modelMeshId(reg, modelId, "torso");
    const int head = modelMeshId(reg, modelId, "head");
    const int armL = modelMeshId(reg, modelId, "arm_l");
    const int armR = modelMeshId(reg, modelId, "arm_r");
    const int legL = modelMeshId(reg, modelId, "leg_l");
    const int legR = modelMeshId(reg, modelId, "leg_r");
    if (torso < 0 || head < 0 || armL < 0 || armR < 0 || legL < 0 || legR < 0) {
        return false;
    }
    const float legFwd[2] = { stride * 0.20f * s, -stride * 0.20f * s };
    const float legLift[2] = { std::max(0.f, stride) * 0.12f * s,
                               std::max(0.f, -stride) * 0.12f * s };
    pushModelLocal(out, legL, x, y, z, yaw, -0.17f * s, 0.80f * s + legLift[0],
                   legFwd[0], s, s, s, flash);
    pushModelLocal(out, legR, x, y, z, yaw, 0.17f * s, 0.80f * s + legLift[1],
                   legFwd[1], s, s, s, flash);
    pushModelLocal(out, torso, x, y, z, yaw, 0.f, 0.74f * s + bob, 0.f,
                   s, s, s, flash);
    // Head leads the attack (small forward/down lean) and lifts slightly on a cast.
    const float headZ = attack * 0.05f * s + cast * 0.02f * s;
    const float headYOff = -attack * 0.025f * s + cast * 0.03f * s;
    pushModelLocal(out, head, x, y, z, yaw, 0.f, 1.36f * s + bob + headYOff, headZ,
                   s, s, s, flash);
    float handX = 0.f, handY = 0.f, handZ = 0.f;
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        const bool right = i == 1;
        float armZ = -stride * 0.18f * s * (side < 0.f ? 1.f : -1.f);
        float armY = 1.28f * s + bob;
        float armX = side * 0.42f * s;
        if (right) {
            // Kept small enough that the shoulder cap stays under the pauldron
            // (the rig translates parts; large offsets would open a seam).
            armZ += attack * 0.26f * s + swing * 0.32f * s;
            armY += attack * 0.16f * s;
            armX += attack * 0.06f * s;
        } else {
            armZ -= attack * 0.12f * s;
        }
        if (cast > 0.f) {
            armY += cast * 0.16f * s;
            armX += side * cast * 0.08f * s;
            armZ += cast * 0.16f * s;
        }
        if (right && swing > 0.f) armY += std::sin(swing * 3.14159f) * 0.22f * s;
        pushModelLocal(out, right ? armR : armL, x, y, z, yaw, armX, armY, armZ,
                       s, s, s, flash);
        if (right) {
            // Held items pivot at the palm (the wrist cuff ends near -0.60).
            handX = armX + 0.02f * s;
            handY = armY - 0.62f * s;
            handZ = armZ;
        }
    }
    if (cast > 0.f) {
        const float orb = 0.10f + 0.10f * cast;
        pushPart(out, x, y, z, yaw, 0.f, 1.16f * s + bob + cast * 0.22f * s, 0.48f * s,
                 orb * s, orb * s, orb * s, rgb(255, 176, 88), 0.06f,
                 DI_MESH_SPHERE, DI_FLAG_UNLIT);
    }
    if (!heldId.empty()) {
        const int held = modelMeshId(reg, heldId, "main");
        if (held >= 0) {
            pushModelLocal(out, held, x, y, z, yaw, handX, handY, handZ,
                           s * 0.92f, s * 0.92f, s * 0.92f, flash * 0.5f);
        }
    }
    return true;
}

void pushFigurePrimitive(std::vector<DIInstance>& out, const math::Vec3& pos, float yaw,
                         const FigurePalette& pal, float scale,
                         float walkPhase, float walkBlend, float attack, float cast,
                         float swing, int weaponKind, int toolFamily,
                         uint32_t weaponColor) {
    const float s = scale;
    const float stride = std::sin(walkPhase) * walkBlend;
    const float bob = std::fabs(std::sin(walkPhase)) * 0.045f * s * walkBlend;
    const float x = pos.x, y = pos.y, z = pos.z;

    if (pal.quadruped) {
        const float by = y + bob;
        pushPart(out, x, by, z, yaw, 0.f, 0.50f * s, -0.05f * s,
                 0.60f * s, 0.52f * s, 1.15f * s, pal.cloth, 0.f, DI_MESH_BOX);
        pushPart(out, x, by, z, yaw, 0.f, 0.84f * s, 0.55f * s,
                 0.46f * s, 0.42f * s, 0.50f * s, pal.skin, 0.f, DI_MESH_SPHERE);
        pushPart(out, x, by, z, yaw, 0.f, 0.80f * s, 0.86f * s,
                 0.22f * s, 0.20f * s, 0.28f * s, pal.clothDark, 0.f, DI_MESH_BOX);
        for (int i = 0; i < 2; ++i) {
            const float sd = i == 0 ? -1.f : 1.f;
            pushPart(out, x, by, z, yaw, sd * 0.17f * s, 1.02f * s, 0.50f * s,
                     0.12f * s, 0.30f * s, 0.12f * s, pal.clothDark, 0.f, DI_MESH_CONE);
            pushPart(out, x, by, z, yaw, sd * 0.10f * s, 0.88f * s, 0.82f * s,
                     0.07f * s, 0.07f * s, 0.07f * s, pal.glow, 0.8f,
                     DI_MESH_SPHERE, DI_FLAG_UNLIT);
        }
        const float legX[4] = { -0.22f, 0.22f, -0.22f, 0.22f };
        const float legZ[4] = { 0.38f, 0.38f, -0.42f, -0.42f };
        const float sign[4] = { 1.f, -1.f, -1.f, 1.f };
        for (int i = 0; i < 4; ++i) {
            const float off = stride * 0.22f * sign[i];
            const float lift = std::max(0.f, std::sin(walkPhase +
                (sign[i] > 0.f ? 0.f : 3.14159f))) * 0.10f * walkBlend;
            pushPart(out, x, y, z, yaw, legX[i] * s, lift, (legZ[i] + off) * s,
                     0.18f * s, 0.56f * s, 0.18f * s, pal.clothDark, 0.f,
                     DI_MESH_CAPSULE);
        }
        pushPart(out, x, by, z, yaw, 0.f, 0.72f * s, -0.72f * s,
                 0.16f * s, 0.55f * s, 0.16f * s, pal.clothDark, 0.f, DI_MESH_CONE);
        if (attack > 0.f) {
            pushPart(out, x, by, z, yaw, 0.f, 0.86f * s, 0.95f * s + attack * 0.25f * s,
                     0.30f * s, 0.30f * s, 0.30f * s, pal.glow, 0.8f,
                     DI_MESH_SPHERE, DI_FLAG_UNLIT);
        }
        (void)cast; (void)swing; (void)weaponKind; (void)toolFamily; (void)weaponColor;
        return;
    }

    const float width = pal.bulk ? 0.86f : 0.58f;
    const float depth = pal.bulk ? 0.46f : 0.34f;
    const float sx = pal.bulk ? 1.22f : 1.f;

    // legs: stride slides each leg fore/aft and lifts the advancing foot
    const float legFwd[2] = { stride * 0.20f * s, -stride * 0.20f * s };
    const float legLift[2] = { std::max(0.f, stride) * 0.12f * s,
                               std::max(0.f, -stride) * 0.12f * s };
    for (int i = 0; i < 2; ++i) {
        const float lx = (i == 0 ? -0.16f : 0.16f) * s * sx;
        pushPart(out, x, y, z, yaw, lx, legLift[i], legFwd[i],
                 0.23f * s, 0.80f * s, 0.23f * s, pal.clothDark, 0.f, DI_MESH_CAPSULE);
        pushPart(out, x, y, z, yaw, lx, legLift[i], legFwd[i] + 0.05f * s,
                 0.28f * s, 0.15f * s, 0.38f * s, pal.metal, 0.f, DI_MESH_BOX);
    }

    // torso, belt, chest emblem
    const float ty = 0.74f * s + bob;
    pushPart(out, x, y, z, yaw, 0.f, ty, 0.f,
             width * s, 0.62f * s, depth * s, pal.cloth, 0.f, DI_MESH_BOX);
    pushPart(out, x, y, z, yaw, 0.f, ty - 0.02f * s, 0.f,
             width * 1.06f * s, 0.13f * s, depth * 1.08f * s, pal.trim, 0.12f, DI_MESH_BOX);
    pushPart(out, x, y, z, yaw, 0.f, ty + 0.26f * s, depth * 0.5f * s + 0.02f * s,
             0.20f * s, 0.20f * s, 0.06f * s, pal.glow, 0.55f, DI_MESH_BOX);
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        pushPart(out, x, y, z, yaw, side * (width * 0.5f + 0.06f) * s, ty + 0.56f * s, 0.f,
                 0.30f * s, 0.24f * s, 0.32f * s, pal.trim, 0.15f, DI_MESH_SPHERE);
    }

    // head, eyes, hood / horns / crown
    const float headY = 1.56f * s + bob;
    pushPart(out, x, y, z, yaw, 0.f, headY, 0.f,
             0.38f * s, 0.40f * s, 0.38f * s, pal.skin, 0.f, DI_MESH_SPHERE);
    for (int i = 0; i < 2; ++i) {
        pushPart(out, x, y, z, yaw, (i == 0 ? -0.085f : 0.085f) * s,
                 headY + 0.03f * s, 0.175f * s, 0.06f * s, 0.05f * s, 0.05f * s,
                 pal.glow, 0.8f, DI_MESH_BOX, DI_FLAG_UNLIT);
    }
    if (pal.horns) {
        for (int i = 0; i < 2; ++i) {
            const float side = i == 0 ? -1.f : 1.f;
            pushPart(out, x, y, z, yaw, side * 0.20f * s, headY + 0.14f * s, 0.f,
                     0.13f * s, 0.44f * s, 0.13f * s, pal.trim, 0.2f, DI_MESH_CONE);
        }
    } else {
        pushPart(out, x, y, z, yaw, 0.f, headY + 0.12f * s, 0.f,
                 0.42f * s, 0.22f * s, 0.42f * s, pal.clothDark, 0.f, DI_MESH_CONE);
    }
    if (pal.cloak) {
        pushPart(out, x, y, z, yaw, 0.f, 0.40f * s + bob, -depth * 0.5f * s - 0.07f * s,
                 width * 0.95f * s, 0.98f * s, 0.08f * s, pal.clothDark, 0.f, DI_MESH_BOX);
    }

    // arms: opposite swing to the legs; attack thrusts the right arm, cast
    // raises both arms and lights an orb between the hands, swing chops down.
    float handX = 0.f, handY = 0.f, handZ = 0.f;
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        const bool right = i == 1;
        float armZ = -stride * 0.18f * s * (side < 0.f ? 1.f : -1.f);
        float armY = 1.24f * s + bob;
        float armX = side * (width * 0.5f + 0.17f) * s;
        if (right) armZ += attack * 0.36f * s + swing * 0.32f * s;
        else        armZ -= attack * 0.10f * s;
        if (cast > 0.f) {
            armY += cast * 0.34f * s;
            armX += side * cast * 0.10f * s;
            armZ += cast * 0.20f * s;
        }
        if (right && swing > 0.f) armY += std::sin(swing * 3.14159f) * 0.22f * s;
        pushPart(out, x, y, z, yaw, armX, armY - 0.62f * s, armZ,
                 0.18f * s, 0.64f * s, 0.18f * s, pal.cloth, 0.f, DI_MESH_CAPSULE);
        pushPart(out, x, y, z, yaw, armX, armY + 0.02f * s, armZ,
                 0.15f * s, 0.15f * s, 0.15f * s, pal.skin, 0.f, DI_MESH_SPHERE);
        if (right) { handX = armX + 0.06f * s; handY = armY + 0.02f * s; handZ = armZ; }
    }

    if (cast > 0.f) {
        const float orb = 0.12f + 0.16f * cast;
        pushPart(out, x, y, z, yaw, 0.f, headY + 0.42f * s + cast * 0.30f * s, 0.46f * s,
                 orb * s, orb * s, orb * s, shade(pal.glow, 0.85f), 0.12f,
                 DI_MESH_SPHERE, DI_FLAG_UNLIT);
    }

    // held item: gathering tool takes priority over the class weapon
    if (toolFamily >= 0) {
        pushPart(out, x, y, z, yaw, handX, handY - 0.28f * s, handZ + 0.06f * s,
                 0.09f * s, 1.02f * s, 0.09f * s, rgb(122, 88, 54), 0.f, DI_MESH_CYLINDER);
        const float hx = handX, hy = handY + 0.68f * s, hz = handZ + 0.06f * s;
        switch (toolFamily) {
            case 1: // pickaxe
                pushPart(out, x, y, z, yaw, hx, hy, hz, 0.56f * s, 0.10f * s, 0.12f * s,
                         pal.metal, 0.1f, DI_MESH_BOX);
                pushPart(out, x, y, z, yaw, hx + 0.30f * s, hy, hz, 0.16f * s, 0.18f * s,
                         0.16f * s, pal.metal, 0.1f, DI_MESH_CONE);
                break;
            case 2: // sickle
                pushPart(out, x, y, z, yaw, hx + 0.12f * s, hy, hz, 0.42f * s, 0.10f * s,
                         0.12f * s, pal.metal, 0.1f, DI_MESH_BOX);
                break;
            case 3: // chisel
                pushPart(out, x, y, z, yaw, hx, hy - 0.06f * s, hz, 0.13f * s, 0.30f * s,
                         0.13f * s, pal.metal, 0.15f, DI_MESH_CONE);
                break;
            default: // axe
                pushPart(out, x, y, z, yaw, hx + 0.13f * s, hy, hz, 0.44f * s, 0.32f * s,
                         0.12f * s, pal.metal, 0.1f, DI_MESH_BOX);
                break;
        }
    } else if (weaponKind == 5 || weaponKind == 6) { // staff / wand
        const float len = (weaponKind == 5 ? 1.42f : 0.68f) * s;
        pushPart(out, x, y, z, yaw, handX, handY - 0.34f * s, handZ,
                 0.08f * s, len, 0.08f * s, rgb(96, 66, 42), 0.f, DI_MESH_CYLINDER);
        pushPart(out, x, y, z, yaw, handX, handY - 0.34f * s + len + 0.06f * s, handZ,
                 0.22f * s, 0.22f * s, 0.22f * s, weaponColor, 0.85f,
                 DI_MESH_SPHERE, DI_FLAG_UNLIT);
    } else if (weaponKind == 7) { // bow
        pushPart(out, x, y, z, yaw, handX, handY - 0.48f * s, handZ,
                 0.07f * s, 1.08f * s, 0.07f * s, rgb(118, 82, 48), 0.f, DI_MESH_CYLINDER);
        pushPart(out, x, y, z, yaw, handX, handY + 0.08f * s, handZ,
                 0.05f * s, 0.88f * s, 0.05f * s, pal.trim, 0.1f, DI_MESH_CYLINDER);
    } else if (weaponKind == 4 || weaponKind == 9) { // launcher / cannon
        pushPart(out, x, y, z, yaw, handX + 0.08f * s, handY + 0.08f * s, handZ + 0.10f * s,
                 0.44f * s, 1.00f * s, 0.44f * s, pal.metal, 0.1f, DI_MESH_CYLINDER);
        pushPart(out, x, y, z, yaw, handX + 0.08f * s, handY + 0.52f * s, handZ + 0.10f * s,
                 0.52f * s, 0.16f * s, 0.52f * s, weaponColor, 0.25f, DI_MESH_CYLINDER);
    } else if (weaponKind >= 0 && weaponKind <= 3) { // firearms
        pushPart(out, x, y, z, yaw, handX, handY + 0.08f * s, handZ + 0.24f * s,
                 0.12f * s, 0.20f * s, 0.64f * s, pal.metal, 0.12f, DI_MESH_BOX);
        pushPart(out, x, y, z, yaw, handX, handY + 0.02f * s, handZ - 0.02f * s,
                 0.16f * s, 0.22f * s, 0.18f * s, rgb(86, 58, 38), 0.f, DI_MESH_BOX);
    } else if (weaponKind >= 10) { // melee blade (blade sits upright in the hand)
        pushPart(out, x, y, z, yaw, handX, handY + 0.02f * s, handZ,
                 0.08f * s, 0.28f * s, 0.08f * s, rgb(72, 54, 38), 0.f, DI_MESH_CYLINDER);
        pushPart(out, x, y, z, yaw, handX, handY + 0.28f * s, handZ,
                 0.26f * s, 0.08f * s, 0.12f * s, pal.trim, 0.2f, DI_MESH_BOX);
        pushPart(out, x, y, z, yaw, handX, handY + 0.36f * s, handZ,
                 0.12f * s, 0.95f * s, 0.05f * s, weaponColor, 0.5f, DI_MESH_BOX);
    }
}

// Model-backed figure dispatcher: uses the generated model parts for the
// entity and falls back to the primitive figure only when no model exists.
void pushFigure(std::vector<DIInstance>& out, const models::Registry* reg,
                const std::string& modelId, const std::string& heldId,
                const math::Vec3& pos, float yaw,
                const FigurePalette& pal, float scale,
                float walkPhase, float walkBlend, float attack, float cast,
                float swing, int weaponKind, int toolFamily,
                uint32_t weaponColor, float flash = 0.f) {
    if (pushFigureModel(out, reg, pos, yaw, scale, walkPhase, walkBlend,
                        attack, cast, swing, pal.quadruped, modelId, heldId, flash)) {
        return;
    }
    pushFigurePrimitive(out, pos, yaw, pal, scale, walkPhase, walkBlend,
                        attack, cast, swing, weaponKind, toolFamily, weaponColor);
}

void pushTree3D(std::vector<DIInstance>& out, const models::Registry* reg,
                float x, float y, float z, float s,
                uint32_t trunk, uint32_t leafA, uint32_t leafB, float phase) {
    const int mid = modelMeshId(reg, "prop:pine", "main");
    if (mid >= 0) {
        pushModelMesh(out, mid, x, y, z, phase, s, s, s, 0.f, 0xFFFFFFFFu, phase);
        return;
    }
    pushPart(out, x, y, z, phase, 0.f, 0.f, 0.f,
             0.24f * s, 1.25f * s, 0.24f * s, trunk, 0.f, DI_MESH_CYLINDER);
    pushPart(out, x, y, z, phase, 0.f, 0.88f * s, 0.f,
             1.30f * s, 1.30f * s, 1.30f * s, leafA, 0.f, DI_MESH_CONE);
    pushPart(out, x, y, z, phase, 0.f, 1.58f * s, 0.f,
             1.05f * s, 1.18f * s, 1.05f * s, leafB, 0.f, DI_MESH_CONE);
    pushPart(out, x, y, z, phase, 0.f, 2.22f * s, 0.f,
             0.74f * s, 1.05f * s, 0.74f * s, leafA, 0.f, DI_MESH_CONE);
}

void pushBoulder3D(std::vector<DIInstance>& out, const models::Registry* reg,
                   float x, float y, float z, float s, uint32_t col, float phase) {
    const int mid = modelMeshId(reg, "prop:boulder", "main");
    if (mid >= 0) {
        pushModelMesh(out, mid, x, y, z, phase, s, s, s, 0.f, 0xFFFFFFFFu, phase);
        return;
    }
    pushPart(out, x, y, z, phase, 0.f, 0.42f * s, 0.f,
             0.95f * s, 0.84f * s, 0.88f * s, col, 0.f, DI_MESH_SPHERE);
    pushPart(out, x, y, z, phase, 0.36f * s, 0.24f * s, 0.16f * s,
             0.55f * s, 0.48f * s, 0.52f * s, shade(col, 0.88f), 0.f, DI_MESH_SPHERE);
    pushPart(out, x, y, z, phase, -0.30f * s, 0.20f * s, -0.20f * s,
             0.48f * s, 0.42f * s, 0.46f * s, shade(col, 1.08f), 0.f, DI_MESH_SPHERE);
}

void pushCrystal3D(std::vector<DIInstance>& out, const models::Registry* reg,
                   float x, float y, float z, float s, uint32_t col, float emissive, float phase) {
    const int mid = modelMeshId(reg, "prop:crystal_cluster", "main");
    if (mid >= 0) {
        pushModelMesh(out, mid, x, y, z, phase, s, s, s, emissive * 0.4f, 0xFFFFFFFFu, phase);
        return;
    }
    pushPart(out, x, y, z, phase, 0.f, 0.f, 0.f,
             0.42f * s, 1.20f * s, 0.42f * s, col, emissive * 0.5f, DI_MESH_CONE);
    pushPart(out, x, y, z, phase, 0.26f * s, 0.f, 0.12f * s,
             0.28f * s, 0.80f * s, 0.28f * s, shade(col, 0.9f), emissive * 0.45f, DI_MESH_CONE);
    pushPart(out, x, y, z, phase, -0.24f * s, 0.f, -0.10f * s,
             0.24f * s, 0.62f * s, 0.24f * s, shade(col, 1.1f), emissive * 0.5f, DI_MESH_CONE);
}

void pushGlowcap3D(std::vector<DIInstance>& out, const models::Registry* reg,
                   float x, float y, float z, float s, uint32_t col, float emissive, float phase) {
    const int mid = modelMeshId(reg, "prop:glowcap", "main");
    if (mid >= 0) {
        pushModelMesh(out, mid, x, y, z, phase, s, s, s, emissive * 0.4f, 0xFFFFFFFFu, phase);
        return;
    }
    pushPart(out, x, y, z, phase, 0.f, 0.f, 0.f,
             0.16f * s, 0.46f * s, 0.16f * s, rgb(214, 204, 176), 0.f, DI_MESH_CYLINDER);
    pushPart(out, x, y, z, phase, 0.f, 0.46f * s, 0.f,
             0.62f * s, 0.34f * s, 0.62f * s, col, emissive, DI_MESH_SPHERE);
}

void pushPillar3D(std::vector<DIInstance>& out, const models::Registry* reg,
                  float x, float y, float z,
                  float w, float h, uint32_t col, uint32_t trim, float phase = 0.f) {
    const int mid = modelMeshId(reg, "prop:pillar", "main");
    if (mid >= 0) {
        pushModelMesh(out, mid, x, y, z, phase, w / 0.95f, h / 2.1f, w / 0.95f, 0.f, 0xFFFFFFFFu, phase);
        return;
    }
    pushPart(out, x, y, z, phase, 0.f, 0.f, 0.f,
             w * 1.35f, 0.22f, w * 1.35f, shade(col, 0.82f), 0.f, DI_MESH_BOX);
    pushPart(out, x, y, z, phase, 0.f, 0.20f, 0.f,
             w * 0.86f, std::max(0.4f, h - 0.46f), w * 0.86f, col, 0.f, DI_MESH_CYLINDER);
    pushPart(out, x, y, z, phase, 0.f, std::max(0.44f, h - 0.26f), 0.f,
             w * 1.30f, 0.26f, w * 1.30f, trim, 0.05f, DI_MESH_BOX);
}

void pushBrazier3D(std::vector<DIInstance>& opaque, std::vector<DIInstance>& add,
                   const models::Registry* reg,
                   float x, float y, float z, float s, uint32_t trim, float phase) {
    const int mid = modelMeshId(reg, "prop:brazier", "main");
    if (mid >= 0) {
        pushModelMesh(opaque, mid, x, y, z, phase, s, s, s, 0.2f, 0xFFFFFFFFu, phase);
    } else {
        pushPart(opaque, x, y, z, phase, 0.f, 0.f, 0.f,
                 0.30f * s, 0.86f * s, 0.30f * s, rgb(58, 52, 48), 0.f, DI_MESH_CYLINDER);
        pushPart(opaque, x, y, z, phase, 0.f, 0.80f * s, 0.f,
                 0.66f * s, 0.30f * s, 0.66f * s, trim, 0.25f, DI_MESH_SPHERE);
    }
    const float flick = 0.86f + 0.14f * std::sin(phase);
    pushPart(add, x, y, z, phase, 0.f, 0.94f * s, 0.f,
             0.40f * s, 0.72f * s * flick, 0.40f * s,
             withAlpha(rgb(255, 150, 60), 225), 0.9f, DI_MESH_CONE, DI_FLAG_UNLIT);
    pushPart(add, x, y, z, phase, 0.f, 1.06f * s, 0.f,
             0.24f * s, 0.78f * s * flick, 0.24f * s,
             withAlpha(rgb(255, 220, 130), 220), 1.0f, DI_MESH_CONE, DI_FLAG_UNLIT);
}

void pushShrine3D(std::vector<DIInstance>& opaque, std::vector<DIInstance>& add,
                  const models::Registry* reg,
                  float x, float y, float z, uint32_t tint, uint32_t glow, float phase) {
    const int shrineMesh = modelMeshId(reg, "prop:shrine", "main");
    if (shrineMesh >= 0) {
        pushModelMesh(opaque, shrineMesh, x, y, z, 0.f, 1.f, 1.f, 1.f, 0.f,
                      0xFFFFFFFFu, phase);
    } else {
    const uint32_t stone = shade(rgb(136, 130, 120), 0.9f);
    pushPart(opaque, x, y, z, 0.f, 0.f, 0.f, 0.f, 2.0f, 0.24f, 1.3f, shade(stone, 0.82f), 0.f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, 0.f, -0.72f, 0.22f, 0.f, 0.34f, 1.55f, 0.34f, stone, 0.f, DI_MESH_CYLINDER);
    pushPart(opaque, x, y, z, 0.f, 0.72f, 0.22f, 0.f, 0.34f, 1.55f, 0.34f, stone, 0.f, DI_MESH_CYLINDER);
    pushPart(opaque, x, y, z, 0.f, 0.f, 1.74f, 0.f, 2.05f, 0.28f, 1.35f, tint, 0.04f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, 0.f, 0.f, 2.0f, 0.f, 0.9f, 0.5f, 0.9f, shade(stone, 0.75f), 0.f, DI_MESH_CONE);
    }
    pushPart(add, x, y, z, 0.f, 0.f, 1.20f, 0.f, 0.44f, 0.44f, 0.44f,
             withAlpha(glow, 210), 0.85f, DI_MESH_SPHERE, DI_FLAG_UNLIT);
    (void)phase;
}

void pushBanner3D(std::vector<DIInstance>& opaque, const models::Registry* reg,
                  float x, float y, float z,
                  uint32_t tint, uint32_t glow, float phase) {
    const int mid = modelMeshId(reg, "prop:banner", "main");
    if (mid >= 0) {
        pushModelMesh(opaque, mid, x, y, z, 0.f, 1.f, 1.f, 1.f, 0.f, 0xFFFFFFFFu, phase);
        return;
    }
    pushPart(opaque, x, y, z, 0.f, 0.f, 0.f, 0.f, 0.12f, 2.5f, 0.12f, rgb(96, 76, 54), 0.f, DI_MESH_CYLINDER);
    pushPart(opaque, x, y, z, 0.f, 0.36f, 1.25f, 0.f, 0.66f, 1.05f, 0.07f, tint, 0.03f, DI_MESH_BOX);
    pushPart(opaque, x, 0.f + y, z, 0.f, 0.36f, 1.55f, 0.05f, 0.30f, 0.30f, 0.05f, glow, 0.5f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, phase, 0.f, 2.5f, 0.f, 0.22f, 0.22f, 0.22f, glow, 0.4f, DI_MESH_SPHERE);
}

void pushChest3D(std::vector<DIInstance>& opaque, const models::Registry* reg,
                 float x, float y, float z,
                 uint32_t tint, bool opened, float phase) {
    const int mid = modelMeshId(reg, "prop:chest", "main");
    if (mid >= 0) {
        const uint32_t t = (tint & 0x00FFFFFFu) ? tint : 0xFFFFFFFFu;
        pushModelMesh(opaque, mid, x, y, z, 0.f, 1.f, 1.f, 1.f, 0.f, t, phase);
        return;
    }
    const uint32_t wood = shade(rgb(122, 88, 52), 1.f);
    const uint32_t band = rgb(196, 158, 74);
    pushPart(opaque, x, y, z, 0.f, 0.f, 0.f, 0.f, 1.0f, 0.56f, 0.68f, wood, 0.02f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, 0.f, -0.36f, 0.f, 0.f, 0.10f, 0.58f, 0.74f, band, 0.2f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, 0.f, 0.36f, 0.f, 0.f, 0.10f, 0.58f, 0.74f, band, 0.2f, DI_MESH_BOX);
    const float lidY = opened ? 0.86f : 0.56f;
    const float lidZ = opened ? -0.26f : 0.f;
    pushPart(opaque, x, y, z, 0.f, 0.f, lidY, lidZ, 1.04f, 0.20f, 0.72f, shade(wood, 1.12f), 0.02f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, 0.f, 0.f, opened ? 0.86f : 0.56f, lidZ + (opened ? 0.0f : 0.0f),
             1.06f, 0.07f, 0.24f, band, 0.25f, DI_MESH_BOX);
    pushPart(opaque, x, y, z, 0.f, 0.f, 0.44f, 0.36f, 0.16f, 0.18f, 0.08f, band, 0.45f, DI_MESH_BOX);
    (void)tint; (void)phase;
}

void pushPortal3D(std::vector<DIInstance>& opaque, std::vector<DIInstance>& add,
                  const models::Registry* reg,
                  float x, float y, float z, float baseY, uint32_t tint, uint32_t c, float phase) {
    const int archMesh = modelMeshId(reg, "prop:portal", "main");
    if (archMesh >= 0) {
        pushModelMesh(opaque, archMesh, x, baseY, z, 0.f, 1.f, 1.f, 1.f, 0.f, 0xFFFFFFFFu, phase);
    } else {
    const uint32_t stone = rgb(108, 104, 116);
    pushPart(opaque, x, baseY, z, 0.f, -1.0f, 0.f, 0.f, 0.55f, 2.6f, 0.55f, stone, 0.f, DI_MESH_BOX);
    pushPart(opaque, x, baseY, z, 0.f, 1.0f, 0.f, 0.f, 0.55f, 2.6f, 0.55f, stone, 0.f, DI_MESH_BOX);
    pushPart(opaque, x, baseY, z, 0.f, 0.f, 2.6f, 0.f, 2.75f, 0.5f, 0.65f, tint, 0.05f, DI_MESH_BOX);
    pushPart(opaque, x, baseY, z, 0.f, 0.f, 3.1f, 0.f, 0.7f, 0.6f, 0.7f, stone, 0.f, DI_MESH_CONE);
    }
    const float swirl = 0.92f + 0.08f * std::sin(phase * 2.f);
    pushPart(add, x, baseY, z, 0.f, 0.f, 0.25f, 0.f, 1.25f * swirl, 2.2f, 1.25f * swirl,
             withAlpha(c, 95), 0.6f, DI_MESH_CYLINDER, DI_FLAG_UNLIT);
    pushPart(add, x, baseY, z, 0.f, 0.f, 1.45f, 0.f, 0.8f, 0.8f, 0.8f,
             withAlpha(c, 130), 0.8f, DI_MESH_SPHERE, DI_FLAG_UNLIT);
    (void)y;
}

void pushProp3D(std::vector<DIInstance>& opaque, std::vector<DIInstance>& add,
                const models::Registry* reg,
                assets::PropKind kind, float x, float y, float z, float rotY,
                float scale, uint32_t col, uint32_t glowCol, float emissive, uint32_t seed) {
    const float s = scale;
    const float phase = (float)(seed % 628u) * 0.01f;
    const auto& defs = assets::propDefs();
    const int kindIndex = (int)kind;
    if (kindIndex >= 0 && kindIndex < (int)defs.size()) {
        const int mid = modelMeshId(reg, "prop:" + defs[(size_t)kindIndex].id, "main");
        if (mid >= 0) {
            pushModelMesh(opaque, mid, x, y, z, rotY, s, s, s, emissive * 0.25f,
                          0xFFFFFFFFu, phase);
            return;
        }
    }
    switch (kind) {
    case assets::PropKind::Pine:
        pushTree3D(opaque, reg, x, y, z, s, rgb(104, 76, 50), rgb(46, 104, 58), rgb(34, 86, 48), phase);
        break;
    case assets::PropKind::Boulder:
        pushBoulder3D(opaque, reg, x, y, z, s, col, phase);
        break;
    case assets::PropKind::CrystalCluster:
        pushCrystal3D(opaque, reg, x, y, z, s, glowCol ? glowCol : col, std::max(0.3f, emissive), phase);
        break;
    case assets::PropKind::Glowcap:
        pushGlowcap3D(opaque, reg, x, y, z, s, glowCol ? glowCol : col, std::max(0.25f, emissive), phase);
        break;
    case assets::PropKind::Pillar:
        pushPillar3D(opaque, reg, x, y, z, 0.95f * s, 2.1f * s, col, shade(col, 0.76f), phase);
        break;
    case assets::PropKind::Obelisk:
        pushPart(opaque, x, y, z, rotY, 0.f, 0.f, 0.f, 0.62f * s, 0.28f * s, 0.62f * s, shade(col, 0.8f), 0.f, DI_MESH_BOX);
        pushPart(opaque, x, y, z, rotY, 0.f, 0.26f * s, 0.f, 0.46f * s, 1.42f * s, 0.46f * s, col, 0.05f, DI_MESH_BOX);
        pushPart(opaque, x, y, z, rotY, 0.f, 1.68f * s, 0.f, 0.46f * s, 0.48f * s, 0.46f * s, col, 0.05f, DI_MESH_CONE);
        pushPart(add, x, y, z, rotY, 0.f, 0.85f * s, 0.25f * s, 0.14f * s, 0.55f * s, 0.05f * s,
                 withAlpha(glowCol ? glowCol : rgb(140, 220, 255), 235), 0.9f, DI_MESH_BOX, DI_FLAG_UNLIT);
        break;
    case assets::PropKind::Crate:
        pushPart(opaque, x, y, z, rotY, 0.f, 0.f, 0.f, 0.82f * s, 0.78f * s, 0.82f * s, col, 0.f, DI_MESH_BOX);
        pushPart(opaque, x, y, z, rotY, 0.f, 0.66f * s, 0.f, 0.88f * s, 0.10f * s, 0.88f * s, shade(col, 0.72f), 0.f, DI_MESH_BOX);
        pushPart(opaque, x, y, z, rotY, 0.f, 0.10f * s, 0.f, 0.88f * s, 0.10f * s, 0.88f * s, shade(col, 0.72f), 0.f, DI_MESH_BOX);
        break;
    case assets::PropKind::RuinWall:
        pushPart(opaque, x, y, z, rotY, 0.f, 0.f, 0.f, 1.25f * s, 1.70f * s, 0.34f * s, col, 0.f, DI_MESH_BOX);
        pushPart(opaque, x, y, z, rotY, 0.66f * s, 0.f, 0.04f * s, 0.50f * s, 1.10f * s, 0.34f * s, shade(col, 0.86f), 0.f, DI_MESH_BOX);
        pushPart(opaque, x, y, z, rotY, -0.62f * s, 0.f, -0.04f * s, 0.42f * s, 0.72f * s, 0.34f * s, shade(col, 1.08f), 0.f, DI_MESH_BOX);
        break;
    default:
        pushBoulder3D(opaque, reg, x, y, z, s * 0.6f, col, phase);
        break;
    }
}

// ---------------------------------------------------------------------------
// Region / art direction (see design_guidelines.json -> color_palette.biomes)
// ---------------------------------------------------------------------------
struct RegionArt {
    std::string id;
    std::string name;
    uint32_t floorA = 0, floorB = 0, wall = 0, trim = 0, accent = 0, fog = 0;
    float fogDensity = 0.f, ambient = 0.f, sunIntensity = 0.f;
    uint32_t sunColor = 0;
    uint32_t enemyColor[4] = { 0, 0, 0, 0 };
    std::string mob[4];
    std::string boss;
    std::string bossTitle;
    std::string ambientId;
};

uint32_t colorText(const nlohmann::json& row, const char* key) {
    return parseHex(row.value(key, std::string("#FFFFFF")), 0xFFFFFFFFu);
}

std::vector<RegionArt> buildRegionArts() {
    std::vector<RegionArt> out;
    for (const auto& row : core::catalogueArray("campaignRegions")) {
        RegionArt art;
        art.id = row.value("id", std::string());
        art.name = row.value("name", std::string());
        art.floorA = colorText(row, "floorA");
        art.floorB = colorText(row, "floorB");
        art.wall = colorText(row, "wall");
        art.trim = colorText(row, "trim");
        art.accent = colorText(row, "accent");
        art.fog = colorText(row, "fog");
        art.fogDensity = row.value("fogDensity", 0.f);
        art.ambient = row.value("ambient", 0.f);
        art.sunIntensity = row.value("sunIntensity", 0.f);
        art.sunColor = colorText(row, "sunColor");
        if (const auto it = row.find("enemyColors"); it != row.end() && it->is_array()) {
            for (int i = 0; i < 4 && i < (int)it->size(); ++i) {
                art.enemyColor[i] = parseHex((*it)[(size_t)i].get<std::string>(), 0xFFFFFFFFu);
            }
        }
        if (const auto it = row.find("mob"); it != row.end() && it->is_array()) {
            for (int i = 0; i < 4 && i < (int)it->size(); ++i) {
                art.mob[i] = (*it)[(size_t)i].get<std::string>();
            }
        }
        art.boss = row.value("boss", std::string());
        art.bossTitle = row.value("bossTitle", std::string());
        art.ambientId = row.value("ambientAudio", std::string());
        out.push_back(std::move(art));
    }
    return out;
}

const std::vector<RegionArt>& regionArts() {
    return core::contentCached<std::vector<RegionArt>>("runtime.regionArts",
                                                       [] { return buildRegionArts(); });
}

const RegionArt& regionArt(int region) {
    static const RegionArt empty{};
    const auto& all = regionArts();
    if (all.empty()) return empty;
    return all[(size_t)std::max(0, std::min((int)all.size() - 1, region))];
}

// ---------------------------------------------------------------------------
// Planet art: the same palette machinery as regions, recoloured per seed so a
// planet reads differently from the region it borrows its biome from.
// ---------------------------------------------------------------------------
namespace {
RegionArt g_planetArt{};
bool g_planetArtActive = false;

uint32_t rotateRgb(uint32_t c, int shift) {
    const uint32_t r = (c >> 16) & 0xFF;
    const uint32_t g = (c >> 8) & 0xFF;
    const uint32_t b = c & 0xFF;
    uint32_t ch[3] = { r, g, b };
    const int s3 = ((shift % 3) + 3) % 3;
    return ((ch[s3] & 0xFF) << 16) | ((ch[(s3 + 1) % 3] & 0xFF) << 8) |
           ((ch[(s3 + 2) % 3] & 0xFF));
}

RegionArt planetArtFor(const space::Planet& planet) {
    RegionArt art = regionArt(planet.biome);
    const uint64_t h = planet.seed ^ (planet.seed >> 29);
    const float unit = (float)(h % 1000u) / 1000.f;
    const float unit2 = (float)((h >> 12) % 1000u) / 1000.f;
    const int shift = (int)(h % 3u);

    art.accent = shade(rotateRgb(art.accent, shift), 0.75f + 0.55f * unit);
    art.floorA = shade(rotateRgb(art.floorA, shift), 0.80f + 0.45f * unit2);
    art.floorB = shade(rotateRgb(art.floorB, shift), 0.78f + 0.45f * unit2);
    art.wall = shade(rotateRgb(art.wall, shift), 0.85f + 0.35f * unit);
    art.trim = shade(art.trim, 0.85f + 0.40f * unit2);
    art.fog = shade(rotateRgb(art.fog, shift), 0.85f + 0.30f * unit);
    art.fogDensity = art.fogDensity * (0.70f + 0.85f * unit);
    art.ambient = art.ambient * (0.80f + 0.45f * unit2);
    art.sunIntensity = art.sunIntensity * (0.85f + 0.30f * unit);
    return art;
}

const RegionArt& artFor(int region) {
    return g_planetArtActive ? g_planetArt : regionArt(region);
}
} // namespace

// Archetypes: grunt / brute / ranged / stalker
struct Archetype {
    bool ranged;
    float hpMul, dmgMul, speed, size, attackRange;
    float resist[7] = {};
};

std::vector<Archetype> buildArchetypes() {
    std::vector<Archetype> out;
    for (const auto& row : core::catalogueArray("enemyArchetypes")) {
        Archetype a;
        a.ranged = row.value("ranged", false);
        a.hpMul = row.value("hpMul", 1.f);
        a.dmgMul = row.value("dmgMul", 1.f);
        a.speed = row.value("speed", 3.f);
        a.size = row.value("size", 1.f);
        a.attackRange = row.value("attackRange", 2.f);
        if (const auto it = row.find("resistances"); it != row.end() && it->is_object()) {
            for (const auto& [name, value] : it->items()) {
                combat::DamageType type;
                if (!combat::parseDamageType(name, type) || type == combat::DamageType::None) continue;
                a.resist[(int)type] = value.get<float>();
            }
        }
        out.push_back(a);
    }
    return out;
}

const std::vector<Archetype>& archetypes() {
    return core::contentCached<std::vector<Archetype>>("runtime.archetypes",
                                                       [] { return buildArchetypes(); });
}

const std::vector<int>& archetypeSkins() {
    return core::contentCached<std::vector<int>>("runtime.archetypeSkins", [] {
        std::vector<int> out;
        for (const auto& row : core::catalogueArray("enemyArchetypes")) {
            out.push_back(row.value("skin", 0));
        }
        return out;
    });
}

combat::DamageType combatDamageType(progression::DamageType type) {
    switch (type) {
        case progression::DamageType::Physical: return combat::DamageType::Physical;
        case progression::DamageType::Fire:     return combat::DamageType::Fire;
        case progression::DamageType::Cold:     return combat::DamageType::Cold;
        case progression::DamageType::Shock:    return combat::DamageType::Shock;
        case progression::DamageType::Holy:     return combat::DamageType::Holy;
        case progression::DamageType::Shadow:   return combat::DamageType::Shadow;
        case progression::DamageType::Poison:   return combat::DamageType::Poison;
        case progression::DamageType::None:     return combat::DamageType::None;
    }
    return combat::DamageType::Physical;
}

int archetypeSkin(int arch) {
    const auto& skins = archetypeSkins();
    if (arch >= 0 && arch < (int)skins.size()) return skins[(size_t)arch];
    return 0;
}

uint32_t classColorFor(int index) {
    const auto& all = progression::ClassRegistry::instance().all();
    if (index >= 0 && index < (int)all.size()) {
        return parseHex(all[(size_t)index].playerColorHex, 0xFFFFFFFFu);
    }
    return 0xFFFFFFFFu;
}
const std::vector<uint32_t>& rarityColors() {
    return core::contentCached<std::vector<uint32_t>>("runtime.rarityColors", [] {
        std::vector<uint32_t> out;
        for (const auto& row : core::lootArray("rarities")) {
            out.push_back(parseHex(row.value("color", std::string("#FFFFFF")), 0xFFFFFFFFu));
        }
        return out;
    });
}

uint32_t rarityColorFor(int rarity) {
    const auto& colors = rarityColors();
    if (rarity >= 0 && rarity < (int)colors.size()) return colors[(size_t)rarity];
    return 0xFFFFFFFFu;
}

constexpr float kTile = world::DungeonMeshBuilder::TILE;
constexpr float kWallH = world::DungeonMeshBuilder::WALL_HEIGHT;

math::Vec3 tileWorld(int x, int y) {
    return { (float)x * kTile, 0.f, (float)y * kTile };
}

bool isFloorTile(world::Tile t) {
    return t == world::Tile::Floor || t == world::Tile::Spawn ||
           t == world::Tile::Chest || t == world::Tile::BossPad || t == world::Tile::Door;
}

void copyStr(char* dst, size_t n, const std::string& s) {
    std::snprintf(dst, n, "%s", s.c_str());
}

audio::Ambient ambientForRegion(int region) {
    const std::string& id = regionArt(region).ambientId;
    if (id == "forest") return audio::Ambient::Forest;
    if (id == "ash") return audio::Ambient::Ash;
    if (id == "crypt") return audio::Ambient::Crypt;
    if (id == "ice") return audio::Ambient::Ice;
    if (id == "sky") return audio::Ambient::Sky;
    return audio::Ambient::Forest;
}

std::string bossModelForRegion(int region) {
    const auto& rows = core::catalogueArray("bossPatterns");
    for (const auto& row : rows) {
        if (row.value("region", -1) == region) {
            return "boss:" + row.value("id", std::string("verdant_boss_patterns"));
        }
    }
    if (!rows.empty()) {
        return "boss:" + rows[0].value("id", std::string("verdant_boss_patterns"));
    }
    return "boss:verdant_boss_patterns";
}

// Boot-time coverage guarantee: every content entry must resolve to a model
// and character models must carry the rig roles the runtime places.
bool validateModelCoverage(const models::Registry& reg, const core::ContentDb& content,
                           std::string& error) {
    auto missing = [&](const std::string& id, const char* what) -> bool {
        error = "no model for " + std::string(what) + " '" + id +
                "' (run python3 tools/build_models.py)";
        return false;
    };
    auto checkRoles = [&](const std::string& id, const char* what,
                          std::initializer_list<const char*> roles) -> bool {
        if (!reg.find(id)) return missing(id, what);
        for (const char* role : roles) {
            if (!reg.findPart(id, role)) {
                error = "model '" + id + "' is missing rig part '" + role + "'";
                return false;
            }
        }
        return true;
    };
    auto requireHumanoid = [&](const std::string& id, const char* what) -> bool {
        return checkRoles(id, what, { "torso", "head", "arm_l", "arm_r", "leg_l", "leg_r" });
    };
    auto requireBeast = [&](const std::string& id, const char* what) -> bool {
        return checkRoles(id, what, { "torso", "head", "leg_l", "leg_r", "leg_bl", "leg_br" });
    };
    auto requirePlain = [&](const std::string& id, const char* what) -> bool {
        return checkRoles(id, what, { "main" });
    };
    if (!requireHumanoid("player", "player")) return false;
    for (const auto& def : progression::ClassRegistry::instance().all()) {
        if (!requireHumanoid("class:" + def.codename, "class")) return false;
    }
    for (const auto& row : core::catalogueArray("enemyArchetypes")) {
        const std::string id = row.value("id", std::string());
        if (id == "stalker") {
            if (!requireBeast("enemy:" + id, "enemy")) return false;
        } else if (!requireHumanoid("enemy:" + id, "enemy")) {
            return false;
        }
    }
    for (const auto& row : core::catalogueArray("bossPatterns")) {
        if (!requireHumanoid("boss:" + row.value("id", std::string()), "boss")) return false;
    }
    for (const auto& row : core::catalogueArray("factions")) {
        if (!requireHumanoid("npc:" + row.value("id", std::string()), "npc")) return false;
    }
    for (const auto& row : content.weapons()) {
        if (!requirePlain("weapon:" + row.value("id", std::string()), "weapon")) return false;
    }
    for (const auto& def : gathering::toolDefs()) {
        if (!requirePlain("tool:" + def.id, "tool")) return false;
    }
    for (const auto& row : core::catalogueArray("rods")) {
        if (!requirePlain("rod:" + row.value("id", std::string()), "rod")) return false;
    }
    for (const auto& def : assets::propDefs()) {
        if (!requirePlain("prop:" + def.id, "prop")) return false;
    }
    for (const char* pid : { "shrine", "banner", "chest", "brazier", "portal",
                             "gold_coin", "loot_bundle" }) {
        if (!requirePlain(std::string("prop:") + pid, "prop")) return false;
    }
    for (const auto& def : gathering::nodes()) {
        if (!requirePlain("node:" + def.id, "resource node")) return false;
    }
    for (const auto& row : core::itemArray("gems")) {
        if (!requirePlain("gem:" + row.value("id", std::string()), "gem")) return false;
    }
    for (const auto& def : building::structures()) {
        if (!requirePlain("building:" + def.id, "structure")) return false;
    }
    for (const auto& def : vehicles::vehicles()) {
        if (!requirePlain("vehicle:" + def.id, "vehicle")) return false;
    }
    for (const auto& def : space::shipStages()) {
        if (!requirePlain("ship:" + def.id, "ship stage")) return false;
    }
    for (const auto& row : core::catalogueArray("pets")) {
        if (!requirePlain("pet:" + row.value("id", std::string()), "pet")) return false;
    }
    for (const auto& row : core::catalogueArray("animals")) {
        if (!requirePlain("animal:" + row.value("id", std::string()), "animal")) return false;
    }
    for (const auto& row : core::catalogueArray("quarry")) {
        if (!requirePlain("quarry:" + row.value("id", std::string()), "quarry")) return false;
    }
    return true;
}

std::vector<combat::BossPattern> bossPatternsFor(const char* phase, int region) {
    const auto& rows = core::catalogueArray("bossPatterns");
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& row : rows) {
            const int rowRegion = row.value("region", 0);
            if (pass == 0 && rowRegion != region) continue;
            if (pass == 1 && rowRegion != 0) continue;
            std::vector<combat::BossPattern> out;
            if (const auto it = row.find(phase); it != row.end() && it->is_array()) {
                for (const auto& p : *it) {
                    combat::BossPattern pattern;
                    pattern.id = p.value("id", std::string());
                    pattern.duration = p.value("duration", 1.f);
                    out.push_back(std::move(pattern));
                }
            }
            if (!out.empty()) return out;
        }
    }
    return {};
}


struct BossAttackDef {
    std::string id;
    std::string message;
    int kind = 0;
    float cooldown[2] = { 0.f, 0.f };
    float damage[2] = { 1.f, 1.f };
    float effectDuration = 0.f;
    float effectSize0 = 0.f;
    float effectSize1 = 0.f;
    int effectColor[3] = { 255, 255, 255 };
    int effectAlpha = 255;
    float triggerAt = 0.f;
    float radius = 0.f;
    int rayMin = 0;
    int rayMax = 0;
    float spreadStep = 0.f;
    float projectileSpeed = 0.f;
    float projectileOffsetY = 0.f;
    float projectileRadius = 0.f;
    float projectileLifetime = 0.f;
    std::string projectileColor;
    float minDistance = 0.f;
    float stopDistance = 0.f;
    float shakeAmount = 0.f;
    float shakeDuration = 0.f;
};

struct BossExecution {
    int region = -1;
    std::vector<BossAttackDef> attacks;
    std::vector<int> sequence;
    float initialDelay = 3.5f;
    float phase2Delay = 1.2f;
    float contactRange = 3.0f;
    float contactDamageMultiplier = 0.5f;
    float contactCooldown = 1.3f;
};

std::vector<BossExecution> buildBossExecutions() {
    std::vector<BossExecution> all;
    for (const auto& row : core::catalogueArray("bossPatterns")) {
        BossExecution out;
        out.region = row.value("region", 0);
        out.initialDelay = row.value("initialDelay", out.initialDelay);
        out.phase2Delay = row.value("phase2Delay", out.phase2Delay);
        out.contactRange = row.value("contactRange", out.contactRange);
        out.contactDamageMultiplier = row.value("contactDamageMultiplier", out.contactDamageMultiplier);
        out.contactCooldown = row.value("contactCooldown", out.contactCooldown);
        if (const auto it = row.find("attacks"); it != row.end() && it->is_array()) {
            for (const auto& value : *it) {
                BossAttackDef attack;
                attack.id = value.value("id", std::string());
                attack.message = value.value("message", std::string());
                attack.kind = value.value("kind", 0);
                attack.cooldown[0] = value.value("cooldownPhase1", 0.f);
                attack.cooldown[1] = value.value("cooldownPhase2", 0.f);
                attack.damage[0] = value.value("damagePhase1", 1.f);
                attack.damage[1] = value.value("damagePhase2", 1.f);
                attack.effectDuration = value.value("effectDuration", 0.f);
                attack.effectSize0 = value.value("effectSize0", 0.f);
                attack.effectSize1 = value.value("effectSize1", 0.f);
                attack.effectAlpha = value.value("effectAlpha", 255);
                attack.triggerAt = value.value("triggerAt", 0.f);
                attack.radius = value.value("radius", 0.f);
                attack.rayMin = value.value("rayMin", 0);
                attack.rayMax = value.value("rayMax", 0);
                attack.spreadStep = value.value("spreadStep", 0.f);
                attack.projectileSpeed = value.value("projectileSpeed", 0.f);
                attack.projectileOffsetY = value.value("projectileOffsetY", 0.f);
                attack.projectileRadius = value.value("projectileRadius", 0.f);
                attack.projectileLifetime = value.value("projectileLifetime", 0.f);
                attack.projectileColor = value.value("projectileColor", std::string());
                attack.minDistance = value.value("minDistance", 0.f);
                attack.stopDistance = value.value("stopDistance", 0.f);
                attack.shakeAmount = value.value("shakeAmount", 0.f);
                attack.shakeDuration = value.value("shakeDuration", 0.f);
                if (const auto c = value.find("effectColor"); c != value.end() && c->is_array() && c->size() >= 3) {
                    attack.effectColor[0] = (*c)[0].get<int>();
                    attack.effectColor[1] = (*c)[1].get<int>();
                    attack.effectColor[2] = (*c)[2].get<int>();
                }
                out.attacks.push_back(std::move(attack));
            }
        }
        if (const auto it = row.find("attackSequence"); it != row.end() && it->is_array()) {
            for (const auto& entry : *it) {
                const std::string id = entry.get<std::string>();
                for (int i = 0; i < (int)out.attacks.size(); ++i) {
                    if (out.attacks[(size_t)i].id == id) { out.sequence.push_back(i); break; }
                }
            }
        }
        if (out.sequence.empty()) {
            for (int i = 0; i < (int)out.attacks.size(); ++i) out.sequence.push_back(i);
        }
        all.push_back(std::move(out));
    }
    return all;
}

const BossExecution& bossExecution(int region) {
    static const BossExecution empty{};
    const auto& all = core::contentCached<std::vector<BossExecution>>(
        "runtime.bossExecutions", [] { return buildBossExecutions(); });
    for (const auto& entry : all) if (entry.region == region) return entry;
    return all.empty() ? empty : all.front();
}

// ---------------------------------------------------------------------------
// Duels: authored duelists share the normal enemy AI, damage and serialization
// paths. A duel is best-of-N rounds; the losing side loses nothing.
// ---------------------------------------------------------------------------
struct DuelOpponentDef {
    std::string id, name, className;
    int health = 0;
    float damage = 0.f, speed = 0.f, attackRange = 0.f;
    float fireRate = 1.f, projectileSpeed = 24.f;
    bool ranged = false;
    int rewardGold = 0, rewardXp = 0;
};

struct DuelRules {
    int roundsToWin = 2;
};

std::vector<DuelOpponentDef> buildDuelOpponents() {
    std::vector<DuelOpponentDef> out;
    for (const auto& row : core::catalogueArray("duelOpponents")) {
        DuelOpponentDef def;
        def.id = row.value("id", std::string());
        def.name = row.value("name", def.id);
        def.className = row.value("class", std::string());
        def.health = row.value("health", 0);
        def.damage = row.value("damage", 0.f);
        def.speed = row.value("speed", 0.f);
        def.ranged = row.value("ranged", false);
        def.attackRange = row.value("attackRange", 2.8f);
        def.fireRate = row.value("fireRate", 1.f);
        def.projectileSpeed = row.value("projectileSpeed", 24.f);
        def.rewardGold = row.value("rewardGold", 0);
        def.rewardXp = row.value("rewardXp", 0);
        out.push_back(std::move(def));
    }
    return out;
}

const std::vector<DuelOpponentDef>& duelOpponents() {
    return core::contentCached<std::vector<DuelOpponentDef>>("runtime.duelOpponents",
                                                             [] { return buildDuelOpponents(); });
}

const DuelRules& duelRules() {
    return core::contentCached<DuelRules>("runtime.duelRules", []() {
        DuelRules r;
        const auto& rows = core::catalogueArray("duelRules");
        if (!rows.empty()) r.roundsToWin = std::max(1, std::min(5, rows[0].value("roundsToWin", 2)));
        return r;
    });
}

bool validateDuelContent(std::string& error) {
    const auto& rules = core::catalogueArray("duelRules");
    if (rules.size() != 1) {
        error = "duelRules must contain exactly one rules row";
        return false;
    }
    const int rounds = rules[0].value("roundsToWin", 0);
    if (rounds < 1 || rounds > 5) {
        error = "duelRules[0].roundsToWin must be between 1 and 5";
        return false;
    }
    const auto& all = duelOpponents();
    if (all.empty()) {
        error = "duelOpponents must contain at least one duelist";
        return false;
    }
    for (const auto& def : all) {
        if (def.id.empty()) {
            error = "duelOpponents entry has an empty id";
            return false;
        }
        if (def.health <= 0 || def.damage <= 0.f || def.speed <= 0.f ||
            def.attackRange <= 0.f || def.fireRate <= 0.f || def.projectileSpeed <= 0.f) {
            error = "duelist '" + def.id + "' has invalid combat stats";
            return false;
        }
        if (def.rewardGold < 0 || def.rewardXp < 0) {
            error = "duelist '" + def.id + "' has a negative reward";
            return false;
        }
    }
    return true;
}
} // namespace

// ===========================================================================
// Lifecycle
// ===========================================================================
void GameRuntime::boot(const std::string& saveDir, int classId, uint64_t seed, bool hasSave,
                       const std::string& contentDir, int slot) {
    bootDone_ = false;
    bootError_.clear();
    previewMode_ = 0;
    previewPose_.clear();
    previewFocus_ = math::Vec3{0.f, 0.f, 0.f};
    paused_ = false;
    duelMode_ = false;
    duelResumePending_ = false;
    duelSavedEnemies_.clear();
    duelSavedBoss_.reset();
    duelSavedBossIndex_ = -1;
    saveDir_ = saveDir;
    saveSlot_ = std::max(0, std::min(kSaveSlots - 1, slot));

    // Catalogue registries read their packs through CatalogData; point that
    // reader at the same directory as the manifest validator. Hosts outside
    // the repository root (the iOS app bundle) pass an absolute path here.
    core::setContentRoot(contentDir);

    // Content is authoritative. A missing or invalid pack stops the boot with
    // a named error instead of falling back to a hardcoded catalogue.
    std::string contentError;
    if (!content_.loadFromDirectory(contentDir, contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!world_.load(content_.world(), contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!progression::ClassRegistry::instance().loadFrom(content_.classes(), contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!combat::WeaponSystem::loadFrom(content_.weapons(), contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!progression::PerkLibrary::instance().loadFrom(content_.perks(), contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!combat::CharmLibrary::instance().loadFrom(
            content_.charms(),
            [](const std::string& id) { return combat::WeaponSystem::hasTemplate(id); },
            contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!combat::WeaponSystem::validateCharmReferences(
            combat::CharmLibrary::instance(), contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    const auto& skillLibrary = progression::SkillLibrary::instance();
    if (skillLibrary.totalCount() != 300) {
        bootError_ = "content: expected 300 skills, found " +
                     std::to_string(skillLibrary.totalCount());
        return;
    }
    for (const auto& def : progression::ClassRegistry::instance().all()) {
        if (!combat::WeaponSystem::hasTemplate(def.startingWeapon)) {
            bootError_ = std::string("content: class weapon template '") +
                         def.startingWeapon + "' is missing";
            return;
        }
        if (!skillLibrary.find(def.startingSkillId)) {
            bootError_ = std::string("content: class starting skill '") +
                         def.startingSkillId + "' is missing";
            return;
        }
        for (const auto& passive : def.startingPassiveIds) {
            if (!skillLibrary.find(passive)) {
                bootError_ = std::string("content: class passive '") + passive + "' is missing";
                return;
            }
        }
    }
    if (!validateDuelContent(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!combat::validateBossEncounterContent(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!animals::validateAnimalContent(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!progression::validateParagonContent(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!progression::ParagonSystem::instance().loadFrom(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!space::validatePlanetContent(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!loot::validateItemContent(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!progression::SkillLibrary::validateBehaviours(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    if (!world::validateCampaignLayouts(contentError)) {
        bootError_ = "content: " + contentError;
        return;
    }
    {
        std::string modelError;
        auto reg = models::load(contentDir, modelError);
        if (!reg) {
            bootError_ = modelError.empty() ? std::string("models: failed to load model library")
                                            : modelError;
            return;
        }
        if (!validateModelCoverage(*reg, content_, modelError)) {
            bootError_ = "models: " + modelError;
            return;
        }
        models_ = std::move(reg);
    }
    {
        std::string openingError;
        if (!loadOpeningContent(openingError)) {
            bootError_ = "opening: " + openingError;
            return;
        }
    }

    const int classCount = (int)progression::ClassRegistry::instance().all().size();
    classId_ = std::max(0, std::min(std::max(0, classCount - 1), classId));
    campaignSeed_ = seed ? seed : 0x5EED1234A7ULL;
    world_.reset(campaignSeed_);

    bool restored = false;
    if (hasSave) restored = loadSave();

    classDef_ = progression::ClassRegistry::instance().find((progression::ClassId)classId_);
    buildLoadout();

    if (!restored) {
        region_ = 0; stage_ = 0; unlockedRegions_ = 1;
        level_ = 1; xp_ = 0; gold_ = 0; skillPoints_ = 0; kills_ = 0; potions_ = 3;
        paragonLevel_ = 0; paragonPoints_ = 0;
        paragonSpent_.clear(); paragonSockets_.clear(); paragonStats_.clear();
        tamedAnimals_.clear();
        chosenPerks_.clear();
        inventory_.clear(); equippedIdx_ = -1;
        gearEquipped_.fill(-1);
        toolMods_.clear();
        gearStats_.clear();
        gearDefense_ = 0.f;
        gearRuneword_.clear();
        fishing_.reset();
        pets_.reset();
        hunting_.reset();
        gathering_.reset();
        building_.reset();
        travel_.reset();
        ship_.reset();
        factions_.reset();
        bazaar_.reset();
        currency_.reset();
        fate_.reset();
        pantheon_.reset();
        compendium_.reset();
        compendiumTimer_ = 0.f;
        bazaarHealthBonus_ = 0;
        bazaarResourceBonus_ = 0;
        planetActive_ = false;
        planetSeed_ = 0;
        g_planetArtActive = false;
        playSeconds_ = 0.f;
        assetSeed_ = (uint32_t)(campaignSeed_ * 2654435761ull) ^ 0x9e3779b9u;
        props_.clear();
        resetOpeningState();
        buildLoadout();
    }
    if (restored) applySavedLoadout();

    loadedSave_ = restored;
    audio_.reset();
    audio_.setAmbient(ambientForRegion(region_));
    setupQuests(region_);
    generateLevel(region_, stage_, false);
    if (planetActive_ && planetSeed_ != 0) enterPlanet(planetSeed_);
    world_.update(player_.position().x, player_.position().z);
    rebuildWorldGeometry();
    worldRevision_ = world_.streamRevision();
    currentWeather_ = world_.weatherForBiome(region_, 0.0);

    dead_ = false;
    bootDone_ = true;
    autosaveTimer_ = 0.f;
    if (duelResumePending_) restoreDuelFromSave();
    toast(DI_EVENT_INFO, "%s — %s", classDef_ ? classDef_->displayName.c_str() : "Hero",
          regionArt(region_).name.c_str());
}

void GameRuntime::shutdown() {
    if (bootDone_) writeSave();
    bootDone_ = false;
}

void GameRuntime::resize(int width, int height) {
    if (width > 0 && height > 0) levelAspect_ = (float)width / (float)height;
}

void GameRuntime::buildLoadout() {
    const progression::ClassId cid = (progression::ClassId)classId_;
    if (!classDef_) classDef_ = progression::ClassRegistry::instance().find(cid);

    // Preserve spent ranks when a level-up rebuilds the same loadout.
    std::array<std::string, 6> previousIds;
    std::array<int, 6> previousRanks{};
    for (int i = 0; i < 6; ++i) {
        previousIds[(size_t)i] = loadout_.active[(size_t)i].skillId;
        previousRanks[(size_t)i] = loadout_.active[(size_t)i].rank;
    }

    loadout_ = progression::PlayerLoadout{cid};
    auto& lib = progression::SkillLibrary::instance();

    auto pick = [&](int slot, progression::SkillCategory cat, const std::string& preferred) {
        if (!preferred.empty() && lib.find(preferred)) {
            loadoutMgr_.assign(loadout_, slot, preferred);
            return;
        }
        auto list = lib.forClassAndCategory(cid, cat);
        std::sort(list.begin(), list.end(),
                  [](const progression::SkillDefinition* a, const progression::SkillDefinition* b) {
                      return a->id < b->id;
                  });
        if (!list.empty()) loadoutMgr_.assign(loadout_, slot, list.front()->id);
    };

    const std::string start = classDef_ ? classDef_->startingSkillId : std::string();
    pick(0, progression::SkillCategory::Basic,     start);
    pick(1, progression::SkillCategory::Core,      "");
    pick(2, progression::SkillCategory::Defensive, "");
    pick(3, progression::SkillCategory::Mobility,  "");
    pick(4, progression::SkillCategory::Utility,   "");
    pick(5, progression::SkillCategory::Ultimate,  "");

    // Base vitals from the class definition + level scaling.
    const float hp  = classDef_ ? classDef_->baseHealth  + classDef_->healthPerLevel  * (level_ - 1) : 100.f;
    const float res = classDef_ ? classDef_->baseResource + classDef_->resourcePerLevel * (level_ - 1) : 100.f;

    // Gear is refreshed before vitals are rebuilt so armour, trinkets, gems,
    // runes and enchantments all contribute to the same numbers.
    refreshGearBonuses();

    // Authored class passives are always-on stat modifiers. They ride the same
    // aggregate as gear, so every consumer below sees them without a special
    // case.
    if (classDef_) {
        for (const auto& id : classDef_->startingPassiveIds) {
            const auto* passive = progression::SkillLibrary::instance().find(id);
            if (!passive || passive->behaviour.verb != progression::SkillVerb::Passive) continue;
            loot::addStat(gearStats_, passive->behaviour.passiveStat,
                          passive->behaviour.passiveAmount);
        }
    }

    const float hpFrac = player_.stats().maxHealth > 0.f
                       ? player_.stats().health / player_.stats().maxHealth : 1.f;
    const auto perkStats = progression::PerkLibrary::instance().aggregate(chosenPerks_);
    auto perkValue = [&](const char* key) {
        const auto it = perkStats.find(key);
        return it == perkStats.end() ? 0.f : it->second;
    };
    // "health" is the legacy stat id carried by early Traveler's Charms; fold
    // it into healthMax so those saves keep their bonus.
    player_.stats().maxHealth = hp + level_ * 2.f + paragonStats_["healthMax"] + perkValue("healthMax") +
                                loot::statOf(gearStats_, "healthMax") +
                                loot::statOf(gearStats_, "health");
    player_.stats().health = std::max(1.f, player_.stats().maxHealth * (bootDone_ ? hpFrac : 1.f));

    resource_.maximum = res + loot::statOf(gearStats_, "manaMax");
    resource_.current = res;
    resource_.regenPerSec = classDef_ ? classDef_->resourceRegen : 0.f;

    player_.stats().critChance = 0.10f + level_ * 0.004f + paragonStats_["critChance"] +
                                 perkValue("critChance") + loot::statOf(gearStats_, "critChance");
    player_.stats().critMult   = 1.65f + loot::statOf(gearStats_, "critMult");
    player_.stats().lifesteal  = 0.02f + paragonStats_["lifesteal"] + perkValue("lifesteal") +
                                 loot::statOf(gearStats_, "lifesteal");

    applyPermanentBonuses();

    // Weapon: equipped item overrides the class signature weapon.
    if (equippedIdx_ >= 0 && equippedIdx_ < (int)inventory_.size()) {
        const loot::Item& it = inventory_[(size_t)equippedIdx_];
        weapon_ = combat::WeaponSystem::fromTemplate(it.baseId);
        // Item affixes, sockets and enchantments all arrive through
        // gearStats_ (refreshGearBonuses) and are applied exactly once below
        // and in playerDamageMult(); never multiply weapon damage twice here.
        weapon_.damage = it.damage;
        weapon_.displayName = it.name;
    } else {
        equippedIdx_ = -1;
        const auto& classes = progression::ClassRegistry::instance().all();
        const int index = std::max(0, std::min((int)classes.size() - 1, classId_));
        weapon_ = combat::WeaponSystem::fromTemplate(classes[(size_t)index].startingWeapon);
        weapon_.damage *= (1.f + (level_ - 1) * 0.07f);
    }
    applyGearStatsToWeapon();
    weapon_.currentMagazine = weapon_.magazineSize;
    weapon_.reloading = false;
    weapon_.currentFireCd = 0.f;

    // static cooldown budgets for the HUD (per skill, at current rank)
    for (int i = 0; i < DI_MAX_ABILITIES; ++i) {
        const std::string& id = loadout_.active[(size_t)i].skillId;
        const auto* def = id.empty() ? nullptr : progression::SkillLibrary::instance().find(id);
        abilityCdMax_[i] = def ? def->cooldown : 0.f;
        abilityCd_[i] = std::min(abilityCd_[i], abilityCdMax_[i]);
        if (previousIds[(size_t)i] == id && def) {
            loadout_.active[(size_t)i].rank =
                std::max(0, std::min(def->maxRank - 1, previousRanks[(size_t)i]));
        }
    }
}

void GameRuntime::applySavedLoadout() {
    if (!hasSavedLoadout_) return;
    for (int i = 0; i < 6; ++i) {
        const std::string& id = savedSkillIds_[(size_t)i];
        if (id.empty()) continue;
        const auto* def = progression::SkillLibrary::instance().find(id);
        if (!def) continue;
        if (!loadoutMgr_.assign(loadout_, i, id)) continue;
        if (savedSkillRanks_[(size_t)i] >= 0) {
            loadout_.active[(size_t)i].rank =
                std::max(0, std::min(def->maxRank - 1, savedSkillRanks_[(size_t)i]));
        }
        const auto& active = loadout_.active[(size_t)i];
        const float cdMult = def->ranks.empty() ? 1.f :
            def->ranks[(size_t)std::max(0, std::min((int)def->ranks.size() - 1, active.rank))].cooldownMult;
        abilityCdMax_[i] = def->cooldown * cdMult;
        abilityCd_[i] = std::min(abilityCd_[i], abilityCdMax_[i]);
    }
    hasSavedLoadout_ = false;
}

bool GameRuntime::rankSkill(int slot) {
    if (slot < 0 || slot >= DI_MAX_ABILITIES || skillPoints_ <= 0) return false;
    auto& active = loadout_.active[(size_t)slot];
    const auto* def = progression::SkillLibrary::instance().find(active.skillId);
    if (!def || active.rank >= def->maxRank - 1) return false;
    ++active.rank;
    --skillPoints_;
    const float cdMult = def->ranks.empty() ? 1.f :
        def->ranks[(size_t)std::max(0, std::min((int)def->ranks.size() - 1, active.rank))].cooldownMult;
    abilityCdMax_[slot] = def->cooldown * cdMult;
    abilityCd_[slot] = std::min(abilityCd_[slot], abilityCdMax_[slot]);
    return true;
}

void GameRuntime::respecSkills() {
    int refunded = 0;
    for (auto& active : loadout_.active) {
        refunded += std::max(0, active.rank);
        active.rank = 0;
    }
    skillPoints_ += refunded;
}

void GameRuntime::refreshParagonStats() {
    paragonStats_ = progression::ParagonSystem::instance().aggregate(paragonSpent_, paragonSockets_);
}

int GameRuntime::perkSlots() const {
    return std::max(0, std::min(6, level_ / 10));
}

bool GameRuntime::choosePerk(int index) {
    if ((int)chosenPerks_.size() >= perkSlots()) return false;
    const auto& all = progression::PerkLibrary::instance().all();
    if (index < 0 || index >= (int)all.size()) return false;
    const std::string& id = all[(size_t)index].id;
    if (std::find(chosenPerks_.begin(), chosenPerks_.end(), id) != chosenPerks_.end()) return false;
    chosenPerks_.push_back(id);
    buildLoadout();
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::paragonSpend(int nodeIndex) {
    if (paragonPoints_ <= 0 || nodeIndex < 0) return false;
    const auto& boards = progression::ParagonSystem::instance().boards();
    int cursor = 0;
    for (const auto& board : boards) {
        for (const auto& node : board.nodes) {
            if (cursor++ != nodeIndex) continue;
            int available = paragonPoints_;
            if (!progression::ParagonSystem::instance().spend(
                    board.id, node.id, available, paragonSpent_)) return false;
            paragonPoints_ = available;
            refreshParagonStats();
            buildLoadout();
            saveDirtyTimer_ = 5.f;
            return true;
        }
    }
    return false;
}

void GameRuntime::paragonRespec() {
    int refunded = 0;
    for (const auto& [_, points] : paragonSpent_) refunded += std::max(0, points);
    paragonSpent_.clear();
    paragonSockets_.clear();
    paragonPoints_ += refunded;
    refreshParagonStats();
    buildLoadout();
    saveDirtyTimer_ = 5.f;
}

bool GameRuntime::paragonSocket(int nodeIndex) {
    const auto& boards = progression::ParagonSystem::instance().boards();
    const auto& glyphs = progression::ParagonSystem::instance().glyphs();
    if (glyphs.empty()) return false;
    int cursor = 0;
    for (const auto& board : boards) {
        for (const auto& node : board.nodes) {
            if (cursor++ != nodeIndex) continue;
            if (node.kind != progression::ParagonNodeKind::GlyphSocket) return false;
            size_t next = 0;
            const auto it = paragonSockets_.find(node.id);
            if (it != paragonSockets_.end()) {
                for (size_t i = 0; i < glyphs.size(); ++i)
                    if (glyphs[i].id == it->second) { next = (i + 1) % glyphs.size(); break; }
            }
            paragonSockets_[node.id] = glyphs[next].id;
            refreshParagonStats();
            buildLoadout();
            saveDirtyTimer_ = 5.f;
            return true;
        }
    }
    return false;
}

// ===========================================================================
// Level generation
// ===========================================================================
void GameRuntime::generateLevel(int region, int stage, bool spire) {
    region = std::max(0, std::min(4, region));
    region_ = region;
    stage_ = std::max(0, stage);
    // Other players belong to the previous map's presence room; the
    // platform re-sends the roster for the room we are entering.
    remotes_.clear();
    uint64_t h = campaignSeed_;
    h = h * 1000003ULL + (uint64_t)(region + 1) * 7919ULL + (uint64_t)stage * 104729ULL;
    if (spire) h ^= 0x9E3779B97F4A7C15ULL;

    const int rooms = 10 + (spire ? 0 : stage) + (region >= 3 ? 2 : 0);
    const int floorNo = 1 + region * 4 + stage;

    const world::CampaignLayout& layout = world::campaignLayoutFor(region, stage);
    currentLayoutId_ = layout.id;
    dgen_ = std::make_unique<world::DungeonGenerator>(h, 96, 96);
    dungeon_ = dgen_->generate(rooms, floorNo, layout.spec);
    if (spire && !spireRun_.currentAffixes.empty())
        dungeon_.affixes = spireRun_.currentAffixes;

    affixDmg_ = affixHp_ = affixLoot_ = affixSpeed_ = 1.f;
    for (const auto& a : dungeon_.affixes) {
        affixDmg_   *= a.damageMult;
        affixHp_    *= a.enemyHpMult;
        affixLoot_  *= a.lootBoost;
        affixSpeed_ *= a.playerSpeedMult;
    }

    mesh_ = world::DungeonMeshBuilder().build(dungeon_, regionArt(region).id);
    nav_.reset();
    nav_ = std::make_unique<world::NavGrid>(dungeon_, kTile);

    spawnWorld_ = mesh_.spawnWorld;
    buildLevelGeometry(dungeon_, regionArt(region).id);
    spawnEnemies(dungeon_, region, floorNo);
    setupBoss(dungeon_, region, floorNo);

    // chests from the generator's treasure markers
    chestProps_.clear();
    for (const auto& pr : mesh_.props) {
        if (pr.kind != "chest") continue;
        ChestProp cp;
        cp.pos = pr.worldPos + math::Vec3(kTile * 0.5f, 0.f, kTile * 0.5f);
        cp.chest.kind = (stage >= 3 || region >= 3) ? loot::ChestKind::Gilded
                       : (stage >= 1 ? loot::ChestKind::Iron : loot::ChestKind::Wooden);
        if (rng_.chance(0.07f)) cp.chest.kind = loot::ChestKind::Mimic;
        cp.chest.seed = rng_.range(0, 1 << 30);
        cp.chest.opened = false;
        cp.chest.playerLevel = level_;
        chestProps_.push_back(cp);
    }

    // portals
    portal_.alive = false;
    portal_.kind = 0;
    portal_.pos = mesh_.spawnWorld;
    for (int y = 0; y < dungeon_.height; ++y) {
        bool found = false;
        for (int x = 0; x < dungeon_.width; ++x) {
            if (dungeon_.at(x, y) != world::Tile::BossPad) continue;
            portal_.pos = tileWorld(x, y) + math::Vec3(kTile * 0.5f, 0.f, kTile * 0.5f);
            found = true;
            break;
        }
        if (found) break;
    }

    spireExit_.alive = spire;
    spireExit_.kind = 1;
    spireExit_.pos = mesh_.spawnWorld;

    // reset transient world state
    pickups_.clear();
    effects_.clear();
    playerProj_.clear();
    enemyProj_.clear();
    navPath_.clear();
    hasNavGoal_ = false;
    prompt_.clear();
    bossIntroShown_ = false;
    bossPhaseShown_ = -1;
    bossAtkTimer_ = 3.5f;
    eventTimer_ = 120.f + rng_.rangeF(0.f, 60.f);

    // place the player
    player_.setPosition(spawnWorld_);
    player_.clearNavTarget();
    player_.stats().invulnTimer = 1.5f;
    camera_ = player::GameCamera();
    followCamera(1.f, true);
    if (!bootDone_) player_.stats().health = player_.stats().maxHealth;
}

void GameRuntime::spawnEnemies(const world::Dungeon& d, int region, int floorNo) {
    enemies_.clear();
    bossIndex_ = -1;
    boss_.reset();

    region = std::max(0, std::min(4, region));
    const RegionArt& R = artFor(region);
    const float lv = (float)std::max(1, floorNo);

    auto make = [&](const math::Vec3& pos, int arch, bool elite, const std::string& name) {
        const Archetype& A = archetypes()[(size_t)arch];
        Enemy en;
        en.arch = arch;
        en.e.typeId = name;
        en.e.position = pos;
        en.e.position.y = 0.f;
        en.e.stats.ranged = A.ranged;
        en.e.stats.maxHp = 44.f * (1.f + 0.30f * (lv - 1.f)) * A.hpMul * affixHp_;
        if (spireMode_) en.e.stats.maxHp *= spire_.enemyHpMult(spireFloor_);
        en.e.stats.hp = en.e.stats.maxHp;
        en.e.stats.dmg = 7.f * (1.f + 0.17f * (lv - 1.f)) * A.dmgMul * affixDmg_;
        if (spireMode_) en.e.stats.dmg *= spire_.enemyDmgMult(spireFloor_);
        en.e.stats.speed = A.speed * (1.f + lv * 0.012f);
        en.e.stats.aggroRange = A.ranged ? 26.f : 20.f;
        en.e.stats.attackRange = A.attackRange;
        en.e.stats.attackCd = 1.2f;
        en.e.stats.fireRate = A.ranged ? 1.7f : 1.0f;
        en.e.stats.projSpeed = 26.f;
        en.e.stats.state = combat::AIState::Idle;
        en.e.stats.stateTimer = 0.f;
        en.e.fireTimer = rng_.rangeF(0.2f, 1.4f);
        en.e.targetDir = math::Vec3(1, 0, 0);
        for (int r = 0; r < 7; ++r) en.resist[r] = A.resist[r];
        en.elite = elite;
        if (elite) {
            en.e.stats.maxHp *= 3.2f;
            en.e.stats.hp = en.e.stats.maxHp;
            en.e.stats.dmg *= 1.7f;
            en.e.stats.speed *= 1.1f;
        }
        en.xp = (12.f + lv * 6.f) * (elite ? 3.f : 1.f) * A.hpMul;
        en.goldMin = 2.f + lv * 1.5f;
        en.goldMax = 6.f + lv * 3.5f;
        en.hitFlash = 0.f;
        en.corpseTimer = 0.f;
        enemies_.push_back(en);
    };

    const int spawnRoom = d.rooms.empty() ? -1 : 0;
    const int bossRoom = d.rooms.empty() ? -1 : (int)d.rooms.size() - 1;

    for (size_t ri = 0; ri < d.rooms.size(); ++ri) {
        if ((int)ri == spawnRoom) continue;
        if ((int)ri == bossRoom) continue;
        const world::Room& r = d.rooms[ri];
        const int count = 2 + rng_.range(0, 2) + (floorNo > 6 ? 1 : 0);
        for (int i = 0; i < count; ++i) {
            int tx = rng_.range(r.x, r.x + r.w - 1);
            int ty = rng_.range(r.y, r.y + r.h - 1);
            if (!nav_ || !nav_->walkable(tx, ty)) continue;
            int arch = rng_.range(0, 3);
            bool elite = rng_.chance(0.09f);
            make(tileWorld(tx, ty) + math::Vec3(kTile * 0.5f, 0.f, kTile * 0.5f),
                 arch, elite, R.mob[archetypeSkin(arch)]);
        }
    }

    // Guarantee a minimum population even if the generator produced tiny rooms.
    if (enemies_.empty()) make(spawnWorld_ + math::Vec3(8, 0, 8), 0, false, R.mob[0]);
}

void GameRuntime::setupBoss(const world::Dungeon& d, int region, int floorNo) {
    region = std::max(0, std::min(4, region));
    const RegionArt& R = artFor(region);

    math::Vec3 pos = mesh_.spawnWorld;
    for (int y = 0; y < d.height; ++y) {
        bool found = false;
        for (int x = 0; x < d.width; ++x) {
            if (d.at(x, y) != world::Tile::BossPad) continue;
            pos = tileWorld(x, y) + math::Vec3(kTile * 0.5f, 0.f, kTile * 0.5f);
            found = true;
            break;
        }
        if (found) break;
    }

    const float lv = (float)std::max(1, floorNo);
    Enemy en;
    en.boss = true;
    en.elite = true;
    en.e.typeId = "boss";
    en.e.position = pos;
    en.e.stats.ranged = false;
    en.e.stats.maxHp = 900.f * (1.f + 0.34f * (lv - 1.f)) * affixHp_;
    if (spireMode_) en.e.stats.maxHp *= spire_.enemyHpMult(spireFloor_);
    en.e.stats.hp = en.e.stats.maxHp;
    en.e.stats.dmg = 22.f * (1.f + 0.20f * (lv - 1.f)) * affixDmg_;
    if (spireMode_) en.e.stats.dmg *= spire_.enemyDmgMult(spireFloor_);
    en.e.stats.speed = 3.2f;
    en.e.stats.aggroRange = 60.f;
    en.e.stats.attackRange = 3.4f;
    en.e.stats.fireRate = 1.4f;
    en.e.stats.state = combat::AIState::Idle;
    en.e.fireTimer = 1.5f;
    en.xp = 260.f + lv * 55.f;
    en.goldMin = 60.f + lv * 12.f;
    en.goldMax = 140.f + lv * 26.f;

    enemies_.push_back(en);
    bossIndex_ = (int)enemies_.size() - 1;

    boss_ = std::make_unique<combat::BossInstance>();
    boss_->base = enemies_[(size_t)bossIndex_].e;
    boss_->name = R.boss;
    boss_->phase = combat::BossPhase::Intro;
    boss_->phaseTimer = 2.4f;
    boss_->patternTimer = 3.0f;
    bossAtkTimer_ = bossExecution(region_).initialDelay;
    boss_->currentPattern = 0;
    // Pattern cadence only; the actual mechanics live in updateBoss() so they
    // can spawn telegraphs and projectiles through the runtime.
    boss_->phase1Patterns = bossPatternsFor("phase1", region_);
    boss_->phase2Patterns = bossPatternsFor("phase2", region_);

    // Cinematic encounter metadata: the encounter is selected by the region's
    // stable biome id, never by array position.
    bossEncounter_ = nullptr;
    for (const auto& enc : combat::BossEncounterLibrary::instance().all()) {
        if (enc.biomeId == R.id) { bossEncounter_ = &enc; break; }
    }
    if (bossEncounter_) {
        boss_->name = bossEncounter_->displayName;
        bossEncounterDriver_.start(*bossEncounter_);
        if (!bossEncounter_->cinematic.introTextLines.empty()) {
            toast(DI_EVENT_BOSS, "%s", bossEncounter_->cinematic.introTextLines.front().c_str());
        }
    }
}

// ===========================================================================
// Static level geometry
// ===========================================================================
void GameRuntime::setAssetSeed(uint32_t seed) {
    if (assetSeed_ == seed) return;
    assetSeed_ = seed;
    buildLevelGeometry(dungeon_, regionArt(region_).id);
}

void GameRuntime::buildLevelGeometry(const world::Dungeon& d, const std::string& biomeMat) {
    (void)biomeMat;
    levelGeom_.clear();
    levelGeomTrans_.clear();
    levelGeomAdd_.clear();
    const RegionArt& R = artFor(region_);

    levelGeom_.reserve((size_t)d.width * (size_t)d.height / 2);
    levelGeomAdd_.reserve(128);

    for (int y = 0; y < d.height; ++y) {
        for (int x = 0; x < d.width; ++x) {
            const world::Tile t = d.at(x, y);
            if (t == world::Tile::Void) continue;
            const float wx = (float)x * kTile;
            const float wz = (float)y * kTile;
            const uint32_t h = ((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u);
            const float jitter = 0.97f + ((h >> 5) & 15) / 500.f;

            if (isFloorTile(t)) {
                levelGeom_.push_back(mkInst(wx, 0.f, wz, 0.f,
                                            kTile, 1.f, kTile,
                                            shade(0xFFFFFFFFu, jitter), 0.f,
                                            DI_MESH_QUAD,
                                            DI_FLAG_TEXTURED | DI_FLAG_GROUND_UV,
                                            ((h >> 9) & 63) * 0.1f,
                                            groundTexForRegion(region_)));
                if (t == world::Tile::BossPad) {
                    levelGeomAdd_.push_back(mkInst(wx, 0.04f, wz, 0.f,
                                                   kTile * 1.05f, 1.f, kTile * 1.05f,
                                                   withAlpha(R.accent, 55), 0.35f,
                                                   DI_MESH_QUAD,
                                                   DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, 1.f));
                }
                if (t == world::Tile::Spawn) {
                    levelGeomAdd_.push_back(mkInst(wx, 0.03f, wz, 0.f,
                                                   kTile * 1.4f, 1.f, kTile * 1.4f,
                                                   withAlpha(rgb(147, 51, 234), 50), 0.30f,
                                                   DI_MESH_QUAD,
                                                   DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, 0.4f));
                }
                continue;
            }
            if (t == world::Tile::Wall) {
                levelGeom_.push_back(mkInst(wx, 0.f, wz, 0.f,
                                            kTile, kWallH, kTile,
                                            shade(0xFFFFFFFFu, jitter), 0.f,
                                            DI_MESH_BOX, DI_FLAG_TEXTURED, 0.f,
                                            kTexWallStone));
                levelGeom_.push_back(mkInst(wx, kWallH, wz, 0.f,
                                            kTile * 1.05f, 0.16f, kTile * 1.05f,
                                            shade(0xFFFFFFFFu, 0.88f), 0.04f,
                                            DI_MESH_BOX, DI_FLAG_TEXTURED, 0.f,
                                            kTexWallStone));
            }
        }
    }

    // room dressing: pillars, braziers, torches
    for (const auto& r : d.rooms) {
        const float inset = 1.2f;
        const float px0 = ((float)r.x + inset) * kTile;
        const float pz0 = ((float)r.y + inset) * kTile;
        const float px1 = ((float)(r.x + r.w) - inset) * kTile;
        const float pz1 = ((float)(r.y + r.h) - inset) * kTile;

        const float pillarH = std::max(2.0f, kWallH * 0.9f);
        const float pillarW = std::max(0.75f, pillarH * 0.32f);
        for (const auto& c : { math::Vec3(px0, 0.f, pz0), math::Vec3(px1, 0.f, pz1) }) {
            pushPillar3D(levelGeom_, models_.get(), c.x, 0.f, c.z, pillarW, pillarH,
                         rgb(132, 126, 118), R.trim, 0.f);
            levelGeomTrans_.push_back(mkSoftShadow(c.x, 0.025f, c.z,
                                                   pillarW * 1.25f, pillarW * 0.92f, 95));
        }
        // brazier: forged stand, bowl and a real 3D flame
        const math::Vec3 bz((px0 + px1) * 0.5f, 0.f, pz0);
        pushBrazier3D(levelGeom_, levelGeomAdd_, models_.get(), bz.x, 0.f, bz.z, 1.1f,
                      R.trim, 0.7f);
        levelGeomTrans_.push_back(mkSoftShadow(bz.x, 0.025f, bz.z, 1.05f, 0.8f, 100));
    }

    // Parametric props: the factory scatters, the runtime grounds each one on a
    // walkable tile and instances it with its generated material.
    props_.clear();
    const auto layout = assets::placeProps(region_, spireMode_ ? spireFloor_ : stage_,
                                           assetSeed_, 30);
    props_.reserve(layout.size());
    for (const auto& p : layout) {
        const int tx = (int)(p.u * (float)d.width);
        const int ty = (int)(p.v * (float)d.height);
        if (tx < 0 || ty < 0 || tx >= d.width || ty >= d.height) continue;
        if (!isFloorTile(d.at(tx, ty))) continue;

        const assets::Material mat = assets::materialFor(p.kind, p.seed);
        const uint32_t col = rgb((uint8_t)std::lround(mat.albedo.x * 255.f),
                                 (uint8_t)std::lround(mat.albedo.y * 255.f),
                                 (uint8_t)std::lround(mat.albedo.z * 255.f));
        const float wx = ((float)tx + 0.5f) * kTile;
        const float wz = ((float)ty + 0.5f) * kTile;
        const float variation = 0.93f + 0.07f * (float)((p.seed >> 8) & 7) / 7.f;
        const uint32_t glowCol = rgb((uint8_t)std::lround(mat.emissiveColor.x * 255.f),
                                     (uint8_t)std::lround(mat.emissiveColor.y * 255.f),
                                     (uint8_t)std::lround(mat.emissiveColor.z * 255.f));
        pushProp3D(levelGeom_, levelGeomAdd_, models_.get(), p.kind, wx, 0.f, wz, p.rotY,
                   p.scale, shade(col, variation), glowCol, mat.emissive, p.seed);
        const float shadowW = p.scale * 1.05f;
        levelGeomTrans_.push_back(mkSoftShadow(wx, 0.025f, wz,
                                               shadowW, shadowW * 0.7f, 85));
        PropInstance inst;
        inst.kind = p.kind;
        inst.seed = p.seed;
        inst.x = wx;
        inst.z = wz;
        inst.rotY = p.rotY;
        inst.scale = p.scale;
        inst.rgba = col;
        inst.emissive = mat.emissive;
        props_.push_back(inst);
    }
}

// ===========================================================================
// Quests
// ===========================================================================
void GameRuntime::setupQuests(int region) {
    if (questRegion_ == region) return;
    questRegion_ = region;
    quests_.clear();

    for (const auto& row : core::catalogueArray("campaignQuests")) {
        if (row.value("region", -1) != region) continue;
        QuestTrack q;
        q.id = row.value("id", std::string());
        q.title = row.value("title", std::string());
        q.objective = row.value("objective", std::string());
        q.target = row.value("target", 1);
        q.rewardGold = row.value("rewardGold", 0);
        q.rewardXp = row.value("rewardXp", 0);
        q.bossQuest = row.value("bossQuest", false);
        quests_.push_back(std::move(q));
    }
}

void GameRuntime::updateQuests(const std::string& what, int delta) {
    for (auto& q : quests_) {
        if (q.done || q.objective != what) continue;
        q.progress = std::min(q.target, q.progress + delta);
        if (q.progress < q.target) continue;
        q.done = true;
        gold_ += q.rewardGold;
        toast(DI_EVENT_QUEST, "Quest complete — %s  (+%d gold)", q.title.c_str(), q.rewardGold);
        awardXp(q.rewardXp);
        postSound(audio::Sound::QuestComplete, player_.position(), 0.85f, 1.f);
        saveDirtyTimer_ = 6.f;
    }
}

// ===========================================================================
// Progression
// ===========================================================================
void GameRuntime::awardXp(int amount) {
    if (amount <= 0) return;
    const int beforeLevel = level_;
    const int beforeParagon = paragonLevel_;
    if (!levelSys_.addXp(amount, level_, xp_, skillPoints_, &paragonLevel_, &paragonPoints_)) return;
    if (paragonLevel_ > beforeParagon) {
        toast(DI_EVENT_LEVELUP, "Paragon %d reached — a paragon point is yours.", paragonLevel_);
    } else {
        toast(DI_EVENT_LEVELUP, "Level %d reached — a skill point is yours.", level_);
    }
    (void)beforeLevel;
    postSound(audio::Sound::LevelUp, player_.position(), 1.f, 1.f);
    buildLoadout();
    player_.stats().health = player_.stats().maxHealth;
    resource_.current = resource_.maximum;
    Effect fx;
    fx.pos = player_.position() + math::Vec3(0, 1.f, 0);
    fx.dur = 1.1f; fx.size0 = 1.f; fx.size1 = 7.f;
    fx.rgba = withAlpha(rgb(255, 214, 120), 220);
    fx.mesh = DI_MESH_SPHERE; fx.flags = DI_FLAG_UNLIT; fx.additive = true;
    effects_.push_back(fx);
    saveDirtyTimer_ = 5.f;
}

float GameRuntime::playerDamageMult() const {
    const auto perkStats = progression::PerkLibrary::instance().aggregate(chosenPerks_);
    auto perkValue = [&](const char* key) {
        const auto it = perkStats.find(key);
        return it == perkStats.end() ? 0.f : it->second;
    };
    const auto paragon = paragonStats_.find("dmgPct");
    const float paragonDamage = paragon == paragonStats_.end() ? 0.f : paragon->second;
    float m = 1.f + (level_ - 1) * 0.035f + paragonDamage + perkValue("dmgPct") +
              loot::statOf(gearStats_, "dmgPct") + pets_.bonus().damage;
    for (const auto& id : tamedAnimals_)
        if (const auto* a = animals::find(id)) m += a->companionDamage;
    if (ultBuffTimer_ > 0.f) m *= 2.f;
    if (skillBuffTimer_ > 0.f) m *= 1.f + skillBuffPct_;
    return m;
}

math::Vec3 GameRuntime::aimOrigin() const {
    return player_.position() + math::Vec3(0.f, 1.15f, 0.f) + player_.aimDir() * 0.7f;
}

// ===========================================================================
// Input
// ===========================================================================
void GameRuntime::setMove(float x, float y) {
    inputMove_.x = std::max(-1.f, std::min(1.f, x));
    inputMove_.y = std::max(-1.f, std::min(1.f, y));
    if (inputMove_.length() > 0.18f) { navPath_.clear(); hasNavGoal_ = false; }
}
void GameRuntime::setAim(float x, float y) {
    inputAim_.x = std::max(-1.f, std::min(1.f, x));
    inputAim_.y = std::max(-1.f, std::min(1.f, y));
}
void GameRuntime::setFire(bool pressed) { inputFire_ = pressed; }
void GameRuntime::setDash(bool pressed) {
    if (pressed && !inputDash_) dashQueued_ = true;
    inputDash_ = pressed;
}
void GameRuntime::setAbility(int slot, bool pressed) {
    if (slot < 0 || slot >= DI_MAX_ABILITIES) return;
    if (pressed && !inputAbility_[slot]) abilityQueued_[slot] = true;
    inputAbility_[slot] = pressed;
}
void GameRuntime::clickToMove(const math::Vec3& world) {
    pendingClick_ = true;
    pendingClickPos_ = world;
}
void GameRuntime::cameraPan(float deltaDeg) { cameraLook(deltaDeg, 0.f); }
void GameRuntime::cameraLook(float deltaYawDeg, float deltaPitchDeg) {
    camera_.applyLook(deltaYawDeg, deltaPitchDeg);
}
void GameRuntime::toggleCameraView() { camera_.toggleFirstPerson(); }
bool GameRuntime::firstPersonCamera() const { return camera_.firstPerson(); }

void GameRuntime::startModelPreview(const std::string& which) {
    if (!bootDone_) return;
    if (!openingActive_) enterOpening();
    paused_ = true;
    enemies_.clear();
    pickups_.clear();
    effects_.clear();
    player_.clearNavTarget();
    player_.setPosition(openingSpawn_);
    camera_ = player::GameCamera();
    player::CameraConfig& cfg = camera_.config();
    cfg.fovYRad = 0.95f;
    cfg.minPitchDeg = -35.f;
    cfg.maxPitchDeg = 65.f;

    // Drop input / transient animation state left over from the live session so
    // every preview starts from the same clean pose.
    inputMove_ = math::Vec2{0.f, 0.f};
    inputAim_ = math::Vec2{0.f, 0.f};
    inputFire_ = false;
    prevFire_ = false;
    inputDash_ = false;
    prevDash_ = false;
    dashQueued_ = false;
    for (int i = 0; i < DI_MAX_ABILITIES; ++i) {
        inputAbility_[i] = false;
        prevAbility_[i] = false;
        abilityQueued_[i] = false;
    }
    hasNavGoal_ = false;
    navPath_.clear();
    pendingClick_ = false;
    attackAnim_ = 0.f;
    castAnim_ = 0.f;
    heroWalkBlend_ = 0.f;
    heroWalkPhase_ = 0.f;
    heroAnimInit_ = false;
    heroAnimLast_ = openingSpawn_;
    lastAnimTime_ = time_;
    previewPose_.clear();
    previewFocus_ = openingSpawn_;

    const float baseYaw = 24.f;
    // Camera-relative input vector that makes the player face / move along a
    // world direction (0 deg = +Z, positive toward +X).
    auto cameraInputFor = [&](float worldYawDeg) {
        const float th = worldYawDeg * 0.01745329f;
        const float cy = camera_.yawDeg() * 0.01745329f;
        const float fx = std::sin(th), fz = std::cos(th);
        return math::Vec2{ fx * std::cos(cy) - fz * std::sin(cy),
                          -(fx * std::sin(cy) + fz * std::cos(cy)) };
    };
    auto setPose = [&](float walkBlend, float stride, float attack, float cast,
                       float hop, float lunge, float moved, float dist) {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "walkBlend=%.2f stride=%+.2f attack=%.2f cast=%.2f hop=%.3f lunge=%.2f moved=%.2f dist=%.2f",
                      walkBlend, stride, attack, cast, hop, lunge, moved, dist);
        previewPose_ = buf;
    };
    auto findBoarDef = [&]() -> const OpeningMobDef* {
        for (const auto& m : openingMobDefs_)
            if (m.id == "boar") return &m;
        return openingMobDefs_.empty() ? nullptr : &openingMobDefs_[0];
    };

    if (which == "boar") {
        previewMode_ = 2;
        // Place one opening boar on the flat camp ground in front of the
        // spawn, facing +Z toward the camera.
        const math::Vec3 pos{ openingSpawn_.x, world_.heightAt(openingSpawn_.x, openingSpawn_.z + 3.1f),
                              openingSpawn_.z + 3.1f };
        const OpeningMobDef* def = findBoarDef();
        if (def) {
            spawnOpeningMob(*def, pos, "preview");
            Enemy& en = enemies_.back();
            en.e.position = pos;
            en.e.targetDir = math::Vec3{ 0.f, 0.f, 1.f };
            en.e.stats.state = combat::AIState::Idle;
            en.e.stats.speed = 0.f;
            en.e.stats.aggroRange = 0.f;
            en.animPhase = 0.35f;
            en.attackAnim = 0.f;
        }
        previewFocus_ = pos;
        camera_.applyLook(baseYaw - camera_.yawDeg(), 6.f - camera_.pitchDeg());
        cfg.distance = 2.85f;
        cfg.pivotHeight = 0.80f;
        setPose(0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f);
        followCamera(1.f, true);
        return;
    }

    const bool heroWalk = which == "hero_walk";
    const bool heroAttack = which == "hero_attack";
    const bool heroCast = which == "hero_cast";
    const bool boarWalk = which == "boar_walk";
    const bool boarBite = which == "boar_bite";
    if (heroWalk || heroAttack || heroCast) {
        previewMode_ = heroWalk ? 3 : (heroAttack ? 4 : 5);
        camera_.applyLook(baseYaw - camera_.yawDeg(), 8.f - camera_.pitchDeg());
        cfg.distance = heroWalk ? 3.25f : 2.70f;
        cfg.pivotHeight = heroWalk ? 0.95f : 1.02f;
        if (heroWalk) {
            // Walk across the camp with the camera on the hero's sword side;
            // step the real simulation until a clear mid-stride frame.
            inputMove_ = cameraInputFor(baseYaw - 62.f);
            for (int i = 0; i < 90; ++i) {
                stepFixed(kFixedDt);
                rebuildInstances();
                const float stride = std::sin(heroWalkPhase_) * heroWalkBlend_;
                if (i >= 24 && heroWalkBlend_ > 0.997f && stride < -0.93f) break;
            }
            inputMove_ = math::Vec2{0.f, 0.f};
            const float dx = player_.position().x - openingSpawn_.x;
            const float dz = player_.position().z - openingSpawn_.z;
            setPose(heroWalkBlend_, std::sin(heroWalkPhase_) * heroWalkBlend_,
                    std::min(1.f, attackAnim_ / 0.26f), std::min(1.f, castAnim_ / 0.40f),
                    0.f, 0.f, std::sqrt(dx * dx + dz * dz), 0.f);
        } else if (heroAttack) {
            // Turn three-quarter to the camera so the raised sword arm reads
            // in profile, then fire one real shot.
            inputAim_ = cameraInputFor(baseYaw + 50.f);
            stepFixed(kFixedDt);
            rebuildInstances();
            inputFire_ = true;
            for (int i = 0; i < 10; ++i) {
                stepFixed(kFixedDt);
                rebuildInstances();
                if (attackAnim_ >= 0.26f) break;
            }
            inputFire_ = false;
            setPose(heroWalkBlend_, 0.f, std::min(1.f, attackAnim_ / 0.26f),
                    std::min(1.f, castAnim_ / 0.40f), 0.f, 0.f, 0.f, 0.f);
        } else {
            // Cast the class basic ability so the real cast pose and VFX play.
            inputAim_ = cameraInputFor(baseYaw - 12.f);
            stepFixed(kFixedDt);
            rebuildInstances();
            abilityCd_[0] = 0.f;
            resource_.current = resource_.maximum;
            const bool castOk = tryAbility(0);
            if (castOk) {
                for (int i = 0; i < 2; ++i) {
                    stepFixed(kFixedDt);
                    rebuildInstances();
                }
            }
            setPose(heroWalkBlend_, 0.f, std::min(1.f, attackAnim_ / 0.26f),
                    std::min(1.f, castAnim_ / 0.40f), 0.f, 0.f, 0.f, 0.f);
        }
        inputAim_ = math::Vec2{0.f, 0.f};
        followCamera(1.f, true);
        return;
    }

    if (boarWalk || boarBite) {
        previewMode_ = boarWalk ? 6 : 7;
        const OpeningMobDef* def = findBoarDef();
        if (def) {
            // The boar stands on +Z of the hero (known clear camp ground) and
            // faces -Z toward the hero; the camera watches from the side.
            const float boarDist = boarWalk ? 4.9f : 1.9f;
            const math::Vec3 bpos{ openingSpawn_.x,
                                   world_.heightAt(openingSpawn_.x, openingSpawn_.z + boarDist),
                                   openingSpawn_.z + boarDist };
            spawnOpeningMob(*def, bpos, "preview");
            {
                Enemy& en = enemies_.back();
                en.e.position = bpos;
                en.e.targetDir = math::Vec3{ 0.f, 0.f, -1.f };
                en.e.stats.state = combat::AIState::Idle;
                en.animPhase = 0.f;
                en.walkBlend = 0.f;
                en.attackAnim = 0.f;
                en.animInit = false;
            }
            player_.stats().invulnTimer = 5.f; // keep the bite frame free of hurt shake
            inputAim_ = cameraInputFor(0.f);   // hero faces +Z toward the boar
            camera_.applyLook(90.f - camera_.yawDeg(), 10.f - camera_.pitchDeg());
            cfg.distance = boarWalk ? 3.50f : 3.05f;
            cfg.pivotHeight = 0.82f;
            float moved = 0.f;
            if (boarWalk) {
                for (int i = 0; i < 40; ++i) {
                    stepFixed(kFixedDt);
                    rebuildInstances();
                    if (enemies_.empty()) break;
                    const Enemy& b = enemies_.back();
                    const float bdx = b.e.position.x - bpos.x, bdz = b.e.position.z - bpos.z;
                    moved = std::sqrt(bdx * bdx + bdz * bdz);
                    if (i >= 12 && b.walkBlend > 0.95f && std::sin(b.animPhase) > 0.93f) break;
                }
            } else {
                // Inside bite range: let the boar's own AI lunge at the hero.
                for (int i = 0; i < 120; ++i) {
                    stepFixed(kFixedDt);
                    rebuildInstances();
                    if (!enemies_.empty() && enemies_.back().attackAnim >= 0.30f) break;
                }
            }
            inputAim_ = math::Vec2{0.f, 0.f};
            const Enemy* b = enemies_.empty() ? nullptr : &enemies_.back();
            const math::Vec3 bp = b ? b->e.position : bpos;
            const int arch = std::max(0, std::min(3, b ? b->arch : 0));
            const float bscale = archetypes()[(size_t)arch].size;
            const float attack = b ? std::min(1.f, b->attackAnim / 0.28f) : 0.f;
            const float bphase = b ? b->animPhase : 0.f;
            const float bwalk = b ? b->walkBlend : 0.f;
            const float hop = std::fabs(std::sin(bphase)) * 0.045f * bscale + attack * 0.18f * bscale;
            const float lunge = attack * 0.45f * bscale;
            const float stride = std::sin(bphase) * bwalk;
            const float dx = bp.x - player_.position().x, dz = bp.z - player_.position().z;
            // Frame both combatants: midpoint between the boar and the hero.
            const math::Vec3 mid{ (bp.x + player_.position().x) * 0.5f, 0.f,
                                  (bp.z + player_.position().z) * 0.5f };
            previewFocus_ = math::Vec3{ mid.x, world_.heightAt(mid.x, mid.z), mid.z };
            setPose(bwalk, stride, attack, 0.f, hop, lunge, moved, std::sqrt(dx * dx + dz * dz));
            followCamera(1.f, true);
            return;
        }
    }

    // Default / "hero": intimate sculpted close-up.
    previewMode_ = 1;
    camera_.applyLook(baseYaw - camera_.yawDeg(), 6.f - camera_.pitchDeg());
    cfg.distance = 2.25f;
    cfg.pivotHeight = 0.98f;
    setPose(0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f);
    followCamera(1.f, true);
}

std::string GameRuntime::modelPreviewPose() const {
    return previewPose_;
}

// Follow the player with the 3D camera. In the open world the eye is kept
// above the terrain; in dungeon rooms the orbit arm is pulled in before a wall
// so the third-person view is never blocked by level geometry.
void GameRuntime::followCamera(float dt, bool snap) {
    if (previewMode_ == 1 || previewMode_ == 3 || previewMode_ == 4 || previewMode_ == 5) {
        camera_.follow(player_.position(), snap ? 1.f : dt, rng_);
        const math::Vec3 cp = camera_.position();
        camera_.clampAboveGround(world_.heightAt(cp.x, cp.z), 0.30f);
        return;
    }
    if (previewMode_ == 2 || previewMode_ == 6 || previewMode_ == 7) {
        camera_.follow(previewFocus_, snap ? 1.f : dt, rng_);
        const math::Vec3 cp = camera_.position();
        camera_.clampAboveGround(world_.heightAt(cp.x, cp.z), 0.25f);
        return;
    }
    if (snap) camera_.follow(player_.position(), 1.f, rng_);
    else     camera_.follow(player_.position(), dt, rng_);
    if (openWorldMode_) {
        const math::Vec3 cp = camera_.position();
        camera_.clampAboveGround(world_.heightAt(cp.x, cp.z),
                                 camera_.firstPerson() ? 0.12f : 0.45f);
        return;
    }
    if (camera_.firstPerson() || dungeon_.width <= 0 || dungeon_.height <= 0) return;
    const math::Vec3 pp = player_.position();
    const math::Vec3 pivot = pp + math::Vec3{ 0.f, camera_.config().pivotHeight, 0.f };
    const math::Vec3 cp = camera_.position();
    math::Vec3 off = cp - pivot;
    const float len = off.length();
    if (len < 0.5f) return;
    off = off * (1.f / len);
    float allowed = len;
    for (int s = 1; s <= 10; ++s) {
        const float d = len * (float)s / 10.f;
        const math::Vec3 p = pivot + off * d;
        const int tx = (int)std::floor(p.x / kTile + 0.5f);
        const int ty = (int)std::floor(p.z / kTile + 0.5f);
        if (tx < 0 || ty < 0 || tx >= dungeon_.width || ty >= dungeon_.height ||
            !isFloorTile(dungeon_.at(tx, ty))) {
            allowed = std::max(0.9f, len * (float)(s - 1) / 10.f - 0.35f);
            break;
        }
    }
    if (allowed < len) camera_.clampOrbit(pivot, allowed);
}

// ===========================================================================
// Simulation
// ===========================================================================
void GameRuntime::tick(float dt) {
    if (!bootDone_ || paused_ || dt <= 0.f) return;
    // Cap the incoming frame so a debugger pause or background stall cannot
    // spiral into hundreds of catch-up steps.
    if (dt > 0.25f) dt = 0.25f;

    accumulator_ += dt;
    int steps = 0;
    while (accumulator_ + 1e-6f >= kFixedDt && steps < kMaxFixedSteps) {
        stepFixed(kFixedDt);
        accumulator_ -= kFixedDt;
        ++steps;
    }
    // Drop time we could not simulate rather than simulating it forever.
    if (accumulator_ >= kFixedDt) accumulator_ = 0.f;
    if (accumulator_ < 0.f) accumulator_ = 0.f;
    interpolationAlpha_ = accumulator_ / kFixedDt;
}

void GameRuntime::stepFixed(float dt) {
    time_ += dt;
    playSeconds_ += dt;
    // Visual action pulses decay with simulation time (never saved).
    if (attackAnim_ > 0.f) attackAnim_ = std::max(0.f, attackAnim_ - dt);
    if (castAnim_ > 0.f) castAnim_ = std::max(0.f, castAnim_ - dt);
    for (auto& animEnemy : enemies_)
        if (animEnemy.attackAnim > 0.f) animEnemy.attackAnim = std::max(0.f, animEnemy.attackAnim - dt);

    // hit-stop freezes the world for a few milliseconds on big hits
    if (feedback_.update(dt) <= 0.f) return;

    for (int i = 0; i < DI_MAX_ABILITIES; ++i)
        if (abilityCd_[i] > 0.f) abilityCd_[i] = std::max(0.f, abilityCd_[i] - dt);
    loadoutMgr_.tickCooldowns(loadout_, dt);
    loadoutMgr_.tickResource(resource_, dt);
    soulAbilities_.tick(dt);

    if (ultBuffTimer_ > 0.f) ultBuffTimer_ -= dt;
    if (skillBuffTimer_ > 0.f) {
        skillBuffTimer_ -= dt;
        if (skillBuffTimer_ <= 0.f) skillBuffPct_ = 0.f;
    }
    if (potionCd_ > 0.f) potionCd_ -= dt;
    if (bossContactCd_ > 0.f) bossContactCd_ -= dt;
    if (playerHurtFlash_ > 0.f) playerHurtFlash_ -= dt;
    if (shakeAmount_ > 0.f) shakeAmount_ = std::max(0.f, shakeAmount_ - dt * 1.6f);
    noHitTimer_ += dt;

    if (saveDirtyTimer_ > 0.f) {
        saveDirtyTimer_ -= dt;
        if (saveDirtyTimer_ <= 0.f) writeSave();
    }
    autosaveTimer_ += dt;
    if (autosaveTimer_ >= 45.f) { autosaveTimer_ = 0.f; writeSave(); }

    // Cast queued or newly pressed abilities. A press latched between fixed
    // steps is never lost when the button is released before the step runs.
    for (int i = 0; i < DI_MAX_ABILITIES; ++i) {
        const bool pressed = abilityQueued_[i] || (inputAbility_[i] && !prevAbility_[i]);
        prevAbility_[i] = inputAbility_[i];
        abilityQueued_[i] = false;
        if (pressed) tryAbility(i);
    }

    updateWorldEvents(dt);
    world_.update(player_.position().x, player_.position().z);
    if (worldRevision_ != world_.streamRevision()) {
        rebuildWorldGeometry();
        if (openWorldMode_) {
            if (openingActive_) {
                // Model previews step the real simulation, so keep wild packs
                // out of the preview stage while paused on the turntable.
                if (!(paused_ && previewMode_ != 0)) populateOpeningWilds();
            } else {
                populateOpenWorld();
            }
        }
        worldRevision_ = world_.streamRevision();
    }
    const int weatherBiome = openWorldMode_
        ? world_.biomeAtWorld(player_.position().x, player_.position().z)
        : region_;
    currentWeather_ = world_.weatherForBiome(weatherBiome, (double)time_);
    updateAudioState(dt);
    updateRemotes(dt);

    if (dead_) {
        followCamera(dt);
        updateEffects(dt);
        return;
    }

    // Companions bond while summoned; their passives feed the rest of the frame.
    pets_.update(dt * (1.f + building_.bonuses().petBond), true);

    // Hunting: refresh this level's tracks and advance any active stalk.
    rebuildHuntingTracks();
    hunting_.update(dt, huntingContext());

    // Gathering: refresh the level's resource sites and advance a harvest.
    rebuildGatherSites();
    gathering_.update(dt, gatheringContext());

    // Spaceship: stage installation advances while the ship is being built.
    ship_.update(dt);

    // Vehicles: stamina regen, trip progress, then region/planet arrival.
    travel_.update(dt);
    {
        const int arrival = travel_.takeArrival();
        if (arrival >= 0 && !spireMode_) travel(arrival);
        const uint64_t planetArrival = travel_.takeSpaceArrival();
        if (planetArrival != 0 && !spireMode_) enterPlanet(planetArrival);
    }

    // Planet hazards tick once a second while you are on the surface.
    if (planetActive_ && planet_.hazard > 0.f) {
        hazardTimer_ += dt;
        if (hazardTimer_ >= 1.f) {
            hazardTimer_ -= 1.f;
            damagePlayer(planet_.hazard, player_.position());
        }
    }

    // Bazaar: lots restock on their own timers.
    bazaar_.update(dt);

    // Compendium: fold live collection counts into tier rewards each second.
    compendiumTimer_ += dt;
    if (compendiumTimer_ >= 1.f) {
        compendiumTimer_ = 0.f;
        compendiumSync();
    }

    // Building: advance construction and collect production income.
    building_.update(dt);
    for (const auto& entry : building_.incomeStacks()) {
        gathering_.grantResource(entry.first, entry.second);
    }
    if (!building_.incomeStacks().empty()) building_.clearIncome();

    // Fishing owns the frame while a line is out: movement and combat pause,
    // the camera keeps following and effects/audio keep running.
    if (fishing_.busy() || fishing_.awaitingDecision()) {
        updateFishing(dt);
        followCamera(dt);
        updateEffects(dt);
        updateAudioState(dt);
        return;
    }

    // An open NPC dialogue pauses movement and combat; the camera, effects and
    // NPC reaction timers keep running so the 3D scene stays alive.
    if (openWorldMode_ && dialogueNpc_ != -1) {
        for (auto& npc : openingNpcs_)
            if (npc.react > 0.f) npc.react = std::max(0.f, npc.react - dt);
        followCamera(dt);
        updateEffects(dt);
        updateAudioState(dt);
        return;
    }

    updateMovement(dt);
    updateCombat(dt);
    updateEnemies(dt);
    updateBoss(dt);
    updateProjectiles(dt);
    updateEffects(dt);
    updatePickups(dt);
    updateInteraction();
    if (openWorldMode_ && openingActive_) updateOpening(dt);

    // slow out-of-combat recovery
    if (noHitTimer_ > 3.f && player_.stats().health < player_.stats().maxHealth)
        player_.heal(player_.stats().maxHealth * 0.035f * dt);
    if (resource_.current < resource_.maximum && resource_.regenPerSec <= 0.f)
        resource_.current = std::min(resource_.maximum, resource_.current + resource_.maximum * 0.045f * dt);
}

void GameRuntime::updateMovement(float dt) {
    player::InputState in;
    in.move = inputMove_;
    in.aim = inputAim_;
    in.fire = inputFire_;
    in.dashPressed = dashQueued_ || (inputDash_ && !prevDash_);
    prevDash_ = inputDash_;
    dashQueued_ = false;
    in.interactPressed = false;
    in.cameraYawDeg = camera_.yawDeg();

    // ---- click-to-move pathing -------------------------------------------
    if (pendingClick_) {
        pendingClick_ = false;
        hasNavGoal_ = true;
        navPath_.clear();
        if (!openWorldMode_ && nav_)
            navPath_ = nav_->findPath(player_.position(), pendingClickPos_);
        pathRepathTimer_ = 1.4f;
    }

    if (hasNavGoal_) {
        if (!navPath_.empty()) {
            math::Vec3 wp = navPath_.front();
            math::Vec3 to = wp - player_.position(); to.y = 0;
            if (to.length() < 0.75f) navPath_.erase(navPath_.begin());
        }

        pathRepathTimer_ -= dt;
        if (navPath_.empty() && pathRepathTimer_ <= 0.f) {
            pathRepathTimer_ = 1.0f;
            if (!openWorldMode_ && nav_) {
                auto fresh = nav_->findPath(player_.position(), pendingClickPos_);
                if (!fresh.empty()) navPath_ = std::move(fresh);
            }
        }

        // Follow the next waypoint when we have one; otherwise push straight
        // at the goal so a click is never silently ignored. A* legitimately
        // fails when the destination sits on unwalkable geometry (a boss
        // corpse pressed into a wall, for example) — input must still respond.
        const math::Vec3 aim = navPath_.empty() ? pendingClickPos_ : navPath_.front();
        math::Vec3 to = aim - player_.position();
        to.y = 0.f;
        if (to.length() > 0.6f) {
            in.clickToMove = true;
            in.hasMouseWorld = true;
            in.mouseWorld = aim;
            in.navClick = true;
            in.navWorld = aim;
        } else if (navPath_.empty()) {
            hasNavGoal_ = false;
        }
    }

    // ---- auto-aim when no right-stick / cursor is given --------------------
    // Auto-aim whenever the player is not steering with the right stick, even
    // while click-to-move navigation is active. Otherwise a stationary player
    // keeps firing along the last movement direction and misses nearby targets.
    if (camera_.firstPerson()) {
        // First person aims along the camera's horizontal look ray.
        const math::Vec3 pp = player_.position();
        in.hasMouseWorld = true;
        in.mouseWorld = pp + camera_.forwardHoriz() * 12.f;
    } else if (inputAim_.length() <= 0.18f) {
        const math::Vec3 pp = player_.position();
        float best = 18.f * 18.f;
        const Enemy* target = nullptr;
        for (const auto& en : enemies_) {
            if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
            float d = (en.e.position - pp).lengthSq();
            if (d < best) { best = d; target = &en; }
        }
        if (target) { in.hasMouseWorld = true; in.mouseWorld = target->e.position; }
    }

    // ---- stats driven by level / affixes ----------------------------------
    auto& st = player_.stats();
    const float baseSpeed = classDef_ ? classDef_->movementSpeed : 4.8f;
    float animalSpeed = 0.f;
    for (const auto& id : tamedAnimals_)
        if (const auto* a = animals::find(id)) animalSpeed += a->companionSpeed;
    const auto perkStats = progression::PerkLibrary::instance().aggregate(chosenPerks_);
    auto perkValue = [&](const char* key) {
        const auto it = perkStats.find(key);
        return it == perkStats.end() ? 0.f : it->second;
    };
    st.moveSpeed = baseSpeed * affixSpeed_ *
                   (1.f + travel_.speedBonus() + animalSpeed + perkValue("speed") +
                    pets_.bonus().speed)
                 * (ultBuffTimer_ > 0.f ? 1.30f : 1.f);

    // ---- integrate + resolve against the tile grid -------------------------
    const math::Vec3 before = player_.position();
    player_.update(dt, in);
    // A successful dash leaves dashTimer parked exactly at dashCooldown.
    if (in.dashPressed && st.dashTimer >= st.dashCooldown - 1e-3f)
        postSound(audio::Sound::Dash, player_.position(), 0.5f, rng_.rangeF(0.94f, 1.1f));

    math::Vec3 after = player_.position();
    after.y = 0.f;
    if (openWorldMode_) {
        float tx = after.x, tz = after.z;
        if (!world_.resolveMove(before.x, before.z, tx, tz)) {
            // Slide along the free axis; never enter water or an unloaded chunk.
            tx = after.x; tz = before.z;
            if (!world_.resolveMove(before.x, before.z, tx, tz)) {
                tx = before.x; tz = after.z;
                if (!world_.resolveMove(before.x, before.z, tx, tz)) {
                    tx = before.x; tz = before.z;
                }
            }
        }
        player_.setPosition(math::Vec3(tx, world_.heightAt(tx, tz), tz));
        // Click-to-move outdoors stays live until the destination is reached,
        // so one tap actually walks the hero across the streamed terrain.
        if (hasNavGoal_) {
            const math::Vec3 ppNow = player_.position();
            const float gx = pendingClickPos_.x - ppNow.x;
            const float gz = pendingClickPos_.z - ppNow.z;
            if (gx * gx + gz * gz <= 0.36f) {
                hasNavGoal_ = false;
                navPath_.clear();
            }
        }
    } else if (!walkableWorld(after)) {
        const math::Vec3 sx{after.x, 0.f, before.z};
        const math::Vec3 sz{before.x, 0.f, after.z};
        if (walkableWorld(sx))      player_.setPosition(sx);
        else if (walkableWorld(sz)) player_.setPosition(sz);
        else                        player_.setPosition(math::Vec3(before.x, 0.f, before.z));
        pathRepathTimer_ = 0.f; // blocked: recut the path next frame
    }

    followCamera(dt);
}

bool GameRuntime::walkableWorld(const math::Vec3& p) const {
    if (openWorldMode_) return world_.standableAt(p.x, p.z);
    if (!nav_) return true;
    const int tx = (int)std::floor(p.x / kTile + 0.5f);
    const int ty = (int)std::floor(p.z / kTile + 0.5f);
    return nav_->walkable(tx, ty);
}

void GameRuntime::queuePath(const math::Vec3& goal) {
    if (openWorldMode_ || !nav_) return;
    navPath_ = nav_->findPath(player_.position(), goal);
    hasNavGoal_ = true;
    pathRepathTimer_ = 1.4f;
}

math::Vec3 GameRuntime::snapWalkable(const math::Vec3& p) const {
    if (openWorldMode_) return p;
    if (walkableWorld(p) || !nav_) return p;
    const int cx = (int)std::floor(p.x / kTile + 0.5f);
    const int cy = (int)std::floor(p.z / kTile + 0.5f);
    for (int r = 1; r <= 6; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                const bool edge = (dx == -r || dx == r || dy == -r || dy == r);
                if (!edge || !nav_->walkable(cx + dx, cy + dy)) continue;
                return math::Vec3((float)(cx + dx) * kTile, 0.f, (float)(cy + dy) * kTile);
            }
        }
    }
    return p;
}

// ---------------------------------------------------------------------------
void GameRuntime::updateCombat(float dt) {
    weaponSys_.update(weapon_, dt);

    if (weapon_.reloading && !prevReloading_)
        postSound(audio::Sound::Reload, aimOrigin(), 0.5f, rng_.rangeF(0.95f, 1.08f));
    prevReloading_ = weapon_.reloading;

    const bool fireEdge = inputFire_ && !prevFire_;
    prevFire_ = inputFire_;

    if (inputFire_) {
        weaponSys_.fire(weapon_, aimOrigin(), player_.aimDir(), rng_,
            [this](const combat::ProjectileSpec& spec) {
                attackAnim_ = 0.34f;   // weapon-fire pose / thrust
                auto* p = playerProj_.spawn();
                if (!p) return;
                p->position = spec.origin;
                p->velocity = spec.velocity;
                p->damage = spec.damage * playerDamageMult();
                p->damageType = spec.damageType;
                p->radius = spec.radius;
                p->lifetime = spec.lifetime;
                p->pierce = spec.pierce;
                p->explodeDmg = spec.explodeDmg * playerDamageMult();
                p->explodeRadius = spec.explodeRadius;
                p->color = spec.color;
                p->charmId = spec.charmId;
                p->ownerTag = "player";
            });
        if (fireEdge) {
            attackAnim_ = 0.34f;
            const math::Vec3 flashPos = aimOrigin();
            const math::Vec3 flashAim = player_.aimDir();
            // Compact warm muzzle burst; no floating spark cubes and no
            // giant unlit ball in front of the hero's face. Alpha-blended so
            // the colour reads in daylight instead of clipping to white.
            (void)flashAim;
            Effect fx;
            fx.pos = flashPos;
            fx.dur = 0.10f;
            fx.size0 = 0.16f;
            fx.size1 = 0.04f;
            fx.rgba = withAlpha(rgb(255, 178, 86), 220);
            fx.mesh = DI_MESH_SPHERE;
            fx.flags = DI_FLAG_UNLIT;
            fx.additive = false;
            effects_.push_back(fx);

            audio::Sound report = audio::Sound::GunShot;
            switch (weapon_.kind) {
                case combat::WeaponKind::Shotgun:
                case combat::WeaponKind::Launcher: report = audio::Sound::GunShotHeavy; break;
                case combat::WeaponKind::Staff:    report = audio::Sound::CastFire; break;
                case combat::WeaponKind::Wand:     report = audio::Sound::CastFrost; break;
                case combat::WeaponKind::Bow:      report = audio::Sound::BowShot; break;
                case combat::WeaponKind::Crossbow: report = audio::Sound::BowShot; break;
                case combat::WeaponKind::Cannon:   report = audio::Sound::GunShotHeavy; break;
                default: break;
            }
            postSound(report, aimOrigin(), 0.6f, rng_.rangeF(0.94f, 1.1f));
        }
    }

    // damage-over-time on the player
    const float dot = playerStatus_.update(dt);
    if (dot > 0.f) damagePlayer(dot, player_.position());
}

bool GameRuntime::tryAbility(int slot) {
    if (slot < 0 || slot >= DI_MAX_ABILITIES || dead_) return false;
    // A new hero starts with the basic shot plus the first ability; the rest
    // unlock when the camp tutorial is finished so the HUD is not a wall of
    // buttons the player has no context for yet.
    if (openingActive_ && !openingComplete_ && slot > 1) {
        const auto& locked = loadout_.active[slot];
        const auto* ldef = locked.skillId.empty()
            ? nullptr : progression::SkillLibrary::instance().find(locked.skillId);
        toast(DI_EVENT_INFO, "Locked — finish the camp tutorial to unlock %s.",
              ldef ? ldef->name.c_str() : "this ability");
        postSound(audio::Sound::UIError, player_.position(), 0.3f, 1.f);
        return false;
    }
    if (abilityCd_[slot] > 0.f) {
        postSound(audio::Sound::UIError, player_.position(), 0.3f, 1.f);
        return false;
    }
    if (!loadoutMgr_.tryCast(loadout_, slot, resource_)) {
        postSound(audio::Sound::UIError, player_.position(), 0.35f, 1.08f);
        return false;
    }

    const auto& as = loadout_.active[slot];
    const auto* def = progression::SkillLibrary::instance().find(as.skillId);
    if (!def) return true;

    const size_t rankIndex = def->ranks.empty() ? 0 :
        (size_t)std::max(0, std::min((int)def->ranks.size() - 1, as.rank));
    const float rankMult = def->ranks.empty() ? 1.f : def->ranks[rankIndex].damageMult;
    const float cdMult   = def->ranks.empty() ? 1.f : def->ranks[rankIndex].cooldownMult;

    abilityCd_[slot] = def->cooldown * cdMult;
    abilityCdMax_[slot] = def->cooldown * cdMult;

    const math::Vec3 pp = player_.position();

    const progression::SkillBehaviour& b = def->behaviour;
    const math::Vec3 aim = player_.aimDir();
    const combat::DamageType dtype = combatDamageType(def->damageType);
    const bool crit = rng_.range01() < player_.stats().critChance;
    const float base = def->baseDamage * rankMult * playerDamageMult() *
                       (crit ? player_.stats().critMult : 1.f);

    auto hitEnemy = [&](Enemy& en, float dmg) {
        const float applied = damageEnemy(en, dmg, crit, dtype);
        feedback_.addDamageNumber(en.e.position + math::Vec3(0.f, 1.5f, 0.f), applied, crit,
                                  crit ? "#FBBF24" : "#FFFFFF");
    };
    auto area = [&](const math::Vec3& origin, float hitR, bool cone) {
        int hits = 0;
        for (auto& en : enemies_) {
            if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
            const math::Vec3 delta = en.e.position - origin;
            if (delta.lengthSq() > (hitR + 1.0f) * (hitR + 1.0f)) continue;
            if (cone) {
                math::Vec3 to = en.e.position - pp; to.y = 0.f;
                if (to.length() > 1e-3f && to.normalized().dot(aim) < 0.15f) continue;
            }
            hitEnemy(en, base);
            ++hits;
        }
        return hits;
    };

    const std::string tintHex = classDef_ ? classDef_->resourceColorHex : "#A5854C";
    const uint32_t tint = parseHex(tintHex, rgb(255, 214, 130));
    math::Vec3 vfxCenter = pp;
    float vfxRadius = std::max(1.2f, b.blastRadius);
    uint32_t vfxMesh = DI_MESH_CYLINDER;

    switch (b.verb) {
    case progression::SkillVerb::Projectile: {
        for (int i = 0; i < b.projectiles; ++i) {
            const float spread = b.projectiles > 1
                ? ((float)i - (float)(b.projectiles - 1) * 0.5f) * std::max(0.02f, b.spread)
                : 0.f;
            const float cs = std::cos(spread), sn = std::sin(spread);
            const math::Vec3 dir{ aim.x * cs - aim.z * sn, 0.f, aim.x * sn + aim.z * cs };
            if (auto* p = playerProj_.spawn()) {
                p->position = aimOrigin();
                p->prevPosition = p->position;
                p->velocity = dir.normalized() * b.speed;
                p->damage = base;
                p->damageType = dtype;
                p->radius = 0.55f;
                p->lifetime = 1.8f;
                p->pierce = b.pierce;
                p->color = tintHex;
                p->ownerTag = "player";
            }
        }
        vfxCenter = pp;
        vfxRadius = 0.9f;
        break;
    }
    case progression::SkillVerb::Nova:
        area(pp, b.blastRadius, false);
        vfxMesh = DI_MESH_CYLINDER;
        break;
    case progression::SkillVerb::Beam: {
        // A line, not a point: project each enemy onto the aim ray and keep it
        // when it falls inside both the length and the half-width.
        const float length = std::max(4.f, std::min(14.f, def->range > 0.f ? def->range : 10.f));
        const float halfWidth = std::max(0.6f, b.blastRadius * 0.5f);
        for (auto& en : enemies_) {
            if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
            const math::Vec3 delta = en.e.position - pp;
            const float along = delta.x * aim.x + delta.z * aim.z;
            if (along < 0.f || along > length) continue;
            const math::Vec3 perp{ delta.x - aim.x * along, 0.f, delta.z - aim.z * along };
            if (perp.length() > halfWidth) continue;
            hitEnemy(en, base);
        }
        vfxCenter = pp;
        vfxRadius = 1.1f;
        vfxMesh = DI_MESH_CYLINDER;
        break;
    }
    case progression::SkillVerb::Chain: {
        math::Vec3 from = pp;
        std::set<size_t> used;
        float dmg = base;
        const float jumpRange = 7.5f;
        for (int jump = 0; jump < std::max(1, b.chains); ++jump) {
            size_t best = SIZE_MAX;
            float bestDist = jumpRange * jumpRange;
            for (size_t i = 0; i < enemies_.size(); ++i) {
                if (used.count(i)) continue;
                const Enemy& en = enemies_[i];
                if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
                const float d = (en.e.position - from).lengthSq();
                if (d < bestDist) { bestDist = d; best = i; }
            }
            if (best == SIZE_MAX) break;
            used.insert(best);
            hitEnemy(enemies_[best], dmg);
            from = enemies_[best].e.position;
            dmg *= 0.8f;
        }
        vfxCenter = from;
        vfxMesh = DI_MESH_CYLINDER;
        break;
    }
    case progression::SkillVerb::Melee:
        area(pp, std::max(2.5f, def->range), true);
        break;
    case progression::SkillVerb::Dash: {
        // Step the leap in small increments so water and unloaded chunks block
        // a dash instead of teleporting the player through them.
        const int steps = std::max(1, (int)std::ceil(b.dashDistance / 0.5f));
        math::Vec3 cur = pp;
        for (int s = 0; s < steps; ++s) {
            const math::Vec3 next = cur + aim * (b.dashDistance / (float)steps);
            if (!walkableWorld(next)) break;
            cur = next;
        }
        player_.setPosition(cur);
        player_.stats().invulnTimer = std::max(player_.stats().invulnTimer, 0.35f);
        if (def->baseDamage > 0.f) area((pp + cur) * 0.5f, std::max(2.f, b.blastRadius), false);
        vfxCenter = cur;
        vfxRadius = std::max(1.2f, b.blastRadius * 0.8f);
        break;
    }
    case progression::SkillVerb::Heal:
        player_.heal(player_.stats().maxHealth * b.healPct);
        player_.stats().invulnTimer = std::max(player_.stats().invulnTimer, 0.5f);
        break;
    case progression::SkillVerb::Shield:
        player_.stats().invulnTimer = std::max(player_.stats().invulnTimer, b.shieldSeconds);
        if (def->baseDamage > 0.f) area(pp, std::max(2.f, b.blastRadius), false);
        vfxMesh = DI_MESH_CYLINDER;
        break;
    case progression::SkillVerb::Buff:
        skillBuffTimer_ = std::max(skillBuffTimer_, b.buffSeconds);
        skillBuffPct_ = std::max(skillBuffPct_, b.buffDamagePct);
        break;
    case progression::SkillVerb::Dot: {
        Effect fx;
        fx.pos = pp + aim * std::max(3.f, std::min(9.f, def->range > 0.f ? def->range : 5.f));
        fx.pos.y = 0.f;
        fx.dur = b.dotSeconds;
        fx.triggerAt = std::max(0.15f, def->castTime);
        fx.radius = b.blastRadius;
        fx.damage = b.dotDps * b.dotSeconds;
        fx.hitsEnemies = true;
        fx.damageType = dtype;
        fx.mesh = DI_MESH_CYLINDER;
        fx.rgba = withAlpha(tint, 190);
        fx.flags = DI_FLAG_UNLIT;
        fx.additive = false;
        effects_.push_back(fx);
        vfxCenter = fx.pos;
        vfxRadius = b.blastRadius;
        vfxMesh = DI_MESH_CYLINDER;
        break;
    }
    case progression::SkillVerb::Passive:
        // Passives occupy no cast slot (the loadout rejects them by category);
        // their effect is applied at loadout build. Handled for exhaustiveness.
        break;
    case progression::SkillVerb::None:
        break;
    }

    // Ultimates keep their global empower on top of their verb.
    if (def->category == progression::SkillCategory::Ultimate) {
        ultBuffTimer_ = std::max(ultBuffTimer_, def->duration > 0.f ? def->duration : 8.f);
        camera_.shake(0.4f, 3.5f);
    }

    const bool ultCast = def->category == progression::SkillCategory::Ultimate;
    if (b.verb != progression::SkillVerb::Dot) {
        // Ground shockwave ring: flat expanding disc, tinted with the class
        // colour instead of a white ball wrapped around the hero.
        Effect fx;
        fx.pos = vfxCenter;
        fx.dur = (b.verb == progression::SkillVerb::Shield ||
                  b.verb == progression::SkillVerb::Nova) ? 0.65f : 0.46f;
        fx.size0 = std::max(0.45f, vfxRadius * 0.32f);
        fx.size1 = std::max(1.25f, vfxRadius * (ultCast ? 1.10f : 0.92f));
        fx.rgba = withAlpha(tint, ultCast ? 230 : 200);
        fx.mesh = vfxMesh;
        fx.flags = DI_FLAG_UNLIT;
        fx.additive = false;
        effects_.push_back(fx);
        // Embers that lift off the ring so the cast reads in 3D.
        const int sparks = ultCast ? 10 : 5;
        for (int i = 0; i < sparks; ++i) {
            const float a = (float)i / (float)sparks * 6.28318f + time_ * 0.7f;
            const float r = (b.verb == progression::SkillVerb::Projectile ||
                             b.verb == progression::SkillVerb::Beam)
                ? 0.28f : std::max(0.7f, vfxRadius * 0.55f);
            Effect s;
            s.pos = math::Vec3{ vfxCenter.x + std::cos(a) * r,
                                vfxCenter.y + 0.35f + (float)(i % 3) * 0.28f,
                                vfxCenter.z + std::sin(a) * r };
            s.dur = 0.34f + 0.05f * (float)(i % 3);
            s.size0 = 0.12f;
            s.size1 = 0.04f;
            s.rgba = withAlpha(shade(tint, 1.08f), 230);
            s.mesh = DI_MESH_BOX;
            s.flags = DI_FLAG_UNLIT;
            s.additive = false;
            effects_.push_back(s);
        }
        // Beams become a line of bright motes along the aim ray.
        if (b.verb == progression::SkillVerb::Beam) {
            const float length = std::max(4.f, std::min(14.f, def->range > 0.f ? def->range : 10.f));
            for (int i = 0; i < 7; ++i) {
                const float d = length * ((float)i + 0.5f) / 7.f;
                Effect s;
                s.pos = pp + aim * d + math::Vec3{ 0.f, 0.95f, 0.f };
                s.dur = 0.42f;
                s.size0 = 0.30f;
                s.size1 = 0.10f;
                s.rgba = withAlpha(shade(tint, 1.06f), 215);
                s.mesh = DI_MESH_SPHERE;
                s.flags = DI_FLAG_UNLIT;
                s.additive = false;
                effects_.push_back(s);
            }
        }
    }

    feedback_.shake(0.08f, def->category == progression::SkillCategory::Ultimate ? 3.5f : 1.4f);

    audio::Sound cue = audio::Sound::CastHoly;
    switch (b.verb) {
        case progression::SkillVerb::Dash:   cue = audio::Sound::Dash;       break;
        case progression::SkillVerb::Heal:   cue = audio::Sound::Heal;       break;
        case progression::SkillVerb::Shield: cue = audio::Sound::CastHoly;   break;
        case progression::SkillVerb::Beam:   cue = audio::Sound::CastShock;  break;
        case progression::SkillVerb::Dot:    cue = audio::Sound::CastShadow; break;
        case progression::SkillVerb::Buff:   cue = audio::Sound::CastFire;   break;
        case progression::SkillVerb::Nova:
        case progression::SkillVerb::Chain:
        case progression::SkillVerb::Projectile:
        case progression::SkillVerb::Melee:
        case progression::SkillVerb::Passive:
        case progression::SkillVerb::None:
            cue = def->category == progression::SkillCategory::Ultimate
                      ? audio::Sound::Ultimate : audio::Sound::CastHoly;
            break;
    }
    postSound(cue, pp,
              def->category == progression::SkillCategory::Ultimate ? 1.f : 0.7f,
              rng_.rangeF(0.95f, 1.07f));
    // Visual cast pose (raised arms + orb) so every ability cast reads clearly.
    castAnim_ = std::max(castAnim_, 0.55f);
    return true;
}

// ---------------------------------------------------------------------------
void GameRuntime::postSound(audio::Sound id, const math::Vec3& at,
                            float gain, float pitch) {
    const math::Vec3 campos = camera_.position();
    math::Vec3 to = at - campos;
    const float dist = to.length();
    // Inverse-ish falloff: full strength nearby, never fully silent so a
    // far-off boss roar still reads as atmosphere.
    const float fade = std::max(0.18f, std::min(1.f, 1.f - dist / 42.f));
    float pan = 0.f;
    if (dist > 0.5f) {
        // Horizontal right vector derived from where the camera looks
        // (camera -> player), then projected onto the sound direction.
        math::Vec3 fwd = player_.position() - campos;
        fwd.y = 0.f;
        if (fwd.lengthSq() > 1e-4f && to.lengthSq() > 1e-6f) {
            fwd = fwd.normalized();
            const math::Vec3 right(-fwd.z, 0.f, fwd.x);
            to.y = 0.f;
            pan = to.normalized().dot(right);
        }
    }
    audio_.post(id, gain * fade, pitch, std::max(-1.f, std::min(1.f, pan)));
}

void GameRuntime::updateAudioState(float dt) {
    // Combat detection: any live enemy closing in keeps the music hot; the
    // timer is the hysteresis so the score does not flap at the edge.
    const math::Vec3 pp = player_.position();
    bool threat = false;
    for (const auto& en : enemies_) {
        if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
        if ((en.e.position - pp).lengthSq() < 26.f * 26.f) { threat = true; break; }
    }
    if (threat || playerHurtFlash_ > 0.f) combatTimer_ = 4.f;
    else if (combatTimer_ > 0.f) combatTimer_ = std::max(0.f, combatTimer_ - dt);
    const bool inCombat = combatTimer_ > 0.f;
    audio_.setInCombat(inCombat);
    audio_.setAmbient(ambientForRegion(region_));

    using audio::MusicMood;
    MusicMood mood = MusicMood::Explore;
    if (dead_)                 mood = MusicMood::Death;
    else if (bossIndex_ >= 0 && (size_t)bossIndex_ < enemies_.size() &&
             enemies_[(size_t)bossIndex_].e.stats.hp > 0.f &&
             enemies_[(size_t)bossIndex_].e.stats.state != combat::AIState::Dead)
                               mood = MusicMood::Boss;
    else if (spireMode_)       mood = inCombat ? MusicMood::Combat : MusicMood::Spire;
    else if (inCombat)         mood = MusicMood::Combat;
    audio_.setMusic(mood);
}

// ---------------------------------------------------------------------------
// Duels — best-of-N rounds against an authored duelist. Entry snapshots the
// current level, exit restores it; the duelist is an ordinary Enemy driven by
// EnemyAI, so the normal weapon/projectile/resistance/damage path is used.
int GameRuntime::duelOpponentCount() const { return (int)duelOpponents().size(); }

bool GameRuntime::startDuel(int opponentIndex) {
    if (!bootDone_ || dead_ || duelMode_) return false;
    if (opponentIndex < 0 || opponentIndex >= duelOpponentCount()) return false;
    beginDuel(opponentIndex, false);
    return true;
}

void GameRuntime::beginDuel(int opponentIndex, bool resumed) {
    if (opponentIndex < 0 || opponentIndex >= duelOpponentCount()) return;
    const DuelOpponentDef& def = duelOpponents()[(size_t)opponentIndex];

    duelSavedEnemies_ = enemies_;
    duelSavedBoss_ = boss_ ? std::make_unique<combat::BossInstance>(*boss_) : nullptr;
    duelSavedBossIndex_ = bossIndex_;
    duelSavedHealth_ = player_.stats().health;
    duelStartPos_ = player_.position();
    duelOpponentId_ = def.id;
    duelOpponentIndex_ = opponentIndex;
    duelPlayerWins_ = 0;
    duelOpponentWins_ = 0;
    duelRound_ = 1;
    duelMode_ = true;
    duelEnemyIndex_ = -1;

    enemies_.clear();
    boss_.reset();
    bossIndex_ = -1;
    player_.stats().health = player_.stats().maxHealth;
    player_.setPosition(duelStartPos_);
    player_.clearNavTarget();
    spawnDuelOpponent();
    resetDuelRound();

    if (!resumed) {
        toast(DI_EVENT_INFO, "Duel: %s — first to %d rounds. The loser loses nothing.",
              def.name.c_str(), duelRules().roundsToWin);
    }
    postSound(audio::Sound::QuestAccept, player_.position(), 0.8f, 1.08f);
    saveDirtyTimer_ = 20.f;
}

void GameRuntime::spawnDuelOpponent() {
    if (duelOpponentIndex_ < 0 || duelOpponentIndex_ >= duelOpponentCount()) return;
    const DuelOpponentDef& def = duelOpponents()[(size_t)duelOpponentIndex_];

    math::Vec3 dir = player_.aimDir();
    dir.y = 0.f;
    if (dir.length() < 1e-3f) dir = math::Vec3(0.f, 0.f, 1.f);
    math::Vec3 pos = snapWalkable(duelStartPos_ + dir * 7.f);
    if ((pos - duelStartPos_).length() < 3.f)
        pos = snapWalkable(duelStartPos_ + math::Vec3(0.f, 0.f, 7.f));
    duelOpponentStartPos_ = pos;

    Enemy en;
    en.e.typeId = def.id;
    en.e.position = pos;
    en.e.stats.maxHp = (float)def.health;
    en.e.stats.hp = (float)def.health;
    en.e.stats.dmg = def.damage;
    en.e.stats.speed = def.speed;
    en.e.stats.aggroRange = 60.f;
    en.e.stats.attackRange = def.attackRange;
    en.e.stats.ranged = def.ranged;
    en.e.stats.fireRate = def.fireRate;
    en.e.stats.projSpeed = def.projectileSpeed;
    en.e.stats.state = combat::AIState::Idle;
    en.e.fireTimer = def.fireRate;
    en.elite = true;
    en.xp = 0.f;
    en.goldMin = 0.f;
    en.goldMax = 0.f;
    enemies_.push_back(en);
    duelEnemyIndex_ = (int)enemies_.size() - 1;
}

void GameRuntime::resetDuelRound() {
    if (!duelMode_ || duelEnemyIndex_ < 0 || (size_t)duelEnemyIndex_ >= enemies_.size()) return;
    Enemy& en = enemies_[(size_t)duelEnemyIndex_];
    en.e.stats.hp = en.e.stats.maxHp;
    en.e.stats.state = combat::AIState::Idle;
    en.e.position = duelOpponentStartPos_;
    en.e.fireTimer = en.e.stats.fireRate;
    en.corpseTimer = 0.f;
    en.hitFlash = 0.f;

    player_.stats().health = player_.stats().maxHealth;
    player_.stats().invulnTimer = 1.0f;
    player_.setPosition(duelStartPos_);
    player_.clearNavTarget();
    playerProj_.killAll();
    enemyProj_.killAll();
}

void GameRuntime::resolveDuelRound(bool playerWon) {
    if (!duelMode_) return;
    if (playerWon) ++duelPlayerWins_;
    else ++duelOpponentWins_;

    const int need = duelRules().roundsToWin;
    if (duelPlayerWins_ >= need || duelOpponentWins_ >= need) {
        endDuel(duelPlayerWins_ >= need);
        return;
    }
    ++duelRound_;
    resetDuelRound();
    toast(playerWon ? DI_EVENT_QUEST : DI_EVENT_DANGER,
          playerWon ? "Round won — %d to %d. Round %d."
                    : "Round lost — %d to %d. Round %d.",
          duelPlayerWins_, duelOpponentWins_, duelRound_);
}

void GameRuntime::endDuel(bool won) {
    if (!duelMode_) return;
    const DuelOpponentDef* def = nullptr;
    if (duelOpponentIndex_ >= 0 && duelOpponentIndex_ < duelOpponentCount())
        def = &duelOpponents()[(size_t)duelOpponentIndex_];

    if (won && def) {
        gold_ += def->rewardGold;
        awardXp(def->rewardXp);
        toast(DI_EVENT_QUEST, "Duel won — %s yields %d gold.",
              def->name.c_str(), def->rewardGold);
        postSound(audio::Sound::QuestComplete, player_.position(), 0.9f, 1.05f);
    } else {
        toast(DI_EVENT_INFO, "Duel lost. Nothing was taken — you keep everything.");
    }

    enemies_ = std::move(duelSavedEnemies_);
    duelSavedEnemies_.clear();
    boss_ = std::move(duelSavedBoss_);
    bossIndex_ = duelSavedBossIndex_;
    duelSavedBossIndex_ = -1;
    player_.setPosition(duelStartPos_);
    player_.stats().health = std::min(player_.stats().maxHealth,
                                      std::max(1.f, duelSavedHealth_));
    player_.stats().invulnTimer = 1.0f;
    player_.clearNavTarget();
    playerProj_.killAll();
    enemyProj_.killAll();

    duelMode_ = false;
    duelOpponentIndex_ = -1;
    duelEnemyIndex_ = -1;
    duelPlayerWins_ = 0;
    duelOpponentWins_ = 0;
    duelRound_ = 1;
    duelOpponentId_.clear();
    saveDirtyTimer_ = 20.f;
}

void GameRuntime::leaveDuel() {
    endDuel(false);
}

bool GameRuntime::restoreDuelFromSave() {
    if (!duelResumePending_) return false;
    duelResumePending_ = false;
    int index = -1;
    for (int i = 0; i < duelOpponentCount(); ++i) {
        if (duelOpponents()[(size_t)i].id == duelResumeOpponent_) { index = i; break; }
    }
    if (index < 0) return false;
    beginDuel(index, true);
    duelPlayerWins_ = std::max(0, duelResumePlayerWins_);
    duelOpponentWins_ = std::max(0, duelResumeOpponentWins_);
    duelRound_ = std::max(1, duelResumeRound_);
    player_.stats().health = std::max(1.f, std::min(player_.stats().maxHealth,
                                                    duelResumePlayerHealth_));
    if (duelEnemyIndex_ >= 0 && (size_t)duelEnemyIndex_ < enemies_.size()) {
        Enemy& en = enemies_[(size_t)duelEnemyIndex_];
        en.e.stats.hp = std::max(1.f, std::min(en.e.stats.maxHp, duelResumeOpponentHealth_));
    }
    toast(DI_EVENT_INFO, "Duel resumed: %s — %d to %d, round %d.",
          duelOpponents()[(size_t)index].name.c_str(),
          duelPlayerWins_, duelOpponentWins_, duelRound_);
    return true;
}

void GameRuntime::devSetDuelOpponentHealth(float fraction01) {
    if (!duelMode_ || duelEnemyIndex_ < 0 || (size_t)duelEnemyIndex_ >= enemies_.size()) return;
    Enemy& en = enemies_[(size_t)duelEnemyIndex_];
    en.e.stats.hp = en.e.stats.maxHp * std::max(0.f, std::min(1.f, fraction01));
}

void GameRuntime::devDamageDuelPlayer(float amount) {
    if (!duelMode_) return;
    player_.stats().invulnTimer = 0.f; // let the verifier resolve a round now
    damagePlayer(amount, player_.position());
}

// ---------------------------------------------------------------------------
void GameRuntime::updateEnemies(float dtGame) {
    const math::Vec3 pp = player_.position();

    for (size_t i = 0; i < enemies_.size(); ++i) {
        Enemy& en = enemies_[i];
        if (en.hitFlash > 0.f) en.hitFlash = std::max(0.f, en.hitFlash - dtGame);

        if (en.e.stats.state == combat::AIState::Dead) {
            en.corpseTimer -= dtGame;
            continue;
        }
        if (en.e.stats.hp <= 0.f) {
            en.e.stats.state = combat::AIState::Dead;
            en.corpseTimer = en.boss ? 8.f : 4.5f;
            killEnemy(i);
            if (!duelMode_) return;
            continue;
        }
        if (en.boss) continue; // driven by updateBoss()

        const math::Vec3 before = en.e.position;
        const bool attacked = enemyAI_.update(en.e, pp, dtGame,
            [this, &en](const math::Vec3& o, const math::Vec3& v, float dmg) {
                en.attackAnim = 0.35f;
                auto* p = enemyProj_.spawn();
                if (!p) return;
                p->position = o + math::Vec3(0.f, 1.2f, 0.f);
                p->velocity = v;
                p->damage = dmg;
                p->radius = 0.5f;
                p->lifetime = 2.4f;
                p->color = "#f87171";
                p->ownerTag = "enemy";
            });
        if (!walkableWorld(en.e.position)) en.e.position = before;
        if (openWorldMode_) en.e.position.y = world_.heightAt(en.e.position.x, en.e.position.z);

        if (attacked && !en.e.stats.ranged) {
            math::Vec3 d = pp - en.e.position; d.y = 0;
            if (d.length() <= en.e.stats.attackRange + 1.0f) {
                en.attackAnim = 0.38f;
                damagePlayer(en.e.stats.dmg, en.e.position);
                if (!duelMode_) return;
            }
        }
    }

    enemies_.erase(std::remove_if(enemies_.begin(), enemies_.end(),
        [](const Enemy& e) {
            return e.corpseTimer <= 0.f && e.e.stats.state == combat::AIState::Dead;
        }), enemies_.end());

    // corpse removal can shift indices — re-locate the live boss
    if (bossIndex_ >= 0) {
        int found = -1;
        for (size_t i = 0; i < enemies_.size(); ++i) {
            if (enemies_[i].boss) { found = (int)i; break; }
        }
        if (found != bossIndex_) {
            bossIndex_ = found;
            if (bossIndex_ < 0) boss_.reset();
            else if (boss_) boss_->base = enemies_[(size_t)bossIndex_].e;
        }
    }
}

void GameRuntime::updateBoss(float dtGame) {
    if (bossIndex_ < 0 || !boss_) return;
    if ((size_t)bossIndex_ >= enemies_.size()) { bossIndex_ = -1; boss_.reset(); return; }

    Enemy& en = enemies_[(size_t)bossIndex_];
    if (en.e.stats.state == combat::AIState::Dead) return;

    const math::Vec3 pp = player_.position();
    const math::Vec3 prevPos = en.e.position;
    boss_->base = en.e;

    enemyAI_.update(boss_->base, pp, dtGame,
        [this](const math::Vec3& o, const math::Vec3& v, float dmg) {
            auto* p = enemyProj_.spawn();
            if (!p) return;
            p->position = o + math::Vec3(0.f, 2.2f, 0.f);
            p->velocity = v;
            p->damage = dmg;
            p->radius = 0.6f;
            p->lifetime = 2.6f;
            p->color = "#fb923c";
            p->ownerTag = "enemy";
        });
    boss_->base.position.y = 0.f;
    bossAI_.update(*boss_, pp, dtGame);
    en.e = boss_->base;
    en.e.position.y = 0.f;
    if (!walkableWorld(en.e.position))
        en.e.position = walkableWorld(prevPos) ? prevPos : snapWalkable(prevPos);

    // presentation of the phase machine
    const int ph = (int)boss_->phase;
    if (ph != bossPhaseShown_) {
        if (!bossIntroShown_ && boss_->phase == combat::BossPhase::Phase1) {
            bossIntroShown_ = true;
            toast(DI_EVENT_BOSS, "%s, %s — the fight begins.", regionArt(region_).bossTitle.c_str(),
                  boss_->name.c_str());
            postSound(audio::Sound::BossRoar, en.e.position, 1.f, 0.85f);
            camera_.shake(0.7f, 3.f);
        } else if (boss_->phase == combat::BossPhase::Phase2) {
            bossEncounterDriver_.transitionPhase2();
            toast(DI_EVENT_DANGER, "%s enrages!", boss_->name.c_str());
            postSound(audio::Sound::BossRoar, en.e.position, 1.f, 1.14f);
            camera_.shake(0.6f, 4.f);
            bossAtkTimer_ = bossExecution(region_).phase2Delay;
        }
        bossPhaseShown_ = ph;
    }
    if (boss_->phase == combat::BossPhase::Intro || boss_->phase == combat::BossPhase::Transition)
        return;

    // melee contact
    const auto& exec = bossExecution(region_);
    math::Vec3 to = pp - en.e.position; to.y = 0;
    const float dist = to.length();
    if (dist < exec.contactRange && bossContactCd_ <= 0.f) {
        damagePlayer(en.e.stats.dmg * exec.contactDamageMultiplier, en.e.position);
        bossContactCd_ = exec.contactCooldown;
    }

    // Cinematic encounter mechanics run beside the region attack profile. The
    // data supplies telegraph time, radius, damage and VFX/SFX ids; the effect
    // system supplies the actual telegraphed hit.
    if (bossEncounter_) {
        if (const combat::BossMechanic* mech = bossEncounterDriver_.tick(dtGame)) {
            Effect fx;
            fx.pos = en.e.position;
            fx.dur = mech->telegraphSeconds + 0.45f;
            fx.size0 = std::max(1.f, mech->radius * 0.25f);
            fx.size1 = std::max(1.f, mech->radius);
            fx.rgba = withAlpha(rgb(255, 116, 72), 210);
            fx.mesh = DI_MESH_CYLINDER;
            fx.flags = DI_FLAG_UNLIT;
            fx.additive = true;
            fx.triggerAt = mech->telegraphSeconds;
            fx.radius = std::max(1.5f, mech->radius);
            fx.damage = mech->damage * (boss_->phase == combat::BossPhase::Phase2 ? 1.2f : 1.f);
            fx.hitsPlayer = true;
            effects_.push_back(fx);
            toast(DI_EVENT_BOSS, "%s: %s", boss_->name.c_str(), mech->name.c_str());
        }
    }

    // telegraphed special attacks
    bossAtkTimer_ -= dtGame;
    if (bossAtkTimer_ > 0.f) return;
    if (exec.attacks.empty() || exec.sequence.empty()) return;
    const bool enraged = (boss_->phase == combat::BossPhase::Phase2);
    const int pick = rng_.range(0, 2);
    const int attackIndex = exec.sequence[(size_t)pick % exec.sequence.size()];
    if (attackIndex < 0 || attackIndex >= (int)exec.attacks.size()) return;
    const BossAttackDef& attack = exec.attacks[(size_t)attackIndex];
    bossAtkTimer_ = enraged ? attack.cooldown[1] : attack.cooldown[0];

    if (attack.kind == 0) {
        Effect fx;
        fx.pos = pp;
        fx.dur = attack.effectDuration;
        fx.size0 = attack.effectSize0;
        fx.size1 = attack.effectSize1;
        fx.rgba = withAlpha(rgb((uint8_t)attack.effectColor[0],
                                (uint8_t)attack.effectColor[1],
                                (uint8_t)attack.effectColor[2]), (uint8_t)attack.effectAlpha);
        fx.mesh = DI_MESH_CYLINDER;
        fx.flags = DI_FLAG_UNLIT;
        fx.additive = true;
        fx.triggerAt = attack.triggerAt;
        fx.radius = attack.radius;
        fx.damage = en.e.stats.dmg * (enraged ? attack.damage[1] : attack.damage[0]);
        fx.hitsPlayer = true;
        effects_.push_back(fx);
        if (!attack.message.empty())
            toast(DI_EVENT_BOSS, "%s %s", boss_->name.c_str(), attack.message.c_str());
    } else if (attack.kind == 1) {
        math::Vec3 dir = pp - en.e.position; dir.y = 0;
        dir = dir.length() > 1e-3f ? dir.normalized() : math::Vec3(0, 0, 1);
        for (int k = attack.rayMin; k <= attack.rayMax; ++k) {
            const float a = (float)k * attack.spreadStep;
            const float cs = std::cos(a), sn = std::sin(a);
            math::Vec3 d{ dir.x * cs - dir.z * sn, 0.f, dir.x * sn + dir.z * cs };
            auto* p = enemyProj_.spawn();
            if (!p) continue;
            p->position = en.e.position + math::Vec3(0.f, attack.projectileOffsetY, 0.f);
            p->velocity = d * attack.projectileSpeed;
            p->damage = en.e.stats.dmg * (enraged ? attack.damage[1] : attack.damage[0]);
            p->radius = attack.projectileRadius;
            p->lifetime = attack.projectileLifetime;
            p->color = attack.projectileColor;
            p->ownerTag = "enemy";
        }
    } else {
        math::Vec3 dir = pp - en.e.position; dir.y = 0;
        if (dir.length() > attack.minDistance) {
            en.e.position = pp - dir.normalized() * attack.stopDistance;
            Effect fx;
            fx.pos = en.e.position;
            fx.dur = attack.effectDuration;
            fx.size0 = attack.effectSize0;
            fx.size1 = attack.effectSize1;
            fx.rgba = withAlpha(rgb((uint8_t)attack.effectColor[0],
                                    (uint8_t)attack.effectColor[1],
                                    (uint8_t)attack.effectColor[2]), (uint8_t)attack.effectAlpha);
            fx.mesh = DI_MESH_SPHERE;
            fx.flags = DI_FLAG_UNLIT;
            fx.additive = true;
            effects_.push_back(fx);
            damagePlayer(en.e.stats.dmg * (enraged ? attack.damage[1] : attack.damage[0]),
                         en.e.position);
            camera_.shake(attack.shakeAmount, attack.shakeDuration);
        }
    }
}

// ---------------------------------------------------------------------------
namespace {
// Squared distance from point `p` to the segment [a,b]. Projectiles travel
// more than a metre per fixed step, so point-in-sphere tests tunnel.
float segmentDistanceSq(const math::Vec3& a, const math::Vec3& b, const math::Vec3& p) {
    const math::Vec3 ab = b - a;
    const math::Vec3 ap = p - a;
    const float len2 = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
    float t = 0.f;
    if (len2 > 1e-8f) t = (ap.x * ab.x + ap.y * ab.y + ap.z * ab.z) / len2;
    t = std::max(0.f, std::min(1.f, t));
    const math::Vec3 q{a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t};
    const math::Vec3 d = p - q;
    return d.x * d.x + d.y * d.y + d.z * d.z;
}
} // namespace

void GameRuntime::updateProjectiles(float dtGame) {
    playerProj_.update(dtGame);
    enemyProj_.update(dtGame);

    playerProj_.forEachAlive([this](combat::Projectile& p) {
        for (auto& en : enemies_) {
            if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
            const math::Vec3 c = en.e.position + math::Vec3(0.f, 1.0f, 0.f);
            const float rr = 1.0f + p.radius;
            if (segmentDistanceSq(p.prevPosition, p.position, c) > rr * rr) continue;
            const bool crit = rng_.range01() < player_.stats().critChance;
            float dmg = p.damage * (crit ? player_.stats().critMult : 1.f);
            dmg = damageEnemy(en, dmg, crit, p.damageType, p.charmId);
            feedback_.addDamageNumber(c + math::Vec3(0.f, 0.5f, 0.f), dmg, crit,
                                      crit ? "#FBBF24" : "#FFFFFF");
            if (p.explodeDmg > 0.f && p.explodeRadius > 0.f) {
                const math::Vec3 burst = en.e.position;
                for (auto& other : enemies_) {
                    if (&other == &en || other.corpseTimer > 0.f || other.e.stats.hp <= 0.f) continue;
                    const math::Vec3 delta = other.e.position - burst;
                    if (delta.lengthSq() > p.explodeRadius * p.explodeRadius) continue;
                    const float splash = damageEnemy(other, p.explodeDmg, false, p.damageType, p.charmId);
                    feedback_.addDamageNumber(other.e.position + math::Vec3(0.f, 1.5f, 0.f),
                                              splash, false, "#FDBA74");
                }
                Effect fx;
                fx.pos = burst;
                fx.dur = 0.35f;
                fx.size0 = 0.8f;
                fx.size1 = p.explodeRadius;
                fx.rgba = withAlpha(parseHex(p.color, rgb(255, 160, 70)), 190);
                fx.mesh = DI_MESH_SPHERE;
                fx.flags = DI_FLAG_UNLIT;
                fx.additive = true;
                effects_.push_back(fx);
                p.alive = false;
                break;
            }
            if (p.pierce-- <= 0) { p.alive = false; break; }
        }
    });

    if (!dead_) {
        const math::Vec3 c = player_.position() + math::Vec3(0.f, 1.0f, 0.f);
        enemyProj_.forEachAlive([&](combat::Projectile& p) {
            if (!p.alive) return;
            if (segmentDistanceSq(p.prevPosition, p.position, c) > 1.15f * 1.15f) return;
            p.alive = false;
            damagePlayer(p.damage, p.position);
        });
    }
}

// ---------------------------------------------------------------------------
void GameRuntime::damagePlayer(float amount, const math::Vec3& from) {
    (void)from;
    if (dead_ || amount <= 0.f) return;
    if (player_.invulnerable()) return;

    const float armor = (classDef_ ? classDef_->armor : 12.f) + gearDefense_ +
                        loot::statOf(gearStats_, "defenseFlat") + pets_.bonus().armor;
    const float red = armor / (armor + 70.f + 9.f * (float)level_);
    // Worn defence% and all-resistance from gems, runes and armour.
    const float gearRed = std::min(0.35f, loot::statOf(gearStats_, "defensePct") +
                                             loot::statOf(gearStats_, "allRes") * 0.005f);
    const auto perkStats = progression::PerkLibrary::instance().aggregate(chosenPerks_);
    auto perkValue = [&](const char* key) {
        const auto it = perkStats.find(key);
        return it == perkStats.end() ? 0.f : it->second;
    };
    const float paragonRed = std::min(0.50f, paragonStats_["dmgReduce"] + perkValue("dmgReduce"));
    const float dmg = amount * (1.f - std::min(0.85f, red + paragonRed + gearRed));

    player_.takeDamage(dmg);
    noHitTimer_ = 0.f;
    playerHurtFlash_ = 0.35f;
    postSound(audio::Sound::PlayerHurt, player_.position(), 0.85f, rng_.rangeF(0.95f, 1.12f));
    shakeAmount_ = std::min(1.f, shakeAmount_ + 0.55f);
    feedback_.shake(0.22f, 3.f);
    camera_.shake(0.22f, 2.4f);

    if (duelMode_ && player_.dead()) {
        resolveDuelRound(false);
        return;
    }

    if (player_.dead() && !dead_) {
        dead_ = true;
        player_.stats().health = 0.f;
        postSound(audio::Sound::PlayerDeath, player_.position(), 1.f, 1.f);
        toast(DI_EVENT_DANGER, "You have fallen in the %s.", regionArt(region_).name.c_str());
        writeSave();
    }
}

float GameRuntime::damageEnemy(Enemy& en, float amount, bool crit, combat::DamageType type,
                               const std::string& charmId) {
    if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) return 0.f;
    const int typeIndex = (int)type;
    const float resistance = (typeIndex >= 0 && typeIndex < 7) ? en.resist[typeIndex] : 0.f;
    const auto* charm = charmId.empty() ? nullptr : combat::CharmLibrary::instance().find(charmId);
    amount = combat::CharmLibrary::instance().applyToHit(amount, type, resistance, charm);
    en.e.stats.hp -= amount;
    en.hitFlash = 0.18f;
    postSound(crit ? audio::Sound::CritHit : audio::Sound::EnemyHit,
              en.e.position, crit ? 0.75f : 0.35f, rng_.rangeF(0.92f, 1.12f));
    if (player_.stats().lifesteal > 0.f)
        player_.heal(amount * player_.stats().lifesteal);
    const float knockback = loot::statOf(gearStats_, "knockback");
    if (knockback > 0.f && !en.boss) {
        math::Vec3 push = en.e.position - player_.position();
        push.y = 0.f;
        if (push.length() > 0.05f) {
            const math::Vec3 next = en.e.position + push.normalized() * (0.25f * knockback);
            if (walkableWorld(next)) en.e.position = next;
        }
    }
    if (amount > 45.f) feedback_.hitstop(0.03f);
    return amount;
}

void GameRuntime::killEnemy(size_t idx) {
    if (idx >= enemies_.size()) return;
    Enemy& en = enemies_[idx];

    if (duelMode_ && (int)idx == duelEnemyIndex_) {
        resolveDuelRound(true);
        return;
    }

    ++kills_;
    if (en.openingMob) onOpeningMobKilled(en);
    const float manaOnKill = loot::statOf(gearStats_, "manaOnKill");
    if (manaOnKill > 0.f)
        resource_.current = std::min(resource_.maximum, resource_.current + manaOnKill);
    factions_.addRep(regionFaction(), en.boss ? 25 : (en.elite ? 4 : 1));
    awardXp((int)en.xp);
    updateQuests("kill", 1);
    if (!en.boss)
        postSound(audio::Sound::EnemyDie, en.e.position, 0.6f, rng_.rangeF(0.88f, 1.18f));

    const float g = rng_.rangeF(en.goldMin, en.goldMax) * affixLoot_ * (en.elite ? 3.f : 1.f);
    if (g > 1.f) {
        Pickup pk;
        pk.pos = en.e.position;
        pk.kind = 0;
        pk.gold = (int)g;
        pickups_.push_back(pk);
    }
    int extra = en.boss ? 8 : (en.elite ? 2 : 0);
    if (en.openingMob && extra == 0 && rng_.chance(0.35f)) extra = 1;
    if (extra > 0)
        dropLoot(en.e.position, extra,
                 0.4f + (en.elite ? 0.6f : 0.f) + (spireMode_ ? spireFloor_ * 0.05f : 0.f), 1.f);

    if (en.boss) killBoss();
    saveDirtyTimer_ = 20.f;
}

void GameRuntime::killBoss() {
    if (bossIndex_ < 0) return;
    const math::Vec3 pos = enemies_[(size_t)bossIndex_].e.position;
    const std::string name = boss_ ? boss_->name : std::string("The Warden");

    toast(DI_EVENT_BOSS, "%s has fallen!", name.c_str());
    postSound(audio::Sound::BossDie, pos, 1.f, 0.85f);
    updateQuests("boss", 1);

    gold_ += 140 + region_ * 90 + stage_ * 45;
    currency_.add(economy::Currency::SoulFragment, 12 + region_ * 4);
    dropLoot(pos, 6, 1.6f + affixLoot_, 1.f);
    awardXp((int)(260.f + (float)(region_ * 4 + stage_) * 60.f));
    potions_ = std::min(3, potions_ + 1);

    portal_.pos = snapWalkable(pos);
    portal_.kind = 0;
    portal_.alive = true;

    if (stage_ == 3 && region_ + 1 < 5)
        unlockedRegions_ = std::max(unlockedRegions_, region_ + 2);

    if (spireMode_) {
        spireFloorBest_ = std::max(spireFloorBest_, spireRun_.floor);
        toast(DI_EVENT_INFO, "Floor %d cleared — score %d.", spireRun_.floor, spireRun_.score);
    } else if (stage_ == 3 && region_ == 4 && !campaignComplete_) {
        campaignComplete_ = true;
        postSound(audio::Sound::Victory, player_.position(), 1.f, 1.f);
        toast(DI_EVENT_QUEST,
              "The Shattered Wilds are restored. Thank you for playing the campaign.");
    }

    bossIndex_ = -1;
    boss_.reset();
    bossPhaseShown_ = -1;
    saveDirtyTimer_ = 0.1f;
}

void GameRuntime::dropLoot(const math::Vec3& pos, int count, float luck, float goldMult) {
    for (int i = 0; i < count; ++i) {
        loot::Item it;
        if (i % 4 == 3) {
            it = rng_.chance(0.5f)
                     ? roller_.rollGem(level_ + region_ * 3, luck * affixLoot_)
                     : roller_.rollRune(level_ + region_ * 3, luck * affixLoot_);
        } else {
            it = roller_.rollGear(level_ + region_ * 3, luck * affixLoot_);
        }
        Pickup pk;
        const float a = rng_.rangeF(0.f, 6.28318f);
        const float r = rng_.rangeF(0.4f, 2.2f);
        pk.pos = pos + math::Vec3(std::cos(a) * r, 0.f, std::sin(a) * r);
        pk.kind = 1;
        pk.item = it;
        pk.age = 0.f;
        pickups_.push_back(pk);
    }
    if (goldMult > 0.f && rng_.chance(0.7f)) {
        Pickup pk;
        pk.pos = pos;
        pk.kind = 0;
        pk.gold = (int)(rng_.range(6, 26) * goldMult * affixLoot_ * (1.f + level_ * 0.4f));
        pickups_.push_back(pk);
    }
}

// ---------------------------------------------------------------------------
void GameRuntime::updatePickups(float dt) {
    const math::Vec3 pp = player_.position();
    for (auto& pk : pickups_) {
        if (!pk.alive) continue;
        pk.age += dt;
        math::Vec3 d = pp - pk.pos;
        d.y = 0.f;
        const float dist = d.length();
        const float attract = pk.kind == 0 ? 5.5f : 1.8f;
        if (dist < attract && dist > 1e-3f)
            pk.pos += d.normalized() * (pk.kind == 0 ? 16.f : 6.5f) * dt;

        if (dist < 1.2f) {
            if (pk.kind == 0) {
                gold_ += (int)((float)pk.gold * (1.f + pets_.bonus().goldFind));
                updateQuests("gold", pk.gold);
                postSound(audio::Sound::GoldPickup, pk.pos, 0.45f,
                          rng_.rangeF(0.95f, 1.16f));
                pk.alive = false;
            } else if ((int)inventory_.size() >= DI_MAX_INVENTORY) {
                prompt_ = "Inventory full";
                postSound(audio::Sound::UIError, player_.position(), 0.35f, 1.f);
            } else {
                inventory_.push_back(pk.item);
                toast(DI_EVENT_LOOT, "%s  (%s)", pk.item.name.c_str(),
                      loot::rarityName(pk.item.rarity));
                const bool sting = pk.item.rarity >= loot::Rarity::Legendary;
                postSound(sting ? audio::Sound::LegendaryDrop : audio::Sound::ItemPickup,
                          pk.pos, sting ? 0.95f : 0.55f, 1.f);
                pk.alive = false;
                saveDirtyTimer_ = 10.f;
            }
        }
        if (pk.age > 150.f) pk.alive = false;
    }
    pickups_.erase(std::remove_if(pickups_.begin(), pickups_.end(),
                                  [](const Pickup& p) { return !p.alive; }),
                   pickups_.end());
}

void GameRuntime::updateEffects(float dt) {
    const math::Vec3 pp = player_.position();

    for (size_t i = 0; i < effects_.size(); ++i) {
        effects_[i].age += dt;
        const float age = effects_[i].age;
        const bool fireNow = (effects_[i].triggerAt > 0.f && !effects_[i].fired &&
                              age >= effects_[i].triggerAt);
        if (!fireNow) continue;

        effects_[i].fired = true;
        const math::Vec3 pos = effects_[i].pos;
        const float radius = effects_[i].radius;
        const float damage = effects_[i].damage;
        const bool hitsPlayer = effects_[i].hitsPlayer;
        const bool hitsEnemies = effects_[i].hitsEnemies;
        const combat::DamageType effectType = effects_[i].damageType;
        const uint32_t col = effects_[i].rgba;

        if (hitsPlayer) {
            math::Vec3 d = pp - pos;
            d.y = 0.f;
            if (d.length() <= radius) damagePlayer(damage, pos);
        }
        if (hitsEnemies) {
            // Damage-over-time fields apply their authored packet once when
            // they arm, through the same enemy damage path as direct skills.
            for (auto& en : enemies_) {
                if (en.corpseTimer > 0.f || en.e.stats.hp <= 0.f) continue;
                math::Vec3 d = en.e.position - pos;
                d.y = 0.f;
                if (d.length() > radius + 1.f) continue;
                const float applied = damageEnemy(en, damage, false, effectType);
                feedback_.addDamageNumber(en.e.position + math::Vec3(0.f, 1.5f, 0.f),
                                          applied, false, "#C084FC");
            }
        }

        Effect burst;
        burst.pos = pos;
        burst.dur = 0.45f;
        burst.size0 = radius > 0.f ? radius : 1.5f;
        burst.size1 = (radius > 0.f ? radius : 1.5f) * 1.3f;
        burst.rgba = col;
        burst.mesh = DI_MESH_SPHERE;
        burst.flags = DI_FLAG_UNLIT;
        burst.additive = true;
        effects_.push_back(burst);
        camera_.shake(0.18f, 2.5f);
    }

    effects_.erase(std::remove_if(effects_.begin(), effects_.end(),
                                  [](const Effect& e) { return e.age >= e.dur; }),
                   effects_.end());
}

// ---------------------------------------------------------------------------
void GameRuntime::updateInteraction() {
    prompt_.clear();
    const math::Vec3 pp = player_.position();

    if (openWorldMode_) {
        if (openingActive_) {
            if (dialogueNpc_ != -1) { prompt_ = "Dialogue open"; return; }
            for (const auto& p : openingProps_) {
                if (p.stash) {
                    if (distXZ(p.pos, pp) < 3.4f) { prompt_ = "Open Oakhaven stash"; return; }
                } else if (p.chest && !p.opened) {
                    if (distXZ(p.pos, pp) < 3.2f) {
                        prompt_ = p.label.empty() ? "Open supply chest" : ("Open " + p.label);
                        return;
                    }
                }
            }
            for (const auto& npc : openingNpcs_)
                if (distXZ(npc.pos, pp) < 3.4f) { prompt_ = "Talk to " + npc.name; return; }
            for (const auto& d : openingDigSites_)
                if (!d.dug && distXZ(d.pos, pp) < 3.2f) { prompt_ = "Dig with shovel"; return; }
            const auto& allN = gathering::nodes();
            for (size_t i = 0; i < gatherSpots_.size() && i < gatherSiteIndices_.size(); ++i) {
                if (distXZ(gatherSpots_[i], pp) >= 4.5f) continue;
                const int ni = gatherSiteIndices_[i];
                const std::string nm = (ni >= 0 && ni < (int)allN.size())
                    ? allN[(size_t)ni].name : std::string("resources");
                prompt_ = "Gather " + nm;
                return;
            }
        }
        for (const auto& poi : worldPois_) {
            if (poi.claimed) continue;
            if ((poi.pos - pp).length() > 4.f) continue;
            prompt_ = "Search the " + poi.name;
            return;
        }
        return;
    }

    for (auto& c : chestProps_) {
        if (!c.alive || c.chest.opened) continue;
        if ((c.pos - pp).length() > 3.4f) continue;
        prompt_ = c.chest.isMimic() ? "Open the Rusted Reliquary" : "Open Chest";
        return;
    }
    if (portal_.alive && (portal_.pos - pp).length() < 3.6f) {
        prompt_ = spireMode_ ? "Ascend to the Next Floor" : "Enter the Next Depth";
        return;
    }
    if (spireExit_.alive && (spireExit_.pos - pp).length() < 3.6f)
        prompt_ = "Leave the Infinity Spire";
}

void GameRuntime::interact() {
    if (!bootDone_ || dead_) return;
    if (duelMode_) return; // the duel is the encounter; portals stay shut
    const math::Vec3 pp = player_.position();

    if (openWorldMode_) {
        if (openingActive_) {
            // Interact toggles an open dialogue shut (also used by key E).
            if (dialogueNpc_ != -1) { dialogueClose(); return; }
            // Supply chests and the town stash are physical props in the world.
            for (auto& p : openingProps_) {
                if (p.stash) {
                    if (distXZ(p.pos, pp) < 3.4f) { openDialogue(-2); return; }
                } else if (p.chest && !p.opened && distXZ(p.pos, pp) < 3.2f) {
                    p.opened = true;
                    gold_ += std::max(0, p.gold);
                    int resGain = 0;
                    std::string resName = p.resourceId;
                    if (!p.resourceId.empty() && p.resourceCount > 0) {
                        gathering_.grantResource(p.resourceId, p.resourceCount);
                        resGain = p.resourceCount;
                        for (const auto& n : gathering::nodes())
                            if (n.id == p.resourceId) { resName = n.name; break; }
                        if (resName == "res_clay") resName = "Clay";
                    }
                    // Supply chests can also hold a loose gem/rune so the
                    // socketing loop works from the very first chest.
                    std::string bonusName;
                    if (!p.socketableId.empty() && (int)inventory_.size() < DI_MAX_INVENTORY) {
                        const loot::GemDef* gem = loot::findGem(p.socketableId);
                        const loot::RuneDef* rune = loot::findRune(p.socketableId);
                        if (gem || rune) {
                            loot::Item it;
                            it.baseId = p.socketableId;
                            it.kind = gem ? "gem" : "rune";
                            it.slot = "socket";
                            it.ilvl = std::max(1, level_);
                            it.rarity = loot::Rarity::Common;
                            it.name = gem ? gem->name : rune->name;
                            it.uid = "opening_" + p.id + "_" + p.socketableId;
                            bonusName = it.name;
                            inventory_.push_back(std::move(it));
                        }
                    }
                    std::string msg = (p.label.empty() ? std::string("Supply chest") : p.label) +
                                      " — " + std::to_string(std::max(0, p.gold)) + " gold";
                    if (resGain > 0)
                        msg += ", " + std::to_string(resGain) + " " + resName;
                    if (!bonusName.empty())
                        msg += ", " + bonusName + " (socketable)";
                    toast(DI_EVENT_LOOT, "%s", msg.c_str());
                    postSound(audio::Sound::ChestOpen, p.pos, 0.8f, rng_.rangeF(0.96f, 1.06f));
                    saveDirtyTimer_ = 8.f;
                    return;
                }
            }
            // Oakhaven townsfolk, soil mounds and harvestable nodes are the
            // opening slice's real world interactions.
            for (size_t i = 0; i < openingNpcs_.size(); ++i)
                if (distXZ(openingNpcs_[i].pos, pp) < 3.4f) { openDialogue((int)i); return; }
            if (!digging_) {
                for (size_t i = 0; i < openingDigSites_.size(); ++i) {
                    if (openingDigSites_[i].dug) continue;
                    if (distXZ(openingDigSites_[i].pos, pp) < 3.2f) { startDig((int)i); return; }
                }
            }
            if (!gathering_.busy()) {
                const auto& allN = gathering::nodes();
                const auto& tools = gathering::toolDefs();
                for (size_t i = 0; i < gatherSpots_.size() && i < gatherSiteIndices_.size(); ++i) {
                    if (distXZ(gatherSpots_[i], pp) >= 4.5f) continue;
                    const int nodeIndex = gatherSiteIndices_[i];
                    if (nodeIndex < 0 || nodeIndex >= (int)allN.size()) continue;
                    const auto& node = allN[(size_t)nodeIndex];
                    // Swap to an owned tool of the right family automatically.
                    const bool wrongTool = !gathering_.equippedDef() ||
                                           gathering_.equippedDef()->family != node.toolFamily ||
                                           gathering_.equippedDef()->tier < node.requiredTier;
                    if (wrongTool) {
                        for (int t = 0; t < (int)tools.size(); ++t) {
                            const auto& td = tools[(size_t)t];
                            if (td.family != node.toolFamily || td.tier < node.requiredTier) continue;
                            if (gathering_.toolOwned(t) && !gathering_.toolBroken(t)) {
                                gathering_.equipTool(t);
                                break;
                            }
                        }
                    }
                    if (gatherCan(nodeIndex)) gatherBegin(nodeIndex);
                    else toast(DI_EVENT_INFO, "%s", gathering_.status().empty()
                                                   ? "Cannot gather here right now"
                                                   : gathering_.status().c_str());
                    return;
                }
            }
        }
        // POIs are the outdoor interaction. A claim pays once and is remembered
        // by chunk/POI key, so reloading never lets the same camp pay twice.
        for (auto& poi : worldPois_) {
            if (poi.claimed) continue;
            if ((poi.pos - pp).length() > 4.f) continue;
            poi.claimed = true;
            openWorldClaims_.insert(poi.key);
            world_.markPoiVisited(poi.cx, poi.cy, poi.index);
            const int reward = 25 + level_ * 8;
            gold_ += reward;
            awardXp(15 + level_ * 4);
            dropLoot(poi.pos + math::Vec3(0.f, 0.f, 1.2f), 3, 1.2f + affixLoot_, 1.f);
            toast(DI_EVENT_LOOT, "%s searched — %d gold and supplies", poi.name.c_str(), reward);
            postSound(audio::Sound::ChestOpen, poi.pos, 0.8f, rng_.rangeF(0.96f, 1.06f));
            saveDirtyTimer_ = 15.f;
            return;
        }
        return;
    }

    for (auto& c : chestProps_) {
        if (!c.alive || c.chest.opened) continue;
        if ((c.pos - pp).length() > 3.6f) continue;

        c.chest.playerLevel = level_;
        loot::ChestDrop drop;
        const bool ok = chestSys_.open(c.chest, drop, roller_);
        if (!ok) { // mimic
            Enemy en;
            en.e.typeId = "mimic";
            en.e.position = c.pos;
            en.e.stats.maxHp = 160.f + (float)level_ * 28.f;
            en.e.stats.hp = en.e.stats.maxHp;
            en.e.stats.dmg = 14.f + (float)level_ * 3.f;
            en.e.stats.speed = 4.2f;
            en.e.stats.aggroRange = 40.f;
            en.e.stats.attackRange = 2.4f;
            en.e.stats.fireRate = 1.1f;
            en.e.stats.state = combat::AIState::Idle;
            en.e.fireTimer = 1.f;
            en.elite = true;
            en.xp = 70.f + (float)level_ * 18.f;
            en.goldMin = 30.f;
            en.goldMax = 80.f;
            enemies_.push_back(en);
            toast(DI_EVENT_DANGER, "The reliquary had teeth — a Mimic!");
            postSound(audio::Sound::MimicBite, c.pos, 1.f, rng_.rangeF(0.9f, 1.05f));
            camera_.shake(0.4f, 3.f);
            return;
        }
        postSound(audio::Sound::ChestOpen, c.pos, 0.8f, rng_.rangeF(0.96f, 1.06f));
        gold_ += drop.gold;
        for (auto& it : drop.items) {
            if ((int)inventory_.size() >= DI_MAX_INVENTORY) break;
            inventory_.push_back(it);
            toast(DI_EVENT_LOOT, "%s  (%s)", it.name.c_str(), loot::rarityName(it.rarity));
        }
        updateQuests("chest", 1);
        toast(DI_EVENT_INFO, "You found %d gold.", drop.gold);
        saveDirtyTimer_ = 8.f;
        return;
    }

    if (portal_.alive && (portal_.pos - pp).length() < 4.0f) {
        postSound(audio::Sound::Portal, portal_.pos, 0.9f, 1.f);
        if (spireMode_) {
            spire_.advance(spireRun_);
            spireFloor_ = spireRun_.floor;
            region_ = std::max(0, std::min(4, region_));
            stage_ = spireFloor_;
            generateLevel(region_, spireFloor_, true);
            toast(DI_EVENT_DANGER, "Infinity Spire — Floor %d", spireFloor_);
            postSound(audio::Sound::SpireFloor, player_.position(), 0.9f, 1.05f);
        } else {
            if (stage_ < 3) {
                ++stage_;
            } else if (region_ < 4) {
                region_ = region_ + 1;
                stage_ = 0;
                unlockedRegions_ = std::max(unlockedRegions_, region_ + 1);
                setupQuests(region_);
                toast(DI_EVENT_INFO, "You enter the %s.", regionArt(region_).name.c_str());
                postSound(audio::Sound::QuestAccept, player_.position(), 0.6f, 1.f);
            } else {
                campaignComplete_ = true;
                toast(DI_EVENT_QUEST, "There is nowhere left to descend. The Wilds are whole.");
                return;
            }
            generateLevel(region_, stage_, false);
            potions_ = 3;
        }
        saveDirtyTimer_ = 0.2f;
        return;
    }

    if (spireExit_.alive && (spireExit_.pos - pp).length() < 4.0f) {
        postSound(audio::Sound::Portal, spireExit_.pos, 0.8f, 1.f);
        exitSpire();
    }
}

// ---------------------------------------------------------------------------
void GameRuntime::updateWorldEvents(float dt) {
    eventTimer_ -= dt;
    if (bloodMoonTimer_ > 0.f) bloodMoonTimer_ -= dt;

    if (eventTimer_ > 0.f || dead_) return;
    eventTimer_ = 150.f + rng_.rangeF(0.f, 70.f);    const int pick = rng_.range(0, 2);

    if (pick == 0) {
        bloodMoonTimer_ = 30.f;
        toast(DI_EVENT_DANGER, "Blood Moon rising — the fallen grow bold.");
        postSound(audio::Sound::Thunder, player_.position(), 0.95f, rng_.rangeF(0.85f, 1.f));
        const RegionArt& R = artFor(region_);
        const math::Vec3 pp = player_.position();
        for (int i = 0; i < 6; ++i) {
            const float a = rng_.rangeF(0.f, 6.28318f);
            const float r = rng_.rangeF(7.f, 12.f);
            math::Vec3 p = pp + math::Vec3(std::cos(a) * r, 0.f, std::sin(a) * r);
            if (!walkableWorld(p)) continue;
            Enemy en;
            en.e.typeId = "blood_elite";
            en.e.position = p;
            en.e.stats.maxHp = 120.f + (float)level_ * 24.f;
            en.e.stats.hp = en.e.stats.maxHp;
            en.e.stats.dmg = 12.f + (float)level_ * 2.4f;
            en.e.stats.speed = 4.4f;
            en.e.stats.aggroRange = 40.f;
            en.e.stats.attackRange = 2.3f;
            en.e.stats.fireRate = 1.1f;
            en.e.stats.state = combat::AIState::Idle;
            en.e.fireTimer = 1.f;
            en.elite = true;
            en.xp = 55.f + (float)level_ * 14.f;
            en.goldMin = 18.f;
            en.goldMax = 52.f;
            enemies_.push_back(en);
        }
        (void)R;
    } else if (pick == 1) {
        toast(DI_EVENT_INFO, "A treasure gleams nearby — the earth yields its tithe.");
        postSound(audio::Sound::WorldEvent, player_.position(), 0.6f, 1.1f);
        dropLoot(player_.position() + math::Vec3(rng_.rangeF(-4.f, 4.f), 0.f,
                                                 rng_.rangeF(-4.f, 4.f)),
                 2, 1.2f, 2.f);
    } else {
        toast(DI_EVENT_INFO, "Sanctuary's blessing: health and resource restored.");
        postSound(audio::Sound::Shrine, player_.position(), 0.75f, 1.f);
        player_.heal(player_.stats().maxHealth);
        resource_.current = resource_.maximum;
    }
}

// ===========================================================================
// Game flow
// ===========================================================================
void GameRuntime::respawn() {
    if (!dead_) return;
    dead_ = false;
    player_.stats().health = player_.stats().maxHealth;
    player_.stats().invulnTimer = 2.5f;
    resource_.current = resource_.maximum;
    player_.setPosition(spawnWorld_);
    player_.clearNavTarget();
    navPath_.clear();
    hasNavGoal_ = false;
    const int lost = gold_ / 10;
    gold_ -= lost;
    potions_ = std::max(1, potions_);
    enemyProj_.clear();
    camera_ = player::GameCamera();
    followCamera(1.f, true);
    toast(lost > 0 ? DI_EVENT_INFO : DI_EVENT_DANGER,
          "You rise again. %d gold was lost to the dark.", lost);
    postSound(audio::Sound::Shrine, spawnWorld_, 0.85f, 0.92f);
    writeSave();
}

void GameRuntime::travel(int region) {
    if (!bootDone_) return;
    if (region < 0 || region > 4) return;
    if (region != region_ && region >= unlockedRegions_) {
        toast(DI_EVENT_DANGER, "That region is still sealed.");
        return;
    }
    if (spireMode_) {
        toast(DI_EVENT_DANGER, "Leave the Spire before travelling.");
        return;
    }
    postSound(audio::Sound::Portal, player_.position(), 0.85f, 1.f);
    planetActive_ = false;
    planetSeed_ = 0;
    g_planetArtActive = false;
    region_ = region;
    stage_ = 0;
    setupQuests(region_);
    postSound(audio::Sound::QuestAccept, player_.position(), 0.6f, 1.f);
    generateLevel(region_, stage_, false);
    dead_ = false;
    player_.stats().health = player_.stats().maxHealth;
    resource_.current = resource_.maximum;
    toast(DI_EVENT_INFO, "You arrive in the %s.", regionArt(region_).name.c_str());
    saveDirtyTimer_ = 0.2f;
}

void GameRuntime::startSpire() {
    if (!bootDone_ || spireMode_) return;
    prevRegion_ = region_;
    prevStage_ = stage_;
    spireMode_ = true;
    spireRun_ = spire_.startRun(1);
    spireFloor_ = spireRun_.floor;
    // Map the run's biome string through the campaign region catalogue — not a
    // hand-copied list, whose order disagreed with the regions (frozen_spire and
    // sunken_crypts were swapped).
    for (int i = 0; i < 5; ++i)
        if (spireRun_.biome == regionArt(i).id) { region_ = i; break; }
    stage_ = spireFloor_;
    generateLevel(region_, spireFloor_, true);
    dead_ = false;
    player_.stats().health = player_.stats().maxHealth;
    resource_.current = resource_.maximum;
    toast(DI_EVENT_DANGER, "The Infinity Spire — Floor %d", spireFloor_);
    postSound(audio::Sound::SpireFloor, player_.position(), 0.95f, 1.f);
    saveDirtyTimer_ = 0.2f;
}

void GameRuntime::exitSpire() {
    if (!spireMode_) return;
    spireMode_ = false;
    region_ = prevRegion_;
    stage_ = prevStage_;
    generateLevel(region_, stage_, false);
    dead_ = false;
    player_.stats().health = player_.stats().maxHealth;
    resource_.current = resource_.maximum;
    toast(DI_EVENT_INFO, "You step back into the %s.", regionArt(region_).name.c_str());
    postSound(audio::Sound::Portal, player_.position(), 0.75f, 1.f);
    saveDirtyTimer_ = 0.2f;
}

int GameRuntime::equippedGearIndex(int slot) const {
    if (slot == SlotWeapon) return equippedIdx_;
    if (slot < 0 || slot >= GearSlotCount) return -1;
    return gearEquipped_[(size_t)slot];
}

void GameRuntime::equipItem(int index) {
    if (index < 0 || index >= (int)inventory_.size()) return;
    const loot::Item& item = inventory_[(size_t)index];
    if (item.isSocketable()) {
        toast(DI_EVENT_INFO, "%s is socketable — place it in a socket instead",
              item.name.c_str());
        return;
    }

    int slot = SlotWeapon;
    if (item.kind == "weapon") {
        slot = SlotWeapon;
    } else if (item.kind == "armor") {
        if (item.slot == "head") slot = SlotHead;
        else if (item.slot == "chest") slot = SlotChest;
        else if (item.slot == "legs") slot = SlotLegs;
        else if (item.slot == "feet") slot = SlotFeet;
        else slot = SlotChest;
    } else if (item.kind == "trinket") {
        if (item.slot == "amulet") {
            slot = SlotAmulet;
        } else if (gearEquipped_[SlotRing1] < 0) {
            slot = SlotRing1;
        } else if (gearEquipped_[SlotRing2] < 0) {
            slot = SlotRing2;
        } else {
            slot = SlotRing1;
        }
    } else {
        toast(DI_EVENT_INFO, "%s cannot be equipped", item.name.c_str());
        return;
    }

    // One inventory row can only occupy one slot.
    for (auto& equipped : gearEquipped_) if (equipped == index) equipped = -1;
    if (slot == SlotWeapon) {
        equippedIdx_ = index;
    } else {
        gearEquipped_[(size_t)slot] = index;
    }
    buildLoadout();
    toast(DI_EVENT_LOOT, "Equipped %s", item.name.c_str());
    postSound(audio::Sound::UIClick, player_.position(), 0.45f, 1.f);
    saveDirtyTimer_ = 4.f;
}

void GameRuntime::removeInventoryItem(int index) {
    if (index < 0 || index >= (int)inventory_.size()) return;
    inventory_.erase(inventory_.begin() + index);
    auto fix = [index](int& equipped) {
        if (equipped == index) equipped = -1;
        else if (equipped > index) --equipped;
    };
    fix(equippedIdx_);
    for (auto& equipped : gearEquipped_) fix(equipped);
}

int GameRuntime::itemSocketCount(int itemIndex) const {
    if (itemIndex < 0 || itemIndex >= (int)inventory_.size()) return 0;
    return inventory_[(size_t)itemIndex].socketCount;
}

std::string GameRuntime::itemSocketId(int itemIndex, int socketIndex) const {
    if (itemIndex < 0 || itemIndex >= (int)inventory_.size()) return std::string();
    const loot::Item& item = inventory_[(size_t)itemIndex];
    if (socketIndex < 0 || socketIndex >= (int)item.sockets.size()) return std::string();
    return item.sockets[(size_t)socketIndex];
}

bool GameRuntime::socketGem(int itemIndex, int socketIndex, int gemIndex) {
    if (itemIndex < 0 || itemIndex >= (int)inventory_.size()) return false;
    if (gemIndex < 0 || gemIndex >= (int)inventory_.size()) return false;
    if (itemIndex == gemIndex) return false;
    loot::Item& item = inventory_[(size_t)itemIndex];
    const loot::Item gem = inventory_[(size_t)gemIndex];
    if (!item.isGear() || !gem.isSocketable()) return false;
    if (socketIndex < 0 || socketIndex >= (int)item.sockets.size()) return false;
    if (!item.sockets[(size_t)socketIndex].empty()) {
        toast(DI_EVENT_INFO, "That socket is already filled");
        return false;
    }
    if (!loot::socketAccepts(item.kind, gem.baseId)) {
        toast(DI_EVENT_INFO, "%s does not fit this socket", gem.name.c_str());
        return false;
    }
    const std::string itemName = item.name;
    const std::string gemName = gem.name;
    item.sockets[(size_t)socketIndex] = gem.baseId;
    // Removing the loose gem shifts the inventory, so nothing may hold a
    // reference into it past this point.
    removeInventoryItem(gemIndex);
    buildLoadout();
    toast(DI_EVENT_LOOT, "Socketed %s into %s", gemName.c_str(), itemName.c_str());
    postSound(audio::Sound::ItemPickup, player_.position(), 0.6f, 1.1f);
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::unsocketGem(int itemIndex, int socketIndex) {
    if (itemIndex < 0 || itemIndex >= (int)inventory_.size()) return false;
    if ((int)inventory_.size() >= DI_MAX_INVENTORY) return false;
    loot::Item& item = inventory_[(size_t)itemIndex];
    if (socketIndex < 0 || socketIndex >= (int)item.sockets.size()) return false;
    const std::string id = item.sockets[(size_t)socketIndex];
    if (id.empty()) return false;

    std::string base = id;
    int tier = 1;
    const size_t at = id.rfind('@');
    if (at != std::string::npos) {
        base = id.substr(0, at);
        tier = std::max(2, std::min(5, std::atoi(id.substr(at + 1).c_str())));
    }
    loot::Item loose;
    loose.baseId = base;
    loose.slot = "socket";
    loose.ilvl = item.ilvl;
    if (const loot::GemDef* gem = loot::findGem(base)) {
        loose.kind = "gem";
        loose.name = tier > 1 ? "Greater " + gem->name : gem->name;
    } else if (const loot::RuneDef* rune = loot::findRune(base)) {
        loose.kind = "rune";
        loose.name = rune->name;
    } else {
        return false;
    }
    loose.uid = id + "_loose_" + std::to_string((uint64_t)inventory_.size());
    loose.rarity = loot::Rarity::Common;
    const std::string itemName = item.name;
    item.sockets[(size_t)socketIndex].clear();
    inventory_.push_back(std::move(loose));
    buildLoadout();
    toast(DI_EVENT_INFO, "Removed %s from %s", base.c_str(), itemName.c_str());
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::enchantItem(int itemIndex, int enchantIndex) {
    if (itemIndex < 0 || itemIndex >= (int)inventory_.size()) return false;
    const auto& defs = loot::enchantDefs();
    if (enchantIndex < 0 || enchantIndex >= (int)defs.size()) return false;
    loot::Item& item = inventory_[(size_t)itemIndex];
    if (!item.isGear()) return false;

    const loot::EnchantDef& ench = defs[(size_t)enchantIndex];
    const bool same = item.enchantId == ench.id;
    const int tier = same ? std::min(5, item.enchantTier + 1) : 1;
    if (same && item.enchantTier >= 5) {
        toast(DI_EVENT_INFO, "%s is already at the final enchant tier", item.name.c_str());
        return false;
    }
    const int cost = ench.cost * tier;
    if (gold_ < cost) {
        toast(DI_EVENT_INFO, "Need %d gold to enchant", cost);
        return false;
    }
    gold_ -= cost;
    item.enchantId = ench.id;
    item.enchantTier = tier;
    buildLoadout();
    toast(DI_EVENT_LOOT, "%s: %s tier %d", item.name.c_str(), ench.name.c_str(), tier);
    postSound(audio::Sound::UIClick, player_.position(), 0.55f, 1.05f);
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::fuseGems(int gemIndex) {
    if (gemIndex < 0 || gemIndex >= (int)inventory_.size()) return false;
    // Copy the source: the removals below reallocate the inventory vector.
    const loot::Item source = inventory_[(size_t)gemIndex];
    if (source.kind != "gem") return false;

    std::string base = source.baseId;
    int tier = 1;
    const size_t at = base.rfind('@');
    if (at != std::string::npos) {
        tier = std::max(2, std::min(5, std::atoi(base.substr(at + 1).c_str())));
        base = base.substr(0, at);
    }
    if (tier >= 5) {
        toast(DI_EVENT_INFO, "That gem is already at the final tier");
        return false;
    }

    std::vector<int> matches;
    for (int i = 0; i < (int)inventory_.size(); ++i) {
        const loot::Item& item = inventory_[(size_t)i];
        if (item.kind == "gem" && item.baseId == source.baseId) matches.push_back(i);
    }
    if ((int)matches.size() < 3) {
        toast(DI_EVENT_INFO, "Fusing needs three identical gems");
        return false;
    }

    // Remove three, highest indices first so the lower ones stay valid.
    const int nextTier = tier + 1;
    std::sort(matches.begin(), matches.end(), std::greater<int>());
    for (int i = 0; i < 3; ++i) removeInventoryItem(matches[(size_t)i]);

    loot::Item fused;
    fused.baseId = base + "@" + std::to_string(nextTier);
    fused.kind = "gem";
    fused.slot = "socket";
    fused.ilvl = source.ilvl;
    fused.rarity = (loot::Rarity)std::min(5, (int)source.rarity + 1);
    const loot::GemDef* def = loot::findGem(base);
    fused.name = (def ? def->name : base) + " +" + std::to_string(nextTier);
    fused.uid = fused.baseId + "_fused_" + std::to_string((uint64_t)inventory_.size());
    inventory_.push_back(std::move(fused));
    buildLoadout();
    toast(DI_EVENT_LOOT, "Fused three gems into a tier %d gem", nextTier);
    postSound(audio::Sound::LegendaryDrop, player_.position(), 0.8f, 1.15f);
    saveDirtyTimer_ = 4.f;
    return true;
}

std::string GameRuntime::equippedToolKey() const {
    if (const gathering::ToolDef* tool = gathering_.equippedDef())
        return std::string("tool:") + tool->id;
    return std::string();
}

GameRuntime::ToolMod& GameRuntime::toolModFor(const std::string& key) {
    ToolMod& mod = toolMods_[key];
    int sockets = 0;
    if (key.rfind("tool:", 0) == 0) sockets = loot::socketsForKind("tool");
    else if (key.rfind("rod:", 0) == 0) sockets = loot::socketsForKind("rod");
    if ((int)mod.sockets.size() < sockets) mod.sockets.resize((size_t)sockets, "");
    return mod;
}

int GameRuntime::toolSocketCount() const {
    if (equippedToolKey().empty()) return 0;
    return loot::socketsForKind("tool");
}

int GameRuntime::rodSocketCount() const {
    return loot::socketsForKind("rod");
}

std::string GameRuntime::toolSocketId(int socketIndex) const {
    const std::string key = equippedToolKey();
    if (key.empty()) return std::string();
    const auto it = toolMods_.find(key);
    if (it == toolMods_.end()) return std::string();
    if (socketIndex < 0 || socketIndex >= (int)it->second.sockets.size()) return std::string();
    return it->second.sockets[(size_t)socketIndex];
}

std::string GameRuntime::rodSocketId(int socketIndex) const {
    const auto it = toolMods_.find(std::string("rod:") + fishing_.rod().id);
    if (it == toolMods_.end()) return std::string();
    if (socketIndex < 0 || socketIndex >= (int)it->second.sockets.size()) return std::string();
    return it->second.sockets[(size_t)socketIndex];
}

bool GameRuntime::socketLifestyle(const std::string& key, const char* kind,
                                  int gemIndex, int socketIndex, const char* label) {
    if (key.empty()) return false;
    if (gemIndex < 0 || gemIndex >= (int)inventory_.size()) return false;
    const loot::Item gem = inventory_[(size_t)gemIndex];
    if (!gem.isSocketable()) return false;
    if (!loot::socketAccepts(kind, gem.baseId)) {
        toast(DI_EVENT_INFO, "%s does not fit %s", gem.name.c_str(), label);
        return false;
    }
    ToolMod& mod = toolModFor(key);
    if (socketIndex < 0 || socketIndex >= (int)mod.sockets.size()) return false;
    if (!mod.sockets[(size_t)socketIndex].empty()) {
        toast(DI_EVENT_INFO, "That socket is already filled");
        return false;
    }
    mod.sockets[(size_t)socketIndex] = gem.baseId;
    removeInventoryItem(gemIndex);
    refreshGearBonuses();
    buildLoadout();
    toast(DI_EVENT_LOOT, "Socketed %s into the %s", gem.name.c_str(), label);
    postSound(audio::Sound::ItemPickup, player_.position(), 0.6f, 1.1f);
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::unsocketLifestyle(const std::string& key, const char* label,
                                    int socketIndex) {
    if (key.empty()) return false;
    if ((int)inventory_.size() >= DI_MAX_INVENTORY) return false;
    auto it = toolMods_.find(key);
    if (it == toolMods_.end()) return false;
    if (socketIndex < 0 || socketIndex >= (int)it->second.sockets.size()) return false;
    const std::string id = it->second.sockets[(size_t)socketIndex];
    if (id.empty()) return false;

    std::string base = id;
    int tier = 1;
    const size_t at = id.rfind('@');
    if (at != std::string::npos) {
        base = id.substr(0, at);
        tier = std::max(2, std::min(5, std::atoi(id.substr(at + 1).c_str())));
    }
    loot::Item loose;
    loose.baseId = base;
    loose.slot = "socket";
    loose.ilvl = level_;
    if (const loot::GemDef* gem = loot::findGem(base)) {
        loose.kind = "gem";
        loose.name = tier > 1 ? "Greater " + gem->name : gem->name;
    } else if (const loot::RuneDef* rune = loot::findRune(base)) {
        loose.kind = "rune";
        loose.name = rune->name;
    } else {
        return false;
    }
    loose.rarity = loot::Rarity::Common;
    loose.uid = id + "_loose_" + std::to_string((uint64_t)inventory_.size());
    it->second.sockets[(size_t)socketIndex].clear();
    inventory_.push_back(std::move(loose));
    refreshGearBonuses();
    buildLoadout();
    toast(DI_EVENT_INFO, "Removed %s from the %s", base.c_str(), label);
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::enchantLifestyle(const std::string& key, int enchantIndex,
                                   const char* label) {
    if (key.empty()) return false;
    const auto& defs = loot::enchantDefs();
    if (enchantIndex < 0 || enchantIndex >= (int)defs.size()) return false;
    const loot::EnchantDef& ench = defs[(size_t)enchantIndex];
    ToolMod& mod = toolModFor(key);
    const bool same = mod.enchantId == ench.id;
    const int tier = same ? std::min(5, mod.enchantTier + 1) : 1;
    if (same && mod.enchantTier >= 5) {
        toast(DI_EVENT_INFO, "The %s is already at the final enchant tier", label);
        return false;
    }
    const int cost = ench.cost * tier;
    if (gold_ < cost) {
        toast(DI_EVENT_INFO, "Need %d gold to enchant", cost);
        return false;
    }
    gold_ -= cost;
    mod.enchantId = ench.id;
    mod.enchantTier = tier;
    refreshGearBonuses();
    buildLoadout();
    toast(DI_EVENT_LOOT, "%s: %s tier %d", label, ench.name.c_str(), tier);
    postSound(audio::Sound::UIClick, player_.position(), 0.55f, 1.05f);
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::socketTool(int gemIndex, int socketIndex) {
    return socketLifestyle(equippedToolKey(), "tool", gemIndex, socketIndex, "tool");
}

bool GameRuntime::unsocketTool(int socketIndex) {
    return unsocketLifestyle(equippedToolKey(), "tool", socketIndex);
}

bool GameRuntime::enchantTool(int enchantIndex) {
    return enchantLifestyle(equippedToolKey(), enchantIndex, "tool");
}

bool GameRuntime::socketRod(int gemIndex, int socketIndex) {
    return socketLifestyle(std::string("rod:") + fishing_.rod().id, "rod", gemIndex,
                           socketIndex, "rod");
}

bool GameRuntime::unsocketRod(int socketIndex) {
    return unsocketLifestyle(std::string("rod:") + fishing_.rod().id, "rod", socketIndex);
}

bool GameRuntime::enchantRod(int enchantIndex) {
    return enchantLifestyle(std::string("rod:") + fishing_.rod().id, enchantIndex, "rod");
}

float GameRuntime::gearStatValue(const std::string& stat) const {
    return loot::statOf(gearStats_, stat);
}

void GameRuntime::refreshGearBonuses() {
    gearStats_.clear();
    gearDefense_ = 0.f;
    gearRuneword_.clear();

    auto addItem = [this](int index) {
        if (index < 0 || index >= (int)inventory_.size()) return;
        const loot::Item& item = inventory_[(size_t)index];
        std::string word;
        const loot::StatMap stats = loot::itemStats(item, &word);
        for (const auto& [stat, amount] : stats) loot::addStat(gearStats_, stat, amount);
        if (!word.empty()) gearRuneword_ = word;
        gearDefense_ += item.defense;
    };
    addItem(equippedIdx_);
    for (int slot = SlotHead; slot <= SlotAmulet; ++slot) addItem(gearEquipped_[(size_t)slot]);

    // Gathering tool modifiers feed the live gather rate, yield and rare roll.
    if (const gathering::ToolDef* tool = gathering_.equippedDef()) {
        const std::string key = std::string("tool:") + tool->id;
        loot::StatMap stats;
        if (const auto it = toolMods_.find(key); it != toolMods_.end()) {
            loot::socketStats(it->second.sockets, stats);
            loot::enchantStats(it->second.enchantId, it->second.enchantTier, stats);
        }
        gathering::ToolBonus bonus;
        bonus.speedPct = loot::statOf(stats, "gatherSpeedPct");
        bonus.yieldBonus = (int)std::lround(loot::statOf(stats, "gatherYield"));
        bonus.rarePct = loot::statOf(stats, "gatherRarePct");
        gathering_.setToolBonus(gathering_.equippedTool(), bonus);
    }

    // Fishing rod modifiers feed the reel and the rarity draw.
    {
        const std::string key = std::string("rod:") + fishing_.rod().id;
        loot::StatMap stats;
        if (const auto it = toolMods_.find(key); it != toolMods_.end()) {
            loot::socketStats(it->second.sockets, stats);
            loot::enchantStats(it->second.enchantId, it->second.enchantTier, stats);
        }
        fishing_.setRodBonus(loot::statOf(stats, "fishLuck"),
                             loot::statOf(stats, "fishPower"),
                             loot::statOf(stats, "fishLine"));
    }
}

void GameRuntime::applyGearStatsToWeapon() {
    // Percent damage (dmgPct) is applied once for every attack in
    // playerDamageMult(); here only the weapon's own additive bonuses apply.
    weapon_.damage += loot::statOf(gearStats_, "dmgFlat");

    float element = 0.f;
    switch (weapon_.damageType) {
        case combat::DamageType::Fire: element = loot::statOf(gearStats_, "firePct"); break;
        case combat::DamageType::Cold: element = loot::statOf(gearStats_, "coldPct"); break;
        case combat::DamageType::Shock: element = loot::statOf(gearStats_, "shockPct"); break;
        case combat::DamageType::Holy: element = loot::statOf(gearStats_, "holyPct"); break;
        case combat::DamageType::Shadow: element = loot::statOf(gearStats_, "shadowPct"); break;
        default: break;
    }
    weapon_.damage *= 1.f + element;
    // Negative `enemyDefPct` is armour penetration.
    weapon_.damage *= 1.f - loot::statOf(gearStats_, "enemyDefPct");

    const float fireRate = loot::statOf(gearStats_, "fireRatePct");
    if (fireRate != 0.f) weapon_.fireRate = std::max(0.04f, weapon_.fireRate / (1.f + fireRate));
}

void GameRuntime::usePotion() {
    if (!bootDone_ || dead_ || potions_ <= 0 || potionCd_ > 0.f) return;
    --potions_;
    potionCd_ = 6.f;
    player_.heal(player_.stats().maxHealth * 0.45f);
    player_.stats().invulnTimer = std::max(player_.stats().invulnTimer, 0.6f);
    Effect fx;
    fx.pos = player_.position() + math::Vec3(0.f, 1.f, 0.f);
    fx.dur = 0.6f; fx.size0 = 0.8f; fx.size1 = 3.4f;
    fx.rgba = withAlpha(rgb(220, 38, 38), 210);
    fx.mesh = DI_MESH_SPHERE; fx.flags = DI_FLAG_UNLIT; fx.additive = true;
    effects_.push_back(fx);
    postSound(audio::Sound::PotionDrink, player_.position(), 0.7f,
              rng_.rangeF(0.97f, 1.06f));
}

void GameRuntime::saveNow() { writeSave(); }

// ===========================================================================
// Fishing
// ===========================================================================
namespace {
float distanceTo(const math::Vec3& a, const math::Vec3& b) {
    math::Vec3 d = a - b;
    return d.length();
}
} // namespace

// Pets
bool GameRuntime::petAdopt(int speciesIndex) {
    const auto& all = pets::species();
    if (speciesIndex < 0 || speciesIndex >= (int)all.size()) return false;
    if (!pets_.adopt(speciesIndex, level_, &gold_)) return false;
    toast(DI_EVENT_LOOT, "Adopted %s", all[(size_t)speciesIndex].name.c_str());
    return true;
}

bool GameRuntime::petToggle(int speciesIndex) {
    if (!pets_.toggleSummon(speciesIndex, level_)) return false;
    const std::string active = pets_.activeName(level_);
    toast(DI_EVENT_INFO, "Companions: %s", active.c_str());
    return true;
}

bool GameRuntime::petFeed(int speciesIndex) {
    if (!pets_.feed(speciesIndex, &gold_)) return false;
    toast(DI_EVENT_LOOT, "Bond with %s: %d", pets::species()[(size_t)speciesIndex].name.c_str(),
          pets_.bond(speciesIndex));
    return true;
}

void GameRuntime::petCycleSlot(int slot, int delta) {
    pets_.cycleSlot(slot, delta, level_);
}

// Action catalogue
int GameRuntime::actionCount() const { return ui::kActionCount; }

void GameRuntime::actionState(int index, int target, ActionState& out) const {
    out.enabled = false;
    out.reason.clear();
    const auto& defs = ui::actions();
    if (index < 0 || index >= (int)defs.size()) {
        out.reason = "Unknown action";
        return;
    }
    auto fail = [&out](const std::string& reason) { out.reason = reason; };
    auto win = [&out]() { out.enabled = true; };

    switch (defs[(size_t)index].kind) {
    case ui::ActionKind::Respawn:
        if (!dead_) { fail("You are not dead"); return; }
        win();
        return;
    case ui::ActionKind::UsePotion:
        if (dead_) { fail("You are dead"); return; }
        if (potions_ <= 0) { fail("No potions left"); return; }
        win();
        return;
    case ui::ActionKind::SaveGame:
        if (!bootDone_) { fail("No run in progress"); return; }
        win();
        return;
    case ui::ActionKind::SpireEnter:
        if (spireMode_) { fail("Already inside the Spire"); return; }
        if (dead_) { fail("You are dead"); return; }
        if (duelMode_) { fail("A duel is in progress"); return; }
        win();
        return;
    case ui::ActionKind::SpireExit:
        if (!spireMode_) { fail("Not inside the Spire"); return; }
        win();
        return;
    case ui::ActionKind::EquipItem:
        if (target < 0 || target >= (int)inventory_.size()) { fail("No such item"); return; }
        if (inventory_[(size_t)target].isSocketable()) { fail("That is a gem or rune"); return; }
        win();
        return;
    case ui::ActionKind::SocketGem: {
        const int item = target / 1000;
        const int socket = (target / 100) % 10;
        const int gem = target % 100;
        if (item < 0 || item >= (int)inventory_.size()) { fail("No such item"); return; }
        if (gem < 0 || gem >= (int)inventory_.size()) { fail("No such gem"); return; }
        if (item == gem) { fail("Pick a separate gem"); return; }
        if (!inventory_[(size_t)item].isGear()) { fail("That item has no sockets"); return; }
        if (!inventory_[(size_t)gem].isSocketable()) { fail("That is not a gem or rune"); return; }
        if (socket < 0 || socket >= inventory_[(size_t)item].socketCount) { fail("No such socket"); return; }
        if (!inventory_[(size_t)item].sockets[(size_t)socket].empty()) { fail("Socket already filled"); return; }
        if (!loot::socketAccepts(inventory_[(size_t)item].kind, inventory_[(size_t)gem].baseId)) {
            fail("That gem does not fit"); return;
        }
        win();
        return;
    }
    case ui::ActionKind::UnsocketGem: {
        const int item = target / 10;
        const int socket = target % 10;
        if (item < 0 || item >= (int)inventory_.size()) { fail("No such item"); return; }
        if (socket < 0 || socket >= (int)inventory_[(size_t)item].sockets.size()) { fail("No such socket"); return; }
        if (inventory_[(size_t)item].sockets[(size_t)socket].empty()) { fail("Socket is empty"); return; }
        if ((int)inventory_.size() >= DI_MAX_INVENTORY) { fail("Inventory full"); return; }
        win();
        return;
    }
    case ui::ActionKind::EnchantItem: {
        const int item = target / 100;
        const int ench = target % 100;
        if (item < 0 || item >= (int)inventory_.size()) { fail("No such item"); return; }
        if (!inventory_[(size_t)item].isGear()) { fail("That item cannot be enchanted"); return; }
        const auto& defs = loot::enchantDefs();
        if (ench < 0 || ench >= (int)defs.size()) { fail("No such enchantment"); return; }
        if (inventory_[(size_t)item].enchantId == defs[(size_t)ench].id &&
            inventory_[(size_t)item].enchantTier >= 5) { fail("Already at the final tier"); return; }
        if (gold_ < defs[(size_t)ench].cost) { fail("Not enough gold"); return; }
        win();
        return;
    }
    case ui::ActionKind::FuseGem: {
        if (target < 0 || target >= (int)inventory_.size()) { fail("No such gem"); return; }
        if (inventory_[(size_t)target].kind != "gem") { fail("That is not a gem"); return; }
        int count = 0;
        for (const auto& item : inventory_)
            if (item.kind == "gem" && item.baseId == inventory_[(size_t)target].baseId) ++count;
        if (count < 3) { fail("Need three identical gems"); return; }
        win();
        return;
    }
    case ui::ActionKind::SocketTool: {
        const int socket = target / 100;
        const int gem = target % 100;
        if (gem < 0 || gem >= (int)inventory_.size()) { fail("No such gem"); return; }
        if (!inventory_[(size_t)gem].isSocketable()) { fail("That is not a gem or rune"); return; }
        const int sockets = toolSocketCount();
        if (sockets <= 0) { fail("No tool equipped"); return; }
        if (socket < 0 || socket >= sockets) { fail("No such socket"); return; }
        if (!toolSocketId(socket).empty()) { fail("Socket already filled"); return; }
        win();
        return;
    }
    case ui::ActionKind::EnchantTool: {
        if (equippedToolKey().empty()) { fail("No tool equipped"); return; }
        const auto& defs = loot::enchantDefs();
        if (target < 0 || target >= (int)defs.size()) { fail("No such enchantment"); return; }
        if (gold_ < defs[(size_t)target].cost) { fail("Not enough gold"); return; }
        win();
        return;
    }
    case ui::ActionKind::TravelRegion: {
        if (target < 0 || target >= regionCount()) { fail("No such region"); return; }
        if (spireMode_) { fail("Leave the Spire first"); return; }
        if (duelMode_) { fail("A duel is in progress"); return; }
        if (travel_.travelling()) { fail("A trip is already underway"); return; }
        if (target != region_ && target >= unlockedRegions_) { fail("That region is still sealed"); return; }
        if (target == region_) { fail("You are already there"); return; }
        win();
        return;
    }
    case ui::ActionKind::FishCast:
        if (dead_) { fail("You are dead"); return; }
        if (travel_.travelling()) { fail("Not while travelling"); return; }
        if (!nearFishingWater()) { fail("No water in reach"); return; }
        if (fishing_.phase() != fishing::Phase::Idle) { fail("A line is already out"); return; }
        win();
        return;
    case ui::ActionKind::FishHook:
        if (fishing_.phase() != fishing::Phase::Bite) { fail("No bite on the line"); return; }
        win();
        return;
    case ui::ActionKind::FishKeep:
    case ui::ActionKind::FishSell:
        if (!fishing_.awaitingDecision()) { fail("No fish to land"); return; }
        win();
        return;
    case ui::ActionKind::FishRodNext:
    case ui::ActionKind::FishBaitNext:
        if (fishing_.phase() != fishing::Phase::Idle) { fail("A line is already out"); return; }
        win();
        return;
    case ui::ActionKind::PetAdopt: {
        const auto& species = pets::species();
        if (target < 0 || target >= (int)species.size()) { fail("No such pet"); return; }
        if (pets_.owned(target)) { fail("That pet is already yours"); return; }
        if (level_ < species[(size_t)target].unlockLevel) {
            fail("Requires level " + std::to_string(species[(size_t)target].unlockLevel));
            return;
        }
        if (gold_ < species[(size_t)target].goldCost) {
            fail("Need " + std::to_string(species[(size_t)target].goldCost) + " gold");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::PetSummon:
        if (!pets_.owned(target)) { fail("You do not own that pet"); return; }
        win();
        return;
    case ui::ActionKind::PetFeed:
        if (!pets_.owned(target)) { fail("You do not own that pet"); return; }
        if (gold_ < 40) { fail("Need 40 gold"); return; }
        win();
        return;
    case ui::ActionKind::HuntTrack:
    case ui::ActionKind::HuntAmbush: {
        const auto& all = hunting::quarries();
        if (target < 0 || target >= (int)all.size()) { fail("No such quarry"); return; }
        if (hunting_.busy()) { fail("A hunt is already running"); return; }
        if (level_ < all[(size_t)target].levelReq) {
            fail("Requires level " + std::to_string(all[(size_t)target].levelReq));
            return;
        }
        if (all[(size_t)target].region != region_) { fail("That quarry lives in another region"); return; }
        win();
        return;
    }
    case ui::ActionKind::HuntStrike:
        if (hunting_.phase() != hunting::Phase::Encounter) { fail("No quarry in reach"); return; }
        win();
        return;
    case ui::ActionKind::HuntSellTrophies:
        if (hunting_.totalTrophyUnits() <= 0) { fail("No trophies to sell"); return; }
        win();
        return;
    case ui::ActionKind::HuntSellMaterials:
        if (hunting_.totalMaterialUnits() <= 0) { fail("No hunt materials to sell"); return; }
        win();
        return;
    case ui::ActionKind::GatherBegin:
        if (!gatherCan(target)) { fail("Cannot gather that node here"); return; }
        win();
        return;
    case ui::ActionKind::GatherBuyTool: {
        const auto& defs = gathering::toolDefs();
        if (target < 0 || target >= (int)defs.size()) { fail("No such tool"); return; }
        if (gathering_.toolOwned(target)) { fail("That tool is already yours"); return; }
        if (level_ < defs[(size_t)target].levelReq) {
            fail("Requires level " + std::to_string(defs[(size_t)target].levelReq));
            return;
        }
        if (gold_ < defs[(size_t)target].price) {
            fail("Need " + std::to_string(defs[(size_t)target].price) + " gold");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::GatherEquipTool:
        if (target != -1 && !gathering_.toolOwned(target)) { fail("You do not own that tool"); return; }
        if (target == -1 && gathering_.equippedTool() < 0) { fail("No tool is equipped"); return; }
        win();
        return;
    case ui::ActionKind::GatherRepairTool: {
        const auto& defs = gathering::toolDefs();
        if (target < 0 || target >= (int)defs.size()) { fail("No such tool"); return; }
        if (!gathering_.toolOwned(target)) { fail("You do not own that tool"); return; }
        if (gathering_.toolDurability(target) >= defs[(size_t)target].durability) {
            fail("That tool is already in good repair");
            return;
        }
        if (gold_ <= 0) { fail("Need gold to repair"); return; }
        win();
        return;
    }
    case ui::ActionKind::GatherSell:
        if (gathering_.totalResourceUnits() <= 0) { fail("The pack is empty"); return; }
        win();
        return;
    case ui::ActionKind::BuildPlace: {
        if (!buildCan(target)) {
            std::string why = building_.checkPlacement(target, level_, buildLevelKey());
            fail(why.empty() ? "Cannot build here" : why);
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::BuildCollect:
        if (building_.incomeStacks().empty()) { fail("Nothing to collect"); return; }
        win();
        return;
    case ui::ActionKind::VehicleBuy: {
        const auto& all = vehicles::vehicles();
        if (target < 0 || target >= (int)all.size()) { fail("No such vehicle"); return; }
        if (travel_.owned(target)) { fail("That vehicle is already yours"); return; }
        if (level_ < all[(size_t)target].levelReq) {
            fail("Requires level " + std::to_string(all[(size_t)target].levelReq));
            return;
        }
        if (all[(size_t)target].region >= 0 && all[(size_t)target].region != region_) {
            fail("That vehicle is sold in another region");
            return;
        }
        if (gold_ < all[(size_t)target].goldCost) {
            fail("Need " + std::to_string(all[(size_t)target].goldCost) + " gold");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::VehicleSelect:
        if (!travel_.owned(target)) { fail("You do not own that vehicle"); return; }
        win();
        return;
    case ui::ActionKind::TravelBegin:
        if (target < 0 || target >= regionCount()) { fail("No such region"); return; }
        if (spireMode_) { fail("Leave the Spire first"); return; }
        if (duelMode_) { fail("A duel is in progress"); return; }
        if (target >= unlockedRegions_) { fail("That region is still sealed"); return; }
        if (travel_.travelling()) { fail("A trip is already underway"); return; }
        if (travel_.selected() < 0) { fail("Select a vehicle first"); return; }
        if (travel_.stamina() < vehicles::TravelSystem::kTravelCost) {
            fail("Not enough travel stamina");
            return;
        }
        win();
        return;
    case ui::ActionKind::ShipBuild: {
        std::string why;
        if (!ship_.canBuildNext(level_, gold_, gathering_.resourcesRef(), &why)) {
            fail(why.empty() ? "The next stage is not possible yet" : why);
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::ShipLaunch:
        if (!ship_.ready()) { fail("The ship is not space-worthy yet"); return; }
        if (spireMode_) { fail("Leave the Spire first"); return; }
        if (duelMode_) { fail("A duel is in progress"); return; }
        if (travel_.travelling()) { fail("A trip is already underway"); return; }
        if (target < 0 || target >= planetCount()) { fail("No such planet on the chart"); return; }
        win();
        return;
    case ui::ActionKind::BazaarBuy: {
        const auto& all = bazaar::stock();
        if (target < 0 || target >= (int)all.size()) { fail("No such lot"); return; }
        const bazaar::StockDef& def = all[(size_t)target];
        const int vendorRep = def.faction >= 0 ? factions_.rep(def.faction) : 0;
        const float discount = def.faction >= 0 ? factions_.priceMultiplier(def.faction) : 1.f;
        std::string why;
        if (!bazaar_.canBuy(target, level_, vendorRep, gold_, discount, &why)) {
            fail(why.empty() ? "That lot is not available" : why);
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::FactionDonate: {
        if (target < 0 || target >= (int)factions::factions().size()) { fail("No such faction"); return; }
        const auto& nodes = gathering::nodes();
        if (nodes.empty()) { fail("No resources to donate"); return; }
        if (gathering_.resourceCount(nodes[0].id) < 5) {
            fail("Need 5 units of " + nodes[0].name);
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::FateDraw: {
        if (fate_.drawnCount() >= (int)economy::fateCards().size()) {
            fail("Every fate card has already been drawn");
            return;
        }
        int cheapest = 999999;
        for (size_t i = 0; i < economy::fateCards().size(); ++i) {
            if (fate_.owns((int)i)) continue;
            cheapest = std::min(cheapest, economy::fateCards()[i].cost);
        }
        if (currency_.count(economy::Currency::SoulFragment) < cheapest) {
            fail("Need " + std::to_string(cheapest) + " Soul Fragments");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::GodOffer: {
        const auto& all = economy::gods();
        if (target < 0 || target >= (int)all.size()) { fail("No such god"); return; }
        if (currency_.count(all[(size_t)target].offering) < all[(size_t)target].offeringUnits) {
            fail("Need " + std::to_string(all[(size_t)target].offeringUnits) + " " +
                 economy::currencyName(all[(size_t)target].offering));
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::DuelStart:
        if (!bootDone_) { fail("No run in progress"); return; }
        if (dead_) { fail("You are dead"); return; }
        if (duelMode_) { fail("A duel is already underway"); return; }
        if (spireMode_) { fail("Leave the Spire first"); return; }
        if (target < 0 || target >= duelOpponentCount()) { fail("No such duelist"); return; }
        win();
        return;
    case ui::ActionKind::DuelExit:
        if (!duelMode_) { fail("No duel underway"); return; }
        win();
        return;
    case ui::ActionKind::SkillRank: {
        if (target < 0 || target >= DI_MAX_ABILITIES) { fail("No such skill slot"); return; }
        const std::string& id = loadout_.active[(size_t)target].skillId;
        const auto* def = id.empty() ? nullptr : progression::SkillLibrary::instance().find(id);
        if (!def) { fail("That slot has no skill"); return; }
        if (skillPoints_ <= 0) { fail("No skill points"); return; }
        if (loadout_.active[(size_t)target].rank >= def->maxRank - 1) {
            fail("That skill is already mastered");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::SkillRespec:
        if (dead_) { fail("You are dead"); return; }
        {
            bool spent = false;
            for (const auto& active : loadout_.active) {
                if (active.rank > 0) { spent = true; break; }
            }
            if (!spent) { fail("No skill ranks to refund"); return; }
        }
        win();
        return;
    case ui::ActionKind::ParagonSpend: {
        if (paragonPoints_ <= 0) { fail("No paragon points"); return; }
        int cursor = 0;
        for (const auto& board : progression::ParagonSystem::instance().boards()) {
            for (const auto& node : board.nodes) {
                if (cursor++ != target) continue;
                auto spent = paragonSpent_;
                int available = paragonPoints_;
                if (!progression::ParagonSystem::instance().spend(
                        board.id, node.id, available, spent)) {
                    fail("Allocate an adjacent node first");
                    return;
                }
                win();
                return;
            }
        }
        fail("No such paragon node");
        return;
    }
    case ui::ActionKind::ParagonRespec:
        if (paragonSpent_.empty()) { fail("No paragon points allocated"); return; }
        win();
        return;
    case ui::ActionKind::ParagonSocket: {
        int cursor = 0;
        for (const auto& board : progression::ParagonSystem::instance().boards()) {
            for (const auto& node : board.nodes) {
                if (cursor++ != target) continue;
                if (node.kind != progression::ParagonNodeKind::GlyphSocket) {
                    fail("That node is not a glyph socket");
                    return;
                }
                win();
                return;
            }
        }
        fail("No such paragon node");
        return;
    }
    case ui::ActionKind::ExploreWilds:
        if (dead_) { fail("You are dead"); return; }
        if (openWorldMode_) { fail("Already in the wilds"); return; }
        win();
        return;
    case ui::ActionKind::ReturnCampaign:
        if (dead_) { fail("You are dead"); return; }
        if (!openWorldMode_) { fail("Already in the campaign"); return; }
        win();
        return;
    case ui::ActionKind::ChoosePerk: {
        if ((int)chosenPerks_.size() >= perkSlots()) { fail("No perk slots available"); return; }
        const auto& all = progression::PerkLibrary::instance().all();
        if (target < 0 || target >= (int)all.size()) { fail("No such perk"); return; }
        if (std::find(chosenPerks_.begin(), chosenPerks_.end(), all[(size_t)target].id) != chosenPerks_.end()) {
            fail("Perk already chosen");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::TameAnimal: {
        if (target < 0 || target >= (int)animals::species().size()) { fail("No such animal"); return; }
        const auto& a = animals::species()[(size_t)target];
        if (!a.tameable) { fail("That animal cannot be tamed"); return; }
        if (a.biome != region_) { fail("That animal is not native here"); return; }
        if (level_ < a.levelReq) { fail("Level too low"); return; }
        if (gold_ < a.goldCost) { fail("Not enough gold"); return; }
        if (std::find(tamedAnimals_.begin(), tamedAnimals_.end(), a.id) != tamedAnimals_.end()) {
            fail("Already tamed");
            return;
        }
        win();
        return;
    }
    case ui::ActionKind::Count:
    default:
        fail("Unknown action");
        return;
    }
}

bool GameRuntime::invokeAction(int index, int target) {
    ActionState state;
    actionState(index, target, state);
    if (!state.enabled) return false;

    const auto kind = ui::actions()[(size_t)index].kind;
    switch (kind) {
    case ui::ActionKind::Respawn: respawn(); return true;
    case ui::ActionKind::UsePotion: usePotion(); return true;
    case ui::ActionKind::SaveGame: saveNow(); return true;
    case ui::ActionKind::SpireEnter: startSpire(); return true;
    case ui::ActionKind::SpireExit: exitSpire(); return true;
    case ui::ActionKind::EquipItem: equipItem(target); return true;
    case ui::ActionKind::SocketGem:
        return socketGem(target / 1000, (target / 100) % 10, target % 100);
    case ui::ActionKind::UnsocketGem:
        return unsocketGem(target / 10, target % 10);
    case ui::ActionKind::EnchantItem:
        return enchantItem(target / 100, target % 100);
    case ui::ActionKind::FuseGem: return fuseGems(target);
    case ui::ActionKind::SocketTool:
        return socketTool(target % 100, target / 100);
    case ui::ActionKind::EnchantTool: return enchantTool(target);
    case ui::ActionKind::TravelRegion: travel(target); return true;
    case ui::ActionKind::FishCast: fishingCast(true); fishingCast(false); return true;
    case ui::ActionKind::FishHook: fishingHook(); return true;
    case ui::ActionKind::FishKeep: return fishingResolve(true);
    case ui::ActionKind::FishSell: return fishingResolve(false);
    case ui::ActionKind::FishRodNext: fishingCycleRod(1); return true;
    case ui::ActionKind::FishBaitNext: fishingCycleBait(1); return true;
    case ui::ActionKind::PetAdopt: return petAdopt(target);
    case ui::ActionKind::PetSummon: return petToggle(target);
    case ui::ActionKind::PetFeed: return petFeed(target);
    case ui::ActionKind::HuntTrack: return huntingBegin(target, 0);
    case ui::ActionKind::HuntAmbush: return huntingBegin(target, 1);
    case ui::ActionKind::HuntStrike: return huntingStrike();
    case ui::ActionKind::HuntSellTrophies: huntingSellTrophies(); return true;
    case ui::ActionKind::HuntSellMaterials: huntingSellMaterials(); return true;
    case ui::ActionKind::GatherBegin: return gatherBegin(target);
    case ui::ActionKind::GatherBuyTool: return gatherBuyTool(target);
    case ui::ActionKind::GatherEquipTool: return gatherEquipTool(target);
    case ui::ActionKind::GatherRepairTool: gatherRepairTool(target); return true;
    case ui::ActionKind::GatherSell: gatherSellResources(); return true;
    case ui::ActionKind::BuildPlace: return buildPlace(target);
    case ui::ActionKind::BuildCollect: buildIncome(); return true;
    case ui::ActionKind::VehicleBuy: return vehicleAcquire(target);
    case ui::ActionKind::VehicleSelect: return vehicleSelect(target);
    case ui::ActionKind::TravelBegin: return vehicleTravel(target);
    case ui::ActionKind::ShipBuild: return shipBuildNext();
    case ui::ActionKind::ShipLaunch: return spaceTravel(target);
    case ui::ActionKind::BazaarBuy: return bazaarBuy(target);
    case ui::ActionKind::FactionDonate: return factionDonate(target, 0);
    case ui::ActionKind::FateDraw: return fateDraw();
    case ui::ActionKind::GodOffer: return pantheonOffer(target);
    case ui::ActionKind::DuelStart: return startDuel(target);
    case ui::ActionKind::DuelExit: leaveDuel(); return true;
    case ui::ActionKind::SkillRank: return rankSkill(target);
    case ui::ActionKind::SkillRespec: respecSkills(); return true;
    case ui::ActionKind::ParagonSpend: return paragonSpend(target);
    case ui::ActionKind::ParagonRespec: paragonRespec(); return true;
    case ui::ActionKind::ParagonSocket: return paragonSocket(target);
    case ui::ActionKind::TameAnimal: return animalTame(target);
    case ui::ActionKind::ChoosePerk: return choosePerk(target);
    case ui::ActionKind::ExploreWilds: enterOpenWorld(); return true;
    case ui::ActionKind::ReturnCampaign: exitOpenWorld(); return true;
    case ui::ActionKind::Count:
    default: return false;
    }
}

// Spaceship & planets
int GameRuntime::planetCount() const { return space::chartedPlanetCount(); }

space::Planet GameRuntime::planetAt(int index) const {
    return space::planetForIndex(campaignSeed_, index);
}

bool GameRuntime::shipBuildNext() {
    std::string reason;
    if (!ship_.buildNext(level_, &gold_, &gathering_.resourcesRef(), &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    toast(DI_EVENT_LOOT, "%s", ship_.status().c_str());
    return true;
}

int GameRuntime::currentPlanetIndex() const {
    if (!planetActive_) return -1;
    for (int i = 0; i < planetCount(); ++i) {
        if (planetAt(i).seed == planetSeed_) return i;
    }
    return -1;
}

bool GameRuntime::shipCanBuild() const {
    return ship_.canBuildNext(level_, gold_, gathering_.resourcesRef());
}

int GameRuntime::regionFaction() const {
    return std::max(0, std::min(4, region_));
}

void GameRuntime::applyPermanentBonuses() {
    const economy::Blessing blessing = pantheon_.blessing();
    const float healthBonus = (float)bazaarHealthBonus_ + fateHealthBonus() + blessing.health;
    const float resourceBonus = (float)bazaarResourceBonus_ + fateResourceBonus();
    if (healthBonus > 0.f) {
        player_.stats().maxHealth += healthBonus;
        player_.stats().health = std::min(player_.stats().maxHealth,
                                          player_.stats().health + healthBonus);
    }
    if (resourceBonus > 0.f) {
        resource_.maximum += resourceBonus;
        resource_.current = std::min(resource_.maximum, resource_.current + resourceBonus);
    }
    player_.stats().damageMult *= 1.f + fatePowerBonus() + blessing.power;
}

float GameRuntime::fateHealthBonus() const {
    float total = 0.f;
    const auto& cards = economy::fateCards();
    for (size_t i = 0; i < cards.size(); ++i) {
        if (fate_.owns((int)i) && cards[i].effect == economy::FateEffect::Health) {
            total += cards[i].value;
        }
    }
    return total;
}

float GameRuntime::fateResourceBonus() const {
    float total = 0.f;
    const auto& cards = economy::fateCards();
    for (size_t i = 0; i < cards.size(); ++i) {
        if (fate_.owns((int)i) && cards[i].effect == economy::FateEffect::Vitality) {
            total += cards[i].value;
        }
    }
    return total;
}

float GameRuntime::fatePowerBonus() const {
    float total = 0.f;
    const auto& cards = economy::fateCards();
    for (size_t i = 0; i < cards.size(); ++i) {
        if (fate_.owns((int)i) && cards[i].effect == economy::FateEffect::Power) {
            total += cards[i].value;
        }
    }
    return total;
}

float GameRuntime::fateFortuneBonus() const {
    float total = 0.f;
    const auto& cards = economy::fateCards();
    for (size_t i = 0; i < cards.size(); ++i) {
        if (fate_.owns((int)i) && cards[i].effect == economy::FateEffect::Fortune) {
            total += cards[i].value;
        }
    }
    return total;
}

float GameRuntime::economyFortune() const {
    return fateFortuneBonus() + pantheon_.blessing().fortune;
}

bool GameRuntime::fateDraw() {
    std::string reason;
    const int index = fate_.draw(currency_, &reason);
    if (index < 0) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    const economy::FateCard& card = economy::fateCards()[(size_t)index];
    if (card.effect == economy::FateEffect::Health) {
        player_.stats().maxHealth += card.value;
        player_.stats().health += card.value;
    } else if (card.effect == economy::FateEffect::Vitality) {
        resource_.maximum += card.value;
        resource_.current += card.value;
    } else if (card.effect == economy::FateEffect::Power) {
        player_.stats().damageMult *= 1.f + card.value;
    }
    toast(DI_EVENT_LOOT, "Fate deals %s", card.name.c_str());
    saveDirtyTimer_ = 0.5f;
    return true;
}

bool GameRuntime::pantheonOffer(int godIndex) {
    const auto& all = economy::gods();
    if (godIndex < 0 || godIndex >= (int)all.size()) return false;
    const economy::Blessing before = pantheon_.blessing();
    std::string reason;
    if (!pantheon_.offer(godIndex, currency_, &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    const economy::Blessing after = pantheon_.blessing();
    player_.stats().maxHealth += after.health - before.health;
    player_.stats().health += after.health - before.health;
    player_.stats().damageMult *= 1.f + (after.power - before.power);
    if (pantheon_.tier(godIndex) > 0 && after.health == before.health &&
        after.power == before.power) {
        toast(DI_EVENT_LOOT, "%s accepts your offering", all[(size_t)godIndex].name.c_str());
    } else {
        toast(DI_EVENT_LOOT, "%s blesses you (%d favour)", all[(size_t)godIndex].name.c_str(),
              pantheon_.favor(godIndex));
    }
    saveDirtyTimer_ = 0.5f;
    return true;
}

int GameRuntime::compendiumSync() {
    using economy::CompendiumCategory;
    int awarded = 0;
    awarded += compendium_.observe(CompendiumCategory::Fish, fishing_.logCount());
    awarded += compendium_.observe(CompendiumCategory::Pets, pets_.ownedCount());
    awarded += compendium_.observe(CompendiumCategory::Quarry, hunting_.discoveredCount());
    int resourceKinds = 0;
    for (int i = 0; i < (int)gathering::nodes().size(); ++i) {
        const gathering::NodeState* state = gathering_.nodeState(i);
        if (state && state->gathered > 0) ++resourceKinds;
    }
    awarded += compendium_.observe(CompendiumCategory::Resources, resourceKinds);
    awarded += compendium_.observe(CompendiumCategory::Planets, planetCount());
    int friendly = 0;
    for (int i = 0; i < (int)factions::factions().size(); ++i) {
        if (factions_.rankValue(i) >= 1) ++friendly;
    }
    awarded += compendium_.observe(CompendiumCategory::Factions, friendly);
    if (awarded > 0) {
        currency_.add(economy::Currency::SoulFragment, awarded);
        toast(DI_EVENT_LOOT, "Compendium tier reached — +%d Soul Fragments", awarded);
    }
    return awarded;
}

bool GameRuntime::bazaarBuy(int index) {
    const auto& defs = bazaar::stock();
    if (index < 0 || index >= (int)defs.size()) return false;
    const bazaar::StockDef& def = defs[(size_t)index];
    const int vendorRep = def.faction >= 0 ? factions_.rep(def.faction) : 0;
    const float discount = def.faction >= 0 ? factions_.priceMultiplier(def.faction) : 1.f;

    bazaar::Purchase purchase;
    std::string reason;
    if (!bazaar_.buy(index, level_, vendorRep, discount, &gold_, &purchase, &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }

    switch (purchase.kind) {
    case bazaar::StockKind::Potion:
        potions_ += purchase.amount;
        break;
    case bazaar::StockKind::Resource:
        gathering_.grantResource(purchase.payload, purchase.amount);
        break;
    case bazaar::StockKind::Reputation: {
        const int factionIndex = factions::indexOf(purchase.payload);
        factions_.addRep(factionIndex, purchase.amount);
        break;
    }
    case bazaar::StockKind::Upgrade:
        if (purchase.payload == "max_health") {
            bazaarHealthBonus_ += purchase.amount;
            player_.stats().maxHealth += (float)purchase.amount;
            player_.stats().health = std::min(player_.stats().maxHealth,
                                              player_.stats().health + (float)purchase.amount);
        } else if (purchase.payload == "max_resource") {
            bazaarResourceBonus_ += purchase.amount;
            resource_.maximum += (float)purchase.amount;
            resource_.current = std::min(resource_.maximum,
                                         resource_.current + (float)purchase.amount);
        }
        break;
    }

    if (def.faction >= 0) factions_.addRep(def.faction, 2);
    toast(DI_EVENT_LOOT, "%s — bought for %d gold", def.name.c_str(),
          bazaar_.price(index, discount));
    saveDirtyTimer_ = 0.5f;
    return true;
}

bool GameRuntime::factionDonate(int factionIndex, int resourceIndex) {
    const auto& nodes = gathering::nodes();
    if (factionIndex < 0 || factionIndex >= (int)factions::factions().size()) return false;
    if (resourceIndex < 0 || resourceIndex >= (int)nodes.size()) return false;
    const std::string& resourceId = nodes[(size_t)resourceIndex].id;
    if (gathering_.resourceCount(resourceId) < 5) {
        toast(DI_EVENT_INFO, "Donation needs 5 units of %s",
              nodes[(size_t)resourceIndex].name.c_str());
        return false;
    }
    auto& pack = gathering_.resourcesRef();
    for (auto& entry : pack) {
        if (entry.first != resourceId) continue;
        entry.second -= 5;
    }
    const int gained = factions_.addRep(factionIndex, 25);
    toast(DI_EVENT_LOOT, "Donated 5 %s — %s +%d",
          nodes[(size_t)resourceIndex].name.c_str(),
          factions::factions()[(size_t)factionIndex].name.c_str(), gained);
    saveDirtyTimer_ = 0.5f;
    return true;
}

bool GameRuntime::spaceTravel(int planetIndex) {
    if (!ship_.ready()) {
        toast(DI_EVENT_DANGER, "The ship is not space-worthy yet");
        return false;
    }
    if (spireMode_) {
        toast(DI_EVENT_DANGER, "Leave the Spire before launching.");
        return false;
    }
    if (planetIndex < 0 || planetIndex >= planetCount()) {
        toast(DI_EVENT_INFO, "No such planet on the chart");
        return false;
    }
    const space::Planet target = planetAt(planetIndex);
    std::string reason;
    if (!travel_.travelBeginSpace(target.seed, &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    ship_.launch();
    factions_.addRep(3, 5);
    toast(DI_EVENT_INFO, "Launching for %s", target.name.c_str());
    return true;
}

void GameRuntime::enterPlanet(uint64_t seed) {
    const space::Planet planet = space::generate(seed);
    planet_ = planet;
    planetSeed_ = seed;
    planetActive_ = true;
    hazardTimer_ = 0.f;

    // Planets borrow a biome palette and then shift it, so the surface reads as
    // its own world rather than the region it resembles.
    g_planetArt = planetArtFor(planet);
    g_planetArtActive = true;

    generateLevel(planet.biome, 0, false);
    dead_ = false;
    player_.stats().health = player_.stats().maxHealth;
    resource_.current = resource_.maximum;
    toast(DI_EVENT_INFO, "You land on %s — %s", planet.name.c_str(), planet.traits.c_str());
    saveDirtyTimer_ = 0.2f;
}

// Vehicles
std::string GameRuntime::regionName(int index) const {
    if (index < 0 || index >= 5) return std::string();
    return regionArt(index).name;
}

bool GameRuntime::vehicleAcquire(int vehicleIndex) {
    std::string reason;
    if (!travel_.acquire(vehicleIndex, level_, region_, &gold_, &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    toast(DI_EVENT_LOOT, "%s", travel_.status().c_str());
    return true;
}

bool GameRuntime::vehicleSelect(int vehicleIndex) {
    if (!travel_.select(vehicleIndex)) return false;
    const auto* def = travel_.selectedDef();
    toast(DI_EVENT_INFO, "Riding %s", def ? def->name.c_str() : "nothing");
    return true;
}

bool GameRuntime::vehicleTravel(int region) {
    if (spireMode_) {
        toast(DI_EVENT_DANGER, "Leave the Spire before travelling.");
        return false;
    }
    std::string reason;
    if (!travel_.travelBegin(region, region_, unlockedRegions_, &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    toast(DI_EVENT_INFO, "Departing for the %s", regionArt(region).name.c_str());
    return true;
}

// Building
int GameRuntime::buildLevelKey() const {
    return region_ * 16 + std::min(3, stage_) + (spireMode_ ? 64 : 0);
}

bool GameRuntime::buildCan(int defIndex) const {
    if (!building_.checkPlacement(defIndex, level_, buildLevelKey()).empty()) return false;
    const auto& all = building::structures();
    if (defIndex < 0 || defIndex >= (int)all.size()) return false;
    const building::StructureDef& def = all[(size_t)defIndex];
    if (gold_ < def.goldCost) return false;
    for (const auto& cost : def.costs) {
        int held = 0;
        for (const auto& entry : gathering_.resources()) {
            if (entry.first == cost.first) { held = entry.second; break; }
        }
        if (held < cost.second) return false;
    }
    return true;
}

bool GameRuntime::buildPlace(int defIndex) {
    auto& pack = gathering_.resourcesRef();
    std::string reason;
    const math::Vec3 pos = player_.position();
    if (!building_.place(defIndex, level_, buildLevelKey(), pos.x + 2.5f, pos.z + 1.5f,
                         &pack, &gold_, &reason)) {
        toast(DI_EVENT_INFO, "%s", reason.c_str());
        return false;
    }
    toast(DI_EVENT_LOOT, "%s", building_.status().c_str());
    return true;
}

int GameRuntime::buildIncome() {
    int total = 0;
    for (const auto& entry : building_.incomeStacks()) {
        gathering_.grantResource(entry.first, entry.second);
        total += entry.second;
    }
    building_.clearIncome();
    return total;
}

// Gathering
void GameRuntime::rebuildGatherSites() {
    // The outdoors owns its node sites; campaign regeneration must not
    // overwrite the streamed ones.
    if (openWorldMode_) return;
    const int key = region_ * 16 + std::min(3, stage_) + (spireMode_ ? 64 : 0);
    if (key == gatherSiteKey_) return;
    gatherSiteKey_ = key;
    gatherSpots_.clear();
    gatherSiteIndices_.clear();

    const auto& all = gathering::nodes();
    const int region = std::max(0, std::min(4, region_));
    std::vector<int> regional;
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].region == region) regional.push_back(i);
    }
    if (regional.empty()) {
        for (int i = 0; i < (int)all.size(); ++i) regional.push_back(i);
    }
    if (regional.empty()) {
        // No resource catalogue is loaded: leave the site list empty instead of
        // taking a modulo by zero below.
        return;
    }

    const math::Vec3 offsets[3] = { { -3.5f, 0.f, -7.5f }, { 8.5f, 0.f, -2.5f }, { -2.5f, 0.f, 8.5f } };
    for (int site = 0; site < 3; ++site) {
        math::Vec3 spot = snapWalkable(spawnWorld_ + offsets[site]);
        if (distanceTo(spot, spawnWorld_) <= 1.2f) continue;
        gatherSpots_.push_back(spot);
        gatherSiteIndices_.push_back(regional[((size_t)site * 2 + (size_t)stage_) % regional.size()]);
    }
}

int GameRuntime::gatherSiteResource(int site) const {
    if (site < 0 || site >= (int)gatherSiteIndices_.size()) return -1;
    return gatherSiteIndices_[(size_t)site];
}

bool GameRuntime::nearGatherNode() const {
    for (const auto& spot : gatherSpots_) {
        if (distanceTo(spot, player_.position()) < 4.5f) return true;
    }
    return false;
}

gathering::Context GameRuntime::gatheringContext() const {
    gathering::Context context;
    context.region = std::max(0, std::min(4, region_));
    context.playerLevel = level_;
    context.nearNode = nearGatherNode();
    context.yieldMultiplier = (planetActive_ ? planet_.richness : 1.f) *
                              (1.f + factions_.bonus().gatherYield);
    if (planetActive_) context.favoredResourceId = planet_.dominantResourceId;
    return context;
}

bool GameRuntime::gatherCan(int nodeIndex) const {
    const auto& all = gathering::nodes();
    if (nodeIndex < 0 || nodeIndex >= (int)all.size()) return false;
    const gathering::ResourceNode& node = all[(size_t)nodeIndex];
    if (!nearGatherNode() || gathering_.busy()) return false;
    if (level_ < node.levelReq) return false;
    const auto* state = gathering_.nodeState(nodeIndex);
    if (!state || state->charges <= 0) return false;
    const auto* tool = gathering_.equippedDef();
    if (!tool || tool->family != node.toolFamily) return false;
    if (tool->tier < node.requiredTier) return false;
    if (gathering_.toolDurability(gathering_.equippedTool()) <= 0) return false;
    return true;
}

bool GameRuntime::gatherBegin(int nodeIndex) {
    rebuildGatherSites();
    bool site = false;
    for (int index : gatherSiteIndices_) {
        if (index == nodeIndex) { site = true; break; }
    }
    if (!site) {
        toast(DI_EVENT_INFO, "No such resource node here");
        return false;
    }
    if (!gathering_.begin(nodeIndex, gatheringContext())) {
        toast(DI_EVENT_INFO, "%s", gathering_.status().c_str());
        return false;
    }
    const auto& all = gathering::nodes();
    toast(DI_EVENT_INFO, "Gathering %s", all[(size_t)nodeIndex].name.c_str());
    return true;
}

bool GameRuntime::gatherBuyTool(int toolIndex) {
    if (!gathering_.buyTool(toolIndex, level_, &gold_)) return false;
    toast(DI_EVENT_LOOT, "Bought %s", gathering::toolDefs()[(size_t)toolIndex].name.c_str());
    return true;
}

bool GameRuntime::gatherEquipTool(int toolIndex) {
    if (!gathering_.equipTool(toolIndex)) return false;
    const auto* def = gathering_.equippedDef();
    toast(DI_EVENT_INFO, "Equipped %s", def ? def->name.c_str() : "nothing");
    return true;
}

int GameRuntime::gatherRepairTool(int toolIndex) {
    const int spent = gathering_.repairTool(toolIndex, &gold_);
    if (spent > 0) {
        toast(DI_EVENT_INFO, "Repaired for %d gold", spent);
    }
    return spent;
}

int GameRuntime::gatherSellResources() {
    const int gold = (int)((float)gathering_.sellResources() * (1.f + building_.bonuses().goldFind
                            + travel_.sellBonus() + factions_.bonus().goldFind
                            + factions_.bonus().saleBonus + economyFortune()));
    if (gold > 0) {
        gold_ += gold;
        factions_.addRep(0, 3);
        currency_.add(economy::Currency::BuildToken, std::max(1, gold / 250));
        toast(DI_EVENT_LOOT, "Sold resources for %d gold", gold);
    }
    return gold;
}

// Hunting
bool GameRuntime::huntingBegin(int quarryIndex, int approach) {
    rebuildHuntingTracks();
    const auto& all = hunting::quarries();
    if (quarryIndex < 0 || quarryIndex >= (int)all.size()) return false;
    const hunting::Approach mode =
        approach == 1 ? hunting::Approach::Ambush : hunting::Approach::Track;
    if (!hunting_.begin(quarryIndex, mode, huntingContext())) {
        toast(DI_EVENT_INFO, "%s", hunting_.status().c_str());
        return false;
    }
    toast(DI_EVENT_INFO, "Hunting %s", all[(size_t)quarryIndex].name.c_str());
    return true;
}

bool GameRuntime::animalTame(int speciesIndex) {
    if (speciesIndex < 0 || speciesIndex >= (int)animals::species().size()) return false;
    const auto& a = animals::species()[(size_t)speciesIndex];
    if (!a.tameable || a.levelReq > level_ || gold_ < a.goldCost) return false;
    if (a.biome != region_) return false;
    if (std::find(tamedAnimals_.begin(), tamedAnimals_.end(), a.id) != tamedAnimals_.end())
        return false;
    gold_ -= a.goldCost;
    tamedAnimals_.push_back(a.id);
    toast(DI_EVENT_INFO, "%s joins your pack.", a.name.c_str());
    postSound(audio::Sound::LevelUp, player_.position(), 0.6f, 1.1f);
    buildLoadout();
    saveDirtyTimer_ = 4.f;
    return true;
}

bool GameRuntime::huntingStrike() {
    const int quarryIndex = hunting_.quarryIndex();
    int trophies = 0;
    int materials = 0;
    const hunting::Outcome outcome = hunting_.strike(huntingContext(), &trophies, &materials);
    if (outcome == hunting::Outcome::None) return false;

    const auto& all = hunting::quarries();
    if (outcome == hunting::Outcome::Success) {
        toast(DI_EVENT_LOOT, "%s  ·  +%d %s  ·  +%d %s",
              hunting_.status().c_str(), trophies, all[(size_t)quarryIndex].trophyName.c_str(),
              materials, all[(size_t)quarryIndex].materialName.c_str());
    } else if (outcome == hunting::Outcome::Injured) {
        const int rarity = all[(size_t)quarryIndex].rarity;
        damagePlayer(10.f + 6.f * (float)rarity, player_.position());
        toast(DI_EVENT_DANGER, "%s", hunting_.status().c_str());
    } else {
        toast(DI_EVENT_INFO, "%s", hunting_.status().c_str());
    }
    return true;
}

int GameRuntime::huntingSellTrophies() {
    const int gold = (int)((float)hunting_.sellTrophies() * (1.f + building_.bonuses().goldFind
                            + travel_.sellBonus() + factions_.bonus().goldFind
                            + factions_.bonus().saleBonus + economyFortune()));
    if (gold > 0) {
        gold_ += gold;
        factions_.addRep(1, 3);
        currency_.add(economy::Currency::HuntMark, std::max(1, gold / 300));
        toast(DI_EVENT_LOOT, "Sold trophies for %d gold", gold);
    }
    return gold;
}

int GameRuntime::huntingSellMaterials() {
    const int gold = (int)((float)hunting_.sellMaterials() * (1.f + building_.bonuses().goldFind
                            + travel_.sellBonus() + factions_.bonus().goldFind
                            + factions_.bonus().saleBonus + economyFortune()));
    if (gold > 0) {
        gold_ += gold;
        factions_.addRep(1, 3);
        currency_.add(economy::Currency::HuntMark, std::max(1, gold / 300));
        toast(DI_EVENT_LOOT, "Sold materials for %d gold", gold);
    }
    return gold;
}

void GameRuntime::rebuildHuntingTracks() {
    const int key = region_ * 16 + std::min(3, stage_) + (spireMode_ ? 64 : 0);
    if (key == huntingSpotKey_) return;
    huntingSpotKey_ = key;
    huntingSpots_.clear();

    // Tracks sit off the main path so they read as a detour, not a doorway.
    const math::Vec3 offsets[3] = { { -7.5f, 0.f, 3.5f }, { 4.5f, 0.f, 7.5f }, { 0.5f, 0.f, -4.5f } };
    for (const auto& offset : offsets) {
        math::Vec3 spot = snapWalkable(spawnWorld_ + offset);
        if (distanceTo(spot, spawnWorld_) > 1.2f) huntingSpots_.push_back(spot);
    }
    if (huntingSpots_.empty()) huntingSpots_.push_back(spawnWorld_);
}

bool GameRuntime::nearHuntingTracks() const {
    for (const auto& spot : huntingSpots_) {
        if (distanceTo(spot, player_.position()) < 5.f) return true;
    }
    return false;
}

hunting::Context GameRuntime::huntingContext() const {
    hunting::Context context;
    context.region = std::max(0, std::min(4, region_));
    context.timeOfDay = (int)(time_ / 60.f) % 4;
    context.weather = currentWeather_;
    context.nearTracks = nearHuntingTracks();
    context.luckBonus = pets_.bonus().luck + building_.bonuses().huntLuck;
    context.playerLevel = level_;
    return context;
}

void GameRuntime::rebuildFishingSpots() {
    fishingSpots_.clear();
    const int key = region_ * 16 + std::min(3, stage_) + (spireMode_ ? 64 : 0);
    if (key == fishingSpotKey_) return;
    fishingSpotKey_ = key;

    // Three water's-edge spots around the spawn, snapped onto walkable floor.
    const math::Vec3 offsets[3] = { { 6.5f, 0.f, 1.5f }, { -5.5f, 0.f, 5.f }, { 2.5f, 0.f, -6.5f } };
    for (const auto& offset : offsets) {
        math::Vec3 spot = snapWalkable(spawnWorld_ + offset);
        if (distanceTo(spot, spawnWorld_) > 1.2f) fishingSpots_.push_back(spot);
    }
    if (fishingSpots_.empty()) fishingSpots_.push_back(spawnWorld_);
}

bool GameRuntime::nearFishingWater() const {
    for (const auto& spot : fishingSpots_) {
        if (distanceTo(spot, player_.position()) < 4.f) return true;
    }
    return false;
}

fishing::Context GameRuntime::fishingContext() const {
    fishing::Context context;
    context.region = std::max(0, std::min(4, region_));
    context.timeOfDay = (int)(time_ / 60.f) % 4;
    context.weather = currentWeather_;
    context.nearWater = nearFishingWater();
    context.luckBonus = pets_.bonus().luck + building_.bonuses().fishingLuck + travel_.fishingLuck();
    context.powerBonus = 0.f;
    return context;
}

void GameRuntime::fishingCast(bool held) {
    rebuildFishingSpots();
    fishing_.castHold(held, fishingContext());
    if (fishing_.phase() == fishing::Phase::Charging) {
        inputMove_ = math::Vec2(0.f, 0.f);
        inputFire_ = false;
        hasNavGoal_ = false;
        navPath_.clear();
    }
}

void GameRuntime::fishingHook() {
    fishing_.hook();
}

void GameRuntime::fishingReel(bool held) {
    fishing_.reel(held);
}

bool GameRuntime::fishingResolve(bool keep) {
    int gold = 0;
    if (!fishing_.resolve(keep, &gold)) return false;

    // The caught species' authored crafting drop is real: scales, oils and
    // herbs enter the gathering pack; a jewel drop becomes a socketable gem.
    const std::string dropId = fishing_.lastDropId();
    const int dropCount = fishing_.lastDropCount();
    if (!dropId.empty() && dropCount > 0) {
        if (dropId.rfind("gem_", 0) == 0) {
            loot::Item gem;
            if (const loot::GemDef* def = loot::findGem(dropId)) {
                gem.kind = "gem";
                gem.baseId = def->id;
                gem.name = def->name;
            } else {
                gem = roller_.rollGem(level_);
            }
            gem.slot = "socket";
            gem.ilvl = level_;
            gem.rarity = loot::Rarity::Common;
            gem.uid = dropId + "_fish_" + std::to_string((uint64_t)inventory_.size());
            if ((int)inventory_.size() < DI_MAX_INVENTORY) {
                inventory_.push_back(std::move(gem));
                toast(DI_EVENT_LOOT, "A jewel rolls free from the catch!");
            }
        } else {
            gathering_.grantResource(dropId, dropCount);
        }
    }

    if (!keep && gold > 0) {
        gold_ += gold;
        factions_.addRep(2, 2);
        currency_.add(economy::Currency::FishScale, std::max(1, gold / 120));
        if (gold >= 200) currency_.add(economy::Currency::Pearl, 1);
        saveDirtyTimer_ = 1.f;
    }
    toast(DI_EVENT_LOOT, "%s", fishing_.status().c_str());
    postSound(audio::Sound::ItemPickup, player_.position());
    return true;
}

void GameRuntime::fishingCycleRod(int delta) {
    fishing_.cycleRod(delta);
    toast(DI_EVENT_INFO, "Rod: %s", fishing_.rod().name.c_str());
}

void GameRuntime::fishingCycleBait(int delta) {
    fishing_.cycleBait(delta);
    const auto* bait = fishing_.bait();
    toast(DI_EVENT_INFO, "Bait: %s", bait ? bait->name.c_str() : "none");
}

void GameRuntime::updateFishing(float dt) {
    const fishing::Phase before = fishing_.phase();
    fishing_.update(dt, fishingContext());
    const fishing::Phase after = fishing_.phase();
    (void)before;

    if ((int)after != fishingLastPhase_) {
        fishingLastPhase_ = (int)after;
        switch (after) {
            case fishing::Phase::Bite:
                toast(DI_EVENT_INFO, "A bite! Set the hook.");
                postSound(audio::Sound::Impact, player_.position(), 0.7f, 1.35f);
                break;
            case fishing::Phase::Reeling:
                toast(DI_EVENT_INFO, "Hooked — keep the line taut.");
                postSound(audio::Sound::Swing, player_.position(), 0.8f, 1.2f);
                break;
            case fishing::Phase::Landed:
                toast(DI_EVENT_LOOT, "%s", fishing_.status().c_str());
                postSound(audio::Sound::LegendaryDrop, player_.position(), 0.9f, 1.1f);
                shakeAmount_ = std::max(shakeAmount_, 0.35f);
                break;
            case fishing::Phase::Escaped:
                toast(DI_EVENT_DANGER, "%s", fishing_.status().c_str());
                postSound(audio::Sound::UIError, player_.position(), 0.6f, 0.9f);
                break;
            default:
                break;
        }
    }

    // An escaped line returns the player to normal play automatically; a
    // landed fish waits for the keep/sell decision.
    if (after == fishing::Phase::Escaped) {
        fishing_.dismiss();
        fishingLastPhase_ = 0;
    }
}

void GameRuntime::devUnlockAllRegions() { unlockedRegions_ = 5; }

void GameRuntime::devGrantXp(int amount) { awardXp(amount); }
void GameRuntime::devAddGold(int amount) { gold_ += std::max(0, amount); }

int GameRuntime::devGrantLoot(int kind, int count) {
    int granted = 0;
    for (int i = 0; i < count && (int)inventory_.size() < DI_MAX_INVENTORY; ++i) {
        loot::Item item = kind == 1 ? roller_.rollGem(level_)
                        : kind == 2 ? roller_.rollRune(level_)
                        : roller_.rollGear(level_);
        inventory_.push_back(std::move(item));
        ++granted;
    }
    return granted;
}

int GameRuntime::devGrantSocketable(const std::string& id, int count) {
    const loot::GemDef* gem = loot::findGem(id);
    const loot::RuneDef* rune = loot::findRune(id);
    if (!gem && !rune) return 0;
    int granted = 0;
    for (int i = 0; i < count && (int)inventory_.size() < DI_MAX_INVENTORY; ++i) {
        loot::Item item;
        item.baseId = id;
        item.kind = gem ? "gem" : "rune";
        item.slot = "socket";
        item.ilvl = level_;
        item.rarity = loot::Rarity::Common;
        item.name = gem ? gem->name : rune->name;
        item.uid = id + "_dev_" + std::to_string((uint64_t)inventory_.size());
        inventory_.push_back(std::move(item));
        ++granted;
    }
    return granted;
}

void GameRuntime::devSetBossHealth(float fraction01) {
    if (bossIndex_ < 0 || (size_t)bossIndex_ >= enemies_.size()) return;
    Enemy& en = enemies_[(size_t)bossIndex_];
    if (en.e.stats.state == combat::AIState::Dead) return;
    en.e.position = snapWalkable(en.e.position);
    en.e.stats.hp = en.e.stats.maxHp * std::max(0.f, std::min(1.f, fraction01));
}

// ===========================================================================
// Presence — other heroes sharing this world
// ===========================================================================
void GameRuntime::upsertRemotePlayer(uint64_t id, const char* name, int classId,
                                     int level, const math::Vec3& pos) {
    if (id == 0) return;
    for (auto& r : remotes_) {
        if (r.id != id) continue;
        r.pos = pos;
        const int classes = (int)progression::ClassRegistry::instance().all().size();
        r.classId = std::max(0, std::min(std::max(0, classes - 1), classId));
        r.level = std::max(1, level);
        if (name && *name) {
            r.name = name;
            if (r.name.size() > 23) r.name.resize(23);
        }
        r.stale = 0.f;
        return;
    }
    if ((int)remotes_.size() >= DI_MAX_REMOTE_PLAYERS) return;
    RemotePlayer r;
    r.id = id;
    r.name = name ? name : "";
    if (r.name.size() > 23) r.name.resize(23);
    const int classes = (int)progression::ClassRegistry::instance().all().size();
    r.classId = std::max(0, std::min(std::max(0, classes - 1), classId));
    r.level = std::max(1, level);
    r.pos = pos;
    r.renderPos = pos;
    r.stale = 0.f;
    remotes_.push_back(r);
    // A new soul arriving nearby earns an ethereal notice.
    if ((pos - player_.position()).length() < 30.f)
        postSound(audio::Sound::GhostSpawn, pos, 0.5f, 1.f);
}

void GameRuntime::removeRemotePlayer(uint64_t id) {
    remotes_.erase(std::remove_if(remotes_.begin(), remotes_.end(),
                                  [id](const RemotePlayer& r) { return r.id == id; }),
                   remotes_.end());
}

void GameRuntime::clearRemotePlayers() {
    remotes_.clear();
}

void GameRuntime::updateRemotes(float dt) {
    for (auto& r : remotes_) {
        r.stale += dt;
        // Glide toward the last authoritative position at hero running speed.
        math::Vec3 d = r.pos - r.renderPos;
        d.y = 0.f;
        const float dist = d.length();
        if (dist > 0.02f) {
            const float step = 7.5f * dt;
            if (dist <= step) {
                r.renderPos = r.pos;
            } else {
                r.renderPos += d.normalized() * step;
                r.yaw = std::atan2(d.x, d.z);
            }
        }
    }
    // Presence heartbeats keep players alive; silence beyond a few seconds
    // means the peer disconnected.
    remotes_.erase(std::remove_if(remotes_.begin(), remotes_.end(),
                                  [](const RemotePlayer& r) { return r.stale > 8.f; }),
                   remotes_.end());
}

int GameRuntime::fillRemotePlayers(DIRemotePlayer* out, int maxCount) const {
    if (!out || maxCount <= 0) return 0;
    int n = 0;
    for (const auto& r : remotes_) {
        if (n >= maxCount) break;
        DIRemotePlayer& o = out[n++];
        std::memset(&o, 0, sizeof(o));
        o.id = r.id;
        std::snprintf(o.name, sizeof(o.name), "%s", r.name.c_str());
        o.classId = r.classId;
        o.level = r.level;
        o.x = r.renderPos.x;
        o.y = r.renderPos.y;
        o.z = r.renderPos.z;
        o.yaw = r.yaw;
    }
    return n;
}

// ===========================================================================
// Streamed world render + traversal (WS2)
// ===========================================================================
void GameRuntime::enterOpenWorld() {
    if (!bootDone_) return;
    openWorldMode_ = true;
    hasNavGoal_ = false;
    navPath_.clear();
    // The campaign instance does not follow the player outdoors: retire its
    // enemies, boss, chests, portals, pickups and effects before streaming.
    enemies_.clear();
    boss_.reset();
    bossIndex_ = -1;
    chestProps_.clear();
    portal_.alive = false;
    spireExit_.alive = false;
    pickups_.clear();
    effects_.clear();
    playerProj_.clear();
    enemyProj_.clear();
    worldSpawnedChunks_.clear();
    worldPois_.clear();
    gatherSpots_.clear();
    gatherSiteIndices_.clear();
    gatherSiteKey_ = -1;
    world_.update(0.f, 0.f);
    rebuildWorldGeometry();
    worldRevision_ = world_.streamRevision();
    float sx = 0.f, sz = 0.f;
    if (!world_.standableAt(sx, sz)) {
        for (const auto& entry : world_.loadedChunks()) {
            const auto& ch = entry.second;
            if (ch.hasWater) continue;
            sx = ((float)ch.cx + 0.5f) * world::OpenWorld::kChunkSize;
            sz = ((float)ch.cy + 0.5f) * world::OpenWorld::kChunkSize;
            break;
        }
    }
    player_.setPosition(math::Vec3(sx, world_.heightAt(sx, sz), sz));
    populateOpenWorld();
    camera_ = player::GameCamera();
    followCamera(1.f, true);
}

void GameRuntime::exitOpenWorld() {
    if (!bootDone_) return;
    openWorldMode_ = false;
    worldPois_.clear();
    worldSpawnedChunks_.clear();
    gatherSpots_.clear();
    gatherSiteIndices_.clear();
    gatherSiteKey_ = -1;
    generateLevel(region_, stage_, spireMode_);
}

// ===========================================================================
// Open-world population (WS14)
//
// Chunks do not ship with entities. Each newly loaded chunk deterministically
// seeds its own enemies, harvesting node and POI claims from the campaign seed
// and its coordinates, so the outdoors is authored, reproducible and actually
// populated rather than a counter.
// ===========================================================================
void GameRuntime::populateOpenWorld() {
    if (!openWorldMode_ || !bootDone_) return;

    const auto& allNodes = gathering::nodes();
    auto unitOf = [](uint64_t v) {
        return (float)((weatherMix(v) >> 11) * (1.0 / 9007199254740992.0));
    };

    for (const auto& entry : world_.loadedChunks()) {
        const world::WorldChunk& ch = entry.second;
        if (!worldSpawnedChunks_.insert({ ch.cx, ch.cy }).second) continue;

        const uint64_t h = campaignSeed_ ^
            ((uint64_t)(uint32_t)ch.cx * 0x9E3779B97F4A7C15ULL) ^
            ((uint64_t)(uint32_t)ch.cy * 0xC2B2AE3D27D4EB4FULL);

        // Enemies: one or two per dry chunk, on a standable point.
        const int count = (ch.hasWater ? 0 : 1) + (int)(h % 2u);
        for (int e = 0; e < count && (int)enemies_.size() < 48; ++e) {
            const uint64_t eh = weatherMix(h + (uint64_t)e * 0x9E3779B1u);
            const float x = ((float)ch.cx + 0.08f + 0.84f * unitOf(eh)) *
                            world::OpenWorld::kChunkSize;
            const float z = ((float)ch.cy + 0.08f + 0.84f * unitOf(eh >> 17)) *
                            world::OpenWorld::kChunkSize;
            if (!world_.standableAt(x, z)) continue;
            const int arch = (int)((eh >> 33) % 4u);
            spawnWorldEnemy(math::Vec3(x, world_.heightAt(x, z), z), arch,
                            (eh % 23u) == 0u);
        }

        // Harvesting: a real node site with a regional authored resource.
        if (!ch.hasWater && ((h >> 7) & 1u)) {
            const uint64_t nh = weatherMix(h ^ 0xA5A5A5A5ULL);
            const float x = ((float)ch.cx + 0.2f + 0.6f * unitOf(nh)) *
                            world::OpenWorld::kChunkSize;
            const float z = ((float)ch.cy + 0.2f + 0.6f * unitOf(nh >> 19)) *
                            world::OpenWorld::kChunkSize;
            if (world_.standableAt(x, z) && !allNodes.empty()) {
                std::vector<int> regional;
                for (int i = 0; i < (int)allNodes.size(); ++i)
                    if (allNodes[(size_t)i].region == region_) regional.push_back(i);
                if (regional.empty())
                    for (int i = 0; i < (int)allNodes.size(); ++i) regional.push_back(i);
                gatherSpots_.push_back(math::Vec3(x, world_.heightAt(x, z), z));
                gatherSiteIndices_.push_back(
                    regional[(size_t)((nh >> 5) % regional.size())]);
            }
        }

        // Points of interest: the chunk's authored POIs become claimable state
        // whose reward is persisted by stable key, not by vector position.
        for (int pi = 0; pi < (int)ch.pois.size(); ++pi) {
            const world::WorldPoi& poi = ch.pois[(size_t)pi];
            WorldPoiState st;
            st.pos = math::Vec3(poi.x, world_.heightAt(poi.x, poi.z), poi.z);
            st.name = poi.name.empty() ? "Landmark" : poi.name;
            st.cx = ch.cx;
            st.cy = ch.cy;
            st.index = pi;
            st.key = std::to_string(ch.cx) + ":" + std::to_string(ch.cy) + ":" +
                     std::to_string(pi);
            st.claimed = openWorldClaims_.count(st.key) > 0;
            if (st.claimed) world_.markPoiVisited(ch.cx, ch.cy, pi);
            worldPois_.push_back(std::move(st));
        }
    }
    // A dry starting island can roll few chunks; guarantee the first visit has
    // something to fight and something to see.
    if (enemies_.empty() && world_.standableAt(player_.position().x, player_.position().z)) {
        const math::Vec3 p = player_.position();
        for (int i = 0; i < 2; ++i) {
            const float a = 6.28318f * (float)i / 2.f + 0.7f;
            spawnWorldEnemy(math::Vec3(p.x + std::cos(a) * 7.f, p.y, p.z + std::sin(a) * 7.f),
                            i % 4, false);
        }
    }
}

void GameRuntime::spawnWorldEnemy(const math::Vec3& pos, int arch, bool elite) {
    const auto& all = archetypes();
    if (all.empty()) return;
    arch = std::max(0, std::min((int)all.size() - 1, arch));
    const Archetype& A = all[(size_t)arch];
    const RegionArt& R = artFor(region_);
    const float lv = (float)std::max(1, level_);

    Enemy en;
    en.arch = arch;
    en.e.typeId = R.mob[archetypeSkin(arch)];
    en.e.position = pos;
    en.e.position.y = 0.f;
    en.e.stats.ranged = A.ranged;
    en.e.stats.maxHp = 40.f * (1.f + 0.22f * (lv - 1.f)) * A.hpMul * affixHp_;
    en.e.stats.hp = en.e.stats.maxHp;
    en.e.stats.dmg = 6.f * (1.f + 0.15f * (lv - 1.f)) * A.dmgMul * affixDmg_;
    en.e.stats.speed = A.speed * (1.f + lv * 0.01f);
    en.e.stats.aggroRange = A.ranged ? 24.f : 18.f;
    en.e.stats.attackRange = A.attackRange;
    en.e.stats.attackCd = 1.2f;
    en.e.stats.fireRate = A.ranged ? 1.7f : 1.0f;
    en.e.stats.projSpeed = 25.f;
    en.e.stats.state = combat::AIState::Idle;
    en.e.fireTimer = rng_.rangeF(0.2f, 1.4f);
    en.e.targetDir = math::Vec3(1, 0, 0);
    for (int r = 0; r < 7; ++r) en.resist[r] = A.resist[r];
    en.elite = elite;
    if (elite) {
        en.e.stats.maxHp *= 3.f;
        en.e.stats.hp = en.e.stats.maxHp;
        en.e.stats.dmg *= 1.6f;
        en.e.stats.speed *= 1.1f;
    }
    en.xp = (10.f + lv * 5.f) * (elite ? 3.f : 1.f) * A.hpMul;
    en.goldMin = 2.f + lv * 1.2f;
    en.goldMax = 5.f + lv * 2.6f;
    enemies_.push_back(en);
}

int GameRuntime::activeEnemyCount() const {
    int n = 0;
    for (const auto& en : enemies_)
        if (en.corpseTimer <= 0.f && en.e.stats.state != combat::AIState::Dead) ++n;
    return n;
}

bool GameRuntime::nearWorldPoi() const {
    const math::Vec3 pp = player_.position();
    for (const auto& poi : worldPois_) {
        if (poi.claimed) continue;
        if ((poi.pos - pp).length() < 4.f) return true;
    }
    return false;
}

bool GameRuntime::devTeleportToWorldNode(int site) {
    if (site < 0 || site >= (int)gatherSpots_.size()) return false;
    player_.setPosition(gatherSpots_[(size_t)site]);
    return true;
}

bool GameRuntime::devTeleportToWorldPoi(int index) {
    if (index < 0 || index >= (int)worldPois_.size()) return false;
    player_.setPosition(worldPois_[(size_t)index].pos);
    return true;
}

void GameRuntime::devSpawnTrainingDummy(float distance) {
    const math::Vec3 aim = player_.aimDir();
    math::Vec3 pos = player_.position() + aim * std::max(1.f, distance);
    pos.y = 0.f;
    spawnWorldEnemy(pos, 0, false);
}

bool GameRuntime::devAssignSkill(int slot, const std::string& id) {
    if (slot < 0 || slot >= DI_MAX_ABILITIES) return false;
    const auto* def = progression::SkillLibrary::instance().find(id);
    if (!def || !progression::LoadoutManager::fitsSlot(*def, slot)) return false;
    loadout_.active[(size_t)slot].skillId = id;
    loadout_.active[(size_t)slot].rank = 0;
    loadout_.active[(size_t)slot].cdTimer = 0.f;
    abilityCdMax_[(size_t)slot] = def->cooldown;
    abilityCd_[(size_t)slot] = 0.f;
    resource_.current = resource_.maximum;
    return true;
}

void GameRuntime::devClearEnemies() {
    enemies_.clear();
    boss_.reset();
    bossIndex_ = -1;
}

void GameRuntime::devSetPlayerHealth(float fraction01) {
    player_.stats().health = player_.stats().maxHealth *
                             std::max(0.01f, std::min(1.f, fraction01));
}

float GameRuntime::devPlayerHealthFraction() const {
    const float maxHealth = player_.stats().maxHealth;
    return maxHealth > 0.f ? player_.stats().health / maxHealth : 0.f;
}

float GameRuntime::devNearestEnemyHealthFraction() const {
    const math::Vec3 pp = player_.position();
    const Enemy* best = nullptr;
    float bestDist = 1e9f;
    for (const auto& en : enemies_) {
        if (en.corpseTimer > 0.f || en.e.stats.state == combat::AIState::Dead) continue;
        const float d = (en.e.position - pp).lengthSq();
        if (d < bestDist) { bestDist = d; best = &en; }
    }
    if (!best || best->e.stats.maxHp <= 0.f) return 0.f;
    return best->e.stats.hp / best->e.stats.maxHp;
}

bool GameRuntime::devSetNearestEnemyHealth(float fraction01) {
    const math::Vec3 pp = player_.position();
    Enemy* best = nullptr;
    float bestDist = 1e9f;
    for (auto& en : enemies_) {
        if (en.corpseTimer > 0.f || en.e.stats.state == combat::AIState::Dead) continue;
        const float d = (en.e.position - pp).lengthSq();
        if (d < bestDist) { bestDist = d; best = &en; }
    }
    if (!best) return false;
    best->e.stats.hp = best->e.stats.maxHp * std::max(0.f, std::min(1.f, fraction01));
    return true;
}

void GameRuntime::rebuildWorldGeometry() {
    worldGeom_.clear();
    worldSoil_.clear();
    worldWater_.clear();
    worldDressing_.clear();
    if (world_.biomes().empty()) return;

    const int cells = world::OpenWorld::kMeshCells;
    const float cell = world::OpenWorld::kChunkSize / (float)cells;
    const float sub = cell * 0.5f;          // 4 m sub-tile: sloped, shaped terrain
    const int subDiv = 2;

    auto hash01 = [](int a, int b, int c) -> float {
        uint32_t h = (uint32_t)a * 73856093u ^ (uint32_t)b * 19349663u ^
                     (uint32_t)c * 83492791u;
        h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        return (float)(h & 0xFFFFFFu) / (float)0x1000000u;
    };
    struct BiomeDensity { float grass, flowers, bush, trees, rocks, shrubs; };
    auto densityFor = [](const std::string& id) -> BiomeDensity {
        auto has = [&](const char* k) { return id.find(k) != std::string::npos; };
        if (has("verdant") || has("meadow") || has("forest") || has("grove"))
            return { 0.62f, 0.12f, 0.12f, 0.09f, 0.07f, 0.20f };
        if (has("frozen") || has("snow") || has("ice") || has("frost"))
            return { 0.07f, 0.00f, 0.02f, 0.06f, 0.12f, 0.05f };
        if (has("ashen") || has("volcan") || has("burn") || has("cinder"))
            return { 0.05f, 0.00f, 0.03f, 0.02f, 0.28f, 0.10f };
        if (has("crypt") || has("marsh") || has("fallow") || has("dead") || has("blight"))
            return { 0.16f, 0.02f, 0.08f, 0.05f, 0.18f, 0.18f };
        if (has("sky") || has("high") || has("cloud") || has("aether"))
            return { 0.40f, 0.10f, 0.08f, 0.05f, 0.14f, 0.12f };
        return { 0.50f, 0.08f, 0.11f, 0.08f, 0.10f, 0.20f };
    };
    const char* treeIds[3] = { "prop:tree_oak", "prop:tree_birch", "prop:pine" };
    int treeMeshes[3] = { -1, -1, -1 };
    int grassMesh = -1, flowerMesh = -1, bushMesh = -1, rockMesh = -1;
    int fenceMesh = -1, barrelMesh = -1, crateMesh = -1, lanternMesh = -1;
    if (models_) {
        const models::Registry* reg = models_.get();
        for (int i = 0; i < 3; ++i) treeMeshes[i] = modelMeshId(reg, treeIds[i], "main");
        grassMesh = modelMeshId(reg, "prop:grass_tuft", "main");
        flowerMesh = modelMeshId(reg, "prop:flowers", "main");
        bushMesh = modelMeshId(reg, "prop:bush", "main");
        rockMesh = modelMeshId(reg, "prop:rock_small", "main");
        fenceMesh = modelMeshId(reg, "prop:fence", "main");
        barrelMesh = modelMeshId(reg, "prop:barrel", "main");
        crateMesh = modelMeshId(reg, "prop:crate_stack", "main");
        lanternMesh = modelMeshId(reg, "prop:lantern_post", "main");
    }

    for (const auto& entry : world_.loadedChunks()) {
        const world::WorldChunk& ch = entry.second;
        const int biomeIdx = std::max(0, std::min((int)world_.biomes().size() - 1, ch.biome));
        const auto& biome = world_.biomes()[(size_t)biomeIdx];
        const uint32_t surface = parseHex(biome.surfaceHex, rgb(86, 104, 72));
        const uint32_t water = parseHex(biome.waterHex, rgb(52, 104, 138));
        const uint32_t riser = shade(surface, 0.64f);
        const uint32_t groundTex = groundTexForBiome(biome.id);
        const BiomeDensity dens = densityFor(biome.id);

        for (int gy = 0; gy < cells; ++gy) {
            for (int gx = 0; gx < cells; ++gx) {
                const float x0 = ((float)ch.cx + (float)gx / (float)cells) *
                                 world::OpenWorld::kChunkSize;
                const float z0 = ((float)ch.cy + (float)gy / (float)cells) *
                                 world::OpenWorld::kChunkSize;
                // Sample the height field at the cell corners, then split the
                // 8 m cell into 2x2 sloped 4 m sub-tiles. Every sub-tile sits
                // on the real height field so slopes, mounds and cliff edges
                // are real geometry instead of a flat tile grid.
                float hs[3][3];
                for (int j = 0; j < 3; ++j)
                    for (int i = 0; i < 3; ++i)
                        hs[j][i] = world_.heightAt(x0 + (float)i * sub, z0 + (float)j * sub);
                float minH = hs[0][0], maxH = hs[0][0];
                for (int j = 0; j < 3; ++j)
                    for (int i = 0; i < 3; ++i) {
                        minH = std::min(minH, hs[j][i]);
                        maxH = std::max(maxH, hs[j][i]);
                    }
                for (int sj = 0; sj < subDiv; ++sj) {
                    for (int si = 0; si < subDiv; ++si) {
                        // Bilinear patch fitted to the four sub-tile corners:
                        // h(u,v) = hMid + b*u + c*v + d*u*v, u,v in [-1,1].
                        // The vertex shader displaces the quad corners with
                        // these terms, so every sub-tile follows the height
                        // field (slopes, mounds, cliff edges) exactly.
                        const float hA = hs[sj][si];
                        const float hB = hs[sj][si + 1];
                        const float hC = hs[sj + 1][si + 1];
                        const float hD = hs[sj + 1][si];
                        const float hMid = (hA + hB + hC + hD) * 0.25f;
                        const float bU = 0.25f * ((hB - hA) + (hC - hD));
                        const float cV = 0.25f * ((hD - hA) + (hC - hB));
                        const float dUV = 0.25f * (hA - hB - hD + hC);
                        const float wx = x0 + ((float)si + 0.5f) * sub;
                        const float wz = z0 + ((float)sj + 0.5f) * sub;
                        const float lift = std::max(0.f, std::min(0.45f, (hMid - 1.f) * 0.04f));
                        worldGeom_.push_back(mkInst(wx, hMid, wz, 0.f,
                                                    sub + 0.02f, 1.f, sub + 0.02f,
                                                    shade(0xFFFFFFFFu, 0.84f + lift * 0.4f), 0.f,
                                                    DI_MESH_QUAD,
                                                    DI_FLAG_TEXTURED | DI_FLAG_GROUND_UV |
                                                    DI_FLAG_GROUND_SLOPE,
                                                    0.f, groundTex, bU, cV, dUV));
                    }
                }
                // Solid soil column under the whole 8 m cell, topped just
                // below its lowest point so it never pokes through slopes.
                const float soilTop = minH - 0.06f;
                const float soilBase = minH - 10.f;
                worldSoil_.push_back(mkInst(x0 + cell * 0.5f, soilBase, z0 + cell * 0.5f, 0.f,
                                            cell + 0.14f, std::max(0.2f, soilTop - soilBase), cell + 0.14f,
                                            riser, 0.02f, DI_MESH_BOX,
                                            DI_FLAG_TEXTURED, 0.f, groundTex));

                // ---- world dressing: scatter foliage and rocks per biome ----
                const float cxw = x0 + cell * 0.5f;
                const float czw = z0 + cell * 0.5f;
                const bool inTown = openWorldMode_ && openingActive_ &&
                    (cxw - openingTown_.x) * (cxw - openingTown_.x) +
                    (czw - openingTown_.z) * (czw - openingTown_.z) <
                    (openingTownRadius_ + 5.f) * (openingTownRadius_ + 5.f);
                for (int slot = 0; slot < 2; ++slot) {
                    const int seed = ch.cx * 7381 + ch.cy * 4133 + gx * 131 + gy * 17 + slot * 7;
                    const float r1 = hash01(seed, 1, 11);
                    const float r2 = hash01(seed, 2, 23);
                    const float r3 = hash01(seed, 3, 37);
                    const float r4 = hash01(seed, 4, 51);
                    const float sx = x0 + r1 * cell;
                    const float sz = z0 + r2 * cell;
                    const float sy = world_.heightAt(sx, sz);
                    if (sy < world_.waterLevel() + 0.35f) continue;
                    if (inTown || (openWorldMode_ && openingActive_ &&
                        (sx - openingTown_.x) * (sx - openingTown_.x) +
                        (sz - openingTown_.z) * (sz - openingTown_.z) <
                        (openingTownRadius_ + 3.f) * (openingTownRadius_ + 3.f))) continue;
                    int mesh = -1;
                    float sc = 1.f, em = 0.f;
                    // Weighted pick: grass/flowers are common, trees and rocks
                    // follow the biome density table.
                    const float total = dens.grass + dens.flowers + dens.bush + dens.trees + dens.rocks;
                    float pick = r3 * total;
                    if ((pick -= dens.grass) < 0.f) {
                        mesh = (slot == 0 && r4 < 0.14f && flowerMesh >= 0 && dens.flowers > 0.01f)
                                   ? flowerMesh : grassMesh;
                        sc = 0.85f + r4 * 0.75f;
                    } else if ((pick -= dens.flowers) < 0.f) {
                        mesh = (r4 > 0.35f) ? flowerMesh : grassMesh;
                        sc = 0.9f + r4 * 0.5f;
                    } else if ((pick -= dens.bush) < 0.f) {
                        if (slot > 0) continue;
                        mesh = bushMesh;
                        sc = 0.8f + r4 * 0.7f;
                    } else if ((pick -= dens.trees) < 0.f) {
                        if (slot != 0) continue; // at most one big tree per 8 m cell
                        const int ti = (int)(r4 * 2.99f);
                        mesh = treeMeshes[ti];
                        sc = 0.85f + r2 * 0.55f;
                    } else {
                        if (slot > 0 && r4 > 0.45f) continue;
                        mesh = (r4 > 0.72f && slot == 0) ? -1 : rockMesh;
                        if (mesh < 0) mesh = (treeMeshes[0] >= 0) ? rockMesh : -1;
                        sc = 0.7f + r4 * 0.9f;
                        if (mesh >= 0 && (ch.cx + ch.cy + gx + gy) % 11 == 0 && barrelMesh >= 0) {
                            // rare rock cell also carries a small crate/barrel
                            // cluster at the edge of the cell
                            mesh = ((seed & 1) != 0) ? barrelMesh : crateMesh;
                            sc = 0.8f + r4 * 0.3f;
                        }
                    }
                    if (mesh < 0) continue;
                    pushModelMesh(worldDressing_, mesh, sx, sy - 0.12f * sc, sz, r4 * 6.2832f,
                                  sc, sc, sc, em, 0xFFFFFFFFu, r1 * 6.2832f);
                }
            }
        }
        if (ch.hasWater) {
            for (int gy = 0; gy < cells; ++gy) {
                for (int gx = 0; gx < cells; ++gx) {
                    const float wx = ((float)ch.cx + ((float)gx + 0.5f) /
                                      (float)cells) * world::OpenWorld::kChunkSize;
                    const float wz = ((float)ch.cy + ((float)gy + 0.5f) /
                                      (float)cells) * world::OpenWorld::kChunkSize;
                    worldWater_.push_back(
                        mkInst(wx, world_.waterLevel(), wz, 0.f,
                               cell + 0.12f, 1.f, cell + 0.12f,
                               withAlpha(water, 176), 0.18f,
                               DI_MESH_QUAD, DI_FLAG_UNLIT));
                }
            }
        }
    }

    // Fences, barrels, crates and lantern posts along the way into Oakhaven
    // and around its square, spaced deterministically by the opening layout.
    if (openWorldMode_ && openingActive_ && models_) {
        const models::Registry* reg = models_.get();
        (void)reg;
        // Fence run on both sides of the path from the gate toward town.
        const float gx = openingGateLx_, gz = openingGateLz_;
        const float tx = openingTownLx_, tz = openingTownLz_;
        const float dx = tx - gx, dz = tz - gz;
        const float len = std::sqrt(dx * dx + dz * dz);
        if (len > 1.f && fenceMesh >= 0) {
            const float ux = dx / len, uz = dz / len;
            const float px = -uz, pz = ux;
            const int panels = std::min(10, (int)(len / 4.f));
            for (int i = 0; i < panels; ++i) {
                const float f = (float)i / (float)std::max(1, panels - 1);
                const float lx = gx + dx * (0.35f + 0.45f * f);
                const float lz = gz + dz * (0.35f + 0.45f * f);
                for (int side = -1; side <= 1; side += 2) {
                    const math::Vec3 w = localToWorld(lx + px * 5.2f * (float)side,
                                                     lz + pz * 5.2f * (float)side,
                                                     openingOriginX_, openingOriginZ_, openingYaw_);
                    const float wy = world_.heightAt(w.x, w.z);
                    if (wy < world_.waterLevel() + 0.4f) continue;
                    float yaw2 = std::atan2(ux, uz) + openingYaw_ + 1.5708f;
                    pushModelMesh(worldDressing_, fenceMesh, w.x, wy - 0.07f, w.z, yaw2,
                                  1.f, 1.f, 1.f, 0.f, 0xFFFFFFFFu, (float)i * 0.6f);
                }
            }
        }
        // Lantern posts and storage around the town square.
        for (int i = 0; i < 8; ++i) {
            const float a = (float)i / 8.f * 6.2832f + 0.3f;
            const float r = openingTownRadius_ * 0.34f;
            const math::Vec3 w = localToWorld(tx + std::cos(a) * r, tz + std::sin(a) * r,
                                             openingOriginX_, openingOriginZ_, openingYaw_);
            const float wy = world_.heightAt(w.x, w.z);
            const bool lamp = (i % 2 == 0) && lanternMesh >= 0;
            const int m = lamp ? lanternMesh : ((i % 4 == 1) ? barrelMesh : crateMesh);
            if (m < 0) continue;
            pushModelMesh(worldDressing_, m, w.x, wy - 0.04f, w.z, a + openingYaw_,
                          1.f, 1.f, 1.f, 0.f, 0xFFFFFFFFu, (float)i);
            if (lamp) {
                instAdd_.push_back(mkInst(w.x + std::cos(a + openingYaw_ + 1.5708f) * 0.6f,
                                          wy + 2.05f, w.z - std::sin(a + openingYaw_ + 1.5708f) * 0.6f,
                                          0.f, 1.4f, 1.4f, 1.4f,
                                          withAlpha(rgb(255, 208, 128), 62), 0.5f,
                                          DI_MESH_SPHERE, DI_FLAG_UNLIT, time_ * 1.8f + (float)i));
            }
        }
    }
}

// ===========================================================================
// Snapshots
// ===========================================================================
void GameRuntime::rebuildInstances() {
    instOpaque_.clear();
    instTrans_.clear();
    instAdd_.clear();

    const RegionArt& R = artFor(region_);
    const float dtAnim = std::max(0.f, std::min(0.1f, time_ - lastAnimTime_));
    lastAnimTime_ = time_;
    // Yaw that turns a thin 3D box to face the camera (health pips, labels).
    const float barYaw = camera_.yawDeg() * 0.01745329f;

    // ---- cinematic boss arena props --------------------------------------
    if (bossEncounter_) {
        for (const auto& prop : bossEncounter_->props) {
            const float baseY = std::max(0.f, prop.position.y);
            if (prop.isLightSource) {
                pushBrazier3D(instOpaque_, instAdd_, models_.get(), prop.position.x, baseY,
                              prop.position.z, prop.scale * 1.05f, R.trim, time_ * 2.2f);
            } else {
                pushPillar3D(instOpaque_, models_.get(), prop.position.x, baseY, prop.position.z,
                             prop.scale * 0.62f, prop.scale * 2.1f,
                             rgb(128, 122, 116), rgb(168, 148, 104));
                instTrans_.push_back(mkSoftShadow(prop.position.x, baseY + 0.028f,
                                                  prop.position.z, prop.scale * 1.1f,
                                                  prop.scale * 0.8f, 95));
            }
        }
    }

    // ---- fishing spots ----------------------------------------------------
    // Named water's-edge spots for the current level: a still blue pool with a
    // soft additive ring. Standing on one enables the fishing cast.
    rebuildFishingSpots();
    for (const auto& spot : fishingSpots_) {
        instTrans_.push_back(mkInst(spot.x, 0.02f, spot.z, 0.f, 3.2f, 1.f, 3.2f,
                                    withAlpha(rgb(58, 148, 198), 95), 0.08f,
                                    DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.4f));
        instAdd_.push_back(mkInst(spot.x, 0.03f, spot.z, 0.f, 4.4f, 1.f, 4.4f,
                                  withAlpha(rgb(120, 220, 255), 50), 0.30f,
                                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.8f));
    }

    // ---- hunting tracks ---------------------------------------------------
    // Fresh tracks: a dark earth patch inside a slow amber ring. Standing on
    // one lets the journal start a stalk.
    for (const auto& spot : huntingSpots_) {
        instTrans_.push_back(mkInst(spot.x, 0.02f, spot.z, 0.f, 2.6f, 1.f, 2.6f,
                                    withAlpha(rgb(84, 62, 40), 105), 0.08f,
                                    DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.25f));
        instAdd_.push_back(mkInst(spot.x, 0.03f, spot.z, 0.f, 3.8f, 1.f, 3.8f,
                                  withAlpha(rgb(214, 168, 92), 42), 0.28f,
                                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.6f));
    }

    // ---- gathering sites --------------------------------------------------
    // Resource outcrops: a dedicated node model on a mossy patch inside a pale
    // jade ring.
    for (size_t gi = 0; gi < gatherSpots_.size(); ++gi) {
        const auto& spot = gatherSpots_[gi];
        instTrans_.push_back(mkInst(spot.x, 0.02f, spot.z, 0.f, 2.2f, 1.f, 2.2f,
                                    withAlpha(rgb(74, 88, 70), 100), 0.08f,
                                    DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.3f));
        instAdd_.push_back(mkInst(spot.x, 0.03f, spot.z, 0.f, 3.4f, 1.f, 3.4f,
                                  withAlpha(rgb(150, 226, 190), 42), 0.28f,
                                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.7f));
        if (gi < gatherSiteIndices_.size()) {
            const int ni = gatherSiteIndices_[gi];
            const auto& nodes = gathering::nodes();
            if (ni >= 0 && ni < (int)nodes.size()) {
                const int nmid = modelMeshId(models_.get(), "node:" + nodes[(size_t)ni].id, "main");
                if (nmid >= 0) {
                    pushModelMesh(instOpaque_, nmid, spot.x, spot.y, spot.z,
                                  (float)((ni * 37) % 628) * 0.01f, 1.f, 1.f, 1.f, 0.f);
                }
            }
        }
    }

    // ---- structures -------------------------------------------------------
    // Completed builds are solid stone-and-timber boxes; anything still rising
    // reads as pale scaffolding with an amber ring.
    for (const auto& placed : building_.placed()) {
        if (placed.def < 0 || placed.def >= (int)building::structures().size()) continue;
        const building::StructureDef& def = building::structures()[(size_t)placed.def];
        if (placed.complete) {
            const int bmid = modelMeshId(models_.get(), "building:" + def.id, "main");
            if (bmid >= 0) {
                pushModelMesh(instOpaque_, bmid, placed.x, 0.f, placed.z, 0.f,
                              1.f, 1.f, 1.f, 0.f);
            } else {
                const float height = 1.2f + 0.02f * (float)def.levelReq;
                instOpaque_.push_back(mkInst(placed.x, 0.f, placed.z, 0.f,
                                              1.6f, height, 1.6f,
                                              rgb(126, 110, 90), 0.f,
                                              DI_MESH_CAPSULE, 0));
                instOpaque_.push_back(mkInst(placed.x, height, placed.z, 0.f,
                                              1.9f, 0.18f, 1.9f,
                                              withAlpha(rgb(64, 54, 42), 235), 0.f,
                                              DI_MESH_QUAD, 0));
            }
        } else {
            instAdd_.push_back(mkInst(placed.x, 0.02f, placed.z, 0.f, 1.8f, 1.f, 1.8f,
                                      withAlpha(rgb(206, 176, 120), 55), 0.28f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 1.4f));
        }
    }

    // ---- corpses ----------------------------------------------------------
    for (const auto& en : enemies_) {
        if (en.e.stats.state != combat::AIState::Dead) continue;
        const float t = std::max(0.f, std::min(1.f, en.corpseTimer / 1.5f));
        const uint32_t col = withAlpha(shade(en.boss ? R.accent : rgb(70, 60, 56), 0.55f),
                                       (uint8_t)(255.f * t));
        instOpaque_.push_back(mkInst(en.e.position.x, 0.f, en.e.position.z, 0.f,
                                     1.1f, 0.22f, 1.1f, col, 0.f, DI_MESH_CAPSULE, 0));
    }

    // ---- living enemies ---------------------------------------------------
    for (auto& en : enemies_) {
        if (en.e.stats.state == combat::AIState::Dead) continue;
        const bool boss = en.boss;
        math::Vec3 dir = en.e.targetDir; dir.y = 0;
        const float yaw = (dir.length() > 1e-3f) ? std::atan2(dir.x, dir.z) : 0.f;
        const float baseY = std::max(0.f, en.e.position.y);

        // Stride phase advances per metre walked so step cadence follows speed.
        float emdx = 0.f, emdz = 0.f;
        if (en.animInit) {
            emdx = en.e.position.x - en.animLastX;
            emdz = en.e.position.z - en.animLastZ;
        }
        en.animLastX = en.e.position.x;
        en.animLastZ = en.e.position.z;
        en.animInit = true;
        const float emoved = std::sqrt(emdx * emdx + emdz * emdz);
        const float emoving = emoved > 0.0004f ? 1.f : 0.f;
        en.walkBlend += (emoving - en.walkBlend) * std::min(1.f, dtAnim * 14.f);
        en.animPhase = std::fmod(en.animPhase +
                                 (emoving > 0.5f ? emoved * (boss ? 2.2f : 3.8f)
                                                 : dtAnim * 1.4f), 628.31853f);

        const float archSize = archetypes()[(size_t)std::max(0, std::min(3, en.arch))].size;
        const float scale = boss ? 2.15f
            : archSize * (en.elite ? 1.2f : 1.f) * (en.openingMob ? en.modelScale : 1.f);
        const int arch = std::max(0, std::min(3, en.arch));
        const uint32_t regionTint = R.enemyColor[arch] ? R.enemyColor[arch] : rgb(132, 76, 62);
        FigurePalette pal;
        pal.cloth = boss ? R.accent : (en.elite ? shade(regionTint, 1.25f) : regionTint);
        pal.clothDark = shade(pal.cloth, 0.58f);
        pal.trim = boss ? rgb(214, 176, 88) : shade(regionTint, 0.8f);
        pal.metal = rgb(150, 150, 158);
        pal.glow = boss ? rgb(255, 180, 80) : rgb(255, 120, 80);
        int weaponKind = -1;
        if (arch == 0) {
            pal.skin = rgb(126, 156, 96);
            weaponKind = 11;
        } else if (arch == 1) {
            pal.skin = rgb(142, 126, 104);
            pal.bulk = true;
            pal.horns = true;
            weaponKind = 11;
        } else if (arch == 2) {
            pal.skin = rgb(186, 152, 122);
            weaponKind = 7;
        } else {
            pal.skin = rgb(110, 98, 118);
            pal.quadruped = true;
            pal.glow = rgb(220, 80, 200);
        }
        if (boss) {
            pal.skin = rgb(96, 88, 110);
            pal.horns = true;
            pal.cloak = true;
            pal.bulk = true;
            pal.glow = rgb(255, 150, 60);
            weaponKind = 11;
        }
        if (en.openingMob) pal.quadruped = true;
        if (en.hitFlash > 0.f) {
            const float k = 1.f + en.hitFlash * 2.2f;
            pal.cloth = shade(pal.cloth, k);
            pal.skin = shade(pal.skin, 1.f + en.hitFlash * 1.6f);
            pal.clothDark = shade(pal.clothDark, 1.f + en.hitFlash * 1.5f);
        }
        const float attack = std::min(1.f, en.attackAnim / 0.28f);
        std::string enemyModel = "enemy:grunt";
        if (boss) {
            enemyModel = bossModelForRegion(region_);
        } else {
            const auto& archRows = core::catalogueArray("enemyArchetypes");
            if (arch < (int)archRows.size()) {
                enemyModel = "enemy:" + archRows[(size_t)arch].value("id", std::string("grunt"));
            }
        }
        const std::string enemyHeld = (!boss && arch == 2) ? std::string("weapon:longbow") : std::string();
        bool openingPushed = false;
        if (en.openingMob && !en.modelId.empty()) {
            const int mobTorso = modelMeshId(models_.get(), en.modelId, "torso");
            const int mobHead = modelMeshId(models_.get(), en.modelId, "head");
            const int mobFL = modelMeshId(models_.get(), en.modelId, "leg_l");
            const int mobFR = modelMeshId(models_.get(), en.modelId, "leg_r");
            const int mobBL = modelMeshId(models_.get(), en.modelId, "leg_bl");
            const int mobBR = modelMeshId(models_.get(), en.modelId, "leg_br");
            const int mobMesh = modelMeshId(models_.get(), en.modelId, "main");
            // Opening mobs use their own creature models: hopping stride plus a
            // forward lunge when they bite. Rigged quadrupeds (the sculpted
            // boar) pose limbs, head and torso; single-mesh models still hop.
            math::Vec3 ld = en.e.targetDir; ld.y = 0.f;
            const float ll = ld.length();
            const float ux = ll > 1e-3f ? ld.x / ll : 0.f;
            const float uz = ll > 1e-3f ? ld.z / ll : 0.f;
            const float lunge = attack * 0.45f * scale;
            const float lx = ux * lunge, lz = uz * lunge;
            const float hop = std::fabs(std::sin(en.animPhase)) * 0.045f * scale + attack * 0.18f * scale;
            if (mobTorso >= 0 && mobHead >= 0 && mobFL >= 0 && mobFR >= 0 &&
                mobBL >= 0 && mobBR >= 0) {
                // Pivots match BOAR_RIG in tools/model_sculpt_boar.py.
                const float stride = std::sin(en.animPhase) * en.walkBlend;
                const float ex = en.e.position.x + lx, ez = en.e.position.z + lz;
                const float ey = baseY + hop;
                pushModelLocal(instOpaque_, mobTorso, ex, ey, ez, yaw,
                               0.f, 0.90f * scale, -0.10f * scale,
                               scale, scale, scale, 0.f, 0xFFFFFFFFu, en.animPhase);
                // Head nods with the stride and thrusts forward/down for the bite.
                const float headDy = -std::fabs(std::sin(en.animPhase)) * 0.020f * en.walkBlend
                                     - attack * 0.18f
                                     + std::sin(en.animPhase * 2.f) * 0.018f * en.walkBlend;
                const float headDz = attack * 0.24f + stride * 0.03f;
                pushModelLocal(instOpaque_, mobHead, ex, ey, ez, yaw,
                               0.f, 0.98f * scale + headDy * scale, 0.62f * scale + headDz * scale,
                               scale, scale, scale, 0.f, 0xFFFFFFFFu, en.animPhase);
                const int legMesh[4] = { mobFL, mobFR, mobBL, mobBR };
                const float legX[4] = { -0.265f, 0.265f, -0.275f, 0.275f };
                const float legZ[4] = { 0.30f, 0.30f, -0.56f, -0.56f };
                const float sign[4] = { 1.f, -1.f, -1.f, 1.f };
                for (int li = 0; li < 4; ++li) {
                    float off = stride * 0.16f * sign[li];
                    float lift = std::max(0.f, std::sin(en.animPhase + (sign[li] > 0.f ? 0.f : 3.14159f)))
                                 * 0.13f * en.walkBlend;
                    if (li < 2) { off += attack * 0.12f; lift += attack * 0.07f; }
                    else        { off -= attack * 0.08f; }
                    pushModelLocal(instOpaque_, legMesh[li], ex, ey, ez, yaw,
                                   legX[li] * scale, (0.80f + lift) * scale,
                                   (legZ[li] + off) * scale,
                                   scale, scale, scale, 0.f, 0xFFFFFFFFu, en.animPhase);
                }
                openingPushed = true;
            } else if (mobMesh >= 0) {
                pushModelMesh(instOpaque_, mobMesh,
                              en.e.position.x + lx, baseY + hop, en.e.position.z + lz,
                              yaw, scale, scale, scale, 0.f, 0xFFFFFFFFu, en.animPhase);
                openingPushed = true;
            }
        }
        if (!openingPushed) {
            pushFigure(instOpaque_, models_.get(), enemyModel, enemyHeld,
                       math::Vec3{ en.e.position.x, baseY, en.e.position.z },
                       yaw, pal, scale, en.animPhase, en.walkBlend, attack, 0.f, 0.f,
                       weaponKind, -1, rgb(200, 204, 214));
        }
        const float shadowW = scale * (pal.quadruped ? 1.30f : 0.90f);
        instTrans_.push_back(mkSoftShadow(en.e.position.x, baseY + 0.028f, en.e.position.z,
                                          shadowW, shadowW * 0.72f, boss ? 145 : 105));
        if (boss) {
            instAdd_.push_back(mkInst(en.e.position.x, 0.05f, en.e.position.z, 0.f,
                                      6.5f, 1.f, 6.5f, withAlpha(R.accent, 50), 0.35f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 2.f));
        }
        if (en.elite) {
            instAdd_.push_back(mkInst(en.e.position.x, 0.04f, en.e.position.z, 0.f,
                                      2.4f, 1.f, 2.4f,
                                      withAlpha(rgb(250, 200, 80), 65), 0.40f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 3.f));
        }
        // world-space health pips: thin 3D bars turned toward the camera
        const float frac = std::max(0.f, std::min(1.f, en.e.stats.hp / en.e.stats.maxHp));
        if (frac < 0.999f && !boss) {
            const float topY = baseY + (pal.quadruped ? 1.35f : 2.12f) * scale;
            pushPart(instTrans_, en.e.position.x, 0.f, en.e.position.z, barYaw,
                     0.f, topY, 0.f, 1.40f, 0.10f, 0.06f, rgb(16, 16, 20), 0.f, DI_MESH_BOX);
            pushPart(instTrans_, en.e.position.x, 0.f, en.e.position.z, barYaw,
                     -(1.f - frac) * 0.66f, topY + 0.012f, 0.035f,
                     1.34f * frac, 0.076f, 0.05f, rgb(226, 60, 60), 0.7f, DI_MESH_BOX);
        }
    }

    // ---- player -----------------------------------------------------------
    if (!dead_ && previewMode_ != 2) {
        const math::Vec3 pp = player_.position();
        math::Vec3 aim = player_.aimDir(); aim.y = 0;
        const float yaw = (aim.length() > 1e-3f) ? std::atan2(aim.x, aim.z) : 0.f;
        const uint32_t cls = classColorFor(classId_);

        // Stride phase advances with distance walked so steps match speed.
        float hmoved = 0.f;
        if (heroAnimInit_) {
            const float hdx = pp.x - heroAnimLast_.x;
            const float hdz = pp.z - heroAnimLast_.z;
            hmoved = std::sqrt(hdx * hdx + hdz * hdz);
        }
        heroAnimLast_ = pp;
        heroAnimInit_ = true;
        const float hwalking = hmoved > 0.0004f ? 1.f : 0.f;
        heroWalkBlend_ += (hwalking - heroWalkBlend_) * std::min(1.f, dtAnim * 14.f);
        heroWalkPhase_ = std::fmod(heroWalkPhase_ +
                                   (hwalking > 0.5f ? hmoved * 4.4f : dtAnim * 1.6f),
                                   628.31853f);

        instAdd_.push_back(mkInst(pp.x, pp.y + 0.04f, pp.z, time_ * 1.5f,
                                  2.6f, 1.f, 2.6f,
                                  withAlpha(cls, ultBuffTimer_ > 0.f ? 75 : 38), 0.36f,
                                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 2.f));
        instTrans_.push_back(mkSoftShadow(pp.x, pp.y + 0.03f, pp.z, 1.02f, 0.72f, 115));

        const float attack = std::min(1.f, attackAnim_ / 0.26f);
        const float cast = std::min(1.f, castAnim_ / 0.40f);
        // Gathering swing: one chop cycle per harvest, driven by progress.
        // Digging drives the same arm cycle plus the dedicated shovel model.
        const bool diggingNow = digging_ && digSite_ >= 0;
        const bool gatheringNow = gathering_.phase() == gathering::Phase::Gathering || diggingNow;
        const float swing = diggingNow
            ? 0.30f + 0.70f * std::fabs(std::sin(digTimer_ * 9.0f))
            : gatheringNow
                ? 0.30f + 0.70f * std::fabs(std::sin((float)gathering_.progress() * 9.42f))
                : 0.f;
        const auto* tool = gathering_.equippedDef();
        const int toolFamily = (gatheringNow && tool) ? (int)tool->family : -1;
        const int weaponKind = (int)weapon_.kind;
        const uint32_t weaponCol = parseHex(weapon_.projColor, rgb(255, 214, 130));
        FigurePalette pal;
        pal.skin = rgb(212, 172, 132);
        pal.cloth = cls;
        pal.clothDark = shade(cls, 0.56f);
        pal.trim = rgb(206, 172, 96);
        pal.metal = rgb(168, 172, 182);
        pal.glow = rgb(255, 226, 150);
        pal.cloak = (classId_ % 3 == 0);

        // The reference Crusader hero holds the sculpted Oathblade (blade,
        // curved guard, wrapped grip, gem pommel) in hand; its gameplay weapon
        // data is unchanged.  Digging / gathering tools still take priority.
        const bool crusaderHero = classDef_ && classDef_->codename == "crusader";
        const std::string heldByPlayer = diggingNow
            ? std::string("tool:shovel")
            : ((toolFamily >= 0 && tool)
                   ? ("tool:" + tool->id)
                   : (crusaderHero ? std::string("weapon:oathblade")
                                   : ("weapon:" + weapon_.id)));
        if (camera_.firstPerson()) {
            // First person: show the held weapon / tool in front of the eye.
            const std::string& held = heldByPlayer;
            const int heldMesh = modelMeshId(models_.get(), held, "main");
            if (heldMesh >= 0) {
                const math::Vec3 f = camera_.forwardHoriz();
                const float cy = camera_.yawDeg() * 0.01745329f;
                const float rx = std::cos(cy), rz = -std::sin(cy);
                const float kick = attack * 0.12f;
                const float hx = pp.x + f.x * (1.20f + kick) + rx * 0.44f;
                const float hz = pp.z + f.z * (1.20f + kick) + rz * 0.44f;
                const float hy = pp.y + 1.06f - attack * 0.04f;
                pushModelMesh(instOpaque_, heldMesh, hx, hy - 0.30f, hz, cy, 1.f, 1.f, 1.f, 0.f);
                const float gx = hx - f.x * 0.22f, gz = hz - f.z * 0.22f;
                pushPart(instOpaque_, gx, hy - 0.13f, gz, cy, 0.f, 0.f, 0.f,
                         0.12f, 0.12f, 0.12f, pal.skin, 0.05f, DI_MESH_SPHERE);
            } else {
            const math::Vec3 f = camera_.forwardHoriz();
            const float cy = camera_.yawDeg() * 0.01745329f;
            const float rx = std::cos(cy), rz = -std::sin(cy);
            const float kick = attack * 0.12f;
            const float hx = pp.x + f.x * (1.20f + kick) + rx * 0.44f;
            const float hz = pp.z + f.z * (1.20f + kick) + rz * 0.44f;
            const float hy = pp.y + 1.06f - attack * 0.04f;
            const float gx = hx - f.x * 0.22f, gz = hz - f.z * 0.22f;
            if (toolFamily >= 0) {
                pushPart(instOpaque_, hx, hy, hz, cy, 0.f, 0.f, 0.f,
                         0.05f, 0.50f, 0.05f, rgb(122, 88, 54), 0.f, DI_MESH_CYLINDER);
                pushPart(instOpaque_, hx, hy + 0.46f, hz, cy, 0.f, 0.f, 0.f,
                         0.22f, 0.13f, 0.08f, pal.metal, 0.15f, DI_MESH_BOX);
                pushPart(instOpaque_, gx, hy - 0.03f, gz, cy, 0.f, 0.f, 0.f,
                         0.10f, 0.10f, 0.10f, pal.metal, 0.05f, DI_MESH_SPHERE);
            } else if (weaponKind == 5 || weaponKind == 6) {
                pushPart(instOpaque_, hx, hy - 0.06f, hz, cy, 0.f, 0.f, 0.f,
                         0.045f, 0.62f, 0.045f, rgb(96, 66, 42), 0.f, DI_MESH_CYLINDER);
                pushPart(instOpaque_, hx, hy + 0.52f, hz, cy, 0.f, 0.f, 0.f,
                         0.10f, 0.10f, 0.10f, weaponCol, 0.85f, DI_MESH_SPHERE, DI_FLAG_UNLIT);
                pushPart(instOpaque_, gx, hy - 0.03f, gz, cy, 0.f, 0.f, 0.f,
                         0.10f, 0.10f, 0.10f, pal.metal, 0.05f, DI_MESH_SPHERE);
            } else if (weaponKind == 4 || weaponKind == 9) {
                pushPart(instOpaque_, hx, hy - 0.03f, hz, cy, 0.f, 0.f, 0.f,
                         0.20f, 0.42f, 0.20f, pal.metal, 0.15f, DI_MESH_CYLINDER);
                pushPart(instOpaque_, gx, hy - 0.03f, gz, cy, 0.f, 0.f, 0.f,
                         0.10f, 0.10f, 0.10f, pal.metal, 0.05f, DI_MESH_SPHERE);
            } else {
                pushPart(instOpaque_, hx, hy, hz, cy, 0.f, 0.f, 0.f,
                         0.055f, 0.07f, 0.46f, pal.metal, 0.12f, DI_MESH_BOX);
                pushPart(instOpaque_, gx, hy - 0.04f, gz, cy, 0.f, 0.f, 0.f,
                         0.09f, 0.14f, 0.16f, rgb(86, 58, 38), 0.f, DI_MESH_BOX);
                pushPart(instOpaque_, gx, hy - 0.06f, gz, cy, 0.f, 0.f, 0.f,
                         0.09f, 0.09f, 0.09f, pal.metal, 0.05f, DI_MESH_SPHERE);
            }
            }
        } else {
            const std::string& heldId = heldByPlayer;
            const std::string playerModel = classDef_ ? ("class:" + classDef_->codename) : std::string("player");
            pushFigure(instOpaque_, models_.get(), playerModel, heldId, pp, yaw, pal, 1.05f,
                       heroWalkPhase_, heroWalkBlend_, attack, cast, swing, weaponKind, toolFamily, weaponCol);
        }
        if (ultBuffTimer_ > 0.f) {
            instAdd_.push_back(mkInst(pp.x, pp.y, pp.z, 0.f,
                                      1.6f, 3.0f, 1.6f, withAlpha(rgb(255, 214, 120), 60), 0.50f,
                                      DI_MESH_CYLINDER, DI_FLAG_UNLIT, time_ * 4.f));
        }
    }

    // ---- remote players (player hubs / presence) -------------------------
    for (const auto& r : remotes_) {
        const uint32_t cls = classColorFor(r.classId);
        const float baseY = std::max(0.f, r.renderPos.y);
        instAdd_.push_back(mkInst(r.renderPos.x, baseY + 0.04f, r.renderPos.z, time_,
                                  2.2f, 1.f, 2.2f, withAlpha(cls, 32), 0.28f,
                                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 2.f));
        instTrans_.push_back(mkSoftShadow(r.renderPos.x, baseY + 0.03f, r.renderPos.z,
                                          1.02f, 0.72f, 105));
        FigurePalette rpal;
        rpal.skin = rgb(206, 168, 128);
        rpal.cloth = shade(cls, 0.92f);
        rpal.clothDark = shade(cls, 0.52f);
        rpal.trim = rgb(188, 158, 92);
        rpal.metal = rgb(150, 154, 164);
        rpal.glow = rgb(240, 224, 170);
        rpal.cloak = (r.classId % 3 == 0);
        std::string remoteModel = "player";
        if (const auto* cdef = progression::ClassRegistry::instance().find((progression::ClassId)r.classId)) {
            remoteModel = "class:" + cdef->codename;
        }
        pushFigure(instOpaque_, models_.get(), remoteModel, std::string(),
                   math::Vec3{ r.renderPos.x, baseY, r.renderPos.z },
                   r.yaw, rpal, 1.05f, time_ * 5.f, 0.55f, 0.f, 0.f, 0.f, 11, -1,
                   rgb(200, 204, 214));
    }

    // ---- pickups ----------------------------------------------------------
    for (const auto& pk : pickups_) {
        if (!pk.alive) continue;
        if (pk.kind == 0) {
            const float bob = std::sin(time_ * 4.f + pk.age) * 0.07f;
            const float baseY = std::max(0.f, pk.pos.y);
            const float spin = time_ * 5.5f + pk.age * 2.f;
            instAdd_.push_back(mkInst(pk.pos.x, baseY + 0.03f, pk.pos.z, 0.f,
                                      1.15f, 1.f, 1.15f,
                                      withAlpha(rgb(255, 206, 84), 65), 0.30f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC,
                                      time_ * 3.f));
            // Spinning 3D coin: model asset when present, primitive disc fallback.
            const int coinMesh = modelMeshId(models_.get(), "prop:gold_coin", "main");
            const float cy = baseY + 0.46f + bob;
            if (coinMesh >= 0) {
                pushModelMesh(instOpaque_, coinMesh, pk.pos.x, cy, pk.pos.z, spin,
                              1.f, 1.f, 1.f, 0.35f);
            } else {
            pushPart(instOpaque_, pk.pos.x, 0.f, pk.pos.z, spin, 0.f, cy, 0.f,
                     0.54f, 0.54f, 0.10f, rgb(255, 202, 74), 0.55f, DI_MESH_SPHERE);
            pushPart(instOpaque_, pk.pos.x, 0.f, pk.pos.z, spin, 0.f, cy, 0.f,
                     0.24f, 0.24f, 0.15f, rgb(206, 148, 36), 0.35f, DI_MESH_BOX);
            }
        } else {
            const int r = std::max(0, std::min(5, (int)pk.item.rarity));
            const uint32_t c = rarityColorFor(r);
            instAdd_.push_back(mkInst(pk.pos.x, 0.02f, pk.pos.z, 0.f,
                                      2.2f, 1.f, 2.2f, withAlpha(c, 80), 0.32f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 2.f));
            instAdd_.push_back(mkInst(pk.pos.x, 0.45f, pk.pos.z, 0.f,
                                      0.42f, 3.4f, 0.42f, withAlpha(c, 60), 0.50f,
                                      DI_MESH_CYLINDER, DI_FLAG_UNLIT, time_ * 2.f));
            const int bundleMesh = modelMeshId(models_.get(), "prop:loot_bundle", "main");
            if (bundleMesh >= 0) {
                pushModelMesh(instOpaque_, bundleMesh, pk.pos.x,
                              0.16f + std::sin(time_ * 3.f + pk.age) * 0.05f, pk.pos.z,
                              time_ * 1.6f, 0.9f, 0.9f, 0.9f, 0.25f,
                              withAlpha(shade(c, 1.12f), 255));
            } else {
            pushPart(instOpaque_, pk.pos.x, 0.f, pk.pos.z, time_ * 1.6f, 0.f, 0.42f, 0.f,
                     0.52f, 0.32f, 0.82f, shade(c, 1.1f), 0.6f, DI_MESH_BOX);
            pushPart(instOpaque_, pk.pos.x, 0.f, pk.pos.z, time_ * 1.6f, 0.f, 0.74f, 0.f,
                     0.20f, 0.24f, 0.20f, rgb(214, 180, 96), 0.4f, DI_MESH_SPHERE);
            }
        }
    }

    // ---- chests -----------------------------------------------------------
    for (const auto& c : chestProps_) {
        if (!c.alive) continue;
        const bool mimic = c.chest.isMimic();
        const uint32_t tint = mimic ? rgb(255, 186, 186)
                            : (c.chest.opened ? rgb(168, 168, 168) : 0xFFFFFFFFu);
        pushChest3D(instOpaque_, models_.get(), c.pos.x, 0.f, c.pos.z, tint, c.chest.opened, time_ * 2.f);
        instTrans_.push_back(mkSoftShadow(c.pos.x, 0.026f, c.pos.z, 1.15f, 0.78f, 100));
        if (!c.chest.opened) {
            instAdd_.push_back(mkInst(c.pos.x, 0.05f, c.pos.z, time_,
                                      2.4f, 1.f, 2.4f,
                                      withAlpha(mimic ? rgb(226, 60, 60) : rgb(250, 200, 90), 65),
                                      0.30f, DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 2.f));
        }
    }

    // ---- opening slice: camp, path, Oakhaven town, townsfolk and soil ------
    if (openWorldMode_ && openingActive_) {
        const math::Vec3 ppNow = player_.position();
        // Path markers: passed markers dim, the next one glows and pulses.
        const bool pathStep = !openingComplete_ && tutorialStep_ < (int)openingSteps_.size() &&
                              openingSteps_[(size_t)tutorialStep_].id == "path";
        for (size_t i = 0; i < openingMarkers_.size(); ++i) {
            const math::Vec3& m = openingMarkers_[(size_t)i].pos;
            const int mid = modelMeshId(models_.get(), "prop:path_marker", "main");
            const bool passed = pathStep ? (i < (size_t)tutorialMarkers_) : openingComplete_;
            const uint32_t tint = passed ? rgb(150, 160, 150) : 0xFFFFFFFFu;
            const bool next = pathStep && i == (size_t)tutorialMarkers_;
            const float em = passed ? 0.05f : (next ? 0.9f : 0.35f);
            if (mid >= 0)
                pushModelMesh(instOpaque_, mid, m.x, m.y, m.z, 0.f, 1.f, 1.f, 1.f, em, tint, openingMarkerPhase_);
            instTrans_.push_back(mkSoftShadow(m.x, m.y + 0.03f, m.z, 0.55f, 0.55f, 80));
            if (!passed) {
                const uint32_t ring = next ? rgb(255, 222, 130) : rgb(120, 220, 190);
                instAdd_.push_back(mkInst(m.x, m.y + 0.04f, m.z, 0.f, 2.2f, 1.f, 2.2f,
                                          withAlpha(ring, next ? 95 : 45), 0.35f,
                                          DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, openingMarkerPhase_));
            }
        }
        // Town buildings: one bespoke model each, placed on the terrain.
        for (const auto& b : openingBuildings_) {
            const int mid = modelMeshId(models_.get(), "building:" + b.id, "main");
            if (mid < 0) continue;
            pushModelMesh(instOpaque_, mid, b.pos.x, b.pos.y - 0.06f * b.scale, b.pos.z, b.rotY + openingYaw_,
                          b.scale, b.scale, b.scale, 0.f);
            instTrans_.push_back(mkSoftShadow(b.pos.x, b.pos.y + 0.035f, b.pos.z,
                                              5.2f * b.scale, 3.6f * b.scale, 95));
        }
        // Camp set, gate, well and lanterns.
        for (const auto& p : openingProps_) {
            const int mid = modelMeshId(models_.get(), "prop:" + p.model, "main");
            if (mid < 0) continue;
            // Sink each prop a little by kind so trunks, posts and plinths never
            // hover above sloped terrain.
            float sink = 0.03f;
            if (p.model == "pine" || p.model == "tree_oak" || p.model == "tree_birch") sink = 0.20f;
            else if (p.model == "boulder" || p.model == "rock_small" || p.model == "ruin_wall" ||
                     p.model == "pillar" || p.model == "obelisk" || p.model == "fence") sink = 0.09f;
            else if (p.model == "town_gate" || p.model == "camp_tent" || p.model == "town_lantern" ||
                     p.model == "lantern_post" || p.model == "signpost" || p.model == "training_dummy") sink = 0.06f;
            const float baseY = p.pos.y - sink * p.scale;
            uint32_t tint = 0xFFFFFFFFu;
            float em = 0.f;
            if (p.chest || p.stash) {
                tint = p.opened ? shade(0xFFFFFFFFu, 0.52f)
                     : (p.stash ? rgb(255, 238, 196) : 0xFFFFFFFFu);
                em = p.opened ? 0.f : 0.18f;
            }
            pushModelMesh(instOpaque_, mid, p.pos.x, baseY, p.pos.z, p.rotY + openingYaw_,
                          p.scale, p.scale, p.scale, em, tint);
            const float sw = (p.model == "town_gate" ? 2.6f : 0.75f) * p.scale;
            instTrans_.push_back(mkSoftShadow(p.pos.x, p.pos.y + 0.03f, p.pos.z, sw, sw * 0.7f, 85));
            if (p.model == "town_lantern" || p.model == "lantern_post") {
                const float glowY = baseY + 2.08f * p.scale;
                instAdd_.push_back(mkInst(p.pos.x, glowY, p.pos.z, 0.f,
                                          1.35f, 1.35f, 1.35f, withAlpha(rgb(255, 206, 122), 58), 0.5f,
                                          DI_MESH_SPHERE, DI_FLAG_UNLIT, time_ * 2.f + p.lx));
            }
            if ((p.chest && !p.opened) || p.stash) {
                const uint32_t ringCol = p.stash ? rgb(255, 222, 150) : rgb(255, 200, 96);
                instAdd_.push_back(mkInst(p.pos.x, p.pos.y + 0.04f, p.pos.z, 0.f,
                                          1.9f, 1.f, 1.9f, withAlpha(ringCol, 52), 0.30f,
                                          DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 1.6f));
            }
        }
        // Soil dig sites: mound becomes an open hole once dug, with flying
        // soil clods and a widening progress ring while the shovel works.
        for (size_t i = 0; i < openingDigSites_.size(); ++i) {
            const OpeningDigSite& d = openingDigSites_[(size_t)i];
            const int mid = modelMeshId(models_.get(), d.dug ? "prop:dig_hole" : "prop:dig_mound", "main");
            if (mid >= 0)
                pushModelMesh(instOpaque_, mid, d.pos.x, d.pos.y, d.pos.z, 0.3f + 0.7f * (float)i,
                              1.f, 1.f, 1.f, 0.f);
            instTrans_.push_back(mkSoftShadow(d.pos.x, d.pos.y + 0.03f, d.pos.z, 0.95f, 0.85f, 80));
            const bool diggingHere = digging_ && digSite_ == (int)i;
            if (!d.dug || diggingHere) {
                instAdd_.push_back(mkInst(d.pos.x, d.pos.y + 0.04f, d.pos.z, 0.f, 1.9f, 1.f, 1.9f,
                                          withAlpha(rgb(255, 196, 110), diggingHere ? 120 : 55), 0.4f,
                                          DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 1.4f));
                if (diggingHere) {
                    for (int k = 0; k < 4; ++k) {
                        const float t = std::fmod(digTimer_ * 2.4f + (float)k * 0.25f, 1.f);
                        const float a = (float)k * 1.57f + digTimer_ * 2.f;
                        instTrans_.push_back(mkInst(d.pos.x + std::cos(a) * 0.35f * t,
                                                    d.pos.y + 0.75f * t - 0.35f * t * t,
                                                    d.pos.z + std::sin(a) * 0.35f * t, 0.f,
                                                    0.14f, 0.14f, 0.14f, rgb(122, 94, 64), 0.f,
                                                    DI_MESH_BOX, 0u, 0.f));
                    }
                    const float pr = 0.6f + 1.0f * digProgress();
                    instAdd_.push_back(mkInst(d.pos.x, d.pos.y + 0.05f, d.pos.z, 0.f, pr, 1.f, pr,
                                              withAlpha(rgb(255, 224, 150), 110), 0.5f,
                                              DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 3.f));
                }
            }
        }
        // Townsfolk: uniquely modelled figures that turn to the player when
        // close and visibly react (hop, arm wave, ring, spark) to any talk or
        // service interaction.
        for (size_t i = 0; i < openingNpcs_.size(); ++i) {
            const OpeningNpc& npc = openingNpcs_[(size_t)i];
            const float react = std::max(0.f, std::min(1.f, npc.react));
            const float hop = std::fabs(std::sin(react * 3.14159f * 2.f)) * 0.28f * react;
            const float dx = ppNow.x - npc.pos.x, dz = ppNow.z - npc.pos.z;
            float yaw = npc.rotY + openingYaw_;
            if (dx * dx + dz * dz < 36.f) yaw = std::atan2(dx, dz);
            const float idlePhase = time_ * 1.3f + (float)i * 1.7f;
            const float wave = react * 1.2f + 0.12f * std::sin(idlePhase);
            FigurePalette pal;
            pal.skin = rgb(206, 166, 126);
            pal.cloth = rgb(96, 132, 104);
            pal.clothDark = rgb(52, 74, 60);
            pal.trim = rgb(206, 172, 96);
            pal.metal = rgb(160, 164, 174);
            pal.glow = rgb(255, 226, 150);
            const std::string modelId = "townnpc:" + npc.id;
            pushFigure(instOpaque_, models_.get(), modelId, std::string(),
                       math::Vec3(npc.pos.x, npc.pos.y + hop, npc.pos.z), yaw, pal, 1.08f,
                       idlePhase, 0.0f, 0.f, 0.f, wave, -1, -1, rgb(255, 220, 140));
            instTrans_.push_back(mkSoftShadow(npc.pos.x, npc.pos.y + 0.03f, npc.pos.z, 0.72f, 0.52f, 95));
            const bool nearNpc = (dx * dx + dz * dz) < 3.4f * 3.4f;
            if (nearNpc || react > 0.02f) {
                const uint32_t col = react > 0.02f ? rgb(255, 224, 140) : rgb(150, 230, 190);
                const float rr = react > 0.02f ? 2.1f + react * 0.9f : 1.9f;
                instAdd_.push_back(mkInst(npc.pos.x, npc.pos.y + 0.04f, npc.pos.z, 0.f, rr, 1.f, rr,
                                          withAlpha(col, react > 0.02f ? 95 : 40), 0.35f,
                                          DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 1.6f));
            }
            if (react > 0.02f) {
                instAdd_.push_back(mkInst(npc.pos.x, npc.pos.y + 2.35f + react * 0.35f, npc.pos.z, 0.f,
                                          0.30f, 0.44f, 0.30f, withAlpha(rgb(255, 232, 150), 230), 0.9f,
                                          DI_MESH_BOX, DI_FLAG_UNLIT, time_ * 6.f));
            }
        }
        // Town square ring while the player still has to meet the townsfolk.
        if (!openingComplete_ && tutorialStep_ < (int)openingSteps_.size() &&
            openingSteps_[(size_t)tutorialStep_].id == "town") {
            instAdd_.push_back(mkInst(openingTown_.x, openingTown_.y + 0.035f, openingTown_.z, 0.f,
                                      6.0f, 1.f, 6.0f, withAlpha(rgb(120, 220, 170), 34), 0.30f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.7f));
        }
        // Green harvest rings mark the opening's tree and rock nodes.
        for (size_t i = 0; i < gatherSpots_.size(); ++i) {
            const math::Vec3& g = gatherSpots_[i];
            instAdd_.push_back(mkInst(g.x, g.y + 0.04f, g.z, 0.f, 3.0f, 1.f, 3.0f,
                                      withAlpha(rgb(130, 210, 130), 38), 0.30f,
                                      DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 0.8f + (float)i));
        }
    }

    // ---- open-world points of interest (3D shrine + banner) --------------
    for (const auto& poi : worldPois_) {
        const float baseY = std::max(0.f, poi.pos.y);
        const uint32_t tint = poi.claimed ? shade(0xFFFFFFFFu, 0.62f) : 0xFFFFFFFFu;
        pushShrine3D(instOpaque_, instAdd_, models_.get(), poi.pos.x, baseY, poi.pos.z,
                     tint, rgb(255, 214, 130), time_ * 1.2f);
        pushBanner3D(instOpaque_, models_.get(), poi.pos.x + 1.35f, baseY, poi.pos.z + 0.25f,
                     tint, rgb(255, 214, 130), time_);
        instTrans_.push_back(mkSoftShadow(poi.pos.x, baseY + 0.028f, poi.pos.z,
                                          2.1f, 1.5f, 100));
        instTrans_.push_back(mkSoftShadow(poi.pos.x + 1.35f, baseY + 0.028f,
                                          poi.pos.z + 0.25f, 0.85f, 0.6f, 85));
        if (!poi.claimed) {
            instAdd_.push_back(mkInst(poi.pos.x, baseY + 0.035f, poi.pos.z, 0.f,
                                      3.4f, 1.f, 3.4f,
                                      withAlpha(rgb(255, 214, 130), 48), 0.30f,
                                      DI_MESH_QUAD,
                                      DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC,
                                      time_ * 0.6f));
        }
    }

    // ---- portals (3D arch + swirling core) --------------------------------
    auto pushPortal = [&](const Portal& pt) {
        if (!pt.alive) return;
        const uint32_t c = (pt.kind == 1) ? rgb(147, 51, 234) : R.accent;
        const float baseY = std::max(0.f, pt.pos.y);
        pushPortal3D(instOpaque_, instAdd_, models_.get(), pt.pos.x, pt.pos.y, pt.pos.z, baseY,
                     R.trim, c, time_);
        pushBanner3D(instOpaque_, models_.get(), pt.pos.x + 1.75f, baseY, pt.pos.z + 0.35f,
                     R.trim, c, time_ * 1.3f);
        instTrans_.push_back(mkSoftShadow(pt.pos.x, baseY + 0.028f, pt.pos.z,
                                          2.6f, 1.7f, 120));
        instTrans_.push_back(mkSoftShadow(pt.pos.x + 1.75f, baseY + 0.028f,
                                          pt.pos.z + 0.35f, 0.95f, 0.65f, 85));
        instAdd_.push_back(mkInst(pt.pos.x, baseY + 0.03f, pt.pos.z, time_ * 1.2f,
                                  5.0f, 1.f, 5.0f, withAlpha(c, 75), 0.32f,
                                  DI_MESH_QUAD, DI_FLAG_UNLIT | DI_FLAG_SOFT_DISC, time_ * 2.f));
    };
    pushPortal(portal_);
    pushPortal(spireExit_);

    // ---- open-world scenery: 3D trees, boulders, crystals and glowcaps ----
    if (openWorldMode_ && !world_.biomes().empty()) {
        const math::Vec3 ppNow = player_.position();
        for (const auto& entry : world_.loadedChunks()) {
            const world::WorldChunk& ch = entry.second;
            if (ch.hasWater) continue;
            const uint64_t h = weatherMix(campaignSeed_ ^
                ((uint64_t)(uint32_t)ch.cx * 0x9E3779B97F4A7C15ULL) ^
                ((uint64_t)(uint32_t)ch.cy * 0xC2B2AE3D27D4EB4FULL) ^ 0x7A11BEEFULL);
            const int count = 2 + (int)(h % 3u);
            for (int i = 0; i < count; ++i) {
                const uint64_t ph = weatherMix(h + (uint64_t)i * 0x9E3779B1u);
                const float fx = (float)(ph & 0xFFFFu) / 65535.f;
                const float fz = (float)((ph >> 16) & 0xFFFFu) / 65535.f;
                const float wx = ((float)ch.cx + 0.06f + 0.88f * fx) * world::OpenWorld::kChunkSize;
                const float wz = ((float)ch.cy + 0.06f + 0.88f * fz) * world::OpenWorld::kChunkSize;
                if (!world_.standableAt(wx, wz)) continue;
                const float pd = (wx - ppNow.x) * (wx - ppNow.x) + (wz - ppNow.z) * (wz - ppNow.z);
                if (pd < 12.f) continue;
                const float wy = world_.heightAt(wx, wz);
                const float sc = 0.85f + 0.55f * (float)((ph >> 40) & 15u) / 15.f;
                const int roll = (int)((ph >> 33) % 100u);
                const float phase = (float)((ph >> 20) & 1023u) * 0.01f;
                const uint32_t trunk = rgb(104, 76, 50);
                const uint32_t leafA = region_ == 1 ? rgb(120, 96, 58)
                                      : region_ == 3 ? rgb(150, 178, 178)
                                      : region_ == 2 ? rgb(52, 104, 88)
                                      : rgb(46, 104, 58);
                const uint32_t leafB = shade(leafA, 0.78f);
                const uint32_t rock = region_ == 3 ? rgb(150, 160, 172)
                                    : region_ == 1 ? rgb(92, 78, 72)
                                    : rgb(112, 110, 104);
                if (roll < 42) {
                    pushTree3D(instOpaque_, models_.get(), wx, wy - 0.18f * sc, wz, sc,
                               trunk, leafA, leafB, phase);
                    instTrans_.push_back(mkSoftShadow(wx, wy + 0.03f, wz,
                                                      1.1f * sc, 0.85f * sc, 80));
                } else if (roll < 76) {
                    pushBoulder3D(instOpaque_, models_.get(), wx, wy - 0.12f * sc, wz,
                                  sc * 1.15f, rock, phase);
                    instTrans_.push_back(mkSoftShadow(wx, wy + 0.03f, wz,
                                                      1.0f * sc, 0.8f * sc, 85));
                } else if (roll < 90) {
                    const uint32_t cc = region_ == 1 ? rgb(255, 150, 90) : rgb(120, 208, 255);
                    pushCrystal3D(instOpaque_, models_.get(), wx, wy - 0.10f * sc, wz,
                                  sc * 0.95f, cc, 0.75f, phase);
                    instAdd_.push_back(mkInst(wx, wy + 0.55f * sc, wz, 0.f,
                                              0.9f, 0.9f, 0.9f, withAlpha(cc, 70), 0.5f,
                                              DI_MESH_SPHERE, DI_FLAG_UNLIT, phase));
                } else {
                    pushGlowcap3D(instOpaque_, models_.get(), wx, wy - 0.04f * sc, wz, sc * 1.2f,
                                  region_ == 2 ? rgb(120, 255, 220) : rgb(130, 220, 200),
                                  0.8f, phase);
                }
            }
        }
    }

    // ---- projectiles ------------------------------------------------------
    auto pushProj = [this](combat::ProjectilePool& pool, uint32_t fallback) {
        pool.forEachAlive([&](combat::Projectile& p) {
            uint32_t c = parseHex(p.color, fallback);
            // Weapon data defaults projColor to white; keep tracers coloured
            // so they do not clip into white blobs in daylight.
            if ((c & 0x00FFFFFFu) == 0x00FFFFFFu) c = fallback;
            const float speed = p.velocity.length();
            const math::Vec3 dir = speed > 0.01f ? p.velocity * (1.f / speed)
                                                 : math::Vec3{ 0.f, 0.f, 1.f };
            const float yawP = std::atan2(dir.x, dir.z);
            const float len = std::max(0.7f, std::min(2.6f, speed * 0.060f));
            // Elongated tracer aligned with travel plus a small, softly
            // coloured head and trailing ember.
            instAdd_.push_back(mkInst(p.position.x - dir.x * len * 0.25f,
                                      p.position.y - 0.06f,
                                      p.position.z - dir.z * len * 0.25f, yawP,
                                      0.09f, 0.09f, len * 1.25f,
                                      withAlpha(c, 220), 0.25f,
                                      DI_MESH_BOX, DI_FLAG_UNLIT, time_ * 8.f));
            instAdd_.push_back(mkInst(p.position.x, p.position.y, p.position.z, 0.f,
                                      0.20f, 0.20f, 0.20f, withAlpha(c, 200), 0.28f,
                                      DI_MESH_SPHERE, DI_FLAG_UNLIT, time_ * 8.f));
            const math::Vec3 tail = p.position - dir * (len * 0.85f);
            instAdd_.push_back(mkInst(tail.x, tail.y, tail.z, 0.f,
                                      0.12f, 0.12f, 0.12f, withAlpha(c, 110), 0.18f,
                                      DI_MESH_SPHERE, DI_FLAG_UNLIT, time_ * 8.f));
        });
    };
    pushProj(playerProj_, rgb(255, 214, 100));
    pushProj(enemyProj_, rgb(255, 120, 96));

    // ---- weather ----------------------------------------------------------
    // Weather is selected deterministically from the JSON pack. Particles are
    // presentation only and derive from campaign seed + fixed-step time, never
    // from the gameplay RNG.
    if (!world_.weatherTypes().empty()) {
        const int wi = std::max(0, std::min((int)world_.weatherTypes().size() - 1,
                                           currentWeather_));
        const auto& weather = world_.weatherTypes()[(size_t)wi];
        if (weather.density > 0.f) {
            const uint32_t col = shade(parseHex(weather.particleColorHex,
                                                rgb(200, 220, 235)), 0.72f);
            // Sparse, fine streaks. Big pale boxes read as floating sky tiles
            // and fill the screen when they pass close to the camera.
            const int count = std::max(0, std::min(40, (int)(weather.density * 40.f)));
            const math::Vec3 pp = player_.position();
            const math::Vec3 eye = camera_.position();
            const float ground = openWorldMode_ ? world_.heightAt(pp.x, pp.z) : 0.f;
            for (int i = 0; i < count; ++i) {
                const float ux = weather01(campaignSeed_ ^ ((uint64_t)i * 0x9E3779B97F4A7C15ULL));
                const float uz = weather01(campaignSeed_ ^ ((uint64_t)i * 0xC2B2AE3D27D4EB4FULL));
                const float uy = weather01(campaignSeed_ ^ ((uint64_t)i * 0x165667B19E3779F9ULL));
                const float fall = std::fmod((float)time_ * weather.speed + uy * 10.f, 10.f);
                const float drift = std::fmod((float)time_ * weather.wind + ux * 12.f, 12.f);
                const float x = pp.x + (ux - 0.5f) * 34.f + drift - 6.f;
                const float z = pp.z + (uz - 0.5f) * 34.f;
                const float y = ground + 1.0f + (10.f - fall);
                if (std::fabs(x - eye.x) < 2.4f && std::fabs(z - eye.z) < 2.4f &&
                    std::fabs(y - eye.y) < 2.2f) continue;
                instTrans_.push_back(mkInst(x, y, z, 0.f,
                                            0.018f, 0.24f, 0.018f,
                                            withAlpha(col, 110), 0.04f,
                                            DI_MESH_BOX, DI_FLAG_UNLIT,
                                            (float)i * 0.37f));
            }
        }
    }

    // ---- effects ----------------------------------------------------------
    for (const auto& fx : effects_) {
        const float t = std::max(0.f, std::min(1.f, fx.age / std::max(0.01f, fx.dur)));
        const float s = fx.size0 + (fx.size1 - fx.size0) * t;
        uint32_t col;
        if (fx.triggerAt > 0.f && !fx.fired) {
            // telegraph: pulsing ground warning until it detonates
            const float pulse = 0.55f + 0.45f * std::sin(fx.age * 22.f);
            col = withAlpha(fx.rgba, (uint8_t)(110.f + 130.f * pulse));
        } else {
            col = withAlpha(fx.rgba, (uint8_t)(255.f * (1.f - t)));
        }
        // Effects are real 3D volumes. Ground effects draw a faint soft glow
        // disc plus a ring of short segments (an outlined shockwave instead of
        // a giant filled white circle); boxes are sparks and spheres embers.
        // Alpha-blended non-additive effects stay coloured in daylight.
        auto& dst = fx.additive ? instAdd_ : instTrans_;
        uint32_t mesh = fx.mesh;
        uint32_t flags = fx.flags & ~(DI_FLAG_BILLBOARD | DI_FLAG_SPRITE);
        const bool telegraph = fx.triggerAt > 0.f && !fx.fired;
        if ((mesh == DI_MESH_QUAD || mesh == DI_MESH_CYLINDER) && mesh != DI_MESH_BOX) {
            const float gy = telegraph ? 0.06f : std::max(0.f, fx.pos.y) + 0.06f;
            const float radius = s * 0.95f;
            const int segs = radius > 1.4f ? 18 : 12;
            const float segLen = std::max(0.16f, 6.28318f * radius / (float)segs * 1.05f);
            for (int k = 0; k < segs; ++k) {
                const float th = 6.28318f * (float)k / (float)segs + fx.age * 0.6f;
                dst.push_back(mkInst(fx.pos.x + std::cos(th) * radius,
                                     gy + 0.035f,
                                     fx.pos.z + std::sin(th) * radius,
                                     -th - 1.5708f, segLen, 0.10f, 0.09f,
                                     col, 0.16f, DI_MESH_BOX, DI_FLAG_UNLIT, fx.age));
            }
            continue;
        }
        dst.push_back(mkInst(fx.pos.x, telegraph ? 0.06f : fx.pos.y,
                             fx.pos.z, fx.age * 2.f, s, s, s, col,
                             fx.additive ? 0.25f : 0.16f, mesh, flags, fx.age));
    }
}

const DIInstance* GameRuntime::instanceData(int32_t& opaque, int32_t& translucent,
                                             int32_t& additive) {
    rebuildInstances();
    instAll_.clear();
    instAll_.reserve(levelGeom_.size() + worldGeom_.size() + worldSoil_.size() +
                     worldDressing_.size() + instOpaque_.size() + levelGeomTrans_.size() +
                     worldWater_.size() +
                     instTrans_.size() + levelGeomAdd_.size() + instAdd_.size());

    if (!openWorldMode_) {
        instAll_.insert(instAll_.end(), levelGeom_.begin(), levelGeom_.end());
    } else {
        // Outdoor streamed terrain replaces the campaign dungeon shell; the
        // two must never render over each other.
        instAll_.insert(instAll_.end(), worldGeom_.begin(), worldGeom_.end());
        instAll_.insert(instAll_.end(), worldSoil_.begin(), worldSoil_.end());
        instAll_.insert(instAll_.end(), worldDressing_.begin(), worldDressing_.end());
    }
    instAll_.insert(instAll_.end(), instOpaque_.begin(), instOpaque_.end());
    opaque = (int32_t)instAll_.size();

    if (!openWorldMode_) {
        instAll_.insert(instAll_.end(), levelGeomTrans_.begin(), levelGeomTrans_.end());
    } else {
        instAll_.insert(instAll_.end(), worldWater_.begin(), worldWater_.end());
    }
    instAll_.insert(instAll_.end(), instTrans_.begin(), instTrans_.end());
    translucent = (int32_t)instAll_.size() - opaque;

    if (!openWorldMode_) {
        instAll_.insert(instAll_.end(), levelGeomAdd_.begin(), levelGeomAdd_.end());
    }
    instAll_.insert(instAll_.end(), instAdd_.begin(), instAdd_.end());
    additive = (int32_t)instAll_.size() - opaque - translucent;

    return instAll_.empty() ? nullptr : instAll_.data();
}

bool GameRuntime::fillCamera(DICamera& out) const {
    std::memset(&out, 0, sizeof(out));
    const math::Mat4 v = camera_.viewMatrix();
    const math::Mat4 p = camera_.projMatrix(levelAspect_);
    std::memcpy(out.view, v.m, sizeof(out.view));
    std::memcpy(out.proj, p.m, sizeof(out.proj));

    const math::Vec3 cp = camera_.position();
    out.pos[0] = cp.x; out.pos[1] = cp.y; out.pos[2] = cp.z;
    out.time = time_;

    const RegionArt& R = artFor(region_);
    math::Vec3 sun{ 0.42f, 0.82f, 0.38f };
    sun = sun.normalized();
    out.sunDir[0] = sun.x; out.sunDir[1] = sun.y; out.sunDir[2] = sun.z;
    out.sunIntensity = R.sunIntensity * (spireMode_ ? 0.9f : 1.f);
    unpackRgb(R.sunColor, out.sunColor);
    out.ambient = R.ambient;
    unpackRgb(R.fog, out.fogColor);
    out.fogDensity = R.fogDensity;
    if (openWorldMode_) {
        // Outdoor tuning: warmer, stronger sun and thinner fog so the strand
        // reads as a sunlit landscape instead of a pale washed-out haze.
        out.sunColor[0] = std::min(1.f, out.sunColor[0] * 1.05f);
        out.sunColor[1] = std::min(1.f, out.sunColor[1] * 0.98f);
        out.sunColor[2] = std::min(1.f, out.sunColor[2] * 0.88f);
        out.sunIntensity *= 1.20f;
        out.ambient *= 0.78f;
        out.fogDensity *= 0.35f;
    }
    if (!world_.weatherTypes().empty()) {
        const int wi = std::max(0, std::min((int)world_.weatherTypes().size() - 1,
                                           currentWeather_));
        const auto& weather = world_.weatherTypes()[(size_t)wi];
        out.fogDensity *= weather.fogMul;
        out.ambient *= weather.ambientMul;
    }
    out.exposure = 1.0f + playerHurtFlash_ * 0.8f;
    const float fb = feedback_.shakeTime > 0.f
                   ? feedback_.shakeIntensity * feedback_.shakeTime * 0.10f : 0.f;
    out.shake = std::min(1.f, fb + shakeAmount_);
    return true;
}

bool GameRuntime::screenToWorld(float ndcX, float ndcY, math::Vec3& out) const {
    return camera_.groundFromScreen(ndcX, ndcY, levelAspect_, out);
}

bool GameRuntime::fillHud(DIHud& out) const {
    std::memset(&out, 0, sizeof(out));
    const auto& st = player_.stats();

    out.health = st.health;
    out.healthMax = st.maxHealth;
    out.resource = resource_.current;
    out.resourceMax = resource_.maximum;
    out.xpFrac = (float)xp_ /
                 (float)std::max(1, progression::LevelSystem::xpForLevel(level_));
    out.level = level_;
    out.gold = gold_;
    out.skillPoints = skillPoints_;
    out.paragonLevel = paragonLevel_;
    out.paragonPoints = paragonPoints_;
    out.region = region_;
    out.unlockedRegions = unlockedRegions_;
    out.kills = kills_;
    out.spireFloor = spireMode_ ? spireFloor_ : 0;
    out.dead = dead_ ? 1 : 0;
    out.potions = potions_;
    out.abilityCount = DI_MAX_ABILITIES;

    copyStr(out.className, sizeof(out.className), classDef_ ? classDef_->displayName : "?");
    copyStr(out.resourceName, sizeof(out.resourceName), classDef_ ? classDef_->resourceName : "");
    copyStr(out.regionName, sizeof(out.regionName),
            spireMode_ ? std::string("Infinity Spire — Floor ") + std::to_string(spireFloor_)
            : planetActive_ ? planet_.name
                            : std::string(regionArt(region_).name.c_str()));

    out.openingActive = openingActive_ ? 1 : 0;
    out.openingComplete = openingComplete_ ? 1 : 0;
    out.tutorialTotal = (int)openingSteps_.size();
    out.tutorialStep = std::min(tutorialStep_, (int)openingSteps_.size());
    {
        int talkedCount = 0;
        for (const auto& n : openingNpcs_) if (n.talked) ++talkedCount;
        out.tutorialNpcTalked = talkedCount;
        out.tutorialNpcTotal = (int)openingNpcs_.size();
    }
    out.dialogueOpen = dialogueNpc_ != -1 ? 1 : 0;
    out.digActive = digging_ ? 1 : 0;
    out.digProgress = digProgress();
    out.openingQuestState = openingQuestState_;
    out.openingQuestKills = openingQuestKills_;
    out.openingQuestKillTarget = openingQuestKillTarget_;
    out.openingQuestDigs = openingQuestDigs_;
    out.openingQuestDigTarget = openingQuestDigTarget_;
    if (openingActive_) {
        copyStr(out.regionName, sizeof(out.regionName), zoneName_ + " — " + townName_);
        if (!openingComplete_ && tutorialStep_ < (int)openingSteps_.size()) {
            const OpeningStep& s = openingSteps_[(size_t)tutorialStep_];
            copyStr(out.tutorialTitle, sizeof(out.tutorialTitle), s.title);
            copyStr(out.tutorialObjective, sizeof(out.tutorialObjective), openingObjectiveText());
            copyStr(out.tutorialHint, sizeof(out.tutorialHint), s.hint);
        } else {
            copyStr(out.tutorialTitle, sizeof(out.tutorialTitle), "Tutorial complete");
        }
        if (openingQuestState_ == 0) {
            copyStr(out.questTitle, sizeof(out.questTitle), std::string("Meet Warden Aldric"));
            copyStr(out.questObjective, sizeof(out.questObjective), "Oakhaven's town hall square");
        } else if (openingQuestState_ == 1) {
            copyStr(out.questTitle, sizeof(out.questTitle), openingQuestTitle_);
            char qbuf[128];
            std::snprintf(qbuf, sizeof(qbuf), "Beasts %d/%d, Soil %d/%d",
                          openingQuestKills_, openingQuestKillTarget_,
                          openingQuestDigs_, openingQuestDigTarget_);
            copyStr(out.questObjective, sizeof(out.questObjective), qbuf);
        } else {
            copyStr(out.questTitle, sizeof(out.questTitle), openingQuestTitle_);
            copyStr(out.questObjective, sizeof(out.questObjective), "Complete — Oakhaven is in your debt");
        }
        if (dialogueNpc_ == -2) {
            copyStr(out.dialogueSpeaker, sizeof(out.dialogueSpeaker), "Oakhaven Stash");
            copyStr(out.dialogueRole, sizeof(out.dialogueRole), "Town Storage");
            copyStr(out.dialogueText, sizeof(out.dialogueText), dialogueTextLine());
            const auto opts = dialogueOptionsFor(-2);
            out.dialogueOptionCount = std::min(8, (int)opts.size());
            for (int i = 0; i < out.dialogueOptionCount; ++i)
                copyStr(out.dialogueOptions[i], sizeof(out.dialogueOptions[i]), opts[(size_t)i]);
        } else if (dialogueNpc_ >= 0 && dialogueNpc_ < (int)openingNpcs_.size()) {
            const OpeningNpc& npc = openingNpcs_[(size_t)dialogueNpc_];
            copyStr(out.dialogueSpeaker, sizeof(out.dialogueSpeaker), npc.name);
            copyStr(out.dialogueRole, sizeof(out.dialogueRole), npc.title);
            copyStr(out.dialogueText, sizeof(out.dialogueText), dialogueTextLine());
            const auto opts = dialogueOptionsFor(dialogueNpc_);
            out.dialogueOptionCount = std::min(8, (int)opts.size());
            for (int i = 0; i < out.dialogueOptionCount; ++i)
                copyStr(out.dialogueOptions[i], sizeof(out.dialogueOptions[i]), opts[(size_t)i]);
        }
    }

    const QuestTrack* q = nullptr;
    for (const auto& t : quests_) if (!t.done) { q = &t; break; }
    if (q && !openingActive_) {
        copyStr(out.questTitle, sizeof(out.questTitle), q->title);
        char buf[112];
        const char* verb = q->objective == "kill"   ? "Slain"
                         : q->objective == "boss"   ? "Boss defeated"
                         : q->objective == "chest"  ? "Reliquaries opened"
                                                    : "Collected";
        std::snprintf(buf, sizeof(buf), "%s: %d / %d", verb, q->progress, q->target);
        copyStr(out.questObjective, sizeof(out.questObjective), buf);
    }

    if (bossIndex_ >= 0 && boss_ && (size_t)bossIndex_ < enemies_.size()) {
        const Enemy& b = enemies_[(size_t)bossIndex_];
        if (b.e.stats.state != combat::AIState::Dead && b.e.stats.hp > 0.f) {
            out.bossActive = 1;
            out.bossFrac = std::max(0.f, std::min(1.f, b.e.stats.hp / b.e.stats.maxHp));
            copyStr(out.bossName, sizeof(out.bossName),
                    std::string(boss_->name) + ", " + regionArt(region_).bossTitle.c_str());
            out.bossX = b.e.position.x;
            out.bossZ = b.e.position.z;
        }
    }

    out.fishingPhase = (int32_t)fishing_.phase();
    out.fishingNearWater = fishing_.nearWater() ? 1 : 0;
    out.fishingLogCount = fishing_.logCount();
    out.fishingRarity = fishing_.hookedRarity();
    out.fishingLevel = fishing_.level();
    out.fishingRod = fishing_.rodIndex();
    out.fishingBait = fishing_.baitIndex();
    out.fishingCastPower = fishing_.castPower();
    out.fishingTension = fishing_.tension();
    out.fishingStamina = fishing_.stamina();
    out.fishingProgress = fishing_.progress();
    out.fishingWeight = fishing_.hookedWeight();
    out.fishingXpFrac = fishing_.xpFraction();
    copyStr(out.fishingName, sizeof(out.fishingName), fishing_.hookedName());
    copyStr(out.fishingStatus, sizeof(out.fishingStatus), fishing_.status());

    out.travelPhase = (int32_t)travel_.phase();
    out.travelDestination = travel_.destination();
    out.travelStamina = travel_.stamina();
    out.travelStaminaMax = travel_.staminaMax();
    {
        const auto* ride = travel_.selectedDef();
        copyStr(out.travelVehicle, sizeof(out.travelVehicle), ride ? ride->name : "");
    }

    out.propCount = propCount();
    out.assetSeed = (int32_t)(assetSeed_ & 0x7fffffffu);

    out.actionsTotal = actionCount();
    out.actionsEnabled = 0;
    for (int i = 0; i < out.actionsTotal; ++i) {
        ActionState state;
        actionState(i, 0, state);
        if (state.enabled) ++out.actionsEnabled;
    }

    out.soulFragments = currency_.count(economy::Currency::SoulFragment);
    out.fateDrawn = fate_.drawnCount();
    out.fateTotal = (int)economy::fateCards().size();
    out.godsBlessed = 0;
    for (int i = 0; i < (int)economy::gods().size(); ++i) {
        if (pantheon_.tier(i) > 0) ++out.godsBlessed;
    }
    out.compendiumPct = compendium_.percent();

    out.bazaarRank = factions_.rankValue(4);
    out.bazaarDiscountPct = (int)((1.f - factions_.priceMultiplier(4)) * 100.f + 0.5f);
    copyStr(out.bazaarFaction, sizeof(out.bazaarFaction),
            bazaar::stock().empty() ? "" : "Night Market");

    out.shipStage = ship_.stage();
    out.shipStageCount = ship_.stageCount();
    out.shipReady = ship_.ready() ? 1 : 0;
    out.shipBuilding = ship_.building() ? 1 : 0;
    out.shipProgress = ship_.progress();
    out.planetActive = planetActive_ ? 1 : 0;
    out.planetSeed = planetSeed_;
    copyStr(out.planetName, sizeof(out.planetName), planetActive_ ? planet_.name : "");

    out.gatherNearNode = gathering_.nearNode() ? 1 : 0;
    out.gatherPhase = (int32_t)gathering_.phase();
    out.gatherResourceUnits = gathering_.totalResourceUnits();
    {
        const auto* tool = gathering_.equippedDef();
        out.gatherToolTier = tool ? tool->tier : 0;
    }

    out.huntNearTracks = hunting_.nearTracks() ? 1 : 0;
    out.huntPhase = (int32_t)hunting_.phase();
    out.huntTrophyCount = hunting_.totalTrophyUnits();
    out.huntMaterialCount = hunting_.totalMaterialUnits();

    out.petCount = pets_.summonedCount();
    out.petSlots = pets_.unlockedSlots(level_);
    {
        const int first = pets_.slotSpecies(0);
        out.petLevel = first >= 0 ? pets_.petLevel(first) : 0;
    }
    copyStr(out.petName, sizeof(out.petName), pets_.activeName(level_));

    copyStr(out.prompt, sizeof(out.prompt), prompt_);

    const math::Vec3 pp = player_.position();
    out.playerX = pp.x;
    out.playerZ = pp.z;

    for (int i = 0; i < DI_MAX_ABILITIES; ++i) {
        DIHudAbility& a = out.abilities[i];
        const auto& as = loadout_.active[(size_t)i];
        const auto* def = as.skillId.empty()
                        ? nullptr
                        : progression::SkillLibrary::instance().find(as.skillId);
        copyStr(a.name, sizeof(a.name), def ? def->name : "-");
        a.cooldown = std::max(0.f, abilityCd_[i]);
        a.cooldownMax = abilityCdMax_[i] > 0.f ? abilityCdMax_[i] : def ? def->cooldown : 0.f;
        a.resourceCost = def ? def->resourceCost : 0.f;
        const bool abilityLocked = openingActive_ && !openingComplete_ && i > 1;
        bool ready = !dead_ && !abilityLocked && abilityCd_[i] <= 0.f;
        if (ready && def &&
            def->category != progression::SkillCategory::Basic &&
            resource_.current < def->resourceCost)
            ready = false;
        a.ready = ready ? 1u : 0u;
    }
    return true;
}

int GameRuntime::fillDamageNumbers(DIDamageNumber* out, int maxCount) const {
    if (!out || maxCount <= 0) return 0;
    const auto& nums = feedback_.activeNumbers();
    int n = 0;
    for (const auto& d : nums) {
        if (n >= maxCount) break;
        DIDamageNumber& o = out[n++];
        o.x = d.position.x;
        o.y = d.position.y;
        o.z = d.position.z;
        o.value = d.value;
        o.age = d.age;
        o.maxAge = d.maxAge;
        o.rgba = parseHex(d.colorHex, rgb(255, 255, 255));
        o.crit = d.crit ? 1u : 0u;
    }
    return n;
}

bool GameRuntime::popEvent(DIEvent& out) {
    if (events_.empty()) return false;
    out = events_.front();
    events_.pop_front();
    return true;
}

int GameRuntime::inventoryCount() const { return (int)inventory_.size(); }

bool GameRuntime::inventoryItem(int index, DIItem& out) const {
    if (index < 0 || index >= (int)inventory_.size()) return false;
    const loot::Item& it = inventory_[(size_t)index];
    std::memset(&out, 0, sizeof(out));
    copyStr(out.name, sizeof(out.name), it.name);
    copyStr(out.baseId, sizeof(out.baseId), it.baseId);
    out.rarity = (int32_t)it.rarity;
    out.ilvl = it.ilvl;
    out.damage = it.damage;
    out.equipped = (index == equippedIdx_ ||
                    std::find(gearEquipped_.begin(), gearEquipped_.end(), index) != gearEquipped_.end())
                       ? 1 : 0;
    out.sockets = (int32_t)it.socketCount;
    out.kind = it.kind == "weapon" ? 0 : it.kind == "armor" ? 1 : it.kind == "trinket" ? 2
             : it.kind == "gem" ? 3 : it.kind == "rune" ? 4 : 5;
    out.slot = -1;
    for (int slot = 0; slot < GearSlotCount; ++slot)
        if (equippedGearIndex(slot) == index) out.slot = slot;
    out.socketFilled = 0;
    for (const auto& id : it.sockets) if (!id.empty()) ++out.socketFilled;
    copyStr(out.enchant, sizeof(out.enchant), it.enchantId);
    for (int i = 0; i < 4; ++i) {
        const std::string id = i < (int)it.sockets.size() ? it.sockets[(size_t)i] : std::string();
        copyStr(out.socketed[i], sizeof(out.socketed[i]), id);
    }

    std::string detail;
    for (const auto& a : it.affixes) {
        if (!detail.empty()) detail += ", ";
        detail += a.name;
    }
    if (it.defense > 0.f) {
        if (!detail.empty()) detail += " · ";
        detail += std::to_string((int)std::lround(it.defense)) + " armour";
    }
    if (it.socketCount > 0) {
        if (!detail.empty()) detail += " · ";
        detail += std::to_string(it.socketCount) + " socket" + (it.socketCount == 1 ? "" : "s");
        for (int i = 0; i < it.socketCount && i < 4; ++i) {
            const std::string sid = i < (int)it.sockets.size() ? it.sockets[(size_t)i] : std::string();
            if (sid.empty()) continue;
            std::string base = sid;
            const size_t at = base.rfind('@');
            if (at != std::string::npos) base = base.substr(0, at);
            std::string nm = base;
            if (const loot::GemDef* gem = loot::findGem(base)) nm = gem->name;
            else if (const loot::RuneDef* rune = loot::findRune(base)) nm = rune->name;
            detail += " [" + nm + "]";
        }
    }
    std::string word;
    (void)loot::itemStats(it, &word);
    if (!word.empty()) {
        if (!detail.empty()) detail += " · ";
        detail += word;
    }
    if (!it.enchantId.empty()) {
        if (const loot::EnchantDef* ench = loot::findEnchant(it.enchantId)) {
            if (!detail.empty()) detail += " · ";
            detail += ench->name + " " + std::to_string(it.enchantTier);
        }
    }
    copyStr(out.detail, sizeof(out.detail), detail);
    return true;
}

void GameRuntime::toast(int type, const char* fmt, ...) {
    DIEvent e{};
    e.type = type;
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(e.text, sizeof(e.text), fmt, ap);
    va_end(ap);
    events_.push_back(e);
    while (events_.size() > 12) events_.pop_front();
}

// ===========================================================================
// Persistence
// ===========================================================================
std::string GameRuntime::savePath() const {
    std::string p = saveDir_;
    if (!p.empty() && p.back() != '/') p += '/';
    return p + "dionite_save_slot_" + std::to_string(saveSlot_) + ".json";
}

bool GameRuntime::loadSave() {
    std::ifstream in(savePath(), std::ios::binary);
    if (!in && saveSlot_ == 0) {
        // v4 and earlier wrote a single file; slot 0 migrates it forward.
        std::string legacy = saveDir_;
        if (!legacy.empty() && legacy.back() != '/') legacy += '/';
        legacy += "dionite_save.json";
        in.open(legacy, std::ios::binary);
    }
    if (!in) return false;
    json j;
    try {
        in >> j;
    } catch (...) {
        return false;
    }
    if (!j.is_object()) return false;
    const int version = j.value("version", -1);
    // v3 saves migrate forward: fishing and later systems start empty.
    if (version < 3 || version > kVersion) return false;

    try {
        const int savedClassCount = (int)progression::ClassRegistry::instance().all().size();
        classId_       = std::max(0, std::min(std::max(0, savedClassCount - 1), j.value("classId", 0)));
        campaignSeed_  = j.value("seed", (uint64_t)campaignSeed_);
        rng_.setState(j.value("rng", rng_.state()));
        world_.reset(campaignSeed_);
        if (j.contains("world")) {
            std::string worldError;
            // A malformed world block must not abort the rest of the save; the
            // world simply starts from its persisted seed and current centre.
            (void)world_.fromJson(j["world"], worldError);
        }
        // Outdoor POI claims are keyed by chunk/POI, so they survive streaming
        // and paid landmarks never pay twice after a reload.
        openWorldClaims_.clear();
        if (const auto it = j.find("openWorldClaims");
            it != j.end() && it->is_array()) {
            for (const auto& value : *it)
                if (value.is_string()) openWorldClaims_.insert(value.get<std::string>());
        }
        openWorldMode_ = false;
        worldPois_.clear();
        worldSpawnedChunks_.clear();
        region_        = std::max(0, std::min(4, j.value("region", 0)));
        stage_         = std::max(0, std::min(3, j.value("stage", 0)));
        unlockedRegions_ = std::max(1, std::min(5, j.value("unlocked", 1)));
        level_         = std::max(1, std::min(100, j.value("level", 1)));
        xp_            = std::max(0, j.value("xp", 0));
        gold_          = std::max(0, j.value("gold", 0));
        skillPoints_   = std::max(0, j.value("skillPoints", 0));
        kills_         = std::max(0, j.value("kills", 0));
        potions_       = std::max(0, j.value("potions", 3));
        spireFloorBest_= std::max(0, j.value("spireBest", 0));
        playSeconds_   = (float)j.value("playSeconds", 0.0);
        equippedIdx_   = j.value("equipped", -1);
        campaignComplete_ = j.value("campaignComplete", false);

        // Player mixer settings travel with the save (AudioManager survives
        // boot's reset(), which only clears queue/score state).
        audio_.setMaster((float)j.value("audioMaster", 0.9));
        audio_.setMusicVolume((float)j.value("audioMusic", 0.7));
        audio_.setSfxVolume((float)j.value("audioSfx", 1.0));
        audio_.setMuted(j.value("audioMuted", false));

        inventory_.clear();
        if (j.contains("inventory") && j["inventory"].is_array()) {
            for (const auto& e : j["inventory"]) {
                loot::Item it;
                it.baseId = e.value("b", "pistol");
                it.kind = e.value("k", std::string("weapon"));
                it.slot = e.value("s", it.kind == "weapon" ? std::string("weapon") : std::string());
                it.rarity = (loot::Rarity)std::max(0, std::min(5, e.value("r", 0)));
                it.ilvl = std::max(1, e.value("i", 1));
                it.damage = (float)e.value("d", 10.0);
                it.defense = (float)e.value("df", 0.0);
                it.name = e.value("n", std::string("Item"));
                it.enchantId = e.value("e", std::string());
                it.enchantTier = std::max(0, std::min(5, e.value("et", 0)));
                if (it.isGear()) {
                    it.socketCount = loot::socketsFor(it.rarity);
                } else {
                    it.socketCount = 0;
                }
                it.sockets.assign((size_t)it.socketCount, "");
                if (e.contains("sk") && e["sk"].is_array()) {
                    const auto& saved = e["sk"];
                    for (int s = 0; s < it.socketCount && s < (int)saved.size(); ++s) {
                        if (saved[(size_t)s].is_string())
                            it.sockets[(size_t)s] = saved[(size_t)s].get<std::string>();
                    }
                }
                inventory_.push_back(std::move(it));
            }
        }
        if (equippedIdx_ >= (int)inventory_.size()) equippedIdx_ = -1;

        gearEquipped_.fill(-1);
        if (j.contains("gear") && j["gear"].is_object()) {
            const auto& gear = j["gear"];
            equippedIdx_ = gear.value("weapon", equippedIdx_);
            auto readSlot = [this](const nlohmann::json& block, const char* key) {
                const int index = block.value(key, -1);
                return (index >= 0 && index < (int)inventory_.size()) ? index : -1;
            };
            if (gear.contains("armor") && gear["armor"].is_object()) {
                const auto& armor = gear["armor"];
                gearEquipped_[SlotHead] = readSlot(armor, "head");
                gearEquipped_[SlotChest] = readSlot(armor, "chest");
                gearEquipped_[SlotLegs] = readSlot(armor, "legs");
                gearEquipped_[SlotFeet] = readSlot(armor, "feet");
            }
            if (gear.contains("trinkets") && gear["trinkets"].is_object()) {
                const auto& trinkets = gear["trinkets"];
                gearEquipped_[SlotRing1] = readSlot(trinkets, "ring1");
                gearEquipped_[SlotRing2] = readSlot(trinkets, "ring2");
                gearEquipped_[SlotAmulet] = readSlot(trinkets, "amulet");
            }
        }
        if (equippedIdx_ >= (int)inventory_.size()) equippedIdx_ = -1;

        toolMods_.clear();
        if (j.contains("toolMods") && j["toolMods"].is_object()) {
            for (auto entry = j["toolMods"].begin(); entry != j["toolMods"].end(); ++entry) {
                if (!entry.value().is_object()) continue;
                ToolMod mod;
                if (entry.value().contains("s") && entry.value()["s"].is_array()) {
                    for (const auto& id : entry.value()["s"])
                        if (id.is_string()) mod.sockets.push_back(id.get<std::string>());
                }
                mod.enchantId = entry.value().value("e", std::string());
                mod.enchantTier = std::max(0, std::min(5, entry.value().value("et", 0)));
                toolMods_[entry.key()] = std::move(mod);
            }
        }

        questRegion_ = -1;
        setupQuests(region_);
        if (j.contains("quests") && j["quests"].is_object()) {
            for (auto& q : quests_) {
                auto it = j["quests"].find(q.id);
                if (it == j["quests"].end()) continue;
                q.progress = std::max(0, it.value().value("p", 0));
                q.done = it.value().value("d", false);
                if (q.done) q.progress = q.target;
            }
        }
        if (j.contains("currencies")) {
            if (j["currencies"].is_string()) currency_.deserialize(j["currencies"].get<std::string>());
            else currency_.deserialize(j["currencies"].dump());
        }
        if (j.contains("fate")) {
            if (j["fate"].is_string()) fate_.deserialize(j["fate"].get<std::string>());
            else fate_.deserialize(j["fate"].dump());
        }
        if (j.contains("pantheon")) {
            if (j["pantheon"].is_string()) pantheon_.deserialize(j["pantheon"].get<std::string>());
            else pantheon_.deserialize(j["pantheon"].dump());
        }
        if (j.contains("compendium")) {
            if (j["compendium"].is_string()) compendium_.deserialize(j["compendium"].get<std::string>());
            else compendium_.deserialize(j["compendium"].dump());
        }
        if (j.contains("factions")) {
            if (j["factions"].is_string()) factions_.deserialize(j["factions"].get<std::string>());
            else factions_.deserialize(j["factions"].dump());
        }
        if (j.contains("bazaar")) {
            if (j["bazaar"].is_string()) bazaar_.deserialize(j["bazaar"].get<std::string>());
            else bazaar_.deserialize(j["bazaar"].dump());
        }
        if (j.contains("bazaar_bonus")) {
            bazaarHealthBonus_ = std::max(0, j["bazaar_bonus"].value("hp", 0));
            bazaarResourceBonus_ = std::max(0, j["bazaar_bonus"].value("res", 0));
        }
        // Opening slice progress. Saves written before the opening existed
        // keep veteran status: the tutorial reads as finished.
        resetOpeningState();
        if (const auto oit = j.find("opening"); oit != j.end() && oit->is_object()) {
            const auto& o = *oit;
            openingRestored_ = true;
            openingComplete_ = o.value("complete", 0) != 0;
            tutorialStep_ = std::max(0, o.value("step", 0));
            openingQuestState_ = std::max(0, std::min(2, o.value("questState", 0)));
            openingQuestKills_ = std::max(0, o.value("questKills", 0));
            openingQuestDigs_ = std::max(0, o.value("questDigs", 0));
            shovelTier_ = std::max(1, o.value("shovelTier", 1));
            shovelMaxDurability_ = shovelTier_ >= 2 ? 160.f : 100.f;
            shovelDurability_ = std::clamp((float)o.value("shovelDurability", (double)shovelMaxDurability_),
                                           0.f, shovelMaxDurability_);
            openingMobsKilled_ = std::max(0, o.value("mobsKilled", 0));
            if (o.contains("talked") && o["talked"].is_array()) {
                for (const auto& v : o["talked"]) {
                    if (!v.is_string()) continue;
                    for (auto& n : openingNpcs_) if (n.id == v.get<std::string>()) n.talked = true;
                }
            }
            if (o.contains("dug") && o["dug"].is_array()) {
                for (const auto& v : o["dug"]) {
                    if (!v.is_string()) continue;
                    for (auto& d : openingDigSites_) if (d.id == v.get<std::string>()) d.dug = true;
                }
            }
            if (o.contains("read") && o["read"].is_array()) {
                for (const auto& v : o["read"]) {
                    if (!v.is_string()) continue;
                    for (auto& n : openingNpcs_) if (n.id == v.get<std::string>()) n.read = true;
                }
            }
            if (o.contains("looted") && o["looted"].is_array()) {
                for (const auto& v : o["looted"]) {
                    if (!v.is_string()) continue;
                    for (auto& p : openingProps_) if (p.id == v.get<std::string>()) p.opened = true;
                }
            }
            if (o.contains("stash") && o["stash"].is_object()) {
                stashResources_.clear();
                for (const auto& [k, val] : o["stash"].items()) {
                    if (val.is_number_integer() && val.get<int>() > 0)
                        stashResources_.push_back({ k, val.get<int>() });
                }
            }
        } else {
            openingRestored_ = true;
            openingComplete_ = true;
            tutorialStep_ = (int)openingSteps_.size();
        }
        if (j.contains("ship")) {
            if (j["ship"].is_string()) ship_.deserialize(j["ship"].get<std::string>());
            else ship_.deserialize(j["ship"].dump());
        }
        if (j.contains("assets")) {
            assetSeed_ = (uint32_t)j["assets"].value("seed", (unsigned)assetSeed_);
        }
        if (j.contains("planet")) {
            planetSeed_ = j["planet"].value("seed", (uint64_t)0);
            planetActive_ = j["planet"].value("active", 0) != 0 && planetSeed_ != 0;
        }
        if (j.contains("vehicles")) {
            if (j["vehicles"].is_string()) {
                travel_.deserialize(j["vehicles"].get<std::string>());
            } else {
                travel_.deserialize(j["vehicles"].dump());
            }
        }
        if (j.contains("building")) {
            if (j["building"].is_string()) {
                building_.deserialize(j["building"].get<std::string>());
            } else {
                building_.deserialize(j["building"].dump());
            }
        }
        if (j.contains("gathering")) {
            if (j["gathering"].is_string()) {
                gathering_.deserialize(j["gathering"].get<std::string>());
            } else {
                gathering_.deserialize(j["gathering"].dump());
            }
        }
        if (j.contains("hunting")) {
            if (j["hunting"].is_string()) {
                hunting_.deserialize(j["hunting"].get<std::string>());
            } else {
                hunting_.deserialize(j["hunting"].dump());
            }
        }
        if (j.contains("pets")) {
            if (j["pets"].is_string()) {
                pets_.deserialize(j["pets"].get<std::string>());
            } else {
                pets_.deserialize(j["pets"].dump());
            }
        }
        if (j.contains("fishing")) {
            if (j["fishing"].is_string()) {
                fishing_.deserialize(j["fishing"].get<std::string>());
            } else {
                fishing_.deserialize(j["fishing"].dump());
            }
        }
        hasSavedLoadout_ = false;
        savedSkillIds_.fill(std::string());
        savedSkillRanks_.fill(-1);
        tamedAnimals_.clear();
        chosenPerks_.clear();
        if (j.contains("perks") && j["perks"].is_array()) {
            for (const auto& value : j["perks"])
                if (value.is_string() && progression::PerkLibrary::instance().find(value.get<std::string>()))
                    chosenPerks_.push_back(value.get<std::string>());
        }
        if (j.contains("animals") && j["animals"].is_array()) {
            for (const auto& value : j["animals"])
                if (value.is_string() && animals::find(value.get<std::string>()))
                    tamedAnimals_.push_back(value.get<std::string>());
        }
        paragonLevel_ = std::max(0, j.value("paragonLevel", 0));
        paragonPoints_ = std::max(0, j.value("paragonPoints", 0));
        paragonSpent_.clear();
        paragonSockets_.clear();
        if (j.contains("paragonSpent") && j["paragonSpent"].is_object()) {
            for (auto it = j["paragonSpent"].begin(); it != j["paragonSpent"].end(); ++it) {
                if (it.value().is_number_integer() && it.value().get<int>() > 0)
                    paragonSpent_[it.key()] = it.value().get<int>();
            }
        }
        if (j.contains("paragonSockets") && j["paragonSockets"].is_object()) {
            for (auto it = j["paragonSockets"].begin(); it != j["paragonSockets"].end(); ++it) {
                if (it.value().is_string()) paragonSockets_[it.key()] = it.value().get<std::string>();
            }
        }
        refreshParagonStats();
        if (j.contains("skillLoadout") && j["skillLoadout"].is_array()) {
            const auto& rows = j["skillLoadout"];
            for (int i = 0; i < 6 && i < (int)rows.size(); ++i) {
                const auto& row = rows[(size_t)i];
                if (!row.is_object()) continue;
                savedSkillIds_[(size_t)i] = row.value("id", std::string());
                savedSkillRanks_[(size_t)i] = row.value("rank", 0);
            }
            hasSavedLoadout_ = true;
        }
        duelResumePending_ = false;
        if (j.contains("duel") && j["duel"].is_object()) {
            const auto& d = j["duel"];
            duelResumeOpponent_ = d.value("opponent", std::string());
            duelResumePlayerWins_ = std::max(0, d.value("playerWins", 0));
            duelResumeOpponentWins_ = std::max(0, d.value("opponentWins", 0));
            duelResumeRound_ = std::max(1, d.value("round", 1));
            duelResumePlayerHealth_ = (float)d.value("playerHealth", 1.0);
            duelResumeOpponentHealth_ = (float)d.value("opponentHealth", 1.0);
            duelResumePending_ = !duelResumeOpponent_.empty();
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::string GameRuntime::buildSaveJson(bool pretty) const {
    json j;
    j["version"] = kVersion;
    j["slot"] = saveSlot_;
    j["classId"] = classId_;
    j["seed"] = campaignSeed_;
    j["rng"] = rng_.state();
    j["region"] = spireMode_ ? prevRegion_ : region_;
    j["stage"] = spireMode_ ? std::max(0, std::min(3, prevStage_)) : stage_;
    j["unlocked"] = unlockedRegions_;
    j["level"] = level_;
    j["xp"] = xp_;
    j["gold"] = gold_;
    j["skillPoints"] = skillPoints_;
    j["kills"] = kills_;
    j["potions"] = potions_;
    j["spireBest"] = spireFloorBest_;
    j["playSeconds"] = playSeconds_;
    j["equipped"] = equippedIdx_;
    j["campaignComplete"] = campaignComplete_;
    j["audioMaster"] = audio_.master();
    j["audioMusic"] = audio_.musicVolume();
    j["audioSfx"] = audio_.sfxVolume();
    j["audioMuted"] = audio_.muted();

    json inv = json::array();
    for (const auto& it : inventory_) {
        json row = { { "b", it.baseId }, { "r", (int)it.rarity }, { "i", it.ilvl },
                     { "d", it.damage }, { "n", it.name }, { "k", it.kind },
                     { "s", it.slot }, { "df", it.defense } };
        if (it.socketCount > 0) row["sk"] = it.sockets;
        if (!it.enchantId.empty()) {
            row["e"] = it.enchantId;
            row["et"] = it.enchantTier;
        }
        inv.push_back(std::move(row));
    }
    j["inventory"] = inv;

    json gear = json::object();
    gear["weapon"] = equippedIdx_;
    gear["armor"] = { { "head", gearEquipped_[SlotHead] },
                       { "chest", gearEquipped_[SlotChest] },
                       { "legs", gearEquipped_[SlotLegs] },
                       { "feet", gearEquipped_[SlotFeet] } };
    gear["trinkets"] = { { "ring1", gearEquipped_[SlotRing1] },
                          { "ring2", gearEquipped_[SlotRing2] },
                          { "amulet", gearEquipped_[SlotAmulet] } };
    j["gear"] = gear;

    json mods = json::object();
    for (const auto& [key, mod] : toolMods_) {
        json row = { { "s", mod.sockets } };
        if (!mod.enchantId.empty()) {
            row["e"] = mod.enchantId;
            row["et"] = mod.enchantTier;
        }
        mods[key] = std::move(row);
    }
    j["toolMods"] = mods;

    json skills = json::array();
    for (const auto& active : loadout_.active) {
        skills.push_back({ { "id", active.skillId }, { "rank", active.rank } });
    }
    j["skillLoadout"] = skills;

    j["animals"] = tamedAnimals_;
    j["perks"] = chosenPerks_;

    j["paragonLevel"] = paragonLevel_;
    j["paragonPoints"] = paragonPoints_;
    json parSpent = json::object();
    for (const auto& [id, points] : paragonSpent_) parSpent[id] = points;
    j["paragonSpent"] = parSpent;
    json parSockets = json::object();
    for (const auto& [node, glyph] : paragonSockets_) parSockets[node] = glyph;
    j["paragonSockets"] = parSockets;

    json qs = json::object();
    for (const auto& q : quests_)
        qs[q.id] = { { "p", q.progress }, { "d", q.done } };
    j["quests"] = qs;
    j["fishing"] = fishing_.serialize();
    j["pets"] = pets_.serialize();
    j["hunting"] = hunting_.serialize();
    j["gathering"] = gathering_.serialize();
    j["building"] = building_.serialize();
    j["vehicles"] = travel_.serialize();
    j["ship"] = ship_.serialize();
    j["planet"] = { { "seed", (uint64_t)planetSeed_ }, { "active", planetActive_ ? 1 : 0 } };
    j["factions"] = factions_.serialize();
    j["bazaar"] = bazaar_.serialize();
    j["bazaar_bonus"] = { { "hp", bazaarHealthBonus_ }, { "res", bazaarResourceBonus_ } };
    j["currencies"] = currency_.serialize();
    j["fate"] = fate_.serialize();
    j["pantheon"] = pantheon_.serialize();
    j["compendium"] = compendium_.serialize();
    j["assets"] = { { "seed", (unsigned)assetSeed_ }, { "props", propCount() } };
    j["world"] = world_.toJson();
    j["openWorldClaims"] = openWorldClaims_;
    {
        json opening = json::object();
        opening["complete"] = openingComplete_ ? 1 : 0;
        opening["step"] = tutorialStep_;
        opening["questState"] = openingQuestState_;
        opening["questKills"] = openingQuestKills_;
        opening["questDigs"] = openingQuestDigs_;
        opening["shovelTier"] = shovelTier_;
        opening["shovelDurability"] = shovelDurability_;
        opening["mobsKilled"] = openingMobsKilled_;
        json talked = json::array();
        for (const auto& n : openingNpcs_) if (n.talked) talked.push_back(n.id);
        opening["talked"] = talked;
        json dug = json::array();
        for (const auto& d : openingDigSites_) if (d.dug) dug.push_back(d.id);
        opening["dug"] = dug;
        json read = json::array();
        for (const auto& n : openingNpcs_) if (n.read) read.push_back(n.id);
        opening["read"] = read;
        json looted = json::array();
        for (const auto& p : openingProps_) if (p.opened) looted.push_back(p.id);
        opening["looted"] = looted;
        json stash = json::object();
        for (const auto& [id, n] : stashResources_) if (n > 0) stash[id] = n;
        opening["stash"] = stash;
        j["opening"] = opening;
    }
    if (duelMode_) {
        float opponentHealth = 1.f;
        if (duelEnemyIndex_ >= 0 && (size_t)duelEnemyIndex_ < enemies_.size())
            opponentHealth = enemies_[(size_t)duelEnemyIndex_].e.stats.hp;
        j["duel"] = {
            { "opponent", duelOpponentId_ },
            { "playerWins", duelPlayerWins_ },
            { "opponentWins", duelOpponentWins_ },
            { "round", duelRound_ },
            { "playerHealth", player_.stats().health },
            { "opponentHealth", opponentHealth },
        };
    }

    return pretty ? j.dump(2) : j.dump();
}

void GameRuntime::writeSave() {
    if (saveDir_.empty()) return;
    // The host may pass a per-character subdirectory; make sure it exists
    // before opening the file, otherwise autosaves silently never land.
    {
        std::error_code ec;
        std::filesystem::create_directories(saveDir_, ec);
    }
    std::ofstream out(savePath(), std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << buildSaveJson(true);
}

std::string GameRuntime::saveJson() const {
    return buildSaveJson(false);
}

// ===========================================================================
// Opening slice: starting camp, tutorial, Oakhaven town and NPC dialogue
// ===========================================================================
namespace {

std::string resourceDisplayName(const std::string& id) {
    // Soil clay comes from shovel digs, not a gather node, so name it here.
    if (id == "res_clay") return "Clay";
    for (const auto& n : gathering::nodes()) {
        if (n.id == id) return n.name;
    }
    return id;
}

std::string recipeSummary(const GameRuntime::OpeningRecipe& r) {
    std::string out;
    for (const auto& c : r.cost) {
        if (!out.empty()) out += ", ";
        out += std::to_string(c.second) + " " + resourceDisplayName(c.first);
    }
    if (r.gold > 0) {
        if (!out.empty()) out += ", ";
        out += std::to_string(r.gold) + " gold";
    }
    return out;
}

GameRuntime::OpeningRecipe parseOpeningRecipe(const nlohmann::json& r) {
    GameRuntime::OpeningRecipe rec;
    rec.id = r.value("id", std::string());
    rec.itemName = r.value("itemName", std::string("Crafted Item"));
    rec.itemBase = r.value("itemBase", std::string());
    rec.kind = r.value("kind", std::string("weapon"));
    rec.slot = r.value("slot", std::string());
    rec.rarity = std::max(0, std::min(5, r.value("rarity", 2)));
    rec.sockets = std::max(0, std::min(4, r.value("sockets", 0)));
    rec.damage = (float)r.value("damage", 0.0);
    rec.defense = (float)r.value("defense", 0.0);
    rec.gold = std::max(0, r.value("gold", 0));
    if (r.contains("cost") && r["cost"].is_array()) {
        for (const auto& c : r["cost"]) {
            if (!c.is_object()) continue;
            const std::string id = c.value("resource", std::string());
            const int n = std::max(1, c.value("count", 1));
            if (!id.empty()) rec.cost.push_back({ id, n });
        }
    }
    if (r.contains("affixes") && r["affixes"].is_array()) {
        for (const auto& a : r["affixes"]) {
            if (!a.is_object()) continue;
            loot::Affix af;
            af.id = a.value("id", std::string("crafted"));
            af.name = a.value("name", af.id);
            af.stat = a.value("stat", std::string());
            af.amount = (float)a.value("amt", 0.0);
            if (!af.stat.empty() && af.amount != 0.f) rec.affixes.push_back(std::move(af));
        }
    }
    return rec;
}

} // namespace

bool GameRuntime::loadOpeningContent(std::string& error) {
    openingSteps_.clear();
    openingNpcs_.clear();
    openingBuildings_.clear();
    openingProps_.clear();
    openingDigSites_.clear();
    openingMarkers_.clear();
    openingMobDefs_.clear();
    openingSpawns_.clear();
    openingGatherSites_.clear();
    openingLoaded_ = false;

    const auto& pack = content_.opening();
    if (!pack.contains("zone") || !pack.contains("tutorial") || !pack.contains("npcs")) {
        error = "opening pack is missing zone, tutorial or npcs";
        return false;
    }
    const auto& zone = pack["zone"];
    zoneName_ = zone.value("name", std::string("Dawnshore Strand"));
    townName_ = zone.value("townName", std::string("Oakhaven"));
    openingGateLx_ = (float)zone["gate"].value("x", 0.0);
    openingGateLz_ = (float)zone["gate"].value("z", 46.0);
    openingTownLx_ = (float)zone["townCentre"].value("x", 0.0);
    openingTownLz_ = (float)zone["townCentre"].value("z", 64.0);
    openingMoveDistance_ = std::max(1.f, (float)zone.value("moveDistance", 5.0));
    openingTownRadius_ = std::max(8.f, (float)zone.value("townRadius", 34.0));

    for (const auto& row : pack["tutorial"]) {
        OpeningStep s;
        s.id = row.value("id", std::string());
        s.title = row.value("title", std::string());
        s.objective = row.value("objective", std::string());
        s.hint = row.value("hint", std::string());
        if (!s.id.empty()) openingSteps_.push_back(std::move(s));
    }
    if (openingSteps_.size() < 5) {
        error = "opening pack needs at least five tutorial steps";
        return false;
    }

    if (pack.contains("quest")) {
        const auto& q = pack["quest"];
        openingQuestTitle_ = q.value("title", openingQuestTitle_);
        openingQuestKillTarget_ = std::max(1, q.value("kills", 2));
        openingQuestDigTarget_ = std::max(1, q.value("digs", 2));
        openingQuestRewardGold_ = (float)q.value("rewardGold", 40.0);
        openingQuestRewardXp_ = std::max(1, q.value("rewardXp", 60));
        openingQuestAccept_ = q.value("acceptText", std::string());
        openingQuestDone_ = q.value("doneText", std::string());
    }

    for (const auto& row : pack["mobs"]) {
        OpeningMobDef m;
        m.id = row.value("id", std::string());
        m.name = row.value("name", m.id);
        m.model = row.value("model", m.id);
        m.family = row.value("family", std::string("Boar"));
        m.color = row.value("color", std::string("#7d6248"));
        m.hp = (float)row.value("hp", 26.0);
        m.dmg = (float)row.value("dmg", 4.0);
        m.speed = (float)row.value("speed", 3.4);
        m.xp = (float)row.value("xp", 12.0);
        m.goldMin = (float)row.value("goldMin", 1.0);
        m.goldMax = (float)row.value("goldMax", 4.0);
        m.size = (float)row.value("size", 1.0);
        if (!m.id.empty()) openingMobDefs_.push_back(std::move(m));
    }

    for (const auto& row : pack["npcs"]) {
        OpeningNpc n;
        n.id = row.value("id", std::string());
        n.name = row.value("name", n.id);
        n.title = row.value("title", std::string());
        n.role = row.value("role", std::string());
        n.model = row.value("model", std::string());
        n.lx = (float)row.value("x", 0.0);
        n.lz = (float)row.value("z", 0.0);
        n.rotY = (float)row.value("rotY", 0.0);
        n.potionPrice = (float)row.value("potionPrice", 15.0);
        if (row.contains("lines") && row["lines"].is_array()) {
            for (const auto& ln : row["lines"])
                if (ln.is_string()) n.lines.push_back(ln.get<std::string>());
        }
        if (n.lines.empty()) n.lines.push_back("...");
        if (row.contains("recipe") && row["recipe"].is_object()) {
            const auto& r = row["recipe"];
            n.woodId = r.value("woodId", std::string("res_0_0"));
            n.woodCount = std::max(1, r.value("woodCount", 2));
            n.clayId = r.value("clayId", std::string("res_clay"));
            n.clayCount = std::max(1, r.value("clayCount", 1));
            n.itemName = r.value("itemName", std::string("Traveler's Charm"));
            n.itemBase = r.value("itemBase", std::string("traveler_charm"));
            // The legacy single recipe stays the first crafter option so old
            // saves and the tutorial flow never change meaning.
            OpeningRecipe rec;
            rec.id = "traveler_charm";
            rec.itemName = n.itemName;
            rec.itemBase = n.itemBase;
            rec.kind = "trinket";
            rec.slot = "amulet";
            rec.rarity = 2;
            rec.sockets = 1;
            rec.defense = 2.f;
            rec.cost = { { n.woodId, n.woodCount }, { n.clayId, n.clayCount } };
            rec.affixes.push_back({ "strand_vigor", "Strand Vigor", "healthMax", 18.f });
            n.recipes.push_back(std::move(rec));
        }
        if (row.contains("recipes") && row["recipes"].is_array()) {
            for (const auto& rr : row["recipes"]) {
                if (!rr.is_object()) continue;
                OpeningRecipe rec = parseOpeningRecipe(rr);
                if (!rec.id.empty() && !rec.itemBase.empty()) n.recipes.push_back(std::move(rec));
            }
        }
        if (row.contains("reinforce") && row["reinforce"].is_object()) {
            const auto& r = row["reinforce"];
            if (n.woodId.empty()) n.woodId = r.value("woodId", std::string("res_0_0"));
            n.woodCount = std::max(1, r.value("woodCount", 1));
            n.reinforceGold = (float)r.value("gold", 20.0);
            n.reinforceTier = std::max(2, r.value("tier", 2));
        }
        if (row.contains("repair") && row["repair"].is_object()) {
            n.repairGold = (float)row["repair"].value("gold", 5.0);
        }
        if (!n.id.empty()) openingNpcs_.push_back(std::move(n));
    }
    if (openingNpcs_.empty()) {
        error = "opening pack has no NPCs";
        return false;
    }

    for (const auto& row : pack["buildings"]) {
        OpeningBuilding b;
        b.id = row.value("id", std::string());
        b.name = row.value("name", b.id);
        b.lx = (float)row.value("x", 0.0);
        b.lz = (float)row.value("z", 0.0);
        b.rotY = (float)row.value("rotY", 0.0);
        b.scale = std::max(0.5f, (float)row.value("scale", 1.0));
        if (!b.id.empty()) openingBuildings_.push_back(std::move(b));
    }
    for (const auto& row : pack["props"]) {
        OpeningProp p;
        p.id = row.value("id", std::string());
        p.model = row.value("model", p.id);
        p.lx = (float)row.value("x", 0.0);
        p.lz = (float)row.value("z", 0.0);
        p.rotY = (float)row.value("rotY", 0.0);
        p.scale = std::max(0.5f, (float)row.value("scale", 1.0));
        p.chest = row.value("chest", false);
        p.stash = row.value("stash", false);
        p.gold = std::max(0, row.value("gold", 0));
        p.resourceId = row.value("resource", std::string());
        p.resourceCount = std::max(0, row.value("resourceCount", 0));
        p.socketableId = row.value("socketable", std::string());
        p.label = row.value("label", std::string());
        if (!p.model.empty()) openingProps_.push_back(std::move(p));
    }
    for (const auto& row : pack["digSites"]) {
        OpeningDigSite d;
        d.id = row.value("id", std::string());
        d.yieldId = row.value("yield", std::string("res_clay"));
        d.amount = std::max(1, row.value("amount", 1));
        d.lx = (float)row.value("x", 0.0);
        d.lz = (float)row.value("z", 0.0);
        openingDigSites_.push_back(std::move(d));
    }
    for (const auto& row : pack["pathMarkers"]) {
        OpeningMarker m;
        m.id = row.value("id", std::string());
        m.lx = (float)row.value("x", 0.0);
        m.lz = (float)row.value("z", 0.0);
        openingMarkers_.push_back(std::move(m));
    }
    for (const auto& row : pack["gatherNodes"]) {
        OpeningGatherSite g;
        g.id = row.value("id", std::string());
        g.nodeId = row.value("node", std::string("res_0_0"));
        g.lx = (float)row.value("x", 0.0);
        g.lz = (float)row.value("z", 0.0);
        openingGatherSites_.push_back(std::move(g));
    }
    if (!openingGatherSites_.empty()) tutorialGatherId_ = openingGatherSites_[0].nodeId;
    for (const auto& row : pack["spawnMobs"]) {
        OpeningSpawn s;
        s.spawnId = row.value("id", std::string());
        s.mobId = row.value("mob", std::string());
        s.lx = (float)row.value("x", 0.0);
        s.lz = (float)row.value("z", 0.0);
        openingSpawns_.push_back(std::move(s));
    }
    openingAuthoredSpawns_ = openingSpawns_.size();

    if (openingMarkers_.size() < 2 || openingDigSites_.empty() || openingSpawns_.empty() ||
        openingGatherSites_.empty()) {
        error = "opening pack needs path markers, dig sites, gather nodes and mob spawns";
        return false;
    }
    openingLoaded_ = true;
    return true;
}

void GameRuntime::resetOpeningState() {
    openingActive_ = false;
    openingComplete_ = false;
    openingStateInit_ = false;
    openingRestored_ = false;
    tutorialStep_ = 0;
    tutorialKills_ = 0;
    tutorialMarkers_ = 0;
    tutorialGatherBase_ = 0;
    tutorialDugBase_ = 0;
    dialogueNpc_ = -1;
    dialogueFeedback_.clear();
    openingQuestState_ = 0;
    openingQuestKills_ = 0;
    openingQuestDigs_ = 0;
    shovelTier_ = 1;
    shovelMaxDurability_ = 100.f;
    shovelDurability_ = shovelMaxDurability_;
    digging_ = false;
    digTimer_ = 0.f;
    digSite_ = -1;
    openingMobsKilled_ = 0;
    for (auto& n : openingNpcs_) { n.talked = false; n.read = false; n.react = 0.f; n.page = 0; }
    for (auto& d : openingDigSites_) d.dug = false;
    for (auto& s : openingSpawns_) s.spawned = false;
    for (auto& p : openingProps_) p.opened = false;
    stashResources_.clear();
}

math::Vec3 GameRuntime::localToWorld(float lx, float lz, float ox, float oz, float yaw) const {
    const float c = std::cos(yaw), s = std::sin(yaw);
    return math::Vec3(ox + lx * c + lz * s, 0.f, oz - lx * s + lz * c);
}

math::Vec3 GameRuntime::openingLocalToWorld(float lx, float lz) const {
    return localToWorld(lx, lz, openingOriginX_, openingOriginZ_, openingYaw_);
}

math::Vec3 GameRuntime::snapStandable(float x, float z) const {
    if (world_.standableAt(x, z)) return math::Vec3(x, 0.f, z);
    for (float r = 1.5f; r <= 14.f; r += 1.5f) {
        for (int k = 0; k < 8; ++k) {
            const float a = (float)k * 0.785398f + r * 0.37f;
            const float nx = x + std::cos(a) * r, nz = z + std::sin(a) * r;
            if (world_.standableAt(nx, nz)) return math::Vec3(nx, 0.f, nz);
        }
    }
    return math::Vec3(x, 0.f, z);
}

bool GameRuntime::openingCanPlace(float ox, float oz, float yaw) const {
    auto ok = [&](float lx, float lz, float r) {
        const math::Vec3 w = localToWorld(lx, lz, ox, oz, yaw);
        if (!world_.standableAt(w.x, w.z)) return false;
        for (int k = 0; k < 4; ++k) {
            const float a = (float)k * 1.5707963f;
            if (!world_.standableAt(w.x + std::cos(a) * r, w.z + std::sin(a) * r)) return false;
        }
        return true;
    };
    if (!ok(0.f, 0.f, 2.5f)) return false;
    for (const auto& m : openingMarkers_)
        if (!ok(m.lx, m.lz, 1.8f)) return false;
    if (!ok(openingGateLx_, openingGateLz_, 2.5f)) return false;
    if (!ok(openingTownLx_, openingTownLz_, 5.f)) return false;
    for (const auto& n : openingNpcs_)
        if (!ok(n.lx, n.lz, 1.2f)) return false;
    for (const auto& b : openingBuildings_)
        if (!ok(b.lx, b.lz, 3.5f)) return false;
    for (const auto& d : openingDigSites_)
        if (!ok(d.lx, d.lz, 1.f)) return false;
    for (const auto& g : openingGatherSites_)
        if (!ok(g.lx, g.lz, 1.f)) return false;

    // The player must be able to walk the lantern road from the camp through
    // the gate into the town square, so sample the whole line, not just points.
    auto lineOk = [&](float ax, float az, float bx, float bz, float r) {
        const float dx = bx - ax, dz = bz - az;
        const int steps = std::max(1, (int)std::ceil(std::sqrt(dx * dx + dz * dz)));
        for (int i = 0; i <= steps; ++i) {
            const float t = (float)i / (float)steps;
            if (!ok(ax + dx * t, az + dz * t, r)) return false;
        }
        return true;
    };
    float prevX = 0.f, prevZ = 0.f;
    for (const auto& m : openingMarkers_) {
        if (!lineOk(prevX, prevZ, m.lx, m.lz, 1.0f)) return false;
        prevX = m.lx; prevZ = m.lz;
    }
    if (!lineOk(prevX, prevZ, openingGateLx_, openingGateLz_, 1.0f)) return false;
    if (!lineOk(openingGateLx_, openingGateLz_, openingTownLx_, openingTownLz_, 1.0f)) return false;
    auto nearestRoad = [&](float lx, float lz, float& ox, float& oz) {
        float best = 1e18f;
        ox = 0.f; oz = 0.f;
        auto tryP = [&](float px, float pz) {
            const float d = (px - lx) * (px - lx) + (pz - lz) * (pz - lz);
            if (d < best) { best = d; ox = px; oz = pz; }
        };
        tryP(openingGateLx_, openingGateLz_);
        tryP(openingTownLx_, openingTownLz_);
        for (const auto& m : openingMarkers_) tryP(m.lx, m.lz);
        tryP(0.f, 0.f);
    };
    // Every interactive stop and mob must be reachable on foot from the road.
    for (const auto& d : openingDigSites_) {
        float rx = 0.f, rz = 0.f;
        nearestRoad(d.lx, d.lz, rx, rz);
        if (!lineOk(rx, rz, d.lx, d.lz, 0.8f)) return false;
    }
    for (const auto& g : openingGatherSites_) {
        float rx = 0.f, rz = 0.f;
        nearestRoad(g.lx, g.lz, rx, rz);
        if (!lineOk(rx, rz, g.lx, g.lz, 0.8f)) return false;
    }
    for (const auto& s : openingSpawns_) {
        float rx = 0.f, rz = 0.f;
        nearestRoad(s.lx, s.lz, rx, rz);
        if (!lineOk(rx, rz, s.lx, s.lz, 0.6f)) return false;
    }
    for (const auto& n : openingNpcs_)
        if (!lineOk(openingTownLx_, openingTownLz_, n.lx, n.lz, 0.8f)) return false;
    for (const auto& b : openingBuildings_)
        if (!lineOk(openingTownLx_, openingTownLz_, b.lx, b.lz, 1.2f)) return false;
    return true;
}

void GameRuntime::placeOpeningZone() {
    openingOriginX_ = 0.f;
    openingOriginZ_ = 0.f;
    openingYaw_ = 0.f;
    bool placed = false;
    const float yaws[4] = { 0.f, 1.5707963f, 3.1415926f, -1.5707963f };
    if (openingCanPlace(0.f, 0.f, 0.f)) {
        placed = true;
    } else {
        for (int attempt = 0; attempt < 2 && !placed; ++attempt) {
            for (const auto& entry : world_.loadedChunks()) {
                const auto& ch = entry.second;
                if (ch.hasWater && attempt == 0) continue;
                const float cx = ((float)ch.cx + 0.5f) * world::OpenWorld::kChunkSize;
                const float cz = ((float)ch.cy + 0.5f) * world::OpenWorld::kChunkSize;
                for (int y = 0; y < 4 && !placed; ++y) {
                    if (openingCanPlace(cx, cz, yaws[y])) {
                        openingOriginX_ = cx; openingOriginZ_ = cz; openingYaw_ = yaws[y];
                        placed = true;
                    }
                }
                if (placed) break;
            }
        }
    }
    if (!placed) {
        // Last resort: anchor at the first dry chunk that can host the spawn.
        for (const auto& entry : world_.loadedChunks()) {
            const auto& ch = entry.second;
            if (ch.hasWater) continue;
            const float cx = ((float)ch.cx + 0.5f) * world::OpenWorld::kChunkSize;
            const float cz = ((float)ch.cy + 0.5f) * world::OpenWorld::kChunkSize;
            const math::Vec3 sp = snapStandable(cx, cz);
            openingOriginX_ = sp.x; openingOriginZ_ = sp.z;
            break;
        }
    }

    auto worldAt = [&](float lx, float lz) {
        const math::Vec3 p = snapStandable(localToWorld(lx, lz, openingOriginX_, openingOriginZ_, openingYaw_).x,
                                           localToWorld(lx, lz, openingOriginX_, openingOriginZ_, openingYaw_).z);
        return math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z);
    };
    openingSpawn_ = worldAt(0.f, 0.f);
    openingGate_ = worldAt(openingGateLx_, openingGateLz_);
    openingTown_ = worldAt(openingTownLx_, openingTownLz_);
    for (auto& n : openingNpcs_) n.pos = worldAt(n.lx, n.lz);
    for (auto& b : openingBuildings_) b.pos = worldAt(b.lx, b.lz);
    for (auto& p : openingProps_) p.pos = worldAt(p.lx, p.lz);
    for (auto& d : openingDigSites_) d.pos = worldAt(d.lx, d.lz);
    for (auto& m : openingMarkers_) m.pos = worldAt(m.lx, m.lz);
    // Considered a failure if the projected town is somehow not dry: nudge.
    populateOpeningEntities();
}

void GameRuntime::spawnOpeningMob(const OpeningMobDef& def, const math::Vec3& pos, const std::string& spawnId) {
    Enemy en;
    en.arch = 0;
    en.e.typeId = "mob:" + def.id;
    en.modelId = "mob:" + def.model;
    en.openingMob = true;
    en.e.position = math::Vec3(pos.x, world_.heightAt(pos.x, pos.z), pos.z);
    en.e.stats.maxHp = def.hp;
    en.e.stats.hp = def.hp;
    en.e.stats.dmg = def.dmg;
    en.e.stats.speed = def.speed;
    en.e.stats.aggroRange = 13.f;
    en.e.stats.attackRange = 2.2f;
    en.e.stats.attackCd = 1.3f;
    en.e.stats.fireRate = 1.0f;
    en.e.stats.state = combat::AIState::Idle;
    en.e.fireTimer = rng_.rangeF(0.4f, 1.2f);
    en.e.targetDir = math::Vec3(0.f, 0.f, 1.f);
    en.xp = def.xp;
    en.goldMin = def.goldMin;
    en.goldMax = def.goldMax;
    en.modelScale = std::max(0.5f, def.size);
    (void)spawnId;
    enemies_.push_back(std::move(en));
}

void GameRuntime::populateOpeningEntities() {
    enemies_.clear();
    gatherSpots_.clear();
    gatherSiteIndices_.clear();
    gatherSiteKey_ = -1;

    const auto& allNodes = gathering::nodes();
    for (const auto& g : openingGatherSites_) {
        int nodeIndex = -1;
        for (int i = 0; i < (int)allNodes.size(); ++i) {
            if (allNodes[(size_t)i].id == g.nodeId) { nodeIndex = i; break; }
        }
        if (nodeIndex < 0) continue;
        const math::Vec3 raw = openingLocalToWorld(g.lx, g.lz);
        const math::Vec3 p = snapStandable(raw.x, raw.z);
        gatherSpots_.push_back(math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z));
        gatherSiteIndices_.push_back(nodeIndex);
    }

    for (size_t i = 0; i < openingSpawns_.size(); ++i) {
        OpeningSpawn& s = openingSpawns_[i];
        int defIndex = -1;
        for (int d = 0; d < (int)openingMobDefs_.size(); ++d)
            if (openingMobDefs_[(size_t)d].id == s.mobId) { defIndex = d; break; }
        if (defIndex < 0) continue;
        if (!s.wild) {
            const math::Vec3 raw = openingLocalToWorld(s.lx, s.lz);
            const math::Vec3 p = snapStandable(raw.x, raw.z);
            s.pos = math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z);
        }
        s.mobDef = defIndex;
        s.spawned = true;
        s.respawn = 0.f;
        spawnOpeningMob(openingMobDefs_[(size_t)defIndex], s.pos, s.spawnId);
        enemies_.back().openingSpawn = (int)i;
    }
}

void GameRuntime::populateOpeningWilds() {
    if (!openWorldMode_ || openingMobDefs_.empty()) return;
    auto unitOf = [](uint64_t v) {
        return (float)((weatherMix(v) >> 11) * (1.0 / 9007199254740992.0));
    };
    int live = 0;
    for (const auto& en : enemies_) {
        if (en.openingMob && en.e.stats.hp > 0.f &&
            en.e.stats.state != combat::AIState::Dead) ++live;
    }
    const int cap = 110;
    for (const auto& entry : world_.loadedChunks()) {
        const world::WorldChunk& ch = entry.second;
        if (!openingWildChunks_.insert({ ch.cx, ch.cy }).second) continue;
        if (ch.hasWater) continue;
        const float cx = ((float)ch.cx + 0.5f) * world::OpenWorld::kChunkSize;
        const float cz = ((float)ch.cy + 0.5f) * world::OpenWorld::kChunkSize;
        const float dsx = cx - openingSpawn_.x, dsz = cz - openingSpawn_.z;
        const float dtx = cx - openingTown_.x, dtz = cz - openingTown_.z;
        // The authored camp -> road -> Oakhaven zone keeps its own spawn
        // list; the wider streamed world gets roaming packs in every chunk.
        if (dsx * dsx + dsz * dsz < 52.f * 52.f) continue;
        if (dtx * dtx + dtz * dtz < 52.f * 52.f) continue;
        if (openingSpawns_.size() >= 360) continue;
        const uint64_t h = campaignSeed_ ^
            ((uint64_t)(uint32_t)ch.cx * 0x9E3779B97F4A7C15ULL) ^
            ((uint64_t)(uint32_t)ch.cy * 0xC2B2AE3D27D4EB4FULL);
        const int count = 2 + (int)(h % 3u);   // two to four mobs per wild chunk
        const float distFromCamp = std::sqrt(dsx * dsx + dsz * dsz);
        for (int e = 0; e < count && live < cap; ++e) {
            const uint64_t eh = weatherMix(h + (uint64_t)e * 0x9E3779B1u);
            const float x = ((float)ch.cx + 0.08f + 0.84f * unitOf(eh)) *
                            world::OpenWorld::kChunkSize;
            const float z = ((float)ch.cy + 0.08f + 0.84f * unitOf(eh >> 17)) *
                            world::OpenWorld::kChunkSize;
            if (!world_.standableAt(x, z)) continue;
            int defIndex = 0;
            std::vector<int> pool;
            for (int d = 0; d < (int)openingMobDefs_.size(); ++d) {
                const OpeningMobDef& def = openingMobDefs_[(size_t)d];
                if (def.id == "boar" || def.id == "scavenger") pool.push_back(d);
                if (distFromCamp > 90.f && def.id != "boar" && def.id != "scavenger")
                    pool.push_back(d);
            }
            if (!pool.empty()) defIndex = pool[(size_t)(((eh >> 33) % 10u) % pool.size())];
            OpeningSpawn s;
            s.spawnId = "wild_" + std::to_string(ch.cx) + "_" + std::to_string(ch.cy) +
                        "_" + std::to_string(e);
            s.mobId = openingMobDefs_[(size_t)defIndex].id;
            s.pos = math::Vec3(x, world_.heightAt(x, z), z);
            s.wild = true;
            s.mobDef = defIndex;
            s.spawned = true;
            openingSpawns_.push_back(std::move(s));
            const size_t idx = openingSpawns_.size() - 1;
            spawnOpeningMob(openingMobDefs_[(size_t)defIndex], openingSpawns_[idx].pos,
                            openingSpawns_[idx].spawnId);
            enemies_.back().openingSpawn = (int)idx;
            ++live;
        }
    }
}

void GameRuntime::enterOpening() {
    if (!bootDone_ || !openingLoaded_) return;
    if (!openingStateInit_) {
        if (!openingRestored_) {
            resetOpeningState();
        } else if (openingComplete_) {
            tutorialStep_ = (int)openingSteps_.size();
        }
        openingStateInit_ = true;
    }
    openWorldMode_ = true;
    hasNavGoal_ = false;
    navPath_.clear();
    enemies_.clear();
    boss_.reset();
    bossIndex_ = -1;
    chestProps_.clear();
    portal_.alive = false;
    spireExit_.alive = false;
    pickups_.clear();
    effects_.clear();
    playerProj_.clear();
    enemyProj_.clear();
    worldSpawnedChunks_.clear();
    openingWildChunks_.clear();
    if (openingSpawns_.size() > openingAuthoredSpawns_)
        openingSpawns_.resize(openingAuthoredSpawns_);
    worldPois_.clear();
    gathering_.dismiss();
    world_.update(0.f, 0.f);
    worldRevision_ = world_.streamRevision();
    placeOpeningZone();
    rebuildWorldGeometry();
    player_.setPosition(openingSpawn_);
    camera_ = player::GameCamera();
    heroAnimInit_ = false;
    followCamera(1.f, true);
    openingActive_ = true;
    openingStateInit_ = true;
    populateOpeningWilds();
    if (openingComplete_) {
        tutorialStep_ = (int)openingSteps_.size();
    } else {
        if (tutorialStep_ < 0) tutorialStep_ = 0;
        if (tutorialStep_ > (int)openingSteps_.size()) tutorialStep_ = (int)openingSteps_.size();
        beginTutorialStep();
    }
    toast(DI_EVENT_INFO, "%s — %s", zoneName_.c_str(), townName_.c_str());
    saveDirtyTimer_ = 6.f;
}

void GameRuntime::beginTutorialStep() {
    tutorialKills_ = 0;
    tutorialMarkers_ = 0;
    if (tutorialStep_ < 0 || tutorialStep_ >= (int)openingSteps_.size()) return;
    const OpeningStep& s = openingSteps_[(size_t)tutorialStep_];
    const math::Vec3 pp = player_.position();
    tutorialMoveStartX_ = pp.x;
    tutorialMoveStartZ_ = pp.z;
    tutorialGatherBase_ = resourceCount(tutorialGatherId_);
    int dug = 0;
    for (const auto& d : openingDigSites_) if (d.dug) ++dug;
    tutorialDugBase_ = dug;
    toast(DI_EVENT_QUEST, "%s", s.objective.c_str());
}

void GameRuntime::advanceTutorialStep() {
    const int n = (int)openingSteps_.size();
    if (tutorialStep_ < n) {
        toast(DI_EVENT_QUEST, "Done: %s", openingSteps_[(size_t)tutorialStep_].title.c_str());
        postSound(audio::Sound::QuestAccept, player_.position(), 0.55f, 1.1f);
    }
    ++tutorialStep_;
    if (tutorialStep_ >= n) {
        tutorialStep_ = n;
        openingComplete_ = true;
        awardXp(40);
        toast(DI_EVENT_QUEST, "Tutorial complete — all abilities unlocked. %s welcomes you.", townName_.c_str());
        postSound(audio::Sound::LevelUp, player_.position(), 0.6f, 1.f);
    } else {
        beginTutorialStep();
    }
    saveDirtyTimer_ = 8.f;
}

void GameRuntime::onOpeningMobKilled(const Enemy& en) {
    ++openingMobsKilled_;
    if (en.openingSpawn >= 0 && en.openingSpawn < (int)openingSpawns_.size()) {
        OpeningSpawn& s = openingSpawns_[(size_t)en.openingSpawn];
        s.spawned = false;
        // Timed respawn keeps every camp, road and wild spawn populated.
        s.respawn = s.wild ? 24.f : (26.f + (float)((en.openingSpawn * 7) % 13));
    }
    if (openingQuestState_ == 1)
        openingQuestKills_ = std::min(openingQuestKillTarget_, openingQuestKills_ + 1);
    if (!openingComplete_ && tutorialStep_ < (int)openingSteps_.size() &&
        openingSteps_[(size_t)tutorialStep_].id == "fight") {
        ++tutorialKills_;
        if (tutorialKills_ >= 1) advanceTutorialStep();
    }
}

void GameRuntime::startDig(int siteIndex) {
    if (siteIndex < 0 || siteIndex >= (int)openingDigSites_.size()) return;
    const OpeningDigSite& site = openingDigSites_[(size_t)siteIndex];
    if (site.dug || digging_) return;
    digging_ = true;
    digTimer_ = 0.f;
    digSite_ = siteIndex;
    postSound(audio::Sound::Swing, site.pos, 0.7f, 0.9f);
}

void GameRuntime::finishDig() {
    const int index = digSite_;
    digging_ = false;
    digTimer_ = 0.f;
    digSite_ = -1;
    if (index < 0 || index >= (int)openingDigSites_.size()) return;
    OpeningDigSite& site = openingDigSites_[(size_t)index];
    if (site.dug) return;
    site.dug = true;
    gathering_.grantResource(site.yieldId, site.amount);
    shovelDurability_ = std::max(0.f, shovelDurability_ - 4.f);
    toast(DI_EVENT_LOOT, "Dug up %d %s", site.amount, resourceDisplayName(site.yieldId).c_str());
    postSound(audio::Sound::ItemPickup, site.pos, 0.8f, 0.95f);
    if (openingQuestState_ == 1)
        openingQuestDigs_ = std::min(openingQuestDigTarget_, openingQuestDigs_ + 1);
    // A puff of soil marks the finished dig.
    for (int i = 0; i < 6; ++i) {
        const float a = (float)i * 1.047f;
        Effect fx;
        fx.pos = math::Vec3(site.pos.x + std::cos(a) * 0.35f, site.pos.y + 0.30f,
                            site.pos.z + std::sin(a) * 0.35f);
        fx.age = 0.f;
        fx.dur = 0.6f;
        fx.size0 = 0.10f;
        fx.size1 = 0.40f;
        fx.rgba = rgb(132, 100, 68);
        fx.mesh = DI_MESH_SPHERE;
        fx.additive = false;
        effects_.push_back(fx);
    }
    saveDirtyTimer_ = 8.f;
}

float GameRuntime::digDuration() const {
    return std::max(0.7f, digDurationBase_ - 0.35f * (float)(std::max(1, shovelTier_) - 1));
}

float GameRuntime::digProgress() const {
    if (digging_) return std::max(0.f, std::min(1.f, digTimer_ / std::max(0.1f, digDuration())));
    if (digSite_ >= 0 && digSite_ < (int)openingDigSites_.size() && openingDigSites_[(size_t)digSite_].dug)
        return 1.f;
    return 0.f;
}

int GameRuntime::resourceCount(const std::string& id) const {
    return gathering_.resourceCount(id);
}

bool GameRuntime::consumeResource(const std::string& id, int count) {
    if (count <= 0) return true;
    auto& pack = gathering_.resourcesRef();
    for (auto& entry : pack) {
        if (entry.first != id) continue;
        if (entry.second < count) return false;
        entry.second -= count;
        if (entry.second <= 0) {
            pack.erase(std::remove_if(pack.begin(), pack.end(),
                                      [](const std::pair<std::string, int>& e) { return e.second <= 0; }),
                       pack.end());
        }
        return true;
    }
    return false;
}

void GameRuntime::updateOpening(float dt) {
    if (!openingActive_) return;
    openingMarkerPhase_ += dt;
    for (auto& npc : openingNpcs_)
        if (npc.react > 0.f) npc.react = std::max(0.f, npc.react - dt);
    if (digging_ && digSite_ >= 0) {
        digTimer_ += dt;
        if (digTimer_ >= digDuration()) finishDig();
    }
    // Respawning wildlife runs all through the opening, including after the
    // tutorial, so the world never empties out.
    for (size_t i = 0; i < openingSpawns_.size(); ++i) {
        OpeningSpawn& s = openingSpawns_[i];
        if (s.respawn <= 0.f) continue;
        s.respawn -= dt;
        if (s.respawn > 0.f) continue;
        bool alive = false;
        for (const auto& en : enemies_) {
            if (en.openingSpawn == (int)i && en.e.stats.hp > 0.f &&
                en.e.stats.state != combat::AIState::Dead) { alive = true; break; }
        }
        if (alive) { s.respawn = 0.f; continue; }
        if (s.wild && distXZ(player_.position(), s.pos) > 150.f) { s.respawn = 5.f; continue; }
        if (s.mobDef < 0 || s.mobDef >= (int)openingMobDefs_.size()) { s.respawn = 0.f; continue; }
        spawnOpeningMob(openingMobDefs_[(size_t)s.mobDef], s.pos, s.spawnId);
        enemies_.back().openingSpawn = (int)i;
        s.spawned = true;
        s.respawn = 0.f;
    }
    if (openingComplete_) return;
    if (tutorialStep_ < 0 || tutorialStep_ >= (int)openingSteps_.size()) return;
    const std::string& id = openingSteps_[(size_t)tutorialStep_].id;
    const math::Vec3 pp = player_.position();
    if (id == "move") {
        const float dx = pp.x - tutorialMoveStartX_, dz = pp.z - tutorialMoveStartZ_;
        if (dx * dx + dz * dz >= openingMoveDistance_ * openingMoveDistance_) advanceTutorialStep();
    } else if (id == "gather") {
        if (resourceCount(tutorialGatherId_) > tutorialGatherBase_) advanceTutorialStep();
    } else if (id == "dig") {
        int dug = 0;
        for (const auto& d : openingDigSites_) if (d.dug) ++dug;
        if (dug > tutorialDugBase_) advanceTutorialStep();
    } else if (id == "path") {
        if (tutorialMarkers_ < (int)openingMarkers_.size()) {
            const math::Vec3& m = openingMarkers_[(size_t)tutorialMarkers_].pos;
            if (distXZ(pp, m) < openingPathRadius_) {
                ++tutorialMarkers_;
                postSound(audio::Sound::ItemPickup, m, 0.5f, 1.25f);
                if (tutorialMarkers_ >= (int)openingMarkers_.size())
                    toast(DI_EVENT_INFO, "The town gate is just ahead.");
            }
        } else if (distXZ(pp, openingGate_) < openingGateRadius_) {
            advanceTutorialStep();
        }
    } else if (id == "town") {
        int talked = 0;
        for (const auto& n : openingNpcs_) if (n.talked) ++talked;
        if (talked >= (int)openingNpcs_.size()) advanceTutorialStep();
    }
}

std::string GameRuntime::openingObjectiveText() const {
    if (!openingActive_) return std::string();
    if (openingComplete_ || tutorialStep_ >= (int)openingSteps_.size()) return std::string();
    const OpeningStep& s = openingSteps_[(size_t)tutorialStep_];
    std::string out = s.objective;
    if (s.id == "fight" && openingSteps_[(size_t)tutorialStep_].id == "fight") {
        int alive = 0;
        for (const auto& e : enemies_) if (e.openingMob && e.corpseTimer <= 0.f && e.e.stats.hp > 0.f) ++alive;
        out += " (" + std::to_string(std::max(0, alive)) + " near)";
    } else if (s.id == "town") {
        int talked = 0;
        for (const auto& n : openingNpcs_) if (n.talked) ++talked;
        out += " (" + std::to_string(talked) + "/" + std::to_string((int)openingNpcs_.size()) + ")";
    } else if (s.id == "path") {
        out += " (" + std::to_string(std::min(tutorialMarkers_, (int)openingMarkers_.size())) + "/" +
               std::to_string((int)openingMarkers_.size()) + ")";
    } else if (s.id == "gather") {
        out += " (" + std::to_string(std::max(0, resourceCount(tutorialGatherId_) - tutorialGatherBase_)) + "/1)";
    } else if (s.id == "dig") {
        int dug = 0;
        for (const auto& d : openingDigSites_) if (d.dug) ++dug;
        out += " (" + std::to_string(std::max(0, dug - tutorialDugBase_)) + "/1)";
    }
    return out;
}

void GameRuntime::openDialogue(int npcIndex) {
    if (npcIndex == -2) {
        // Sentinel for the Oakhaven stash prop (no NPC record).
        dialogueNpc_ = -2;
        dialogueFeedback_.clear();
        postSound(audio::Sound::DoorOpen, player_.position(), 0.5f, 1.15f);
        return;
    }
    if (npcIndex < 0 || npcIndex >= (int)openingNpcs_.size()) return;
    dialogueNpc_ = npcIndex;
    dialogueFeedback_.clear();
    OpeningNpc& npc = openingNpcs_[(size_t)npcIndex];
    npc.talked = true;
    npc.react = 1.0f;
    if (npc.role == "lore") npc.page = 0;
    postSound(audio::Sound::DoorOpen, npc.pos, 0.6f, 1.2f);
    for (auto& other : openingNpcs_)
        if (&other != &npc && other.react < 0.4f) other.react = 0.f;
    saveDirtyTimer_ = 10.f;
}

void GameRuntime::dialogueClose() {
    if (dialogueNpc_ < 0) return;
    dialogueNpc_ = -1;
    dialogueFeedback_.clear();
    postSound(audio::Sound::ItemPickup, player_.position(), 0.35f, 0.8f);
}

bool GameRuntime::dialogueNext() {
    if (dialogueNpc_ < 0) return false;
    if (dialogueNpc_ == -2) return false;
    OpeningNpc& npc = openingNpcs_[(size_t)dialogueNpc_];
    npc.page = (npc.page + 1) % std::max<size_t>(1, npc.lines.size());
    dialogueFeedback_.clear();
    npc.react = std::max(npc.react, 0.6f);
    return true;
}

std::string GameRuntime::dialogueTextLine() const {
    if (dialogueNpc_ == -2) {
        int stored = 0;
        for (const auto& e : stashResources_) stored += e.second;
        std::string text = "Safe storage by the Oakhaven well. Stored: " +
            std::to_string(stored) + " materials. In your pack: " +
            std::to_string(gathering_.totalResourceUnits()) +
            " materials. Tools and gear stay with you.";
        if (!dialogueFeedback_.empty()) { text += "\n"; text += dialogueFeedback_; }
        return text;
    }
    if (dialogueNpc_ < 0) return std::string();
    const OpeningNpc& npc = openingNpcs_[(size_t)dialogueNpc_];
    std::string text = npc.lines.empty() ? std::string() : npc.lines[(size_t)npc.page % npc.lines.size()];
    if (!dialogueFeedback_.empty()) {
        if (!text.empty()) text += "\n";
        text += dialogueFeedback_;
    }
    return text;
}

std::vector<std::string> GameRuntime::dialogueOptionsFor(int npcIndex) const {
    std::vector<std::string> out;
    if (npcIndex == -2) {
        out.push_back("Store all materials");
        out.push_back("Withdraw stored materials");
        out.push_back("Goodbye");
        return out;
    }
    if (npcIndex < 0 || npcIndex >= (int)openingNpcs_.size()) return out;
    const OpeningNpc& npc = openingNpcs_[(size_t)npcIndex];
    char buf[128];
    if (npc.role == "vendor") {
        std::snprintf(buf, sizeof(buf), "Buy Health Potion (%d gold)", (int)npc.potionPrice);
        out.push_back(buf);
        out.push_back("Sell gathered resources");
        out.push_back("Goodbye");
    } else if (npc.role == "questgiver") {
        if (openingQuestState_ == 0) {
            out.push_back("Accept: " + openingQuestTitle_);
        } else if (openingQuestState_ == 1) {
            if (openingQuestKills_ >= openingQuestKillTarget_ && openingQuestDigs_ >= openingQuestDigTarget_)
                out.push_back("Turn in: " + openingQuestTitle_);
            else
                out.push_back("Keep hunting (" + std::to_string(openingQuestKills_) + "/" +
                              std::to_string(openingQuestKillTarget_) + " beasts, " +
                              std::to_string(openingQuestDigs_) + "/" +
                              std::to_string(openingQuestDigTarget_) + " soil)");
        } else {
            out.push_back("Oakhaven is in your debt");
        }
        out.push_back("Ask about Oakhaven");
        out.push_back("Goodbye");
    } else if (npc.role == "crafter") {
        // Up to six recipes plus the socketing service and Goodbye fit the
        // eight-option dialogue panel.
        const int shown = std::min(6, (int)npc.recipes.size());
        for (int i = 0; i < shown; ++i) {
            const OpeningRecipe& rec = npc.recipes[(size_t)i];
            std::string line = "Craft " + rec.itemName;
            const std::string summary = recipeSummary(rec);
            if (!summary.empty()) line += " (" + summary + ")";
            out.push_back(line);
        }
        (void)buf;
        out.push_back("Socket gem into weapon");
        out.push_back("Goodbye");
    } else if (npc.role == "mechanic") {
        std::snprintf(buf, sizeof(buf), "Reinforce shovel (%d %s, %d gold)",
                      npc.woodCount, resourceDisplayName(npc.woodId).c_str(), (int)npc.reinforceGold);
        out.push_back(buf);
        std::snprintf(buf, sizeof(buf), "Repair shovel (%d gold)", (int)npc.repairGold);
        out.push_back(buf);
        out.push_back("Goodbye");
    } else if (npc.role == "lore") {
        out.push_back("Read the next chronicle");
        out.push_back("Goodbye");
    } else {
        out.push_back("Goodbye");
    }
    return out;
}

int GameRuntime::dialogueOptionCount() const {
    if (dialogueNpc_ == -1) return 0;
    return (int)dialogueOptionsFor(dialogueNpc_).size();
}

std::string GameRuntime::dialogueOption(int index) const {
    if (dialogueNpc_ == -1) return std::string();
    const auto opts = dialogueOptionsFor(dialogueNpc_);
    if (index < 0 || index >= (int)opts.size()) return std::string();
    return opts[(size_t)index];
}

bool GameRuntime::dialogueUse(int option) {
    if (dialogueNpc_ == -1) return false;
    if (dialogueNpc_ == -2) {
        if (option == 0) {
            auto& pack = gathering_.resourcesRef();
            int moved = 0;
            for (const auto& e : pack) {
                if (e.second <= 0) continue;
                bool found = false;
                for (auto& s : stashResources_) {
                    if (s.first == e.first) { s.second += e.second; found = true; break; }
                }
                if (!found) stashResources_.push_back({e.first, e.second});
                moved += e.second;
            }
            pack.clear();
            if (moved > 0) {
                dialogueFeedback_ = "Stored " + std::to_string(moved) + " materials in the town stash.";
                postSound(audio::Sound::ItemPickup, player_.position(), 0.7f, 1.f);
                toast(DI_EVENT_INFO, "Stored %d materials in Oakhaven stash", moved);
            } else {
                dialogueFeedback_ = "Your pack has no materials to store.";
                postSound(audio::Sound::CraftFail, player_.position(), 0.5f, 1.f);
            }
            saveDirtyTimer_ = 8.f;
            return true;
        }
        if (option == 1) {
            int moved = 0;
            auto& pack = gathering_.resourcesRef();
            for (const auto& s : stashResources_) {
                if (s.second <= 0) continue;
                bool found = false;
                for (auto& e : pack) {
                    if (e.first == s.first) { e.second += s.second; found = true; break; }
                }
                if (!found) pack.push_back({s.first, s.second});
                moved += s.second;
            }
            stashResources_.clear();
            if (moved > 0) {
                dialogueFeedback_ = "Withdrew " + std::to_string(moved) + " materials from the stash.";
                postSound(audio::Sound::ItemPickup, player_.position(), 0.7f, 1.05f);
                toast(DI_EVENT_INFO, "Withdrew %d materials from Oakhaven stash", moved);
            } else {
                dialogueFeedback_ = "The stash is empty.";
                postSound(audio::Sound::CraftFail, player_.position(), 0.5f, 1.f);
            }
            saveDirtyTimer_ = 8.f;
            return true;
        }
        dialogueClose();
        return true;
    }
    const int npcIndex = dialogueNpc_;
    OpeningNpc& npc = openingNpcs_[(size_t)npcIndex];
    const int optionCount = (int)dialogueOptionsFor(npcIndex).size();
    if (option < 0 || option >= optionCount) return false;
    npc.react = 1.0f;
    saveDirtyTimer_ = 10.f;
    auto buySound = [&](audio::Sound s) { postSound(s, npc.pos, 0.8f, 1.f); };

    if (npc.role == "vendor") {
        if (option == 0) {
            const int price = std::max(1, (int)npc.potionPrice);
            if (gold_ < price) {
                dialogueFeedback_ = "Not enough gold. Come back with more.";
                buySound(audio::Sound::CraftFail);
                return true;
            }
            gold_ -= price;
            potions_ = std::min(9, potions_ + 1);
            dialogueFeedback_ = "Bought a Health Potion. Drink it from your belt when hurt.";
            toast(DI_EVENT_LOOT, "Bought a Health Potion (-%d gold)", price);
            buySound(audio::Sound::BuyItem);
        } else if (option == 1) {
            if (gathering_.totalResourceUnits() <= 0) {
                dialogueFeedback_ = "Your pack has nothing I can sell. Gather timber first.";
                buySound(audio::Sound::CraftFail);
                return true;
            }
            const int gold = gatherSellResources();
            dialogueFeedback_ = "Sold your gathered resources for " + std::to_string(gold) + " gold.";
            buySound(audio::Sound::SellItem);
        } else {
            dialogueClose();
        }
        return true;
    }

    if (npc.role == "questgiver") {
        if (option == 0) {
            if (openingQuestState_ == 0) {
                openingQuestState_ = 1;
                openingQuestKills_ = 0;
                openingQuestDigs_ = 0;
                dialogueFeedback_ = openingQuestAccept_;
                toast(DI_EVENT_QUEST, "Quest accepted: %s", openingQuestTitle_.c_str());
                buySound(audio::Sound::QuestAccept);
            } else if (openingQuestState_ == 1) {
                if (openingQuestKills_ >= openingQuestKillTarget_ &&
                    openingQuestDigs_ >= openingQuestDigTarget_) {
                    openingQuestState_ = 2;
                    gold_ += (int)openingQuestRewardGold_;
                    awardXp(openingQuestRewardXp_);
                    dialogueFeedback_ = openingQuestDone_ + " (+40 gold, +60 XP)";
                    toast(DI_EVENT_QUEST, "Quest complete: %s", openingQuestTitle_.c_str());
                    buySound(audio::Sound::QuestComplete);
                } else {
                    dialogueFeedback_ = "Not yet. Beasts " + std::to_string(openingQuestKills_) + "/" +
                                        std::to_string(openingQuestKillTarget_) + ", soil " +
                                        std::to_string(openingQuestDigs_) + "/" +
                                        std::to_string(openingQuestDigTarget_) + ".";
                    buySound(audio::Sound::CraftFail);
                }
            } else {
                dialogueFeedback_ = "Oakhaven stands thanks to you. The road north is open now.";
                buySound(audio::Sound::UIClick);
            }
        } else if (option == 1) {
            npc.page = (npc.page + 1) % std::max<size_t>(1, npc.lines.size());
            dialogueFeedback_.clear();
            buySound(audio::Sound::CraftFail);
        } else {
            dialogueClose();
        }
        return true;
    }

    if (npc.role == "crafter") {
        const int shown = std::min(6, (int)npc.recipes.size());
        if (option >= 0 && option < shown) {
            const OpeningRecipe& rec = npc.recipes[(size_t)option];
            std::string missing;
            for (const auto& c : rec.cost) {
                if (resourceCount(c.first) >= c.second) continue;
                if (!missing.empty()) missing += " and ";
                missing += std::to_string(c.second) + " " + resourceDisplayName(c.first);
            }
            if (!missing.empty()) {
                dialogueFeedback_ = "I need " + missing + " to craft " + rec.itemName +
                                    ". Gather them first.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            if (gold_ < rec.gold) {
                dialogueFeedback_ = "I need " + std::to_string(rec.gold) + " gold for " +
                                    rec.itemName + ".";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            if (rec.kind == "tool") {
                const int ti = gathering::toolIndexOf(rec.itemBase);
                if (ti < 0) {
                    dialogueFeedback_ = "That tool is not in my catalogue.";
                    postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                    return true;
                }
                if (gathering_.toolOwned(ti)) {
                    dialogueFeedback_ = "You already own the " + rec.itemName + ".";
                    postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                    return true;
                }
                for (const auto& c : rec.cost) consumeResource(c.first, c.second);
                gold_ -= rec.gold;
                gathering_.grantTool(ti);
                refreshGearBonuses();
                buildLoadout();
                dialogueFeedback_ = "Crafted the " + rec.itemName + " and fitted it for you.";
                toast(DI_EVENT_LOOT, "Crafted %s", rec.itemName.c_str());
                postSound(audio::Sound::CraftSuccess, npc.pos, 0.9f, 1.f);
                return true;
            }
            if ((int)inventory_.size() >= DI_MAX_INVENTORY) {
                dialogueFeedback_ = "Your pack is full. Make room and come back.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            for (const auto& c : rec.cost) consumeResource(c.first, c.second);
            gold_ -= rec.gold;
            loot::Item item;
            item.baseId = rec.itemBase;
            item.name = rec.itemName;
            item.kind = rec.kind;
            item.slot = rec.slot;
            if (item.slot.empty()) {
                item.slot = item.kind == "weapon" ? "weapon"
                         : item.kind == "armor" ? "chest"
                         : item.kind == "trinket" ? "amulet" : "socket";
            }
            item.rarity = (loot::Rarity)std::max(0, std::min(5, rec.rarity));
            item.ilvl = std::max(2, level_);
            item.damage = item.kind == "weapon" ? std::max(1.f, rec.damage) : rec.damage;
            item.defense = rec.defense;
            item.sockets.assign((size_t)std::max(0, std::min(4, rec.sockets)), "");
            item.socketCount = (int)item.sockets.size();
            item.affixes = rec.affixes;
            item.uid = "crafted_" + rec.id + "_" + std::to_string((int)inventory_.size()) +
                       "_" + std::to_string(openingMobsKilled_) + "_" +
                       std::to_string((int)gold_);
            // Crafted socketables carry the live name from the item pack.
            if (item.kind == "gem") {
                if (const loot::GemDef* gem = loot::findGem(rec.itemBase)) item.name = gem->name;
            } else if (item.kind == "rune") {
                if (const loot::RuneDef* rune = loot::findRune(rec.itemBase)) item.name = rune->name;
            }
            const std::string made = item.name;
            inventory_.push_back(std::move(item));
            buildLoadout();
            dialogueFeedback_ = "Crafted " + made + ". Check your pack and equip it.";
            toast(DI_EVENT_LOOT, "Crafted %s", made.c_str());
            postSound(audio::Sound::CraftSuccess, npc.pos, 0.9f, 1.f);
        } else if (option == shown) {
            // Socketing service: put the first loose gem/rune into the
            // equipped weapon's first empty socket, using the normal path.
            if (equippedIdx_ < 0 || equippedIdx_ >= (int)inventory_.size() ||
                inventory_[(size_t)equippedIdx_].kind != "weapon") {
                dialogueFeedback_ = "Equip a weapon first, then I will set a gem in it.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            int slot = -1;
            for (int i = 0; i < (int)inventory_[(size_t)equippedIdx_].sockets.size(); ++i) {
                if (inventory_[(size_t)equippedIdx_].sockets[(size_t)i].empty()) { slot = i; break; }
            }
            if (slot < 0) {
                dialogueFeedback_ = inventory_[(size_t)equippedIdx_].name + " has no empty socket.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            int gemIdx = -1;
            for (int i = 0; i < (int)inventory_.size(); ++i) {
                if (i == equippedIdx_) continue;
                const loot::Item& it = inventory_[(size_t)i];
                if (it.kind == "gem" || it.kind == "rune") { gemIdx = i; break; }
            }
            if (gemIdx < 0) {
                dialogueFeedback_ = "No loose gem or rune in your pack. Loot one or cut one here.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            const std::string gemName = inventory_[(size_t)gemIdx].name;
            const std::string wpnName = inventory_[(size_t)equippedIdx_].name;
            if (socketGem(equippedIdx_, slot, gemIdx)) {
                dialogueFeedback_ = "Set " + gemName + " into " + wpnName + ". Its power is live.";
            } else {
                dialogueFeedback_ = "That gem will not fit that socket.";
            }
            saveDirtyTimer_ = 10.f;
        } else {
            dialogueClose();
        }
        return true;
    }

    if (npc.role == "mechanic") {
        if (option == 0) {
            const int cost = std::max(0, (int)npc.reinforceGold);
            if (shovelTier_ >= npc.reinforceTier) {
                dialogueFeedback_ = "Your shovel already has the steel edge. Good iron.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            if (gold_ < cost || resourceCount(npc.woodId) < npc.woodCount) {
                dialogueFeedback_ = "I need " + std::to_string(npc.woodCount) + " " +
                                    resourceDisplayName(npc.woodId) + " and " + std::to_string(cost) +
                                    " gold for a steel edge.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            consumeResource(npc.woodId, npc.woodCount);
            gold_ -= cost;
            shovelTier_ = npc.reinforceTier;
            shovelMaxDurability_ = 160.f;
            shovelDurability_ = shovelMaxDurability_;
            dialogueFeedback_ = "Reinforced your shovel. It digs faster and bites harder.";
            toast(DI_EVENT_LOOT, "Shovel reinforced to tier %d", shovelTier_);
            postSound(audio::Sound::CraftSuccess, npc.pos, 0.9f, 0.95f);
        } else if (option == 1) {
            const int cost = std::max(0, (int)npc.repairGold);
            if (shovelDurability_ >= shovelMaxDurability_) {
                dialogueFeedback_ = "Your shovel is in good shape. No repairs needed.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            if (gold_ < cost) {
                dialogueFeedback_ = "Repairs cost " + std::to_string(cost) + " gold.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.8f, 1.f);
                return true;
            }
            gold_ -= cost;
            shovelDurability_ = shovelMaxDurability_;
            dialogueFeedback_ = "Shovel repaired to full strength.";
            postSound(audio::Sound::CraftSuccess, npc.pos, 0.8f, 1.05f);
        } else {
            dialogueClose();
        }
        return true;
    }

    if (npc.role == "lore") {
        if (option == 0) {
            npc.page = (npc.page + 1) % std::max<size_t>(1, npc.lines.size());
            if (!npc.read) {
                npc.read = true;
                awardXp(10);
                dialogueFeedback_ = "Chronicle recorded (+10 XP).";
                postSound(audio::Sound::SkillLearn, npc.pos, 0.6f, 1.1f);
            } else {
                dialogueFeedback_ = "You re-read the chronicle.";
                postSound(audio::Sound::CraftFail, npc.pos, 0.5f, 1.f);
            }
        } else {
            dialogueClose();
        }
        return true;
    }

    dialogueClose();
    return true;
}

// -- Opening read-only queries / dev seams --------------------------------
std::string GameRuntime::openingNpcId(int index) const {
    if (index < 0 || index >= (int)openingNpcs_.size()) return std::string();
    return openingNpcs_[(size_t)index].id;
}
std::string GameRuntime::openingNpcName(int index) const {
    if (index < 0 || index >= (int)openingNpcs_.size()) return std::string();
    return openingNpcs_[(size_t)index].name;
}
std::string GameRuntime::openingNpcRole(int index) const {
    if (index < 0 || index >= (int)openingNpcs_.size()) return std::string();
    return openingNpcs_[(size_t)index].role;
}
bool GameRuntime::openingNpcTalked(int index) const {
    if (index < 0 || index >= (int)openingNpcs_.size()) return false;
    return openingNpcs_[(size_t)index].talked;
}
math::Vec3 GameRuntime::openingNpcPos(int index) const {
    if (index < 0 || index >= (int)openingNpcs_.size()) return math::Vec3();
    return openingNpcs_[(size_t)index].pos;
}
bool GameRuntime::openingNpcReacting(int index) const {
    if (index < 0 || index >= (int)openingNpcs_.size()) return false;
    return openingNpcs_[(size_t)index].react > 0.05f;
}
math::Vec3 GameRuntime::openingDigPos(int index) const {
    if (index < 0 || index >= (int)openingDigSites_.size()) return math::Vec3();
    return openingDigSites_[(size_t)index].pos;
}
bool GameRuntime::openingDigSiteDug(int index) const {
    if (index < 0 || index >= (int)openingDigSites_.size()) return false;
    return openingDigSites_[(size_t)index].dug;
}
math::Vec3 GameRuntime::openingMarkerPos(int index) const {
    if (index < 0 || index >= (int)openingMarkers_.size()) return math::Vec3();
    return openingMarkers_[(size_t)index].pos;
}

bool GameRuntime::devTeleportToOpening(float lx, float lz) {
    const math::Vec3 raw = openingLocalToWorld(lx, lz);
    const math::Vec3 p = snapStandable(raw.x, raw.z);
    player_.setPosition(math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

bool GameRuntime::devTeleportToOpeningNpc(int index) {
    if (index < 0 || index >= (int)openingNpcs_.size()) return false;
    const OpeningNpc& npc = openingNpcs_[(size_t)index];
    const float dx = npc.pos.x - openingTown_.x, dz = npc.pos.z - openingTown_.z;
    const float len = std::max(0.001f, std::sqrt(dx * dx + dz * dz));
    const math::Vec3 near = snapStandable(npc.pos.x - dx / len * 2.0f, npc.pos.z - dz / len * 2.0f);
    const float px = near.x, pz = near.z;
    player_.setPosition(math::Vec3(px, world_.heightAt(px, pz), pz));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

bool GameRuntime::devTeleportToOpeningNpcAt(int index, float distance) {
    if (index < 0 || index >= (int)openingNpcs_.size()) return false;
    const OpeningNpc& npc = openingNpcs_[(size_t)index];
    const float dx = npc.pos.x - openingTown_.x, dz = npc.pos.z - openingTown_.z;
    const float len = std::max(0.001f, std::sqrt(dx * dx + dz * dz));
    const math::Vec3 near = snapStandable(npc.pos.x - dx / len * std::max(0.5f, distance),
                                          npc.pos.z - dz / len * std::max(0.5f, distance));
    const float px = near.x, pz = near.z;
    player_.setPosition(math::Vec3(px, world_.heightAt(px, pz), pz));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

bool GameRuntime::devTeleportToDigSite(int index) {
    if (index < 0 || index >= (int)openingDigSites_.size()) return false;
    const OpeningDigSite& d = openingDigSites_[(size_t)index];
    const math::Vec3 p = snapStandable(d.pos.x + 2.0f, d.pos.z);
    player_.setPosition(math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

bool GameRuntime::devTeleportToOpeningGather(int index) {
    if (index < 0 || index >= (int)openingGatherSites_.size()) return false;
    const OpeningGatherSite& g = openingGatherSites_[(size_t)index];
    const math::Vec3 raw = openingLocalToWorld(g.lx, g.lz);
    const math::Vec3 p = snapStandable(raw.x + 1.8f, raw.z);
    player_.setPosition(math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

int GameRuntime::openingLiveMobCount() const {
    int count = 0;
    for (const auto& en : enemies_) {
        if (!en.openingMob) continue;
        if (en.e.stats.state == combat::AIState::Dead || en.e.stats.hp <= 0.f) continue;
        ++count;
    }
    return count;
}

bool GameRuntime::devTeleportNearOpeningMob(float distance) {
    const math::Vec3 pp = player_.position();
    const Enemy* best = nullptr;
    float bestDist = 1e18f;
    for (const auto& en : enemies_) {
        if (!en.openingMob || en.e.stats.state == combat::AIState::Dead || en.e.stats.hp <= 0.f) continue;
        const float d = (en.e.position - pp).lengthSq();
        if (d < bestDist) { bestDist = d; best = &en; }
    }
    if (!best) return false;
    math::Vec3 dir = openingSpawn_ - best->e.position;
    dir.y = 0.f;
    if (dir.length() < 0.01f) dir = math::Vec3(0.f, 0.f, 1.f);
    dir = dir.normalized();
    const float px = best->e.position.x + dir.x * std::max(3.0f, distance);
    const float pz = best->e.position.z + dir.z * std::max(3.0f, distance);
    const math::Vec3 p = snapStandable(px, pz);
    player_.setPosition(math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

bool GameRuntime::devTeleportToMarker(int index) {
    if (index < 0 || index >= (int)openingMarkers_.size()) return false;
    const math::Vec3& m = openingMarkers_[(size_t)index].pos;
    const math::Vec3 p = snapStandable(m.x, m.z);
    player_.setPosition(math::Vec3(p.x, world_.heightAt(p.x, p.z), p.z));
    heroAnimInit_ = false;
    followCamera(1.f, true);
    return true;
}

bool GameRuntime::devOpenOpeningProp(const std::string& propId) {
    for (auto& p : openingProps_) {
        if (p.id != propId) continue;
        const math::Vec3 p2 = snapStandable(p.pos.x + 1.4f, p.pos.z);
        player_.setPosition(math::Vec3(p2.x, world_.heightAt(p2.x, p2.z), p2.z));
        heroAnimInit_ = false;
        followCamera(1.f, true);
        interact();
        return p.opened;
    }
    return false;
}

} // namespace dionite::game

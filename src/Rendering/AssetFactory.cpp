#include "Rendering/AssetFactory.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dionite::assets {
namespace {

constexpr float kPi = 3.14159265358979f;

const std::vector<PropDef> kProps = {
    { PropKind::Boulder, "boulder", "Boulder", BaseShape::Sphere, "rock" },
    { PropKind::CrystalCluster, "crystal_cluster", "Crystal Cluster", BaseShape::Cone, "rock" },
    { PropKind::Pine, "pine", "Pine", BaseShape::Cone, "flora" },
    { PropKind::Pillar, "pillar", "Pillar", BaseShape::Cylinder, "structure" },
    { PropKind::Crate, "crate", "Crate", BaseShape::Box, "structure" },
    { PropKind::Glowcap, "glowcap", "Glowcap", BaseShape::Sphere, "flora" },
    { PropKind::RuinWall, "ruin_wall", "Ruin Wall", BaseShape::Box, "structure" },
    { PropKind::Obelisk, "obelisk", "Obelisk", BaseShape::Cylinder, "relic" },
};

uint32_t mix32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

uint32_t hash3(uint32_t a, uint32_t b, uint32_t c) {
    return mix32(a * 0x9e3779b1u ^ mix32(b * 0x85ebca77u ^ mix32(c + 0x165667b1u)));
}

struct Rng {
    uint32_t state;
    explicit Rng(uint32_t seed) : state(seed ? seed : 0x9e3779b9u) {}
    float next() {
        state = mix32(state + 0x6d2b79f5u);
        return (float)(state >> 8) * (1.f / 16777216.f);
    }
    float range(float lo, float hi) { return lo + (hi - lo) * next(); }
};

void addVertex(render::Mesh& m, const math::Vec3& p, const math::Vec3& n,
               const math::Vec3& t, float u, float v) {
    render::Vertex vert;
    vert.position = p;
    vert.normal = n;
    vert.tangent = t;
    vert.u = u;
    vert.v = v;
    m.vertices.push_back(vert);
}

void addTri(render::Mesh& m, uint32_t a, uint32_t b, uint32_t c) {
    m.indices.push_back(a);
    m.indices.push_back(b);
    m.indices.push_back(c);
}

void addQuad(render::Mesh& m, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    addTri(m, a, b, c);
    addTri(m, a, c, d);
}

void addBox(render::Mesh& m, math::Vec3 center, math::Vec3 half) {
    // Six independent faces (flat normals), four vertices each.
    const math::Vec3 axes[3] = { {1, 0, 0}, {0, 1, 0}, {0, 0, 1} };
    for (int axis = 0; axis < 3; ++axis) {
        for (int side = 0; side < 2; ++side) {
            const float s = side == 0 ? -1.f : 1.f;
            math::Vec3 n = axes[axis];
            n.x *= s; n.y *= s; n.z *= s;
            const int uAxis = (axis + 1) % 3;
            const int vAxis = (axis + 2) % 3;
            math::Vec3 base = center;
            base.x += n.x * half.x;
            base.y += n.y * half.y;
            base.z += n.z * half.z;
            math::Vec3 t = axes[uAxis];
            uint32_t idx[4];
            for (int corner = 0; corner < 4; ++corner) {
                const float du = (corner == 0 || corner == 3) ? -1.f : 1.f;
                const float dv = (corner < 2) ? -1.f : 1.f;
                math::Vec3 p = base;
                p.x += axes[uAxis].x * du * half.x;
                p.y += axes[uAxis].y * du * half.y;
                p.z += axes[uAxis].z * du * half.z;
                p.x += axes[vAxis].x * dv * half.x;
                p.y += axes[vAxis].y * dv * half.y;
                p.z += axes[vAxis].z * dv * half.z;
                (void)du;
                idx[corner] = (uint32_t)m.vertices.size();
                addVertex(m, p, n, t, dv > 0.f ? 1.f : 0.f,
                          (corner == 0 || corner == 2) ? 0.f : 1.f);
            }
            addQuad(m, idx[0], idx[1], idx[2], idx[3]);
        }
    }
}

/// Ring-based surface of revolution. radiusBottom/radiusTop both zero is
/// rejected by the caller; rings connect with quads and are capped.
void addRevolution(render::Mesh& m, int segments, int rings,
                   float radiusBottom, float radiusTop, float height,
                   float yOffset, float radialJitter, Rng* rng) {
    if (segments < 3 || rings < 2) return;
    const float slope = (radiusTop - radiusBottom) / std::max(0.0001f, height);
    const uint32_t start = (uint32_t)m.vertices.size();
    for (int r = 0; r <= rings; ++r) {
        const float t = (float)r / (float)rings;
        const float y = yOffset + height * t;
        const float baseR = radiusBottom + (radiusTop - radiusBottom) * t;
        for (int s = 0; s <= segments; ++s) {
            const float a = (float)s / (float)segments * kPi * 2.f;
            float radius = baseR;
            if (rng && radialJitter > 0.f && r > 0 && r < rings) {
                radius *= 1.f + rng->range(-radialJitter, radialJitter);
            }
            const math::Vec3 p{ std::cos(a) * radius, y, std::sin(a) * radius };
            math::Vec3 n{ std::cos(a), -slope, std::sin(a) };
            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            n.x /= len; n.y /= len; n.z /= len;
            const math::Vec3 tangent{ -std::sin(a), 0.f, std::cos(a) };
            addVertex(m, p, n, tangent, (float)s / (float)segments, t);
        }
    }
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < segments; ++s) {
            const uint32_t a = start + (uint32_t)(r * (segments + 1) + s);
            const uint32_t b = a + 1;
            const uint32_t c = a + (uint32_t)(segments + 1) + 1;
            const uint32_t d = a + (uint32_t)(segments + 1);
            addQuad(m, a, b, c, d);
        }
    }
    // Bottom cap (fan) and top cap when the top is not a point.
    const uint32_t bottomCenter = (uint32_t)m.vertices.size();
    addVertex(m, { 0.f, yOffset, 0.f }, { 0.f, -1.f, 0.f }, { 1.f, 0.f, 0.f }, 0.5f, 0.5f);
    for (int s = 0; s < segments; ++s) {
        addTri(m, bottomCenter, start + (uint32_t)(s + 1), start + (uint32_t)s);
    }
    if (radiusTop > 0.001f) {
        const uint32_t topStart = start + (uint32_t)(rings * (segments + 1));
        const uint32_t topCenter = (uint32_t)m.vertices.size();
        addVertex(m, { 0.f, yOffset + height, 0.f }, { 0.f, 1.f, 0.f }, { 1.f, 0.f, 0.f }, 0.5f, 0.5f);
        for (int s = 0; s < segments; ++s) {
            addTri(m, topCenter, topStart + (uint32_t)s, topStart + (uint32_t)(s + 1));
        }
    }
}

void addSphereBlob(render::Mesh& m, int segments, int rings, float radius,
                   float jitter, Rng* rng) {
    const uint32_t start = (uint32_t)m.vertices.size();
    for (int r = 0; r <= rings; ++r) {
        const float phi = (float)r / (float)rings * kPi;
        for (int s = 0; s <= segments; ++s) {
            const float theta = (float)s / (float)segments * kPi * 2.f;
            float rr = radius;
            if (rng && jitter > 0.f) rr *= 1.f + rng->range(-jitter, jitter);
            const float sinPhi = std::sin(phi);
            const math::Vec3 p{ sinPhi * std::cos(theta) * rr,
                                std::cos(phi) * rr,
                                sinPhi * std::sin(theta) * rr };
            math::Vec3 n{ p.x, p.y, p.z };
            const float len = std::max(0.0001f, std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z));
            n.x /= len; n.y /= len; n.z /= len;
            const math::Vec3 t{ -std::sin(theta), 0.f, std::cos(theta) };
            addVertex(m, p, n, t, (float)s / (float)segments, (float)r / (float)rings);
        }
    }
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < segments; ++s) {
            const uint32_t a = start + (uint32_t)(r * (segments + 1) + s);
            const uint32_t b = a + 1;
            const uint32_t c = a + (uint32_t)(segments + 1) + 1;
            const uint32_t d = a + (uint32_t)(segments + 1);
            addTri(m, a, b, c);
            addTri(m, a, c, d);
        }
    }
}

PropMesh finish(render::Mesh mesh, Material material) {
    PropMesh out;
    out.material = material;
    out.triangles = (int)mesh.indices.size() / 3;
    for (const auto& v : mesh.vertices) {
        out.bounds.x = std::max(out.bounds.x, std::fabs(v.position.x) * 2.f);
        out.bounds.y = std::max(out.bounds.y, v.position.y);
        out.bounds.z = std::max(out.bounds.z, std::fabs(v.position.z) * 2.f);
    }
    out.mesh = std::move(mesh);
    return out;
}

} // namespace

const std::vector<PropDef>& propDefs() { return kProps; }

int indexOf(const std::string& id) {
    for (size_t i = 0; i < kProps.size(); ++i) {
        if (kProps[i].id == id) return (int)i;
    }
    return -1;
}

Material materialFor(PropKind kind, uint32_t seed) {
    Rng rng(hash3((uint32_t)kind, seed, 0x51ed270bu));
    Material m;
    switch (kind) {
    case PropKind::Boulder:
        m.albedo = { rng.range(0.32f, 0.44f), rng.range(0.31f, 0.42f), rng.range(0.30f, 0.40f) };
        m.roughness = rng.range(0.78f, 0.95f);
        break;
    case PropKind::CrystalCluster:
        m.albedo = { rng.range(0.35f, 0.55f), rng.range(0.65f, 0.85f), rng.range(0.80f, 1.0f) };
        m.roughness = rng.range(0.05f, 0.22f);
        m.metallic = rng.range(0.1f, 0.35f);
        m.emissive = rng.range(0.5f, 1.1f);
        m.emissiveColor = { 0.30f, 0.62f, 0.95f };
        break;
    case PropKind::Pine:
        m.albedo = { rng.range(0.12f, 0.22f), rng.range(0.28f, 0.40f), rng.range(0.16f, 0.26f) };
        m.roughness = rng.range(0.85f, 1.0f);
        break;
    case PropKind::Pillar:
        m.albedo = { rng.range(0.50f, 0.66f), rng.range(0.48f, 0.62f), rng.range(0.42f, 0.56f) };
        m.roughness = rng.range(0.55f, 0.8f);
        break;
    case PropKind::Crate:
        m.albedo = { rng.range(0.38f, 0.50f), rng.range(0.26f, 0.36f), rng.range(0.14f, 0.22f) };
        m.roughness = rng.range(0.7f, 0.9f);
        break;
    case PropKind::Glowcap:
        m.albedo = { rng.range(0.35f, 0.5f), rng.range(0.20f, 0.30f), rng.range(0.38f, 0.55f) };
        m.roughness = rng.range(0.4f, 0.6f);
        m.emissive = rng.range(0.35f, 0.8f);
        m.emissiveColor = { rng.range(0.55f, 0.8f), 0.25f, rng.range(0.65f, 0.95f) };
        break;
    case PropKind::RuinWall:
        m.albedo = { rng.range(0.36f, 0.46f), rng.range(0.35f, 0.45f), rng.range(0.33f, 0.42f) };
        m.roughness = rng.range(0.8f, 1.0f);
        break;
    case PropKind::Obelisk:
        m.albedo = { rng.range(0.10f, 0.18f), rng.range(0.11f, 0.20f), rng.range(0.18f, 0.30f) };
        m.roughness = rng.range(0.2f, 0.45f);
        m.metallic = rng.range(0.35f, 0.6f);
        m.emissive = rng.range(0.2f, 0.5f);
        m.emissiveColor = { 0.45f, 0.25f, 0.85f };
        break;
    case PropKind::Count:
    default:
        break;
    }
    return m;
}

PropMesh buildMesh(PropKind kind, uint32_t seed, int lod) {
    lod = std::max(0, std::min(2, lod));
    const int segments = lod == 0 ? 12 : (lod == 1 ? 8 : 5);
    const int rings = lod == 0 ? 8 : (lod == 1 ? 5 : 3);
    const uint32_t kindSeed = hash3((uint32_t)kind, seed, 0x2545f491u);
    Rng rng(kindSeed);
    render::Mesh mesh;
    Material material = materialFor(kind, seed);

    switch (kind) {
    case PropKind::Boulder: {
        addSphereBlob(mesh, segments, rings, rng.range(0.55f, 0.95f),
                      lod == 0 ? 0.22f : 0.14f, &rng);
        break;
    }
    case PropKind::CrystalCluster: {
        const int prisms = lod == 0 ? 4 : (lod == 1 ? 3 : 2);
        for (int i = 0; i < prisms; ++i) {
            const float angle = (float)i / (float)prisms * kPi * 2.f + rng.range(-0.3f, 0.3f);
            const float radius = rng.range(0.06f, 0.16f);
            const float height = rng.range(0.5f, 1.25f);
            render::Mesh prism;
            addRevolution(prism, lod == 0 ? 6 : 4, lod == 0 ? 3 : 2,
                          radius, radius * 0.65f, height, 0.f, 0.08f, &rng);
            const float tilt = rng.range(-0.22f, 0.22f);
            const math::Vec3 offset{ std::cos(angle) * 0.18f, 0.f, std::sin(angle) * 0.18f };
            const uint32_t base = (uint32_t)mesh.vertices.size();
            for (const auto& v : prism.vertices) {
                const float ct = std::cos(tilt), st = std::sin(tilt);
                math::Vec3 p = v.position;
                p.x = p.x * ct - p.y * st * 0.35f;
                p.y = p.y;
                mesh.vertices.push_back(render::Vertex{ { p.x + offset.x, p.y, p.z + offset.z },
                                                        v.normal, v.tangent, v.u, v.v });
            }
            for (uint32_t idx : prism.indices) mesh.indices.push_back(base + idx);
        }
        break;
    }
    case PropKind::Pine: {
        const float trunkH = 0.55f;
        addRevolution(mesh, lod == 0 ? 7 : 5, 2, 0.09f, 0.06f, trunkH, 0.f, 0.f, nullptr);
        addRevolution(mesh, segments, lod == 0 ? 4 : 3, 0.42f, 0.02f, 0.9f,
                      trunkH * 0.75f, 0.06f, &rng);
        addRevolution(mesh, segments, lod == 0 ? 3 : 2, 0.30f, 0.02f, 0.75f,
                      trunkH * 1.25f, 0.06f, &rng);
        break;
    }
    case PropKind::Pillar: {
        addBox(mesh, { 0.f, 0.08f, 0.f }, { 0.38f, 0.08f, 0.38f });
        addRevolution(mesh, lod == 0 ? 10 : 6, lod == 0 ? 4 : 2, 0.26f, 0.23f, 1.9f, 0.16f, 0.02f, &rng);
        addBox(mesh, { 0.f, 2.12f, 0.f }, { 0.36f, 0.07f, 0.36f });
        break;
    }
    case PropKind::Crate: {
        addBox(mesh, { 0.f, 0.35f, 0.f }, { 0.4f, 0.35f, 0.4f });
        addBox(mesh, { 0.f, 0.35f, 0.f }, { 0.43f, 0.06f, 0.43f });
        break;
    }
    case PropKind::Glowcap: {
        addRevolution(mesh, lod == 0 ? 8 : 5, 2, 0.10f, 0.07f, 0.42f, 0.f, 0.f, nullptr);
        const size_t capStart = mesh.vertices.size();
        addSphereBlob(mesh, segments, lod == 0 ? 5 : 3, 0.34f, 0.05f, &rng);
        // lift the cap onto the stem
        for (size_t i = capStart; i < mesh.vertices.size(); ++i) {
            mesh.vertices[i].position.y += 0.40f;
        }
        break;
    }
    case PropKind::RuinWall: {
        addBox(mesh, { -0.25f, 0.55f, 0.f }, { 0.55f, 0.55f, 0.12f });
        addBox(mesh, { 0.42f, 0.30f, 0.04f }, { 0.20f, 0.30f, 0.11f });
        addBox(mesh, { -0.10f, 1.12f, 0.f }, { 0.28f, 0.09f, 0.14f });
        break;
    }
    case PropKind::Obelisk: {
        addBox(mesh, { 0.f, 0.12f, 0.f }, { 0.42f, 0.12f, 0.42f });
        addRevolution(mesh, 4, lod == 0 ? 4 : 2, 0.26f, 0.09f, 2.2f, 0.24f, 0.f, nullptr);
        break;
    }
    case PropKind::Count:
    default:
        break;
    }
    return finish(std::move(mesh), material);
}

std::vector<Placement> placeProps(int region, int floor, uint32_t seed, int maxProps) {
    std::vector<Placement> out;
    if (maxProps <= 0) return out;
    Rng rng(hash3((uint32_t)region, (uint32_t)floor, seed));
    const int wanted = std::min(maxProps, 6 + (int)(rng.next() * 10.f));
    out.reserve((size_t)wanted);
    for (int i = 0; i < wanted; ++i) {
        Placement p;
        p.kind = (PropKind)((int)(rng.next() * (float)kPropKindCount) % kPropKindCount);
        p.seed = hash3(seed, (uint32_t)i, (uint32_t)(region * 31 + floor));
        p.u = rng.range(0.06f, 0.94f);
        p.v = rng.range(0.06f, 0.94f);
        p.rotY = rng.range(0.f, kPi * 2.f);
        p.scale = rng.range(0.75f, 1.55f);
        out.push_back(p);
    }
    return out;
}

} // namespace dionite::assets

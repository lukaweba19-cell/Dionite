// ============================================================================
// Dionite — Parametric asset factory.
//
// The game ships no binary art: every prop is generated from a recipe. The
// factory turns (kind, seed, lod) into deterministic geometry with normals,
// tangents and UVs, a material, and a scatter layout for a region/floor. The
// runtime consumes the layout by instancing props into the level, and the iOS
// host can pull the generated vertex/index buffers through the ABI instead of
// loading meshes from disk.
// ============================================================================
#pragma once

#include "Core/Math/Vector.h"
#include "Rendering/MeshData.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::assets {

enum class PropKind : int32_t {
    Boulder = 0,
    CrystalCluster,
    Pine,
    Pillar,
    Crate,
    Glowcap,
    RuinWall,
    Obelisk,
    Count
};
constexpr int kPropKindCount = (int)PropKind::Count;

/// The runtime's primitive meshes, mirrored from DIMesh so the factory does not
/// depend on the ABI header.
enum class BaseShape : int32_t {
    Quad = 0, Box, Capsule, Sphere, Cone, Cylinder
};

struct PropDef {
    PropKind kind = PropKind::Boulder;
    std::string id;
    std::string name;
    BaseShape proxy = BaseShape::Sphere;  // cheap stand-in for far LODs
    std::string category;                 // rock | flora | structure | relic
};

struct Material {
    math::Vec3 albedo{0.5f, 0.5f, 0.5f};
    float roughness = 0.8f;
    float metallic = 0.f;
    float emissive = 0.f;
    math::Vec3 emissiveColor{0.f, 0.f, 0.f};
};

struct PropMesh {
    render::Mesh mesh;
    Material material;
    math::Vec3 bounds{1.f, 1.f, 1.f};
    int triangles = 0;
};

struct Placement {
    PropKind kind = PropKind::Boulder;
    uint32_t seed = 0;
    float u = 0.5f;       // normalised position in the level (0..1)
    float v = 0.5f;
    float rotY = 0.f;
    float scale = 1.f;
};

const std::vector<PropDef>& propDefs();
int indexOf(const std::string& id);

/// Deterministic geometry for one prop. `lod` is clamped to 0..2 and lower
/// detail never increases the triangle count.
PropMesh buildMesh(PropKind kind, uint32_t seed, int lod);
Material materialFor(PropKind kind, uint32_t seed);

/// Deterministic scatter layout for a region/floor. Callers filter candidates
/// against their own walkable surface; the same inputs always give the same
/// list.
std::vector<Placement> placeProps(int region, int floor, uint32_t seed, int maxProps);

} // namespace dionite::assets

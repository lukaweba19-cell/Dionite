// ============================================================================
// Dionite — 3D model library.
//
// Loads the generated model files under assets/models (see
// docs/MODEL-PIPELINE.md for the pipeline and the .dmesh format). The library
// is authoritative: boot fails with a named error when the manifest is
// missing, a file is missing or malformed, or any content entry has no model.
// Parsed registries are cached per models directory for the process lifetime.
// ============================================================================
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace dionite::models {

constexpr int32_t kMeshBase = 64; // DI_MODEL_MESH_BASE

struct ModelVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float r, g, b, a;
    float emissive;
    float material;   // per-vertex material id (see tools/model_kit.py)
};
static_assert(sizeof(ModelVertex) == 56, "model vertex layout must match the ABI");

struct Part {
    std::string name;
    std::string role;
    std::vector<ModelVertex> vertices;
    std::vector<uint32_t> indices;
    int32_t meshId = -1;
    float minX = 0.f, minY = 0.f, minZ = 0.f;
    float maxX = 0.f, maxY = 0.f, maxZ = 0.f;
};

struct Model {
    std::string id;
    std::string category;
    std::string file;
    std::vector<Part> parts;
    int32_t firstMeshId = -1;
    int32_t vertexCount = 0;
    int32_t triangleCount = 0;
    float minX = 0.f, minY = 0.f, minZ = 0.f;
    float maxX = 0.f, maxY = 0.f, maxZ = 0.f;
};

struct Registry {
    std::vector<Model> models;
    int32_t partCount = 0;
    int32_t vertexCount = 0;
    int32_t triangleCount = 0;
    std::string dir;
    std::unordered_map<std::string, int32_t> byId;
    // meshId - kMeshBase -> (model index, part index)
    std::vector<std::pair<int32_t, int32_t>> byMesh;

    const Model* find(const std::string& id) const;
    const Part* findPart(const std::string& modelId, const std::string& role) const;
    const Model* modelForMesh(int32_t meshId) const;
    const Part* partForMesh(int32_t meshId) const;
    /// Mesh id for (model id, part role); -1 when the model or role is absent.
    int32_t meshIdFor(const std::string& modelId, const std::string& role) const;
    bool hasCategory(const std::string& category) const;
    int32_t countCategory(const std::string& category) const;
};

/// The models directory for a boot content directory (".../assets/data").
std::string modelsDirForContent(const std::string& contentDir);

/// Loads (or returns the cached) registry for a boot content directory.
/// Returns nullptr and fills `error` with "models: ..." on any failure.
std::shared_ptr<const Registry> load(const std::string& contentDir, std::string& error);

} // namespace dionite::models

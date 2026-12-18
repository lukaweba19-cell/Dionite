#include "Rendering/ModelLibrary.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>

namespace dionite::models {
namespace {

struct RawHeader {
    char magic[4];
    uint32_t version;
    uint32_t partCount;
    uint32_t totalVertices;
    uint32_t totalIndices;
    float minX, minY, minZ;
    float maxX, maxY, maxZ;
    uint32_t reserved;
};
static_assert(sizeof(RawHeader) == 48, "dmesh header is 48 bytes");

struct RawPartHeader {
    char name[24];
    char role[16];
    uint32_t vertexCount;
    uint32_t indexCount;
    float minX, minY, minZ;
    float maxX, maxY, maxZ;
};
static_assert(sizeof(RawPartHeader) == 72, "dmesh part header is 72 bytes");

static_assert(sizeof(ModelVertex) == 52, "dmesh vertex is 52 bytes");

bool readFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) return false;
    in.seekg(0, std::ios::beg);
    out.resize((size_t)size);
    if (size > 0) in.read(&out[0], size);
    return in.good() || in.eof();
}

std::string cstr(const char* data, size_t maxLen) {
    size_t len = 0;
    while (len < maxLen && data[len] != '\0') ++len;
    return std::string(data, len);
}

bool finite3(float a, float b, float c) {
    return std::isfinite(a) && std::isfinite(b) && std::isfinite(c);
}

bool parseModel(const std::string& dir, const std::string& file,
                const std::string& id, const std::string& category, Model& out,
                int32_t& nextMesh, std::string& error) {
    const std::string path = dir + "/" + file;
    std::string bytes;
    if (!readFile(path, bytes)) {
        error = "model '" + id + "' file is missing: " + path;
        return false;
    }
    if (bytes.size() < sizeof(RawHeader)) {
        error = "model '" + id + "' file is truncated: " + file;
        return false;
    }
    RawHeader head{};
    std::memcpy(&head, bytes.data(), sizeof(RawHeader));
    if (std::memcmp(head.magic, "DMSH", 4) != 0) {
        error = "model '" + id + "' has a bad magic in " + file;
        return false;
    }
    if (head.version != 1) {
        error = "model '" + id + "' has unsupported version " + std::to_string(head.version);
        return false;
    }
    if (head.partCount == 0 || head.partCount > 64) {
        error = "model '" + id + "' has an invalid part count";
        return false;
    }
    if (head.totalVertices == 0 || head.totalVertices > 200000 ||
        head.totalIndices == 0 || head.totalIndices > 600000 ||
        head.totalIndices % 3 != 0) {
        error = "model '" + id + "' has invalid geometry counts";
        return false;
    }
    if (!finite3(head.minX, head.minY, head.minZ) ||
        !finite3(head.maxX, head.maxY, head.maxZ)) {
        error = "model '" + id + "' has non-finite bounds";
        return false;
    }
    const uint64_t expected = sizeof(RawHeader) +
        (uint64_t)head.partCount * sizeof(RawPartHeader) +
        (uint64_t)head.totalVertices * sizeof(ModelVertex) +
        (uint64_t)head.totalIndices * sizeof(uint32_t);
    if (bytes.size() != expected) {
        error = "model '" + id + "' has the wrong byte size";
        return false;
    }

    out = Model{};
    out.id = id;
    out.category = category;
    out.file = file;
    out.firstMeshId = nextMesh;
    out.parts.reserve(head.partCount);
    size_t cursor = sizeof(RawHeader);
    uint32_t seenVerts = 0;
    uint32_t seenIndices = 0;
    const size_t vertexOffset = sizeof(RawHeader) + (size_t)head.partCount * sizeof(RawPartHeader);
    bool firstPart = true;
    for (uint32_t p = 0; p < head.partCount; ++p) {
        RawPartHeader ph{};
        std::memcpy(&ph, bytes.data() + cursor, sizeof(RawPartHeader));
        cursor += sizeof(RawPartHeader);
        Part part;
        part.name = cstr(ph.name, sizeof(ph.name));
        part.role = cstr(ph.role, sizeof(ph.role));
        if (part.name.empty() || part.role.empty()) {
            error = "model '" + id + "' has a part with no name or role";
            return false;
        }
        if (ph.vertexCount == 0 || ph.vertexCount > 65535 || ph.indexCount == 0 ||
            ph.indexCount % 3 != 0) {
            error = "model '" + id + "' part '" + part.name + "' has invalid counts";
            return false;
        }
        if (!finite3(ph.minX, ph.minY, ph.minZ) ||
            !finite3(ph.maxX, ph.maxY, ph.maxZ)) {
            error = "model '" + id + "' part '" + part.name + "' has non-finite bounds";
            return false;
        }
        if (seenVerts + ph.vertexCount > head.totalVertices ||
            seenIndices + ph.indexCount > head.totalIndices) {
            error = "model '" + id + "' part '" + part.name + "' overruns the file";
            return false;
        }
        part.meshId = nextMesh++;
        part.minX = ph.minX; part.minY = ph.minY; part.minZ = ph.minZ;
        part.maxX = ph.maxX; part.maxY = ph.maxY; part.maxZ = ph.maxZ;
        part.vertices.resize(ph.vertexCount);
        const size_t vAt = vertexOffset + (size_t)seenVerts * sizeof(ModelVertex);
        std::memcpy(part.vertices.data(), bytes.data() + vAt,
                    (size_t)ph.vertexCount * sizeof(ModelVertex));
        part.indices.resize(ph.indexCount);
        const size_t iAt = vertexOffset +
            (size_t)head.totalVertices * sizeof(ModelVertex) +
            (size_t)seenIndices * sizeof(uint32_t);
        std::memcpy(part.indices.data(), bytes.data() + iAt,
                    (size_t)ph.indexCount * sizeof(uint32_t));
        for (size_t i = 0; i < part.vertices.size(); ++i) {
            const ModelVertex& v = part.vertices[(size_t)i];
            if (!finite3(v.px, v.py, v.pz) || !finite3(v.nx, v.ny, v.nz) ||
                !std::isfinite(v.u) || !std::isfinite(v.v) || !std::isfinite(v.emissive) ||
                !std::isfinite(v.r) || !std::isfinite(v.g) || !std::isfinite(v.b) ||
                !std::isfinite(v.a)) {
                error = "model '" + id + "' part '" + part.name + "' has non-finite data";
                return false;
            }
        }
        for (uint32_t index : part.indices) {
            if (index >= ph.vertexCount) {
                error = "model '" + id + "' part '" + part.name + "' has an out-of-range index";
                return false;
            }
        }
        seenVerts += ph.vertexCount;
        seenIndices += ph.indexCount;
        out.vertexCount += (int32_t)ph.vertexCount;
        out.triangleCount += (int32_t)(ph.indexCount / 3);
        if (firstPart) {
            out.minX = ph.minX; out.minY = ph.minY; out.minZ = ph.minZ;
            out.maxX = ph.maxX; out.maxY = ph.maxY; out.maxZ = ph.maxZ;
            firstPart = false;
        } else {
            out.minX = std::min(out.minX, ph.minX);
            out.minY = std::min(out.minY, ph.minY);
            out.minZ = std::min(out.minZ, ph.minZ);
            out.maxX = std::max(out.maxX, ph.maxX);
            out.maxY = std::max(out.maxY, ph.maxY);
            out.maxZ = std::max(out.maxZ, ph.maxZ);
        }
        out.parts.push_back(std::move(part));
    }
    if (seenVerts != head.totalVertices || seenIndices != head.totalIndices) {
        error = "model '" + id + "' header counts do not match its parts";
        return false;
    }
    return true;
}

} // namespace

const Model* Registry::find(const std::string& id) const {
    const auto it = byId.find(id);
    if (it == byId.end()) return nullptr;
    return &models[(size_t)it->second];
}

const Part* Registry::findPart(const std::string& modelId, const std::string& role) const {
    const Model* model = find(modelId);
    if (!model) return nullptr;
    for (const auto& part : model->parts) {
        if (part.role == role) return &part;
    }
    return nullptr;
}

const Model* Registry::modelForMesh(int32_t meshId) const {
    const int32_t slot = meshId - kMeshBase;
    if (slot < 0 || slot >= (int32_t)byMesh.size()) return nullptr;
    const auto& loc = byMesh[(size_t)slot];
    if (loc.first < 0 || loc.first >= (int32_t)models.size()) return nullptr;
    return &models[(size_t)loc.first];
}

const Part* Registry::partForMesh(int32_t meshId) const {
    const int32_t slot = meshId - kMeshBase;
    if (slot < 0 || slot >= (int32_t)byMesh.size()) return nullptr;
    const auto& loc = byMesh[(size_t)slot];
    if (loc.first < 0 || loc.first >= (int32_t)models.size()) return nullptr;
    const Model& model = models[(size_t)loc.first];
    if (loc.second < 0 || loc.second >= (int32_t)model.parts.size()) return nullptr;
    return &model.parts[(size_t)loc.second];
}

int32_t Registry::meshIdFor(const std::string& modelId, const std::string& role) const {
    const Part* part = findPart(modelId, role);
    return part ? part->meshId : -1;
}

bool Registry::hasCategory(const std::string& category) const {
    return countCategory(category) > 0;
}

int32_t Registry::countCategory(const std::string& category) const {
    int32_t count = 0;
    for (const auto& model : models) {
        if (model.category == category) ++count;
    }
    return count;
}

std::string modelsDirForContent(const std::string& contentDir) {
    std::string dir = contentDir.empty() ? std::string("assets/data") : contentDir;
    while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    return dir + "/../models";
}

std::shared_ptr<const Registry> load(const std::string& contentDir, std::string& error) {
    static std::unordered_map<std::string, std::shared_ptr<const Registry>> cache;
    const std::string dir = modelsDirForContent(contentDir);
    const auto cached = cache.find(dir);
    if (cached != cache.end()) return cached->second;

    const std::string manifestPath = dir + "/manifest.json";
    std::string manifestText;
    if (!readFile(manifestPath, manifestText)) {
        error = "models: manifest is missing: " + manifestPath;
        return nullptr;
    }
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(manifestText);
    } catch (const std::exception& ex) {
        error = std::string("models: manifest does not parse: ") + ex.what();
        return nullptr;
    }
    if (!doc.is_object() || doc.value("format", std::string()) != "dionite-models-v1") {
        error = "models: manifest format is not dionite-models-v1";
        return nullptr;
    }
    if (doc.value("meshBase", 0) != kMeshBase) {
        error = "models: manifest meshBase does not match DI_MODEL_MESH_BASE";
        return nullptr;
    }
    const auto it = doc.find("models");
    if (it == doc.end() || !it->is_array() || it->empty()) {
        error = "models: manifest lists no models";
        return nullptr;
    }
    auto reg = std::make_shared<Registry>();
    reg->dir = dir;
    int32_t nextMesh = kMeshBase;
    std::set<std::string> ids;
    for (const auto& row : *it) {
        if (!row.is_object()) {
            error = "models: manifest row is not an object";
            return nullptr;
        }
        const std::string id = row.value("id", std::string());
        const std::string category = row.value("category", std::string());
        const std::string file = row.value("file", std::string());
        if (id.empty() || category.empty() || file.empty()) {
            error = "models: manifest row is missing id, category or file";
            return nullptr;
        }
        if (file.find('/') != std::string::npos || file.find('\\') != std::string::npos ||
            file.find("..") != std::string::npos) {
            error = "models: model '" + id + "' has an unsafe file name";
            return nullptr;
        }
        if (!ids.insert(id).second) {
            error = "models: duplicate model id '" + id + "'";
            return nullptr;
        }
        Model model;
        if (!parseModel(dir, file, id, category, model, nextMesh, error)) return nullptr;
        reg->byId[id] = (int32_t)reg->models.size();
        for (int32_t p = 0; p < (int32_t)model.parts.size(); ++p) {
            reg->byMesh.emplace_back((int32_t)reg->models.size(), p);
        }
        reg->vertexCount += model.vertexCount;
        reg->triangleCount += model.triangleCount;
        reg->models.push_back(std::move(model));
    }
    reg->partCount = (int32_t)reg->byMesh.size();
    cache.emplace(dir, reg);
    return reg;
}

} // namespace dionite::models

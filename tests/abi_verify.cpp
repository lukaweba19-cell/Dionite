// ============================================================================
// Dionite — C ABI behaviour harness.
//
// The compile gate only proves the bridge parses. This boots the real ABI,
// ticks it, drives the action catalogue, pulls generated geometry and audio
// recipes, saves, reloads and shuts down. It is the host contract test.
// ============================================================================
#include "DioniteAPI.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const char* what) {
    ++g_checks;
    if (ok) {
        std::printf("  ok   %s\n", what);
    } else {
        ++g_failures;
        std::printf("  FAIL %s\n", what);
    }
}

std::string saveDir() {
    const std::string dir = "build/abi_save";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

} // namespace

int main() {
    const std::string dir = saveDir();

    check(dionite_abi_version() >= 2, "ABI version is reported");
    check(dionite_is_running() == 0, "runtime starts stopped");
    check(dionite_boot(nullptr) == 0, "null boot params are rejected");
    check(std::strlen(dionite_last_error()) > 0, "rejected boot names its error");

    DIBootParams missing{};
    missing.saveDir = dir.c_str();
    missing.contentDir = "build/does_not_exist";
    missing.classId = 0;
    missing.width = 1280;
    missing.height = 720;
    check(dionite_boot(&missing) == 0, "missing content is rejected at boot");
    check(std::strstr(dionite_last_error(), "content") != nullptr,
          "missing content error names the content root");

    DIBootParams params{};
    params.saveDir = dir.c_str();
    params.contentDir = "assets/data";
    params.seed = 0x5EED1234ULL;
    params.classId = 0;
    params.hasSave = 0;
    params.width = 1280;
    params.height = 720;
    check(dionite_boot(&params) == 1, "boot succeeds");
    check(dionite_is_running() == 1, "runtime reports running");
    check(dionite_save_version() >= 4, "save schema version is reported");

    const DIFrame* frame = dionite_frame();
    check(frame && frame->camera && frame->hud, "first frame has camera and HUD");
    check(std::strlen(dionite_hud_text(DI_HUD_TEXT_CLASS)) > 0, "HUD class text is populated");

    // 3D presentation through the ABI: perspective camera, orbit look, the
    // first-person toggle and a sprite-free world snapshot.
    float camStartX = 0.f, camStartY = 0.f, camStartZ = 0.f;
    if (frame && frame->camera) {
        camStartX = frame->camera->pos[0];
        camStartY = frame->camera->pos[1];
        camStartZ = frame->camera->pos[2];
    }
    check(frame && frame->camera && frame->camera->proj[11] < -0.5f,
          "camera frame carries a perspective projection");
    check(dionite_camera_first_person() == 0, "camera starts in third person");
    dionite_camera_look(60.f, -4.f);
    dionite_camera_toggle();
    check(dionite_camera_first_person() == 1, "first-person toggle reaches the runtime");
    for (int i = 0; i < 30; ++i) dionite_tick(1.f / 60.f);
    frame = dionite_frame();
    float camDx = 0.f, camDy = 0.f, camDz = 0.f;
    if (frame && frame->camera) {
        camDx = frame->camera->pos[0] - camStartX;
        camDy = frame->camera->pos[1] - camStartY;
        camDz = frame->camera->pos[2] - camStartZ;
    }
    check(camDx * camDx + camDy * camDy + camDz * camDz > 0.04f,
          "3D camera responds to look and first-person toggle");
    int abiSprites = 0;
    int abiModelInstances = 0;
    int32_t abiInstances = 0;
    if (frame && frame->instances) {
        abiInstances = frame->opaqueCount + frame->translucentCount + frame->additiveCount;
        for (int32_t i = 0; i < abiInstances; ++i) {
            const DIInstance& in = frame->instances[i];
            if (in.mesh == DI_MESH_SPRITE ||
                (in.flags & (DI_FLAG_SPRITE | DI_FLAG_BILLBOARD)) != 0u) {
                ++abiSprites;
            }
            if (in.mesh >= DI_MODEL_MESH_BASE) ++abiModelInstances;
        }
    }
    check(abiInstances > 100 && abiSprites == 0,
          "world frame has 3D geometry and no sprite or billboard instances");
    check(abiModelInstances >= 5,
          "world frame draws generated model-part meshes");
    dionite_camera_toggle();
    check(dionite_camera_first_person() == 0, "first-person toggle returns to third person");

    for (int i = 0; i < 180; ++i) dionite_tick(1.f / 60.f);
    check(dionite_play_seconds() > 2.0f, "fixed-step ticks advance play time");

    const int actionCount = dionite_action_count();
    check(actionCount >= 30, "action catalogue is exposed");
    bool saveAction = false;
    for (int i = 0; i < actionCount; ++i) {
        DIActionInfo info{};
        check(dionite_action_info(i, 0, &info) == 1, "action row resolves");
        check(info.id[0] != '\0' && info.name[0] != '\0', "action row has id and name");
        if (std::strcmp(info.id, "save") == 0) {
            saveAction = info.enabled != 0;
            check(dionite_action_invoke(i, 0) == 1, "save action dispatches");
        }
    }
    check(saveAction, "save action is enabled on a live run");
    check(dionite_save_exists(dir.c_str()) == 1, "save action writes the save file");

    const int needed = dionite_save_json(nullptr, 0);
    check(needed > 16, "save JSON reports its length");
    std::vector<char> save(static_cast<size_t>(needed) + 1, '\0');
    check(dionite_save_json(save.data(), static_cast<int>(save.size())) == needed,
          "save JSON copy returns the full length");
    check(save.front() == '{' && save[static_cast<size_t>(needed) - 1] == '}',
          "save JSON is a complete object");

    const int assetCount = dionite_asset_count();
    check(assetCount == 8, "eight procedural asset kinds are exposed");
    for (int i = 0; i < assetCount; ++i) {
        DIAssetInfo info{};
        check(dionite_asset_info(i, 1234u, 0, &info) == 1, "asset info resolves");
        check(info.vertexCount > 0 && info.triangleCount > 0, "asset has real geometry");
        std::vector<DIAssetVertex> vertices(static_cast<size_t>(info.vertexCount));
        std::vector<uint32_t> indices(static_cast<size_t>(info.triangleCount) * 3);
        check(dionite_asset_mesh(i, 1234u, 0, vertices.data(),
                                 static_cast<int>(vertices.size()),
                                 indices.data(),
                                 static_cast<int>(indices.size())) == 1,
              "asset mesh copies");
        bool inRange = true;
        for (uint32_t index : indices) {
            if (index >= vertices.size()) inRange = false;
        }
        check(inRange, "asset indices stay inside the vertex buffer");
    }

    // ---- generated 3D model library (assets/models) ----------------------
    const int modelCount = dionite_model_count();
    check(modelCount == 525, "model library exposes 525 generated models");
    check(dionite_model_find("player") >= 0, "model lookup resolves the player");
    const int crusaderIdx = dionite_model_find("class:crusader");
    check(crusaderIdx >= 0, "model lookup resolves class:crusader");
    check(dionite_model_find("weapon:no_such_weapon") == -1, "unknown model ids report -1");
    DIModelInfo minfo{};
    check(dionite_model_info(crusaderIdx, &minfo) == 1, "model info resolves");
    check(std::strcmp(minfo.id, "class:crusader") == 0 && minfo.partCount == 6 &&
          minfo.vertexCount > 0 && minfo.triangleCount > 0,
          "class model carries six rig parts and real geometry");
    check(dionite_model_find("boss:ashen_boss_patterns") >= 0 &&
          dionite_model_find("building:struct_campfire") >= 0 &&
          dionite_model_find("ship:ship_hull") >= 0 &&
          dionite_model_find("prop:pine") >= 0 &&
          dionite_model_find("node:res_1_0") >= 0,
          "model lookup resolves bosses, buildings, ships, props and nodes");
    const int partCount = dionite_model_part_count();
    bool partsOk = partCount > 0 && partCount == dionite_model_part_count();
    int32_t totalVerts = 0;
    for (int i = 0; i < partCount; ++i) {
        const int meshId = DI_MODEL_MESH_BASE + i;
        DIModelPartInfo pinfo{};
        if (dionite_model_part_info(meshId, &pinfo) != 1) { partsOk = false; continue; }
        if (pinfo.meshId != meshId || pinfo.vertexCount <= 0 || pinfo.indexCount <= 0 ||
            pinfo.indexCount % 3 != 0 || pinfo.vertexCount > 65535) partsOk = false;
        totalVerts += pinfo.vertexCount;
    }
    check(partsOk, "every model part reports contiguous mesh ids and valid geometry counts");
    check(totalVerts > 100000, "model part table holds the full vertex set");
    check(dionite_model_part_info(6, nullptr) == 0 &&
          dionite_model_part_info(DI_MODEL_MESH_BASE + partCount, nullptr) == 0,
          "reserved and out-of-range mesh ids have no model part");
    {
        DIModelPartInfo pinfo{};
        check(dionite_model_part_info(minfo.firstMeshId, &pinfo) == 1,
              "first model part info resolves");
        std::vector<DIModelVertex> verts(static_cast<size_t>(pinfo.vertexCount));
        std::vector<uint32_t> idx(static_cast<size_t>(pinfo.indexCount));
        check(dionite_model_part_mesh(minfo.firstMeshId, verts.data(), pinfo.vertexCount,
                                      idx.data(), pinfo.indexCount) == 1,
              "model part mesh copies through the ABI");
        check(dionite_model_part_mesh(minfo.firstMeshId, verts.data(), 1,
                                      idx.data(), pinfo.indexCount) == -1,
              "too-small model buffers report the grow signal");
        bool inRange = true;
        float minY = 1e9f, maxY = -1e9f;
        for (uint32_t index : idx) {
            if (index >= verts.size()) inRange = false;
        }
        bool matsOk = true;
        for (const auto& v : verts) {
            if (v.py < minY) minY = v.py;
            if (v.py > maxY) maxY = v.py;
            if (v.material < 0.f || v.material > 11.f) matsOk = false;
        }
        check(inRange, "model indices stay inside the vertex buffer");
        check(maxY - minY > 0.1f, "model part has real world scale");
        check(matsOk, "model vertices carry valid material ids through the 56-byte ABI vertex");
    }

    const int recipeCount = dionite_audio_recipe_count();
    check(recipeCount >= 40, "procedural audio recipes are exposed");
    DIRecipe recipe{};
    check(dionite_audio_recipe(1, &recipe) == 1, "recipe for a real sound resolves");
    check(recipe.duration > 0.f && recipe.gain > 0.f, "recipe has a playable envelope");

    check(dionite_region_count() == 5, "region count matches the runtime");
    check(dionite_pet_species_count() > 0, "pet catalogue is exposed");
    check(dionite_build_count() == 120, "build catalogue is exposed");
    check(dionite_vehicle_count() == 18, "vehicle catalogue is exposed");

    dionite_shutdown();
    check(dionite_is_running() == 0, "shutdown stops the runtime");

    params.hasSave = 1;
    check(dionite_boot(&params) == 1, "boot from the written save succeeds");
    check(dionite_resumed_save() == 1, "the runtime reports a resumed save");
    dionite_shutdown();

    std::filesystem::remove_all(dir);
    std::printf("ABI %d checks / %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

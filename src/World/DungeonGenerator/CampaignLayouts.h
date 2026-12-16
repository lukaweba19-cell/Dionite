// ============================================================================
// Dionite — Campaign layout registry.
//
// `assets/data/campaign_layouts.json` authors one layout grammar per campaign
// area (5 regions x 4 stages). The runtime selects by the area's stable
// region/stage pair; the generator implements the grammar. A missing, duplicate
// or incomplete table is a named boot error, never a fallback.
// ============================================================================
#pragma once

#include "Core/Content/CatalogData.h"
#include "World/DungeonGenerator/DungeonGenerator.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace dionite::world {

struct CampaignLayout {
    std::string id;
    std::string name;
    int region = 0;
    int stage = 0;
    LayoutSpec spec;
};

inline const std::vector<CampaignLayout>& campaignLayouts() {
    return core::contentCached<std::vector<CampaignLayout>>("world.campaignLayouts", [] {
        std::vector<CampaignLayout> out;
        for (const auto& row : core::packArray("campaign_layouts.json", "layouts")) {
            CampaignLayout layout;
            layout.id = row.value("id", std::string());
            layout.name = row.value("name", std::string());
            layout.region = row.value("region", -1);
            layout.stage = row.value("stage", -1);
            layout.spec.rooms = row.value("rooms", 0);
            layout.spec.minRoom = row.value("minRoom", 6);
            layout.spec.maxRoom = row.value("maxRoom", 14);
            layout.spec.extraTreasure = row.value("extraTreasure", 0);
            layout.spec.loops = row.value("loops", 0);
            layout.spec.corridorWidth = row.value("corridorWidth", 1);
            (void)parseLayoutStyle(row.value("style", std::string()), layout.spec.style);
            out.push_back(std::move(layout));
        }
        return out;
    });
}

/// Stable lookup. Spire floors beyond the authored 20 wrap through the table,
/// so every generated area still uses an authored layout.
inline const CampaignLayout& campaignLayoutFor(int region, int stage) {
    const auto& rows = campaignLayouts();
    static const CampaignLayout empty{};
    if (rows.empty()) return empty;
    const int r = std::max(0, std::min(4, region));
    const int s = ((stage % 4) + 4) % 4;
    for (const auto& row : rows) {
        if (row.region == r && row.stage == s) return row;
    }
    const size_t index = (size_t)(r * 4 + s) % rows.size();
    return rows[index];
}

inline bool validateCampaignLayouts(std::string& error) {
    error.clear();
    const auto& rows = campaignLayouts();
    if (rows.size() != 20) {
        error = "campaign layouts: expected 20 authored areas, found " +
                std::to_string(rows.size());
        return false;
    }
    std::set<std::string> ids;
    std::set<std::pair<int, int>> areas;
    for (const auto& row : rows) {
        if (row.id.empty()) { error = "campaign layouts: empty id"; return false; }
        if (!ids.insert(row.id).second) {
            error = "campaign layouts: duplicate id '" + row.id + "'";
            return false;
        }
        if (row.region < 0 || row.region > 4 || row.stage < 0 || row.stage > 3) {
            error = "campaign layout '" + row.id + "': region/stage out of range";
            return false;
        }
        if (!areas.insert({ row.region, row.stage }).second) {
            error = "campaign layout '" + row.id + "': duplicate region/stage";
            return false;
        }
        if (row.spec.rooms < 5 || row.spec.rooms > 30) {
            error = "campaign layout '" + row.id + "': rooms out of range";
            return false;
        }
        if (row.spec.minRoom < 3 || row.spec.minRoom > row.spec.maxRoom ||
            row.spec.maxRoom > 24) {
            error = "campaign layout '" + row.id + "': room size range invalid";
            return false;
        }
        if (row.spec.extraTreasure < 0 || row.spec.extraTreasure > 4) {
            error = "campaign layout '" + row.id + "': extraTreasure out of range";
            return false;
        }
        if (row.spec.loops < 0 || row.spec.loops > 4) {
            error = "campaign layout '" + row.id + "': loops out of range";
            return false;
        }
        if (row.spec.corridorWidth < 1 || row.spec.corridorWidth > 3) {
            error = "campaign layout '" + row.id + "': corridorWidth out of range";
            return false;
        }
    }
    for (int r = 0; r < 5; ++r) {
        for (int s = 0; s < 4; ++s) {
            if (areas.count({ r, s }) == 0) {
                error = "campaign layouts: missing area " + std::to_string(r) + "/" +
                        std::to_string(s);
                return false;
            }
        }
    }
    return true;
}

/// Distinct authored signatures, used by the verifier to prove every area is
/// genuinely different rather than a renamed copy of one template.
inline int distinctLayoutSignatures() {
    std::set<std::string> signatures;
    for (const auto& row : campaignLayouts()) {
        signatures.insert(std::string(layoutStyleName(row.spec.style)) + ":" +
                          std::to_string(row.spec.rooms) + ":" +
                          std::to_string(row.spec.minRoom) + "-" +
                          std::to_string(row.spec.maxRoom) + ":" +
                          std::to_string(row.spec.corridorWidth) + ":" +
                          std::to_string(row.spec.extraTreasure) + ":" +
                          std::to_string(row.spec.loops));
    }
    return (int)signatures.size();
}

} // namespace dionite::world

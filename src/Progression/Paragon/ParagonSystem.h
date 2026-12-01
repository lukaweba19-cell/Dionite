// ============================================================================
// Dionite — Paragon Board (Diablo IV-style endgame progression).
// Unlocks at level 100. Every paragon level grants one point; points buy nodes
// on a 21x21 board and glyphs amplify nearby nodes. Board/glyph rows are
// content: they load from catalogues.json and boot fails by name when malformed.
// ============================================================================
#pragma once
#include "Core/Content/CatalogData.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace dionite::progression {

enum class ParagonNodeKind : uint8_t { Normal, Magic, Rare, Legendary, GlyphSocket };

inline const char* paragonKindName(ParagonNodeKind kind) {
    switch (kind) {
        case ParagonNodeKind::Normal: return "normal";
        case ParagonNodeKind::Magic: return "magic";
        case ParagonNodeKind::Rare: return "rare";
        case ParagonNodeKind::Legendary: return "legendary";
        case ParagonNodeKind::GlyphSocket: return "glyph";
    }
    return "normal";
}

struct ParagonNode {
    std::string id;
    int boardId = 0;
    int x = 0, y = 0;
    ParagonNodeKind kind = ParagonNodeKind::Normal;
    std::string statName;
    float perPoint = 0.f;
    int maxPoints = 1;
    std::string description;
    std::vector<std::string> neighbors;
};

struct ParagonGlyph {
    std::string id;
    std::string name;
    int level = 1;
    int radius = 3;
    std::string stat;
    float multiplier = 1.05f;
    std::string description;
};

struct ParagonBoard {
    std::string id;
    std::string name;
    std::vector<ParagonNode> nodes;
};

inline bool validateParagonContent(std::string& error) {
    error.clear();
    const auto& boards = core::catalogueArray("paragonBoards");
    const auto& glyphs = core::catalogueArray("paragonGlyphs");
    if (boards.empty()) { error = "paragonBoards: expected a non-empty array"; return false; }
    if (glyphs.empty()) { error = "paragonGlyphs: expected a non-empty array"; return false; }
    std::unordered_map<std::string, bool> ids;
    for (const auto& board : boards) {
        const std::string boardId = board.value("id", std::string());
        if (boardId.empty() || board.value("name", std::string()).empty()) {
            error = "paragonBoards: a board has no id/name";
            return false;
        }
        if (!ids.emplace(boardId, true).second) { error = "paragonBoards: duplicate id '" + boardId + "'"; return false; }
        const auto it = board.find("nodes");
        if (it == board.end() || !it->is_array() || it->empty()) {
            error = "paragonBoards: '" + boardId + "' has no nodes";
            return false;
        }
        for (const auto& node : *it) {
            const std::string id = node.value("id", std::string());
            if (id.empty()) { error = "paragonBoards: '" + boardId + "' has a node without id"; return false; }
            if (!ids.emplace(id, true).second) { error = "paragonBoards: duplicate node id '" + id + "'"; return false; }
            if (node.value("x", -1) < 0 || node.value("x", -1) > 20 ||
                node.value("y", -1) < 0 || node.value("y", -1) > 20) {
                error = "paragonBoards: node '" + id + "' is outside the 21x21 board";
                return false;
            }
            if (node.value("maxPoints", 0) < 1 || node.value("perPoint", 0.f) < 0.f) {
                error = "paragonBoards: node '" + id + "' has invalid point values";
                return false;
            }
        }
    }
    for (const auto& glyph : glyphs) {
        const std::string id = glyph.value("id", std::string());
        if (id.empty() || glyph.value("name", std::string()).empty()) {
            error = "paragonGlyphs: a glyph has no id/name";
            return false;
        }
        if (!ids.emplace(id, true).second) { error = "paragonGlyphs: duplicate id '" + id + "'"; return false; }
        if (glyph.value("radius", 0) < 1 || glyph.value("multiplier", 0.f) <= 0.f) {
            error = "paragonGlyphs: '" + id + "' has invalid radius/multiplier";
            return false;
        }
    }
    return true;
}

class ParagonSystem {
public:
    static ParagonSystem& instance() { static ParagonSystem p; return p; }

    bool loadFrom(std::string& error) {
        error.clear();
        if (loaded_) return true;
        boards_.clear();
        glyphCatalog_.clear();
        auto kindFor = [](const std::string& value, ParagonNodeKind& out) {
            if (value == "normal") { out = ParagonNodeKind::Normal; return true; }
            if (value == "magic") { out = ParagonNodeKind::Magic; return true; }
            if (value == "rare") { out = ParagonNodeKind::Rare; return true; }
            if (value == "legendary") { out = ParagonNodeKind::Legendary; return true; }
            if (value == "glyph") { out = ParagonNodeKind::GlyphSocket; return true; }
            return false;
        };
        for (const auto& row : core::catalogueArray("paragonBoards")) {
            ParagonBoard board;
            board.id = row.value("id", std::string());
            board.name = row.value("name", std::string());
            for (const auto& n : row["nodes"]) {
                ParagonNode node;
                node.id = n.value("id", std::string());
                node.boardId = (int)boards_.size();
                node.x = n.value("x", 0);
                node.y = n.value("y", 0);
                node.statName = n.value("stat", std::string());
                node.perPoint = n.value("perPoint", 0.f);
                node.maxPoints = n.value("maxPoints", 1);
                node.description = n.value("description", std::string());
                if (!kindFor(n.value("kind", std::string("normal")), node.kind)) {
                    error = "paragonBoards: node '" + node.id + "' has an unknown kind";
                    return false;
                }
                if (n.contains("neighbors") && n["neighbors"].is_array()) {
                    node.neighbors = n["neighbors"].get<std::vector<std::string>>();
                }
                board.nodes.push_back(std::move(node));
            }
            boards_.push_back(std::move(board));
        }
        for (const auto& row : core::catalogueArray("paragonGlyphs")) {
            ParagonGlyph glyph;
            glyph.id = row.value("id", std::string());
            glyph.name = row.value("name", std::string());
            glyph.radius = row.value("radius", 3);
            glyph.stat = row.value("stat", std::string());
            glyph.multiplier = row.value("multiplier", 1.05f);
            glyph.description = row.value("description", std::string());
            glyphCatalog_.push_back(std::move(glyph));
        }
        loaded_ = true;
        return true;
    }

    const std::vector<ParagonBoard>& boards() const { return boards_; }
    const std::vector<ParagonGlyph>& glyphs() const { return glyphCatalog_; }

    bool spend(const std::string& boardId, const std::string& nodeId,
               int& availablePoints,
               std::unordered_map<std::string, int>& spent) const {
        if (availablePoints <= 0) return false;
        const auto* n = findNode(boardId, nodeId);
        if (!n) return false;
        int already = spent[nodeId];
        if (already >= n->maxPoints) return false;
        if (already == 0 && !n->neighbors.empty()) {
            bool reached = false;
            for (const auto& nb : n->neighbors) if (spent[nb] > 0) { reached = true; break; }
            if (!reached) return false;
        }
        spent[nodeId] = already + 1;
        --availablePoints;
        return true;
    }

    bool socketGlyph(const std::string& boardId, const std::string& nodeId,
                     const std::string& glyphId,
                     std::unordered_map<std::string, std::string>& socketed) const {
        const auto* n = findNode(boardId, nodeId);
        if (!n || n->kind != ParagonNodeKind::GlyphSocket) return false;
        if (!findGlyph(glyphId)) return false;
        socketed[nodeId] = glyphId;
        return true;
    }

    std::unordered_map<std::string, float>
    aggregate(const std::unordered_map<std::string, int>& spent,
              const std::unordered_map<std::string, std::string>& glyphSockets) const {
        std::unordered_map<std::string, float> out;
        for (const auto& board : boards_) {
            for (const auto& node : board.nodes) {
                const auto it = spent.find(node.id);
                if (it == spent.end() || it->second <= 0) continue;
                float amount = node.perPoint * it->second;
                for (const auto& [socketNodeId, glyphId] : glyphSockets) {
                    const auto* socket = findNode(board.id, socketNodeId);
                    if (!socket) continue;
                    const auto* glyph = findGlyph(glyphId);
                    if (!glyph) continue;
                    const int dx = socket->x - node.x, dy = socket->y - node.y;
                    if (dx * dx + dy * dy > glyph->radius * glyph->radius) continue;
                    if (!glyph->stat.empty() && glyph->stat != node.statName) continue;
                    amount *= (1.f + (glyph->multiplier - 1.f) * glyph->level);
                }
                out[node.statName] += amount;
            }
        }
        return out;
    }

    int paragonLevelFor(uint64_t totalXp) const {
        return std::max(0, (int)(totalXp / 1500000ULL));
    }

    const ParagonNode* findNode(const std::string& boardId, const std::string& nodeId) const {
        for (const auto& board : boards_) if (board.id == boardId)
            for (const auto& node : board.nodes) if (node.id == nodeId) return &node;
        return nullptr;
    }
    const ParagonGlyph* findGlyph(const std::string& id) const {
        for (const auto& glyph : glyphCatalog_) if (glyph.id == id) return &glyph;
        return nullptr;
    }

private:
    bool loaded_ = false;
    std::vector<ParagonBoard> boards_;
    std::vector<ParagonGlyph> glyphCatalog_;
};

} // namespace dionite::progression

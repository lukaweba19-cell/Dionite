// ============================================================================
// Dionite — World: BSP-based procedural dungeon generator with sigil affixes
// ============================================================================
#pragma once
#include "Core/Math/Random.h"
#include "Core/Math/Vector.h"
#include <algorithm>
#include <cstdint>
#include <vector>
#include <string>
#include <memory>

namespace dionite::world {

struct Room {
    int x, y, w, h;
    bool isBoss = false;
    bool isTreasure = false;
    int cx() const { return x + w / 2; }
    int cy() const { return y + h / 2; }
};

struct Corridor {
    int x1, y1, x2, y2;
};

enum class Tile : uint8_t { Void = 0, Floor = 1, Wall = 2, Door = 3, Chest = 4, BossPad = 5, Spawn = 6 };

struct SigilAffix {
    std::string id;
    std::string name;
    std::string description;
    float damageMult = 1.f;
    float enemyHpMult = 1.f;
    float lootBoost = 1.f;
    float playerSpeedMult = 1.f;
};

struct Dungeon {
    int width;
    int height;
    std::vector<Tile> tiles;
    std::vector<Room> rooms;
    std::vector<Corridor> corridors;
    std::vector<SigilAffix> affixes;
    int spawnX = 0, spawnY = 0;
    Tile at(int x, int y) const { return tiles[y * width + x]; }
    void set(int x, int y, Tile t) { tiles[y * width + x] = t; }
};

/// Authored layout grammar. `assets/data/campaign_layouts.json` selects one
/// grammar per campaign area; the generator only implements the verbs.
enum class LayoutStyle : uint8_t { Warren = 0, Halls, Ring, Gauntlet, Vault };

inline const char* layoutStyleName(LayoutStyle style) {
    switch (style) {
        case LayoutStyle::Warren:   return "warren";
        case LayoutStyle::Halls:    return "halls";
        case LayoutStyle::Ring:     return "ring";
        case LayoutStyle::Gauntlet: return "gauntlet";
        case LayoutStyle::Vault:    return "vault";
    }
    return "warren";
}

inline bool parseLayoutStyle(const std::string& value, LayoutStyle& out) {
    for (int i = 0; i <= (int)LayoutStyle::Vault; ++i) {
        const auto style = (LayoutStyle)i;
        if (value == layoutStyleName(style)) { out = style; return true; }
    }
    return false;
}

struct LayoutSpec {
    LayoutStyle style = LayoutStyle::Warren;
    int rooms = 0;           // 0 = use the caller's room count
    int minRoom = 6;
    int maxRoom = 14;
    int extraTreasure = 0;   // additional treasure rooms beyond the main one
    int loops = 0;           // extra non-adjacent connections
    int corridorWidth = 1;   // tiles wide
};

class DungeonGenerator {
public:
    DungeonGenerator(uint64_t seed, int width = 96, int height = 96)
        : rng_(seed), width_(width), height_(height) {}

    Dungeon generate(int numRooms = 10, int floor = 1, const LayoutSpec& spec = LayoutSpec{}) {
        Dungeon d;
        d.width = width_; d.height = height_;
        d.tiles.assign((size_t)width_ * height_, Tile::Void);

        const int roomTarget = spec.rooms > 0 ? spec.rooms : numRooms;
        const int minRoom = std::max(3, std::min(spec.minRoom, spec.maxRoom));
        const int maxRoom = std::max(minRoom, std::min(spec.maxRoom, width_ / 2));

        // 1) Carve rooms
        for (int i = 0; i < roomTarget; ++i) {
            int w = rng_.range(minRoom, maxRoom);
            int h = rng_.range(minRoom, maxRoom);
            int x = rng_.range(2, width_ - w - 2);
            int y = rng_.range(2, height_ - h - 2);
            Room r{x, y, w, h};
            bool overlap = false;
            for (auto& o : d.rooms)
                if (x < o.x + o.w + 2 && x + w + 2 > o.x &&
                    y < o.y + o.h + 2 && y + h + 2 > o.y) { overlap = true; break; }
            if (overlap) continue;
            d.rooms.push_back(r);
            for (int yy = y; yy < y + h; ++yy)
                for (int xx = x; xx < x + w; ++xx)
                    d.set(xx, yy, Tile::Floor);
        }

        // 2) Connect rooms. The grammar decides the shape: a chain (gauntlet),
        // a chain with a closing link (ring), or extra cross-links (halls).
        const int corridorWidth = std::max(1, std::min(3, spec.corridorWidth));
        auto carve = [&](int x, int y) {
            for (int dy = 0; dy < corridorWidth; ++dy)
                for (int dx = 0; dx < corridorWidth; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx > 0 && ny > 0 && nx < width_ - 1 && ny < height_ - 1)
                        d.set(nx, ny, Tile::Floor);
                }
        };
        auto connect = [&](const Room& a, const Room& b) {
            const int x1 = a.cx(), y1 = a.cy();
            const int x2 = b.cx(), y2 = b.cy();
            if (rng_.chance(0.5f)) {
                for (int x = std::min(x1, x2); x <= std::max(x1, x2); ++x) carve(x, y1);
                for (int y = std::min(y1, y2); y <= std::max(y1, y2); ++y) carve(x2, y);
            } else {
                for (int y = std::min(y1, y2); y <= std::max(y1, y2); ++y) carve(x1, y);
                for (int x = std::min(x1, x2); x <= std::max(x1, x2); ++x) carve(x, y2);
            }
            d.corridors.push_back({x1, y1, x2, y2});
        };
        for (size_t i = 1; i < d.rooms.size(); ++i)
            connect(d.rooms[i - 1], d.rooms[i]);

        if (spec.style == LayoutStyle::Ring && d.rooms.size() > 2)
            connect(d.rooms.back(), d.rooms.front());
        for (int i = 0; i < spec.loops && d.rooms.size() > 3; ++i) {
            const size_t a = (size_t)rng_.range(0, (int)d.rooms.size() - 1);
            size_t b = (size_t)rng_.range(0, (int)d.rooms.size() - 1);
            if (a == b) b = (b + 1) % d.rooms.size();
            connect(d.rooms[a], d.rooms[b]);
        }

        // 3) Walls around floor tiles
        for (int y = 0; y < height_; ++y) {
            for (int x = 0; x < width_; ++x) {
                if (d.at(x, y) != Tile::Floor) continue;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= width_ || ny >= height_) continue;
                        if (d.at(nx, ny) == Tile::Void) d.set(nx, ny, Tile::Wall);
                    }
            }
        }

        // 4) Designate spawn, boss, treasure
        if (!d.rooms.empty()) {
            d.spawnX = d.rooms.front().cx();
            d.spawnY = d.rooms.front().cy();
            d.set(d.spawnX, d.spawnY, Tile::Spawn);
            auto& boss = d.rooms.back();
            boss.isBoss = true;
            d.set(boss.cx(), boss.cy(), Tile::BossPad);
            if (d.rooms.size() >= 3) {
                auto& chest = d.rooms[d.rooms.size() / 2];
                chest.isTreasure = true;
                d.set(chest.cx(), chest.cy(), Tile::Chest);
            }
            // Vaults and halls author extra treasure rooms on top of the main
            // one. The mesh builder turns every Chest tile into a real chest.
            int added = 0;
            for (size_t i = 0; i + 1 < d.rooms.size() && added < spec.extraTreasure; ++i) {
                const size_t pick = (i * 2 + 1) % (d.rooms.size() - 1);
                Room& extra = d.rooms[pick];
                if (extra.isTreasure || extra.isBoss) continue;
                extra.isTreasure = true;
                d.set(extra.cx(), extra.cy(), Tile::Chest);
                ++added;
            }
        }

        // 5) Apply sigil affixes (escalating from floor)
        d.affixes = rollAffixes(floor);
        return d;
    }

private:
    std::vector<SigilAffix> rollAffixes(int floor) {
        std::vector<SigilAffix> pool = {
            {"sigil_pain", "Sigil of Pain", "Enemies deal +35% damage.", 1.0f, 1.0f, 1.0f, 1.0f},
            {"sigil_might", "Sigil of Might", "Enemies have +50% HP.", 1.0f, 1.5f, 1.0f, 1.0f},
            {"sigil_swiftness", "Sigil of Swiftness", "+25% player move speed, enemies +20% damage.", 1.0f, 1.0f, 1.0f, 1.25f},
            {"sigil_avarice", "Sigil of Avarice", "Loot quality +75%, enemies +30% HP.", 1.0f, 1.3f, 1.75f, 1.0f},
            {"sigil_inferno", "Sigil of Inferno", "All damage is fire. +20% damage to all.", 1.2f, 1.0f, 1.0f, 1.0f},
            {"sigil_frost", "Sigil of Frost", "Enemies move 30% slower. +10% damage.", 1.1f, 1.0f, 1.0f, 1.0f},
        };
        int count = 1 + floor / 5;
        std::vector<SigilAffix> out;
        for (int i = 0; i < count && !pool.empty(); ++i) {
            int idx = rng_.range(0, (int)pool.size() - 1);
            out.push_back(pool[idx]);
            pool.erase(pool.begin() + idx);
        }
        return out;
    }

    math::Random rng_;
    int width_, height_;
};

} // namespace dionite::world

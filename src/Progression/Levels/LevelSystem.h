// ============================================================================
// Dionite — Progression: XP / Level system
// ============================================================================
#pragma once
#include <cmath>

namespace dionite::progression {

class LevelSystem {
public:
    static int xpForLevel(int lvl) { return (int)(50 + lvl * lvl * 18); }

    bool addXp(int amount, int& level, int& xp, int& skillPoints,
               int* paragonLevel = nullptr, int* paragonPoints = nullptr) {
        xp += amount;
        bool dingedAny = false;
        while (xp >= xpForLevel(level)) {
            if (level >= 100) {
                if (!paragonLevel || !paragonPoints) { xp = 0; break; }
                xp -= xpForLevel(100);
                ++*paragonLevel;
                ++*paragonPoints;
                dingedAny = true;
                continue;
            }
            xp -= xpForLevel(level);
            level += 1;
            skillPoints += 1;
            dingedAny = true;
        }
        return dingedAny;
    }
};

} // namespace dionite::progression

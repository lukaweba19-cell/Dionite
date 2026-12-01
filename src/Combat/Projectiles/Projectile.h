// ============================================================================
// Dionite — Combat: Projectile entity (gravity-less, lifetime, on-hit callback)
// ============================================================================
#pragma once

#include "Combat/DamageType.h"
#include "Core/Math/Vector.h"
#include <string>
#include <vector>
#include <functional>

namespace dionite::combat {

struct Projectile {
    math::Vec3 position;
    math::Vec3 prevPosition;   // start of this step, for swept collisions
    math::Vec3 velocity;
    float damage = 0.f;
    DamageType damageType = DamageType::Physical;
    float radius = 6.f;
    float lifetime = 2.0f;
    int   pierce = 0;
    float explodeDmg = 0.f;
    float explodeRadius = 0.f;
    bool  alive = true;
    std::string color;
    std::string charmId;
    std::string ownerTag = "player"; // "player" or "enemy"
};

class ProjectilePool {
public:
    Projectile* spawn() {
        for (auto& p : pool_) if (!p.alive) { p = Projectile{}; p.alive = true; return &p; }
        pool_.emplace_back();
        auto& p = pool_.back();
        p.alive = true;
        return &p;
    }

    void update(float dt) {
        for (auto& p : pool_) {
            if (!p.alive) continue;
            p.prevPosition = p.position;
            p.position += p.velocity * dt;
            p.lifetime -= dt;
            if (p.lifetime <= 0) p.alive = false;
        }
    }

    template <typename Pred>
    void forEachAlive(Pred fn) {
        for (auto& p : pool_) if (p.alive) fn(p);
    }

    int activeCount() const {
        int n = 0;
        for (const auto& p : pool_) if (p.alive) ++n;
        return n;
    }

    void clear() { pool_.clear(); }
    // Safe to call while a forEachAlive callback is running: marks without
    // reallocating the pool.
    void killAll() { for (auto& p : pool_) p.alive = false; }

private:
    std::vector<Projectile> pool_;
};

} // namespace dionite::combat

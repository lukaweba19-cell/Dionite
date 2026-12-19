// ============================================================================
// Dionite — Player: 3D third-person orbit camera with a first-person toggle.
//
// The camera orbits the player on a spherical arm (yaw + pitch) and looks at a
// shoulder pivot above the player's feet. Look input rotates the orbit freely;
// movement is relative to the camera's horizontal forward direction. Toggling
// first person moves the eye to the player's head and looks along the same
// direction. Both modes feed the same view/projection matrices (a real
// perspective projection with depth), so the world is drawn in 3D.
// ============================================================================
#pragma once
#include "Core/Math/Vector.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Random.h"
#include <algorithm>
#include <cmath>

namespace dionite::player {

struct CameraConfig {
    float pitchDeg      = 12.f;   // orbit elevation; positive looks down at the player
    float yawDeg        = 180.f;  // initial orbit yaw (camera behind the hero, looking +Z at camp/town)
    float distance      = 4.1f;   // third-person orbit arm length (metres)
    float pivotHeight   = 1.36f;  // look-at height above the player's feet
    float eyeHeight     = 1.64f;  // first-person eye height above the feet
    float fovYRad       = 1.2217f; // 70 deg vertical FOV (wider, over-shoulder feel)
    float zNear         = 0.1f;
    float zFar          = 400.f;
    float smoothing     = 18.f;   // tighter follow so movement feels responsive
    float minPitchDeg   = -35.f;  // look up
    float maxPitchDeg   = 65.f;   // look down
    float maxYawDelta   = 360.f;  // free 360 degree orbit (legacy field name)
    bool  cinematicLerp = true;
};

class GameCamera {
public:
    GameCamera() {
        yawDeg_ = cfg_.yawDeg;
        pitchDeg_ = cfg_.pitchDeg;
    }

    /// Update the orbit / first-person eye. `feet` is the player's ground point.
    void follow(const math::Vec3& feet, float dt, math::Random& rng) {
        const float yawRad   = yawDeg_ * 0.01745329f;
        const float pitchRad = pitchDeg_ * 0.01745329f;
        const float cp = std::cos(pitchRad), sp = std::sin(pitchRad);
        const float sy = std::sin(yawRad),   cy = std::cos(yawRad);
        // Orbit arm: points from the look pivot to the camera.
        const math::Vec3 arm{ sy * cp, sp, cy * cp };
        const math::Vec3 viewDir{ -arm.x, -arm.y, -arm.z };

        math::Vec3 desired;
        math::Vec3 desiredLook;
        if (firstPerson_) {
            desired = feet + math::Vec3{ 0.f, cfg_.eyeHeight, 0.f } + viewDir * 0.08f;
            desiredLook = desired + viewDir * 10.f;
        } else {
            const math::Vec3 pivot = feet + math::Vec3{ 0.f, cfg_.pivotHeight, 0.f };
            desired = pivot + arm * cfg_.distance;
            desiredLook = pivot;
        }

        if (cfg_.cinematicLerp && !snap_) {
            const float rate = firstPerson_ ? cfg_.smoothing * 2.4f : cfg_.smoothing;
            const float t = 1.f - std::exp(-rate * dt);
            position_ = math::Vec3::lerp(position_, desired, t);
            lookAt_   = math::Vec3::lerp(lookAt_,   desiredLook, t);
        } else {
            position_ = desired;
            lookAt_   = desiredLook;
        }
        snap_ = false;

        if (shakeTime_ > 0.f) {
            shakeTime_ -= dt;
            float k = std::max(0.f, shakeTime_) * shakeIntensity_;
            shakeOffset_ = math::Vec3(rng.rangeF(-1.f, 1.f) * k,
                                      rng.rangeF(-1.f, 1.f) * k,
                                      rng.rangeF(-1.f, 1.f) * k);
        } else {
            shakeOffset_ = {};
        }
    }

    /// Rotate the orbit from look input (degrees). Free yaw, clamped pitch.
    void applyLook(float deltaYawDeg, float deltaPitchDeg) {
        yawDeg_ = wrapDeg(yawDeg_ + deltaYawDeg);
        pitchDeg_ = std::max(cfg_.minPitchDeg,
                             std::min(cfg_.maxPitchDeg, pitchDeg_ + deltaPitchDeg));
    }
    void applyUserYaw(float deltaDeg) { applyLook(deltaDeg, 0.f); }
    void resetUserYaw() {
        yawDeg_ = cfg_.yawDeg;
        pitchDeg_ = cfg_.pitchDeg;
    }

    void toggleFirstPerson() { setFirstPerson(!firstPerson_); }
    void setFirstPerson(bool on) {
        if (firstPerson_ == on) return;
        firstPerson_ = on;
        snap_ = true;
    }
    bool firstPerson() const { return firstPerson_; }
    float yawDeg() const { return yawDeg_; }
    float pitchDeg() const { return pitchDeg_; }

    /// Horizontal look direction (camera-relative forward).
    math::Vec3 forwardHoriz() const {
        const float r = yawDeg_ * 0.01745329f;
        return math::Vec3{ -std::sin(r), 0.f, -std::cos(r) };
    }
    /// Full 3D look direction including pitch (first-person crosshair).
    math::Vec3 forward() const {
        const float yr = yawDeg_ * 0.01745329f;
        const float pr = pitchDeg_ * 0.01745329f;
        const float cp = std::cos(pr);
        return math::Vec3{ -std::sin(yr) * cp, -std::sin(pr), -std::cos(yr) * cp };
    }

    /// Keep the eye above the terrain (open-world hills, cave floors).
    void clampAboveGround(float groundY, float clearance) {
        const float floorY = groundY + clearance;
        if (position_.y < floorY) position_.y = floorY;
    }

    /// Pull the third-person orbit in along its arm so walls never hide the
    /// player (dungeon rooms and narrow interiors).
    void clampOrbit(const math::Vec3& pivot, float maxDist) {
        if (firstPerson_) return;
        math::Vec3 off = position_ - pivot;
        const float len = off.length();
        if (len <= maxDist || len < 1e-4f) return;
        position_ = pivot + off * (maxDist / len);
        lookAt_ = pivot;
    }

    void shake(float seconds, float intensity = 4.f) {
        shakeTime_ = std::max(shakeTime_, seconds);
        shakeIntensity_ = std::max(shakeIntensity_, intensity);
    }

    math::Mat4 viewMatrix() const {
        return math::Mat4::lookAt(position_ + shakeOffset_, lookAt_ + shakeOffset_, {0,1,0});
    }
    math::Mat4 projMatrix(float aspect) const {
        return math::Mat4::perspective(cfg_.fovYRad, aspect, cfg_.zNear, cfg_.zFar);
    }

    // Project a screen click in NDC (-1..1) to a ray and intersect the y = 0
    // ground plane. Works for any orbit yaw/pitch and for first person.
    bool groundFromScreen(float ndcX, float ndcY, float aspect, math::Vec3& outWorld) const {
        math::Vec3 fwd  = (lookAt_ - position_).normalized();
        math::Vec3 right = fwd.cross({0,1,0}).normalized();
        math::Vec3 up   = right.cross(fwd).normalized();
        float t = std::tan(cfg_.fovYRad * 0.5f);
        math::Vec3 rayDir = (fwd + right * (ndcX * t * aspect) + up * (ndcY * t)).normalized();

        if (std::abs(rayDir.y) < 1e-4f) return false;
        float dist = -position_.y / rayDir.y;
        if (dist <= 0.f) return false;
        outWorld = position_ + rayDir * dist;
        return true;
    }

    math::Vec3 position() const { return position_ + shakeOffset_; }
    math::Vec3 lookAt()   const { return lookAt_ + shakeOffset_; }
    const CameraConfig& config() const { return cfg_; }
    CameraConfig& config() { return cfg_; }

private:
    static float wrapDeg(float deg) {
        while (deg > 180.f) deg -= 360.f;
        while (deg < -180.f) deg += 360.f;
        return deg;
    }

    CameraConfig cfg_;
    math::Vec3 position_{0, 4, -6};
    math::Vec3 lookAt_{0, 0, 0};
    math::Vec3 shakeOffset_{};
    float yawDeg_   = 35.f;
    float pitchDeg_ = 18.f;
    bool  firstPerson_ = false;
    bool  snap_ = true;
    float shakeTime_ = 0.f;
    float shakeIntensity_ = 0.f;
};

} // namespace dionite::player

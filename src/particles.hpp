#pragma once

#include "audio_fft.hpp"
#include "scene.hpp"

#include <random>
#include <vector>

namespace we {

struct ParticleInstance {
    float pos[3];
    float size[2];
    float rot;
    float color[4];
};

class ParticleSystem {
public:
    void init(const ParticleObjectDef& def);
    void update(float dt, const AudioSpectrum& audio, float cursorWorldX = 0.0f, float cursorWorldY = 0.0f, bool hasCursor = false);
    void setRuntimeTransform(bool visible, const Vec3& origin, const Vec3& scale, const Vec3& angles) {
        def_.visible = visible;
        def_.origin = origin;
        def_.scale = scale;
        def_.angles = angles;
    }
    const std::vector<ParticleInstance>& instances() const { return instances_; }
    const ParticleObjectDef& def() const { return def_; }

private:
    struct Particle {
        Vec3 pos{0, 0, 0};
        Vec3 vel{0, 0, 0};
        float age = 0.0f;
        float lifetime = 1.0f;
        float baseSize = 20.0f;
        float size = 20.0f;
        float rot = 0.0f;
        float angVel = 0.0f;
        Vec3 color{1, 1, 1};
        Vec3 baseColor{1, 1, 1};
        float baseAlpha = 1.0f;
        float alpha = 1.0f;
        float phase = 0.0f;
        std::vector<Vec2> trail;
        float trailTimer = 0.0f;
    };

    void spawnOne(const Vec3* overrideLocalPos = nullptr);
    float randRange(float a, float b);

    ParticleObjectDef def_;
    int maxCount_ = 200;
    float emitRate_ = 20.0f;
    float emitDistMin_ = 0.0f;
    float emitDistMax_ = 200.0f;
    Vec3 emitBoxMax_{100, 100, 0};
    bool isBoxEmitter_ = false;
    float emitAccum_ = 0.0f;

    // Initializer params
    float lifeMin_ = 1.0f, lifeMax_ = 3.0f;
    float sizeMin_ = 10.0f, sizeMax_ = 30.0f;
    Vec3 colorMin_{1, 1, 1}, colorMax_{1, 1, 1};
    Vec3 velMin_{-20, -20, 0}, velMax_{20, 20, 0};
    float alphaMin_ = 1.0f, alphaMax_ = 1.0f;
    bool hasRotRandom_ = false;
    bool hasAngVelRandom_ = false;

    // Operator params
    float drag_ = 0.0f;
    float angDrag_ = 0.05f;
    bool hasAlphaFade_ = false;
    float fadeInTime_ = 0.5f, fadeOutTime_ = 0.5f;
    bool hasSizeChange_ = false;
    float sizeStart_ = 1.0f, sizeEnd_ = 1.0f;
    bool hasColorChange_ = false;
    Vec3 colorStart_{1, 1, 1}, colorEnd_{1, 1, 1};
    bool hasOscAlpha_ = false;
    float oscAlphaFreq_ = 2.0f, oscAlphaScaleMin_ = 0.0f, oscAlphaScaleMax_ = 1.0f;
    bool hasOscSize_ = false;
    float oscSizeFreq_ = 2.0f, oscSizeScaleMin_ = 0.5f, oscSizeScaleMax_ = 1.5f;
    bool hasOscPos_ = false;
    float oscPosFreq_ = 1.5f, oscPosScale_ = 20.0f;
    bool hasTurbulence_ = false;
    float turbSpeed_ = 30.0f, turbScale_ = 0.01f;
    bool hasAttract_ = false;
    Vec3 attractOrigin_{0, 0, 0};
    float attractScale_ = 0.0f;
    float attractThreshold_ = 512.0f;
    bool hasVortex_ = false;
    float vortexDistInner_ = 200.0f;
    float vortexDistOuter_ = 600.0f;
    float vortexSpeedInner_ = 100.0f;
    float vortexSpeedOuter_ = 0.0f;
    bool vortexHasOuterSpeed_ = false;
    int vortexAudioMode_ = 0;
    Vec2 vortexAudioBounds_{0.0f, 1.0f};
    bool isSpriteTrail_ = false;
    bool isRopeTrail_ = false;
    bool isRope_ = false;
    bool isCursorLocked_ = false;
    bool cursorInitialized_ = false;
    Vec3 lastCursorLocal_{0, 0, 0};
    float trailLength_ = 0.02f;
    int ropeSegments_ = 16;

    std::vector<Particle> particles_;
    std::vector<ParticleInstance> instances_;
    std::mt19937 rng_{1337};
};

} // namespace we

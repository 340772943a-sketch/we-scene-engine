#include "particles.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace we {

namespace {
constexpr float kTwoPi = 6.28318530718f;

float jFloat(const nlohmann::json& j, const char* key, float def) {
    if (!j.is_object() || !j.contains(key) || j[key].is_null()) return def;
    return parseWeFloat(j[key], def);
}

int jInt(const nlohmann::json& j, const char* key, int def) {
    return (int)jFloat(j, key, (float)def);
}

std::string jStr(const nlohmann::json& j, const char* key, const std::string& def = "") {
    if (!j.is_object() || !j.contains(key) || !j[key].is_string()) return def;
    return j[key].get<std::string>();
}
}

float ParticleSystem::randRange(float a, float b) {
    if (a > b) std::swap(a, b);
    std::uniform_real_distribution<float> dist(a, b);
    return dist(rng_);
}

void ParticleSystem::init(const ParticleObjectDef& def) {
    def_ = def;
    rng_.seed(1337u + (unsigned)def.id * 7919u);

    const auto& pj = def.particleJson;
    if (pj.contains("controlpoint") && pj["controlpoint"].is_array() && !pj["controlpoint"].empty()) {
        int cpFlags = jInt(pj["controlpoint"][0], "flags", 0);
        if ((cpFlags & 1) != 0) isCursorLocked_ = true;
    }

    maxCount_ = jInt(pj, "maxcount", 200);
    if (maxCount_ <= 0) maxCount_ = 100;
    if (maxCount_ > 4000) maxCount_ = 4000;

    if (pj.contains("emitter") && pj["emitter"].is_array() && !pj["emitter"].empty()) {
        const auto& em = pj["emitter"][0];
        std::string ename = jStr(em, "name", "sphererandom");
        isBoxEmitter_ = (ename == "boxrandom");
        emitRate_ = jFloat(em, "rate", 20.0f);
        if (em.contains("distancemax") && em["distancemax"].is_string()) {
            emitBoxMax_ = parseWeVec3(em["distancemax"], {100, 100, 0});
            emitDistMax_ = std::max(emitBoxMax_.x, emitBoxMax_.y);
        } else {
            emitDistMax_ = jFloat(em, "distancemax", 200.0f);
        }
        emitDistMin_ = jFloat(em, "distancemin", 0.0f);
    }

    if (pj.contains("initializer") && pj["initializer"].is_array()) {
        for (const auto& ini : pj["initializer"]) {
            std::string n = jStr(ini, "name");
            if (n == "lifetimerandom") {
                lifeMin_ = jFloat(ini, "min", 1.0f);
                lifeMax_ = jFloat(ini, "max", 3.0f);
            } else if (n == "sizerandom") {
                sizeMin_ = jFloat(ini, "min", 10.0f);
                sizeMax_ = jFloat(ini, "max", 30.0f);
            } else if (n == "colorrandom") {
                if (ini.contains("min")) {
                    colorMin_ = parseWeVec3(ini["min"], {255, 255, 255});
                    if (colorMin_.x > 1.0f || colorMin_.y > 1.0f || colorMin_.z > 1.0f) {
                        colorMin_.x /= 255.0f; colorMin_.y /= 255.0f; colorMin_.z /= 255.0f;
                    }
                }
                if (ini.contains("max")) {
                    colorMax_ = parseWeVec3(ini["max"], {255, 255, 255});
                    if (colorMax_.x > 1.0f || colorMax_.y > 1.0f || colorMax_.z > 1.0f) {
                        colorMax_.x /= 255.0f; colorMax_.y /= 255.0f; colorMax_.z /= 255.0f;
                    }
                } else {
                    colorMax_ = colorMin_;
                }
            } else if (n == "velocityrandom") {
                if (ini.contains("min")) velMin_ = parseWeVec3(ini["min"], {-20, -20, 0});
                if (ini.contains("max")) velMax_ = parseWeVec3(ini["max"], {20, 20, 0});
            } else if (n == "alpharandom") {
                alphaMin_ = jFloat(ini, "min", 1.0f);
                alphaMax_ = jFloat(ini, "max", 1.0f);
            } else if (n == "rotationrandom") {
                hasRotRandom_ = true;
            } else if (n == "angularvelocityrandom") {
                hasAngVelRandom_ = true;
            }
        }
    }

    if (pj.contains("operator") && pj["operator"].is_array()) {
        for (const auto& op : pj["operator"]) {
            std::string n = jStr(op, "name");
            if (n == "movement") {
                drag_ = jFloat(op, "drag", 0.0f);
            } else if (n == "angularmovement") {
                angDrag_ = jFloat(op, "drag", 0.05f);
            } else if (n == "alphafade") {
                hasAlphaFade_ = true;
                fadeInTime_ = jFloat(op, "fadeintime", 0.5f);
                fadeOutTime_ = jFloat(op, "fadeouttime", 0.5f);
            } else if (n == "sizechange") {
                hasSizeChange_ = true;
                sizeStart_ = jFloat(op, "startvalue", 1.0f);
                sizeEnd_ = jFloat(op, "endvalue", 1.0f);
            } else if (n == "colorchange") {
                hasColorChange_ = true;
                if (op.contains("startvalue")) colorStart_ = parseWeVec3(op["startvalue"], {1, 1, 1});
                if (op.contains("endvalue")) colorEnd_ = parseWeVec3(op["endvalue"], {1, 1, 1});
                if (colorStart_.x > 1.0f || colorStart_.y > 1.0f || colorStart_.z > 1.0f) {
                    colorStart_.x /= 255.0f; colorStart_.y /= 255.0f; colorStart_.z /= 255.0f;
                }
                if (colorEnd_.x > 1.0f || colorEnd_.y > 1.0f || colorEnd_.z > 1.0f) {
                    colorEnd_.x /= 255.0f; colorEnd_.y /= 255.0f; colorEnd_.z /= 255.0f;
                }
            } else if (n == "oscillatealpha") {
                hasOscAlpha_ = true;
                oscAlphaFreq_ = jFloat(op, "frequencymin", jFloat(op, "frequency", 2.0f));
                oscAlphaScaleMin_ = jFloat(op, "scalemin", 0.2f);
                oscAlphaScaleMax_ = jFloat(op, "scalemax", 1.0f);
            } else if (n == "oscillatesize") {
                hasOscSize_ = true;
                oscSizeFreq_ = jFloat(op, "frequencymin", jFloat(op, "frequency", 2.0f));
                oscSizeScaleMin_ = jFloat(op, "scalemin", 0.5f);
                oscSizeScaleMax_ = jFloat(op, "scalemax", 1.5f);
            } else if (n == "oscillateposition") {
                hasOscPos_ = true;
                oscPosFreq_ = jFloat(op, "frequencymin", jFloat(op, "frequency", 1.5f));
                oscPosScale_ = jFloat(op, "scalemax", jFloat(op, "scalemin", 25.0f));
            } else if (n == "turbulence") {
                hasTurbulence_ = true;
                turbSpeed_ = jFloat(op, "speedmax", jFloat(op, "speedmin", 40.0f));
                turbScale_ = jFloat(op, "scale", 0.01f);
            } else if (n == "controlpointattract") {
                hasAttract_ = true;
                if (op.contains("origin")) attractOrigin_ = parseWeVec3(op["origin"], {0, 0, 0});
                attractScale_ = jFloat(op, "scale", 0.0f);
                attractThreshold_ = jFloat(op, "threshold", 512.0f);
            } else if (n == "vortex_v2" || n == "vortex") {
                hasVortex_ = true;
                vortexDistInner_ = jFloat(op, "distanceinner", 200.0f);
                vortexDistOuter_ = jFloat(op, "distanceouter", 600.0f);
                vortexSpeedInner_ = jFloat(op, "speedinner", 100.0f);
                if (op.contains("speedouter")) {
                    vortexSpeedOuter_ = jFloat(op, "speedouter", 0.0f);
                    vortexHasOuterSpeed_ = true;
                }
                vortexAudioMode_ = jInt(op, "audioprocessingmode", 0);
                if (op.contains("audioprocessingbounds")) {
                    vortexAudioBounds_ = parseWeVec2(op["audioprocessingbounds"], {0.0f, 1.0f});
                }
            } else if (!n.empty()) {
                std::cerr << "[Unsupported] Particle \"" << def.name << "\": unsupported operator \"" << n << "\"\n";
            }
        }
    }

    if (pj.contains("renderer") && pj["renderer"].is_array() && !pj["renderer"].empty()) {
        const auto& r = pj["renderer"][0];
        std::string rname = jStr(r, "name");
        if (rname == "spritetrail") {
            isSpriteTrail_ = true;
            trailLength_ = jFloat(r, "length", 0.02f);
        } else if (rname == "rope") {
            isRope_ = true;
            trailLength_ = jFloat(r, "length", 10.0f);
        } else if (rname == "ropetrail") {
            isRopeTrail_ = true;
            trailLength_ = jFloat(r, "length", 10.0f);
            ropeSegments_ = std::clamp(jInt(r, "segments", 16), 4, 24);
        } else if (!rname.empty() && rname != "sprite") {
            std::cerr << "[Unsupported] Particle \"" << def.name << "\": unsupported renderer \"" << rname << "\"\n";
        }
    }

    // Pre-warm simulation if starttime > 0 (skip for cursor-locked trails so nothing piles up before cursor moves)
    float startTime = jFloat(pj, "starttime", 0.0f);
    if (startTime > 0.0f && !isCursorLocked_) {
        AudioSpectrum silent{};
        int steps = isRopeTrail_ ? std::min(300, std::max(60, (int)(startTime * 2.0f))) : std::min(120, (int)(startTime * 20.0f));
        float stepDt = std::min(0.1f, startTime / std::max(1, steps));
        for (int i = 0; i < steps; ++i) {
            update(stepDt, silent);
        }
    }
}

void ParticleSystem::spawnOne(const Vec3* overrideLocalPos) {
    Particle p;
    if (overrideLocalPos) {
        p.pos = *overrideLocalPos;
        if (emitDistMax_ > 0.0f) {
            float angle = randRange(0.0f, kTwoPi);
            float r = randRange(emitDistMin_, emitDistMax_);
            p.pos.x += std::cos(angle) * r;
            p.pos.y += std::sin(angle) * r;
        }
    } else if (isBoxEmitter_) {
        p.pos = {
            randRange(-emitBoxMax_.x, emitBoxMax_.x),
            randRange(-emitBoxMax_.y, emitBoxMax_.y),
            0.0f
        };
    } else {
        float angle = randRange(0.0f, kTwoPi);
        float r = randRange(emitDistMin_, emitDistMax_);
        p.pos = {std::cos(angle) * r, std::sin(angle) * r, 0.0f};
    }
    p.vel = {
        randRange(velMin_.x, velMax_.x),
        randRange(velMin_.y, velMax_.y),
        0.0f
    };
    p.lifetime = std::max(0.1f, randRange(lifeMin_, lifeMax_));
    p.age = 0.0f;
    p.baseSize = randRange(sizeMin_, sizeMax_);
    p.size = p.baseSize;
    p.rot = hasRotRandom_ ? randRange(0.0f, kTwoPi) : 0.0f;
    p.angVel = hasAngVelRandom_ ? randRange(-3.0f, 3.0f) : 0.0f;
    p.color = {
        randRange(colorMin_.x, colorMax_.x),
        randRange(colorMin_.y, colorMax_.y),
        randRange(colorMin_.z, colorMax_.z)
    };
    if (def_.hasOverrideColor) {
        p.color.x *= def_.overrideColor.x;
        p.color.y *= def_.overrideColor.y;
        p.color.z *= def_.overrideColor.z;
    }
    p.baseColor = p.color;
    p.phase = randRange(0.0f, kTwoPi);
    p.baseAlpha = randRange(alphaMin_, alphaMax_) * def_.overrideAlpha;
    p.alpha = p.baseAlpha;
    if (isRopeTrail_) {
        p.trail.push_back({p.pos.x, p.pos.y});
    }
    particles_.push_back(std::move(p));
}

void ParticleSystem::update(float dt, const AudioSpectrum& audio, float cursorWorldX, float cursorWorldY, bool hasCursor) {
    if (!def_.visible) {
        instances_.clear();
        return;
    }
    dt = std::clamp(dt, 0.0f, 0.1f);

    if (isCursorLocked_) {
        if (hasCursor) {
            float invSx = (std::abs(def_.scale.x) > 1e-4f) ? (1.0f / def_.scale.x) : 1.0f;
            float invSy = (std::abs(def_.scale.y) > 1e-4f) ? (1.0f / def_.scale.y) : 1.0f;
            Vec3 localCursor{(cursorWorldX - def_.origin.x) * invSx, (cursorWorldY - def_.origin.y) * invSy, 0.0f};
            if (!cursorInitialized_) {
                lastCursorLocal_ = localCursor;
                cursorInitialized_ = true;
            } else {
                float dx = localCursor.x - lastCursorLocal_.x;
                float dy = localCursor.y - lastCursorLocal_.y;
                float moveDist = std::sqrt(dx * dx + dy * dy);
                if (moveDist > 2.0f) {
                    int steps = std::clamp((int)std::ceil(moveDist / 14.0f), 1, 8);
                    for (int s = 1; s <= steps; ++s) {
                        float t = (float)s / (float)steps;
                        Vec3 pt{lastCursorLocal_.x + dx * t, lastCursorLocal_.y + dy * t, 0.0f};
                        if ((int)particles_.size() >= maxCount_ && !particles_.empty()) {
                            particles_.erase(particles_.begin());
                        }
                        spawnOne(&pt);
                    }
                    lastCursorLocal_ = localCursor;
                }
            }
        }
    } else {
        float rateMult = def_.overrideRate;
        if (def_.rateAudioScript.enabled) {
            int f = std::clamp(def_.rateAudioScript.frequency, 0, 15);
            float avg = 0.5f * (audio.left16[f] + audio.right16[f]);
            float delta = avg - def_.rateAudioScript.smoothState;
            def_.rateAudioScript.smoothState += delta * std::min(1.0f, dt * def_.rateAudioScript.smoothing);
            def_.rateAudioScript.smoothState = std::clamp(def_.rateAudioScript.smoothState, 0.0f, 1.0f);
            float valDelta = def_.rateAudioScript.maxValue - def_.rateAudioScript.minValue;
            rateMult = def_.rateAudioScript.baseValue * (def_.rateAudioScript.smoothState * valDelta + def_.rateAudioScript.minValue);
        }

        emitAccum_ += emitRate_ * rateMult * dt;
        while (emitAccum_ >= 1.0f && (int)particles_.size() < maxCount_) {
            spawnOne();
            emitAccum_ -= 1.0f;
        }
        if ((int)particles_.size() >= maxCount_) emitAccum_ = 0.0f;
    }

    // Audio boost for vortex
    float vortexAudioFactor = 1.0f;
    if (vortexAudioMode_ > 0) {
        float avg = 0.5f * (audio.left16[0] + audio.right16[0] + audio.left16[1] + audio.right16[1]) * 0.5f;
        float t = std::clamp((avg - vortexAudioBounds_.x) / std::max(0.01f, vortexAudioBounds_.y - vortexAudioBounds_.x), 0.0f, 1.0f);
        vortexAudioFactor = 0.35f + t * 1.65f;
    }

    size_t writeIdx = 0;
    for (size_t i = 0; i < particles_.size(); ++i) {
        auto& p = particles_[i];
        p.age += dt;
        if (p.age >= p.lifetime) continue;

        float lifeT = p.age / p.lifetime;

        // Attract / repel from control point
        if (hasAttract_) {
            float dx = attractOrigin_.x - p.pos.x;
            float dy = attractOrigin_.y - p.pos.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist > 1.0f && dist < attractThreshold_) {
                float force = attractScale_ / dist;
                p.vel.x += dx * force * dt;
                p.vel.y += dy * force * dt;
            }
        }

        // Vortex
        if (hasVortex_) {
            float dx = p.pos.x;
            float dy = p.pos.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist > 1.0f && dist < vortexDistOuter_) {
                float t = std::clamp((dist - vortexDistInner_) / std::max(1.0f, vortexDistOuter_ - vortexDistInner_), 0.0f, 1.0f);
                float speed = vortexHasOuterSpeed_
                    ? (vortexSpeedInner_ + (vortexSpeedOuter_ - vortexSpeedInner_) * t)
                    : (vortexSpeedInner_ * (1.0f - t));
                float tx = -dy / dist;
                float ty = dx / dist;
                p.vel.x += tx * speed * vortexAudioFactor * dt;
                p.vel.y += ty * speed * vortexAudioFactor * dt;
            }
        }

        // Turbulence & position oscillation
        if (hasTurbulence_) {
            float tx = std::sin(p.pos.y * turbScale_ + p.age * 1.7f + p.phase);
            float ty = std::cos(p.pos.x * turbScale_ + p.age * 1.3f + p.phase);
            p.vel.x += tx * turbSpeed_ * dt;
            p.vel.y += ty * turbSpeed_ * dt;
        }
        if (hasOscPos_) {
            p.pos.x += std::sin(p.age * oscPosFreq_ + p.phase) * oscPosScale_ * dt;
        }

        // Drag + integrate
        float damp = std::exp(-drag_ * dt);
        p.vel.x *= damp;
        p.vel.y *= damp;
        p.pos.x += p.vel.x * dt;
        p.pos.y += p.vel.y * dt;

        // Record ropetrail history
        if (isRopeTrail_) {
            float sampleInterval = std::max(0.03f, trailLength_ / std::max(4.0f, (float)ropeSegments_) * 0.25f);
            p.trailTimer += dt;
            if (p.trailTimer >= sampleInterval || p.trail.empty()) {
                p.trailTimer = 0.0f;
                p.trail.push_back({p.pos.x, p.pos.y});
                if ((int)p.trail.size() > ropeSegments_) {
                    p.trail.erase(p.trail.begin());
                }
            } else {
                p.trail.back() = {p.pos.x, p.pos.y};
            }
        }

        p.angVel *= std::max(0.0f, 1.0f - angDrag_ * dt);
        p.rot += p.angVel * dt;

        // Size & color change
        float sizeMul = 1.0f;
        if (hasSizeChange_) {
            sizeMul *= sizeStart_ + (sizeEnd_ - sizeStart_) * lifeT;
        }
        if (hasOscSize_) {
            float s = 0.5f + 0.5f * std::sin(p.age * oscSizeFreq_ + p.phase);
            sizeMul *= (oscSizeScaleMin_ + (oscSizeScaleMax_ - oscSizeScaleMin_) * s);
        }
        if (hasSizeChange_ || hasOscSize_) {
            p.size = p.baseSize * sizeMul;
        }
        if (hasColorChange_) {
            p.color.x = p.baseColor.x * (colorStart_.x + (colorEnd_.x - colorStart_.x) * lifeT);
            p.color.y = p.baseColor.y * (colorStart_.y + (colorEnd_.y - colorStart_.y) * lifeT);
            p.color.z = p.baseColor.z * (colorStart_.z + (colorEnd_.z - colorStart_.z) * lifeT);
        }

        // Alpha fade & oscillation
        float alphaMul = 1.0f;
        if (hasAlphaFade_) {
            if (fadeInTime_ > 0.001f && lifeT < fadeInTime_) {
                alphaMul = lifeT / fadeInTime_;
            } else if (fadeOutTime_ < 0.999f && lifeT > fadeOutTime_) {
                alphaMul = (1.0f - lifeT) / (1.0f - fadeOutTime_);
            }
        }
        if (hasOscAlpha_) {
            float s = 0.5f + 0.5f * std::sin(p.age * oscAlphaFreq_ + p.phase);
            alphaMul *= (oscAlphaScaleMin_ + (oscAlphaScaleMax_ - oscAlphaScaleMin_) * s);
        }
        p.alpha = p.baseAlpha * std::clamp(alphaMul, 0.0f, 1.0f);

        particles_[writeIdx++] = p;
    }
    particles_.resize(writeIdx);

    // Build GPU instance buffer
    instances_.clear();
    if (isRope_) {
        if (particles_.size() >= 2) {
            instances_.reserve(particles_.size() - 1);
            float scaleMax = std::max(std::abs(def_.scale.x), std::abs(def_.scale.y));
            for (size_t i = 0; i + 1 < particles_.size(); ++i) {
                const auto& p0 = particles_[i];
                const auto& p1 = particles_[i + 1];
                float x0 = def_.origin.x + p0.pos.x * def_.scale.x;
                float y0 = def_.origin.y + p0.pos.y * def_.scale.y;
                float x1 = def_.origin.x + p1.pos.x * def_.scale.x;
                float y1 = def_.origin.y + p1.pos.y * def_.scale.y;
                float dx = x1 - x0;
                float dy = y1 - y0;
                float segLen = std::sqrt(dx * dx + dy * dy);
                if (segLen < 0.5f || segLen > 600.0f) continue;

                float ageFade = std::clamp(1.0f - (p1.age / std::max(0.05f, p1.lifetime)), 0.0f, 1.0f);
                float thickness = std::max(6.0f, p1.size * scaleMax * (0.35f + 0.65f * ageFade) * 2.2f);
                ParticleInstance inst;
                inst.pos[0] = (x0 + x1) * 0.5f;
                inst.pos[1] = (y0 + y1) * 0.5f;
                inst.pos[2] = def_.origin.z;
                // Align vertical trail textures (e.g. 流星.png) along the rope tangent
                inst.size[0] = thickness;
                inst.size[1] = segLen + thickness * 0.6f;
                inst.rot = std::atan2(dy, dx) - 1.5707963f;
                inst.color[0] = p1.color.x;
                inst.color[1] = p1.color.y;
                inst.color[2] = p1.color.z;
                inst.color[3] = std::clamp(std::min(p0.alpha, p1.alpha), 0.0f, 1.0f);
                instances_.push_back(inst);
            }
        }
    } else if (isRopeTrail_) {
        instances_.reserve(particles_.size() * (size_t)std::max(1, ropeSegments_ - 1));
        for (const auto& p : particles_) {
            if (p.trail.size() < 2) continue;
            float thickness = std::max(2.0f, p.size * std::max(std::abs(def_.scale.x), std::abs(def_.scale.y)) * 2.5f);
            size_t n = p.trail.size();
            for (size_t k = 0; k + 1 < n; ++k) {
                float x0 = def_.origin.x + p.trail[k].x * def_.scale.x;
                float y0 = def_.origin.y + p.trail[k].y * def_.scale.y;
                float x1 = def_.origin.x + p.trail[k + 1].x * def_.scale.x;
                float y1 = def_.origin.y + p.trail[k + 1].y * def_.scale.y;
                float dx = x1 - x0;
                float dy = y1 - y0;
                float segLen = std::sqrt(dx * dx + dy * dy);
                if (segLen < 0.5f || segLen > 800.0f) continue;

                float tailFade = (float)(k + 1) / (float)n;
                ParticleInstance inst;
                inst.pos[0] = (x0 + x1) * 0.5f;
                inst.pos[1] = (y0 + y1) * 0.5f;
                inst.pos[2] = def_.origin.z;
                inst.size[0] = segLen + thickness * 0.5f;
                inst.size[1] = thickness * (0.4f + 0.6f * tailFade);
                inst.rot = std::atan2(dy, dx);
                inst.color[0] = p.color.x;
                inst.color[1] = p.color.y;
                inst.color[2] = p.color.z;
                inst.color[3] = std::clamp(p.alpha * tailFade, 0.0f, 1.0f);
                instances_.push_back(inst);
            }
        }
    } else {
        instances_.resize(particles_.size());
        for (size_t i = 0; i < particles_.size(); ++i) {
            const auto& p = particles_[i];
            auto& inst = instances_[i];
            inst.pos[0] = def_.origin.x + p.pos.x * def_.scale.x;
            inst.pos[1] = def_.origin.y + p.pos.y * def_.scale.y;
            inst.pos[2] = def_.origin.z;

            float sx = p.size * def_.scale.x;
            float sy = p.size * def_.scale.y;
            float rot = p.rot;
            if (isSpriteTrail_) {
                float speed = std::sqrt(p.vel.x * p.vel.x + p.vel.y * p.vel.y);
                if (speed > 1.0f) {
                    rot = std::atan2(p.vel.y, p.vel.x);
                    sx = std::max(sx, sx * (1.0f + speed * trailLength_ * 0.25f));
                }
            }
            inst.size[0] = sx;
            inst.size[1] = sy;
            inst.rot = rot;
            inst.color[0] = p.color.x;
            inst.color[1] = p.color.y;
            inst.color[2] = p.color.z;
            inst.color[3] = p.alpha;
        }
    }
}

} // namespace we

#pragma once

#include "audio_fft.hpp"
#include "scene.hpp"

#include <QJSEngine>
#include <QJSValue>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace we {

struct LiveNodeState {
    int id = -1;
    int parent = -1;
    int parentIdx = -1;
    uint8_t visitState = 0;
    std::string name;

    // Local (script-writable) properties
    bool localVisible = true;
    float localAlpha = 1.0f;
    Vec3 localOrigin{0, 0, 0};
    Vec3 localScale{1, 1, 1};
    Vec3 localAngles{0, 0, 0};
    Vec3 localColor{1, 1, 1};
    Vec2 size{100.0f, 100.0f};
    std::string localText;
    bool hasWorkingTextScript = false;
    int textureFrame = -1; // -1 = auto animate, >= 0 = script-selected frame

    // Resolved world properties (computed from parent chain each frame)
    bool worldVisible = true;
    Vec3 worldOrigin{0, 0, 0};
    Vec3 worldScale{1, 1, 1};
    Vec3 worldAngles{0, 0, 0};

    // Live JS layer proxy for cross-layer mutations (e.g. thisScene.getLayer("night").visible = true)
    QJSValue jsLayerObj;
    bool lastJsVisible = true;
    float lastJsAlpha = 1.0f;
    bool watched = false;
};

class SceneScriptEngine {
public:
    void init(const SceneData& scene);
    void update(double dt, double elapsedTime, const AudioSpectrum& audio, float pointerX, float pointerY, bool pointerDown = false);

    bool hasScripts() const { return !compiledScripts_.empty(); }
    const LiveNodeState* findNode(int id) const;

private:
    struct CompiledScript {
        int objectId = -1;
        size_t nodeIdx = 0;
        std::string propName; // "visible", "alpha", "origin", "scale", "angles", "color", "text"
        QJSValue initFn;
        QJSValue updateFn;
        QJSValue applyUserPropsFn;
        QJSValue cursorDownFn;
        QJSValue cursorUpFn;
        QJSValue cursorMoveFn;
        bool failed = false;
    };

    void resolveAllWorldTransforms();
    void markWatched(size_t idx);
    void drainWatchQueue();
    QJSValue readPropAsJS(const LiveNodeState& node, const std::string& prop);
    void writeJSToProp(LiveNodeState& node, const std::string& prop, const QJSValue& val);

    std::unique_ptr<QJSEngine> js_;
    QJSValue jsGlobalObj_;
    QJSValue jsEngineObj_;
    QJSValue jsInputObj_;
    QJSValue jsCursorScreenPos_;
    QJSValue jsCursorWorldPos_;
    QJSValue jsWatchQueue_;
    QJSValue jsAudio16L_, jsAudio16R_, jsAudio16A_;
    QJSValue jsAudio32L_, jsAudio32R_, jsAudio32A_;
    QJSValue jsAudio64L_, jsAudio64R_, jsAudio64A_;
    QJSValue jsVec2Ctor_;
    QJSValue jsVec3Ctor_;

    int orthoW_ = 1920;
    int orthoH_ = 1080;
    bool prevPointerDown_ = false;
    float prevPointerX_ = 0.5f;
    float prevPointerY_ = 0.5f;
    bool prevAudioSilent_ = false;
    int lastWatchQueueLen_ = 0;
    std::vector<LiveNodeState> nodePool_;
    std::unordered_map<int, size_t> idToIdx_;
    std::vector<size_t> watchedIndices_;
    std::vector<CompiledScript> compiledScripts_;
};

} // namespace we

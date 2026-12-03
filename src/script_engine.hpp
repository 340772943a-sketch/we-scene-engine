#pragma once

#include "audio_fft.hpp"
#include "scene.hpp"

#include <QJSEngine>
#include <QJSValue>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace we {

struct LiveNodeState {
    int id = -1;
    int parent = -1;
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

    // Resolved world properties (computed from parent chain each frame)
    bool worldVisible = true;
    Vec3 worldOrigin{0, 0, 0};
    Vec3 worldScale{1, 1, 1};
    Vec3 worldAngles{0, 0, 0};

    // Live JS layer proxy for cross-layer mutations (e.g. thisScene.getLayer("night").visible = true)
    QJSValue jsLayerObj;
    bool lastJsVisible = true;
    float lastJsAlpha = 1.0f;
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
    QJSValue readPropAsJS(const LiveNodeState& node, const std::string& prop);
    void writeJSToProp(LiveNodeState& node, const std::string& prop, const QJSValue& val);

    std::unique_ptr<QJSEngine> js_;
    QJSValue jsEngineObj_;
    QJSValue jsInputObj_;
    QJSValue jsAudio16_;
    QJSValue jsAudio32_;
    QJSValue jsAudio64_;
    QJSValue jsVec2Ctor_;
    QJSValue jsVec3Ctor_;

    int orthoW_ = 1920;
    int orthoH_ = 1080;
    bool prevPointerDown_ = false;
    float prevPointerX_ = 0.5f;
    float prevPointerY_ = 0.5f;
    std::unordered_map<int, LiveNodeState> nodes_;
    std::vector<int> nodeOrder_;
    std::vector<CompiledScript> compiledScripts_;
};

} // namespace we

#pragma once

#include "mdl.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace we {

struct Vec2 { float x = 0, y = 0; };
struct Vec3 { float x = 0, y = 0, z = 0; };

struct AudioScriptBinding {
    bool enabled = false;
    int frequency = 0;
    float smoothing = 15.0f;
    float minValue = 0.8f;
    float maxValue = 1.2f;
    float baseValue = 1.0f;
    float smoothState = 0.0f;
};

struct EffectFboDef {
    std::string name;
    int scale = 1;
    int fit = 0;
};

struct EffectPassDef {
    std::string shaderName; // e.g. "effects/shake"
    std::string blending = "normal";
    std::string target; // empty = default pingPong output, else named custom FBO
    std::map<int, std::string> binds; // texture unit -> "previous" or custom FBO name
    std::map<std::string, int> combos;
    std::map<std::string, nlohmann::json> constantShaderValues;
    std::map<std::string, AudioScriptBinding> audioScripts;
    std::vector<std::string> textures; // index 0 is usually null (FBO input)
};

struct EffectDef {
    std::string file;
    bool visible = true;
    std::vector<EffectFboDef> fbos;
    std::vector<EffectPassDef> passes;
};

struct ImageObjectDef {
    int id = 0;
    int renderOrder = 0;
    std::string name;
    bool visible = true;
    Vec3 origin{0, 0, 0};
    Vec3 scale{1, 1, 1};
    Vec3 angles{0, 0, 0};
    Vec2 size{1920, 1080};
    std::string alignment = "center";
    float alpha = 1.0f;
    Vec3 color{1, 1, 1};
    int colorBlendMode = 0; // Wallpaper Engine object-level blend mode (0=normal, 2=multiply, 7=screen, 9/31=additive)
    std::string blending = "translucent";
    std::string baseTexture; // e.g. "1758183063"
    bool isComposeLayer = false;
    bool isFullscreenLayer = false;
    bool isSolidLayer = false;
    bool hadEffects = false;
    std::string puppetFile;  // e.g. "models/导出初音_puppet.mdl"
    Vec2 cropOffset{0, 0};
    std::vector<AnimationLayerDef> animationLayers;
    std::vector<EffectDef> effects;
};

struct ModelObjectDef {
    int id = 0;
    int renderOrder = 0;
    std::string name;
    bool visible = true;
    Vec3 origin{0, 0, 0};
    Vec3 scale{1, 1, 1};
    Vec3 angles{0, 0, 0};
    float alpha = 1.0f;
    Vec3 color{1, 1, 1};
    std::string modelFile;
    std::string blending = "normal";
    std::string baseTexture;
};

struct ParticleObjectDef {
    int id = 0;
    int renderOrder = 0;
    std::string name;
    bool visible = true;
    Vec3 origin{0, 0, 0};
    Vec3 scale{1, 1, 1};
    Vec3 angles{0, 0, 0};
    std::string particleFile;
    std::string materialFile;
    std::string textureName;
    std::string blending = "translucent";
    float overbright = 1.0f;
    float overrideAlpha = 1.0f;
    Vec3 overrideColor{1, 1, 1};
    bool hasOverrideColor = false;
    float overrideRate = 1.0f;
    AudioScriptBinding rateAudioScript;
    nlohmann::json particleJson;
};

struct SceneGeneral {
    bool isPerspective = false;
    int orthoWidth = 1920;
    int orthoHeight = 1080;
    Vec3 cameraEye{0.0f, 0.0f, 10.0f};
    Vec3 cameraCenter{0.0f, 0.0f, 0.0f};
    Vec3 cameraUp{0.0f, 1.0f, 0.0f};
    float fov = 50.0f;
    float nearZ = 0.01f;
    float farZ = 10000.0f;
    Vec3 clearColor{0, 0, 0};
    bool clearEnabled = true;
    bool bloom = false;
    float bloomStrength = 1.0f;
    float bloomThreshold = 0.65f;
    Vec3 bloomTint{1, 1, 1};
    bool cameraParallax = false;
    float cameraParallaxAmount = 0.5f;
    float cameraParallaxMouseInfluence = 0.5f;
};

struct TextObjectDef {
    int id = 0;
    int renderOrder = 0;
    std::string name;
    bool visible = true;
    Vec3 origin{0, 0, 0};
    Vec3 scale{1, 1, 1};
    Vec3 angles{0, 0, 0};
    float alpha = 1.0f;
    Vec3 color{1, 1, 1};
    float pointSize = 48.0f;
    std::string text;
    std::string fontFile;
    std::string clockMode; // "", "hm", "hms", "date", "weekday", "weekday_zh", "datetime"
    std::string hAlign = "center";
    std::string vAlign = "center";
    bool hasTextScript = false;
};

struct SceneNodeDef {
    int id = -1;
    int parent = -1;
    std::string name;
    bool visible = true;
    float alpha = 1.0f;
    Vec3 origin{0, 0, 0};
    Vec3 scale{1, 1, 1};
    Vec3 angles{0, 0, 0};
    Vec3 color{1, 1, 1};
    Vec2 size{100.0f, 100.0f};
    std::string text;
};

struct ScriptBinding {
    int objectId = -1;
    std::string propName;
    std::string code;
    nlohmann::json scriptProperties = nlohmann::json::object();
};

struct SceneData {
    std::filesystem::path rootDir;
    SceneGeneral general;
    std::vector<ImageObjectDef> images;
    std::vector<ModelObjectDef> models;
    std::vector<ParticleObjectDef> particles;
    std::vector<TextObjectDef> texts;
    std::vector<SceneNodeDef> nodes;
    std::vector<ScriptBinding> scripts;
    nlohmann::json resolvedUserProps = nlohmann::json::object();
};

bool loadScene(
    const std::filesystem::path& sceneDir,
    SceneData& outScene,
    std::string& errOut,
    const nlohmann::json& propOverrides = nlohmann::json::object());

// Utility parsers & 3D math helpers
void makeEulerMat3(float r[3][3], const Vec3& angles);
Vec3 rotateEuler(const Vec3& v, const Vec3& angles);
bool parseWeBool(const nlohmann::json& j, bool defaultVal = true);
float parseWeFloat(const nlohmann::json& j, float defaultVal = 0.0f);
Vec2 parseWeVec2(const nlohmann::json& j, Vec2 defaultVal = {0, 0});
Vec3 parseWeVec3(const nlohmann::json& j, Vec3 defaultVal = {0, 0, 0});
AudioScriptBinding parseAudioScript(const nlohmann::json& j);

} // namespace we

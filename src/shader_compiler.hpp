#pragma once

#include <QOpenGLFunctions_3_3_Core>
#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace we {

struct UniformMeta {
    std::string glslName;
    std::string type;        // float, int, vec2, vec3, vec4, sampler2D, mat4, ...
    std::string materialKey; // from // {"material": "..."}
    std::string defaultTex;  // for sampler2D: e.g. "util/noise", "util/black"
    std::string comboName;   // for sampler2D: e.g. "MASK", "TIMEOFFSET"
    nlohmann::json defaultValue;
    int textureUnit = -1;    // for g_Texture0..g_Texture7
};

struct CompiledShader {
    GLuint program = 0;
    std::vector<UniformMeta> uniforms;
    std::unordered_map<std::string, std::string> materialKeyToUniform;
    std::unordered_map<int, UniformMeta> textureSlots;
    std::string errorLog;
};

struct ShaderCompileRequest {
    std::filesystem::path sceneRoot;
    std::string vertPath;
    std::string fragPath;
    std::map<std::string, int> combos;
    std::vector<std::string> boundTextures; // non-empty entries trigger texture combo defines
};

CompiledShader compileWeShader(QOpenGLFunctions_3_3_Core* gl, const ShaderCompileRequest& req);
GLuint compileRawShader(QOpenGLFunctions_3_3_Core* gl, const char* vertSrc, const char* fragSrc, std::string* errOut = nullptr);

// Helper to parse Wallpaper Engine space-separated vector strings like "0.5 0.5" or numbers
std::vector<float> parseWeFloatValues(const nlohmann::json& val);

} // namespace we

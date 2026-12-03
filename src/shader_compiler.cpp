#include "shader_compiler.hpp"
#include "shader_headers.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>

namespace we {

namespace {

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string s = oss.str();
    // Strip UTF-8 BOM if present
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) {
        s.erase(0, 3);
    }
    // Normalize CRLF -> LF
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c != '\r') out.push_back(c);
    }
    return out;
}

void parseMetadataFromSource(
    const std::string& src,
    std::map<std::string, int>& defaultCombos,
    std::vector<UniformMeta>& uniforms)
{
    std::istringstream iss(src);
    std::string line;
    static const std::regex comboRe(R"(^\s*//\s*\[COMBO\]\s*(\{.*\}))");
    static const std::regex uniformRe(R"(^\s*uniform\s+(\w+)\s+(\w+)(?:\[[^\]]*\])?\s*;(?:\s*//\s*(\{.*\}))?)");

    while (std::getline(iss, line)) {
        std::smatch m;
        if (std::regex_search(line, m, comboRe)) {
            try {
                auto j = nlohmann::json::parse(m[1].str());
                if (j.contains("combo") && j["combo"].is_string()) {
                    std::string cname = j["combo"].get<std::string>();
                    int defVal = 0;
                    if (j.contains("default")) {
                        if (j["default"].is_number()) defVal = j["default"].get<int>();
                        else if (j["default"].is_boolean()) defVal = j["default"].get<bool>() ? 1 : 0;
                    }
                    if (defaultCombos.find(cname) == defaultCombos.end()) {
                        defaultCombos[cname] = defVal;
                    }
                }
            } catch (...) {
            }
            continue;
        }
        if (std::regex_search(line, m, uniformRe)) {
            UniformMeta meta;
            meta.type = m[1].str();
            meta.glslName = m[2].str();
            if (meta.type == "sampler2D" && meta.glslName.rfind("g_Texture", 0) == 0 && meta.glslName.size() > 9) {
                try {
                    meta.textureUnit = std::stoi(meta.glslName.substr(9));
                } catch (...) {
                }
            }
            if (m[3].matched) {
                try {
                    auto j = nlohmann::json::parse(m[3].str());
                    if (j.contains("material") && j["material"].is_string()) {
                        meta.materialKey = j["material"].get<std::string>();
                    }
                    if (j.contains("default")) {
                        meta.defaultValue = j["default"];
                        if (meta.type == "sampler2D" && j["default"].is_string()) {
                            meta.defaultTex = j["default"].get<std::string>();
                        }
                    }
                    if (j.contains("combo") && j["combo"].is_string()) {
                        meta.comboName = j["combo"].get<std::string>();
                    }
                } catch (...) {
                }
            }
            uniforms.push_back(std::move(meta));
        }
    }
}

std::string resolveIncludes(const std::string& src, const std::filesystem::path& sceneRoot, std::set<std::string>& included) {
    std::istringstream iss(src);
    std::ostringstream oss;
    std::string line;
    static const std::regex incRe(R"RE(^\s*#include\s+"([^"]+)")RE");

    while (std::getline(iss, line)) {
        std::smatch m;
        if (std::regex_search(line, m, incRe)) {
            std::string inc = m[1].str();
            if (included.count(inc)) {
                oss << "// already included: " << inc << "\n";
                continue;
            }
            included.insert(inc);
            if (inc == "common.h" || inc == "common_fragment.h" || inc == "common_vertex.h") {
                // Already in prelude
                oss << "// built-in: " << inc << "\n";
            } else if (inc == "common_blending.h") {
                oss << shaders::kCommonBlending << "\n";
            } else if (inc == "common_composite.h") {
                if (included.insert("common_blending.h").second) {
                    oss << shaders::kCommonBlending << "\n";
                }
                oss << shaders::kCommonComposite << "\n";
            } else if (inc == "common_perspective.h") {
                oss << shaders::kCommonPerspective << "\n";
            } else if (inc == "common_blur.h") {
                oss << shaders::kCommonBlur << "\n";
            } else {
                auto localPath = sceneRoot / "shaders" / inc;
                std::string localSrc = readTextFile(localPath);
                if (!localSrc.empty()) {
                    oss << resolveIncludes(localSrc, sceneRoot, included) << "\n";
                } else {
                    oss << "// unresolved include: " << inc << "\n";
                }
            }
        } else {
            oss << line << "\n";
        }
    }
    return oss.str();
}

std::string transpileWeGlsl(
    const std::string& resolvedBody,
    bool isVertex,
    const std::map<std::string, int>& combos,
    const std::string& vertTexCoordType = "",
    bool renameTexCoordVarying = false)
{
    std::ostringstream header;
    header << "#version 330 core\n";
    for (const auto& [k, v] : combos) {
        header << "#define " << k << " " << v << "\n";
    }
    header << shaders::kCommonPrelude << "\n";
    if (!isVertex) {
        header << "out vec4 _we_FragColor;\n";
    }

    // Strip any existing #version lines
    std::string body = std::regex_replace(resolvedBody, std::regex(R"(^\s*#version[^\n]*\n)"), "");

    std::string fragTexCoordType;
    if (!isVertex && renameTexCoordVarying) {
        static const std::regex tcDeclRe(R"(\bvarying\s+(vec[234])\s+v_TexCoord\s*;)");
        std::smatch m;
        if (std::regex_search(body, m, tcDeclRe)) {
            fragTexCoordType = m[1].str();
        }
    }

    // Replace attribute / varying qualifiers line-by-line, guard stray #endif
    std::istringstream iss(body);
    std::ostringstream out;
    std::string line;
    static const std::regex attrRe(R"(^(\s*)attribute\b)");
    static const std::regex varyRe(R"(^(\s*)varying\b)");
    static const std::regex fragColorRe(R"(\bgl_FragColor\b)");
    static const std::regex tex2dRe(R"(\btexture2D\s*\()");
    static const std::regex ifStartRe(R"(^\s*#\s*if(?:def|ndef)?\b)");
    static const std::regex endifRe(R"(^\s*#\s*endif\b)");
    static const std::regex mainOpenRe(R"(\bvoid\s+main\s*\(\s*\)\s*\{)");
    static const std::regex vtcWordRe(R"(\bv_TexCoord\b)");
    static const std::regex vec2DeclRe(R"(\bvec2\s+([A-Za-z_][A-Za-z0-9_]*)\b)");
    static const std::regex vec3DeclRe(R"(\bvec3\s+([A-Za-z_][A-Za-z0-9_]*)\b)");
    static const std::regex vec4DeclRe(R"(\bvec4\s+([A-Za-z_][A-Za-z0-9_]*)\b)");
    static const std::regex floatDeclRe(R"(\bfloat\s+([A-Za-z_][A-Za-z0-9_]*)\b)");
    static const std::regex boolDeclRe(R"(\bbool\s+([A-Za-z_][A-Za-z0-9_]*)\b)");
    static const std::regex intStepRe(R"(^(\s*)int(\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*step\s*\(.*))");
    static const std::regex vec2AssignOpRe(R"(^(\s*vec2\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*)([A-Za-z_][A-Za-z0-9_]*)(\s*[*+\-/].*)$)");
    static const std::regex varAssignVarRe(R"(^(\s*)([A-Za-z_][A-Za-z0-9_]*)(\s*=\s*)([A-Za-z_][A-Za-z0-9_]*)(\s*;.*)$)");
    static const std::regex vec3FromVec4CallRe(R"(^(\s*vec3\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*(?:texSample2D|vec4)\s*\(.*\))(\s*;.*)$)");
    static const std::regex uintModRe(R"(^(\s*)uint(\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*)(.+?)\s*%\s*([A-Za-z0-9_]+)(\s*;.*)$)");
    static const std::regex floatPtrMulRe(R"(^(\s*float\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*)g_PointerPosition(\s*[*+\-/].*)$)");
    static const std::regex cast2SubRe(R"(\b([A-Za-z_][A-Za-z0-9_]*)\s*-\s*CAST2\s*\()");

    int ifDepth = 0;
    bool injectedLocalTc = false;
    std::set<std::string> vec2Vars, vec3Vars, vec4Vars, floatVars, boolVars;
    while (std::getline(iss, line)) {
        if (std::regex_search(line, ifStartRe)) {
            ++ifDepth;
        } else if (std::regex_search(line, endifRe)) {
            if (ifDepth <= 0) {
                out << "// stripped stray #endif\n";
                continue;
            }
            --ifDepth;
        }

        if (std::smatch vm; std::regex_search(line, vm, vec2DeclRe)) vec2Vars.insert(vm[1].str());
        if (std::smatch vm; std::regex_search(line, vm, vec3DeclRe)) vec3Vars.insert(vm[1].str());
        if (std::smatch vm; std::regex_search(line, vm, vec4DeclRe)) vec4Vars.insert(vm[1].str());
        if (std::smatch vm; std::regex_search(line, vm, floatDeclRe)) floatVars.insert(vm[1].str());
        if (std::smatch vm; std::regex_search(line, vm, boolDeclRe)) boolVars.insert(vm[1].str());

        if (std::smatch am; std::regex_match(line, am, vec2AssignOpRe)) {
            if (vec4Vars.count(am[2].str()) || vec3Vars.count(am[2].str())) {
                line = am[1].str() + am[2].str() + ".xy" + am[3].str();
            }
        } else if (std::smatch am; std::regex_match(line, am, intStepRe)) {
            line = am[1].str() + "float" + am[2].str();
        } else if (std::smatch am; std::regex_match(line, am, varAssignVarRe)) {
            if (vec2Vars.count(am[2].str()) && (vec4Vars.count(am[4].str()) || vec3Vars.count(am[4].str()))) {
                line = am[1].str() + am[2].str() + am[3].str() + am[4].str() + ".xy" + am[5].str();
            } else if (vec3Vars.count(am[2].str()) && vec4Vars.count(am[4].str())) {
                line = am[1].str() + am[2].str() + am[3].str() + am[4].str() + ".xyz" + am[5].str();
            }
        } else if (std::smatch am; std::regex_match(line, am, vec3FromVec4CallRe)) {
            line = am[1].str() + ".rgb" + am[2].str();
        } else if (std::smatch am; std::regex_match(line, am, uintModRe)) {
            line = am[1].str() + "int" + am[2].str() + "int(mod(float(" + am[3].str() + "), float(" + am[4].str() + ")))" + am[5].str();
        } else if (std::smatch am; std::regex_match(line, am, floatPtrMulRe)) {
            line = am[1].str() + "g_PointerPosition.x" + am[2].str();
        }
        if (std::smatch cm; std::regex_search(line, cm, cast2SubRe)) {
            if (vec3Vars.count(cm[1].str()) || vec4Vars.count(cm[1].str())) {
                line = std::regex_replace(line, cast2SubRe, "$1.xy - CAST2(");
            }
        }
        if (floatVars.count("i") && (line.find("left[i]") != std::string::npos || line.find("right[i]") != std::string::npos)) {
            line = std::regex_replace(line, std::regex(R"(\b(left|right)\[i\])"), "$1[int(i)]");
        }
        // Strip stray trailing semicolons on #if / #elif lines (tolerated by HLSL preprocessor, rejected by GLSL)
        if (line.find("#if") != std::string::npos || line.find("#elif") != std::string::npos) {
            line = std::regex_replace(line, std::regex(R"(^(\s*#\s*(?:if|elif)\b[^;\n]*);\s*$)"), "$1");
        }
        // HLSL allows `float *= boolExpr;` (e.g. `bar *= a > 0.0 && b < 1.0;` or `barLeft *= isLeftChannel;`), GLSL requires explicit float(...)
        if (line.find("*=") != std::string::npos && (line.find("&&") != std::string::npos || line.find("||") != std::string::npos)) {
            line = std::regex_replace(line, std::regex(R"((\b[A-Za-z_]\w*\s*\*=)\s*([^;\n]*(?:&&|\|\|)[^;\n]*);)"), "$1 float($2);");
        }
        if (!boolVars.empty() && line.find("*=") != std::string::npos) {
            for (const auto& bv : boolVars) {
                if (line.find(bv) != std::string::npos) {
                    std::regex bvRe(R"((\*=\s*)\b)" + bv + R"(\b)");
                    line = std::regex_replace(line, bvRe, "$1float(" + bv + ")");
                }
            }
        }

        if (isVertex) {
            line = std::regex_replace(line, attrRe, "$1in");
            line = std::regex_replace(line, varyRe, "$1out");
            if (renameTexCoordVarying) {
                line = std::regex_replace(line, vtcWordRe, "_we_in_v_TexCoord");
            }
        } else {
            if (renameTexCoordVarying && !fragTexCoordType.empty() &&
                std::regex_search(line, std::regex(R"(^\s*varying\s+vec[234]\s+v_TexCoord\s*;)"))) {
                std::string inType = !vertTexCoordType.empty() ? vertTexCoordType : fragTexCoordType;
                out << "in " << inType << " _we_in_v_TexCoord;\n";
                continue;
            }
            line = std::regex_replace(line, varyRe, "$1in");
            line = std::regex_replace(line, fragColorRe, "_we_FragColor");
        }
        line = std::regex_replace(line, tex2dRe, "texture(");
        out << line << "\n";

        if (!isVertex && renameTexCoordVarying && !fragTexCoordType.empty() && !injectedLocalTc && std::regex_search(line, mainOpenRe)) {
            std::string inType = !vertTexCoordType.empty() ? vertTexCoordType : fragTexCoordType;
            if (fragTexCoordType == "vec2" && inType != "vec2") {
                out << "    vec2 v_TexCoord = _we_in_v_TexCoord.xy;\n";
            } else if (fragTexCoordType == "vec3" && inType == "vec4") {
                out << "    vec3 v_TexCoord = _we_in_v_TexCoord.xyz;\n";
            } else {
                out << "    " << fragTexCoordType << " v_TexCoord = _we_in_v_TexCoord;\n";
            }
            injectedLocalTc = true;
        }
    }

    return header.str() + out.str();
}

GLuint compileStage(QOpenGLFunctions_3_3_Core* gl, GLenum type, const std::string& src, std::string& errOut) {
    GLuint s = gl->glCreateShader(type);
    const char* cstr = src.c_str();
    gl->glShaderSource(s, 1, &cstr, nullptr);
    gl->glCompileShader(s);
    GLint ok = 0;
    gl->glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        gl->glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 0 ? len : 1, '\0');
        gl->glGetShaderInfoLog(s, len, nullptr, log.data());
        errOut += (type == GL_VERTEX_SHADER ? "[VERT] " : "[FRAG] ") + log + "\n";
        gl->glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

std::vector<float> parseWeFloatValues(const nlohmann::json& val) {
    std::vector<float> res;
    if (val.is_number()) {
        res.push_back(val.get<float>());
    } else if (val.is_boolean()) {
        res.push_back(val.get<bool>() ? 1.0f : 0.0f);
    } else if (val.is_string()) {
        std::string s = val.get<std::string>();
        std::replace(s.begin(), s.end(), ',', ' ');
        std::istringstream iss(s);
        float f = 0.0f;
        while (iss >> f) {
            res.push_back(f);
        }
    } else if (val.is_object() && val.contains("value")) {
        return parseWeFloatValues(val["value"]);
    }
    return res;
}

GLuint compileRawShader(QOpenGLFunctions_3_3_Core* gl, const char* vertSrc, const char* fragSrc, std::string* errOut) {
    std::string err;
    GLuint vs = compileStage(gl, GL_VERTEX_SHADER, vertSrc, err);
    GLuint fs = compileStage(gl, GL_FRAGMENT_SHADER, fragSrc, err);
    if (!vs || !fs) {
        if (vs) gl->glDeleteShader(vs);
        if (fs) gl->glDeleteShader(fs);
        if (errOut) *errOut = err;
        return 0;
    }
    GLuint prog = gl->glCreateProgram();
    gl->glAttachShader(prog, vs);
    gl->glAttachShader(prog, fs);
    gl->glLinkProgram(prog);
    gl->glDeleteShader(vs);
    gl->glDeleteShader(fs);

    GLint ok = 0;
    gl->glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        gl->glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 0 ? len : 1, '\0');
        gl->glGetProgramInfoLog(prog, len, nullptr, log.data());
        if (errOut) *errOut = "[LINK] " + log;
        gl->glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

CompiledShader compileWeShader(QOpenGLFunctions_3_3_Core* gl, const ShaderCompileRequest& req) {
    CompiledShader result;
    std::string vertRaw = readTextFile(req.sceneRoot / req.vertPath);
    std::string fragRaw = readTextFile(req.sceneRoot / req.fragPath);
    if (vertRaw.empty() || fragRaw.empty()) {
        result.errorLog = "Missing shader source: " + req.vertPath + " or " + req.fragPath;
        return result;
    }

    std::set<std::string> vertInc, fragInc;
    std::string vertResolved = resolveIncludes(vertRaw, req.sceneRoot, vertInc);
    std::string fragResolved = resolveIncludes(fragRaw, req.sceneRoot, fragInc);

    std::map<std::string, int> combos;
    parseMetadataFromSource(vertResolved, combos, result.uniforms);
    parseMetadataFromSource(fragResolved, combos, result.uniforms);

    // Deduplicate and index uniforms
    std::unordered_map<std::string, UniformMeta> merged;
    for (const auto& u : result.uniforms) {
        auto it = merged.find(u.glslName);
        if (it == merged.end()) {
            merged[u.glslName] = u;
        } else {
            if (it->second.materialKey.empty()) it->second.materialKey = u.materialKey;
            if (it->second.defaultTex.empty()) it->second.defaultTex = u.defaultTex;
            if (it->second.comboName.empty()) it->second.comboName = u.comboName;
            if (it->second.defaultValue.is_null()) it->second.defaultValue = u.defaultValue;
        }
    }
    result.uniforms.clear();
    for (auto& [_, u] : merged) {
        if (!u.materialKey.empty()) {
            result.materialKeyToUniform[u.materialKey] = u.glslName;
        }
        if (u.textureUnit >= 0) {
            result.textureSlots[u.textureUnit] = u;
            // If a texture is explicitly bound for a combo-gated texture slot, enable the combo
            if (!u.comboName.empty() && u.textureUnit < (int)req.boundTextures.size() && !req.boundTextures[u.textureUnit].empty()) {
                combos[u.comboName] = 1;
            }
        }
        result.uniforms.push_back(u);
    }

    // Apply explicit pass combos on top of defaults
    for (const auto& [k, v] : req.combos) {
        combos[k] = v;
    }

    std::string vertTexCoordType, fragTexCoordType;
    bool renameTexCoordVarying = false;
    {
        static const std::regex vtcRe(R"(\bvarying\s+(vec[234])\s+v_TexCoord\s*;)");
        std::smatch mv, mf;
        if (std::regex_search(vertRaw, mv, vtcRe)) vertTexCoordType = mv[1].str();
        if (std::regex_search(fragRaw, mf, vtcRe)) fragTexCoordType = mf[1].str();
        bool hasArrayTc = std::regex_search(vertRaw, std::regex(R"(\bv_TexCoord\s*\[)")) ||
                          std::regex_search(fragRaw, std::regex(R"(\bv_TexCoord\s*\[)"));
        bool typeMismatch = (!vertTexCoordType.empty() && !fragTexCoordType.empty() && vertTexCoordType != fragTexCoordType);
        bool fragMutates = std::regex_search(fragRaw, std::regex(R"(\bv_TexCoord(?:\.[xyzwrgba]+)?\s*(?:\+|-|\*|/)?=[^=])"));
        renameTexCoordVarying = !hasArrayTc && (typeMismatch || fragMutates);
    }

    std::string vertGlsl = transpileWeGlsl(vertResolved, true, combos, vertTexCoordType, renameTexCoordVarying);
    std::string fragGlsl = transpileWeGlsl(fragResolved, false, combos, vertTexCoordType, renameTexCoordVarying);

    GLuint vs = compileStage(gl, GL_VERTEX_SHADER, vertGlsl, result.errorLog);
    GLuint fs = compileStage(gl, GL_FRAGMENT_SHADER, fragGlsl, result.errorLog);
    if (!vs || !fs) {
        if (vs) gl->glDeleteShader(vs);
        if (fs) gl->glDeleteShader(fs);
        return result;
    }

    GLuint prog = gl->glCreateProgram();
    gl->glAttachShader(prog, vs);
    gl->glAttachShader(prog, fs);
    gl->glBindAttribLocation(prog, 0, "a_Position");
    gl->glBindAttribLocation(prog, 1, "a_TexCoord");
    gl->glLinkProgram(prog);
    gl->glDeleteShader(vs);
    gl->glDeleteShader(fs);

    GLint ok = 0;
    gl->glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        gl->glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 0 ? len : 1, '\0');
        gl->glGetProgramInfoLog(prog, len, nullptr, log.data());
        result.errorLog += "[LINK] " + log + "\n";
        gl->glDeleteProgram(prog);
        return result;
    }

    result.program = prog;
    return result;
}

} // namespace we

#include "scene.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>

namespace we {

namespace {

bool loadJsonFile(const std::filesystem::path& path, nlohmann::json& out) {
    std::ifstream ifs(path);
    if (!ifs) return false;
    try {
        ifs >> out;
        return true;
    } catch (...) {
        return false;
    }
}

using UserProps = std::unordered_map<std::string, nlohmann::json>;

std::string jsonToCondString(const nlohmann::json& j) {
    if (j.is_string()) return j.get<std::string>();
    if (j.is_boolean()) return j.get<bool>() ? "1" : "0";
    if (j.is_number_integer()) return std::to_string(j.get<int64_t>());
    if (j.is_number()) return std::to_string(j.get<double>());
    return "";
}

bool evalUserBool(const nlohmann::json& j, const UserProps& props, bool defaultVal) {
    if (j.is_object() && j.contains("user")) {
        const auto& u = j["user"];
        if (u.is_string()) {
            auto it = props.find(u.get<std::string>());
            if (it != props.end()) return parseWeBool(it->second, defaultVal);
        } else if (u.is_object() && u.contains("name") && u["name"].is_string()) {
            auto it = props.find(u["name"].get<std::string>());
            if (it != props.end()) {
                if (u.contains("condition")) {
                    std::string want = jsonToCondString(u["condition"]);
                    std::string have = jsonToCondString(it->second);
                    return (have == want);
                }
                return parseWeBool(it->second, defaultVal);
            }
        }
    }
    return parseWeBool(j, defaultVal);
}

float evalUserFloat(const nlohmann::json& j, const UserProps& props, float defaultVal) {
    if (j.is_object() && j.contains("user") && j["user"].is_string()) {
        auto it = props.find(j["user"].get<std::string>());
        if (it != props.end()) return parseWeFloat(it->second, defaultVal);
    }
    return parseWeFloat(j, defaultVal);
}

Vec3 evalUserVec3(const nlohmann::json& j, const UserProps& props, Vec3 defaultVal) {
    if (j.is_object() && j.contains("user") && j["user"].is_string()) {
        auto it = props.find(j["user"].get<std::string>());
        if (it != props.end()) return parseWeVec3(it->second, defaultVal);
    }
    return parseWeVec3(j, defaultVal);
}

struct NodeXform {
    int parent = -1;
    bool visible = true;
    Vec3 origin{0, 0, 0};
    Vec3 scale{1, 1, 1};
    Vec3 angles{0, 0, 0};
    bool resolved = false;
    bool resolving = false;
};

void resolveNode(int id, std::unordered_map<int, NodeXform>& nodes) {
    auto it = nodes.find(id);
    if (it == nodes.end() || it->second.resolved || it->second.resolving) return;
    it->second.resolving = true;
    int pid = it->second.parent;
    if (pid >= 0 && nodes.count(pid)) {
        resolveNode(pid, nodes);
        const auto& p = nodes[pid];
        it->second.visible = it->second.visible && p.visible;
        Vec3 scaled{
            it->second.origin.x * p.scale.x,
            it->second.origin.y * p.scale.y,
            it->second.origin.z * p.scale.z
        };
        Vec3 rot = rotateEuler(scaled, p.angles);
        it->second.origin.x = p.origin.x + rot.x;
        it->second.origin.y = p.origin.y + rot.y;
        it->second.origin.z = p.origin.z + rot.z;
        it->second.scale.x *= p.scale.x;
        it->second.scale.y *= p.scale.y;
        it->second.scale.z *= p.scale.z;
        it->second.angles.x += p.angles.x;
        it->second.angles.y += p.angles.y;
        it->second.angles.z += p.angles.z;
    }
    it->second.resolving = false;
    it->second.resolved = true;
}

} // namespace

void makeEulerMat3(float r[3][3], const Vec3& angles) {
    const float cx = std::cos(angles.x);
    const float sx = std::sin(angles.x);
    const float cy = std::cos(angles.y);
    const float sy = std::sin(angles.y);
    const float cz = std::cos(angles.z);
    const float sz = std::sin(angles.z);
    // R = Rz(z) * Ry(y) * Rx(x)
    r[0][0] = cz * cy;
    r[0][1] = cz * sy * sx - sz * cx;
    r[0][2] = cz * sy * cx + sz * sx;
    r[1][0] = sz * cy;
    r[1][1] = sz * sy * sx + cz * cx;
    r[1][2] = sz * sy * cx - cz * sx;
    r[2][0] = -sy;
    r[2][1] = cy * sx;
    r[2][2] = cy * cx;
}

Vec3 rotateEuler(const Vec3& v, const Vec3& angles) {
    float r[3][3];
    makeEulerMat3(r, angles);
    return {
        r[0][0] * v.x + r[0][1] * v.y + r[0][2] * v.z,
        r[1][0] * v.x + r[1][1] * v.y + r[1][2] * v.z,
        r[2][0] * v.x + r[2][1] * v.y + r[2][2] * v.z
    };
}

bool parseWeBool(const nlohmann::json& j, bool defaultVal) {
    if (j.is_boolean()) return j.get<bool>();
    if (j.is_number()) return j.get<double>() != 0.0;
    if (j.is_object() && j.contains("value")) return parseWeBool(j["value"], defaultVal);
    return defaultVal;
}

float parseWeFloat(const nlohmann::json& j, float defaultVal) {
    if (j.is_number()) return j.get<float>();
    if (j.is_string()) {
        std::istringstream iss(j.get<std::string>());
        float v = defaultVal;
        iss >> v;
        return v;
    }
    if (j.is_object() && j.contains("value")) return parseWeFloat(j["value"], defaultVal);
    return defaultVal;
}

Vec2 parseWeVec2(const nlohmann::json& j, Vec2 defaultVal) {
    if (j.is_string()) {
        std::string s = j.get<std::string>();
        std::replace(s.begin(), s.end(), ',', ' ');
        std::istringstream iss(s);
        Vec2 v = defaultVal;
        iss >> v.x >> v.y;
        return v;
    }
    if (j.is_object() && j.contains("value")) return parseWeVec2(j["value"], defaultVal);
    return defaultVal;
}

Vec3 parseWeVec3(const nlohmann::json& j, Vec3 defaultVal) {
    if (j.is_string()) {
        std::string s = j.get<std::string>();
        std::replace(s.begin(), s.end(), ',', ' ');
        std::istringstream iss(s);
        Vec3 v = defaultVal;
        iss >> v.x >> v.y >> v.z;
        return v;
    }
    if (j.is_object() && j.contains("value")) return parseWeVec3(j["value"], defaultVal);
    return defaultVal;
}

AudioScriptBinding parseAudioScript(const nlohmann::json& j) {
    AudioScriptBinding b;
    if (!j.is_object() || !j.contains("script") || !j["script"].is_string()) {
        return b;
    }
    const std::string& script = j["script"].get<std::string>();
    if (script.find("registerAudioBuffers") == std::string::npos) {
        return b;
    }
    b.enabled = true;
    b.baseValue = j.contains("value") ? parseWeFloat(j["value"], 1.0f) : 1.0f;
    if (j.contains("scriptproperties") && j["scriptproperties"].is_object()) {
        const auto& sp = j["scriptproperties"];
        if (sp.contains("frequency")) b.frequency = (int)parseWeFloat(sp["frequency"], 0.0f);
        if (sp.contains("smoothing")) b.smoothing = parseWeFloat(sp["smoothing"], 15.0f);
        if (sp.contains("minvalue")) b.minValue = parseWeFloat(sp["minvalue"], 0.8f);
        if (sp.contains("maxvalue")) b.maxValue = parseWeFloat(sp["maxvalue"], 1.2f);
    }
    return b;
}

bool loadScene(
    const std::filesystem::path& sceneDir,
    SceneData& outScene,
    std::string& errOut,
    const nlohmann::json& propOverrides)
{
    outScene = SceneData{};
    outScene.rootDir = sceneDir;

    nlohmann::json root;
    if (!loadJsonFile(sceneDir / "scene.json", root)) {
        errOut = "Failed to open or parse " + (sceneDir / "scene.json").string();
        return false;
    }

    // Load user property defaults from project.json, then apply caller overrides (--props)
    UserProps userProps;
    nlohmann::json projJson;
    if (loadJsonFile(sceneDir / "project.json", projJson)) {
        if (projJson.contains("general") && projJson["general"].is_object() &&
            projJson["general"].contains("properties") && projJson["general"]["properties"].is_object()) {
            for (auto& [k, v] : projJson["general"]["properties"].items()) {
                if (v.is_object() && v.contains("value")) {
                    userProps[k] = v["value"];
                }
            }
        }
    }
    if (propOverrides.is_object()) {
        for (auto& [k, v] : propOverrides.items()) {
            userProps[k] = v;
        }
    }
    for (const auto& [k, v] : userProps) {
        outScene.resolvedUserProps[k] = v;
    }

    if (root.contains("general") && root["general"].is_object()) {
        const auto& g = root["general"];
        if (g.contains("orthogonalprojection") && g["orthogonalprojection"].is_object()) {
            const auto& op = g["orthogonalprojection"];
            outScene.general.isPerspective = false;
            outScene.general.orthoWidth = op.value("width", 1920);
            outScene.general.orthoHeight = op.value("height", 1080);
        } else {
            outScene.general.isPerspective = true;
        }
        if (g.contains("fov")) outScene.general.fov = evalUserFloat(g["fov"], userProps, 50.0f);
        if (g.contains("nearz")) outScene.general.nearZ = evalUserFloat(g["nearz"], userProps, 0.01f);
        if (g.contains("farz")) outScene.general.farZ = evalUserFloat(g["farz"], userProps, 10000.0f);
        if (g.contains("clearcolor")) outScene.general.clearColor = evalUserVec3(g["clearcolor"], userProps, {0, 0, 0});
        if (g.contains("clearenabled")) outScene.general.clearEnabled = evalUserBool(g["clearenabled"], userProps, true);
        if (g.contains("bloom")) outScene.general.bloom = evalUserBool(g["bloom"], userProps, false);
        if (g.contains("bloomstrength")) outScene.general.bloomStrength = evalUserFloat(g["bloomstrength"], userProps, 1.0f);
        if (g.contains("bloomthreshold")) outScene.general.bloomThreshold = evalUserFloat(g["bloomthreshold"], userProps, 0.65f);
        if (g.contains("bloomtint")) outScene.general.bloomTint = evalUserVec3(g["bloomtint"], userProps, {1, 1, 1});
        if (g.contains("cameraparallax")) outScene.general.cameraParallax = evalUserBool(g["cameraparallax"], userProps, false);
        if (g.contains("cameraparallaxamount")) outScene.general.cameraParallaxAmount = evalUserFloat(g["cameraparallaxamount"], userProps, 0.5f);
        if (g.contains("cameraparallaxmouseinfluence")) outScene.general.cameraParallaxMouseInfluence = evalUserFloat(g["cameraparallaxmouseinfluence"], userProps, 0.5f);
    }
    if (root.contains("camera") && root["camera"].is_object()) {
        const auto& cam = root["camera"];
        if (cam.contains("eye")) outScene.general.cameraEye = evalUserVec3(cam["eye"], userProps, outScene.general.cameraEye);
        if (cam.contains("center")) outScene.general.cameraCenter = evalUserVec3(cam["center"], userProps, outScene.general.cameraCenter);
        if (cam.contains("up")) outScene.general.cameraUp = evalUserVec3(cam["up"], userProps, outScene.general.cameraUp);
    }

    if (!root.contains("objects") || !root["objects"].is_array()) {
        return true;
    }

    // First pass: collect transform & visibility nodes + script bindings for ALL objects (including empty group/controller nodes)
    std::unordered_map<int, NodeXform> nodes;
    for (const auto& obj : root["objects"]) {
        if (!obj.is_object() || !obj.contains("id")) continue;
        int oid = (int)parseWeFloat(obj["id"], -1);
        if (oid < 0) continue;
        NodeXform nf;
        if (obj.contains("parent") && !obj["parent"].is_null()) {
            nf.parent = (int)parseWeFloat(obj["parent"], -1);
        }
        nf.visible = obj.contains("visible") ? evalUserBool(obj["visible"], userProps, true) : true;
        Vec3 defOrigin = (nf.parent >= 0 || outScene.general.isPerspective)
                             ? Vec3{0, 0, 0}
                             : Vec3{outScene.general.orthoWidth * 0.5f, outScene.general.orthoHeight * 0.5f, 0};
        nf.origin = obj.contains("origin") ? evalUserVec3(obj["origin"], userProps, defOrigin) : defOrigin;
        // Support common canvasSize-relative position scripts: value.x = scriptProperties.x * engine.canvasSize.x
        if (obj.contains("origin") && obj["origin"].is_object() &&
            obj["origin"].contains("script") && obj["origin"]["script"].is_string() &&
            obj["origin"].contains("scriptproperties") && obj["origin"]["scriptproperties"].is_object()) {
            const std::string& sc = obj["origin"]["script"].get<std::string>();
            if (sc.find("canvasSize") != std::string::npos) {
                const auto& sp = obj["origin"]["scriptproperties"];
                if (sp.contains("x")) nf.origin.x = evalUserFloat(sp["x"], userProps, 0.5f) * outScene.general.orthoWidth;
                if (sp.contains("y")) nf.origin.y = evalUserFloat(sp["y"], userProps, 0.5f) * outScene.general.orthoHeight;
            }
        }
        nf.scale = obj.contains("scale") ? evalUserVec3(obj["scale"], userProps, {1, 1, 1}) : Vec3{1, 1, 1};
        nf.angles = obj.contains("angles") ? evalUserVec3(obj["angles"], userProps, {0, 0, 0}) : Vec3{0, 0, 0};
        nodes[oid] = nf;

        SceneNodeDef snd;
        snd.id = oid;
        snd.parent = nf.parent;
        snd.name = obj.value("name", "");
        snd.visible = nf.visible;
        snd.alpha = obj.contains("alpha") ? evalUserFloat(obj["alpha"], userProps, 1.0f) : 1.0f;
        snd.origin = nf.origin;
        snd.scale = nf.scale;
        snd.angles = nf.angles;
        snd.color = obj.contains("color") ? evalUserVec3(obj["color"], userProps, {1, 1, 1}) : Vec3{1, 1, 1};
        if (obj.contains("size")) {
            snd.size = parseWeVec2(obj["size"], {(float)outScene.general.orthoWidth, (float)outScene.general.orthoHeight});
        } else if (obj.contains("image") && obj["image"].is_string()) {
            nlohmann::json mj;
            if (loadJsonFile(sceneDir / obj["image"].get<std::string>(), mj)) {
                snd.size.x = mj.contains("width") ? parseWeFloat(mj["width"], (float)outScene.general.orthoWidth) : (float)outScene.general.orthoWidth;
                snd.size.y = mj.contains("height") ? parseWeFloat(mj["height"], (float)outScene.general.orthoHeight) : (float)outScene.general.orthoHeight;
            }
        }
        if (obj.contains("text")) {
            const auto& tv = obj["text"];
            if (tv.is_string()) snd.text = tv.get<std::string>();
            else if (tv.is_object() && tv.contains("value") && tv["value"].is_string()) {
                snd.text = tv["value"].get<std::string>();
            }
        }
        outScene.nodes.push_back(std::move(snd));

        for (const char* prop : {"visible", "alpha", "origin", "scale", "angles", "color", "text"}) {
            if (obj.contains(prop) && obj[prop].is_object() &&
                obj[prop].contains("script") && obj[prop]["script"].is_string()) {
                ScriptBinding sb;
                sb.objectId = oid;
                sb.propName = prop;
                sb.code = obj[prop]["script"].get<std::string>();
                if (obj[prop].contains("scriptproperties") && obj[prop]["scriptproperties"].is_object()) {
                    for (auto& [spKey, spVal] : obj[prop]["scriptproperties"].items()) {
                        if (spVal.is_object() && spVal.contains("user")) {
                            const auto& u = spVal["user"];
                            if (u.is_string()) {
                                auto uit = userProps.find(u.get<std::string>());
                                if (uit != userProps.end()) {
                                    sb.scriptProperties[spKey] = uit->second;
                                } else if (spVal.contains("value")) {
                                    sb.scriptProperties[spKey] = spVal["value"];
                                }
                            } else if (u.is_object() && u.contains("name") && u["name"].is_string()) {
                                bool defB = spVal.contains("value") ? parseWeBool(spVal["value"], false) : false;
                                sb.scriptProperties[spKey] = evalUserBool(spVal, userProps, defB);
                            }
                        } else if (spVal.is_object() && spVal.contains("value")) {
                            sb.scriptProperties[spKey] = spVal["value"];
                        } else {
                            sb.scriptProperties[spKey] = spVal;
                        }
                    }
                }
                outScene.scripts.push_back(std::move(sb));
            }
        }
    }
    for (auto& [oid, _] : nodes) {
        resolveNode(oid, nodes);
    }

    int orderCounter = 0;
    for (const auto& obj : root["objects"]) {
        if (!obj.is_object()) continue;
        int curOrder = orderCounter++;

        int oid = obj.contains("id") ? (int)parseWeFloat(obj["id"], -1) : -1;
        bool visible = obj.contains("visible") ? evalUserBool(obj["visible"], userProps, true) : true;
        Vec3 worldOrigin = outScene.general.isPerspective
                               ? Vec3{0, 0, 0}
                               : Vec3{outScene.general.orthoWidth * 0.5f, outScene.general.orthoHeight * 0.5f, 0};
        Vec3 worldScale{1, 1, 1};
        Vec3 worldAngles{0, 0, 0};
        if (oid >= 0 && nodes.count(oid)) {
            const auto& n = nodes[oid];
            visible = n.visible;
            worldOrigin = n.origin;
            worldScale = n.scale;
            worldAngles = n.angles;
        }

        // Image layer
        if (obj.contains("image") && obj["image"].is_string()) {
            ImageObjectDef img;
            img.id = oid;
            img.renderOrder = curOrder;
            img.name = obj.value("name", "");
            img.visible = visible;
            img.origin = worldOrigin;
            img.scale = worldScale;
            img.angles = worldAngles;
            if (obj.contains("size")) img.size = parseWeVec2(obj["size"], {(float)outScene.general.orthoWidth, (float)outScene.general.orthoHeight});
            if (obj.contains("alignment") && obj["alignment"].is_string()) {
                img.alignment = obj["alignment"].get<std::string>();
            }
            if (obj.contains("alpha")) img.alpha = evalUserFloat(obj["alpha"], userProps, 1.0f);
            if (obj.contains("color")) img.color = evalUserVec3(obj["color"], userProps, {1, 1, 1});
            if (obj.contains("colorBlendMode")) img.colorBlendMode = (int)parseWeFloat(obj["colorBlendMode"], 0.0f);

            std::string imgModelPath = obj["image"].get<std::string>();
            if (imgModelPath.find("composelayer") != std::string::npos) {
                img.isComposeLayer = true;
            } else if (imgModelPath.find("fullscreenlayer") != std::string::npos) {
                img.isFullscreenLayer = true;
            } else if (imgModelPath.find("solidlayer") != std::string::npos) {
                img.isSolidLayer = true;
            }

            nlohmann::json modelJson;
            if (loadJsonFile(sceneDir / imgModelPath, modelJson)) {
                if (!obj.contains("size")) {
                    img.size.x = modelJson.contains("width") ? parseWeFloat(modelJson["width"], (float)outScene.general.orthoWidth) : (float)outScene.general.orthoWidth;
                    img.size.y = modelJson.contains("height") ? parseWeFloat(modelJson["height"], (float)outScene.general.orthoHeight) : (float)outScene.general.orthoHeight;
                }
                if (modelJson.contains("puppet") && modelJson["puppet"].is_string()) {
                    img.puppetFile = modelJson["puppet"].get<std::string>();
                }
                if (modelJson.contains("cropoffset")) {
                    img.cropOffset = parseWeVec2(modelJson["cropoffset"], {0, 0});
                }
                if (modelJson.contains("material") && modelJson["material"].is_string()) {
                    nlohmann::json matJson;
                    if (loadJsonFile(sceneDir / modelJson["material"].get<std::string>(), matJson)) {
                        if (matJson.contains("passes") && matJson["passes"].is_array() && !matJson["passes"].empty()) {
                            const auto& pass0 = matJson["passes"][0];
                            img.blending = pass0.value("blending", "translucent");
                            if (pass0.contains("textures") && pass0["textures"].is_array() && !pass0["textures"].empty() && pass0["textures"][0].is_string()) {
                                img.baseTexture = pass0["textures"][0].get<std::string>();
                            }
                        }
                    }
                }
            }

            // Parse puppet animation layers
            if (obj.contains("animationlayers") && obj["animationlayers"].is_array()) {
                for (const auto& al : obj["animationlayers"]) {
                    if (!al.is_object()) continue;
                    AnimationLayerDef layer;
                    layer.animationId = al.contains("animation") ? (uint32_t)parseWeFloat(al["animation"], 0.0f) : 0u;
                    layer.visible = al.contains("visible") ? parseWeBool(al["visible"], true) : true;
                    layer.additive = al.contains("additive") ? parseWeBool(al["additive"], false) : false;
                    layer.blend = al.contains("blend") ? parseWeFloat(al["blend"], 1.0f) : 1.0f;
                    layer.rate = al.contains("rate") ? parseWeFloat(al["rate"], 1.0f) : 1.0f;
                    img.animationLayers.push_back(layer);
                }
            }

            // Parse effects
            if (obj.contains("effects") && obj["effects"].is_array()) {
                for (const auto& effObj : obj["effects"]) {
                    if (!effObj.is_object() || !effObj.contains("file") || !effObj["file"].is_string()) continue;
                    EffectDef eff;
                    eff.file = effObj["file"].get<std::string>();
                    eff.visible = effObj.contains("visible") ? evalUserBool(effObj["visible"], userProps, true) : true;
                    if (eff.visible) img.hadEffects = true;

                    nlohmann::json effJson;
                    if (!loadJsonFile(sceneDir / eff.file, effJson)) continue;
                    if (!effJson.contains("passes") || !effJson["passes"].is_array()) continue;

                    if (effJson.contains("fbos") && effJson["fbos"].is_array()) {
                        for (const auto& fb : effJson["fbos"]) {
                            if (!fb.is_object() || !fb.contains("name") || !fb["name"].is_string()) continue;
                            EffectFboDef fd;
                            fd.name = fb["name"].get<std::string>();
                            fd.scale = fb.contains("scale") ? std::max(1, (int)parseWeFloat(fb["scale"], 1.0f)) : 1;
                            fd.fit = fb.contains("fit") ? (int)parseWeFloat(fb["fit"], 0.0f) : 0;
                            eff.fbos.push_back(std::move(fd));
                        }
                    }

                    const auto& scenePasses = effObj.contains("passes") && effObj["passes"].is_array() ? effObj["passes"] : nlohmann::json::array();

                    for (size_t pi = 0; pi < effJson["passes"].size(); ++pi) {
                        const auto& ep = effJson["passes"][pi];
                        if (!ep.contains("material") || !ep["material"].is_string()) continue;

                        nlohmann::json matJson;
                        if (!loadJsonFile(sceneDir / ep["material"].get<std::string>(), matJson)) continue;
                        if (!matJson.contains("passes") || !matJson["passes"].is_array() || matJson["passes"].empty()) continue;

                        const auto& mp = matJson["passes"][0];
                        EffectPassDef passDef;
                        passDef.shaderName = mp.value("shader", "");
                        passDef.blending = mp.value("blending", "normal");
                        if (ep.contains("target") && ep["target"].is_string()) {
                            passDef.target = ep["target"].get<std::string>();
                            if (!passDef.target.empty()) {
                                bool hasFbo = false;
                                for (const auto& fd : eff.fbos) {
                                    if (fd.name == passDef.target) {
                                        hasFbo = true;
                                        break;
                                    }
                                }
                                if (!hasFbo) {
                                    EffectFboDef synth;
                                    synth.name = passDef.target;
                                    if (synth.name.find("Half") != std::string::npos) synth.scale = 2;
                                    else if (synth.name.find("Quarter") != std::string::npos) synth.scale = 4;
                                    else if (synth.name.find("Eight") != std::string::npos) synth.scale = 8;
                                    eff.fbos.push_back(std::move(synth));
                                }
                            }
                        }
                        if (ep.contains("bind") && ep["bind"].is_array()) {
                            for (const auto& b : ep["bind"]) {
                                if (!b.is_object() || !b.contains("name") || !b["name"].is_string() || !b.contains("index")) continue;
                                int idx = (int)parseWeFloat(b["index"], -1.0f);
                                if (idx >= 0 && idx < 8) {
                                    passDef.binds[idx] = b["name"].get<std::string>();
                                }
                            }
                        }

                        // Material default combos
                        if (mp.contains("combos") && mp["combos"].is_object()) {
                            for (auto& [k, v] : mp["combos"].items()) {
                                if (v.is_number()) passDef.combos[k] = v.get<int>();
                            }
                        }
                        // Material default constants
                        if (mp.contains("constantshadervalues") && mp["constantshadervalues"].is_object()) {
                            for (auto& [k, v] : mp["constantshadervalues"].items()) {
                                passDef.constantShaderValues[k] = v;
                            }
                        }
                        // Material default textures
                        if (mp.contains("textures") && mp["textures"].is_array()) {
                            for (const auto& t : mp["textures"]) {
                                passDef.textures.push_back(t.is_string() ? t.get<std::string>() : "");
                            }
                        }

                        // Scene-level overrides for this pass
                        if (pi < scenePasses.size() && scenePasses[pi].is_object()) {
                            const auto& sp = scenePasses[pi];
                            if (sp.contains("combos") && sp["combos"].is_object()) {
                                for (auto& [k, v] : sp["combos"].items()) {
                                    if (v.is_number()) passDef.combos[k] = v.get<int>();
                                }
                            }
                            if (sp.contains("constantshadervalues") && sp["constantshadervalues"].is_object()) {
                                for (auto& [k, v] : sp["constantshadervalues"].items()) {
                                    if (v.is_object() && v.contains("user") && v["user"].is_string()) {
                                        auto uit = userProps.find(v["user"].get<std::string>());
                                        passDef.constantShaderValues[k] = (uit != userProps.end()) ? uit->second : v;
                                    } else {
                                        passDef.constantShaderValues[k] = v;
                                    }
                                    auto ab = parseAudioScript(v);
                                    if (ab.enabled) {
                                        passDef.audioScripts[k] = ab;
                                    }
                                }
                            }
                            if (sp.contains("textures") && sp["textures"].is_array()) {
                                if (passDef.textures.size() < sp["textures"].size()) {
                                    passDef.textures.resize(sp["textures"].size());
                                }
                                for (size_t ti = 0; ti < sp["textures"].size(); ++ti) {
                                    if (sp["textures"][ti].is_string()) {
                                        passDef.textures[ti] = sp["textures"][ti].get<std::string>();
                                    }
                                }
                            }
                        }

                        if (!passDef.shaderName.empty()) {
                            eff.passes.push_back(std::move(passDef));
                        }
                    }

                    if (!eff.passes.empty()) {
                        img.effects.push_back(std::move(eff));
                    }
                }
            }

            outScene.images.push_back(std::move(img));
        }

        // Text / Clock layer
        if (obj.contains("text")) {
            TextObjectDef t;
            t.id = oid;
            t.renderOrder = curOrder;
            t.name = obj.value("name", "");
            t.visible = visible;
            t.origin = worldOrigin;
            t.scale = worldScale;
            t.angles = worldAngles;
            if (obj.contains("alpha")) t.alpha = evalUserFloat(obj["alpha"], userProps, 1.0f);
            if (obj.contains("color")) t.color = evalUserVec3(obj["color"], userProps, {1, 1, 1});
            if (obj.contains("pointsize")) t.pointSize = evalUserFloat(obj["pointsize"], userProps, 48.0f);
            if (obj.contains("font") && obj["font"].is_string()) {
                t.fontFile = obj["font"].get<std::string>();
            }
            if (obj.contains("horizontalalign") && obj["horizontalalign"].is_string()) {
                t.hAlign = obj["horizontalalign"].get<std::string>();
            }
            if (obj.contains("verticalalign") && obj["verticalalign"].is_string()) {
                t.vAlign = obj["verticalalign"].get<std::string>();
            }
            const auto& tv = obj["text"];
            bool skipPlaceholder = false;
            if (tv.is_string()) {
                t.text = tv.get<std::string>();
            } else if (tv.is_object()) {
                if (tv.contains("value") && tv["value"].is_string()) {
                    t.text = tv["value"].get<std::string>();
                }
                if (tv.contains("script") && tv["script"].is_string()) {
                    t.hasTextScript = true;
                    const std::string& sc = tv["script"].get<std::string>();
                    bool hasDateObj = (sc.find("new Date") != std::string::npos || sc.find("Date(") != std::string::npos);
                    if (hasDateObj) {
                        bool hasH = sc.find("getHours") != std::string::npos;
                        bool hasM = sc.find("getMinutes") != std::string::npos;
                        bool hasS = sc.find("getSeconds") != std::string::npos;
                        bool hasDay = sc.find("getDay") != std::string::npos;
                        bool hasDate = sc.find("getDate") != std::string::npos || sc.find("getMonth") != std::string::npos;
                        bool isPeriod = sc.find("lingchen") != std::string::npos || sc.find("shichen") != std::string::npos ||
                                        t.text == "凌晨" || t.text == "Before dawn";
                        if (isPeriod) {
                            t.clockMode = (t.text == "Before dawn" || t.name.find("英文") != std::string::npos) ? "period_en" : "period_zh";
                        } else if (hasH && hasM && hasS) t.clockMode = "hms";
                        else if (hasH && hasM) t.clockMode = "hm";
                        else if (hasDay && (!hasDate || t.text == "DAY" || t.text == "Day")) {
                            t.clockMode = (sc.find("星期") != std::string::npos || sc.find("周") != std::string::npos) ? "weekday_zh" : "weekday";
                        } else if (hasDate) {
                            t.clockMode = "date";
                        }
                    } else if (sc.find("mediaPropertiesChanged") != std::string::npos ||
                               sc.find("mediaStatusChanged") != std::string::npos ||
                               t.text.find("THIS LAYER NAME HAS TO BE UNIQUE") != std::string::npos) {
                        skipPlaceholder = true;
                        t.hasTextScript = false;
                    }
                }
            }
            if (!skipPlaceholder && (!t.text.empty() || !t.clockMode.empty() || t.hasTextScript)) {
                outScene.texts.push_back(std::move(t));
            }
        }

        // Particle layer
        if (obj.contains("particle") && obj["particle"].is_string()) {
            ParticleObjectDef p;
            p.id = oid;
            p.renderOrder = curOrder;
            p.name = obj.value("name", "");
            p.visible = visible;
            p.origin = worldOrigin;
            p.scale = worldScale;
            p.angles = worldAngles;
            p.particleFile = obj["particle"].get<std::string>();

            if (obj.contains("instanceoverride") && obj["instanceoverride"].is_object()) {
                const auto& ov = obj["instanceoverride"];
                if (ov.contains("alpha")) p.overrideAlpha = parseWeFloat(ov["alpha"], 1.0f);
                if (ov.contains("colorn")) {
                    p.overrideColor = parseWeVec3(ov["colorn"], {1, 1, 1});
                    p.hasOverrideColor = true;
                }
                if (ov.contains("rate")) {
                    p.overrideRate = parseWeFloat(ov["rate"], 1.0f);
                    p.rateAudioScript = parseAudioScript(ov["rate"]);
                }
            }

            if (loadJsonFile(sceneDir / p.particleFile, p.particleJson)) {
                if (p.particleJson.contains("material") && p.particleJson["material"].is_string()) {
                    p.materialFile = p.particleJson["material"].get<std::string>();
                    nlohmann::json matJson;
                    if (loadJsonFile(sceneDir / p.materialFile, matJson)) {
                        if (matJson.contains("passes") && matJson["passes"].is_array() && !matJson["passes"].empty()) {
                            const auto& pass0 = matJson["passes"][0];
                            p.blending = pass0.value("blending", "translucent");
                            if (pass0.contains("constantshadervalues") && pass0["constantshadervalues"].is_object()) {
                                const auto& csv = pass0["constantshadervalues"];
                                if (csv.contains("ui_editor_properties_overbright")) {
                                    p.overbright = parseWeFloat(csv["ui_editor_properties_overbright"], 1.0f);
                                }
                            }
                            if (pass0.contains("textures") && pass0["textures"].is_array() && !pass0["textures"].empty() && pass0["textures"][0].is_string()) {
                                p.textureName = pass0["textures"][0].get<std::string>();
                            }
                        }
                    }
                }
                outScene.particles.push_back(std::move(p));
            }
        }

        // 3D Model layer
        if (obj.contains("model") && obj["model"].is_string()) {
            ModelObjectDef m;
            m.id = oid;
            m.renderOrder = curOrder;
            m.name = obj.value("name", "");
            m.visible = visible;
            m.origin = worldOrigin;
            m.scale = worldScale;
            m.angles = worldAngles;
            if (obj.contains("alpha")) m.alpha = evalUserFloat(obj["alpha"], userProps, 1.0f);
            if (obj.contains("color")) m.color = evalUserVec3(obj["color"], userProps, {1, 1, 1});
            m.modelFile = obj["model"].get<std::string>();
            outScene.models.push_back(std::move(m));
        }

        // Runtime camera object override
        if (obj.contains("camera") && obj["camera"].is_string()) {
            outScene.general.cameraEye = worldOrigin;
            Vec3 fwd = rotateEuler({0.0f, 0.0f, -1.0f}, worldAngles);
            Vec3 up = rotateEuler({0.0f, 1.0f, 0.0f}, worldAngles);
            outScene.general.cameraCenter = {worldOrigin.x + fwd.x, worldOrigin.y + fwd.y, worldOrigin.z + fwd.z};
            outScene.general.cameraUp = up;
            if (obj.contains("fov")) outScene.general.fov = evalUserFloat(obj["fov"], userProps, outScene.general.fov);
        }
    }

    return true;
}

} // namespace we

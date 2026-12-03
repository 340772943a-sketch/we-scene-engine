#include "script_engine.hpp"

#include <QDateTime>
#include <QString>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <regex>
#include <sstream>

namespace we {

namespace {

constexpr float kRad2Deg = 57.29577951308232f;
constexpr float kDeg2Rad = 0.017453292519943295f;

constexpr const char* kSceneScriptPrelude = R"JS(
function Vec2(x, y) {
    if (typeof x === 'string') {
        var p = x.trim().split(/\s+/);
        this.x = parseFloat(p[0]) || 0;
        this.y = parseFloat(p[1]) || 0;
    } else if (x && typeof x === 'object') {
        this.x = Number(x.x) || 0;
        this.y = Number(x.y) || 0;
    } else if (x === undefined) {
        this.x = 0; this.y = 0;
    } else {
        this.x = Number(x) || 0;
        this.y = (y !== undefined) ? (Number(y) || 0) : this.x;
    }
}
Vec2.prototype.copy = function() { return new Vec2(this.x, this.y); };
Vec2.prototype.add = function(v) { return (typeof v === 'number') ? new Vec2(this.x + v, this.y + v) : new Vec2(this.x + v.x, this.y + v.y); };
Vec2.prototype.subtract = function(v) { return (typeof v === 'number') ? new Vec2(this.x - v, this.y - v) : new Vec2(this.x - v.x, this.y - v.y); };
Vec2.prototype.multiply = function(v) { return (typeof v === 'number') ? new Vec2(this.x * v, this.y * v) : new Vec2(this.x * v.x, this.y * v.y); };
Vec2.prototype.divide = function(v) { return (typeof v === 'number') ? new Vec2(this.x / (v || 1), this.y / (v || 1)) : new Vec2(this.x / (v.x || 1), this.y / (v.y || 1)); };
Vec2.prototype.length = function() { return Math.sqrt(this.x * this.x + this.y * this.y); };
Vec2.prototype.lengthSqr = function() { return this.x * this.x + this.y * this.y; };
Vec2.prototype.normalize = function() { var l = this.length(); return l > 1e-8 ? new Vec2(this.x / l, this.y / l) : new Vec2(0, 0); };
Vec2.prototype.dot = function(v) { return this.x * v.x + this.y * v.y; };
Vec2.prototype.toString = function() { return this.x + ' ' + this.y; };

function Vec3(x, y, z) {
    if (typeof x === 'string') {
        var p = x.trim().split(/\s+/);
        this.x = parseFloat(p[0]) || 0;
        this.y = parseFloat(p[1]) || 0;
        this.z = parseFloat(p[2]) || 0;
    } else if (x && typeof x === 'object') {
        this.x = Number(x.x) || 0;
        this.y = Number(x.y) || 0;
        this.z = Number(x.z) || 0;
    } else if (x === undefined) {
        this.x = 0; this.y = 0; this.z = 0;
    } else if (y === undefined) {
        this.x = Number(x) || 0; this.y = this.x; this.z = this.x;
    } else {
        this.x = Number(x) || 0;
        this.y = Number(y) || 0;
        this.z = Number(z) || 0;
    }
}
Vec3.prototype.copy = function() { return new Vec3(this.x, this.y, this.z); };
Vec3.prototype.add = function(v) { return (typeof v === 'number') ? new Vec3(this.x + v, this.y + v, this.z + v) : new Vec3(this.x + v.x, this.y + v.y, this.z + (v.z || 0)); };
Vec3.prototype.subtract = function(v) { return (typeof v === 'number') ? new Vec3(this.x - v, this.y - v, this.z - v) : new Vec3(this.x - v.x, this.y - v.y, this.z - (v.z || 0)); };
Vec3.prototype.multiply = function(v) { return (typeof v === 'number') ? new Vec3(this.x * v, this.y * v, this.z * v) : new Vec3(this.x * v.x, this.y * v.y, this.z * (v.z !== undefined ? v.z : 1)); };
Vec3.prototype.divide = function(v) { return (typeof v === 'number') ? new Vec3(this.x / (v || 1), this.y / (v || 1), this.z / (v || 1)) : new Vec3(this.x / (v.x || 1), this.y / (v.y || 1), this.z / (v.z || 1)); };
Vec3.prototype.length = function() { return Math.sqrt(this.x * this.x + this.y * this.y + this.z * this.z); };
Vec3.prototype.lengthSqr = function() { return this.x * this.x + this.y * this.y + this.z * this.z; };
Vec3.prototype.normalize = function() { var l = this.length(); return l > 1e-8 ? new Vec3(this.x / l, this.y / l, this.z / l) : new Vec3(0, 0, 0); };
Vec3.prototype.dot = function(v) { return this.x * v.x + this.y * v.y + this.z * (v.z || 0); };
Vec3.prototype.cross = function(v) { return new Vec3(this.y * v.z - this.z * v.y, this.z * v.x - this.x * v.z, this.x * v.y - this.y * v.x); };
Vec3.prototype.distance = function(v) { return this.subtract(v).length(); };
Vec3.prototype.mix = function(v, t) { return (!v || typeof v !== 'object') ? this.copy() : new Vec3(this.x + (v.x - this.x) * t, this.y + (v.y - this.y) * t, this.z + ((v.z || 0) - this.z) * t); };
Vec3.prototype.toString = function() { return this.x + ' ' + this.y + ' ' + this.z; };

function createScriptProperties() {
    var props = {};
    var b = {
        addSlider: function(o) { if (o && o.name) props[o.name] = (o.value !== undefined) ? Number(o.value) : 0; return b; },
        addCheckbox: function(o) { if (o && o.name) props[o.name] = Boolean(o.value); return b; },
        addCombo: function(o) { if (o && o.name) props[o.name] = (o.value !== undefined) ? o.value : (o.options && o.options[0] ? o.options[0].value : ''); return b; },
        addText: function(o) { if (o && o.name) props[o.name] = (o.value !== undefined) ? String(o.value) : ''; return b; },
        addColor: function(o) { if (o && o.name) props[o.name] = new Vec3(o.value || '1 1 1'); return b; },
        addFile: function(o) { if (o && o.name) props[o.name] = o.value || ''; return b; },
        finish: function() { return props; }
    };
    return b;
}

var shared = {};
var WEMath = {
    deg2rad: Math.PI / 180.0,
    rad2deg: 180.0 / Math.PI,
    clamp: function(x, a, b) { return Math.max(a, Math.min(b, x)); },
    mix: function(a, b, t) { return a + (b - a) * t; },
    smoothStep: function(a, b, x) { var t = Math.max(0, Math.min(1, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
};

function _weMakeAudioBuf(n) {
    var l = [], r = [], a = [];
    for (var i = 0; i < n; ++i) { l.push(0); r.push(0); a.push(0); }
    return { left: l, right: r, average: a };
}
var _weAudio16 = _weMakeAudioBuf(16);
var _weAudio32 = _weMakeAudioBuf(32);
var _weAudio64 = _weMakeAudioBuf(64);

var engine = {
    frametime: 0.016,
    runtime: 0.0,
    canvasSize: new Vec2(1920, 1080),
    screenResolution: new Vec2(1920, 1080),
    userProperties: {},
    AUDIO_RESOLUTION_16: 16,
    AUDIO_RESOLUTION_32: 32,
    AUDIO_RESOLUTION_64: 64,
    registerAudioBuffers: function(res) {
        if (res === 64) return _weAudio64;
        if (res === 32) return _weAudio32;
        return _weAudio16;
    },
    isRunningInEditor: function() { return false; },
    isScreensaver: function() { return false; }
};

var MediaPlaybackEvent = {
    PLAYBACK_PLAYING: 0,
    PLAYBACK_PAUSED: 1,
    PLAYBACK_STOPPED: 2
};

var input = {
    cursorScreenPosition: new Vec2(0.5, 0.5),
    cursorWorldPosition: new Vec3(960, 540, 0),
    cursorLeftDown: false
};

var _weLayersByName = {};
var _weAllLayers = [];
var _weDummyVideoTex = { play: function() {}, pause: function() {}, stop: function() {}, isPlaying: function() { return true; } };
var _weDummyAnim = { frameCount: 1, rate: 1, play: function() {}, pause: function() {}, stop: function() {}, isPlaying: function() { return false; }, setFrame: function() {}, getFrame: function() { return 0; }, getFrameCount: function() { return 1; } };
function _weAttachLayerMethods(obj) {
    obj.getVideoTexture = function() { return _weDummyVideoTex; };
    obj.getAnimation = function() { return _weDummyAnim; };
    obj.getAnimationLayer = function() { return _weDummyAnim; };
    obj.getTextureAnimation = function() { return _weDummyAnim; };
    obj.getParent = function() { return this._parent || null; };
    obj.getTransformMatrix = function() {
        var ox = this.origin ? this.origin.x : 0;
        var oy = this.origin ? this.origin.y : 0;
        var oz = this.origin ? this.origin.z : 0;
        var cur = this._parent;
        while (cur) {
            var sx = cur.scale ? cur.scale.x : 1;
            var sy = cur.scale ? cur.scale.y : 1;
            var sz = cur.scale ? cur.scale.z : 1;
            ox = (cur.origin ? cur.origin.x : 0) + ox * sx;
            oy = (cur.origin ? cur.origin.y : 0) + oy * sy;
            oz = (cur.origin ? cur.origin.z : 0) + oz * sz;
            cur = cur._parent;
        }
        return { m: [1,0,0,0, 0,1,0,0, 0,0,1,0, ox,oy,oz,1] };
    };
    obj.play = function() {};
    obj.pause = function() {};
    obj.stop = function() {};
    obj.isPlaying = function() { return false; };
    return obj;
}
var thisScene = {
    getLayer: function(name) { return _weLayersByName[name] || null; },
    enumerateLayers: function() { return _weAllLayers.slice(); },
    getLayerCount: function() { return _weAllLayers.length; },
    getInitialLayerCount: function() { return _weAllLayers.length; },
    createLayer: function(cfg) { return _weAttachLayerMethods(cfg || {}); },
    on: function() {}
};
var scene = thisScene;

var _weStore = {};
var localStorage = {
    LOCATION_GLOBAL: 'global',
    LOCATION_SCREEN: 'screen',
    get: function(k) { return Object.prototype.hasOwnProperty.call(_weStore, k) ? _weStore[k] : undefined; },
    set: function(k, v) { _weStore[k] = v; },
    'delete': function(k) { delete _weStore[k]; },
    clear: function() { _weStore = {}; },
    getItem: function(k) { return Object.prototype.hasOwnProperty.call(_weStore, k) ? _weStore[k] : null; },
    setItem: function(k, v) { _weStore[k] = v; },
    removeItem: function(k) { delete _weStore[k]; }
};

var console = {
    log: function() {},
    warn: function() {},
    error: function() {}
};
)JS";

std::string wrapSceneScript(const std::string& rawCode) {
    std::string code = rawCode;
    if (code.size() >= 3 && (unsigned char)code[0] == 0xEF && (unsigned char)code[1] == 0xBB && (unsigned char)code[2] == 0xBF) {
        code.erase(0, 3);
    }
    code.erase(std::remove(code.begin(), code.end(), '\r'), code.end());
    // Replace UTF-8 non-breaking spaces (U+00A0: 0xC2 0xA0) with ASCII spaces so regexes & QJSEngine parse them cleanly
    for (size_t pos = 0; (pos = code.find("\xC2\xA0", pos)) != std::string::npos; ) {
        code.replace(pos, 2, " ");
        pos += 1;
    }

    // Strip ES module import statements and export prefixes
    code = std::regex_replace(code, std::regex(R"(^\s*import\s+[^\n;]+;?[ \t]*$)", std::regex::multiline), "");
    code = std::regex_replace(code, std::regex(R"(\bexport\s+default\s+)"), "");
    code = std::regex_replace(code, std::regex(R"(\bexport\s+(?=(?:var|let|const|function|class)\b))"), "");
    // Transpile ES2018 object shallow copy {...expr} -> Object.assign({}, expr) for QJSEngine
    code = std::regex_replace(code, std::regex(R"(\{\s*\.\.\.([A-Za-z_$][A-Za-z0-9_$.]*)\s*\})"), "Object.assign({}, $1)");

    std::ostringstream oss;
    oss << "(function(__propOverrides, thisLayer) {\n"
        << "  var thisObject = thisLayer;\n"
        << code << "\n"
        << "  if (typeof scriptProperties === 'object' && scriptProperties && __propOverrides) {\n"
        << "    for (var __k in __propOverrides) {\n"
        << "      if (Object.prototype.hasOwnProperty.call(__propOverrides, __k)) {\n"
        << "        var __v = __propOverrides[__k];\n"
        << "        if (scriptProperties[__k] instanceof Vec3 && typeof __v === 'string') {\n"
        << "          scriptProperties[__k] = new Vec3(__v);\n"
        << "        } else if (typeof scriptProperties[__k] === 'boolean') {\n"
        << "          scriptProperties[__k] = Boolean(__v);\n"
        << "        } else if (typeof scriptProperties[__k] === 'number' && typeof __v !== 'number') {\n"
        << "          scriptProperties[__k] = Number(__v);\n"
        << "        } else {\n"
        << "          scriptProperties[__k] = __v;\n"
        << "        }\n"
        << "      }\n"
        << "    }\n"
        << "  }\n"
        << "  return {\n"
        << "    init: (typeof init === 'function') ? init : null,\n"
        << "    update: (typeof update === 'function') ? update : null,\n"
        << "    applyUserProperties: (typeof applyUserProperties === 'function') ? applyUserProperties : null,\n"
        << "    cursorDown: (typeof cursorDown === 'function') ? cursorDown : null,\n"
        << "    cursorUp: (typeof cursorUp === 'function') ? cursorUp : null,\n"
        << "    cursorMove: (typeof cursorMove === 'function') ? cursorMove : null\n"
        << "  };\n"
        << "})";
    return oss.str();
}

QJSValue jsonToJS(QJSEngine& js, const nlohmann::json& j) {
    if (j.is_boolean()) return QJSValue(j.get<bool>());
    if (j.is_number()) return QJSValue(j.get<double>());
    if (j.is_string()) return QJSValue(QString::fromStdString(j.get<std::string>()));
    if (j.is_array()) {
        QJSValue arr = js.newArray((uint)j.size());
        for (size_t i = 0; i < j.size(); ++i) arr.setProperty((uint)i, jsonToJS(js, j[i]));
        return arr;
    }
    if (j.is_object()) {
        QJSValue obj = js.newObject();
        for (auto& [k, v] : j.items()) obj.setProperty(QString::fromStdString(k), jsonToJS(js, v));
        return obj;
    }
    return QJSValue::UndefinedValue;
}

template <size_t N>
void uploadAudioArray(QJSValue& bufObj, const std::array<float, N>& left, const std::array<float, N>& right) {
    QJSValue jl = bufObj.property("left");
    QJSValue jr = bufObj.property("right");
    QJSValue ja = bufObj.property("average");
    for (size_t i = 0; i < N; ++i) {
        jl.setProperty((uint)i, (double)left[i]);
        jr.setProperty((uint)i, (double)right[i]);
        ja.setProperty((uint)i, 0.5 * ((double)left[i] + (double)right[i]));
    }
}

} // namespace

void SceneScriptEngine::init(const SceneData& scene) {
    nodes_.clear();
    nodeOrder_.clear();
    compiledScripts_.clear();
    orthoW_ = std::max(1, scene.general.orthoWidth);
    orthoH_ = std::max(1, scene.general.orthoHeight);

    for (const auto& n : scene.nodes) {
        LiveNodeState st;
        st.id = n.id;
        st.parent = n.parent;
        st.name = n.name;
        st.localVisible = n.visible;
        st.localAlpha = n.alpha;
        st.localOrigin = n.origin;
        st.localScale = n.scale;
        st.localAngles = n.angles;
        st.localColor = n.color;
        st.size = n.size;
        st.localText = n.text;
        nodes_[st.id] = st;
        nodeOrder_.push_back(st.id);
    }
    resolveAllWorldTransforms();

    if (scene.scripts.empty()) {
        return;
    }

    js_ = std::make_unique<QJSEngine>();
    QJSValue preRes = js_->evaluate(QString::fromUtf8(kSceneScriptPrelude));
    if (preRes.isError()) {
        std::cerr << "[Script] Prelude error: " << preRes.toString().toStdString() << "\n";
        return;
    }

    QJSValue glob = js_->globalObject();
    jsEngineObj_ = glob.property("engine");
    jsInputObj_ = glob.property("input");
    jsAudio16_ = glob.property("_weAudio16");
    jsAudio32_ = glob.property("_weAudio32");
    jsAudio64_ = glob.property("_weAudio64");
    jsVec2Ctor_ = glob.property("Vec2");
    jsVec3Ctor_ = glob.property("Vec3");

    QJSValue cs = jsVec2Ctor_.callAsConstructor({QJSValue(orthoW_), QJSValue(orthoH_)});
    jsEngineObj_.setProperty("canvasSize", cs);
    jsEngineObj_.setProperty("screenResolution", cs);
    jsEngineObj_.setProperty("userProperties", jsonToJS(*js_, scene.resolvedUserProps));

    QJSValue layersMap = glob.property("_weLayersByName");
    QJSValue allLayers = glob.property("_weAllLayers");
    QJSValue attachFn = glob.property("_weAttachLayerMethods");
    uint layerIdx = 0;
    for (int id : nodeOrder_) {
        auto& n = nodes_[id];
        QJSValue lobj = js_->newObject();
        lobj.setProperty("name", QString::fromStdString(n.name));
        lobj.setProperty("visible", n.localVisible);
        lobj.setProperty("alpha", (double)n.localAlpha);
        lobj.setProperty("size", jsVec2Ctor_.callAsConstructor({n.size.x, n.size.y}));
        lobj.setProperty("origin", jsVec3Ctor_.callAsConstructor({n.localOrigin.x, n.localOrigin.y, n.localOrigin.z}));
        lobj.setProperty("scale", jsVec3Ctor_.callAsConstructor({n.localScale.x, n.localScale.y, n.localScale.z}));
        lobj.setProperty("angles", jsVec3Ctor_.callAsConstructor({n.localAngles.x * kRad2Deg, n.localAngles.y * kRad2Deg, n.localAngles.z * kRad2Deg}));
        lobj.setProperty("text", QString::fromStdString(n.localText));
        if (attachFn.isCallable()) attachFn.call({lobj});
        n.jsLayerObj = lobj;
        n.lastJsVisible = n.localVisible;
        n.lastJsAlpha = n.localAlpha;
        allLayers.setProperty(layerIdx++, lobj);
        if (!n.name.empty()) {
            layersMap.setProperty(QString::fromStdString(n.name), lobj);
        }
    }
    // Wire parent references on JS layer proxies so layer.getParent() works
    for (int id : nodeOrder_) {
        auto& n = nodes_[id];
        if (!n.jsLayerObj.isObject() || n.parent < 0) continue;
        auto pit = nodes_.find(n.parent);
        if (pit != nodes_.end() && pit->second.jsLayerObj.isObject()) {
            n.jsLayerObj.setProperty("_parent", pit->second.jsLayerObj);
        }
    }

    int okCount = 0;
    int errCount = 0;
    for (const auto& sb : scene.scripts) {
        if (!nodes_.count(sb.objectId)) continue;
        std::string wrapped = wrapSceneScript(sb.code);
        QJSValue factory = js_->evaluate(QString::fromStdString(wrapped));
        if (factory.isError() || !factory.isCallable()) {
            ++errCount;
            std::cerr << "[Script] Compile error on obj " << sb.objectId << "." << sb.propName
                      << ": " << factory.toString().toStdString() << "\n";
            continue;
        }

        QJSValue propOv = jsonToJS(*js_, sb.scriptProperties);
        QJSValue thisLayer = nodes_[sb.objectId].jsLayerObj;
        if (!thisLayer.isObject()) thisLayer = js_->newObject();

        QJSValue mod = factory.call({propOv, thisLayer});
        if (mod.isError() || !mod.isObject()) {
            ++errCount;
            std::cerr << "[Script] Init module error on obj " << sb.objectId << "." << sb.propName
                      << ": " << mod.toString().toStdString() << "\n";
            continue;
        }

        CompiledScript csItem;
        csItem.objectId = sb.objectId;
        csItem.propName = sb.propName;
        csItem.initFn = mod.property("init");
        csItem.updateFn = mod.property("update");
        csItem.applyUserPropsFn = mod.property("applyUserProperties");
        csItem.cursorDownFn = mod.property("cursorDown");
        csItem.cursorUpFn = mod.property("cursorUp");
        csItem.cursorMoveFn = mod.property("cursorMove");

        if (csItem.applyUserPropsFn.isCallable()) {
            QJSValue ures = csItem.applyUserPropsFn.call({jsEngineObj_.property("userProperties")});
            if (ures.isError()) {
                std::cerr << "[Script] applyUserProperties error on obj " << sb.objectId << "." << sb.propName
                          << ": " << ures.toString().toStdString() << "\n";
            }
        }

        if (csItem.initFn.isCallable()) {
            QJSValue curVal = readPropAsJS(nodes_[sb.objectId], sb.propName);
            QJSValue initRes = csItem.initFn.call({curVal});
            if (initRes.isError()) {
                ++errCount;
                std::cerr << "[Script] Init error on obj " << sb.objectId << "." << sb.propName
                          << ": " << initRes.toString().toStdString() << "\n";
                csItem.failed = true;
            } else if (!initRes.isUndefined() && !initRes.isNull()) {
                writeJSToProp(nodes_[sb.objectId], sb.propName, initRes);
            }
        }
        compiledScripts_.push_back(std::move(csItem));
        ++okCount;
    }

    resolveAllWorldTransforms();
    std::cout << "[Script] Initialized " << okCount << " SceneScript(s)"
              << (errCount > 0 ? (" (" + std::to_string(errCount) + " skipped)") : "") << "\n";
}

QJSValue SceneScriptEngine::readPropAsJS(const LiveNodeState& node, const std::string& prop) {
    if (prop == "visible") return QJSValue(node.localVisible);
    if (prop == "alpha") return QJSValue((double)node.localAlpha);
    if (prop == "origin") return jsVec3Ctor_.callAsConstructor({node.localOrigin.x, node.localOrigin.y, node.localOrigin.z});
    if (prop == "scale") return jsVec3Ctor_.callAsConstructor({node.localScale.x, node.localScale.y, node.localScale.z});
    if (prop == "angles") return jsVec3Ctor_.callAsConstructor({node.localAngles.x * kRad2Deg, node.localAngles.y * kRad2Deg, node.localAngles.z * kRad2Deg});
    if (prop == "color") return jsVec3Ctor_.callAsConstructor({node.localColor.x, node.localColor.y, node.localColor.z});
    if (prop == "text") return QJSValue(QString::fromStdString(node.localText));
    return QJSValue::UndefinedValue;
}

void SceneScriptEngine::writeJSToProp(LiveNodeState& node, const std::string& prop, const QJSValue& val) {
    if (val.isUndefined() || val.isNull() || val.isError()) return;
    if (prop == "visible") {
        node.localVisible = val.toBool();
    } else if (prop == "alpha") {
        double v = val.toNumber();
        if (std::isfinite(v)) node.localAlpha = (float)v;
    } else if (prop == "origin" || prop == "scale" || prop == "angles" || prop == "color") {
        Vec3 out;
        if (val.isObject()) {
            out.x = (float)val.property("x").toNumber();
            out.y = (float)val.property("y").toNumber();
            QJSValue vz = val.property("z");
            out.z = vz.isUndefined() ? 0.0f : (float)vz.toNumber();
        } else if (val.isNumber()) {
            float f = (float)val.toNumber();
            out = {f, f, f};
        } else if (val.isString()) {
            std::istringstream iss(val.toString().toStdString());
            iss >> out.x >> out.y >> out.z;
        } else {
            return;
        }
        if (!std::isfinite(out.x) || !std::isfinite(out.y) || !std::isfinite(out.z)) return;
        if (prop == "origin") node.localOrigin = out;
        else if (prop == "scale") node.localScale = out;
        else if (prop == "angles") node.localAngles = {out.x * kDeg2Rad, out.y * kDeg2Rad, out.z * kDeg2Rad};
        else if (prop == "color") node.localColor = out;
    } else if (prop == "text") {
        node.localText = val.toString().toStdString();
    }
}

void SceneScriptEngine::update(double dt, double elapsedTime, const AudioSpectrum& audio, float pointerX, float pointerY, bool pointerDown) {
    if (!js_ || compiledScripts_.empty()) return;

    jsEngineObj_.setProperty("frametime", dt);
    jsEngineObj_.setProperty("runtime", elapsedTime);
    {
        QTime nowT = QTime::currentTime();
        double tod = (nowT.hour() * 3600.0 + nowT.minute() * 60.0 + nowT.second()) / 86400.0;
        jsEngineObj_.setProperty("timeOfDay", tod);
    }
    QJSValue csp = jsInputObj_.property("cursorScreenPosition");
    csp.setProperty("x", (double)pointerX);
    csp.setProperty("y", (double)pointerY);
    QJSValue cwp = jsInputObj_.property("cursorWorldPosition");
    cwp.setProperty("x", (double)pointerX * orthoW_);
    cwp.setProperty("y", (double)pointerY * orthoH_);
    jsInputObj_.setProperty("cursorLeftDown", pointerDown);

    bool pressedEdge = (pointerDown && !prevPointerDown_);
    bool releasedEdge = (!pointerDown && prevPointerDown_);
    bool moved = (std::abs(pointerX - prevPointerX_) > 1e-4f || std::abs(pointerY - prevPointerY_) > 1e-4f);
    if (pressedEdge || releasedEdge || moved) {
        QJSValue evt = js_->newObject();
        evt.setProperty("worldPosition", jsVec3Ctor_.callAsConstructor({(double)pointerX * orthoW_, (double)pointerY * orthoH_, 0.0}));
        evt.setProperty("screenPosition", jsVec2Ctor_.callAsConstructor({(double)pointerX, (double)pointerY}));
        evt.setProperty("x", (double)pointerX);
        evt.setProperty("y", (double)pointerY);
        for (auto& cs : compiledScripts_) {
            if (cs.failed) continue;
            if (pressedEdge && cs.cursorDownFn.isCallable()) cs.cursorDownFn.call({evt});
            if (releasedEdge && cs.cursorUpFn.isCallable()) cs.cursorUpFn.call({evt});
            if (moved && cs.cursorMoveFn.isCallable()) cs.cursorMoveFn.call({evt});
        }
    }
    prevPointerDown_ = pointerDown;
    prevPointerX_ = pointerX;
    prevPointerY_ = pointerY;

    uploadAudioArray(jsAudio16_, audio.left16, audio.right16);
    uploadAudioArray(jsAudio32_, audio.left32, audio.right32);
    uploadAudioArray(jsAudio64_, audio.left64, audio.right64);

    for (auto& cs : compiledScripts_) {
        if (cs.failed || !cs.updateFn.isCallable()) continue;
        auto it = nodes_.find(cs.objectId);
        if (it == nodes_.end()) continue;

        QJSValue curVal = readPropAsJS(it->second, cs.propName);
        QJSValue res = cs.updateFn.call({curVal});
        if (res.isError()) {
            cs.failed = true;
            if (it->second.worldVisible) {
                std::cerr << "[Script] Runtime error on obj " << cs.objectId << "." << cs.propName
                          << ": " << res.toString().toStdString() << "\n";
            }
            continue;
        }
        if (!res.isUndefined() && !res.isNull()) {
            writeJSToProp(it->second, cs.propName, res);
            if (it->second.jsLayerObj.isObject()) {
                if (cs.propName == "visible") {
                    it->second.jsLayerObj.setProperty("visible", it->second.localVisible);
                    it->second.lastJsVisible = it->second.localVisible;
                } else if (cs.propName == "alpha") {
                    it->second.jsLayerObj.setProperty("alpha", (double)it->second.localAlpha);
                    it->second.lastJsAlpha = it->second.localAlpha;
                }
            }
        }
    }

    // Sync cross-layer mutations made on thisScene.getLayer(name).visible / .alpha back to C++
    for (int id : nodeOrder_) {
        auto& n = nodes_[id];
        if (!n.jsLayerObj.isObject()) continue;
        bool jv = n.jsLayerObj.property("visible").toBool();
        if (jv != n.lastJsVisible) {
            n.localVisible = jv;
            n.lastJsVisible = jv;
        }
        double ja = n.jsLayerObj.property("alpha").toNumber();
        if (std::isfinite(ja) && std::abs((float)ja - n.lastJsAlpha) > 1e-5f) {
            n.localAlpha = (float)ja;
            n.lastJsAlpha = (float)ja;
        }
    }

    resolveAllWorldTransforms();
}

void SceneScriptEngine::resolveAllWorldTransforms() {
    std::unordered_map<int, int> state; // 0=unvisited, 1=visiting, 2=done
    auto resolveOne = [&](auto&& self, int id) -> void {
        auto it = nodes_.find(id);
        if (it == nodes_.end()) return;
        if (state[id] == 2 || state[id] == 1) return;
        state[id] = 1;
        auto& n = it->second;
        n.worldVisible = n.localVisible;
        n.worldOrigin = n.localOrigin;
        n.worldScale = n.localScale;
        n.worldAngles = n.localAngles;

        if (n.parent >= 0 && nodes_.count(n.parent)) {
            self(self, n.parent);
            const auto& p = nodes_[n.parent];
            n.worldVisible = n.localVisible && p.worldVisible;
            Vec3 scaled{
                n.localOrigin.x * p.worldScale.x,
                n.localOrigin.y * p.worldScale.y,
                n.localOrigin.z * p.worldScale.z
            };
            Vec3 rot = rotateEuler(scaled, p.worldAngles);
            n.worldOrigin.x = p.worldOrigin.x + rot.x;
            n.worldOrigin.y = p.worldOrigin.y + rot.y;
            n.worldOrigin.z = p.worldOrigin.z + rot.z;
            n.worldScale.x = n.localScale.x * p.worldScale.x;
            n.worldScale.y = n.localScale.y * p.worldScale.y;
            n.worldScale.z = n.localScale.z * p.worldScale.z;
            n.worldAngles.x = n.localAngles.x + p.worldAngles.x;
            n.worldAngles.y = n.localAngles.y + p.worldAngles.y;
            n.worldAngles.z = n.localAngles.z + p.worldAngles.z;
        }
        state[id] = 2;
    };
    for (int id : nodeOrder_) {
        resolveOne(resolveOne, id);
    }
}

const LiveNodeState* SceneScriptEngine::findNode(int id) const {
    auto it = nodes_.find(id);
    return (it != nodes_.end()) ? &it->second : nullptr;
}

} // namespace we

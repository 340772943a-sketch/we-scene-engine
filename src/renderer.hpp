#pragma once

#include "audio_fft.hpp"
#include "media.hpp"
#include "particles.hpp"
#include "scene.hpp"
#include "script_engine.hpp"
#include "shader_compiler.hpp"

#include <QOpenGLFunctions_3_3_Core>
#include <QString>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace we {

struct Framebuffer {
    GLuint fbo = 0;
    GLuint tex = 0;
    GLuint depthRbo = 0;
    int width = 0;
    int height = 0;

    void create(QOpenGLFunctions_3_3_Core* gl, int w, int h, bool withDepth = false);
    void destroy(QOpenGLFunctions_3_3_Core* gl);
};

class SceneRenderer {
public:
    bool init(QOpenGLFunctions_3_3_Core* gl, const SceneData& scene);
    void resize(QOpenGLFunctions_3_3_Core* gl, int width, int height);
    void render(QOpenGLFunctions_3_3_Core* gl, double dt, const AudioSpectrum& audio, float pointerX, float pointerY, GLuint targetFbo, bool pointerDown = false);
    void shutdown(QOpenGLFunctions_3_3_Core* gl);

private:
    struct CachedCustomUniform {
        GLint loc = -1;
        int kind = 0; // 0=float, 1=int, 2=vec2, 3=vec3, 4=vec4
        float vals[4] = {};
        bool hasAudio = false;
        AudioScriptBinding audio;
    };

    struct PassUniformCache {
        GLint locMvp = -1;
        GLint locEffMvp = -1;
        GLint locEffMvpInv = -1;
        GLint locEffTexProj = -1;
        GLint locEffTexProjInv = -1;
        GLint locTime = -1;
        GLint locFrametime = -1;
        GLint locPointerPos = -1;
        GLint locPointerLast = -1;
        GLint locPointerState = -1;
        GLint locParallaxPos = -1;
        GLint locTexelSize = -1;
        GLint locScreen = -1;
        GLint locAudio16L = -1, locAudio16R = -1;
        GLint locAudio32L = -1, locAudio32R = -1;
        GLint locAudio64L = -1, locAudio64R = -1;

        GLint locTex[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
        GLint locTexRes[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
        int bindMode[8] = {}; // 0=prevFbo, 1=customFbo, 2=staticTex
        std::string bindFboName[8];
        TextureResource resolvedTex[8];

        std::vector<CachedCustomUniform> customUniforms;
    };

    struct RuntimeEffectPass {
        EffectPassDef def;
        CompiledShader shader;
        std::vector<TextureResource> boundTextures;
        PassUniformCache ucache;
    };

    struct RuntimeImageObject {
        ImageObjectDef def;
        TextureResource baseTex;
        std::vector<RuntimeEffectPass> activePasses;
        std::vector<EffectFboDef> fboDefs;
        std::map<std::string, Framebuffer> customFbos;
        int customFboBaseW = 0;
        int customFboBaseH = 0;
        bool hasPuppet = false;
        bool hasFailedEffect = false;
        int scriptTexFrame = -1;
        MdlModel puppetModel;
        GLuint puppetVao = 0;
        GLuint puppetVbo = 0;
        GLuint puppetEbo = 0;
    };

    struct RuntimeParticleObject {
        ParticleSystem system;
        TextureResource tex;
    };

    struct RuntimeTextObject {
        TextObjectDef def;
        std::string lastRenderedText;
        GLuint texId = 0;
        int texW = 0;
        int texH = 0;
    };

    struct RuntimeModelObject {
        ModelObjectDef def;
        MdlModel model;
        TextureResource baseTex;
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        bool valid = false;
    };

    struct DrawItem {
        int order;
        int kind; // 0 = image, 1 = particle, 2 = text, 3 = translucent 3D model
        size_t idx;
    };

    void ensureFbos(QOpenGLFunctions_3_3_Core* gl, int w, int h);
    void setBlendMode(QOpenGLFunctions_3_3_Core* gl, const std::string& mode);
    void buildPassUniformCache(QOpenGLFunctions_3_3_Core* gl, RuntimeEffectPass& pass);
    void bindUniformsForPass(
        QOpenGLFunctions_3_3_Core* gl,
        RuntimeEffectPass& pass,
        GLuint prevTex,
        int prevW,
        int prevH,
        int outW,
        int outH,
        const std::map<std::string, Framebuffer>& customFbos,
        float dt,
        const AudioSpectrum& audio,
        float pointerX,
        float pointerY,
        bool pointerDown);

    SceneData scene_;
    SceneScriptEngine scriptEngine_;
    TextureManager textures_;
    std::vector<RuntimeImageObject> images_;
    std::vector<RuntimeModelObject> models_;
    std::vector<RuntimeParticleObject> particles_;
    std::vector<RuntimeTextObject> texts_;
    std::unordered_map<std::string, QString> loadedFontFamilies_;
    std::vector<int> loadedFontIds_;
    std::vector<DrawItem> drawList_;
    std::vector<std::array<float, 16>> skinMats_;

    // Built-in shaders + cached uniform locations
    GLuint progGenericImage_ = 0;
    GLint genLocMvp_ = -1, genLocUvRect_ = -1, genLocAlpha_ = -1, genLocColor_ = -1, genLocTex0_ = -1;

    GLuint progPuppet_ = 0;
    GLint pupLocMvp_ = -1, pupLocNumBones_ = -1, pupLocBones_ = -1, pupLocAlpha_ = -1, pupLocColor_ = -1, pupLocTex0_ = -1;

    GLuint progParticle_ = 0;
    GLint partLocViewProj_ = -1, partLocOverbright_ = -1, partLocTex0_ = -1;

    GLuint progBloomExtract_ = 0;
    GLint blmExLocTex0_ = -1, blmExLocThresh_ = -1;

    GLuint progBloomBlur_ = 0;
    GLint blmBlLocTex0_ = -1, blmBlLocDir_ = -1;

    GLuint progBloomCombine_ = 0;
    GLint blmCbLocScene_ = -1, blmCbLocBloom_ = -1, blmCbLocStrength_ = -1;
    GLint blmCbLocTint_ = -1, blmCbLocUvScale_ = -1, blmCbLocUvOffset_ = -1;

    // Geometry
    GLuint quadVao_ = 0;
    GLuint quadVbo_ = 0;
    GLuint quadFlippedVao_ = 0;
    GLuint quadFlippedVbo_ = 0;
    GLuint particleVao_ = 0;
    GLuint particleQuadVbo_ = 0;
    GLuint particleInstVbo_ = 0;

    // FBOs
    Framebuffer sceneFbo_;
    Framebuffer pingPong_[2];
    Framebuffer bloomFbo_[2];

    int viewWidth_ = 1920;
    int viewHeight_ = 1080;
    int fboWidth_ = 0;
    int fboHeight_ = 0;
    double elapsedTime_ = 0.0;
    uint64_t frameSeq_ = 0;
    float smoothPtrX_ = 0.5f;
    float smoothPtrY_ = 0.5f;
    float lastSmoothPtrX_ = 0.5f;
    float lastSmoothPtrY_ = 0.5f;
    bool ptrInitialized_ = false;
};

} // namespace we

#pragma once

#include "audio_fft.hpp"
#include "media.hpp"
#include "particles.hpp"
#include "scene.hpp"
#include "script_engine.hpp"
#include "shader_compiler.hpp"

#include <QOpenGLFunctions_3_3_Core>

#include <map>
#include <memory>
#include <string>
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
    struct RuntimeEffectPass {
        EffectPassDef def;
        CompiledShader shader;
        std::vector<TextureResource> boundTextures;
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

    void ensureFbos(QOpenGLFunctions_3_3_Core* gl, int w, int h);
    void setBlendMode(QOpenGLFunctions_3_3_Core* gl, const std::string& mode);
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

    // Built-in shaders
    GLuint progGenericImage_ = 0;
    GLuint progPuppet_ = 0;
    GLuint progParticle_ = 0;
    GLuint progBloomExtract_ = 0;
    GLuint progBloomBlur_ = 0;
    GLuint progBloomCombine_ = 0;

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
    float smoothPtrX_ = 0.5f;
    float smoothPtrY_ = 0.5f;
    float lastSmoothPtrX_ = 0.5f;
    float lastSmoothPtrY_ = 0.5f;
    bool ptrInitialized_ = false;
};

} // namespace we

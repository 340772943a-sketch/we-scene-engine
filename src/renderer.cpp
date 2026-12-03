#include "renderer.hpp"
#include "shader_headers.hpp"

#include <QDateTime>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>

namespace we {

void Framebuffer::create(QOpenGLFunctions_3_3_Core* gl, int w, int h, bool withDepth) {
    destroy(gl);
    width = std::max(1, w);
    height = std::max(1, h);

    gl->glGenTextures(1, &tex);
    gl->glBindTexture(GL_TEXTURE_2D, tex);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    gl->glGenFramebuffers(1, &fbo);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (withDepth) {
        gl->glGenRenderbuffers(1, &depthRbo);
        gl->glBindRenderbuffer(GL_RENDERBUFFER, depthRbo);
        gl->glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
        gl->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo);
        gl->glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    gl->glClearColor(0, 0, 0, 0);
    gl->glClear(GL_COLOR_BUFFER_BIT | (withDepth ? GL_DEPTH_BUFFER_BIT : 0));
    gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Framebuffer::destroy(QOpenGLFunctions_3_3_Core* gl) {
    if (depthRbo) { gl->glDeleteRenderbuffers(1, &depthRbo); depthRbo = 0; }
    if (fbo) { gl->glDeleteFramebuffers(1, &fbo); fbo = 0; }
    if (tex) { gl->glDeleteTextures(1, &tex); tex = 0; }
    width = height = 0;
}

namespace {

void makeIdentityRowMat(float m[16]) {
    std::memset(m, 0, sizeof(float) * 16);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// Row-vector ortho matrix: vec4(x, y, z, 1) * M maps [0..w]x[0..h] to [-1..1]x[-1..1]
void makeOrthoRowMat(float m[16], float w, float h) {
    std::memset(m, 0, sizeof(float) * 16);
    m[0] = 2.0f / std::max(1.0f, w);
    m[3] = -1.0f;
    m[5] = 2.0f / std::max(1.0f, h);
    m[7] = -1.0f;
    m[10] = 1.0f / 10000.0f;
    m[15] = 1.0f;
}

// Row-vector transform matrix for an image quad centered at origin with size, scale & Z-rotation in ortho space
void makeImageOrthoRowMat(float m[16], float orthoW, float orthoH, const Vec3& origin, const Vec2& size, const Vec3& scale, float angleZ) {
    float halfW = size.x * 0.5f * scale.x;
    float halfH = size.y * 0.5f * scale.y;
    float cz = std::cos(angleZ);
    float sz = std::sin(angleZ);
    float invW = 2.0f / std::max(1.0f, orthoW);
    float invH = 2.0f / std::max(1.0f, orthoH);
    float tx = origin.x * invW - 1.0f;
    float ty = origin.y * invH - 1.0f;
    // x_ndc = (x * halfW * cz - y * halfH * sz) * invW + tx
    // y_ndc = (x * halfW * sz + y * halfH * cz) * invH + ty
    std::memset(m, 0, sizeof(float) * 16);
    m[0] = halfW * cz * invW;
    m[1] = -halfH * sz * invW;
    m[3] = tx;
    m[4] = halfW * sz * invH;
    m[5] = halfH * cz * invH;
    m[7] = ty;
    m[10] = 1.0f;
    m[15] = 1.0f;
}

void mat4Mul(float out[16], const float a[16], const float b[16]) {
    float tmp[16];
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) {
                s += a[r * 4 + k] * b[k * 4 + c];
            }
            tmp[r * 4 + c] = s;
        }
    }
    std::memcpy(out, tmp, sizeof(tmp));
}

void makeLookAtRowMajor(float m[16], const Vec3& eye, const Vec3& center, const Vec3& up) {
    float fx = center.x - eye.x, fy = center.y - eye.y, fz = center.z - eye.z;
    float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fl > 1e-6f) { fx /= fl; fy /= fl; fz /= fl; } else { fx = 0; fy = 0; fz = -1; }

    // s = normalize(cross(f, up))
    float sx = fy * up.z - fz * up.y;
    float sy = fz * up.x - fx * up.z;
    float sz = fx * up.y - fy * up.x;
    float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (sl > 1e-6f) { sx /= sl; sy /= sl; sz /= sl; } else { sx = 1; sy = 0; sz = 0; }

    // u = cross(s, f)
    float ux = sy * fz - sz * fy;
    float uy = sz * fx - sx * fz;
    float uz = sx * fy - sy * fx;

    std::memset(m, 0, sizeof(float) * 16);
    m[0] = sx;  m[1] = sy;  m[2] = sz;  m[3] = -(sx * eye.x + sy * eye.y + sz * eye.z);
    m[4] = ux;  m[5] = uy;  m[6] = uz;  m[7] = -(ux * eye.x + uy * eye.y + uz * eye.z);
    m[8] = -fx; m[9] = -fy; m[10] = -fz; m[11] = (fx * eye.x + fy * eye.y + fz * eye.z);
    m[15] = 1.0f;
}

void makePerspectiveRowMajor(float m[16], float fovDeg, float aspect, float nearZ, float farZ) {
    float clampedFov = std::clamp(fovDeg, 1.0f, 175.0f);
    float n = std::max(1e-4f, nearZ);
    float f = std::max(n + 1.0f, farZ);
    float a = std::max(0.01f, aspect);
    float t = 1.0f / std::tan(clampedFov * 3.1415926535f / 360.0f);

    std::memset(m, 0, sizeof(float) * 16);
    m[0] = t / a;
    m[5] = t;
    m[10] = (f + n) / (n - f);
    m[11] = (2.0f * f * n) / (n - f);
    m[14] = -1.0f;
}

void makePerspScaledRowMat(float out[16], const float viewProj[16], const Vec3& origin, float sx, float sy, float sz, const Vec3& angles) {
    float r[3][3];
    makeEulerMat3(r, angles);

    float model[16] = {
        r[0][0] * sx, r[0][1] * sy, r[0][2] * sz, origin.x,
        r[1][0] * sx, r[1][1] * sy, r[1][2] * sz, origin.y,
        r[2][0] * sx, r[2][1] * sy, r[2][2] * sz, origin.z,
        0.0f,         0.0f,         0.0f,         1.0f
    };
    mat4Mul(out, viewProj, model);
}

void makeImagePerspRowMat(float out[16], const float viewProj[16], const Vec3& origin, const Vec2& size, const Vec3& scale, const Vec3& angles) {
    makePerspScaledRowMat(out, viewProj, origin, size.x * 0.5f * scale.x, size.y * 0.5f * scale.y, scale.z, angles);
}

void makeModel3DPerspRowMat(float out[16], const float viewProj[16], const Vec3& origin, const Vec3& scale, const Vec3& angles) {
    makePerspScaledRowMat(out, viewProj, origin, scale.x, scale.y, scale.z, angles);
}

Vec3 applyAlignmentOffset(const Vec3& origin, const Vec2& size, const Vec3& scale, const Vec3& angles, const std::string& align) {
    if (align.empty() || align == "center") return origin;
    float dx = 0.0f, dy = 0.0f;
    if (align.find("left") != std::string::npos) dx = size.x * 0.5f * scale.x;
    else if (align.find("right") != std::string::npos) dx = -size.x * 0.5f * scale.x;
    if (align.find("top") != std::string::npos) dy = -size.y * 0.5f * scale.y;
    else if (align.find("bottom") != std::string::npos) dy = size.y * 0.5f * scale.y;
    if (dx == 0.0f && dy == 0.0f) return origin;
    Vec3 rot = rotateEuler({dx, dy, 0.0f}, angles);
    return {origin.x + rot.x, origin.y + rot.y, origin.z + rot.z};
}

void evalSpritesheetUv(const TextureResource& tex, int scriptFrame, double elapsedTime, float& u0, float& v0, float& uS, float& vS) {
    u0 = 0.0f;
    v0 = 0.0f;
    uS = 1.0f;
    vS = 1.0f;
    if (tex.frames.empty()) return;
    size_t fi = 0;
    if (scriptFrame >= 0) {
        fi = (size_t)scriptFrame % tex.frames.size();
    } else if (tex.totalDuration > 0.0f && tex.frames[0].duration > 0.0f) {
        double t = std::fmod(elapsedTime, (double)tex.totalDuration);
        fi = (size_t)(t / tex.frames[0].duration) % tex.frames.size();
    }
    u0 = tex.frames[fi].u0;
    v0 = tex.frames[fi].v0;
    uS = tex.frames[fi].uScale;
    vS = tex.frames[fi].vScale;
}

bool isSkyboxScaleOrName(const ModelObjectDef& def) {
    float maxS = std::max({std::abs(def.scale.x), std::abs(def.scale.y), std::abs(def.scale.z)});
    return maxS >= 100.0f || def.name.find("天空盒") != std::string::npos;
}

} // namespace

bool SceneRenderer::init(QOpenGLFunctions_3_3_Core* gl, const SceneData& scene) {
    scene_ = scene;
    scriptEngine_.init(scene_);
    const bool hasScripts = scriptEngine_.hasScripts();
    textures_.init(gl, scene.rootDir);

    std::string err;
    progGenericImage_ = compileRawShader(gl, shaders::kGenericImageVert, shaders::kGenericImageFrag, &err);
    if (!progGenericImage_) { std::cerr << "[Renderer] GenericImage shader error: " << err << "\n"; return false; }
    genLocMvp_ = gl->glGetUniformLocation(progGenericImage_, "g_ModelViewProjectionMatrix");
    genLocUvRect_ = gl->glGetUniformLocation(progGenericImage_, "g_UvRect");
    genLocAlpha_ = gl->glGetUniformLocation(progGenericImage_, "g_Alpha");
    genLocColor_ = gl->glGetUniformLocation(progGenericImage_, "g_Color");
    genLocTex0_ = gl->glGetUniformLocation(progGenericImage_, "g_Texture0");

    progPuppet_ = compileRawShader(gl, shaders::kPuppetVert, shaders::kGenericImageFrag, &err);
    if (!progPuppet_) { std::cerr << "[Renderer] Puppet shader error: " << err << "\n"; return false; }
    pupLocMvp_ = gl->glGetUniformLocation(progPuppet_, "g_ModelViewProjectionMatrix");
    pupLocNumBones_ = gl->glGetUniformLocation(progPuppet_, "g_NumBones");
    pupLocBones_ = gl->glGetUniformLocation(progPuppet_, "g_Bones");
    pupLocAlpha_ = gl->glGetUniformLocation(progPuppet_, "g_Alpha");
    pupLocColor_ = gl->glGetUniformLocation(progPuppet_, "g_Color");
    pupLocTex0_ = gl->glGetUniformLocation(progPuppet_, "g_Texture0");

    progParticle_ = compileRawShader(gl, shaders::kParticleVert, shaders::kParticleFrag, &err);
    if (!progParticle_) { std::cerr << "[Renderer] Particle shader error: " << err << "\n"; return false; }
    partLocViewProj_ = gl->glGetUniformLocation(progParticle_, "g_ViewProj");
    partLocOverbright_ = gl->glGetUniformLocation(progParticle_, "g_Overbright");
    partLocTex0_ = gl->glGetUniformLocation(progParticle_, "g_Texture0");

    progBloomExtract_ = compileRawShader(gl, shaders::kFullscreenVert, shaders::kBloomExtractFrag, &err);
    if (progBloomExtract_) {
        blmExLocTex0_ = gl->glGetUniformLocation(progBloomExtract_, "g_Texture0");
        blmExLocThresh_ = gl->glGetUniformLocation(progBloomExtract_, "g_Threshold");
    }
    progBloomBlur_ = compileRawShader(gl, shaders::kFullscreenVert, shaders::kBloomBlurFrag, &err);
    if (progBloomBlur_) {
        blmBlLocTex0_ = gl->glGetUniformLocation(progBloomBlur_, "g_Texture0");
        blmBlLocDir_ = gl->glGetUniformLocation(progBloomBlur_, "g_Direction");
    }
    progBloomCombine_ = compileRawShader(gl, shaders::kFullscreenVert, shaders::kBloomCombineFrag, &err);
    if (progBloomCombine_) {
        blmCbLocScene_ = gl->glGetUniformLocation(progBloomCombine_, "g_SceneTex");
        blmCbLocBloom_ = gl->glGetUniformLocation(progBloomCombine_, "g_BloomTex");
        blmCbLocStrength_ = gl->glGetUniformLocation(progBloomCombine_, "g_Strength");
        blmCbLocTint_ = gl->glGetUniformLocation(progBloomCombine_, "g_Tint");
        blmCbLocUvScale_ = gl->glGetUniformLocation(progBloomCombine_, "g_UvScale");
        blmCbLocUvOffset_ = gl->glGetUniformLocation(progBloomCombine_, "g_UvOffset");
    }

    // Fullscreen / unit quad (standard OpenGL UVs: bottom=0, top=1)
    const float quadVerts[] = {
        -1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
         1.0f, -1.0f, 0.0f,  1.0f, 0.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f,  0.0f, 1.0f,
    };
    gl->glGenVertexArrays(1, &quadVao_);
    gl->glGenBuffers(1, &quadVbo_);
    gl->glBindVertexArray(quadVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));

    // Vertically flipped UV quad (for top-down image/video textures into OpenGL FBO)
    const float quadFlippedVerts[] = {
        -1.0f, -1.0f, 0.0f,  0.0f, 1.0f,
         1.0f, -1.0f, 0.0f,  1.0f, 1.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 0.0f,
        -1.0f, -1.0f, 0.0f,  0.0f, 1.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f,  0.0f, 0.0f,
    };
    gl->glGenVertexArrays(1, &quadFlippedVao_);
    gl->glGenBuffers(1, &quadFlippedVbo_);
    gl->glBindVertexArray(quadFlippedVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, quadFlippedVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(quadFlippedVerts), quadFlippedVerts, GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));

    // Particle instanced VAO
    const float pQuad[] = {
        -0.5f, -0.5f,  0.0f, 1.0f,
         0.5f, -0.5f,  1.0f, 1.0f,
         0.5f,  0.5f,  1.0f, 0.0f,
        -0.5f, -0.5f,  0.0f, 1.0f,
         0.5f,  0.5f,  1.0f, 0.0f,
        -0.5f,  0.5f,  0.0f, 0.0f,
    };
    gl->glGenVertexArrays(1, &particleVao_);
    gl->glGenBuffers(1, &particleQuadVbo_);
    gl->glGenBuffers(1, &particleInstVbo_);
    gl->glBindVertexArray(particleVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, particleQuadVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(pQuad), pQuad, GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));

    gl->glBindBuffer(GL_ARRAY_BUFFER, particleInstVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, 32768 * sizeof(ParticleInstance), nullptr, GL_STREAM_DRAW);
    // location 2: pos (vec3)
    gl->glEnableVertexAttribArray(2);
    gl->glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(ParticleInstance), (void*)offsetof(ParticleInstance, pos));
    gl->glVertexAttribDivisor(2, 1);
    // location 3: size (vec2)
    gl->glEnableVertexAttribArray(3);
    gl->glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(ParticleInstance), (void*)offsetof(ParticleInstance, size));
    gl->glVertexAttribDivisor(3, 1);
    // location 4: rot (float)
    gl->glEnableVertexAttribArray(4);
    gl->glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(ParticleInstance), (void*)offsetof(ParticleInstance, rot));
    gl->glVertexAttribDivisor(4, 1);
    // location 5: color (vec4)
    gl->glEnableVertexAttribArray(5);
    gl->glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(ParticleInstance), (void*)offsetof(ParticleInstance, color));
    gl->glVertexAttribDivisor(5, 1);
    gl->glBindVertexArray(0);

    // Load image objects and compile effect shaders
    for (const auto& imgDef : scene_.images) {
        if (!hasScripts && !imgDef.visible) continue;
        RuntimeImageObject rImg;
        rImg.def = imgDef;
        rImg.baseTex = textures_.getOrLoad(gl, imgDef.baseTexture, false, !imgDef.isSolidLayer);

        if (!imgDef.puppetFile.empty()) {
            std::string mdlErr;
            if (loadMdlFile(scene_.rootDir / imgDef.puppetFile, rImg.puppetModel, mdlErr) &&
                !rImg.puppetModel.vertices.empty() && !rImg.puppetModel.indices.empty()) {
                rImg.hasPuppet = true;
                gl->glGenVertexArrays(1, &rImg.puppetVao);
                gl->glGenBuffers(1, &rImg.puppetVbo);
                gl->glGenBuffers(1, &rImg.puppetEbo);
                gl->glBindVertexArray(rImg.puppetVao);
                gl->glBindBuffer(GL_ARRAY_BUFFER, rImg.puppetVbo);
                gl->glBufferData(GL_ARRAY_BUFFER,
                                 rImg.puppetModel.vertices.size() * sizeof(MdlVertex),
                                 rImg.puppetModel.vertices.data(), GL_STATIC_DRAW);
                gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, rImg.puppetEbo);
                gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                                 rImg.puppetModel.indices.size() * sizeof(uint32_t),
                                 rImg.puppetModel.indices.data(), GL_STATIC_DRAW);
                gl->glEnableVertexAttribArray(0);
                gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MdlVertex), (void*)offsetof(MdlVertex, pos));
                gl->glEnableVertexAttribArray(1);
                gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(MdlVertex), (void*)offsetof(MdlVertex, uv));
                gl->glEnableVertexAttribArray(2);
                gl->glVertexAttribIPointer(2, 4, GL_UNSIGNED_INT, sizeof(MdlVertex), (void*)offsetof(MdlVertex, boneIndices));
                gl->glEnableVertexAttribArray(3);
                gl->glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(MdlVertex), (void*)offsetof(MdlVertex, boneWeights));
                gl->glBindVertexArray(0);
            } else {
                std::cerr << "[MDL] Failed to load puppet " << imgDef.puppetFile << ": " << mdlErr << "\n";
            }
        }

        for (const auto& eff : imgDef.effects) {
            if (!eff.visible) continue;
            std::vector<RuntimeEffectPass> effPasses;
            bool effOk = true;
            for (const auto& passDef : eff.passes) {
                RuntimeEffectPass rPass;
                rPass.def = passDef;

                ShaderCompileRequest req;
                req.sceneRoot = scene_.rootDir;
                req.vertPath = "shaders/" + passDef.shaderName + ".vert";
                req.fragPath = "shaders/" + passDef.shaderName + ".frag";
                req.combos = passDef.combos;
                req.boundTextures = passDef.textures;

                rPass.shader = compileWeShader(gl, req);
                if (!rPass.shader.program) {
                    std::cerr << "[Effect] Skipping failed shader '" << passDef.shaderName << "':\n"
                              << rPass.shader.errorLog << "\n";
                    effOk = false;
                    break;
                }
                std::cout << "[Effect] Compiled shader: " << passDef.shaderName << "\n";

                // Preload textures for units 1..7
                rPass.boundTextures.resize(8);
                for (int unit = 1; unit < 8; ++unit) {
                    std::string texName;
                    if (unit < (int)passDef.textures.size() && !passDef.textures[unit].empty()) {
                        texName = passDef.textures[unit];
                    } else if (auto it = rPass.shader.textureSlots.find(unit); it != rPass.shader.textureSlots.end()) {
                        texName = it->second.defaultTex;
                    }
                    if (!texName.empty() && texName.rfind("_rt_", 0) != 0) {
                        rPass.boundTextures[unit] = textures_.getOrLoad(gl, texName);
                    }
                }
                buildPassUniformCache(gl, rPass);
                effPasses.push_back(std::move(rPass));
            }
            if (effOk) {
                for (auto& p : effPasses) rImg.activePasses.push_back(std::move(p));
                for (const auto& fd : eff.fbos) {
                    bool exists = false;
                    for (const auto& ex : rImg.fboDefs) {
                        if (ex.name == fd.name) {
                            exists = true;
                            break;
                        }
                    }
                    if (!exists) rImg.fboDefs.push_back(fd);
                }
            } else {
                rImg.hasFailedEffect = true;
                for (auto& p : effPasses) {
                    if (p.shader.program) gl->glDeleteProgram(p.shader.program);
                }
            }
        }
        images_.push_back(std::move(rImg));
    }

    // Load 3D model objects (.mdl meshes)
    for (const auto& mDef : scene_.models) {
        if (!hasScripts && !mDef.visible) continue;
        RuntimeModelObject rm;
        rm.def = mDef;
        std::string mdlErr;
        if (!loadMdlFile(scene_.rootDir / mDef.modelFile, rm.model, mdlErr) ||
            rm.model.vertices.empty() || rm.model.indices.empty()) {
            std::cerr << "[Model] Failed to load " << mDef.modelFile << ": " << mdlErr << "\n";
            continue;
        }

        std::string texName;
        if (!rm.model.materialPath.empty()) {
            std::ifstream mfs(scene_.rootDir / rm.model.materialPath);
            if (mfs) {
                try {
                    nlohmann::json matJson;
                    mfs >> matJson;
                    if (matJson.contains("passes") && matJson["passes"].is_array() && !matJson["passes"].empty()) {
                        const auto& pass0 = matJson["passes"][0];
                        rm.def.blending = pass0.value("blending", "normal");
                        if (pass0.contains("textures") && pass0["textures"].is_array() && !pass0["textures"].empty() && pass0["textures"][0].is_string()) {
                            texName = pass0["textures"][0].get<std::string>();
                        }
                        if (pass0.contains("constantshadervalues") && pass0["constantshadervalues"].is_object()) {
                            const auto& csv = pass0["constantshadervalues"];
                            if (csv.contains("color")) {
                                const auto& cv = csv["color"];
                                Vec3 matColor{1, 1, 1};
                                if (cv.is_object() && cv.contains("user") && cv["user"].is_string()) {
                                    const std::string& uk = cv["user"].get<std::string>();
                                    if (scene_.resolvedUserProps.contains(uk)) {
                                        matColor = parseWeVec3(scene_.resolvedUserProps[uk], parseWeVec3(cv, {1, 1, 1}));
                                    } else {
                                        matColor = parseWeVec3(cv, {1, 1, 1});
                                    }
                                } else {
                                    matColor = parseWeVec3(cv, {1, 1, 1});
                                }
                                rm.def.color.x *= matColor.x;
                                rm.def.color.y *= matColor.y;
                                rm.def.color.z *= matColor.z;
                            }
                        }
                    }
                } catch (...) {
                }
            }
        }
        rm.def.baseTexture = texName;
        if (texName.empty() || texName.rfind("_rt_", 0) == 0) {
            rm.baseTex = textures_.getOrLoad(gl, "util/white");
        } else {
            rm.baseTex = textures_.getOrLoad(gl, texName);
        }
        if (rm.baseTex.id != 0 && rm.baseTex.width > 1) {
            gl->glBindTexture(GL_TEXTURE_2D, rm.baseTex.id);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        gl->glGenVertexArrays(1, &rm.vao);
        gl->glGenBuffers(1, &rm.vbo);
        gl->glGenBuffers(1, &rm.ebo);
        gl->glBindVertexArray(rm.vao);
        gl->glBindBuffer(GL_ARRAY_BUFFER, rm.vbo);
        gl->glBufferData(GL_ARRAY_BUFFER,
                         rm.model.vertices.size() * sizeof(MdlVertex),
                         rm.model.vertices.data(), GL_STATIC_DRAW);
        gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, rm.ebo);
        gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                         rm.model.indices.size() * sizeof(uint32_t),
                         rm.model.indices.data(), GL_STATIC_DRAW);
        gl->glEnableVertexAttribArray(0);
        gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MdlVertex), (void*)offsetof(MdlVertex, pos));
        gl->glEnableVertexAttribArray(1);
        gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(MdlVertex), (void*)offsetof(MdlVertex, uv));
        gl->glBindVertexArray(0);
        rm.valid = true;

        std::cout << "[Model] Loaded \"" << std::filesystem::path(mDef.modelFile).filename().string()
                  << "\": " << rm.model.vertices.size() << " verts, "
                  << (rm.model.indices.size() / 3) << " tris, tex=\"" << texName << "\"\n";
        models_.push_back(std::move(rm));
    }

    // Load particle objects
    for (const auto& pDef : scene_.particles) {
        if (!hasScripts && !pDef.visible) continue;
        RuntimeParticleObject rp;
        rp.system.init(pDef);
        rp.tex = textures_.getOrLoad(gl, pDef.textureName, true);
        particles_.push_back(std::move(rp));
        std::cout << "[Particle] Loaded system: " << pDef.name << "\n";
    }

    // Load text / clock objects & bundled custom fonts
    for (const auto& tDef : scene_.texts) {
        if (!hasScripts && (!tDef.visible || tDef.alpha <= 0.001f)) continue;
        if (!tDef.fontFile.empty() && tDef.fontFile.rfind("systemfont_", 0) != 0 &&
            loadedFontFamilies_.find(tDef.fontFile) == loadedFontFamilies_.end()) {
            std::filesystem::path fp = scene_.rootDir / tDef.fontFile;
            if (!std::filesystem::exists(fp) && std::filesystem::exists(fp.parent_path())) {
                std::string want = fp.filename().string();
                std::transform(want.begin(), want.end(), want.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                std::error_code ec;
                for (const auto& entry : std::filesystem::directory_iterator(fp.parent_path(), ec)) {
                    if (!entry.is_regular_file(ec)) continue;
                    std::string got = entry.path().filename().string();
                    std::transform(got.begin(), got.end(), got.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                    if (got == want) { fp = entry.path(); break; }
                }
            }
            if (std::filesystem::exists(fp)) {
                int fid = QFontDatabase::addApplicationFont(QString::fromStdString(fp.string()));
                if (fid >= 0) {
                    loadedFontIds_.push_back(fid);
                    QStringList fams = QFontDatabase::applicationFontFamilies(fid);
                    if (!fams.isEmpty()) {
                        loadedFontFamilies_[tDef.fontFile] = fams.first();
                    }
                }
            }
        }
        RuntimeTextObject rt;
        rt.def = tDef;
        texts_.push_back(std::move(rt));
    }

    ensureFbos(gl, viewWidth_, viewHeight_);
    return true;
}

void SceneRenderer::ensureFbos(QOpenGLFunctions_3_3_Core* gl, int w, int h) {
    w = std::max(1, w);
    h = std::max(1, h);
    if (w == fboWidth_ && h == fboHeight_) return;
    fboWidth_ = w;
    fboHeight_ = h;
    sceneFbo_.create(gl, w, h, true);
    pingPong_[0].create(gl, w, h);
    pingPong_[1].create(gl, w, h);
    bloomFbo_[0].create(gl, std::max(1, w / 4), std::max(1, h / 4));
    bloomFbo_[1].create(gl, std::max(1, w / 4), std::max(1, h / 4));
}

void SceneRenderer::resize(QOpenGLFunctions_3_3_Core* gl, int width, int height) {
    viewWidth_ = std::max(1, width);
    viewHeight_ = std::max(1, height);
    ensureFbos(gl, viewWidth_, viewHeight_);
}

void SceneRenderer::setBlendMode(QOpenGLFunctions_3_3_Core* gl, const std::string& mode) {
    gl->glBlendEquation(GL_FUNC_ADD);
    if (mode == "additive") {
        gl->glEnable(GL_BLEND);
        gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    } else if (mode == "screen") {
        gl->glEnable(GL_BLEND);
        gl->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
    } else if (mode == "multiply") {
        gl->glEnable(GL_BLEND);
        gl->glBlendFunc(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA);
    } else if (mode == "translucent") {
        gl->glEnable(GL_BLEND);
        gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        gl->glDisable(GL_BLEND);
    }
}

void SceneRenderer::buildPassUniformCache(QOpenGLFunctions_3_3_Core* gl, RuntimeEffectPass& pass) {
    PassUniformCache& c = pass.ucache;
    GLuint prog = pass.shader.program;

    c.locMvp = gl->glGetUniformLocation(prog, "g_ModelViewProjectionMatrix");
    c.locEffMvp = gl->glGetUniformLocation(prog, "g_EffectModelViewProjectionMatrix");
    c.locEffMvpInv = gl->glGetUniformLocation(prog, "g_EffectModelViewProjectionMatrixInverse");
    c.locEffTexProj = gl->glGetUniformLocation(prog, "g_EffectTextureProjectionMatrix");
    c.locEffTexProjInv = gl->glGetUniformLocation(prog, "g_EffectTextureProjectionMatrixInverse");
    c.locTime = gl->glGetUniformLocation(prog, "g_Time");
    c.locFrametime = gl->glGetUniformLocation(prog, "g_Frametime");
    c.locPointerPos = gl->glGetUniformLocation(prog, "g_PointerPosition");
    c.locPointerLast = gl->glGetUniformLocation(prog, "g_PointerPositionLast");
    c.locPointerState = gl->glGetUniformLocation(prog, "g_PointerState");
    c.locParallaxPos = gl->glGetUniformLocation(prog, "g_ParallaxPosition");
    c.locTexelSize = gl->glGetUniformLocation(prog, "g_TexelSize");
    c.locScreen = gl->glGetUniformLocation(prog, "g_Screen");

    c.locAudio16L = gl->glGetUniformLocation(prog, "g_AudioSpectrum16Left");
    c.locAudio16R = gl->glGetUniformLocation(prog, "g_AudioSpectrum16Right");
    c.locAudio32L = gl->glGetUniformLocation(prog, "g_AudioSpectrum32Left");
    c.locAudio32R = gl->glGetUniformLocation(prog, "g_AudioSpectrum32Right");
    c.locAudio64L = gl->glGetUniformLocation(prog, "g_AudioSpectrum64Left");
    c.locAudio64R = gl->glGetUniformLocation(prog, "g_AudioSpectrum64Right");

    for (int unit = 0; unit < 8; ++unit) {
        std::string uname = "g_Texture" + std::to_string(unit);
        std::string rname = uname + "Resolution";
        c.locTex[unit] = gl->glGetUniformLocation(prog, uname.c_str());
        c.locTexRes[unit] = gl->glGetUniformLocation(prog, rname.c_str());

        if (unit == 0) {
            c.bindMode[0] = 0;
            if (auto bit = pass.def.binds.find(0); bit != pass.def.binds.end()) {
                if (bit->second != "previous" && bit->second != "_rt_FullFrameBuffer") {
                    c.bindMode[0] = 1;
                    c.bindFboName[0] = bit->second;
                }
            }
            continue;
        }

        if (c.locTex[unit] >= 0 || c.locTexRes[unit] >= 0) {
            auto bit = pass.def.binds.find(unit);
            if (bit != pass.def.binds.end()) {
                if (bit->second == "previous" || bit->second == "_rt_FullFrameBuffer") {
                    c.bindMode[unit] = 0;
                } else {
                    c.bindMode[unit] = 1;
                    c.bindFboName[unit] = bit->second;
                }
            } else {
                auto slotIt = pass.shader.textureSlots.find(unit);
                bool isFullFb = (slotIt != pass.shader.textureSlots.end() && slotIt->second.defaultTex == "_rt_FullFrameBuffer") ||
                                (unit < (int)pass.def.textures.size() && pass.def.textures[unit] == "_rt_FullFrameBuffer");
                if (isFullFb) {
                    c.bindMode[unit] = 0;
                } else {
                    c.bindMode[unit] = 2;
                    TextureResource tex = (unit < (int)pass.boundTextures.size()) ? pass.boundTextures[unit] : TextureResource{};
                    if (tex.id == 0) tex = textures_.getOrLoad(gl, "util/white");
                    c.resolvedTex[unit] = tex;
                }
            }
        }
    }

    for (const auto& u : pass.shader.uniforms) {
        if (u.type == "sampler2D" || u.type == "mat4" || u.type == "mat3") continue;
        if (u.glslName == "g_Time" || u.glslName == "g_Frametime" ||
            u.glslName == "g_PointerPosition" || u.glslName == "g_PointerPositionLast" ||
            u.glslName == "g_PointerState" || u.glslName == "g_ParallaxPosition" ||
            u.glslName == "g_TexelSize" || u.glslName == "g_Screen") continue;
        if (u.glslName.rfind("g_AudioSpectrum", 0) == 0 || u.glslName.rfind("g_Texture", 0) == 0) continue;

        GLint loc = gl->glGetUniformLocation(prog, u.glslName.c_str());
        if (loc < 0) continue;

        CachedCustomUniform cu;
        cu.loc = loc;
        if (u.type == "float") cu.kind = 0;
        else if (u.type == "int") cu.kind = 1;
        else if (u.type == "vec2") cu.kind = 2;
        else if (u.type == "vec3") cu.kind = 3;
        else if (u.type == "vec4") cu.kind = 4;
        else continue;

        bool foundAudio = false;
        if (!u.materialKey.empty()) {
            auto sit = pass.def.audioScripts.find(u.materialKey);
            if (sit != pass.def.audioScripts.end() && sit->second.enabled) {
                cu.hasAudio = true;
                cu.audio = sit->second;
                foundAudio = true;
            }
        }
        if (!foundAudio) {
            std::vector<float> vals;
            if (!u.materialKey.empty()) {
                auto it = pass.def.constantShaderValues.find(u.materialKey);
                if (it != pass.def.constantShaderValues.end()) {
                    vals = parseWeFloatValues(it->second);
                }
            }
            if (vals.empty() && !u.defaultValue.is_null()) {
                vals = parseWeFloatValues(u.defaultValue);
            }
            if (vals.empty()) continue;
            cu.vals[0] = vals[0];
            cu.vals[1] = (vals.size() > 1) ? vals[1] : vals[0];
            cu.vals[2] = (vals.size() > 2) ? vals[2] : vals[0];
            cu.vals[3] = (vals.size() > 3) ? vals[3] : 1.0f;
        }
        c.customUniforms.push_back(std::move(cu));
    }
}

void SceneRenderer::bindUniformsForPass(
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
    bool pointerDown)
{
    PassUniformCache& c = pass.ucache;
    gl->glUseProgram(pass.shader.program);

    float idMat[16];
    makeIdentityRowMat(idMat);
    if (c.locMvp >= 0) gl->glUniformMatrix4fv(c.locMvp, 1, GL_FALSE, idMat);
    if (c.locEffMvp >= 0) gl->glUniformMatrix4fv(c.locEffMvp, 1, GL_FALSE, idMat);
    if (c.locEffMvpInv >= 0) gl->glUniformMatrix4fv(c.locEffMvpInv, 1, GL_FALSE, idMat);
    if (c.locEffTexProj >= 0) gl->glUniformMatrix4fv(c.locEffTexProj, 1, GL_FALSE, idMat);
    if (c.locEffTexProjInv >= 0) gl->glUniformMatrix4fv(c.locEffTexProjInv, 1, GL_FALSE, idMat);

    if (c.locTime >= 0) gl->glUniform1f(c.locTime, (float)elapsedTime_);
    if (c.locFrametime >= 0) gl->glUniform1f(c.locFrametime, dt);
    if (c.locPointerPos >= 0) gl->glUniform2f(c.locPointerPos, pointerX, pointerY);
    if (c.locPointerLast >= 0) gl->glUniform2f(c.locPointerLast, lastSmoothPtrX_, lastSmoothPtrY_);
    if (c.locPointerState >= 0) gl->glUniform4f(c.locPointerState, pointerX, pointerY, pointerDown ? 1.0f : 0.0f, 0.0f);
    if (c.locParallaxPos >= 0) gl->glUniform2f(c.locParallaxPos, pointerX, pointerY);
    if (c.locTexelSize >= 0) gl->glUniform2f(c.locTexelSize, 1.0f / std::max(1, outW), 1.0f / std::max(1, outH));
    if (c.locScreen >= 0) gl->glUniform3f(c.locScreen, (float)fboWidth_, (float)fboHeight_, (float)fboWidth_ / std::max(1.0f, (float)fboHeight_));

    if (c.locAudio16L >= 0) gl->glUniform1fv(c.locAudio16L, 16, audio.left16.data());
    if (c.locAudio16R >= 0) gl->glUniform1fv(c.locAudio16R, 16, audio.right16.data());
    if (c.locAudio32L >= 0) gl->glUniform1fv(c.locAudio32L, 32, audio.left32.data());
    if (c.locAudio32R >= 0) gl->glUniform1fv(c.locAudio32R, 32, audio.right32.data());
    if (c.locAudio64L >= 0) gl->glUniform1fv(c.locAudio64L, 64, audio.left64.data());
    if (c.locAudio64R >= 0) gl->glUniform1fv(c.locAudio64R, 64, audio.right64.data());

    // Bind g_Texture0
    GLuint tex0 = prevTex;
    int tex0W = prevW, tex0H = prevH;
    if (c.bindMode[0] == 1) {
        if (auto it = customFbos.find(c.bindFboName[0]); it != customFbos.end() && it->second.tex != 0) {
            tex0 = it->second.tex;
            tex0W = it->second.width;
            tex0H = it->second.height;
        }
    }
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, tex0);
    if (c.locTex[0] >= 0) gl->glUniform1i(c.locTex[0], 0);
    if (c.locTexRes[0] >= 0) gl->glUniform4f(c.locTexRes[0], (float)tex0W, (float)tex0H, (float)tex0W, (float)tex0H);

    // Bind g_Texture1..7
    for (int unit = 1; unit < 8; ++unit) {
        GLint loc = c.locTex[unit];
        GLint rloc = c.locTexRes[unit];
        if (loc < 0 && rloc < 0) continue;

        GLuint texId = prevTex;
        int tw = prevW, th = prevH;
        if (c.bindMode[unit] == 1) {
            if (auto it = customFbos.find(c.bindFboName[unit]); it != customFbos.end() && it->second.tex != 0) {
                texId = it->second.tex;
                tw = it->second.width;
                th = it->second.height;
            } else {
                texId = 0;
            }
        } else if (c.bindMode[unit] == 2) {
            texId = c.resolvedTex[unit].id;
            tw = c.resolvedTex[unit].width;
            th = c.resolvedTex[unit].height;
        }
        if (loc >= 0) {
            gl->glActiveTexture(GL_TEXTURE0 + unit);
            gl->glBindTexture(GL_TEXTURE_2D, texId);
            gl->glUniform1i(loc, unit);
        }
        if (rloc >= 0) {
            gl->glUniform4f(rloc, (float)tw, (float)th, (float)tw, (float)th);
        }
    }

    // Apply cached custom uniforms & live audio bindings
    for (auto& cu : c.customUniforms) {
        float v0 = cu.vals[0];
        if (cu.hasAudio) {
            auto& b = cu.audio;
            int f = std::clamp(b.frequency, 0, 15);
            float avg = 0.5f * (audio.left16[f] + audio.right16[f]);
            float delta = avg - b.smoothState;
            b.smoothState += delta * std::min(1.0f, dt * b.smoothing);
            b.smoothState = std::clamp(b.smoothState, 0.0f, 1.0f);
            v0 = b.baseValue * (b.smoothState * (b.maxValue - b.minValue) + b.minValue);
        }
        switch (cu.kind) {
            case 0: gl->glUniform1f(cu.loc, v0); break;
            case 1: gl->glUniform1i(cu.loc, (int)v0); break;
            case 2: gl->glUniform2f(cu.loc, v0, cu.vals[1]); break;
            case 3: gl->glUniform3f(cu.loc, v0, cu.vals[1], cu.vals[2]); break;
            case 4: gl->glUniform4f(cu.loc, v0, cu.vals[1], cu.vals[2], cu.vals[3]); break;
        }
    }
}

void SceneRenderer::render(
    QOpenGLFunctions_3_3_Core* gl,
    double dt,
    const AudioSpectrum& audio,
    float pointerX,
    float pointerY,
    GLuint targetFbo,
    bool pointerDown)
{
    elapsedTime_ += dt;
    ++frameSeq_;
    if (!ptrInitialized_) {
        smoothPtrX_ = pointerX;
        smoothPtrY_ = pointerY;
        lastSmoothPtrX_ = pointerX;
        lastSmoothPtrY_ = pointerY;
        ptrInitialized_ = true;
    } else {
        lastSmoothPtrX_ = smoothPtrX_;
        lastSmoothPtrY_ = smoothPtrY_;
        float ptrLerp = std::clamp((float)dt * 8.0f, 0.0f, 1.0f);
        smoothPtrX_ += (pointerX - smoothPtrX_) * ptrLerp;
        smoothPtrY_ += (pointerY - smoothPtrY_) * ptrLerp;
    }

    if (scriptEngine_.hasScripts()) {
        scriptEngine_.update(dt, elapsedTime_, audio, pointerX, pointerY, pointerDown);
        for (auto& rm : models_) {
            if (const auto* n = scriptEngine_.findNode(rm.def.id)) {
                rm.def.visible = n->worldVisible;
                rm.def.origin = n->worldOrigin;
                rm.def.scale = n->worldScale;
                rm.def.angles = n->worldAngles;
                rm.def.alpha = n->localAlpha;
            }
        }
        for (auto& img : images_) {
            if (const auto* n = scriptEngine_.findNode(img.def.id)) {
                img.def.visible = n->worldVisible;
                img.def.origin = n->worldOrigin;
                img.def.scale = n->worldScale;
                img.def.angles = n->worldAngles;
                img.def.alpha = n->localAlpha;
                img.def.color = n->localColor;
                img.scriptTexFrame = n->textureFrame;
            }
        }
    }

    // Update only video textures currently visible in the scene before rendering FBOs
    for (const auto& rm : models_) {
        if (rm.valid && rm.def.visible && rm.def.alpha > 0.001f && rm.baseTex.isVideo) {
            textures_.updateVideoIfNeeded(rm.baseTex.id, frameSeq_, dt, gl);
        }
    }
    for (const auto& img : images_) {
        if (!img.def.visible) continue;
        bool canGen = (img.def.isSolidLayer || img.def.isComposeLayer) && !img.activePasses.empty();
        if (img.def.alpha <= 0.001f && !canGen) continue;
        if ((img.def.isFullscreenLayer || img.def.isComposeLayer) && img.activePasses.empty()) continue;
        if (img.def.isSolidLayer && (img.hasFailedEffect || (img.def.hadEffects && img.activePasses.empty()))) continue;
        if (img.baseTex.isVideo) {
            textures_.updateVideoIfNeeded(img.baseTex.id, frameSeq_, dt, gl);
        }
        for (const auto& pass : img.activePasses) {
            for (int unit = 1; unit < 8; ++unit) {
                if (pass.ucache.bindMode[unit] == 2 && pass.ucache.resolvedTex[unit].isVideo) {
                    textures_.updateVideoIfNeeded(pass.ucache.resolvedTex[unit].id, frameSeq_, dt, gl);
                }
            }
        }
    }
    textures_.releaseIdleVideos(frameSeq_, dt, gl);

    ensureFbos(gl, viewWidth_, viewHeight_);

    // 1. Clear main scene FBO
    gl->glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_.fbo);
    gl->glViewport(0, 0, fboWidth_, fboHeight_);
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_CULL_FACE);
    gl->glClearColor(scene_.general.clearColor.x, scene_.general.clearColor.y, scene_.general.clearColor.z, 1.0f);
    gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 2 & 3. Render images, particles, and text/clock layers interleaved in scene.json order
    float viewProjMat[16];
    if (scene_.general.isPerspective) {
        Vec3 camEye = scene_.general.cameraEye;
        if (scene_.general.cameraParallax) {
            float pScale = scene_.general.cameraParallaxAmount * scene_.general.cameraParallaxMouseInfluence;
            camEye.x += (smoothPtrX_ - 0.5f) * pScale * 0.5f;
            camEye.y += (smoothPtrY_ - 0.5f) * pScale * 0.5f;
        }
        float viewMat[16], projMat[16];
        makeLookAtRowMajor(viewMat, camEye, scene_.general.cameraCenter, scene_.general.cameraUp);
        float aspect = (float)fboWidth_ / std::max(1.0f, (float)fboHeight_);
        makePerspectiveRowMajor(projMat, scene_.general.fov, aspect, scene_.general.nearZ, scene_.general.farZ);
        mat4Mul(viewProjMat, projMat, viewMat);
    } else {
        makeOrthoRowMat(viewProjMat, (float)scene_.general.orthoWidth, (float)scene_.general.orthoHeight);
    }

    auto drawModelObj = [&](const RuntimeModelObject& rm, const std::string& blendMode) {
        setBlendMode(gl, blendMode);
        float objMat[16];
        makeModel3DPerspRowMat(objMat, viewProjMat, rm.def.origin, rm.def.scale, rm.def.angles);
        gl->glUseProgram(progGenericImage_);
        gl->glUniformMatrix4fv(genLocMvp_, 1, GL_FALSE, objMat);
        gl->glUniform4f(genLocUvRect_, 0.0f, 0.0f, 1.0f, 1.0f);
        gl->glUniform1f(genLocAlpha_, rm.def.alpha);
        gl->glUniform3f(genLocColor_, rm.def.color.x, rm.def.color.y, rm.def.color.z);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, rm.baseTex.id);
        gl->glUniform1i(genLocTex0_, 0);
        gl->glBindVertexArray(rm.vao);
        gl->glDrawElements(GL_TRIANGLES, (GLsizei)rm.model.indices.size(), GL_UNSIGNED_INT, nullptr);
    };

    if (!models_.empty()) {
        // Draw skyboxes behind scene without depth testing/writing
        gl->glDisable(GL_DEPTH_TEST);
        gl->glDepthMask(GL_FALSE);
        for (const auto& rm : models_) {
            if (!rm.valid || !rm.def.visible || rm.def.alpha <= 0.001f || rm.def.blending != "normal") continue;
            if (!isSkyboxScaleOrName(rm.def)) continue;
            drawModelObj(rm, "normal");
        }
        gl->glEnable(GL_DEPTH_TEST);
        gl->glDepthFunc(GL_LEQUAL);
        gl->glDepthMask(GL_TRUE);
        for (const auto& rm : models_) {
            if (!rm.valid || !rm.def.visible || rm.def.alpha <= 0.001f || rm.def.blending != "normal") continue;
            if (isSkyboxScaleOrName(rm.def)) continue;
            drawModelObj(rm, "normal");
        }
        gl->glDisable(GL_DEPTH_TEST);
    }

    drawList_.clear();
    drawList_.reserve(images_.size() + particles_.size() + texts_.size() + models_.size());
    for (size_t i = 0; i < images_.size(); ++i) drawList_.push_back({images_[i].def.renderOrder, 0, i});
    for (size_t i = 0; i < particles_.size(); ++i) drawList_.push_back({particles_[i].system.def().renderOrder, 1, i});
    for (size_t i = 0; i < texts_.size(); ++i) drawList_.push_back({texts_[i].def.renderOrder, 2, i});
    for (size_t i = 0; i < models_.size(); ++i) {
        if (models_[i].valid && models_[i].def.blending != "normal") {
            drawList_.push_back({models_[i].def.renderOrder, 3, i});
        }
    }
    std::sort(drawList_.begin(), drawList_.end(), [](const DrawItem& a, const DrawItem& b) { return a.order < b.order; });

    for (const auto& item : drawList_) {
        if (item.kind == 3) {
            const auto& rm = models_[item.idx];
            if (!rm.valid || !rm.def.visible || rm.def.alpha <= 0.001f) continue;
            gl->glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_.fbo);
            gl->glViewport(0, 0, fboWidth_, fboHeight_);
            if (isSkyboxScaleOrName(rm.def)) {
                gl->glDisable(GL_DEPTH_TEST);
                gl->glDepthMask(GL_FALSE);
            } else {
                gl->glEnable(GL_DEPTH_TEST);
                gl->glDepthFunc(GL_LEQUAL);
                gl->glDepthMask(GL_FALSE);
            }
            drawModelObj(rm, rm.def.blending);
            gl->glDepthMask(GL_TRUE);
            gl->glDisable(GL_DEPTH_TEST);
            continue;
        }
        if (item.kind == 2) {
            auto& rt = texts_[item.idx];
            bool textDrivenByScript = false;
            if (scriptEngine_.hasScripts()) {
                if (const auto* n = scriptEngine_.findNode(rt.def.id)) {
                    rt.def.visible = n->worldVisible;
                    rt.def.origin = n->worldOrigin;
                    rt.def.scale = n->worldScale;
                    rt.def.angles = n->worldAngles;
                    rt.def.alpha = n->localAlpha;
                    rt.def.color = n->localColor;
                    if (rt.def.hasTextScript && n->hasWorkingTextScript) {
                        rt.def.text = n->localText;
                        textDrivenByScript = true;
                    }
                }
            }
            if (!rt.def.visible || rt.def.alpha <= 0.001f) continue;
            std::string curStr = rt.def.text;
            if (!textDrivenByScript && !rt.def.clockMode.empty()) {
                QDateTime now = QDateTime::currentDateTime();
                if (rt.def.clockMode == "hms") {
                    curStr = now.toString("HH:mm:ss").toStdString();
                } else if (rt.def.clockMode == "hm") {
                    curStr = now.toString("HH:mm").toStdString();
                } else if (rt.def.clockMode == "date") {
                    curStr = now.toString("yyyy-MM-dd").toStdString();
                } else if (rt.def.clockMode == "weekday_zh") {
                    static const char* kDaysZh[8] = {"", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日"};
                    int dow = now.date().dayOfWeek();
                    curStr = (dow >= 1 && dow <= 7) ? kDaysZh[dow] : "";
                } else if (rt.def.clockMode == "weekday") {
                    static const char* kDaysEn[8] = {"", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY", "SUNDAY"};
                    int dow = now.date().dayOfWeek();
                    curStr = (dow >= 1 && dow <= 7) ? kDaysEn[dow] : "";
                } else if (rt.def.clockMode == "period_zh" || rt.def.clockMode == "period_en") {
                    int h = now.time().hour();
                    bool en = (rt.def.clockMode == "period_en");
                    if (h < 2) curStr = en ? "Before dawn" : "凌晨";
                    else if (h < 6) curStr = en ? "At night" : "深夜";
                    else if (h < 8) curStr = en ? "Morning" : "早晨";
                    else if (h < 11) curStr = en ? "Morning" : "上午";
                    else if (h < 13) curStr = en ? "Noon" : "中午";
                    else if (h < 17) curStr = en ? "Afternoon" : "下午";
                    else if (h < 20) curStr = en ? "Evening" : "傍晚";
                    else curStr = en ? "Night" : "晚上";
                }
            }
            if (curStr.empty()) continue;

            if (curStr != rt.lastRenderedText || rt.texId == 0) {
                rt.lastRenderedText = curStr;
                // Wallpaper Engine pointsize maps to ~3.0x scene pixels on canvas
                int pxSize = std::clamp((int)std::round(rt.def.pointSize * 3.0f), 14, 512);
                QFont font;
                if (auto fit = loadedFontFamilies_.find(rt.def.fontFile); fit != loadedFontFamilies_.end()) {
                    font = QFont(fit->second, 12, QFont::Normal);
                    font.setFamilies(QStringList{fit->second, QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Noto Sans")});
                } else {
                    font = QFont("Noto Sans", 12, QFont::DemiBold);
                }
                font.setPixelSize(pxSize);
                QFontMetrics fm(font);
                QString qtxt = QString::fromStdString(curStr);
                QRect br = fm.boundingRect(QRect(0, 0, 3840, 1024), Qt::AlignCenter, qtxt);
                int tw = std::clamp(br.width() + 10, 10, 3840);
                int th = std::clamp(br.height() + 10, 10, 1024);
                QImage img(tw, th, QImage::Format_RGBA8888);
                img.fill(Qt::transparent);
                QPainter p(&img);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.setRenderHint(QPainter::TextAntialiasing, true);
                p.setFont(font);
                p.setPen(QColor(0, 0, 0, 150));
                p.drawText(QRect(3, 3, tw, th), Qt::AlignCenter, qtxt);
                p.setPen(Qt::white);
                p.drawText(QRect(0, 0, tw, th), Qt::AlignCenter, qtxt);
                p.end();

#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
                QImage flipped = img.flipped(Qt::Vertical);
#else
                QImage flipped = img.mirrored(false, true);
#endif
                if (rt.texId == 0) gl->glGenTextures(1, &rt.texId);
                gl->glBindTexture(GL_TEXTURE_2D, rt.texId);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, flipped.constBits());
                rt.texW = tw;
                rt.texH = th;
            }

            if (rt.texId != 0) {
                gl->glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_.fbo);
                gl->glViewport(0, 0, fboWidth_, fboHeight_);
                setBlendMode(gl, "translucent");
                std::string textAlign = rt.def.hAlign + "_" + rt.def.vAlign;
                Vec3 alignedOrig = applyAlignmentOffset(rt.def.origin, {(float)rt.texW, (float)rt.texH}, rt.def.scale, rt.def.angles, textAlign);

                float objMat[16];
                if (scene_.general.isPerspective) {
                    makeImagePerspRowMat(objMat, viewProjMat, alignedOrig, {(float)rt.texW, (float)rt.texH}, rt.def.scale, rt.def.angles);
                } else {
                    makeImageOrthoRowMat(objMat, (float)scene_.general.orthoWidth, (float)scene_.general.orthoHeight,
                                         alignedOrig, {(float)rt.texW, (float)rt.texH}, rt.def.scale, rt.def.angles.z);
                }
                gl->glUseProgram(progGenericImage_);
                gl->glUniformMatrix4fv(genLocMvp_, 1, GL_FALSE, objMat);
                gl->glUniform4f(genLocUvRect_, 0.0f, 0.0f, 1.0f, 1.0f);
                gl->glUniform1f(genLocAlpha_, rt.def.alpha);
                gl->glUniform3f(genLocColor_, rt.def.color.x, rt.def.color.y, rt.def.color.z);
                gl->glActiveTexture(GL_TEXTURE0);
                gl->glBindTexture(GL_TEXTURE_2D, rt.texId);
                gl->glUniform1i(genLocTex0_, 0);
                gl->glBindVertexArray(quadVao_);
                gl->glDrawArrays(GL_TRIANGLES, 0, 6);
            }
            continue;
        }

        if (item.kind == 1) {
            auto& rp = particles_[item.idx];
            if (scriptEngine_.hasScripts()) {
                if (const auto* n = scriptEngine_.findNode(rp.system.def().id)) {
                    rp.system.setRuntimeTransform(n->worldVisible, n->worldOrigin, n->worldScale, n->worldAngles);
                }
            }
            rp.system.update((float)dt, audio,
                             pointerX * (float)scene_.general.orthoWidth,
                             pointerY * (float)scene_.general.orthoHeight,
                             !scene_.general.isPerspective);
            const auto& inst = rp.system.instances();
            if (inst.empty()) continue;

            gl->glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_.fbo);
            gl->glViewport(0, 0, fboWidth_, fboHeight_);
            setBlendMode(gl, rp.system.def().blending);
            gl->glUseProgram(progParticle_);
            gl->glUniformMatrix4fv(partLocViewProj_, 1, GL_FALSE, viewProjMat);
            gl->glUniform1f(partLocOverbright_, rp.system.def().overbright);
            gl->glActiveTexture(GL_TEXTURE0);
            gl->glBindTexture(GL_TEXTURE_2D, rp.tex.id);
            gl->glUniform1i(partLocTex0_, 0);

            gl->glBindVertexArray(particleVao_);
            gl->glBindBuffer(GL_ARRAY_BUFFER, particleInstVbo_);
            size_t count = std::min(inst.size(), (size_t)32768);
            gl->glBufferSubData(GL_ARRAY_BUFFER, 0, count * sizeof(ParticleInstance), inst.data());
            gl->glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)count);
            continue;
        }

        auto& img = images_[item.idx];
        if (!img.def.visible) continue;
        bool canGenerateFromZeroAlpha = (img.def.isSolidLayer || img.def.isComposeLayer) && !img.activePasses.empty();
        if (img.def.alpha <= 0.001f && !canGenerateFromZeroAlpha) continue;
        if ((img.def.isFullscreenLayer || img.def.isComposeLayer) && img.activePasses.empty()) {
            continue;
        }
        if (img.def.isSolidLayer && (img.hasFailedEffect || (img.def.hadEffects && img.activePasses.empty()))) {
            continue;
        }

        // Fast path: plain image/video with 0 active effects draws directly onto sceneFbo_ (skips pingPong_ completely!)
        if (img.activePasses.empty() && !img.def.isFullscreenLayer && !img.def.isComposeLayer && !img.hasPuppet) {
            gl->glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_.fbo);
            gl->glViewport(0, 0, fboWidth_, fboHeight_);
            std::string blendMode = img.def.blending;
            if (img.def.colorBlendMode == 9 || img.def.colorBlendMode == 31 || img.def.colorBlendMode == 8) {
                blendMode = "additive";
            } else if (img.def.colorBlendMode == 7) {
                blendMode = "screen";
            } else if (img.def.colorBlendMode == 2) {
                blendMode = "multiply";
            }
            setBlendMode(gl, blendMode);

            Vec3 alignedOrig = applyAlignmentOffset(img.def.origin, img.def.size, img.def.scale, img.def.angles, img.def.alignment);
            float objMat[16];
            if (scene_.general.isPerspective) {
                makeImagePerspRowMat(objMat, viewProjMat, alignedOrig, img.def.size, img.def.scale, img.def.angles);
            } else {
                makeImageOrthoRowMat(objMat, (float)scene_.general.orthoWidth, (float)scene_.general.orthoHeight,
                                     alignedOrig, img.def.size, img.def.scale, img.def.angles.z);
            }
            gl->glUseProgram(progGenericImage_);
            gl->glUniformMatrix4fv(genLocMvp_, 1, GL_FALSE, objMat);
            float u0, v0, uS, vS;
            evalSpritesheetUv(img.baseTex, img.scriptTexFrame, elapsedTime_, u0, v0, uS, vS);
            gl->glUniform4f(genLocUvRect_, u0, v0, uS, vS);
            gl->glUniform1f(genLocAlpha_, img.def.alpha);
            gl->glUniform3f(genLocColor_, img.def.color.x, img.def.color.y, img.def.color.z);
            gl->glActiveTexture(GL_TEXTURE0);
            gl->glBindTexture(GL_TEXTURE_2D, img.baseTex.id);
            gl->glUniform1i(genLocTex0_, 0);
            gl->glBindVertexArray(img.baseTex.isVideo ? quadFlippedVao_ : quadVao_);
            gl->glDrawArrays(GL_TRIANGLES, 0, 6);
            continue;
        }
        // Draw base image/video/puppet into pingPong_[0]
        gl->glBindFramebuffer(GL_FRAMEBUFFER, pingPong_[0].fbo);
        gl->glViewport(0, 0, fboWidth_, fboHeight_);
        gl->glClearColor(0, 0, 0, 0);
        gl->glClear(GL_COLOR_BUFFER_BIT);

        if (img.def.isFullscreenLayer) {
            // Copy current sceneFbo_ into pingPong_[0] as input for fullscreen post-process
            gl->glDisable(GL_BLEND);
            float idMat[16];
            makeIdentityRowMat(idMat);
            gl->glUseProgram(progGenericImage_);
            gl->glUniformMatrix4fv(genLocMvp_, 1, GL_FALSE, idMat);
            gl->glUniform4f(genLocUvRect_, 0.0f, 0.0f, 1.0f, 1.0f);
            gl->glUniform1f(genLocAlpha_, 1.0f);
            gl->glUniform3f(genLocColor_, 1.0f, 1.0f, 1.0f);
            gl->glActiveTexture(GL_TEXTURE0);
            gl->glBindTexture(GL_TEXTURE_2D, sceneFbo_.tex);
            gl->glUniform1i(genLocTex0_, 0);
            gl->glBindVertexArray(quadVao_);
            gl->glDrawArrays(GL_TRIANGLES, 0, 6);
        } else if (img.def.isComposeLayer) {
            // Starts transparent (0,0,0,0) so effects draw onto it
        } else if (img.hasPuppet) {
            gl->glEnable(GL_BLEND);
            gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

            float pMat[16];
            std::memset(pMat, 0, sizeof(pMat));
            pMat[0] = 2.0f / std::max(1.0f, img.def.size.x);
            pMat[5] = 2.0f / std::max(1.0f, img.def.size.y);
            pMat[10] = 1.0f / 10000.0f;
            pMat[15] = 1.0f;

            evaluateMdlSkinning(img.puppetModel, img.def.animationLayers, elapsedTime_, skinMats_);

            gl->glUseProgram(progPuppet_);
            gl->glUniformMatrix4fv(pupLocMvp_, 1, GL_FALSE, pMat);
            int nb = (int)std::min<size_t>(skinMats_.size(), 128);
            gl->glUniform1i(pupLocNumBones_, nb);
            if (nb > 0) {
                gl->glUniformMatrix4fv(pupLocBones_, nb, GL_FALSE, skinMats_[0].data());
            }
            gl->glUniform1f(pupLocAlpha_, 1.0f);
            gl->glUniform3f(pupLocColor_, 1.0f, 1.0f, 1.0f);
            gl->glActiveTexture(GL_TEXTURE0);
            gl->glBindTexture(GL_TEXTURE_2D, img.baseTex.id);
            gl->glUniform1i(pupLocTex0_, 0);

            gl->glBindVertexArray(img.puppetVao);
            gl->glDrawElements(GL_TRIANGLES, (GLsizei)img.puppetModel.indices.size(), GL_UNSIGNED_INT, nullptr);
        } else {
            if (img.def.alpha > 0.001f) {
                gl->glDisable(GL_BLEND);
                float idMat[16];
                makeIdentityRowMat(idMat);
                gl->glUseProgram(progGenericImage_);
                gl->glUniformMatrix4fv(genLocMvp_, 1, GL_FALSE, idMat);

                float u0, v0, uS, vS;
                evalSpritesheetUv(img.baseTex, img.scriptTexFrame, elapsedTime_, u0, v0, uS, vS);
                gl->glUniform4f(genLocUvRect_, u0, v0, uS, vS);
                gl->glUniform1f(genLocAlpha_, img.def.alpha);
                gl->glUniform3f(genLocColor_, img.def.color.x, img.def.color.y, img.def.color.z);
                gl->glActiveTexture(GL_TEXTURE0);
                gl->glBindTexture(GL_TEXTURE_2D, img.baseTex.id);
                gl->glUniform1i(genLocTex0_, 0);
                // Videos are uploaded top-down (use flipped quad), static images are already flipped bottom-up (use normal quad)
                gl->glBindVertexArray(img.baseTex.isVideo ? quadFlippedVao_ : quadVao_);
                gl->glDrawArrays(GL_TRIANGLES, 0, 6);
            }
        }

        if (!img.fboDefs.empty() && (img.customFboBaseW != fboWidth_ || img.customFboBaseH != fboHeight_)) {
            for (const auto& fd : img.fboDefs) {
                int cw = std::max(1, fboWidth_ / std::max(1, fd.scale));
                int ch = std::max(1, fboHeight_ / std::max(1, fd.scale));
                if (fd.fit > 0) {
                    float r = (float)fd.fit / (float)std::max(fboWidth_, fboHeight_);
                    cw = std::max(1, (int)std::round(fboWidth_ * r));
                    ch = std::max(1, (int)std::round(fboHeight_ * r));
                }
                img.customFbos[fd.name].create(gl, cw, ch, false);
            }
            img.customFboBaseW = fboWidth_;
            img.customFboBaseH = fboHeight_;
        }

        int srcIdx = 0;
        for (auto& pass : img.activePasses) {
            GLuint targetFboId = pingPong_[1 - srcIdx].fbo;
            int outW = fboWidth_;
            int outH = fboHeight_;
            if (!pass.def.target.empty()) {
                auto fit = img.customFbos.find(pass.def.target);
                if (fit != img.customFbos.end() && fit->second.fbo != 0) {
                    targetFboId = fit->second.fbo;
                    outW = fit->second.width;
                    outH = fit->second.height;
                }
            }
            gl->glBindFramebuffer(GL_FRAMEBUFFER, targetFboId);
            gl->glViewport(0, 0, outW, outH);
            gl->glDisable(GL_BLEND);

            bindUniformsForPass(gl, pass, pingPong_[srcIdx].tex, fboWidth_, fboHeight_, outW, outH, img.customFbos, (float)dt, audio, smoothPtrX_, smoothPtrY_, pointerDown);
            gl->glBindVertexArray(quadVao_);
            gl->glDrawArrays(GL_TRIANGLES, 0, 6);
            if (pass.def.target.empty()) {
                srcIdx = 1 - srcIdx;
            }
        }

        // Composite final image onto sceneFbo_
        gl->glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_.fbo);
        gl->glViewport(0, 0, fboWidth_, fboHeight_);
        std::string blendMode = img.def.blending;
        if (img.def.colorBlendMode == 9 || img.def.colorBlendMode == 31 || img.def.colorBlendMode == 8) {
            blendMode = "additive";
        } else if (img.def.colorBlendMode == 7) {
            blendMode = "screen";
        } else if (img.def.colorBlendMode == 2) {
            blendMode = "multiply";
        }
        setBlendMode(gl, blendMode);

        float objMat[16];
        if (img.def.isFullscreenLayer) {
            makeIdentityRowMat(objMat);
        } else {
            Vec3 alignedOrig = applyAlignmentOffset(img.def.origin, img.def.size, img.def.scale, img.def.angles, img.def.alignment);
            if (scene_.general.isPerspective) {
                makeImagePerspRowMat(objMat, viewProjMat, alignedOrig, img.def.size, img.def.scale, img.def.angles);
            } else {
                makeImageOrthoRowMat(objMat, (float)scene_.general.orthoWidth, (float)scene_.general.orthoHeight,
                                     alignedOrig, img.def.size, img.def.scale, img.def.angles.z);
            }
        }
        gl->glUseProgram(progGenericImage_);
        gl->glUniformMatrix4fv(genLocMvp_, 1, GL_FALSE, objMat);
        gl->glUniform4f(genLocUvRect_, 0.0f, 0.0f, 1.0f, 1.0f);
        bool prebakedColorAlpha = !img.def.isFullscreenLayer && !img.def.isComposeLayer && !img.hasPuppet;
        gl->glUniform1f(genLocAlpha_, prebakedColorAlpha ? 1.0f : img.def.alpha);
        gl->glUniform3f(genLocColor_,
                        prebakedColorAlpha ? 1.0f : img.def.color.x,
                        prebakedColorAlpha ? 1.0f : img.def.color.y,
                        prebakedColorAlpha ? 1.0f : img.def.color.z);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, pingPong_[srcIdx].tex);
        gl->glUniform1i(genLocTex0_, 0);
        gl->glBindVertexArray(quadVao_);
        gl->glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    // 4. Optional Bloom pass
    GLuint bloomTex = textures_.getOrLoad(gl, "util/black").id;
    float bloomStr = 0.0f;
    if (scene_.general.bloom && progBloomExtract_ && progBloomBlur_) {
        gl->glDisable(GL_BLEND);
        // Extract bright areas
        gl->glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0].fbo);
        gl->glViewport(0, 0, bloomFbo_[0].width, bloomFbo_[0].height);
        gl->glUseProgram(progBloomExtract_);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, sceneFbo_.tex);
        gl->glUniform1i(blmExLocTex0_, 0);
        gl->glUniform1f(blmExLocThresh_, scene_.general.bloomThreshold);
        gl->glBindVertexArray(quadVao_);
        gl->glDrawArrays(GL_TRIANGLES, 0, 6);

        // Separable blur (2 iterations)
        gl->glUseProgram(progBloomBlur_);
        gl->glUniform1i(blmBlLocTex0_, 0);
        for (int iter = 0; iter < 2; ++iter) {
            gl->glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[1].fbo);
            gl->glBindTexture(GL_TEXTURE_2D, bloomFbo_[0].tex);
            gl->glUniform2f(blmBlLocDir_, 1.0f / bloomFbo_[0].width, 0.0f);
            gl->glDrawArrays(GL_TRIANGLES, 0, 6);

            gl->glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0].fbo);
            gl->glBindTexture(GL_TEXTURE_2D, bloomFbo_[1].tex);
            gl->glUniform2f(blmBlLocDir_, 0.0f, 1.0f / bloomFbo_[0].height);
            gl->glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        bloomTex = bloomFbo_[0].tex;
        bloomStr = scene_.general.bloomStrength;
    }

    // 5. Final composite to targetFbo with aspect-fill (cover) scaling
    gl->glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    gl->glViewport(0, 0, viewWidth_, viewHeight_);
    gl->glDisable(GL_BLEND);

    float sceneAspect = scene_.general.isPerspective
                            ? ((float)fboWidth_ / std::max(1.0f, (float)fboHeight_))
                            : ((float)scene_.general.orthoWidth / std::max(1.0f, (float)scene_.general.orthoHeight));
    float viewAspect = (float)viewWidth_ / std::max(1.0f, (float)viewHeight_);
    float uvScaleX = 1.0f, uvScaleY = 1.0f;
    if (viewAspect > sceneAspect) {
        uvScaleY = sceneAspect / viewAspect;
    } else if (viewAspect < sceneAspect) {
        uvScaleX = viewAspect / sceneAspect;
    }
    float uvOffX = (1.0f - uvScaleX) * 0.5f;
    float uvOffY = (1.0f - uvScaleY) * 0.5f;
    if (scene_.general.cameraParallax && !scene_.general.isPerspective) {
        float pStrength = std::clamp(scene_.general.cameraParallaxAmount * scene_.general.cameraParallaxMouseInfluence, 0.0f, 1.0f);
        float margin = 0.04f * pStrength;
        uvScaleX *= (1.0f - margin);
        uvScaleY *= (1.0f - margin);
        uvOffX = (1.0f - uvScaleX) * 0.5f + (smoothPtrX_ - 0.5f) * margin;
        uvOffY = (1.0f - uvScaleY) * 0.5f + (smoothPtrY_ - 0.5f) * margin;
        uvOffX = std::clamp(uvOffX, 0.0f, std::max(0.0f, 1.0f - uvScaleX));
        uvOffY = std::clamp(uvOffY, 0.0f, std::max(0.0f, 1.0f - uvScaleY));
    }

    gl->glUseProgram(progBloomCombine_);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, sceneFbo_.tex);
    gl->glUniform1i(blmCbLocScene_, 0);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, bloomTex);
    gl->glUniform1i(blmCbLocBloom_, 1);
    gl->glUniform1f(blmCbLocStrength_, bloomStr);
    gl->glUniform3f(blmCbLocTint_,
                    scene_.general.bloomTint.x, scene_.general.bloomTint.y, scene_.general.bloomTint.z);
    gl->glUniform2f(blmCbLocUvScale_, uvScaleX, uvScaleY);
    gl->glUniform2f(blmCbLocUvOffset_, uvOffX, uvOffY);

    gl->glBindVertexArray(quadVao_);
    gl->glDrawArrays(GL_TRIANGLES, 0, 6);
    gl->glBindVertexArray(0);
}

void SceneRenderer::shutdown(QOpenGLFunctions_3_3_Core* gl) {
    for (auto& img : images_) {
        for (auto& pass : img.activePasses) {
            if (pass.shader.program) gl->glDeleteProgram(pass.shader.program);
        }
        for (auto& [_, fb] : img.customFbos) {
            fb.destroy(gl);
        }
        img.customFbos.clear();
        if (img.puppetVao) gl->glDeleteVertexArrays(1, &img.puppetVao);
        if (img.puppetVbo) gl->glDeleteBuffers(1, &img.puppetVbo);
        if (img.puppetEbo) gl->glDeleteBuffers(1, &img.puppetEbo);
    }
    images_.clear();
    for (auto& rm : models_) {
        if (rm.vao) gl->glDeleteVertexArrays(1, &rm.vao);
        if (rm.vbo) gl->glDeleteBuffers(1, &rm.vbo);
        if (rm.ebo) gl->glDeleteBuffers(1, &rm.ebo);
    }
    models_.clear();
    particles_.clear();
    for (auto& rt : texts_) {
        if (rt.texId) gl->glDeleteTextures(1, &rt.texId);
    }
    texts_.clear();
    for (int fid : loadedFontIds_) {
        QFontDatabase::removeApplicationFont(fid);
    }
    loadedFontIds_.clear();
    loadedFontFamilies_.clear();
    if (progGenericImage_) gl->glDeleteProgram(progGenericImage_);
    if (progPuppet_) gl->glDeleteProgram(progPuppet_);
    if (progParticle_) gl->glDeleteProgram(progParticle_);
    if (progBloomExtract_) gl->glDeleteProgram(progBloomExtract_);
    if (progBloomBlur_) gl->glDeleteProgram(progBloomBlur_);
    if (progBloomCombine_) gl->glDeleteProgram(progBloomCombine_);
    if (quadVao_) gl->glDeleteVertexArrays(1, &quadVao_);
    if (quadVbo_) gl->glDeleteBuffers(1, &quadVbo_);
    if (quadFlippedVao_) gl->glDeleteVertexArrays(1, &quadFlippedVao_);
    if (quadFlippedVbo_) gl->glDeleteBuffers(1, &quadFlippedVbo_);
    if (particleVao_) gl->glDeleteVertexArrays(1, &particleVao_);
    if (particleQuadVbo_) gl->glDeleteBuffers(1, &particleQuadVbo_);
    if (particleInstVbo_) gl->glDeleteBuffers(1, &particleInstVbo_);
    sceneFbo_.destroy(gl);
    pingPong_[0].destroy(gl);
    pingPong_[1].destroy(gl);
    bloomFbo_[0].destroy(gl);
    bloomFbo_[1].destroy(gl);
    textures_.shutdown(gl);
}

} // namespace we

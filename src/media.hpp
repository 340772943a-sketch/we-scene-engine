#pragma once

#include <QOpenGLFunctions_3_3_Core>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct AVBufferRef;
struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace we {

struct SpritesheetFrame {
    float u0 = 0.0f, v0 = 0.0f;
    float uScale = 1.0f, vScale = 1.0f;
    float duration = 0.1f;
};

struct TextureResource {
    GLuint id = 0;
    int width = 1;
    int height = 1;
    bool isVideo = false;
    std::vector<SpritesheetFrame> frames;
    float totalDuration = 0.0f;
};

struct VideoGlConverter {
    GLuint progNv12 = 0;
    GLint nv12LocY = -1;
    GLint nv12LocUV = -1;
    GLint nv12LocFullRange = -1;
    GLint nv12LocBt709 = -1;

    GLuint progYuv420 = 0;
    GLint yuvLocY = -1;
    GLint yuvLocU = -1;
    GLint yuvLocV = -1;
    GLint yuvLocFullRange = -1;
    GLint yuvLocBt709 = -1;

    GLuint quadVao = 0;
    GLuint quadVbo = 0;

    void init(QOpenGLFunctions_3_3_Core* gl);
    void shutdown(QOpenGLFunctions_3_3_Core* gl);
};

class VideoTexture {
public:
    VideoTexture() = default;
    ~VideoTexture();

    VideoTexture(const VideoTexture&) = delete;
    VideoTexture& operator=(const VideoTexture&) = delete;

    // Lightweight metadata probe + output texture allocation (defers decoder threads until visible)
    bool open(const std::filesystem::path& path, QOpenGLFunctions_3_3_Core* gl, const VideoGlConverter* converter);
    void updateIfNeeded(uint64_t frameSeq, double dt, QOpenGLFunctions_3_3_Core* gl);
    void tickIdle(uint64_t curFrameSeq, double dt, QOpenGLFunctions_3_3_Core* gl);
    void close(QOpenGLFunctions_3_3_Core* gl);

    GLuint textureId() const { return texId_; }
    int width() const { return width_; }
    int height() const { return height_; }
    bool isValid() const { return probed_ && texId_ != 0; }

private:
    bool ensureDecoderOpen(QOpenGLFunctions_3_3_Core* gl);
    void releaseDecoder(QOpenGLFunctions_3_3_Core* gl);
    bool decodeNextFrame(QOpenGLFunctions_3_3_Core* gl, bool uploadToGl);
    void uploadAndConvertFrame(QOpenGLFunctions_3_3_Core* gl, AVFrame* rawFrame);
    void ensurePlaneTextures(QOpenGLFunctions_3_3_Core* gl, int fw, int fh, bool nv12);

    std::filesystem::path path_;
    const VideoGlConverter* converter_ = nullptr;

    AVFormatContext* fmtCtx_ = nullptr;
    AVCodecContext* codecCtx_ = nullptr;
    AVBufferRef* hwDevCtx_ = nullptr;
    SwsContext* swsCtx_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVFrame* swFrame_ = nullptr;
    AVPacket* packet_ = nullptr;
    std::vector<uint8_t> rgbaBuf_;

    int videoStreamIdx_ = -1;
    int hwPixFmt_ = -1;
    bool isHwAccel_ = false;
    bool probed_ = false;
    bool decoderOpen_ = false;
    int srcWidth_ = 0;
    int srcHeight_ = 0;
    double fps_ = 30.0;
    double accumTime_ = 0.0;
    uint64_t lastVisibleSeq_ = 0;
    double idleSec_ = 0.0;

    int width_ = 0;
    int height_ = 0;
    GLuint texId_ = 0;
    GLuint outFbo_ = 0;

    GLuint yTex_ = 0;
    GLuint uvTex_ = 0;
    GLuint uTex_ = 0;
    GLuint vTex_ = 0;
    int planeW_ = 0;
    int planeH_ = 0;
    bool planeIsNv12_ = false;
};

class TextureManager {
public:
    void init(QOpenGLFunctions_3_3_Core* gl, const std::filesystem::path& sceneRoot);
    void shutdown(QOpenGLFunctions_3_3_Core* gl);

    // Resolves a Wallpaper Engine texture name (e.g. "1758183063", "masks/shake_mask_8fa58b2b", "util/noise")
    TextureResource getOrLoad(QOpenGLFunctions_3_3_Core* gl, const std::string& name, bool isParticleFallback = false, bool transparentFallback = false);
    void updateVideoIfNeeded(GLuint texId, uint64_t frameSeq, double dt, QOpenGLFunctions_3_3_Core* gl);
    void releaseIdleVideos(uint64_t frameSeq, double dt, QOpenGLFunctions_3_3_Core* gl);

private:
    GLuint createSolidTexture(QOpenGLFunctions_3_3_Core* gl, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    GLuint createNoiseTexture(QOpenGLFunctions_3_3_Core* gl, int size);
    GLuint createParticleGlowTexture(QOpenGLFunctions_3_3_Core* gl, int size);
    TextureResource loadImageFile(QOpenGLFunctions_3_3_Core* gl, const std::filesystem::path& path);

    std::filesystem::path sceneRoot_;
    std::unordered_map<std::string, TextureResource> cache_;
    std::vector<std::unique_ptr<VideoTexture>> videos_;
    std::unordered_map<GLuint, VideoTexture*> videoByTexId_;
    VideoGlConverter videoConverter_;
    TextureResource texBlack_;
    TextureResource texWhite_;
    TextureResource texTransparent_;
    TextureResource texNoFlow_;
    TextureResource texNoise_;
    TextureResource texParticleGlow_;
};

} // namespace we

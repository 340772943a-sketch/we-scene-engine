#pragma once

#include <QOpenGLFunctions_3_3_Core>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct AVFormatContext;
struct AVCodecContext;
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

class VideoTexture {
public:
    VideoTexture() = default;
    ~VideoTexture();

    VideoTexture(const VideoTexture&) = delete;
    VideoTexture& operator=(const VideoTexture&) = delete;

    bool open(const std::filesystem::path& path, QOpenGLFunctions_3_3_Core* gl);
    void update(double dt, QOpenGLFunctions_3_3_Core* gl);
    void close(QOpenGLFunctions_3_3_Core* gl);

    GLuint textureId() const { return texId_; }
    int width() const { return width_; }
    int height() const { return height_; }
    bool isValid() const { return fmtCtx_ != nullptr && texId_ != 0; }

private:
    bool decodeNextFrame(QOpenGLFunctions_3_3_Core* gl);

    AVFormatContext* fmtCtx_ = nullptr;
    AVCodecContext* codecCtx_ = nullptr;
    SwsContext* swsCtx_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVFrame* rgbaFrame_ = nullptr;
    AVPacket* packet_ = nullptr;
    std::vector<uint8_t> rgbaBuf_;
    int videoStreamIdx_ = -1;
    double fps_ = 30.0;
    double accumTime_ = 0.0;
    int width_ = 0;
    int height_ = 0;
    GLuint texId_ = 0;
};

class TextureManager {
public:
    void init(QOpenGLFunctions_3_3_Core* gl, const std::filesystem::path& sceneRoot);
    void shutdown(QOpenGLFunctions_3_3_Core* gl);

    // Resolves a Wallpaper Engine texture name (e.g. "1758183063", "masks/shake_mask_8fa58b2b", "util/noise")
    TextureResource getOrLoad(QOpenGLFunctions_3_3_Core* gl, const std::string& name, bool isParticleFallback = false);
    void updateVideos(double dt, QOpenGLFunctions_3_3_Core* gl);

private:
    GLuint createSolidTexture(QOpenGLFunctions_3_3_Core* gl, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    GLuint createNoiseTexture(QOpenGLFunctions_3_3_Core* gl, int size);
    GLuint createParticleGlowTexture(QOpenGLFunctions_3_3_Core* gl, int size);
    TextureResource loadImageFile(QOpenGLFunctions_3_3_Core* gl, const std::filesystem::path& path);

    std::filesystem::path sceneRoot_;
    std::unordered_map<std::string, TextureResource> cache_;
    std::vector<std::unique_ptr<VideoTexture>> videos_;
    TextureResource texBlack_;
    TextureResource texWhite_;
    TextureResource texNoFlow_;
    TextureResource texNoise_;
    TextureResource texParticleGlow_;
};

} // namespace we

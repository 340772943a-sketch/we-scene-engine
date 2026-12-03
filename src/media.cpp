#include "media.hpp"

#include <QImage>
#include <lz4.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace we {

VideoTexture::~VideoTexture() {
    if (swsCtx_) sws_freeContext(swsCtx_);
    if (rgbaFrame_) av_frame_free(&rgbaFrame_);
    if (frame_) av_frame_free(&frame_);
    if (packet_) av_packet_free(&packet_);
    if (codecCtx_) avcodec_free_context(&codecCtx_);
    if (fmtCtx_) avformat_close_input(&fmtCtx_);
}

void VideoTexture::close(QOpenGLFunctions_3_3_Core* gl) {
    if (gl && texId_) {
        gl->glDeleteTextures(1, &texId_);
        texId_ = 0;
    }
    if (swsCtx_) { sws_freeContext(swsCtx_); swsCtx_ = nullptr; }
    if (rgbaFrame_) { av_frame_free(&rgbaFrame_); }
    if (frame_) { av_frame_free(&frame_); }
    if (packet_) { av_packet_free(&packet_); }
    if (codecCtx_) { avcodec_free_context(&codecCtx_); }
    if (fmtCtx_) { avformat_close_input(&fmtCtx_); }
}

bool VideoTexture::open(const std::filesystem::path& path, QOpenGLFunctions_3_3_Core* gl) {
    if (avformat_open_input(&fmtCtx_, path.c_str(), nullptr, nullptr) < 0) {
        std::cerr << "[Video] Failed to open: " << path << "\n";
        return false;
    }
    if (avformat_find_stream_info(fmtCtx_, nullptr) < 0) {
        return false;
    }
    videoStreamIdx_ = -1;
    for (unsigned i = 0; i < fmtCtx_->nb_streams; ++i) {
        if (fmtCtx_->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIdx_ = (int)i;
            break;
        }
    }
    if (videoStreamIdx_ < 0) return false;

    AVStream* st = fmtCtx_->streams[videoStreamIdx_];
    const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) return false;

    codecCtx_ = avcodec_alloc_context3(codec);
    if (!codecCtx_) return false;
    if (avcodec_parameters_to_context(codecCtx_, st->codecpar) < 0) return false;
    codecCtx_->thread_count = 4;
    if (avcodec_open2(codecCtx_, codec, nullptr) < 0) return false;

    int srcW = codecCtx_->width;
    int srcH = codecCtx_->height;
    // Cap decoded video texture to 1920x1080 to avoid excessive 4K upload bandwidth (saves ~4x GPU/bus load)
    width_ = srcW;
    height_ = srcH;
    if (width_ > 1920 || height_ > 1080) {
        double scale = std::min(1920.0 / width_, 1080.0 / height_);
        width_ = std::max(2, ((int)(width_ * scale)) & ~1);
        height_ = std::max(2, ((int)(height_ * scale)) & ~1);
    }
    if (st->avg_frame_rate.den > 0 && st->avg_frame_rate.num > 0) {
        fps_ = av_q2d(st->avg_frame_rate);
    } else if (st->r_frame_rate.den > 0 && st->r_frame_rate.num > 0) {
        fps_ = av_q2d(st->r_frame_rate);
    }
    if (fps_ < 1.0 || fps_ > 240.0) fps_ = 30.0;

    frame_ = av_frame_alloc();
    rgbaFrame_ = av_frame_alloc();
    packet_ = av_packet_alloc();

    int numBytes = av_image_get_buffer_size(AV_PIX_FMT_RGBA, width_, height_, 1);
    rgbaBuf_.resize(numBytes);
    av_image_fill_arrays(rgbaFrame_->data, rgbaFrame_->linesize, rgbaBuf_.data(), AV_PIX_FMT_RGBA, width_, height_, 1);

    swsCtx_ = sws_getContext(
        srcW, srcH, codecCtx_->pix_fmt,
        width_, height_, AV_PIX_FMT_RGBA,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);

    gl->glGenTextures(1, &texId_);
    gl->glBindTexture(GL_TEXTURE_2D, texId_);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    decodeNextFrame(gl);
    std::cout << "[Video] Loaded " << path.filename() << " (" << width_ << "x" << height_ << " @ " << fps_ << " fps)\n";
    return true;
}

bool VideoTexture::decodeNextFrame(QOpenGLFunctions_3_3_Core* gl) {
    if (!fmtCtx_ || !codecCtx_) return false;

    for (int attempts = 0; attempts < 2; ++attempts) {
        while (true) {
            int ret = avcodec_receive_frame(codecCtx_, frame_);
            if (ret == 0) {
                sws_scale(swsCtx_, frame_->data, frame_->linesize, 0, codecCtx_->height, rgbaFrame_->data, rgbaFrame_->linesize);
                gl->glBindTexture(GL_TEXTURE_2D, texId_);
                gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgbaBuf_.data());
                av_frame_unref(frame_);
                return true;
            }
            if (ret == AVERROR_EOF) {
                av_seek_frame(fmtCtx_, videoStreamIdx_, 0, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(codecCtx_);
                break;
            }
            if (ret != AVERROR(EAGAIN)) {
                return false;
            }

            // Feed more packets
            int readRet = av_read_frame(fmtCtx_, packet_);
            if (readRet < 0) {
                // Loop back to start
                av_seek_frame(fmtCtx_, videoStreamIdx_, 0, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(codecCtx_);
                break;
            }
            if (packet_->stream_index == videoStreamIdx_) {
                avcodec_send_packet(codecCtx_, packet_);
            }
            av_packet_unref(packet_);
        }
    }
    return false;
}

void VideoTexture::update(double dt, QOpenGLFunctions_3_3_Core* gl) {
    if (!isValid()) return;
    accumTime_ += dt;
    double frameDur = 1.0 / fps_;
    if (accumTime_ >= frameDur) {
        // Avoid spiral of death if stalled
        if (accumTime_ > frameDur * 4.0) accumTime_ = frameDur;
        accumTime_ -= frameDur;
        decodeNextFrame(gl);
    }
}

// ---------------- TextureManager ----------------

GLuint TextureManager::createSolidTexture(QOpenGLFunctions_3_3_Core* gl, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    GLuint id = 0;
    uint8_t px[4] = {r, g, b, a};
    gl->glGenTextures(1, &id);
    gl->glBindTexture(GL_TEXTURE_2D, id);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return id;
}

GLuint TextureManager::createNoiseTexture(QOpenGLFunctions_3_3_Core* gl, int size) {
    std::vector<uint8_t> data(size * size * 4);
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> dist(0, 255);
    for (auto& b : data) b = (uint8_t)dist(rng);

    GLuint id = 0;
    gl->glGenTextures(1, &id);
    gl->glBindTexture(GL_TEXTURE_2D, id);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    return id;
}

GLuint TextureManager::createParticleGlowTexture(QOpenGLFunctions_3_3_Core* gl, int size) {
    std::vector<uint8_t> data(size * size * 4);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = (x + 0.5f) / size * 2.0f - 1.0f;
            float v = (y + 0.5f) / size * 2.0f - 1.0f;
            float d = std::sqrt(u * u + v * v);
            float a = std::max(0.0f, 1.0f - d);
            a = a * a;
            uint8_t val = (uint8_t)std::clamp(a * 255.0f, 0.0f, 255.0f);
            int idx = (y * size + x) * 4;
            data[idx + 0] = 255;
            data[idx + 1] = 255;
            data[idx + 2] = 255;
            data[idx + 3] = val;
        }
    }
    GLuint id = 0;
    gl->glGenTextures(1, &id);
    gl->glBindTexture(GL_TEXTURE_2D, id);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    return id;
}

void TextureManager::init(QOpenGLFunctions_3_3_Core* gl, const std::filesystem::path& sceneRoot) {
    sceneRoot_ = sceneRoot;
    texBlack_ = {createSolidTexture(gl, 0, 0, 0, 255), 1, 1, false};
    texWhite_ = {createSolidTexture(gl, 255, 255, 255, 255), 1, 1, false};
    texNoFlow_ = {createSolidTexture(gl, 128, 128, 0, 255), 1, 1, false};
    texNoise_ = {createNoiseTexture(gl, 256), 256, 256, false};
    texParticleGlow_ = {createParticleGlowTexture(gl, 64), 64, 64, false};
}

void TextureManager::shutdown(QOpenGLFunctions_3_3_Core* gl) {
    for (auto& v : videos_) v->close(gl);
    videos_.clear();
    for (auto& [k, t] : cache_) {
        if (!t.isVideo && t.id &&
            t.id != texBlack_.id && t.id != texWhite_.id &&
            t.id != texNoFlow_.id && t.id != texNoise_.id &&
            t.id != texParticleGlow_.id) {
            gl->glDeleteTextures(1, &t.id);
        }
    }
    cache_.clear();
    if (texBlack_.id) gl->glDeleteTextures(1, &texBlack_.id);
    if (texWhite_.id) gl->glDeleteTextures(1, &texWhite_.id);
    if (texNoFlow_.id) gl->glDeleteTextures(1, &texNoFlow_.id);
    if (texNoise_.id) gl->glDeleteTextures(1, &texNoise_.id);
    if (texParticleGlow_.id) gl->glDeleteTextures(1, &texParticleGlow_.id);
}

TextureResource TextureManager::loadImageFile(QOpenGLFunctions_3_3_Core* gl, const std::filesystem::path& path) {
    QImage img(QString::fromStdString(path.string()));
    if (img.isNull()) return {};
    // Flip vertically so all static images, masks, and FBOs share bottom-up OpenGL UVs
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    QImage rgba = img.flipped(Qt::Vertical).convertToFormat(QImage::Format_RGBA8888);
#else
    QImage rgba = img.mirrored(false, true).convertToFormat(QImage::Format_RGBA8888);
#endif

    GLuint id = 0;
    gl->glGenTextures(1, &id);
    gl->glBindTexture(GL_TEXTURE_2D, id);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, rgba.width(), rgba.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.constBits());
    std::cout << "[Image] Loaded " << path.filename() << " (" << rgba.width() << "x" << rgba.height() << ")\n";

    TextureResource res;
    res.id = id;
    res.width = rgba.width();
    res.height = rgba.height();
    res.isVideo = false;

    // Check companion .tex-json for spritesheet metadata
    auto texJsonPath = path;
    texJsonPath.replace_extension(".tex-json");
    if (std::filesystem::exists(texJsonPath)) {
        std::ifstream ifs(texJsonPath);
        try {
            nlohmann::json tj;
            ifs >> tj;
            if (tj.contains("spritesheetsequences") && tj["spritesheetsequences"].is_array() && !tj["spritesheetsequences"].empty()) {
                const auto& seq = tj["spritesheetsequences"][0];
                int frames = seq.value("frames", 0);
                int fw = seq.value("width", 0);
                int fh = seq.value("height", 0);
                float dur = seq.value("duration", 1.0f);

                // If RePKG only extracted 1 frame into PNG, decode full RGBA8888 spritesheet directly from .tex (TEXB LZ4)
                if (frames > 1 && fw > 0 && fh > 0 && res.width <= fw && res.height <= fh) {
                    auto texPath = path;
                    texPath.replace_extension(".tex");
                    std::ifstream tfs(texPath, std::ios::binary | std::ios::ate);
                    if (tfs) {
                        std::streamsize sz = tfs.tellg();
                        tfs.seekg(0);
                        std::vector<uint8_t> raw((size_t)sz);
                        if (tfs.read(reinterpret_cast<char*>(raw.data()), sz) && sz > 64) {
                            auto readCStr = [&](size_t& p) -> std::string {
                                size_t s = p;
                                while (p < raw.size() && raw[p] != 0) ++p;
                                std::string out(reinterpret_cast<const char*>(raw.data() + s), p - s);
                                if (p < raw.size()) ++p;
                                return out;
                            };
                            size_t p = 0;
                            std::string vtag = readCStr(p);
                            std::string itag = readCStr(p);
                            if (vtag.rfind("TEXV", 0) == 0 && itag.rfind("TEXI", 0) == 0 && p + 28 < raw.size()) {
                                uint32_t hdr[7];
                                std::memcpy(hdr, raw.data() + p, 28);
                                p += 28;
                                uint32_t fmt = hdr[0]; // 0 = RGBA8888
                                std::string btag = readCStr(p);
                                if (fmt == 0 && btag.rfind("TEXB", 0) == 0 && p + 32 <= raw.size()) {
                                    uint32_t bHdr[3];
                                    std::memcpy(bHdr, raw.data() + p, 12);
                                    p += 12;
                                    uint32_t mHdr[5];
                                    std::memcpy(mHdr, raw.data() + p, 20);
                                    p += 20;
                                    uint32_t mw = mHdr[0], mh = mHdr[1], isLz4 = mHdr[2], uncompSz = mHdr[3], compSz = mHdr[4];
                                    size_t expectedBytes = (size_t)mw * (size_t)mh * 4;
                                    if (mw > (uint32_t)fw && mh >= (uint32_t)fh && uncompSz == expectedBytes && p + compSz <= raw.size()) {
                                        std::vector<uint8_t> pixels(expectedBytes);
                                        bool decoded = false;
                                        if (isLz4) {
                                            int dec = LZ4_decompress_safe(
                                                reinterpret_cast<const char*>(raw.data() + p),
                                                reinterpret_cast<char*>(pixels.data()),
                                                (int)compSz, (int)uncompSz);
                                            decoded = (dec == (int)expectedBytes);
                                        } else if (compSz == expectedBytes) {
                                            std::memcpy(pixels.data(), raw.data() + p, expectedBytes);
                                            decoded = true;
                                        }
                                        if (decoded) {
                                            // Flip rows vertically to match OpenGL bottom-up texture coordinates
                                            size_t rowBytes = (size_t)mw * 4;
                                            std::vector<uint8_t> flipped(expectedBytes);
                                            for (uint32_t y = 0; y < mh; ++y) {
                                                std::memcpy(flipped.data() + (size_t)(mh - 1 - y) * rowBytes,
                                                            pixels.data() + (size_t)y * rowBytes, rowBytes);
                                            }
                                            gl->glBindTexture(GL_TEXTURE_2D, res.id);
                                            gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                                            gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)mw, (GLsizei)mh,
                                                             0, GL_RGBA, GL_UNSIGNED_BYTE, flipped.data());
                                            res.width = (int)mw;
                                            res.height = (int)mh;
                                            std::cout << "[TEX] Decoded full RGBA8888 spritesheet " << texPath.filename()
                                                      << " (" << mw << "x" << mh << ")\n";
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                if (frames > 1 && fw > 0 && fh > 0 && (res.width > fw || res.height > fh)) {
                    int cols = std::max(1, res.width / fw);
                    int rows = std::max(1, res.height / fh);
                    int maxFrames = std::min(frames, cols * rows);
                    float uScale = (float)fw / (float)res.width;
                    float vScale = (float)fh / (float)res.height;
                    float fDur = std::max(0.01f, dur / (float)maxFrames);
                    res.frames.reserve(maxFrames);
                    for (int i = 0; i < maxFrames; ++i) {
                        int col = i % cols;
                        int row = i / cols;
                        SpritesheetFrame sf;
                        sf.u0 = col * uScale;
                        // Since image is flipped vertically, row 0 (top) starts at v = 1.0 - vScale
                        sf.v0 = 1.0f - (row + 1) * vScale;
                        sf.uScale = uScale;
                        sf.vScale = vScale;
                        sf.duration = fDur;
                        res.frames.push_back(sf);
                    }
                    res.totalDuration = fDur * maxFrames;
                    std::cout << "[Spritesheet] " << path.filename() << ": " << maxFrames << " frames (" << fw << "x" << fh << ")\n";
                }
            }
        } catch (...) {
        }
    }

    return res;
}

TextureResource TextureManager::getOrLoad(QOpenGLFunctions_3_3_Core* gl, const std::string& name, bool isParticleFallback) {
    if (name.empty() || name == "util/white") return texWhite_;
    if (name == "util/black") return texBlack_;
    if (name == "util/noflow") return texNoFlow_;
    if (name == "util/noise") return texNoise_;

    auto it = cache_.find(name);
    if (it != cache_.end()) return it->second;

    std::filesystem::path base = sceneRoot_ / "materials" / name;
    // Try video formats first (RePKG extracts video .tex to .mp4)
    for (const char* ext : {".mp4", ".webm", ".mkv", ".avi"}) {
        auto p = base;
        p += ext;
        if (std::filesystem::exists(p)) {
            auto vt = std::make_unique<VideoTexture>();
            if (vt->open(p, gl)) {
                TextureResource res{vt->textureId(), vt->width(), vt->height(), true};
                videos_.push_back(std::move(vt));
                cache_[name] = res;
                return res;
            }
        }
    }

    // Try image formats (RePKG extracts image .tex to .png / .jpg / .gif)
    for (const char* ext : {".png", ".jpg", ".jpeg", ".bmp", ".tga", ".webp", ".gif", ""}) {
        auto p = base;
        p += ext;
        if (std::filesystem::exists(p) && std::filesystem::is_regular_file(p)) {
            auto res = loadImageFile(gl, p);
            if (res.id != 0) {
                cache_[name] = res;
                return res;
            }
        }
    }

    std::cerr << "[Texture] Fallback for missing texture: " << name << "\n";
    TextureResource fb = isParticleFallback ? texParticleGlow_ : texWhite_;
    cache_[name] = fb;
    return fb;
}

void TextureManager::updateVideos(double dt, QOpenGLFunctions_3_3_Core* gl) {
    for (auto& v : videos_) {
        v->update(dt, gl);
    }
}

} // namespace we

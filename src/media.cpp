#include "media.hpp"
#include "shader_compiler.hpp"
#include "shader_headers.hpp"

#include <QImage>
#include <lz4.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace we {

namespace {

enum AVPixelFormat selectHwPixFormat(AVCodecContext* ctx, const enum AVPixelFormat* pixFmts) {
    AVPixelFormat want = static_cast<AVPixelFormat>(reinterpret_cast<intptr_t>(ctx->opaque));
    for (const enum AVPixelFormat* p = pixFmts; *p != AV_PIX_FMT_NONE; ++p) {
        if (*p == want) return *p;
    }
    return pixFmts[0];
}

const char* cuvidNameForCodecId(AVCodecID id) {
    switch (id) {
        case AV_CODEC_ID_H264: return "h264_cuvid";
        case AV_CODEC_ID_HEVC: return "hevc_cuvid";
        case AV_CODEC_ID_VP9:  return "vp9_cuvid";
        case AV_CODEC_ID_AV1:  return "av1_cuvid";
        default: return nullptr;
    }
}

bool codecSupportsHwType(const AVCodec* codec, AVHWDeviceType type, AVPixelFormat& outPixFmt) {
    if (!codec) return false;
    for (int i = 0;; ++i) {
        const AVCodecHWConfig* cfg = avcodec_get_hw_config(codec, i);
        if (!cfg) break;
        if ((cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && cfg->device_type == type) {
            outPixFmt = cfg->pix_fmt;
            return true;
        }
    }
    return false;
}

} // namespace

void VideoGlConverter::init(QOpenGLFunctions_3_3_Core* gl) {
    if (progNv12) return;
    std::string err;
    progNv12 = compileRawShader(gl, shaders::kFullscreenVert, shaders::kVideoNv12Frag, &err);
    if (progNv12) {
        nv12LocY = gl->glGetUniformLocation(progNv12, "g_TexY");
        nv12LocUV = gl->glGetUniformLocation(progNv12, "g_TexUV");
        nv12LocFullRange = gl->glGetUniformLocation(progNv12, "g_FullRange");
        nv12LocBt709 = gl->glGetUniformLocation(progNv12, "g_Bt709");
    } else {
        std::cerr << "[Video] NV12 shader error: " << err << "\n";
    }

    progYuv420 = compileRawShader(gl, shaders::kFullscreenVert, shaders::kVideoYuv420Frag, &err);
    if (progYuv420) {
        yuvLocY = gl->glGetUniformLocation(progYuv420, "g_TexY");
        yuvLocU = gl->glGetUniformLocation(progYuv420, "g_TexU");
        yuvLocV = gl->glGetUniformLocation(progYuv420, "g_TexV");
        yuvLocFullRange = gl->glGetUniformLocation(progYuv420, "g_FullRange");
        yuvLocBt709 = gl->glGetUniformLocation(progYuv420, "g_Bt709");
    } else {
        std::cerr << "[Video] YUV420 shader error: " << err << "\n";
    }

    const float verts[] = {
        -1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
         1.0f, -1.0f, 0.0f,  1.0f, 0.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f,  0.0f, 1.0f,
    };
    gl->glGenVertexArrays(1, &quadVao);
    gl->glGenBuffers(1, &quadVbo);
    gl->glBindVertexArray(quadVao);
    gl->glBindBuffer(GL_ARRAY_BUFFER, quadVbo);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
    gl->glBindVertexArray(0);
}

void VideoGlConverter::shutdown(QOpenGLFunctions_3_3_Core* gl) {
    if (progNv12) { gl->glDeleteProgram(progNv12); progNv12 = 0; }
    if (progYuv420) { gl->glDeleteProgram(progYuv420); progYuv420 = 0; }
    if (quadVao) { gl->glDeleteVertexArrays(1, &quadVao); quadVao = 0; }
    if (quadVbo) { gl->glDeleteBuffers(1, &quadVbo); quadVbo = 0; }
}

VideoTexture::~VideoTexture() {
    releaseDecoder(nullptr);
}

void VideoTexture::releaseDecoder(QOpenGLFunctions_3_3_Core* gl) {
    if (gl) {
        if (yTex_) { gl->glDeleteTextures(1, &yTex_); yTex_ = 0; }
        if (uvTex_) { gl->glDeleteTextures(1, &uvTex_); uvTex_ = 0; }
        if (uTex_) { gl->glDeleteTextures(1, &uTex_); uTex_ = 0; }
        if (vTex_) { gl->glDeleteTextures(1, &vTex_); vTex_ = 0; }
    }
    planeW_ = 0;
    planeH_ = 0;
    if (swsCtx_) { sws_freeContext(swsCtx_); swsCtx_ = nullptr; }
    if (swFrame_) { av_frame_free(&swFrame_); }
    if (frame_) { av_frame_free(&frame_); }
    if (packet_) { av_packet_free(&packet_); }
    if (codecCtx_) { avcodec_free_context(&codecCtx_); }
    if (hwDevCtx_) { av_buffer_unref(&hwDevCtx_); }
    if (fmtCtx_) { avformat_close_input(&fmtCtx_); }
    hwPixFmt_ = -1;
    isHwAccel_ = false;
    decoderOpen_ = false;
}

void VideoTexture::close(QOpenGLFunctions_3_3_Core* gl) {
    releaseDecoder(gl);
    if (gl) {
        if (outFbo_) { gl->glDeleteFramebuffers(1, &outFbo_); outFbo_ = 0; }
        if (texId_) { gl->glDeleteTextures(1, &texId_); texId_ = 0; }
    }
    probed_ = false;
}

bool VideoTexture::open(const std::filesystem::path& path, QOpenGLFunctions_3_3_Core* gl, const VideoGlConverter* converter) {
    path_ = path;
    converter_ = converter;

    AVFormatContext* probeFmt = nullptr;
    if (avformat_open_input(&probeFmt, path.c_str(), nullptr, nullptr) < 0) {
        std::cerr << "[Video] Failed to open: " << path << "\n";
        return false;
    }
    if (avformat_find_stream_info(probeFmt, nullptr) < 0) {
        avformat_close_input(&probeFmt);
        return false;
    }
    int vidx = -1;
    for (unsigned i = 0; i < probeFmt->nb_streams; ++i) {
        if (probeFmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            vidx = (int)i;
            break;
        }
    }
    if (vidx < 0) {
        avformat_close_input(&probeFmt);
        return false;
    }

    AVStream* st = probeFmt->streams[vidx];
    srcWidth_ = st->codecpar->width;
    srcHeight_ = st->codecpar->height;
    width_ = srcWidth_;
    height_ = srcHeight_;
    if (width_ > 2560 || height_ > 1440) {
        double scale = std::min(2560.0 / width_, 1440.0 / height_);
        width_ = std::max(2, ((int)(width_ * scale)) & ~1);
        height_ = std::max(2, ((int)(height_ * scale)) & ~1);
    }
    if (st->avg_frame_rate.den > 0 && st->avg_frame_rate.num > 0) {
        fps_ = av_q2d(st->avg_frame_rate);
    } else if (st->r_frame_rate.den > 0 && st->r_frame_rate.num > 0) {
        fps_ = av_q2d(st->r_frame_rate);
    }
    if (fps_ < 1.0 || fps_ > 240.0) fps_ = 30.0;
    avformat_close_input(&probeFmt);

    gl->glGenTextures(1, &texId_);
    gl->glBindTexture(GL_TEXTURE_2D, texId_);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    gl->glGenFramebuffers(1, &outFbo_);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texId_, 0);
    gl->glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);

    probed_ = true;
    std::cout << "[Video] Registered " << path.filename() << " (" << width_ << "x" << height_ << " @ " << fps_ << " fps, lazy)\n";
    return true;
}

bool VideoTexture::ensureDecoderOpen(QOpenGLFunctions_3_3_Core* gl) {
    if (decoderOpen_) return true;
    if (!probed_) return false;

    if (avformat_open_input(&fmtCtx_, path_.c_str(), nullptr, nullptr) < 0) {
        return false;
    }
    if (avformat_find_stream_info(fmtCtx_, nullptr) < 0) {
        releaseDecoder(gl);
        return false;
    }
    videoStreamIdx_ = -1;
    for (unsigned i = 0; i < fmtCtx_->nb_streams; ++i) {
        if (fmtCtx_->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIdx_ = (int)i;
            break;
        }
    }
    if (videoStreamIdx_ < 0) {
        releaseDecoder(gl);
        return false;
    }

    AVStream* st = fmtCtx_->streams[videoStreamIdx_];
    const AVCodec* swCodec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!swCodec) {
        releaseDecoder(gl);
        return false;
    }

    auto tryOpenCodec = [&](const AVCodec* codec, AVHWDeviceType hwType, AVPixelFormat wantPix, const char* cuvidResize) -> bool {
        if (!codec) return false;
        codecCtx_ = avcodec_alloc_context3(codec);
        if (!codecCtx_) return false;
        if (avcodec_parameters_to_context(codecCtx_, st->codecpar) < 0) {
            avcodec_free_context(&codecCtx_);
            return false;
        }
        if (hwType != AV_HWDEVICE_TYPE_NONE) {
            if (av_hwdevice_ctx_create(&hwDevCtx_, hwType, nullptr, nullptr, 0) < 0 || !hwDevCtx_) {
                if (hwDevCtx_) av_buffer_unref(&hwDevCtx_);
                avcodec_free_context(&codecCtx_);
                return false;
            }
            hwPixFmt_ = (int)wantPix;
            codecCtx_->hw_device_ctx = av_buffer_ref(hwDevCtx_);
            codecCtx_->opaque = reinterpret_cast<void*>(static_cast<intptr_t>(wantPix));
            codecCtx_->get_format = selectHwPixFormat;
        } else {
            hwPixFmt_ = -1;
            codecCtx_->thread_count = 2;
            codecCtx_->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
        }
        AVDictionary* opts = nullptr;
        if (cuvidResize && *cuvidResize) {
            av_dict_set(&opts, "resize", cuvidResize, 0);
        }
        int ret = avcodec_open2(codecCtx_, codec, opts ? &opts : nullptr);
        if (opts) av_dict_free(&opts);
        if (ret < 0) {
            avcodec_free_context(&codecCtx_);
            if (hwDevCtx_) av_buffer_unref(&hwDevCtx_);
            hwPixFmt_ = -1;
            return false;
        }
        return true;
    };

    const char* backendName = "SW";
    bool opened = false;

    if (std::filesystem::exists("/dev/nvidiactl")) {
        if (const char* cname = cuvidNameForCodecId(st->codecpar->codec_id)) {
            const AVCodec* cuvidCodec = avcodec_find_decoder_by_name(cname);
            std::string resizeArg;
            if (srcWidth_ > width_ || srcHeight_ > height_) {
                resizeArg = std::to_string(width_) + "x" + std::to_string(height_);
            }
            if (tryOpenCodec(cuvidCodec, AV_HWDEVICE_TYPE_CUDA, AV_PIX_FMT_CUDA, resizeArg.empty() ? nullptr : resizeArg.c_str())) {
                backendName = "CUDA/CUVID";
                opened = true;
            }
        }
    }

    if (!opened) {
        AVPixelFormat vaFmt = AV_PIX_FMT_NONE;
        if (codecSupportsHwType(swCodec, AV_HWDEVICE_TYPE_VAAPI, vaFmt)) {
            if (tryOpenCodec(swCodec, AV_HWDEVICE_TYPE_VAAPI, vaFmt, nullptr)) {
                backendName = "VAAPI";
                opened = true;
            }
        }
    }

    if (!opened) {
        if (tryOpenCodec(swCodec, AV_HWDEVICE_TYPE_NONE, AV_PIX_FMT_NONE, nullptr)) {
            backendName = "SW";
            opened = true;
        }
    }

    if (!opened) {
        releaseDecoder(gl);
        return false;
    }

    frame_ = av_frame_alloc();
    swFrame_ = av_frame_alloc();
    packet_ = av_packet_alloc();
    isHwAccel_ = (hwDevCtx_ != nullptr);
    decoderOpen_ = true;
    accumTime_ = 0.0;

    std::cout << "[Video] Decoding " << path_.filename() << " (" << width_ << "x" << height_
              << " @ " << fps_ << " fps, " << backendName << ")\n";
    decodeNextFrame(gl, true);
    return true;
}

void VideoTexture::ensurePlaneTextures(QOpenGLFunctions_3_3_Core* gl, int fw, int fh, bool nv12) {
    if (planeW_ == fw && planeH_ == fh && planeIsNv12_ == nv12 && yTex_ != 0) return;

    auto initPlane = [&](GLuint& tid, GLint internalFmt, GLenum fmt, int w, int h) {
        if (!tid) gl->glGenTextures(1, &tid);
        gl->glBindTexture(GL_TEXTURE_2D, tid);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, nullptr);
    };

    initPlane(yTex_, GL_R8, GL_RED, fw, fh);
    int cw = std::max(1, (fw + 1) / 2);
    int ch = std::max(1, (fh + 1) / 2);
    if (nv12) {
        if (uTex_) { gl->glDeleteTextures(1, &uTex_); uTex_ = 0; }
        if (vTex_) { gl->glDeleteTextures(1, &vTex_); vTex_ = 0; }
        initPlane(uvTex_, GL_RG8, GL_RG, cw, ch);
    } else {
        if (uvTex_) { gl->glDeleteTextures(1, &uvTex_); uvTex_ = 0; }
        initPlane(uTex_, GL_R8, GL_RED, cw, ch);
        initPlane(vTex_, GL_R8, GL_RED, cw, ch);
    }
    planeW_ = fw;
    planeH_ = fh;
    planeIsNv12_ = nv12;
}

void VideoTexture::uploadAndConvertFrame(QOpenGLFunctions_3_3_Core* gl, AVFrame* rawFrame) {
    AVFrame* src = rawFrame;
    if (rawFrame->format == AV_PIX_FMT_CUDA || rawFrame->format == AV_PIX_FMT_VAAPI || rawFrame->format == hwPixFmt_) {
        if (av_hwframe_transfer_data(swFrame_, rawFrame, 0) < 0) {
            return;
        }
        av_frame_copy_props(swFrame_, rawFrame);
        src = swFrame_;
    }

    const int fw = src->width;
    const int fh = src->height;
    const bool fullRange = (src->color_range == AVCOL_RANGE_JPEG || src->format == AV_PIX_FMT_YUVJ420P);
    const bool bt709 = (src->colorspace == AVCOL_SPC_BT709) || (src->colorspace == AVCOL_SPC_UNSPECIFIED && fh >= 720);

    if (src->format == AV_PIX_FMT_NV12 && converter_ && converter_->progNv12) {
        ensurePlaneTextures(gl, fw, fh, true);
        int cw = std::max(1, (fw + 1) / 2);
        int ch = std::max(1, (fh + 1) / 2);
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, yTex_);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, src->linesize[0]);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fw, fh, GL_RED, GL_UNSIGNED_BYTE, src->data[0]);

        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, uvTex_);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, src->linesize[1] / 2);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cw, ch, GL_RG, GL_UNSIGNED_BYTE, src->data[1]);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

        gl->glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
        gl->glViewport(0, 0, width_, height_);
        gl->glDisable(GL_BLEND);
        gl->glDisable(GL_DEPTH_TEST);
        gl->glUseProgram(converter_->progNv12);
        gl->glUniform1i(converter_->nv12LocY, 0);
        gl->glUniform1i(converter_->nv12LocUV, 1);
        gl->glUniform1i(converter_->nv12LocFullRange, fullRange ? 1 : 0);
        gl->glUniform1i(converter_->nv12LocBt709, bt709 ? 1 : 0);
        gl->glBindVertexArray(converter_->quadVao);
        gl->glDrawArrays(GL_TRIANGLES, 0, 6);
        gl->glBindVertexArray(0);
    } else if ((src->format == AV_PIX_FMT_YUV420P || src->format == AV_PIX_FMT_YUVJ420P) &&
               converter_ && converter_->progYuv420) {
        ensurePlaneTextures(gl, fw, fh, false);
        int cw = std::max(1, (fw + 1) / 2);
        int ch = std::max(1, (fh + 1) / 2);
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, yTex_);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, src->linesize[0]);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fw, fh, GL_RED, GL_UNSIGNED_BYTE, src->data[0]);

        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, uTex_);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, src->linesize[1]);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cw, ch, GL_RED, GL_UNSIGNED_BYTE, src->data[1]);

        gl->glActiveTexture(GL_TEXTURE2);
        gl->glBindTexture(GL_TEXTURE_2D, vTex_);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, src->linesize[2]);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cw, ch, GL_RED, GL_UNSIGNED_BYTE, src->data[2]);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

        gl->glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
        gl->glViewport(0, 0, width_, height_);
        gl->glDisable(GL_BLEND);
        gl->glDisable(GL_DEPTH_TEST);
        gl->glUseProgram(converter_->progYuv420);
        gl->glUniform1i(converter_->yuvLocY, 0);
        gl->glUniform1i(converter_->yuvLocU, 1);
        gl->glUniform1i(converter_->yuvLocV, 2);
        gl->glUniform1i(converter_->yuvLocFullRange, fullRange ? 1 : 0);
        gl->glUniform1i(converter_->yuvLocBt709, bt709 ? 1 : 0);
        gl->glBindVertexArray(converter_->quadVao);
        gl->glDrawArrays(GL_TRIANGLES, 0, 6);
        gl->glBindVertexArray(0);
    } else {
        if (!swsCtx_) {
            swsCtx_ = sws_getContext(
                fw, fh, static_cast<AVPixelFormat>(src->format),
                width_, height_, AV_PIX_FMT_RGBA,
                SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
            rgbaBuf_.resize((size_t)width_ * (size_t)height_ * 4u);
        }
        if (swsCtx_) {
            uint8_t* dstSlice[4] = {rgbaBuf_.data(), nullptr, nullptr, nullptr};
            int dstStride[4] = {width_ * 4, 0, 0, 0};
            sws_scale(swsCtx_, src->data, src->linesize, 0, fh, dstSlice, dstStride);
            gl->glBindTexture(GL_TEXTURE_2D, texId_);
            gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgbaBuf_.data());
        }
    }

    if (src == swFrame_) {
        av_frame_unref(swFrame_);
    }
}

bool VideoTexture::decodeNextFrame(QOpenGLFunctions_3_3_Core* gl, bool uploadToGl) {
    if (!fmtCtx_ || !codecCtx_) return false;

    for (int attempts = 0; attempts < 2; ++attempts) {
        while (true) {
            int ret = avcodec_receive_frame(codecCtx_, frame_);
            if (ret == 0) {
                if (uploadToGl) {
                    uploadAndConvertFrame(gl, frame_);
                }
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

void VideoTexture::updateIfNeeded(uint64_t frameSeq, double dt, QOpenGLFunctions_3_3_Core* gl) {
    if (!probed_ || lastVisibleSeq_ == frameSeq) return;
    lastVisibleSeq_ = frameSeq;
    idleSec_ = 0.0;

    if (!decoderOpen_) {
        ensureDecoderOpen(gl);
        return;
    }

    accumTime_ += std::clamp(dt, 0.0, 0.1);
    double frameDur = 1.0 / fps_;
    if (accumTime_ >= frameDur) {
        if (accumTime_ > frameDur * 4.0) accumTime_ = frameDur * 2.0;
        int maxSteps = isHwAccel_ ? 3 : 1;
        int steps = std::clamp((int)std::floor(accumTime_ / frameDur), 1, maxSteps);
        accumTime_ -= (double)steps * frameDur;
        for (int s = 0; s < steps; ++s) {
            decodeNextFrame(gl, s == (steps - 1));
        }
    }
}

void VideoTexture::tickIdle(uint64_t curFrameSeq, double dt, QOpenGLFunctions_3_3_Core* gl) {
    if (!decoderOpen_ || lastVisibleSeq_ == curFrameSeq) return;
    idleSec_ += dt;
    if (idleSec_ > 5.0) {
        releaseDecoder(gl);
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
    // Tileable 4-octave smooth value-noise FBM for util/noise & util/clouds_256
    auto hashGrid = [](int gx, int gy, int period, uint32_t seed) -> float {
        uint32_t x = (uint32_t)(((gx % period) + period) % period);
        uint32_t y = (uint32_t)(((gy % period) + period) % period);
        uint32_t h = x * 374761393u + y * 668265263u + seed * 1442695041u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return (float)(h & 0xFFFFu) / 65535.0f;
    };
    auto sampleTileNoise = [&](float u, float v, int period, uint32_t seed) -> float {
        float fx = u * period;
        float fy = v * period;
        int x0 = (int)std::floor(fx);
        int y0 = (int)std::floor(fy);
        float tx = fx - x0;
        float ty = fy - y0;
        float sx = tx * tx * (3.0f - 2.0f * tx);
        float sy = ty * ty * (3.0f - 2.0f * ty);
        float n00 = hashGrid(x0, y0, period, seed);
        float n10 = hashGrid(x0 + 1, y0, period, seed);
        float n01 = hashGrid(x0, y0 + 1, period, seed);
        float n11 = hashGrid(x0 + 1, y0 + 1, period, seed);
        float nx0 = n00 + (n10 - n00) * sx;
        float nx1 = n01 + (n11 - n01) * sx;
        return nx0 + (nx1 - nx0) * sy;
    };

    std::vector<uint8_t> data(size * size * 4);
    for (int y = 0; y < size; ++y) {
        float v = (y + 0.5f) / size;
        for (int x = 0; x < size; ++x) {
            float u = (x + 0.5f) / size;
            float fbm = 0.0f;
            float amp = 0.5f;
            float ampSum = 0.0f;
            int period = 4;
            for (int oct = 0; oct < 5; ++oct) {
                fbm += amp * sampleTileNoise(u, v, period, (uint32_t)(oct * 97 + 13));
                ampSum += amp;
                amp *= 0.5f;
                period *= 2;
            }
            uint8_t val = (uint8_t)std::clamp((fbm / ampSum) * 255.0f, 0.0f, 255.0f);
            int idx = (y * size + x) * 4;
            data[idx + 0] = val;
            data[idx + 1] = val;
            data[idx + 2] = val;
            data[idx + 3] = 255;
        }
    }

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
    videoConverter_.init(gl);
    texBlack_ = {createSolidTexture(gl, 0, 0, 0, 255), 1, 1, false};
    texWhite_ = {createSolidTexture(gl, 255, 255, 255, 255), 1, 1, false};
    texTransparent_ = {createSolidTexture(gl, 0, 0, 0, 0), 1, 1, false};
    texNoFlow_ = {createSolidTexture(gl, 128, 128, 0, 255), 1, 1, false};
    texNoise_ = {createNoiseTexture(gl, 256), 256, 256, false};
    texParticleGlow_ = {createParticleGlowTexture(gl, 64), 64, 64, false};
}

void TextureManager::shutdown(QOpenGLFunctions_3_3_Core* gl) {
    for (auto& v : videos_) v->close(gl);
    videos_.clear();
    videoByTexId_.clear();
    videoConverter_.shutdown(gl);
    for (auto& [k, t] : cache_) {
        if (!t.isVideo && t.id &&
            t.id != texBlack_.id && t.id != texWhite_.id &&
            t.id != texTransparent_.id && t.id != texNoFlow_.id &&
            t.id != texNoise_.id && t.id != texParticleGlow_.id) {
            gl->glDeleteTextures(1, &t.id);
        }
    }
    cache_.clear();
    if (texBlack_.id) gl->glDeleteTextures(1, &texBlack_.id);
    if (texWhite_.id) gl->glDeleteTextures(1, &texWhite_.id);
    if (texTransparent_.id) gl->glDeleteTextures(1, &texTransparent_.id);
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
                                    if ((mw > (uint32_t)fw || mh > (uint32_t)fh) && mw >= (uint32_t)fw && mh >= (uint32_t)fh &&
                                        uncompSz == expectedBytes && p + compSz <= raw.size()) {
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

TextureResource TextureManager::getOrLoad(QOpenGLFunctions_3_3_Core* gl, const std::string& name, bool isParticleFallback, bool transparentFallback) {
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
            if (vt->open(p, gl, &videoConverter_)) {
                TextureResource res{vt->textureId(), vt->width(), vt->height(), true};
                videoByTexId_[res.id] = vt.get();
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

    std::string lowerName = name;
    std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    if (lowerName.find("cloud") != std::string::npos || lowerName.find("noise") != std::string::npos) {
        cache_[name] = texNoise_;
        return texNoise_;
    }

    std::cerr << "[Texture] Fallback for missing texture: " << name << "\n";
    TextureResource fb = isParticleFallback ? texParticleGlow_ : (transparentFallback ? texTransparent_ : texWhite_);
    if (!transparentFallback) {
        cache_[name] = fb;
    }
    return fb;
}

void TextureManager::updateVideoIfNeeded(GLuint texId, uint64_t frameSeq, double dt, QOpenGLFunctions_3_3_Core* gl) {
    auto it = videoByTexId_.find(texId);
    if (it != videoByTexId_.end() && it->second) {
        it->second->updateIfNeeded(frameSeq, dt, gl);
    }
}

void TextureManager::releaseIdleVideos(uint64_t frameSeq, double dt, QOpenGLFunctions_3_3_Core* gl) {
    for (auto& v : videos_) {
        v->tickIdle(frameSeq, dt, gl);
    }
}

} // namespace we

#include "audio_fft.hpp"

#include <pulse/error.h>
#include <pulse/simple.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <iostream>
#include <vector>

namespace we {

namespace {

constexpr int kFftSize = 512;
constexpr double kPi = 3.14159265358979323846;

void fftRadix2(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * (float)kPi / (float)len;
        std::complex<float> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (size_t j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

template <size_t N>
struct BandLut {
    std::array<size_t, N> i0{};
    std::array<size_t, N> i1{};

    BandLut(size_t halfBins) {
        for (size_t b = 0; b < N; ++b) {
            float t0 = (float)b / (float)N;
            float t1 = (float)(b + 1) / (float)N;
            size_t start = std::min(halfBins - 1, (size_t)std::floor(std::pow((float)halfBins, t0)));
            size_t end = std::min(halfBins, std::max(start + 1, (size_t)std::ceil(std::pow((float)halfBins, t1))));
            i0[b] = start;
            i1[b] = end;
        }
    }
};

template <size_t N>
void computeBands(const std::vector<float>& mag, const BandLut<N>& lut, std::array<float, N>& dst) {
    for (size_t b = 0; b < N; ++b) {
        size_t start = lut.i0[b];
        size_t end = lut.i1[b];
        float sum = 0.0f;
        for (size_t i = start; i < end; ++i) sum += mag[i];
        float avg = sum / (float)(end - start);
        // Perceptual sqrt gain so normal music volumes reliably cross shader audiobounds (0.3..1.0)
        float scaled = std::clamp(std::sqrt(std::max(0.0f, avg)) * 2.4f, 0.0f, 1.5f);
        // Fast attack, smooth decay
        float alpha = (scaled > dst[b]) ? 0.65f : 0.28f;
        dst[b] = dst[b] * (1.0f - alpha) + scaled * alpha;
    }
}

template <size_t N>
bool decayToZero(std::array<float, N>& dst) {
    bool anyNonZero = false;
    for (size_t b = 0; b < N; ++b) {
        if (dst[b] > 1e-4f) {
            dst[b] *= 0.72f;
            anyNonZero = true;
        } else {
            dst[b] = 0.0f;
        }
    }
    return anyNonZero;
}

} // namespace

AudioCapture::~AudioCapture() {
    stop();
}

bool AudioCapture::start() {
    if (running_.exchange(true)) return true;
    thread_ = std::thread(&AudioCapture::captureLoop, this);
    return true;
}

void AudioCapture::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

AudioSpectrum AudioCapture::snapshot() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return current_;
}

void AudioCapture::captureLoop() {
    pa_sample_spec ss{};
    ss.format = PA_SAMPLE_FLOAT32LE;
    ss.channels = 2;
    ss.rate = 44100;

    pa_buffer_attr attr{};
    attr.maxlength = (uint32_t)-1;
    attr.fragsize = kFftSize * 2 * sizeof(float);

    int err = 0;
    pa_simple* s = pa_simple_new(
        nullptr,
        "we-scene-engine",
        PA_STREAM_RECORD,
        "@DEFAULT_MONITOR@",
        "Wallpaper Audio FFT",
        &ss,
        nullptr,
        &attr,
        &err);

    if (!s) {
        std::cerr << "[Audio] PulseAudio monitor unavailable (" << pa_strerror(err) << "), continuing without audio reactivity.\n";
        running_.store(false);
        return;
    }

    std::cout << "[Audio] Connected to @DEFAULT_MONITOR@ for real-time FFT spectrum\n";

    std::vector<float> interleaved(kFftSize * 2);
    std::vector<std::complex<float>> fftL(kFftSize), fftR(kFftSize);
    std::vector<float> magL(kFftSize / 2), magR(kFftSize / 2);
    std::vector<float> hann(kFftSize);
    for (int i = 0; i < kFftSize; ++i) {
        hann[i] = 0.5f * (1.0f - std::cos(2.0f * (float)kPi * i / (kFftSize - 1)));
    }

    AudioSpectrum local{};
    const BandLut<16> lut16(kFftSize / 2);
    const BandLut<32> lut32(kFftSize / 2);
    const BandLut<64> lut64(kFftSize / 2);
    bool wasSilent = true;

    while (running_.load()) {
        if (pa_simple_read(s, interleaved.data(), interleaved.size() * sizeof(float), &err) < 0) {
            break;
        }
        float peak = 0.0f;
        for (float v : interleaved) {
            float av = std::abs(v);
            if (av > peak) peak = av;
        }
        if (peak < 1e-6f) {
            if (wasSilent) continue;
            bool d = false;
            d |= decayToZero(local.left16);
            d |= decayToZero(local.right16);
            d |= decayToZero(local.left32);
            d |= decayToZero(local.right32);
            d |= decayToZero(local.left64);
            d |= decayToZero(local.right64);
            wasSilent = !d;
            {
                std::lock_guard<std::mutex> lock(mtx_);
                current_ = local;
            }
            continue;
        }
        wasSilent = false;

        for (int i = 0; i < kFftSize; ++i) {
            fftL[i] = {interleaved[i * 2 + 0] * hann[i], 0.0f};
            fftR[i] = {interleaved[i * 2 + 1] * hann[i], 0.0f};
        }
        fftRadix2(fftL);
        fftRadix2(fftR);

        for (int i = 0; i < kFftSize / 2; ++i) {
            magL[i] = std::abs(fftL[i]) / (kFftSize * 0.25f);
            magR[i] = std::abs(fftR[i]) / (kFftSize * 0.25f);
        }

        computeBands(magL, lut16, local.left16);
        computeBands(magR, lut16, local.right16);
        computeBands(magL, lut32, local.left32);
        computeBands(magR, lut32, local.right32);
        computeBands(magL, lut64, local.left64);
        computeBands(magR, lut64, local.right64);

        {
            std::lock_guard<std::mutex> lock(mtx_);
            current_ = local;
        }
    }

    pa_simple_free(s);
}

} // namespace we

#pragma once

#include <array>
#include <atomic>
#include <mutex>
#include <thread>

namespace we {

struct AudioSpectrum {
    std::array<float, 16> left16{};
    std::array<float, 16> right16{};
    std::array<float, 32> left32{};
    std::array<float, 32> right32{};
    std::array<float, 64> left64{};
    std::array<float, 64> right64{};
};

class AudioCapture {
public:
    AudioCapture() = default;
    ~AudioCapture();

    bool start();
    void stop();
    AudioSpectrum snapshot() const;

private:
    void captureLoop();

    std::atomic<bool> running_{false};
    std::thread thread_;
    mutable std::mutex mtx_;
    AudioSpectrum current_{};
};

} // namespace we

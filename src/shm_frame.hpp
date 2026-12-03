#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

namespace we {

inline constexpr uint32_t kWeShmMagic = 0x57455348u; // "WESH"
inline constexpr uint32_t kWeShmVersion = 1u;
inline constexpr uint32_t kWeShmSlotCount = 3u;
inline constexpr uint32_t kWeShmInvalidSlot = 0xFFFFFFFFu;

struct alignas(64) WeShmHeader {
    std::atomic<uint32_t> magic{0};
    uint32_t version = kWeShmVersion;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride = 0;
    uint32_t ownerPid = 0;
    uint64_t slotBytes = 0;
    std::atomic<uint64_t> writeSeq{0};
    std::atomic<uint32_t> publishedSlot{0};
    std::atomic<uint32_t> readingSlot{kWeShmInvalidSlot};
    std::atomic<uint64_t> consumerHeartbeatMs{0};
    uint8_t reserved[64]{};
};

static_assert(sizeof(WeShmHeader) == 128, "WeShmHeader must stay 128 bytes");

inline uint64_t shmMonotonicMs() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

inline uint64_t align64(uint64_t n) {
    return (n + 63ull) & ~63ull;
}

inline std::string shmNameFromDir(const std::string& dir) {
    std::string s = dir;
    while (s.size() > 1 && s.back() == '/') {
        s.pop_back();
    }
    size_t slash = s.find_last_of('/');
    std::string base = (slash == std::string::npos) ? s : s.substr(slash + 1);
    if (base.empty()) base = "default";
    std::string clean = "/we-shm-";
    for (unsigned char c : base) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
            clean.push_back((char)c);
        } else {
            clean.push_back('_');
        }
        if (clean.size() >= 120) break;
    }
    return clean;
}

} // namespace we

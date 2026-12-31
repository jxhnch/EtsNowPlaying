#include "osd.h"

#include <algorithm>
#include <mutex>

namespace ep {
namespace {

std::mutex g_mutex;
VolumeOsd g_osd;
bool g_visible = false;

constexpr uint32_t kFadeMs = 300;

}  // namespace

void OsdShowVolume(const std::string& label, int level, int direction, bool failed, uint64_t nowMs) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_osd.kind = VolumeOsd::Kind::Volume;
    g_osd.pending = false;
    g_osd.label = label;
    g_osd.level = level < 0 ? -1 : std::min(level, 100);
    g_osd.direction = direction > 0 ? 1 : (direction < 0 ? -1 : 0);
    g_osd.failed = failed;
    g_osd.shownAtMs = nowMs;
    g_visible = true;
}

void OsdShowSource(const std::string& label, bool failed, uint64_t nowMs, bool pending) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_osd.kind = VolumeOsd::Kind::Source;
    g_osd.label = label;
    g_osd.level = -1;
    g_osd.direction = 0;
    g_osd.failed = failed;
    g_osd.pending = pending && !failed;
    g_osd.shownAtMs = nowMs;
    g_visible = true;
}

float OsdGetVolume(uint64_t nowMs, uint32_t durationMs, VolumeOsd& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_visible || durationMs == 0) return 0.0f;
    const uint64_t age = nowMs >= g_osd.shownAtMs ? nowMs - g_osd.shownAtMs : 0;
    if (age >= durationMs) {
        g_visible = false;
        return 0.0f;
    }
    out = g_osd;
    const uint32_t fade = std::min(kFadeMs, durationMs / 2);
    const uint64_t left = durationMs - age;
    return left >= fade ? 1.0f : static_cast<float>(left) / static_cast<float>(fade);
}

void OsdClear() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_visible = false;
}

}  // namespace ep

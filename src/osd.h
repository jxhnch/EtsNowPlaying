#pragma once

#include <cstdint>
#include <string>

namespace ep {

// A short-lived indicator on the cabin screen: the volume, or the source the gamepad just switched to. Set by the
// gamepad thread, read by the renderer.
struct VolumeOsd {
    enum class Kind { Volume, Source };
    Kind kind = Kind::Volume;
    std::string label;    // "SPOTIFY", "RADIO", ... (UTF-8)
    int level = -1;       // 0..100, -1 = not known (the game's radio does not tell its volume)
    int direction = 0;    // +1 louder, -1 quieter
    bool failed = false;  // the volume could not be changed (no audio session, no source)
    bool pending = false; // source switch: the player is still starting
    uint64_t shownAtMs = 0;
};

void OsdShowVolume(const std::string& label, int level, int direction, bool failed, uint64_t nowMs);
// "Switched to <label>" (or "<label> not available" when `failed`). `pending`: "Starting <label>" (being launched).
void OsdShowSource(const std::string& label, bool failed, uint64_t nowMs, bool pending = false);
// Fills `out` and returns its opacity 0..1 (it fades out at the end), or 0 when nothing is shown.
float OsdGetVolume(uint64_t nowMs, uint32_t durationMs, VolumeOsd& out);
void OsdClear();

}  // namespace ep

#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace ep {

// Turns "press this game control once" requests into button events for an SCS input device.
//
// The game asks the device for events on its main thread, once per frame, repeatedly until there are none left. A press
// and its release in the same frame would be lost, so a press is held for at least `kMinFrames` frames and `kMinMs`
// milliseconds and released in a later frame. Requests come from another thread (the gamepad poller): they are atomic
// counters, capped, and dropped when the game did not pick them up in time (device inactive, game paused, ...), so that
// old commands never fire later as a burst.
enum class RadioControl : int { Next = 0, Previous, VolumeUp, VolumeDown, Toggle, Count };
constexpr int kRadioControlCount = static_cast<int>(RadioControl::Count);
// Names of the game mixes ("semantical.<name>?0" in controls.sii), in the order of RadioControl.
const char* RadioControlMix(RadioControl c);

struct PulseEvent {
    int input = -1;
    bool pressed = false;
};

class SemanticPulser {
public:
    static constexpr uint32_t kMinFrames = 2;
    static constexpr uint64_t kMinMs = 40;
    static constexpr uint64_t kMaxAgeMs = 1000;  // a request not picked up within this time is dropped
    static constexpr int kMaxQueued = 3;

    // Any thread.
    void Request(RadioControl c, uint64_t nowMs);
    // Game thread: one call per SCS input callback. Returns false when there is no further event in this frame.
    bool Next(uint64_t nowMs, bool firstInFrame, bool firstAfterActivation, PulseEvent& out);
    // Game thread: forget all requests and presses (device registered again, shutdown).
    void Clear();

    bool Pressed(RadioControl c) const { return slots_[static_cast<int>(c)].pressed; }

private:
    void BeginFrame(uint64_t nowMs, bool afterActivation);

    struct Slot {
        bool pressed = false;
        uint64_t pressedAtMs = 0;
        uint32_t pressedFrames = 0;
    };
    std::array<std::atomic<int>, kRadioControlCount> queued_{};
    std::array<std::atomic<uint64_t>, kRadioControlCount> lastRequestMs_{};
    std::array<Slot, kRadioControlCount> slots_{};
    std::array<PulseEvent, kRadioControlCount * 2> frameEvents_{};
    int frameCount_ = 0;
    int frameRead_ = 0;
};

}  // namespace ep

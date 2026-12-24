#include "semantic_pulse.h"

namespace ep {

const char* RadioControlMix(RadioControl c) {
    switch (c) {
        case RadioControl::Next: return "radionext";
        case RadioControl::Previous: return "radioprev";
        case RadioControl::VolumeUp: return "radioup";
        case RadioControl::VolumeDown: return "radiodown";
        case RadioControl::Toggle: return "radiotoggle";
        default: return "";
    }
}

void SemanticPulser::Request(RadioControl c, uint64_t nowMs) {
    const int i = static_cast<int>(c);
    if (i < 0 || i >= kRadioControlCount) return;
    lastRequestMs_[i].store(nowMs);
    int q = queued_[i].load();
    while (q < kMaxQueued && !queued_[i].compare_exchange_weak(q, q + 1)) {
    }
}

void SemanticPulser::BeginFrame(uint64_t nowMs, bool afterActivation) {
    frameCount_ = 0;
    frameRead_ = 0;
    for (int i = 0; i < kRadioControlCount; ++i) {
        Slot& s = slots_[i];
        if (s.pressed) {
            if (afterActivation || (s.pressedFrames >= kMinFrames && nowMs - s.pressedAtMs >= kMinMs)) {
                s.pressed = false;
                frameEvents_[frameCount_++] = PulseEvent{i, false};
            } else {
                ++s.pressedFrames;
            }
            continue;  // a release and the next press never share a frame
        }
        if (queued_[i].load() <= 0) continue;
        if (nowMs - lastRequestMs_[i].load() > kMaxAgeMs) {
            queued_[i].store(0);  // nobody picked it up in time: never fire it late
            continue;
        }
        queued_[i].fetch_sub(1);
        s.pressed = true;
        s.pressedAtMs = nowMs;
        s.pressedFrames = 1;
        frameEvents_[frameCount_++] = PulseEvent{i, true};
    }
}

bool SemanticPulser::Next(uint64_t nowMs, bool firstInFrame, bool firstAfterActivation, PulseEvent& out) {
    if (firstInFrame || firstAfterActivation) BeginFrame(nowMs, firstAfterActivation);
    if (frameRead_ >= frameCount_) return false;
    out = frameEvents_[frameRead_++];
    return true;
}

void SemanticPulser::Clear() {
    for (int i = 0; i < kRadioControlCount; ++i) {
        queued_[i].store(0);
        slots_[i] = Slot{};
    }
    frameCount_ = 0;
    frameRead_ = 0;
}

}  // namespace ep

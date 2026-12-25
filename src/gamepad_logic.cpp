#include "gamepad_logic.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ep {

const char* PadActionName(PadAction a) {
    switch (a) {
        case PadAction::VolumeUp: return "volume_up";
        case PadAction::VolumeDown: return "volume_down";
        case PadAction::Previous: return "previous";
        case PadAction::Next: return "next";
        case PadAction::PlayPause: return "play_pause";
        case PadAction::SwitchSource: return "switch_source";
        default: return "none";
    }
}

int PadActionIndex(PadAction a) {
    for (int i = 0; i < kPadActionCount; ++i)
        if (kPadActions[i] == a) return i;
    return -1;
}

namespace {

struct ButtonName {
    const char* name;
    uint16_t bit;
};

constexpr ButtonName kNames[] = {
    {"a", pad::kA},
    {"b", pad::kB},
    {"x", pad::kX},
    {"y", pad::kY},
    {"lb", pad::kLeftShoulder},
    {"rb", pad::kRightShoulder},
    {"back", pad::kBack},
    {"start", pad::kStart},
    {"ls", pad::kLeftThumb},
    {"rs", pad::kRightThumb},
    {"dpad_up", pad::kDpadUp},
    {"dpad_down", pad::kDpadDown},
    {"dpad_left", pad::kDpadLeft},
    {"dpad_right", pad::kDpadRight},
};

// Accepted spellings besides the ones above.
constexpr ButtonName kAliases[] = {
    {"view", pad::kBack},
    {"menu", pad::kStart},
    {"l1", pad::kLeftShoulder},
    {"r1", pad::kRightShoulder},
    {"l3", pad::kLeftThumb},
    {"r3", pad::kRightThumb},
};

struct StickName {
    const char* name;
    PadStick stick;
    PadDir dir;
};

constexpr StickName kStickNames[] = {
    {"ls_up", PadStick::Left, PadDir::Up},     {"ls_down", PadStick::Left, PadDir::Down},
    {"ls_left", PadStick::Left, PadDir::Left}, {"ls_right", PadStick::Left, PadDir::Right},
    {"rs_up", PadStick::Right, PadDir::Up},    {"rs_down", PadStick::Right, PadDir::Down},
    {"rs_left", PadStick::Right, PadDir::Left}, {"rs_right", PadStick::Right, PadDir::Right},
};

std::string Clean(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isspace(c)) continue;
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string Upper(const char* s) {
    std::string out;
    for (const char* p = s; *p; ++p) out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(*p))));
    return out;
}

bool IsVolume(PadAction a) { return a == PadAction::VolumeUp || a == PadAction::VolumeDown; }

int StickIndex(PadStick s) { return s == PadStick::Left ? 0 : 1; }

}  // namespace

uint16_t ParsePadButtons(const std::string& text) {
    const std::string s = Clean(text);
    if (s.empty()) return 0;
    uint16_t mask = 0;
    size_t start = 0;
    while (start <= s.size()) {
        size_t end = s.find('+', start);
        if (end == std::string::npos) end = s.size();
        const std::string part = s.substr(start, end - start);
        uint16_t bit = 0;
        for (const ButtonName& b : kNames)
            if (part == b.name) bit = b.bit;
        for (const ButtonName& b : kAliases)
            if (part == b.name) bit = b.bit;
        if (!bit) return 0;  // one unknown name makes the whole setting invalid
        mask |= bit;
        start = end + 1;
    }
    return mask;
}

std::string PadButtonsName(uint16_t mask) {
    std::string out;
    for (const ButtonName& b : kNames) {
        if (!(mask & b.bit)) continue;
        if (!out.empty()) out += "+";
        out += Upper(b.name);
    }
    return out;
}

bool ParsePadControl(const std::string& text, PadControl& out) {
    out = PadControl{};
    const std::string s = Clean(text);
    if (s.empty() || s.find('+') != std::string::npos) return false;  // one control per action
    for (const StickName& n : kStickNames) {
        if (s == n.name) {
            out.stick = n.stick;
            out.dir = n.dir;
            return true;
        }
    }
    out.button = ParsePadButtons(s);
    return out.button != 0;
}

std::string PadControlName(const PadControl& c) {
    if (c.IsButton()) return PadButtonsName(c.button);
    for (const StickName& n : kStickNames)
        if (c.stick == n.stick && c.dir == n.dir) return Upper(n.name);
    return "";
}

bool PadConfig::Any() const {
    for (const PadControl& c : bind)
        if (c.Valid()) return true;
    return false;
}

PadAction PadConfig::TapAction() const {
    if (!modifier) return PadAction::None;
    for (int i = 0; i < kPadActionCount; ++i)
        if (bind[i].IsButton() && bind[i].button == modifier) return kPadActions[i];
    return PadAction::None;
}

void PadConfig::Sanitize() {
    if (!std::isfinite(activate)) activate = 0.65f;
    if (!std::isfinite(release)) release = 0.25f;
    activate = std::clamp(activate, 0.10f, 0.98f);
    release = std::clamp(release, 0.02f, 0.95f);
    if (release >= activate) release = activate * 0.5f;
    repeatDelayMs = std::clamp<uint32_t>(repeatDelayMs, 50, 5000);
    repeatIntervalMs = std::clamp<uint32_t>(repeatIntervalMs, 30, 5000);
    tapMs = std::clamp<uint32_t>(tapMs, 100, 2000);
}

PadConfig ParsePadBindings(const PadBindingText& text, std::vector<std::string>* problems) {
    PadConfig cfg;
    auto note = [problems](const std::string& msg) {
        if (problems) problems->push_back(msg);
    };
    if (!Clean(text.modifier).empty()) {
        cfg.modifier = ParsePadButtons(text.modifier);
        if (!cfg.modifier) {
            note("unknown modifier '" + text.modifier + "': gamepad control is off");
            return cfg;  // without its modifier every action would fire on its own
        }
    }
    for (int i = 0; i < kPadActionCount; ++i) {
        const std::string& t = text.action[i];
        const std::string name = PadActionName(kPadActions[i]);
        if (Clean(t).empty()) continue;
        PadControl c;
        if (!ParsePadControl(t, c)) {
            note("unknown " + name + " '" + t + "': left out");
            continue;
        }
        if (c.IsButton() && (c.button & cfg.modifier) && c.button != cfg.modifier) {
            note(name + "=" + PadControlName(c) + " is part of the modifier " + PadButtonsName(cfg.modifier) + ": left out");
            continue;
        }
        bool taken = false;
        for (int j = 0; j < i && !taken; ++j) {
            if (cfg.bind[j].Valid() && cfg.bind[j] == c) {
                note(name + "=" + PadControlName(c) + " is already used by " + PadActionName(kPadActions[j]) + ": left out");
                taken = true;
            }
        }
        if (!taken) cfg.bind[i] = c;
    }
    return cfg;
}

std::string PadBindingsSummary(const PadConfig& cfg) {
    std::string out = "modifier=" + (cfg.modifier ? PadButtonsName(cfg.modifier) : std::string("none"));
    for (int i = 0; i < kPadActionCount; ++i) {
        const PadControl& c = cfg.bind[i];
        out += std::string(" ") + PadActionName(kPadActions[i]) + "=";
        if (!c.Valid()) {
            out += "-";
            continue;
        }
        out += PadControlName(c);
        if (c.IsButton() && cfg.modifier && c.button == cfg.modifier) out += "(tap)";
    }
    return out;
}

float NormalizeThumb(int16_t raw) {
    const float v = raw < 0 ? raw / 32768.0f : raw / 32767.0f;
    return std::clamp(v, -1.0f, 1.0f);
}

PadLogic::PadLogic(const PadConfig& cfg) { SetConfig(cfg); }

void PadLogic::SetConfig(const PadConfig& cfg) {
    cfg_ = cfg;
    cfg_.Sanitize();
    tapAction_ = cfg_.TapAction();
    Reset();
}

void PadLogic::Reset() {
    fresh_ = true;
    blocked_ = 0;
    StopCombo();
    modifierDown_ = false;
    tapCandidate_ = false;
    modifierDownMs_ = 0;
}

PadDir PadLogic::Latched(PadStick stick) const {
    return stick == PadStick::None ? PadDir::None : sticks_[StickIndex(stick)].latched;
}

PadDir PadLogic::DominantDir(float x, float y, float threshold) const {
    const float ax = std::fabs(x), ay = std::fabs(y);
    if (std::max(ax, ay) < threshold) return PadDir::None;
    if (ax > ay) return x > 0 ? PadDir::Right : PadDir::Left;
    if (ay > ax) return y > 0 ? PadDir::Up : PadDir::Down;
    return PadDir::None;  // exactly diagonal: ambiguous, wait for one axis to win
}

void PadLogic::Fire(int index, uint64_t now, std::vector<PadAction>& out) {
    out.push_back(kPadActions[index]);
    held_[index] = true;
    nextRepeatMs_[index] = now + cfg_.repeatDelayMs;
}

// Volume repeats while its control stays held. Track skipping and play/pause never repeat.
void PadLogic::Repeat(int index, uint64_t now, std::vector<PadAction>& out) {
    if (!IsVolume(kPadActions[index]) || now < nextRepeatMs_[index]) return;
    out.push_back(kPadActions[index]);
    nextRepeatMs_[index] += cfg_.repeatIntervalMs;
    if (nextRepeatMs_[index] <= now) nextRepeatMs_[index] = now + cfg_.repeatIntervalMs;  // a stalled poll does not burst
}

// Whatever is already pushed when a combo starts does not count until it was let go.
void PadLogic::StartCombo(const PadSample& s) {
    blocked_ = static_cast<uint16_t>(s.buttons & ~cfg_.modifier);
    const float pos[2][2] = {{s.lx, s.ly}, {s.rx, s.ry}};
    for (int k = 0; k < 2; ++k) {
        const float x = std::isfinite(pos[k][0]) ? std::clamp(pos[k][0], -1.0f, 1.0f) : 0.0f;
        const float y = std::isfinite(pos[k][1]) ? std::clamp(pos[k][1], -1.0f, 1.0f) : 0.0f;
        sticks_[k].armed = std::max(std::fabs(x), std::fabs(y)) < cfg_.release;
        sticks_[k].latched = PadDir::None;
    }
    for (bool& h : held_) h = false;
}

void PadLogic::StopCombo() {
    for (StickState& k : sticks_) k = StickState{};
    for (bool& h : held_) h = false;
}

std::vector<PadAction> PadLogic::Update(const PadSample& s) {
    std::vector<PadAction> out;
    if (!(s.connected && s.allowed && cfg_.Any())) {
        Reset();
        return out;
    }
    const bool hasModifier = cfg_.modifier != 0;
    const bool modifierNow = hasModifier && (s.buttons & cfg_.modifier) == cfg_.modifier;

    if (fresh_) {
        // First usable poll after a reset (start, focus back, controller back): only remember what is held.
        // A modifier held from before still works for combos (each control has to be pushed anew), but its release is
        // no tap.
        fresh_ = false;
        lastButtons_ = s.buttons;
        modifierDown_ = modifierNow;
        tapCandidate_ = false;
        if (!hasModifier || modifierNow) StartCombo(s);
        else blocked_ = static_cast<uint16_t>(s.buttons & ~cfg_.modifier);
        return out;
    }
    // Another button pressed while the modifier is down (for the game or for the plugin): the release is no tap.
    if (modifierDown_ && (s.buttons & ~lastButtons_ & ~cfg_.modifier)) tapCandidate_ = false;
    lastButtons_ = s.buttons;
    blocked_ &= s.buttons;  // a released button counts again

    if (hasModifier) {
        if (modifierNow && !modifierDown_) {
            modifierDown_ = true;
            tapCandidate_ = true;
            modifierDownMs_ = s.timeMs;
            StartCombo(s);
        } else if (!modifierNow && modifierDown_) {
            const bool tap = tapCandidate_ && s.timeMs - modifierDownMs_ < cfg_.tapMs;
            modifierDown_ = false;
            tapCandidate_ = false;
            StopCombo();
            if (tap && tapAction_ != PadAction::None) out.push_back(tapAction_);
            return out;
        }
        if (!modifierDown_) return out;
    }

    for (int i = 0; i < kPadActionCount; ++i) {
        const PadControl& c = cfg_.bind[i];
        if (!c.IsButton() || (hasModifier && c.button == cfg_.modifier)) continue;  // the tap is handled above
        const bool pressed = (s.buttons & c.button) && !(blocked_ & c.button);
        if (pressed && !held_[i]) Fire(i, s.timeMs, out);
        else if (pressed) Repeat(i, s.timeMs, out);
        held_[i] = pressed;
    }

    const float pos[2][2] = {{s.lx, s.ly}, {s.rx, s.ry}};
    const PadStick names[2] = {PadStick::Left, PadStick::Right};
    for (int k = 0; k < 2; ++k) {
        const float x = std::isfinite(pos[k][0]) ? std::clamp(pos[k][0], -1.0f, 1.0f) : 0.0f;
        const float y = std::isfinite(pos[k][1]) ? std::clamp(pos[k][1], -1.0f, 1.0f) : 0.0f;
        const float magnitude = std::max(std::fabs(x), std::fabs(y));
        StickState& st = sticks_[k];
        auto indexFor = [&](PadDir d) {
            for (int i = 0; i < kPadActionCount; ++i)
                if (cfg_.bind[i].stick == names[k] && cfg_.bind[i].dir == d) return i;
            return -1;
        };
        if (!st.armed) {
            if (magnitude < cfg_.release) st.armed = true;
            continue;
        }
        if (st.latched == PadDir::None) {
            const PadDir d = DominantDir(x, y, cfg_.activate);
            if (d == PadDir::None) continue;
            st.latched = d;  // also for a direction without an action (steering): a turn to another side is no push
            const int i = indexFor(d);
            if (i >= 0) Fire(i, s.timeMs, out);
            continue;
        }
        const int i = indexFor(st.latched);
        if (magnitude < cfg_.release) {
            st.latched = PadDir::None;  // back in the middle: the next push is a new command
            if (i >= 0) held_[i] = false;
            continue;
        }
        if (i >= 0 && DominantDir(x, y, cfg_.release) == st.latched) Repeat(i, s.timeMs, out);
    }

    if (!out.empty()) tapCandidate_ = false;  // a used modifier is no tap any more
    return out;
}

}  // namespace ep

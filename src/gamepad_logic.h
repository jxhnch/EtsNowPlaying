#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ep {

// Gamepad media control, independent of XInput and of the game so that it can be tested on its own.
//
// Every action has its own control in EtsNowPlaying.ini: a button (X, DPAD_UP, ...) or a stick direction (RS_UP,
// LS_LEFT, ...). Nothing is assigned by default. An optional modifier (one button or several, LB+RB) has to be held for
// the actions; an action assigned to the modifier itself reacts to a short tap of it.
//
//   suggested:  modifier=RB  play_pause=RB (tap)  volume_up/down=LS_UP/LS_DOWN  previous/next=RS_LEFT/RS_RIGHT
//   also:       modifier=LB  play_pause=X         volume_up/down=RS_UP/RS_DOWN  previous/next=RS_LEFT/RS_RIGHT
//
// A stick direction is taken when the dominant axis passes `activate`, and it is only let go when the whole stick is
// back under `release`. Only the dominant axis counts, so a diagonal push never fires two commands. Volume repeats while
// its control is held; the other actions fire once per push. A combo has to be started fresh: a control that is already
// pushed when the modifier goes down (or when the game window comes to the front) does nothing until it was let go once.
//
// switch_source switches between the music app and the game's radio (see source_switch.h); like the other actions it
// is off until it has a control.

enum class PadAction { None, VolumeUp, VolumeDown, Previous, Next, PlayPause, SwitchSource };
const char* PadActionName(PadAction a);

// The actions that can be assigned, in the order of the settings (and of PadConfig::bind).
constexpr int kPadActionCount = 6;
constexpr PadAction kPadActions[kPadActionCount] = {PadAction::PlayPause, PadAction::VolumeUp, PadAction::VolumeDown,
                                                    PadAction::Previous,  PadAction::Next,     PadAction::SwitchSource};
int PadActionIndex(PadAction a);  // -1 for None

// XInput button bits (same values as XINPUT_GAMEPAD_*), so this header does not need <xinput.h>.
namespace pad {
constexpr uint16_t kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004, kDpadRight = 0x0008;
constexpr uint16_t kStart = 0x0010, kBack = 0x0020, kLeftThumb = 0x0040, kRightThumb = 0x0080;
constexpr uint16_t kLeftShoulder = 0x0100, kRightShoulder = 0x0200;
constexpr uint16_t kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
}  // namespace pad

enum class PadDir { None, Up, Down, Left, Right };
enum class PadStick { None, Left, Right };

// One button, or one direction of one stick.
struct PadControl {
    uint16_t button = 0;
    PadStick stick = PadStick::None;
    PadDir dir = PadDir::None;

    bool IsButton() const { return button != 0; }
    bool IsStick() const { return stick != PadStick::None && dir != PadDir::None; }
    bool Valid() const { return IsButton() || IsStick(); }
    bool operator==(const PadControl& o) const { return button == o.button && stick == o.stick && dir == o.dir; }
};

// "LB", "rb", "X", "start", "dpad_up", ... -> button bit, 0 if unknown. Several buttons: "LB+RB".
uint16_t ParsePadButtons(const std::string& text);
std::string PadButtonsName(uint16_t mask);
// One button or one stick direction ("RS_UP", "ls_left", ...). False if empty or unknown.
bool ParsePadControl(const std::string& text, PadControl& out);
std::string PadControlName(const PadControl& c);  // "" for an invalid control

struct PadConfig {
    uint16_t modifier = 0;               // 0 = no modifier: the controls act on their own
    PadControl bind[kPadActionCount];    // by PadActionIndex; invalid = not assigned
    float activate = 0.65f;              // 0..1 of the full stick travel
    float release = 0.25f;               // must be below `activate`
    uint32_t repeatDelayMs = 400;
    uint32_t repeatIntervalMs = 150;
    uint32_t tapMs = 500;                // a tap of the modifier is shorter than this

    // At least one action assigned: otherwise the gamepad control is off and the controller is not read.
    bool Any() const;
    // The action assigned to a tap of the modifier, None if there is none.
    PadAction TapAction() const;
    // Clamps the values into a usable range (release < activate, intervals not zero, ...).
    void Sanitize();
};

// The settings as written in the INI.
struct PadBindingText {
    std::string modifier;
    std::string action[kPadActionCount];  // by PadActionIndex
};

// Turns the settings into a config. Unknown names and conflicting assignments are left out and described in
// `problems`; an unknown modifier switches the whole control off (the actions must not fire without it).
PadConfig ParsePadBindings(const PadBindingText& text, std::vector<std::string>* problems = nullptr);
// "modifier=RB play_pause=RB(tap) volume_up=LS_UP ...", for the log.
std::string PadBindingsSummary(const PadConfig& cfg);

struct PadSample {
    uint64_t timeMs = 0;
    bool connected = false;
    bool allowed = true;  // false: the game window is not in front / the game is paused
    uint16_t buttons = 0;
    float lx = 0, ly = 0;  // left stick, -1..1, +y = up
    float rx = 0, ry = 0;  // right stick
};

// The stick reading -1..1 for a raw XInput value (-32768..32767).
float NormalizeThumb(int16_t raw);

class PadLogic {
public:
    explicit PadLogic(const PadConfig& cfg = PadConfig{});
    void SetConfig(const PadConfig& cfg);
    const PadConfig& Config() const { return cfg_; }

    // Feeds one poll and returns the actions it causes (usually none, at most a couple).
    std::vector<PadAction> Update(const PadSample& s);
    // Forgets everything (disconnect, focus loss, shutdown). The next combo has to start fresh.
    void Reset();

    PadDir Latched(PadStick stick) const;
    bool ComboActive() const { return modifierDown_; }

private:
    struct StickState {
        bool armed = false;  // the stick was centered since the combo started
        PadDir latched = PadDir::None;
    };

    PadDir DominantDir(float x, float y, float threshold) const;
    void Fire(int index, uint64_t now, std::vector<PadAction>& out);
    void Repeat(int index, uint64_t now, std::vector<PadAction>& out);
    void StartCombo(const PadSample& s);
    void StopCombo();

    PadConfig cfg_;
    PadAction tapAction_ = PadAction::None;
    bool fresh_ = true;               // the next usable poll only takes a snapshot of what is held
    uint16_t blocked_ = 0;            // buttons held before the combo started: ignored until released
    uint16_t lastButtons_ = 0;        // the buttons of the previous usable poll
    StickState sticks_[2];            // left, right
    bool held_[kPadActionCount] = {};
    uint64_t nextRepeatMs_[kPadActionCount] = {};
    bool modifierDown_ = false;
    bool tapCandidate_ = false;       // the modifier went down while usable and nothing fired since
    uint64_t modifierDownMs_ = 0;
};

}  // namespace ep

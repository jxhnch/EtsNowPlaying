#include "gamepad_logic.h"
#include "test.h"

#include <limits>

using namespace ep;

namespace {

constexpr uint16_t LB = pad::kLeftShoulder, RB = pad::kRightShoulder, X = pad::kX;

PadBindingText Text(const char* modifier, const char* play, const char* up, const char* down, const char* prev, const char* next) {
    PadBindingText t;
    t.modifier = modifier;
    t.action[PadActionIndex(PadAction::PlayPause)] = play;
    t.action[PadActionIndex(PadAction::VolumeUp)] = up;
    t.action[PadActionIndex(PadAction::VolumeDown)] = down;
    t.action[PadActionIndex(PadAction::Previous)] = prev;
    t.action[PadActionIndex(PadAction::Next)] = next;
    return t;
}

// The first layout: LB + right stick, LB + X. Most tests below use it.
PadConfig LbScheme() { return ParsePadBindings(Text("LB", "X", "RS_UP", "RS_DOWN", "RS_LEFT", "RS_RIGHT")); }
// The layout suggested in docs/GAMEPAD.md: tap RB, RB + left stick up/down, RB + right stick left/right.
PadConfig RbScheme() { return ParsePadBindings(Text("RB", "RB", "LS_UP", "LS_DOWN", "RS_LEFT", "RS_RIGHT")); }

// Feeds polls at 60 Hz and collects every action.
struct Pad {
    PadLogic logic;
    uint64_t now = 1000;
    std::vector<PadAction> actions;

    explicit Pad(PadConfig cfg = LbScheme()) : logic(cfg) {}

    // Right stick (rx, ry), as in the first layout.
    std::vector<PadAction> Poll(uint16_t buttons, float rx = 0, float ry = 0, bool connected = true, bool allowed = true) {
        return Poll4(buttons, 0, 0, rx, ry, connected, allowed);
    }
    std::vector<PadAction> Poll4(uint16_t buttons, float lx, float ly, float rx, float ry, bool connected = true, bool allowed = true) {
        PadSample s;
        s.timeMs = now;
        s.connected = connected;
        s.allowed = allowed;
        s.buttons = buttons;
        s.lx = lx;
        s.ly = ly;
        s.rx = rx;
        s.ry = ry;
        auto out = logic.Update(s);
        actions.insert(actions.end(), out.begin(), out.end());
        now += 16;
        return out;
    }
    // Keeps the same input for `ms` milliseconds.
    void Hold(uint64_t ms, uint16_t buttons, float rx = 0, float ry = 0, bool connected = true, bool allowed = true) {
        const uint64_t end = now + ms;
        while (now < end) Poll(buttons, rx, ry, connected, allowed);
    }
    void Hold4(uint64_t ms, uint16_t buttons, float lx, float ly, float rx = 0, float ry = 0, bool allowed = true) {
        const uint64_t end = now + ms;
        while (now < end) Poll4(buttons, lx, ly, rx, ry, true, allowed);
    }
    int Count(PadAction a) const {
        int n = 0;
        for (PadAction x : actions) n += x == a;
        return n;
    }
};

bool Has(const std::vector<std::string>& problems, const std::string& part) {
    for (const std::string& p : problems)
        if (p.find(part) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST(parse_buttons) {
    CHECK_EQ(ParsePadButtons("LB"), LB);
    CHECK_EQ(ParsePadButtons(" lb "), LB);
    CHECK_EQ(ParsePadButtons("X"), X);
    CHECK_EQ(ParsePadButtons("LB+RB"), static_cast<uint16_t>(LB | pad::kRightShoulder));
    CHECK_EQ(ParsePadButtons("view"), pad::kBack);
    CHECK_EQ(ParsePadButtons("dpad_up"), pad::kDpadUp);
    CHECK_EQ(ParsePadButtons(""), 0);
    CHECK_EQ(ParsePadButtons("LT"), 0);       // triggers are axes, not buttons
    CHECK_EQ(ParsePadButtons("LB+bogus"), 0);  // one bad name invalidates the setting
    CHECK_EQ(ParsePadButtons("LB+"), 0);
    CHECK_EQ(PadButtonsName(LB | pad::kRightShoulder), std::string("LB+RB"));
}

TEST(config_sanitize) {
    PadConfig c;
    c.activate = 0.2f;
    c.release = 0.5f;  // above activate: would never let go
    c.repeatIntervalMs = 0;
    c.tapMs = 0;
    c.Sanitize();
    CHECK(c.release < c.activate);
    CHECK(c.repeatIntervalMs >= 30);
    CHECK(c.tapMs >= 100);
    CHECK_EQ(c.modifier, 0);  // no modifier and nothing assigned stay that way
    CHECK(!c.Any());
}

TEST(normalize_thumb) {
    CHECK_EQ(NormalizeThumb(0), 0.0f);
    CHECK_EQ(NormalizeThumb(32767), 1.0f);
    CHECK_EQ(NormalizeThumb(-32768), -1.0f);
    CHECK(NormalizeThumb(16384) > 0.49f && NormalizeThumb(16384) < 0.51f);
}

TEST(no_modifier_no_actions) {
    Pad p;
    p.Hold(500, 0, 1.0f, 0);   // stick right without LB: camera, not a track skip
    p.Hold(500, 0, 0, 1.0f);
    p.Hold(100, X);            // X alone: the game's own X action
    CHECK(p.actions.empty());
}

TEST(next_fires_once_per_push) {
    Pad p;
    p.Hold(100, LB);
    p.Hold(2000, LB, 1.0f, 0);  // held for two seconds: still only one skip
    CHECK_EQ(p.Count(PadAction::Next), 1);
    p.Hold(100, LB, 0, 0);
    p.Hold(100, LB, 1.0f, 0);
    CHECK_EQ(p.Count(PadAction::Next), 2);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(2));
}

TEST(previous_fires_once) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(1000, LB, -0.9f, 0);
    CHECK_EQ(p.Count(PadAction::Previous), 1);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(1));
}

TEST(threshold_and_hysteresis) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(300, LB, 0.60f, 0);  // below 65 %: nothing
    CHECK(p.actions.empty());
    p.Hold(50, LB, 0.70f, 0);
    CHECK_EQ(p.Count(PadAction::Next), 1);
    // Wobbling between 30 % and 70 % never goes under the 25 % release: no second skip.
    for (int i = 0; i < 20; ++i) {
        p.Poll(LB, 0.30f, 0);
        p.Poll(LB, 0.70f, 0);
    }
    CHECK_EQ(p.Count(PadAction::Next), 1);
    p.Poll(LB, 0.20f, 0);  // released
    p.Poll(LB, 0.70f, 0);
    CHECK_EQ(p.Count(PadAction::Next), 2);
}

TEST(volume_repeat_timing) {
    Pad p;
    p.Hold(50, LB);
    const uint64_t start = p.now;
    p.Poll(LB, 0, 1.0f);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);  // at once
    p.Hold(380, LB, 0, 1.0f);                    // < 400 ms: no repeat yet
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    // Up to 1000 ms after the push: repeats at 400, 550, 700, 850, 1000 -> 6 in total (±1 for the 16 ms poll grid).
    while (p.now < start + 1000) p.Poll(LB, 0, 1.0f);
    const int n = p.Count(PadAction::VolumeUp);
    CHECK(n >= 5 && n <= 6);
    CHECK_EQ(p.Count(PadAction::VolumeDown), 0);
}

TEST(volume_down) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(100, LB, 0, -1.0f);
    CHECK_EQ(p.Count(PadAction::VolumeDown), 1);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 0);
}

TEST(dominant_axis_only) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(200, LB, 0.70f, 0.90f);  // up and a bit right: volume only
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    CHECK_EQ(p.Count(PadAction::Next), 0);
    p.Hold(50, LB, 0, 0);
    p.Hold(200, LB, 0.95f, -0.70f);  // right and a bit down: next only
    CHECK_EQ(p.Count(PadAction::Next), 1);
    CHECK_EQ(p.Count(PadAction::VolumeDown), 0);
}

TEST(direction_change_without_center_does_nothing) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(100, LB, 0, 1.0f);  // volume up
    p.Hold(600, LB, 1.0f, 0);  // rolled over to the right without going through the middle
    CHECK_EQ(p.Count(PadAction::Next), 0);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);  // and the volume repeat stopped as well
}

TEST(exact_diagonal_is_ignored) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(200, LB, 0.8f, 0.8f);
    CHECK(p.actions.empty());
}

TEST(play_pause_once_per_press) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(1000, LB | X);  // held: once
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
    p.Hold(50, LB);
    p.Hold(50, LB | X);
    CHECK_EQ(p.Count(PadAction::PlayPause), 2);
}

TEST(play_pressed_before_modifier_does_not_fire) {
    Pad p;
    p.Hold(100, X);       // X first (the game's own X)...
    p.Hold(300, LB | X);  // ...then LB: no play/pause
    CHECK_EQ(p.Count(PadAction::PlayPause), 0);
    p.Hold(50, LB);
    p.Hold(50, LB | X);   // a real press now
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
}

TEST(stick_pushed_before_modifier_is_not_a_command) {
    Pad p;
    p.Hold(200, 0, 1.0f, 0);    // looking around with the camera
    p.Hold(500, LB, 1.0f, 0);   // LB goes down while the stick is still pushed
    CHECK(p.actions.empty());
    p.Hold(50, LB, 0, 0);       // back to the middle
    p.Hold(50, LB, 1.0f, 0);
    CHECK_EQ(p.Count(PadAction::Next), 1);
}

TEST(releasing_modifier_cancels) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(100, LB, 0, 1.0f);
    p.Hold(500, 0, 0, 1.0f);  // LB released: no more volume repeats
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    p.Hold(300, LB, 0, 1.0f);  // LB again with the stick still up: not armed
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
}

TEST(modifier_combination) {
    PadConfig c = LbScheme();
    c.modifier = LB | pad::kRightShoulder;
    Pad p(c);
    p.Hold(50, LB);
    p.Hold(100, LB, 1.0f, 0);  // only LB: not enough
    CHECK(p.actions.empty());
    p.Hold(50, LB | pad::kRightShoulder);
    p.Hold(50, LB | pad::kRightShoulder, 1.0f, 0);
    CHECK_EQ(p.Count(PadAction::Next), 1);
}

TEST(disconnect_resets_and_reconnect_needs_fresh_combo) {
    Pad p;
    p.Hold(50, LB);
    p.Hold(100, LB, 0, 1.0f);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    p.Hold(1000, LB, 0, 1.0f, false);  // unplugged (XInput reports zeros, but the flag is what counts)
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    CHECK(!p.logic.ComboActive());
    p.Hold(500, LB, 0, 1.0f, true);  // back, LB and stick still held: no burst, no command
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    p.Hold(50, LB, 0, 0);
    p.Hold(50, LB, 0, 1.0f);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 2);
}

TEST(not_allowed_blocks_everything) {
    Pad p;
    p.Hold(50, LB, 0, 0, true, false);
    p.Hold(500, LB | X, 1.0f, 0, true, false);  // game window in the background
    CHECK(p.actions.empty());
    p.Hold(50, LB, 0, 0, true, true);  // back in front: works after a fresh push
    p.Hold(50, LB, 1.0f, 0, true, true);
    CHECK_EQ(p.Count(PadAction::Next), 1);
}

TEST(stalled_poll_does_not_burst) {
    Pad p;
    p.Hold(50, LB);
    p.Poll(LB, 0, 1.0f);
    p.now += 5000;  // the thread was stalled for five seconds
    auto out = p.Poll(LB, 0, 1.0f);
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    out = p.Poll(LB, 0, 1.0f);
    CHECK(out.empty());
}

TEST(garbage_values) {
    Pad p;
    p.Hold(50, LB);
    p.Poll(LB, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    CHECK(p.actions.empty());
}

// ---- settings --------------------------------------------------------------------------------------------------------

TEST(parse_controls) {
    PadControl c;
    CHECK(ParsePadControl("RS_UP", c));
    CHECK(c.IsStick() && c.stick == PadStick::Right && c.dir == PadDir::Up);
    CHECK(ParsePadControl(" ls_left ", c));
    CHECK(c.stick == PadStick::Left && c.dir == PadDir::Left);
    CHECK(ParsePadControl("x", c));
    CHECK(c.IsButton() && c.button == X);
    CHECK(ParsePadControl("dpad_down", c));
    CHECK_EQ(c.button, pad::kDpadDown);
    CHECK(!ParsePadControl("", c));
    CHECK(!ParsePadControl("LB+X", c));      // one control per action, the modifier is a setting of its own
    CHECK(!ParsePadControl("RS_FORWARD", c));
    CHECK(!ParsePadControl("LT", c));        // triggers are axes, not buttons
    CHECK(!c.Valid());
    PadControl d;
    ParsePadControl("rs_right", d);
    CHECK_EQ(PadControlName(d), std::string("RS_RIGHT"));
    ParsePadControl("view", d);
    CHECK_EQ(PadControlName(d), std::string("BACK"));
}

TEST(nothing_assigned_is_off) {
    std::vector<std::string> problems;
    const PadConfig c = ParsePadBindings(PadBindingText{}, &problems);
    CHECK(!c.Any());
    CHECK(problems.empty());
    CHECK(!ParsePadBindings(Text("RB", "", "", "", "", "")).Any());  // a modifier alone does nothing
    Pad p(c);
    p.Hold4(500, 0xFFFF, 1.0f, 1.0f, -1.0f, -1.0f);
    p.Hold4(500, 0, 0, 0);
    CHECK(p.actions.empty());
}

TEST(unknown_names_are_left_out) {
    std::vector<std::string> problems;
    const PadConfig c = ParsePadBindings(Text("", "Z", "DPAD_UP", "", "", ""), &problems);
    CHECK(c.Any());
    CHECK(!c.bind[PadActionIndex(PadAction::PlayPause)].Valid());
    CHECK(c.bind[PadActionIndex(PadAction::VolumeUp)].Valid());
    CHECK(Has(problems, "unknown play_pause 'Z'"));
}

TEST(unknown_modifier_switches_everything_off) {
    std::vector<std::string> problems;
    const PadConfig c = ParsePadBindings(Text("LBB", "X", "RS_UP", "RS_DOWN", "RS_LEFT", "RS_RIGHT"), &problems);
    CHECK(!c.Any());  // X alone would otherwise switch the music off along with the lights
    CHECK(Has(problems, "unknown modifier 'LBB'"));
}

TEST(a_control_used_twice_is_left_out) {
    std::vector<std::string> problems;
    const PadConfig c = ParsePadBindings(Text("", "", "", "", "RS_RIGHT", "rs_right"), &problems);
    CHECK(c.bind[PadActionIndex(PadAction::Previous)].Valid());
    CHECK(!c.bind[PadActionIndex(PadAction::Next)].Valid());
    CHECK(Has(problems, "next=RS_RIGHT is already used by previous"));
}

TEST(part_of_a_combined_modifier_is_left_out) {
    std::vector<std::string> problems;
    const PadConfig c = ParsePadBindings(Text("LB+RB", "RB", "RS_UP", "", "", ""), &problems);
    CHECK(!c.bind[PadActionIndex(PadAction::PlayPause)].Valid());
    CHECK(c.bind[PadActionIndex(PadAction::VolumeUp)].Valid());
    CHECK_EQ(c.TapAction(), PadAction::None);
    CHECK(Has(problems, "play_pause=RB is part of the modifier LB+RB"));
}

TEST(bindings_summary) {
    CHECK_EQ(PadBindingsSummary(RbScheme()),
             std::string("modifier=RB play_pause=RB(tap) volume_up=LS_UP volume_down=LS_DOWN previous=RS_LEFT next=RS_RIGHT switch_source=-"));
    CHECK_EQ(PadBindingsSummary(ParsePadBindings(Text("", "", "", "", "", "DPAD_RIGHT"))),
             std::string("modifier=none play_pause=- volume_up=- volume_down=- previous=- next=DPAD_RIGHT switch_source=-"));
    CHECK_EQ(RbScheme().TapAction(), PadAction::PlayPause);
    CHECK_EQ(LbScheme().TapAction(), PadAction::None);
}

// ---- tap of the modifier (RB layout) ---------------------------------------------------------------------------------

TEST(tap_fires_on_release) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold(150, RB);
    CHECK(p.actions.empty());  // nothing while it is down
    p.Poll(0);
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
    p.Hold(200, 0);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(1));
}

TEST(long_press_is_no_tap) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold(520, RB);  // longer than 500 ms
    p.Hold(100, 0);
    CHECK(p.actions.empty());
    p.Hold(480, RB);  // just under
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
}

TEST(no_tap_after_a_command) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold(30, RB);
    p.Hold4(60, RB, 0, 1.0f);  // RB + left stick up: volume
    p.Hold4(30, RB, 0, 0);
    p.Hold(50, 0);             // released well within 500 ms
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    CHECK_EQ(p.Count(PadAction::PlayPause), 0);
    p.Hold(30, RB);
    p.Hold(30, RB, 1.0f, 0);   // RB + right stick right: next
    p.Hold(30, RB);
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::Next), 1);
    CHECK_EQ(p.Count(PadAction::PlayPause), 0);
}

TEST(small_stick_movement_keeps_the_tap) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold4(100, RB, 0.3f, 0.4f, 0.2f, 0);  // under the 65 % threshold: no command
    p.Hold(50, 0);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(1));
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
}

TEST(rb_layout_sticks) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold4(100, RB, 0, 0);
    p.Hold4(100, RB, 0, -1.0f);         // left stick down: volume down
    p.Hold4(100, RB, 0, 0);
    p.Hold4(100, RB, 0, 0, -1.0f, 0);   // right stick left: previous
    p.Hold4(100, RB, 0, 0);
    p.Hold4(100, RB, 0, 0, 0, 1.0f);    // right stick up: nothing assigned
    p.Hold4(100, RB, 0, 0);
    CHECK_EQ(p.Count(PadAction::VolumeDown), 1);
    CHECK_EQ(p.Count(PadAction::Previous), 1);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(2));
}

TEST(steering_is_no_command) {
    Pad p(RbScheme());
    p.Hold4(300, 0, -1.0f, 0);   // steering left without RB
    p.Hold4(300, 0, 0, 1.0f);    // left stick up without RB
    p.Hold4(50, RB, 0, 0);
    p.Hold4(300, RB, 1.0f, 0);   // RB held while steering right: not assigned
    p.Hold4(300, RB, 0.2f, 0.9f);  // rolled over to up without going through the middle
    CHECK(p.actions.empty());
    p.Hold4(50, RB, 0, 0);
    p.Hold4(50, RB, 0, 0.9f);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
}

TEST(stick_pushed_before_modifier_rb) {
    Pad p(RbScheme());
    p.Hold4(200, 0, 0, 1.0f);   // left stick already up when RB goes down
    p.Hold4(300, RB, 0, 1.0f);  // no volume command: the stick has to go back to the middle first
    p.Hold4(50, 0, 0, 0);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 0);
    // Nothing fired, so the short press of RB was a tap: steering while tapping RB still pauses the music.
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
}

TEST(focus_loss_cancels_the_tap) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold(100, RB);
    p.Hold(50, RB, 0, 0, true, false);  // another window comes to the front while RB is down
    p.Hold(50, RB);                     // back in front, RB still down
    p.Hold(50, 0);
    CHECK(p.actions.empty());
    p.Hold(100, RB);                    // a new tap works
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
}

TEST(modifier_held_at_start_is_no_tap) {
    Pad p(RbScheme());
    p.Hold(100, RB);  // the first polls already see RB down
    p.Hold(50, 0);
    CHECK(p.actions.empty());
}

TEST(focus_loss_stops_volume_repeat) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold4(50, RB, 0, 0);
    p.Hold4(1000, RB, 0, 1.0f);
    const int before = p.Count(PadAction::VolumeUp);
    CHECK(before >= 5);
    p.Hold4(500, RB, 0, 1.0f, 0, 0, false);  // window in the background
    p.Hold4(500, RB, 0, 1.0f);              // back, everything still held: no repeat, no new command
    CHECK_EQ(p.Count(PadAction::VolumeUp), before);
}

// ---- without a modifier ----------------------------------------------------------------------------------------------

TEST(without_modifier_buttons_act_alone) {
    Pad p(ParsePadBindings(Text("", "Y", "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT")));
    p.Hold(50, 0);
    p.Hold(100, pad::kY);
    p.Hold(50, 0);
    p.Hold(1000, pad::kDpadRight);  // once per press
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
    CHECK_EQ(p.Count(PadAction::Next), 1);
    const uint64_t start = p.now;
    while (p.now < start + 1000) p.Poll(pad::kDpadUp);  // a held volume button repeats like the stick
    const int n = p.Count(PadAction::VolumeUp);
    CHECK(n >= 5 && n <= 6);
}

TEST(without_modifier_held_controls_wait_for_release) {
    Pad p(ParsePadBindings(Text("", "Y", "", "", "", "RS_RIGHT")));
    p.Hold(300, pad::kY, 1.0f, 0);  // held from the start (or since the window came back)
    CHECK(p.actions.empty());
    p.Hold(50, 0);
    p.Hold(50, pad::kY, 1.0f, 0);
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
    CHECK_EQ(p.Count(PadAction::Next), 1);
}

TEST(without_modifier_focus_loss) {
    Pad p(ParsePadBindings(Text("", "Y", "", "", "", "")));
    p.Hold(50, 0);
    p.Hold(100, pad::kY, 0, 0, true, false);  // pressed while another window is in front
    p.Hold(100, pad::kY);                     // still held after coming back
    CHECK(p.actions.empty());
}

TEST(lb_layout_from_the_settings) {
    // The first layout still works through the settings: LB + X, LB + right stick.
    Pad p(ParsePadBindings(Text("lb", "x", "rs_up", "rs_down", "rs_left", "rs_right")));
    p.Hold(50, LB);
    p.Hold(50, LB | X);
    p.Hold(50, LB);
    p.Hold(50, LB, 0, 1.0f);
    p.Hold(50, LB);
    p.Hold(50, LB, 1.0f, 0);
    p.Hold(100, 0);  // releasing LB: no tap, X is the play button
    CHECK_EQ(p.Count(PadAction::PlayPause), 1);
    CHECK_EQ(p.Count(PadAction::VolumeUp), 1);
    CHECK_EQ(p.Count(PadAction::Next), 1);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(3));
}

// ---- switch_source ---------------------------------------------------------------------------------------------------

PadBindingText WithSwitch(PadBindingText t, const char* control) {
    t.action[PadActionIndex(PadAction::SwitchSource)] = control;
    return t;
}

TEST(switch_source_is_an_action_like_the_others) {
    // RB layout plus RB + A for the switch: it fires once per press, and releasing RB afterwards is no tap.
    Pad p(ParsePadBindings(WithSwitch(Text("RB", "RB", "LS_UP", "LS_DOWN", "RS_LEFT", "RS_RIGHT"), "A")));
    p.Hold(50, 0);
    p.Hold(50, RB);
    p.Hold(300, RB | pad::kA);  // held: no repeat
    p.Hold(50, RB);
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::SwitchSource), 1);
    CHECK_EQ(p.Count(PadAction::PlayPause), 0);
    CHECK_EQ(p.actions.size(), static_cast<size_t>(1));
    // Without the modifier, A is the game's button only.
    p.Hold(50, pad::kA);
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::SwitchSource), 1);
}

TEST(switch_source_alone_turns_the_control_on) {
    const PadConfig cfg = ParsePadBindings(WithSwitch(Text("", "", "", "", "", ""), "DPAD_UP"));
    CHECK(cfg.Any());
    CHECK_EQ(PadBindingsSummary(cfg),
             std::string("modifier=none play_pause=- volume_up=- volume_down=- previous=- next=- switch_source=DPAD_UP"));
    Pad p(cfg);
    p.Hold(50, 0);
    p.Hold(50, pad::kDpadUp);
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::SwitchSource), 1);
}

TEST(switch_source_on_the_modifier_tap) {
    const PadConfig cfg = ParsePadBindings(WithSwitch(Text("RB", "", "LS_UP", "LS_DOWN", "", ""), "RB"));
    CHECK_EQ(cfg.TapAction(), PadAction::SwitchSource);
    Pad p(cfg);
    p.Hold(50, 0);
    p.Hold(150, RB);
    p.Hold(50, 0);
    CHECK_EQ(p.Count(PadAction::SwitchSource), 1);
}

TEST(switch_source_cannot_share_a_control) {
    std::vector<std::string> problems;
    const PadConfig cfg = ParsePadBindings(WithSwitch(Text("LB", "X", "", "", "", ""), "X"), &problems);
    CHECK(!cfg.bind[PadActionIndex(PadAction::SwitchSource)].Valid());
    CHECK(cfg.bind[PadActionIndex(PadAction::PlayPause)].Valid());
    CHECK_EQ(problems.size(), static_cast<size_t>(1));
}

TEST(another_button_during_the_modifier_is_no_tap) {
    Pad p(RbScheme());
    p.Hold(50, 0);
    p.Hold(50, RB);
    p.Hold(50, RB | pad::kA);  // a game button while RB is down
    p.Hold(50, RB);
    p.Hold(50, 0);
    CHECK(p.actions.empty());
}

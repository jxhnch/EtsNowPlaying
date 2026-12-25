#include "source_switch.h"
#include "test.h"

using namespace ep;

namespace {

using C = SwitchCommand;

SourceState PlayerPlaying() {
    SourceState s;
    s.playerShown = s.playerSession = s.playerPlaying = true;
    return s;
}
SourceState PlayerPaused() {
    SourceState s;
    s.playerShown = s.playerSession = true;
    return s;
}
SourceState RadioOn(bool playerOpen = true) {
    SourceState s;
    s.radioActive = true;
    s.playerSession = playerOpen;
    s.playerShown = playerOpen;
    return s;
}

bool Has(const SwitchStep& st, SwitchCommand c) {
    for (SwitchCommand x : st.commands)
        if (x == c) return true;
    return false;
}

}  // namespace

TEST(switch_player_to_radio) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    SwitchStep st = sw.Request(PlayerPlaying(), true, t);
    CHECK_EQ(st.notice, SwitchNotice::ToRadio);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(2));
    CHECK(st.commands[0] == C::PausePlayer);  // pause first: never both playing
    CHECK(st.commands[1] == C::ToggleRadio);
    CHECK_EQ(sw.Override(), MediaTarget::Radio);  // commands go to the radio at once
    CHECK(sw.InFlight());

    // The state lags behind: still playing for a moment, no stream yet. Nothing is sent again.
    for (int i = 0; i < 5; ++i) CHECK(sw.Update(PlayerPlaying(), t += 100).commands.empty());
    SourceState paused = PlayerPaused();
    CHECK(sw.Update(paused, t += 100).commands.empty());
    // The radio stream delivers: done.
    SourceState on = RadioOn();
    st = sw.Update(on, t += 100);
    CHECK(st.commands.empty());
    CHECK_EQ(st.notice, SwitchNotice::None);
    CHECK_EQ(sw.Override(), MediaTarget::None);  // normal routing again (the screen shows the radio)
}

TEST(switch_radio_to_player) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    SwitchStep st = sw.Request(RadioOn(), true, t);
    CHECK_EQ(st.notice, SwitchNotice::ToPlayer);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::ToggleRadio);  // the player waits until the radio is off: never both playing
    CHECK_EQ(sw.Override(), MediaTarget::Player);

    CHECK(sw.Update(RadioOn(), t += 100).commands.empty());  // the radio is still reported for a moment
    SourceState off = PlayerPaused();
    off.radioHolding = true;  // stream closed, the screen still holds the radio
    st = sw.Update(off, t += 100);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::PlayPlayer);  // now the player starts, once
    CHECK(sw.Update(off, t += 100).commands.empty());
    CHECK(sw.InFlight());
    SourceState s = PlayerPlaying();
    s.radioHolding = true;
    CHECK(sw.Update(s, t += 100).commands.empty());
    CHECK_EQ(sw.Override(), MediaTarget::Player);  // still forced: the auto route would say "radio" here
    CHECK(!sw.InFlight());                         // settled: play/pause is allowed again
    CHECK(sw.Update(PlayerPlaying(), t += 100).commands.empty());
    CHECK_EQ(sw.Override(), MediaTarget::None);
}

TEST(switch_from_paused_player_does_not_pause_again) {
    SourceSwitcher sw;
    SwitchStep st = sw.Request(PlayerPaused(), true, 1000);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::ToggleRadio);
}

TEST(switch_with_nothing_shown_starts_radio) {
    SourceSwitcher sw;
    SwitchStep st = sw.Request(SourceState{}, true, 1000);
    CHECK_EQ(st.notice, SwitchNotice::ToRadio);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::ToggleRadio);
}

TEST(switch_busy_while_waiting) {
    SourceSwitcher sw;
    sw.Request(PlayerPlaying(), true, 1000);
    SwitchStep again = sw.Request(PlayerPaused(), true, 1200);  // delayed state looks like "player": must not toggle twice
    CHECK_EQ(again.notice, SwitchNotice::Busy);
    CHECK(again.commands.empty());
}

TEST(switch_back_and_forth) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(PlayerPlaying(), true, t);
    sw.Update(RadioOn(), t += 300);
    SwitchStep st = sw.Request(RadioOn(), true, t += 300);
    CHECK_EQ(st.notice, SwitchNotice::ToPlayer);
    SourceState s = PlayerPaused();
    s.radioHolding = true;
    CHECK(Has(sw.Update(s, t += 300), C::PlayPlayer));
    s.playerPlaying = true;
    sw.Update(s, t += 300);  // settling
    // Switching again right away: the state still holds the radio, but the switcher knows the player is on.
    st = sw.Request(s, true, t += 100);
    CHECK_EQ(st.notice, SwitchNotice::ToRadio);
    CHECK(Has(st, C::PausePlayer));
    CHECK(Has(st, C::ToggleRadio));
}

TEST(switch_radio_does_not_start_restores_player) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(PlayerPlaying(), true, t);
    SwitchStep st;
    for (int i = 0; i < 100 && st.notice == SwitchNotice::None; ++i) st = sw.Update(PlayerPaused(), t += 100);
    CHECK_EQ(st.notice, SwitchNotice::RadioUnavailable);
    CHECK(t - 1000 >= SwitchOptions{}.radioTimeoutMs);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::PlayPlayer);  // the previous source plays again
    CHECK_EQ(sw.Override(), MediaTarget::None);
}

TEST(switch_radio_does_not_start_paused_player_stays_paused) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(PlayerPaused(), true, t);
    SwitchStep st;
    for (int i = 0; i < 100 && st.notice == SwitchNotice::None; ++i) st = sw.Update(PlayerPaused(), t += 100);
    CHECK_EQ(st.notice, SwitchNotice::RadioUnavailable);
    CHECK(st.commands.empty());
}

TEST(switch_player_missed_pause_is_paused_again) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(PlayerPlaying(), true, t);
    SourceState both = PlayerPlaying();
    both.radioActive = true;  // the radio started but the player did not take the pause
    SwitchStep st = sw.Update(both, t += 500);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::PausePlayer);  // idempotent pause: never both playing
}

TEST(switch_player_closed) {
    SourceSwitcher sw;
    SwitchStep st = sw.Request(RadioOn(false), true, 1000);  // Spotify not running: no media session
    CHECK_EQ(st.notice, SwitchNotice::PlayerUnavailable);
    CHECK(st.commands.empty());  // the radio keeps playing
    CHECK_EQ(sw.Override(), MediaTarget::None);
}

TEST(switch_player_does_not_start_restores_radio) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(RadioOn(), true, t);
    CHECK(Has(sw.Update(PlayerPaused(), t += 100), C::PlayPlayer));
    SwitchStep st;
    // The radio went off, but the player never reports "playing" (session gone, refused, ...).
    for (int i = 0; i < 100 && st.notice == SwitchNotice::None; ++i) st = sw.Update(PlayerPaused(), t += 100);
    CHECK_EQ(st.notice, SwitchNotice::PlayerUnavailable);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::ToggleRadio);  // radio back on
}

TEST(switch_radio_did_not_go_off_keeps_radio_alone) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(RadioOn(), true, t);
    SwitchStep st;
    bool played = false;
    // The radio never goes off (the game ignored the toggle): the player must not be started.
    for (int i = 0; i < 100 && st.notice == SwitchNotice::None; ++i) {
        st = sw.Update(RadioOn(), t += 100);
        played = played || Has(st, C::PlayPlayer);
    }
    CHECK(!played);
    CHECK_EQ(st.notice, SwitchNotice::RadioUnavailable);
    CHECK(st.commands.empty());
    CHECK_EQ(sw.Override(), MediaTarget::None);
}

TEST(switch_radio_came_back_pauses_player) {
    SourceSwitcher sw;
    uint64_t t = 1000;
    sw.Request(RadioOn(), true, t);
    CHECK(Has(sw.Update(PlayerPaused(), t += 100), C::PlayPlayer));
    SourceState both = RadioOn();
    both.playerPlaying = true;  // the radio came back on (the user pressed the game's key meanwhile)
    SwitchStep st;
    for (int i = 0; i < 100 && st.notice == SwitchNotice::None; ++i) st = sw.Update(both, t += 100);
    CHECK_EQ(st.notice, SwitchNotice::PlayerUnavailable);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::PausePlayer);  // never both: the radio stays, alone
}

TEST(switch_radio_not_available) {
    SourceSwitcher sw;
    SwitchStep st = sw.Request(PlayerPlaying(), false, 1000);  // radio_control=0 or no input device
    CHECK_EQ(st.notice, SwitchNotice::RadioUnavailable);
    CHECK(st.commands.empty());  // Spotify keeps playing
    st = sw.Request(RadioOn(), false, 1000);  // the radio could not be switched off: do not start a second source
    CHECK_EQ(st.notice, SwitchNotice::RadioUnavailable);
    CHECK(st.commands.empty());
    CHECK_EQ(sw.Override(), MediaTarget::None);
}

TEST(switch_station_change_counts_as_radio) {
    SourceSwitcher sw;
    SourceState s = PlayerPaused();
    s.radioHolding = true;  // between two stations
    SwitchStep st = sw.Request(s, true, 1000);
    CHECK_EQ(st.notice, SwitchNotice::ToPlayer);
}

TEST(switch_reset) {
    SourceSwitcher sw;
    sw.Request(PlayerPlaying(), true, 1000);
    sw.Reset();
    CHECK_EQ(sw.Override(), MediaTarget::None);
    CHECK(sw.Update(PlayerPaused(), 99999).commands.empty());
}

namespace {
SourceSwitcher Launcher() {
    SwitchOptions o;
    o.launchPlayer = true;
    return SourceSwitcher(o);
}
}  // namespace

TEST(launch_closed_player_then_switch) {
    SourceSwitcher sw = Launcher();
    uint64_t t = 1000;
    SwitchStep st = sw.Request(RadioOn(false), true, t);
    CHECK_EQ(st.notice, SwitchNotice::LaunchingPlayer);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::LaunchPlayer);  // the radio stays on meanwhile
    CHECK(sw.Launching());
    CHECK_EQ(sw.Override(), MediaTarget::None);  // the gamepad keeps controlling the radio
    CHECK(!sw.InFlight());                       // short X still works (on the radio)
    CHECK_EQ(sw.Request(RadioOn(false), true, t + 500).notice, SwitchNotice::Busy);  // no second launch

    // Starting: no session for a few seconds, nothing is sent.
    for (int i = 0; i < 40; ++i) CHECK(sw.Update(RadioOn(false), t += 100).commands.empty());
    // The session shows up (Spotify back on its last track, paused): radio off, then play.
    st = sw.Update(RadioOn(true), t += 100);
    CHECK_EQ(st.notice, SwitchNotice::ToPlayer);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::ToggleRadio);
    CHECK(!sw.Launching());
    CHECK_EQ(sw.Override(), MediaTarget::Player);
    st = sw.Update(PlayerPaused(), t += 100);
    CHECK_EQ(st.commands.size(), static_cast<size_t>(1));
    CHECK(st.commands[0] == C::PlayPlayer);
    sw.Update(PlayerPlaying(), t += 100);
    CHECK_EQ(sw.Override(), MediaTarget::None);  // done
}

TEST(launch_times_out_keeps_radio) {
    SourceSwitcher sw = Launcher();
    uint64_t t = 1000;
    sw.Request(RadioOn(false), true, t);
    SwitchStep st;
    for (int i = 0; i < 400 && st.notice == SwitchNotice::None; ++i) st = sw.Update(RadioOn(false), t += 100);
    CHECK_EQ(st.notice, SwitchNotice::PlayerUnavailable);
    CHECK(t - 1000 >= SwitchOptions{}.launchTimeoutMs);
    CHECK(st.commands.empty());  // the radio is never touched
    CHECK(!sw.Launching());
}

TEST(launch_failed_keeps_radio) {
    SourceSwitcher sw = Launcher();
    sw.Request(RadioOn(false), true, 1000);
    SwitchStep st = sw.LaunchFailed();
    CHECK_EQ(st.notice, SwitchNotice::PlayerUnavailable);
    CHECK(st.commands.empty());
    CHECK_EQ(sw.Override(), MediaTarget::None);
    CHECK(sw.LaunchFailed().notice == SwitchNotice::None);  // only once
}

TEST(launch_radio_switched_off_meanwhile) {
    SourceSwitcher sw = Launcher();
    uint64_t t = 1000;
    sw.Request(RadioOn(false), true, t);
    SourceState s = PlayerPaused();  // radio switched off by hand, Spotify now up
    SwitchStep st = sw.Update(s, t += 3000);
    CHECK(!Has(st, C::ToggleRadio));  // must not switch the radio back on
    st = sw.Update(s, t += 100);
    CHECK(Has(st, C::PlayPlayer));
}

TEST(launch_off_reports_unavailable) {
    SourceSwitcher sw;  // launch_player=0
    SwitchStep st = sw.Request(RadioOn(false), true, 1000);
    CHECK_EQ(st.notice, SwitchNotice::PlayerUnavailable);
    CHECK(st.commands.empty());
}

TEST(launch_needs_radio_control) {
    SourceSwitcher sw = Launcher();
    SwitchStep st = sw.Request(RadioOn(false), false, 1000);  // could not switch the radio off later
    CHECK_EQ(st.notice, SwitchNotice::RadioUnavailable);
    CHECK(st.commands.empty());
}

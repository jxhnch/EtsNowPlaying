#include "media_router.h"
#include "test.h"

using namespace ep;

namespace {

SourceState Radio() {
    SourceState s;
    s.radioActive = true;
    return s;
}
SourceState Player() {
    SourceState s;
    s.playerShown = true;
    return s;
}

constexpr PadAction kAll[] = {PadAction::VolumeUp, PadAction::VolumeDown, PadAction::Previous, PadAction::Next, PadAction::PlayPause};

}  // namespace

TEST(router_radio_playing) {
    MediaRouter r;
    for (PadAction a : kAll) CHECK_EQ(r.Route(Radio(), a), MediaTarget::Radio);
}

TEST(router_player_shown) {
    MediaRouter r;
    for (PadAction a : kAll) CHECK_EQ(r.Route(Player(), a), MediaTarget::Player);  // the radio never reacts
}

TEST(router_radio_wins_over_player_like_the_screen) {
    MediaRouter r;
    SourceState s = Player();
    s.radioActive = true;
    for (PadAction a : kAll) CHECK_EQ(r.Route(s, a), MediaTarget::Radio);  // never both
}

TEST(router_station_switch_stays_on_radio) {
    MediaRouter r;
    SourceState s = Player();
    s.radioHolding = true;  // stream closed for a moment while switching stations: the screen still shows the radio
    for (PadAction a : kAll) CHECK_EQ(r.Route(s, a), MediaTarget::Radio);
}

TEST(router_paused_player_resumes_after_radio_was_on) {
    MediaRouter r;
    CHECK_EQ(r.Route(Radio(), PadAction::PlayPause), MediaTarget::Radio);  // radio on: LB+X switches it off
    // Radio off, Spotify paused: the screen shows Spotify, so LB+X resumes Spotify (not the radio).
    CHECK_EQ(r.Route(Player(), PadAction::PlayPause), MediaTarget::Player);
    for (PadAction a : kAll) CHECK_EQ(r.Route(Player(), a), MediaTarget::Player);
}

TEST(router_switches_automatically) {
    MediaRouter r;
    CHECK_EQ(r.Route(Player(), PadAction::Next), MediaTarget::Player);
    CHECK_EQ(r.Route(Radio(), PadAction::Next), MediaTarget::Radio);
    CHECK_EQ(r.Route(Player(), PadAction::Next), MediaTarget::Player);
}

TEST(router_nothing_at_all) {
    MediaRouter r;
    const SourceState none;
    CHECK_EQ(r.Route(none, PadAction::PlayPause), MediaTarget::Radio);  // switches the radio on
    CHECK_EQ(r.Route(none, PadAction::VolumeUp), MediaTarget::None);
    CHECK_EQ(r.Route(none, PadAction::Next), MediaTarget::None);
    CHECK_EQ(r.Route(none, PadAction::None), MediaTarget::None);

    RouterOptions o;
    o.idlePlayRadio = false;
    MediaRouter quiet(o);
    CHECK_EQ(quiet.Route(none, PadAction::PlayPause), MediaTarget::None);
}

TEST(router_radio_control_off) {
    RouterOptions o;
    o.radioControl = false;
    MediaRouter r(o);
    for (PadAction a : kAll) CHECK_EQ(r.Route(Radio(), a), MediaTarget::None);  // the radio is never touched
    CHECK_EQ(r.Route(Player(), PadAction::PlayPause), MediaTarget::Player);
    CHECK_EQ(r.Route(SourceState{}, PadAction::PlayPause), MediaTarget::None);
}

#include "semantic_pulse.h"
#include "test.h"

#include <thread>
#include <vector>

using namespace ep;

namespace {

// One game frame: the callback is called until it reports no further event.
std::vector<PulseEvent> Frame(SemanticPulser& p, uint64_t now, bool activation = false) {
    std::vector<PulseEvent> out;
    PulseEvent e;
    bool first = true;
    while (p.Next(now, first, activation && first, e)) {
        out.push_back(e);
        first = false;
        if (out.size() > 32) break;  // never loop forever
    }
    return out;
}

}  // namespace

TEST(pulse_mix_names) {
    CHECK_EQ(std::string(RadioControlMix(RadioControl::Next)), std::string("radionext"));
    CHECK_EQ(std::string(RadioControlMix(RadioControl::Previous)), std::string("radioprev"));
    CHECK_EQ(std::string(RadioControlMix(RadioControl::VolumeUp)), std::string("radioup"));
    CHECK_EQ(std::string(RadioControlMix(RadioControl::VolumeDown)), std::string("radiodown"));
    CHECK_EQ(std::string(RadioControlMix(RadioControl::Toggle)), std::string("radiotoggle"));
}

TEST(pulse_press_then_release_in_later_frame) {
    SemanticPulser p;
    uint64_t t = 1000;
    CHECK(Frame(p, t).empty());
    p.Request(RadioControl::Next, t);
    auto f1 = Frame(p, t += 16);
    CHECK_EQ(f1.size(), static_cast<size_t>(1));
    CHECK_EQ(f1[0].input, static_cast<int>(RadioControl::Next));
    CHECK(f1[0].pressed);
    const uint64_t pressedAt = t;
    int frames = 1, presses = 1, releases = 0;
    uint64_t releasedAt = 0;
    for (int i = 0; i < 20; ++i) {
        for (const PulseEvent& e : Frame(p, t += 16)) {
            if (e.pressed) ++presses;
            else if (!releasedAt) {
                ++releases;
                releasedAt = t;
            }
        }
        if (!releasedAt) ++frames;
    }
    CHECK_EQ(presses, 1);  // exactly one press for one request
    CHECK_EQ(releases, 1);
    CHECK(releasedAt - pressedAt >= SemanticPulser::kMinMs);
    CHECK(frames >= static_cast<int>(SemanticPulser::kMinFrames));
}

TEST(pulse_held_long_enough_at_high_fps) {
    SemanticPulser p;
    uint64_t t = 1000;
    p.Request(RadioControl::Toggle, t);
    int pressedFrames = 0;
    for (int i = 0; i < 60; ++i) {
        Frame(p, t += 4);  // 250 fps
        pressedFrames += p.Pressed(RadioControl::Toggle);
    }
    CHECK(pressedFrames * 4 >= 40);
    CHECK(!p.Pressed(RadioControl::Toggle));
}

TEST(pulse_repeated_requests_become_separate_presses) {
    SemanticPulser p;
    uint64_t t = 1000;
    p.Request(RadioControl::VolumeUp, t);
    p.Request(RadioControl::VolumeUp, t);
    int presses = 0;
    for (int i = 0; i < 20; ++i) {
        for (const PulseEvent& e : Frame(p, t += 16)) presses += e.pressed;
    }
    CHECK_EQ(presses, 2);
}

TEST(pulse_queue_is_capped) {
    SemanticPulser p;
    uint64_t t = 1000;
    for (int i = 0; i < 50; ++i) p.Request(RadioControl::VolumeDown, t);
    int presses = 0;
    for (int i = 0; i < 100; ++i) {
        for (const PulseEvent& e : Frame(p, t += 16)) presses += e.pressed;
    }
    CHECK_EQ(presses, SemanticPulser::kMaxQueued);
}

TEST(pulse_stale_requests_are_dropped) {
    SemanticPulser p;
    p.Request(RadioControl::Next, 1000);
    // The game did not ask for events for two seconds (device inactive, loading screen).
    auto f = Frame(p, 3000);
    CHECK(f.empty());
    CHECK(Frame(p, 3016).empty());
}

TEST(pulse_activation_releases_held_buttons) {
    SemanticPulser p;
    uint64_t t = 1000;
    p.Request(RadioControl::Next, t);
    Frame(p, t += 16);
    CHECK(p.Pressed(RadioControl::Next));
    auto f = Frame(p, t += 16, true);  // the device was deactivated and activated again
    CHECK_EQ(f.size(), static_cast<size_t>(1));
    CHECK(!f[0].pressed);
    CHECK(!p.Pressed(RadioControl::Next));
}

TEST(pulse_events_only_in_first_call_of_frame) {
    SemanticPulser p;
    p.Request(RadioControl::Next, 1000);
    PulseEvent e;
    CHECK(!p.Next(1016, false, false, e));  // not the frame start: nothing is generated mid-frame
    CHECK(p.Next(1016, true, false, e));
    CHECK(e.pressed);
}

TEST(pulse_clear) {
    SemanticPulser p;
    p.Request(RadioControl::Next, 1000);
    Frame(p, 1016);
    p.Request(RadioControl::Previous, 1016);
    p.Clear();
    CHECK(!p.Pressed(RadioControl::Next));
    CHECK(Frame(p, 1032).empty());
}

TEST(pulse_requests_from_another_thread) {
    SemanticPulser p;
    std::thread producer([&] {
        for (int i = 0; i < 1000; ++i) p.Request(static_cast<RadioControl>(i % kRadioControlCount), 1000);
    });
    int events = 0;
    for (int i = 0; i < 200; ++i) events += static_cast<int>(Frame(p, 1000 + i).size());
    producer.join();
    for (int i = 0; i < 200; ++i) events += static_cast<int>(Frame(p, 1200 + i * 16).size());
    // Every press got its release, no control is left pressed.
    for (int c = 0; c < kRadioControlCount; ++c) CHECK(!p.Pressed(static_cast<RadioControl>(c)));
    CHECK(events % 2 == 0);
}

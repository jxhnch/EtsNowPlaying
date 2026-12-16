#include "gamepad_worker.h"
#include "test.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

using namespace ep;

namespace {

// A fake XInput: four slots, set from the test.
struct FakeXInput {
    std::mutex m;
    PadReading slots[4];
    int reads[4] = {};
    uint64_t now = 1000;

    PadWorkerHooks Hooks(std::vector<PadAction>& actions, std::vector<std::string>& log) {
        PadWorkerHooks h;
        h.read = [this](int slot, PadReading& out) {
            std::lock_guard<std::mutex> lock(m);
            ++reads[slot];
            out = slots[slot];
            return slots[slot].connected;
        };
        h.onAction = [&actions](PadAction a) { actions.push_back(a); };
        h.log = [&log](const char* s) { log.emplace_back(s); };
        h.nowMs = [this] { return now; };
        return h;
    }
    void SetLeft(int slot, uint16_t buttons, int16_t lx, int16_t ly) {
        std::lock_guard<std::mutex> lock(m);
        slots[slot] = PadReading{true, buttons, lx, ly, 0, 0};
    }
    void Set(int slot, bool connected, uint16_t buttons = 0, int16_t rx = 0, int16_t ry = 0) {
        std::lock_guard<std::mutex> lock(m);
        slots[slot] = PadReading{connected, buttons, 0, 0, rx, ry};
    }
};

int Count(const std::vector<PadAction>& v, PadAction a) {
    int n = 0;
    for (PadAction x : v) n += x == a;
    return n;
}

constexpr uint16_t LB = pad::kLeftShoulder;

// The first layout (LB + right stick, LB + X), as most tests here use it.
PadWorkerConfig LbConfig() {
    PadBindingText t;
    t.modifier = "LB";
    t.action[PadActionIndex(PadAction::PlayPause)] = "X";
    t.action[PadActionIndex(PadAction::VolumeUp)] = "RS_UP";
    t.action[PadActionIndex(PadAction::VolumeDown)] = "RS_DOWN";
    t.action[PadActionIndex(PadAction::Previous)] = "RS_LEFT";
    t.action[PadActionIndex(PadAction::Next)] = "RS_RIGHT";
    PadWorkerConfig c;
    c.pad = ParsePadBindings(t);
    return c;
}

}  // namespace

TEST(worker_finds_first_connected_controller) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadWorker w;
    w.Configure(LbConfig(), x.Hooks(actions, log));
    w.Step();
    CHECK_EQ(w.ConnectedSlot(), -1);
    x.Set(2, true);
    w.Step();  // within the probe interval: empty slots are not asked again yet
    CHECK_EQ(w.ConnectedSlot(), -1);
    x.now += 1000;
    w.Step();
    CHECK_EQ(w.ConnectedSlot(), 2);
    CHECK(!log.empty());
}

TEST(worker_fixed_slot_ignores_others) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadWorkerConfig cfg;
    cfg.slot = 1;
    PadWorker w;
    w.Configure(cfg, x.Hooks(actions, log));
    x.Set(0, true, LB, 32767, 0);
    w.Step();
    CHECK_EQ(w.ConnectedSlot(), -1);
    CHECK_EQ(x.reads[0], 0);
}

TEST(worker_empty_slots_are_probed_rarely) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadWorker w;
    w.Configure(LbConfig(), x.Hooks(actions, log));
    for (int i = 0; i < 60; ++i) {  // one second at 60 Hz without a controller
        w.Step();
        x.now += 16;
    }
    CHECK(x.reads[0] <= 2);
}

TEST(worker_disconnect_and_reconnect) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadWorker w;
    w.Configure(LbConfig(), x.Hooks(actions, log));
    x.Set(0, true, LB);
    w.Step();
    x.now += 16;
    x.Set(0, true, LB, 0, 32767);  // LB + stick up
    w.Step();
    CHECK_EQ(Count(actions, PadAction::VolumeUp), 1);

    x.Set(0, false);  // unplugged while holding the combo
    for (int i = 0; i < 100; ++i) {
        x.now += 16;
        w.Step();
    }
    CHECK_EQ(w.ConnectedSlot(), -1);
    CHECK_EQ(Count(actions, PadAction::VolumeUp), 1);  // no repeats while gone

    x.Set(0, true, LB, 0, 32767);  // plugged in again, combo still held
    for (int i = 0; i < 100; ++i) {
        x.now += 16;
        w.Step();
    }
    CHECK_EQ(w.ConnectedSlot(), 0);
    CHECK_EQ(Count(actions, PadAction::VolumeUp), 1);  // still held from before: not a new command

    x.Set(0, true, LB);
    x.now += 16;
    w.Step();
    x.Set(0, true, LB, 0, 32767);
    x.now += 16;
    w.Step();
    CHECK_EQ(Count(actions, PadAction::VolumeUp), 2);  // a fresh push works
}

TEST(worker_not_allowed) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    std::atomic<bool> allowed{false};
    PadWorkerHooks h = x.Hooks(actions, log);
    h.allowed = [&allowed] { return allowed.load(); };
    PadWorker w;
    w.Configure(LbConfig(), h);
    x.Set(0, true, LB);
    w.Step();
    x.Set(0, true, LB | pad::kX, 32767, 0);
    x.now += 16;
    w.Step();
    CHECK(actions.empty());
}

TEST(worker_thread_start_stop) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    std::atomic<int> started{0}, stopped{0};
    PadWorkerHooks h = x.Hooks(actions, log);
    h.nowMs = [] {
        return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    h.onThreadStart = [&started] { ++started; };
    h.onThreadStop = [&stopped] { ++stopped; };
    PadWorker w;
    w.Stop();  // stop before start: harmless
    CHECK(w.Start(LbConfig(), h));
    CHECK(!w.Start(LbConfig(), h));  // already running
    CHECK(w.Running());
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    const auto t0 = std::chrono::steady_clock::now();
    w.Stop();
    const auto took = std::chrono::steady_clock::now() - t0;
    CHECK(took < std::chrono::milliseconds(100));  // stops at once, does not wait for the next poll
    CHECK(!w.Running());
    CHECK(w.Polls() >= 3);
    CHECK_EQ(started.load(), 1);
    CHECK_EQ(stopped.load(), 1);
    w.Stop();  // twice: harmless
    CHECK_EQ(stopped.load(), 1);

    // Can be started again after a stop (plugin reloaded in the same process).
    CHECK(w.Start(LbConfig(), h));
    w.Stop();
    CHECK_EQ(started.load(), 2);
    CHECK_EQ(stopped.load(), 2);
}

TEST(worker_poll_rate) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadWorkerHooks h = x.Hooks(actions, log);
    h.nowMs = [] {
        return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    PadWorkerConfig cfg = LbConfig();
    cfg.pollHz = 60;
    PadWorker w;
    CHECK(w.Start(cfg, h));
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    w.Stop();
    const uint64_t polls = w.Polls();
    CHECK(polls >= 20 && polls <= 40);  // ~30 in half a second (timer granularity on Windows is coarse)
}

TEST(worker_rejects_incomplete_hooks) {
    PadWorker w;
    CHECK(!w.Start(LbConfig(), PadWorkerHooks{}));
    CHECK(!w.Running());
}

TEST(worker_destructor_stops_thread) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    std::atomic<int> stopped{0};
    PadWorkerHooks h = x.Hooks(actions, log);
    h.onThreadStop = [&stopped] { ++stopped; };
    {
        PadWorker w;
        CHECK(w.Start(LbConfig(), h));
    }
    CHECK_EQ(stopped.load(), 1);
}

TEST(worker_nothing_assigned_does_not_start) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadWorker w;
    CHECK(!w.Start(PadWorkerConfig{}, x.Hooks(actions, log)));  // no action assigned
    CHECK(!w.Running());
    for (int r : x.reads) CHECK_EQ(r, 0);  // the controller was never read
}

TEST(worker_left_stick) {
    FakeXInput x;
    std::vector<PadAction> actions;
    std::vector<std::string> log;
    PadBindingText t;
    t.modifier = "RB";
    t.action[PadActionIndex(PadAction::VolumeDown)] = "LS_DOWN";
    PadWorkerConfig c;
    c.pad = ParsePadBindings(t);
    PadWorker w;
    w.Configure(c, x.Hooks(actions, log));
    x.SetLeft(0, pad::kRightShoulder, 0, 0);
    w.Step();
    x.now += 16;
    w.Step();
    x.now += 16;
    x.SetLeft(0, pad::kRightShoulder, 0, -32768);  // RB + left stick down
    w.Step();
    CHECK_EQ(Count(actions, PadAction::VolumeDown), 1);
}

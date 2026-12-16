#pragma once

#include "gamepad_logic.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace ep {

// The polling loop around PadLogic: finds the controller, notices when it is unplugged or comes back, and turns the
// polls into actions. The XInput call, the "may we act now" test and the action handler are passed in, so that the loop
// can be tested without a controller and without the game.
struct PadReading {
    bool connected = false;
    uint16_t buttons = 0;
    int16_t lx = 0, ly = 0;  // raw XInput thumb values, +y = up
    int16_t rx = 0, ry = 0;
};

struct PadWorkerHooks {
    std::function<bool(int slot, PadReading& out)> read;  // false or !connected: no controller in this slot
    std::function<bool()> allowed;                        // game window in front, not paused, ...
    std::function<void(PadAction)> onAction;              // runs on the worker thread
    std::function<void()> onTick;                         // every poll, after the actions (may be empty)
    std::function<void()> onThreadStart;                  // e.g. CoInitializeEx (may be empty)
    std::function<void()> onThreadStop;
    std::function<void(const char*)> log;                 // may be empty
    std::function<uint64_t()> nowMs;                      // monotonic milliseconds
};

struct PadWorkerConfig {
    PadConfig pad;
    int slot = -1;                  // XInput user index 0..3, -1 = the first connected one
    uint32_t pollHz = 60;
    uint32_t probeIntervalMs = 1000;  // how often empty slots are asked (XInput is slow for empty slots)
};

class PadWorker {
public:
    PadWorker() = default;
    ~PadWorker() { Stop(); }
    PadWorker(const PadWorker&) = delete;
    PadWorker& operator=(const PadWorker&) = delete;

    // Starts the thread. False if it already runs, the hooks are incomplete or no action is assigned.
    bool Start(const PadWorkerConfig& cfg, PadWorkerHooks hooks);
    // Stops and joins the thread; safe to call any number of times, also without Start.
    void Stop();
    bool Running() const { return running_.load(); }

    // One poll, without a thread (tests; also what the thread calls).
    void Configure(const PadWorkerConfig& cfg, PadWorkerHooks hooks);
    void Step();
    int ConnectedSlot() const { return connected_ ? slot_ : -1; }
    uint64_t Polls() const { return polls_.load(); }

private:
    void Run();
    void Log(const char* msg) const {
        if (hooks_.log) hooks_.log(msg);
    }

    PadWorkerConfig cfg_;
    PadWorkerHooks hooks_;
    PadLogic logic_;
    bool connected_ = false;
    int slot_ = -1;
    uint64_t nextProbeMs_ = 0;
    std::atomic<uint64_t> polls_{0};

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    std::atomic<bool> running_{false};
};

}  // namespace ep

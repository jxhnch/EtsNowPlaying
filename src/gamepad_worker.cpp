#include "gamepad_worker.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace ep {

void PadWorker::Configure(const PadWorkerConfig& cfg, PadWorkerHooks hooks) {
    cfg_ = cfg;
    cfg_.pollHz = std::clamp<uint32_t>(cfg_.pollHz, 10, 250);
    cfg_.probeIntervalMs = std::clamp<uint32_t>(cfg_.probeIntervalMs, 100, 10000);
    if (cfg_.slot > 3) cfg_.slot = -1;
    hooks_ = std::move(hooks);
    logic_.SetConfig(cfg_.pad);
    connected_ = false;
    slot_ = -1;
    nextProbeMs_ = 0;
}

void PadWorker::Step() {
    const uint64_t now = hooks_.nowMs();
    PadReading r;
    if (connected_) {
        if (!hooks_.read(slot_, r) || !r.connected) {
            char msg[96];
            snprintf(msg, sizeof(msg), "GAMEPAD controller %d disconnected", slot_ + 1);
            Log(msg);
            connected_ = false;
            logic_.Reset();         // a held combo must not continue after the controller comes back
            nextProbeMs_ = now;     // look for it again right away (and then once per probe interval)
            r = PadReading{};
        }
    }
    if (!connected_ && now >= nextProbeMs_) {
        nextProbeMs_ = now + cfg_.probeIntervalMs;
        const int first = cfg_.slot >= 0 ? cfg_.slot : 0, last = cfg_.slot >= 0 ? cfg_.slot : 3;
        for (int s = first; s <= last; ++s) {
            PadReading probe;
            if (hooks_.read(s, probe) && probe.connected) {
                connected_ = true;
                slot_ = s;
                r = probe;
                char msg[96];
                snprintf(msg, sizeof(msg), "GAMEPAD controller %d connected", s + 1);
                Log(msg);
                break;
            }
        }
    }

    PadSample sample;
    sample.timeMs = now;
    sample.connected = connected_;
    sample.allowed = connected_ && (!hooks_.allowed || hooks_.allowed());
    sample.buttons = r.buttons;
    sample.lx = NormalizeThumb(r.lx);
    sample.ly = NormalizeThumb(r.ly);
    sample.rx = NormalizeThumb(r.rx);
    sample.ry = NormalizeThumb(r.ry);
    for (PadAction a : logic_.Update(sample)) {
        if (hooks_.onAction) hooks_.onAction(a);
    }
    if (hooks_.onTick) hooks_.onTick();
    ++polls_;
}

bool PadWorker::Start(const PadWorkerConfig& cfg, PadWorkerHooks hooks) {
    if (running_.load() || thread_.joinable()) return false;
    if (!hooks.read || !hooks.nowMs) return false;
    if (!cfg.pad.Any()) return false;  // nothing assigned: the controller is not read at all
    Configure(cfg, std::move(hooks));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = false;
    }
    running_ = true;
    thread_ = std::thread([this] { Run(); });
    return true;
}

void PadWorker::Stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    running_ = false;
}

void PadWorker::Run() {
    if (hooks_.onThreadStart) hooks_.onThreadStart();
    const auto period = std::chrono::microseconds(1000000 / cfg_.pollHz);
    auto next = std::chrono::steady_clock::now();
    for (;;) {
        Step();
        next += period;
        const auto now = std::chrono::steady_clock::now();
        if (next < now) next = now;  // fell behind (debugger, sleep): no catch-up burst
        std::unique_lock<std::mutex> lock(mutex_);
        if (wake_.wait_until(lock, next, [this] { return stop_; })) break;
    }
    logic_.Reset();
    if (hooks_.onThreadStop) hooks_.onThreadStop();
}

}  // namespace ep

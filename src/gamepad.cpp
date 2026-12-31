#include "gamepad.h"

#include "app_volume.h"
#include "common.h"
#include "gamepad_worker.h"
#include "log.h"
#include "media.h"
#include "media_router.h"
#include "osd.h"
#include "player_launch.h"
#include "radio_input.h"
#include "radio_tracker.h"
#include "settings.h"
#include "source_switch.h"
#include "text_util.h"

#include <objbase.h>
#include <xinput.h>

#include <algorithm>

namespace ep {
namespace {

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

HMODULE g_xinput = nullptr;
XInputGetStateFn g_getState = nullptr;
PadWorker g_worker;
std::atomic<bool> g_gamePaused{false};

// Only used on the worker thread.
MediaRouter g_router;
SourceSwitcher g_switcher;
uint64_t g_lastRadioActiveMs = 0;
unsigned g_tick = 0;
bool g_radioWarned = false;

bool LoadXInput() {
    // xinput1_4 ships with Windows 8 and later; xinput9_1_0 is the older fallback. Both come from System32.
    for (const wchar_t* name : {L"xinput1_4.dll", L"xinput9_1_0.dll"}) {
        HMODULE m = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) continue;
        auto fn = reinterpret_cast<XInputGetStateFn>(GetProcAddress(m, "XInputGetState"));
        if (fn) {
            g_xinput = m;
            g_getState = fn;
            Logf("GAMEPAD using %ls", name);
            return true;
        }
        FreeLibrary(m);
    }
    return false;
}

// The same decision as Renderer::Frame: the radio screen stays a moment after its stream closed (station switch).
SourceState CurrentState(const MediaSnapshot& media) {
    const RadioSnapshot radio = RadioGetSnapshot();
    const uint64_t now = GetTickCount64();
    if (radio.active) g_lastRadioActiveMs = now;
    SourceState s;
    s.radioActive = radio.active;
    s.radioHolding = !radio.active && g_lastRadioActiveMs != 0 &&
                     (radio.connecting || now - g_lastRadioActiveMs < static_cast<uint64_t>(std::max(GetSettings().radioHoldMs, 0)));
    s.playerShown = media.hasSession && !media.title.empty();  // the screen shows the player (Renderer::Frame)
    s.playerSession = media.hasSession;
    s.playerPlaying = media.hasSession && media.playing;
    return s;
}

void PressRadio(RadioControl c, PadAction a) {
    const bool ok = RadioInputPress(c);
    if (!ok && !g_radioWarned) {
        g_radioWarned = true;
        Logf("GAMEPAD the radio input device is not registered by the game: radio commands are ignored");
    }
    if ((a == PadAction::VolumeUp || a == PadAction::VolumeDown) && GetSettings().gamepad.osd) {
        // The game does not tell its radio volume: the indicator shows the direction only.
        OsdShowVolume("RADIO", -1, a == PadAction::VolumeUp ? 1 : -1, !ok, GetTickCount64());
    }
}

std::string PlayerLabel(const MediaSnapshot& media) {
    if (!media.app.empty()) return ToUtf8(MediaAppLabel(media.app));
    std::string f = GetSettings().appFilter;  // the player is closed: name the one app_filter asks for
    for (auto& c : f) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    return f.empty() ? "PLAYER" : f;
}

// Sends the commands of a switch step and shows its notice.
void RunSwitchStep(const SwitchStep& step, const MediaSnapshot& media) {
    for (SwitchCommand c : step.commands) {
        Logf("GAMEPAD switch: %s", SwitchCommandName(c));
        switch (c) {
            case SwitchCommand::PausePlayer: MediaSendCommand(MediaCommand::Pause); break;
            case SwitchCommand::PlayPlayer: MediaSendCommand(MediaCommand::Play); break;
            case SwitchCommand::ToggleRadio: RadioInputPress(RadioControl::Toggle); break;
            case SwitchCommand::LaunchPlayer:
                PlayerFocusGuardArm(GetTickCount64(), 15000);
                if (!PlayerLaunch(GetSettings().appFilter)) {
                    RunSwitchStep(g_switcher.LaunchFailed(), media);  // "not available", the radio keeps playing
                    return;
                }
                break;
        }
    }
    if (step.notice == SwitchNotice::None) return;
    Logf("GAMEPAD switch: %s", SwitchNoticeName(step.notice));
    if (!GetSettings().gamepad.osd) return;
    const uint64_t now = GetTickCount64();
    switch (step.notice) {
        case SwitchNotice::ToRadio: OsdShowSource("RADIO", false, now); break;
        case SwitchNotice::ToPlayer: OsdShowSource(PlayerLabel(media), false, now); break;
        case SwitchNotice::LaunchingPlayer: OsdShowSource(PlayerLabel(media), false, now, true); break;
        case SwitchNotice::RadioUnavailable: OsdShowSource("RADIO", true, now); break;
        case SwitchNotice::PlayerUnavailable: OsdShowSource(PlayerLabel(media), true, now); break;
        default: break;
    }
}

bool RadioAvailable() { return GetSettings().gamepad.radioControl && RadioInputRegistered(); }

void Dispatch(PadAction a) {
    const GamepadSettings& g = GetSettings().gamepad;
    const MediaSnapshot media = MediaGetSnapshot();
    const SourceState state = CurrentState(media);
    if (a == PadAction::SwitchSource) {
        Logf("GAMEPAD switch_source (radio=%d hold=%d player=%d session=%d playing=%d)", state.radioActive, state.radioHolding,
             state.playerShown, state.playerSession, state.playerPlaying);
        RunSwitchStep(g_switcher.Request(state, RadioAvailable(), GetTickCount64()), media);
        return;
    }
    if (a == PadAction::PlayPause && g_switcher.InFlight()) {
        Logf("GAMEPAD play_pause ignored: a source switch is in progress");
        return;
    }
    // While a switch runs, its new source gets the commands (the state needs a moment to show it).
    const MediaTarget forced = g_switcher.Override();
    const MediaTarget target = forced != MediaTarget::None ? forced : g_router.Route(state, a);
    const bool volume = a == PadAction::VolumeUp || a == PadAction::VolumeDown;
    const int dir = a == PadAction::VolumeUp ? 1 : -1;
    Logf("GAMEPAD %s -> %s (radio=%d hold=%d player=%d playing=%d)", PadActionName(a), MediaTargetName(target), state.radioActive,
         state.radioHolding, state.playerShown, media.hasSession && media.playing);

    if (target == MediaTarget::Player) {
        switch (a) {
            case PadAction::Previous: MediaSendCommand(MediaCommand::Previous); break;
            case PadAction::Next: MediaSendCommand(MediaCommand::Next); break;
            case PadAction::PlayPause: MediaSendCommand(MediaCommand::PlayPause); break;
            case PadAction::VolumeUp:
            case PadAction::VolumeDown: {
                const int level = AppVolumeStep(media.app, GetSettings().appFilter, dir * std::clamp(g.volumeStep, 1, 50));
                if (g.osd) OsdShowVolume(ToUtf8(MediaAppLabel(media.app)), level, dir, level < 0, GetTickCount64());
                break;
            }
            default: break;
        }
    } else if (target == MediaTarget::Radio) {
        switch (a) {
            case PadAction::Previous: PressRadio(RadioControl::Previous, a); break;
            case PadAction::Next: PressRadio(RadioControl::Next, a); break;
            case PadAction::PlayPause: PressRadio(RadioControl::Toggle, a); break;
            case PadAction::VolumeUp: PressRadio(RadioControl::VolumeUp, a); break;
            case PadAction::VolumeDown: PressRadio(RadioControl::VolumeDown, a); break;
            default: break;
        }
    } else if (volume && g.osd) {
        OsdShowVolume("NO SOURCE", -1, dir, true, GetTickCount64());
    }
}

// Keeps the radio "holding" state (station switch) up to date between commands, like the renderer does every frame,
// and follows a source switch until the state confirms it.
void Tick() {
    if (++g_tick % 6 != 0) return;
    const MediaSnapshot media = MediaGetSnapshot();
    const SourceState state = CurrentState(media);
    RunSwitchStep(g_switcher.Update(state, GetTickCount64()), media);
    PlayerFocusGuard(GetTickCount64());
}

}  // namespace

void GamepadSetGamePaused(bool paused) {
    if (g_gamePaused.exchange(paused) != paused) Logf("GAMEPAD game %s", paused ? "paused" : "running");
}

void GamepadStart() {
    const GamepadSettings& g = GetSettings().gamepad;
    PadBindingText text;
    text.modifier = g.modifier;
    text.action[PadActionIndex(PadAction::PlayPause)] = g.playPause;
    text.action[PadActionIndex(PadAction::VolumeUp)] = g.volumeUp;
    text.action[PadActionIndex(PadAction::VolumeDown)] = g.volumeDown;
    text.action[PadActionIndex(PadAction::Previous)] = g.previous;
    text.action[PadActionIndex(PadAction::Next)] = g.next;
    text.action[PadActionIndex(PadAction::SwitchSource)] = g.switchSource;
    std::vector<std::string> problems;
    PadWorkerConfig cfg;
    cfg.pad = ParsePadBindings(text, &problems);
    for (const std::string& p : problems) Logf("GAMEPAD %s", p.c_str());
    if (!cfg.pad.Any()) {
        Logf("GAMEPAD off (no action assigned in [gamepad])");
        return;
    }
    if (!g_getState && !LoadXInput()) {
        Logf("GAMEPAD XInput is not available, gamepad control is off");
        return;
    }

    cfg.pad.activate = g.activatePercent / 100.0f;
    cfg.pad.release = g.releasePercent / 100.0f;
    cfg.pad.repeatDelayMs = static_cast<uint32_t>(std::max(g.repeatDelayMs, 0));
    cfg.pad.repeatIntervalMs = static_cast<uint32_t>(std::max(g.repeatIntervalMs, 0));
    cfg.pad.Sanitize();
    cfg.slot = g.controller;
    cfg.pollHz = static_cast<uint32_t>(std::max(g.pollHz, 1));

    RouterOptions ro;
    ro.radioControl = g.radioControl;
    ro.idlePlayRadio = g.idlePlayRadio;
    g_router = MediaRouter(ro);
    SwitchOptions so;
    so.launchPlayer = g.launchPlayer;
    g_switcher = SourceSwitcher(so);
    g_lastRadioActiveMs = 0;
    g_tick = 0;
    g_radioWarned = false;

    PadWorkerHooks hooks;
    hooks.read = [](int slot, PadReading& out) {
        XINPUT_STATE st{};
        if (g_getState(static_cast<DWORD>(slot), &st) != ERROR_SUCCESS) return false;
        out.connected = true;
        out.buttons = st.Gamepad.wButtons;
        out.lx = st.Gamepad.sThumbLX;
        out.ly = st.Gamepad.sThumbLY;
        out.rx = st.Gamepad.sThumbRX;
        out.ry = st.Gamepad.sThumbRY;
        return true;
    };
    hooks.allowed = [] {
        // Never while another window is in front: the player may be using the controller there.
        if (!ForegroundIsUs()) return false;
        return !(GetSettings().gamepad.ignoreWhenPaused && g_gamePaused.load());
    };
    hooks.onAction = Dispatch;
    hooks.onTick = Tick;
    hooks.onThreadStart = [] { CoInitializeEx(nullptr, COINIT_MULTITHREADED); };
    hooks.onThreadStop = [] { CoUninitialize(); };
    hooks.log = [](const char* msg) { Logf("%s", msg); };
    hooks.nowMs = [] { return static_cast<uint64_t>(GetTickCount64()); };

    const bool started = g_worker.Start(cfg, std::move(hooks));
    Logf("GAMEPAD %s: %s, stick %.0f%%/%.0f%%, repeat %u/%u ms, tap < %u ms, %u Hz, launch_player %s, radio input %s",
         started ? "started" : "not started", PadBindingsSummary(cfg.pad).c_str(), cfg.pad.activate * 100, cfg.pad.release * 100,
         cfg.pad.repeatDelayMs, cfg.pad.repeatIntervalMs, cfg.pad.tapMs, cfg.pollHz, g.launchPlayer ? "on" : "off",
         RadioInputRegistered() ? "registered" : "not registered (yet)");
}

void GamepadStop() {
    g_worker.Stop();
    OsdClear();
    if (g_xinput) {
        FreeLibrary(g_xinput);
        g_xinput = nullptr;
        g_getState = nullptr;
    }
}

}  // namespace ep

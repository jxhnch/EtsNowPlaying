#pragma once
#include "common.h"

namespace ep {

// [gamepad]: media control with an XInput controller. Every action has its own button or stick direction, all empty by
// default: with nothing assigned the controller is not read, no radio command is sent and no input device registered.
struct GamepadSettings {
    std::string modifier;             // modifier: optional button(s) to hold, e.g. RB, LB, LB+RB
    std::string playPause;            // play_pause, volume_up, volume_down, previous, next: one button or stick
    std::string volumeUp;             //   direction each (X, DPAD_UP, RS_UP, LS_DOWN, ...); the modifier itself = a tap of it
    std::string volumeDown;
    std::string previous;
    std::string next;
    std::string switchSource;         // switch_source: switches between the music app and the game's radio
    int controller = -1;              // controller: XInput slot 1..4, 0 = the first one that is connected
    int pollHz = 60;                  // poll_hz
    int activatePercent = 65;         // stick_activate: stick travel that triggers a direction
    int releasePercent = 25;          // stick_release: stick travel under which the direction is let go
    int volumeStep = 5;               // volume_step: percent per step (player volume)
    int repeatDelayMs = 400;          // repeat_delay_ms: volume repeats after holding this long
    int repeatIntervalMs = 150;       // repeat_interval_ms: then every this many milliseconds
    bool ignoreWhenPaused = true;     // ignore_when_paused: not while the game is paused (menus)
    bool radioControl = true;         // radio_control: commands may go to the game's radio
    bool idlePlayRadio = true;        // idle_play_radio: nothing to control -> play/pause switches the radio on
    bool osd = true;                  // osd: volume indicator on the cabin screen
    int osdMs = 2000;                 // osd_ms
    bool launchPlayer = false;        // launch_player: switch_source to a closed Spotify starts it (minimized)
};

// User settings from <plugin folder>\EtsNowPlaying.ini. Missing keys are added with their defaults.
struct Settings {
    bool flipVertical = true;       // [screen] flip_vertical: the game samples the screen texture upside down
    std::string appFilter = "spotify";  // [media] app_filter: only show media from apps containing this text ("" = any)
    bool coverLookup = true;        // [radio] cover_lookup: look up song covers and station logos online
    bool logoOnly = false;          // [radio] cover_mode=logo: always the station logo (or your own picture), never a song cover
    int radioStaleMs = 2500;        // [radio] pause_after_ms: no stream data for this long = radio paused
    int radioHoldMs = 600;          // [radio] switch_hold_ms: keep the radio screen this long after a stream ends
    bool touch = true;              // [touch] enabled: click the buttons on the screen with the mouse
    int autoFit = 1;                // [screen] auto_fit: 0 off, 1 fit the picture to each truck's display, 2 measure only
    bool extraSources = true;       // [radio] extra_sources: use the optional EtsNowPlaying.sources.ini
    GamepadSettings gamepad;
};

void LoadSettings(const std::wstring& dir);
// At least one gamepad action assigned and radio_control on, read straight from the INI in `dir` (the input init can
// run before LoadSettings). False when the file or the keys are missing.
bool GamepadRadioWanted(const std::wstring& dir);
const Settings& GetSettings();

}  // namespace ep

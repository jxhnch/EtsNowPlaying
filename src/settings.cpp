#include "settings.h"

#include "gamepad_logic.h"
#include "log.h"

#include <cstdio>

namespace ep {
namespace {

Settings g_settings;

void EnsureKey(const std::wstring& ini, const wchar_t* section, const wchar_t* key, const wchar_t* value) {
    wchar_t buf[8];
    GetPrivateProfileStringW(section, key, L"\x01", buf, 8, ini.c_str());
    if (buf[0] == L'\x01') WritePrivateProfileStringW(section, key, value, ini.c_str());
}

// INI value as ASCII (button names); anything else becomes '?', which no name matches.
std::string ReadAscii(const std::wstring& ini, const wchar_t* section, const wchar_t* key) {
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(section, key, L"", buf, 64, ini.c_str());
    std::string out;
    for (const wchar_t* p = buf; *p; ++p) out.push_back(*p < 128 ? static_cast<char>(*p) : '?');
    return out;
}

// The INI key of each action, in the order of kPadActions.
const wchar_t* ActionKey(int index) {
    static const wchar_t* const kKeys[kPadActionCount] = {L"play_pause", L"volume_up", L"volume_down", L"previous", L"next",
                                                           L"switch_source"};
    return kKeys[index];
}

// Keys of older builds that are not user settings any more: removed unless somebody changed them.
void DropIfDefault(const std::wstring& ini, const wchar_t* section, const wchar_t* key, int defaultValue) {
    const int marker = -987654;
    int v = static_cast<int>(GetPrivateProfileIntW(section, key, marker, ini.c_str()));
    if (v == defaultValue) WritePrivateProfileStringW(section, key, nullptr, ini.c_str());
}

}  // namespace

const Settings& GetSettings() { return g_settings; }

bool GamepadRadioWanted(const std::wstring& dir) {
    const std::wstring ini = dir + L"\\EtsNowPlaying.ini";
    if (GetPrivateProfileIntW(L"gamepad", L"radio_control", 1, ini.c_str()) == 0) return false;
    PadBindingText text;
    text.modifier = ReadAscii(ini, L"gamepad", L"modifier");
    for (int i = 0; i < kPadActionCount; ++i) text.action[i] = ReadAscii(ini, L"gamepad", ActionKey(i));
    return ParsePadBindings(text).Any();
}

void LoadSettings(const std::wstring& dir) {
    std::wstring ini = dir + L"\\EtsNowPlaying.ini";
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) {
        FILE* f = _wfopen(ini.c_str(), L"wb");
        if (f) {
            const char text[] =
                "; EtsNowPlaying settings\r\n"
                "\r\n"
                "[screen]\r\n"
                "; 1 = flip the picture vertically. Set to 0 if the screen is upside down.\r\n"
                "flip_vertical=1\r\n"
                "; 1 = fit the picture to the shape of each vehicle's display. 0 = off (plain mapping). 2 = only measure and log.\r\n"
                "auto_fit=1\r\n"
                "\r\n"
                "[media]\r\n"
                "; Only show media from apps whose name contains this text. Empty = any player.\r\n"
                "app_filter=spotify\r\n"
                "\r\n"
                "[radio]\r\n"
                "; 1 = look up song covers and station logos online (iTunes, Deezer, radio-browser.info). 0 = off.\r\n"
                "cover_lookup=1\r\n"
                "; cover = song covers (the station's logo when none is found). logo = always the station's logo, never a song cover.\r\n"
                "; Own pictures for stations: put Station Name.png into the folder logos\\custom next to this file.\r\n"
                "cover_mode=cover\r\n"
                "; 1 = use the optional file EtsNowPlaying.sources.ini (extra song sources for stations that only send a show name).\r\n"
                "; 0 = never use it.\r\n"
                "extra_sources=1\r\n"
                "\r\n"
                "[touch]\r\n"
                "; 1 = the buttons on the screen can be clicked with the mouse.\r\n"
                "enabled=1\r\n"
                "\r\n"
                "[gamepad]\r\n"
                "; Media control with an XInput gamepad. Give each action a button or a stick direction; with nothing\r\n"
                "; set the controller is not read. Restart the game after a change. See docs/GAMEPAD.md.\r\n"
                "; Buttons: A B X Y LB RB BACK START LS RS DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT\r\n"
                "; Stick directions: LS_UP LS_DOWN LS_LEFT LS_RIGHT RS_UP RS_DOWN RS_LEFT RS_RIGHT\r\n"
                "; modifier (optional): button(s) to hold for the actions, several with + (LB+RB). An action set to the\r\n"
                "; modifier itself reacts to a short tap of it. The game still sees the same buttons.\r\n"
                "modifier=\r\n"
                "play_pause=\r\n"
                "volume_up=\r\n"
                "volume_down=\r\n"
                "previous=\r\n"
                "next=\r\n"
                "; Switches between the music app and the game's radio: the one that plays pauses, the other starts.\r\n"
                "switch_source=\r\n"
                "; XInput controller 1..4, 0 = the first one that is connected.\r\n"
                "controller=0\r\n"
                "poll_hz=60\r\n"
                "; Stick travel in percent: a direction counts above stick_activate and ends below stick_release.\r\n"
                "stick_activate=65\r\n"
                "stick_release=25\r\n"
                "; Volume of the music app in percent per step, repeated while the stick is held.\r\n"
                "volume_step=5\r\n"
                "repeat_delay_ms=400\r\n"
                "repeat_interval_ms=150\r\n"
                "; Only while the game window is in front. 1 = also not while the game is paused.\r\n"
                "ignore_when_paused=1\r\n"
                "; 1 = the gamepad also controls the game's radio. If the radio reacts twice, remove the gamepad radio\r\n"
                ";     bindings in the game's Options > Controls (see docs/GAMEPAD.md). 0 = never control the radio.\r\n"
                "radio_control=1\r\n"
                "; 1 = when nothing plays and no music app is open, play/pause switches the game's radio on.\r\n"
                "idle_play_radio=1\r\n"
                "; Volume indicator on the cabin screen, shown for osd_ms milliseconds.\r\n"
                "osd=1\r\n"
                "osd_ms=2000\r\n"
                "; 1 = switch_source to Spotify while it is closed starts it, minimized. 0 = \"not available\".\r\n"
                "launch_player=0\r\n";
            fwrite(text, 1, sizeof(text) - 1, f);
            fclose(f);
        }
    }
    // Upgrades from older builds.
    EnsureKey(ini, L"screen", L"flip_vertical", L"1");
    EnsureKey(ini, L"screen", L"auto_fit", L"1");
    EnsureKey(ini, L"media", L"app_filter", L"spotify");
    EnsureKey(ini, L"radio", L"cover_lookup", L"1");
    EnsureKey(ini, L"radio", L"cover_mode", L"cover");
    EnsureKey(ini, L"radio", L"extra_sources", L"1");
    EnsureKey(ini, L"touch", L"enabled", L"1");
    EnsureKey(ini, L"gamepad", L"modifier", L"");
    EnsureKey(ini, L"gamepad", L"play_pause", L"");
    EnsureKey(ini, L"gamepad", L"volume_up", L"");
    EnsureKey(ini, L"gamepad", L"volume_down", L"");
    EnsureKey(ini, L"gamepad", L"previous", L"");
    EnsureKey(ini, L"gamepad", L"next", L"");
    EnsureKey(ini, L"gamepad", L"switch_source", L"");
    EnsureKey(ini, L"gamepad", L"controller", L"0");
    EnsureKey(ini, L"gamepad", L"poll_hz", L"60");
    EnsureKey(ini, L"gamepad", L"stick_activate", L"65");
    EnsureKey(ini, L"gamepad", L"stick_release", L"25");
    EnsureKey(ini, L"gamepad", L"volume_step", L"5");
    EnsureKey(ini, L"gamepad", L"repeat_delay_ms", L"400");
    EnsureKey(ini, L"gamepad", L"repeat_interval_ms", L"150");
    EnsureKey(ini, L"gamepad", L"ignore_when_paused", L"1");
    EnsureKey(ini, L"gamepad", L"radio_control", L"1");
    EnsureKey(ini, L"gamepad", L"idle_play_radio", L"1");
    EnsureKey(ini, L"gamepad", L"osd", L"1");
    EnsureKey(ini, L"gamepad", L"osd_ms", L"2000");
    EnsureKey(ini, L"gamepad", L"launch_player", L"0");
    WritePrivateProfileStringW(L"beta", L"touch", nullptr, ini.c_str());
    WritePrivateProfileStringW(L"radio", L"stale_ms", nullptr, ini.c_str());
    WritePrivateProfileStringW(L"radio", L"hold_ms", nullptr, ini.c_str());
    DropIfDefault(ini, L"radio", L"pause_after_ms", 2500);
    DropIfDefault(ini, L"radio", L"switch_hold_ms", 600);
    DropIfDefault(ini, L"features", L"force_stage", -1);

    g_settings.flipVertical = GetPrivateProfileIntW(L"screen", L"flip_vertical", 1, ini.c_str()) != 0;
    g_settings.coverLookup = GetPrivateProfileIntW(L"radio", L"cover_lookup", 1, ini.c_str()) != 0;
    {
        wchar_t mode[16] = {};
        GetPrivateProfileStringW(L"radio", L"cover_mode", L"cover", mode, 16, ini.c_str());
        g_settings.logoOnly = _wcsicmp(mode, L"logo") == 0;
    }
    g_settings.radioStaleMs = static_cast<int>(GetPrivateProfileIntW(L"radio", L"pause_after_ms", 2500, ini.c_str()));
    g_settings.radioHoldMs = static_cast<int>(GetPrivateProfileIntW(L"radio", L"switch_hold_ms", 600, ini.c_str()));
    g_settings.extraSources = GetPrivateProfileIntW(L"radio", L"extra_sources", 1, ini.c_str()) != 0;
    g_settings.touch = GetPrivateProfileIntW(L"touch", L"enabled", 1, ini.c_str()) != 0;
    g_settings.autoFit = static_cast<int>(GetPrivateProfileIntW(L"screen", L"auto_fit", 1, ini.c_str()));

    wchar_t filter[128] = {};
    GetPrivateProfileStringW(L"media", L"app_filter", L"spotify", filter, 128, ini.c_str());
    int n = WideCharToMultiByte(CP_UTF8, 0, filter, -1, nullptr, 0, nullptr, nullptr);
    std::string f(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, filter, -1, f.data(), n, nullptr, nullptr);
    for (auto& c : f) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    g_settings.appFilter = f;

    {
        GamepadSettings& g = g_settings.gamepad;
        const wchar_t* s = L"gamepad";
        auto Int = [&](const wchar_t* key, int def) { return static_cast<int>(GetPrivateProfileIntW(s, key, def, ini.c_str())); };
        g.modifier = ReadAscii(ini, s, L"modifier");
        g.playPause = ReadAscii(ini, s, L"play_pause");
        g.volumeUp = ReadAscii(ini, s, L"volume_up");
        g.volumeDown = ReadAscii(ini, s, L"volume_down");
        g.previous = ReadAscii(ini, s, L"previous");
        g.next = ReadAscii(ini, s, L"next");
        g.switchSource = ReadAscii(ini, s, L"switch_source");
        g.controller = Int(L"controller", 0) - 1;  // 1..4 in the file, slot 0..3 (or -1 = any) inside
        g.pollHz = Int(L"poll_hz", 60);
        g.activatePercent = Int(L"stick_activate", 65);
        g.releasePercent = Int(L"stick_release", 25);
        g.volumeStep = Int(L"volume_step", 5);
        g.repeatDelayMs = Int(L"repeat_delay_ms", 400);
        g.repeatIntervalMs = Int(L"repeat_interval_ms", 150);
        g.ignoreWhenPaused = Int(L"ignore_when_paused", 1) != 0;
        g.radioControl = Int(L"radio_control", 1) != 0;
        g.idlePlayRadio = Int(L"idle_play_radio", 1) != 0;
        g.osd = Int(L"osd", 1) != 0;
        g.osdMs = Int(L"osd_ms", 2000);
        g.launchPlayer = Int(L"launch_player", 0) != 0;
        Logf("SETTINGS gamepad modifier='%s' play_pause='%s' volume_up='%s' volume_down='%s' previous='%s' next='%s' "
             "switch_source='%s' controller=%d poll_hz=%d stick=%d/%d%% step=%d%% repeat=%d/%dms paused=%d radio=%d idle_radio=%d "
             "osd=%d/%dms launch_player=%d",
             g.modifier.c_str(), g.playPause.c_str(), g.volumeUp.c_str(), g.volumeDown.c_str(), g.previous.c_str(), g.next.c_str(),
             g.switchSource.c_str(), g.controller + 1, g.pollHz, g.activatePercent, g.releasePercent, g.volumeStep, g.repeatDelayMs,
             g.repeatIntervalMs, g.ignoreWhenPaused, g.radioControl, g.idlePlayRadio, g.osd, g.osdMs, g.launchPlayer);
    }

    Logf("SETTINGS flip_vertical=%d auto_fit=%d app_filter='%s' cover_lookup=%d cover_mode=%s touch=%d", g_settings.flipVertical,
         g_settings.autoFit, g_settings.appFilter.c_str(), g_settings.coverLookup, g_settings.logoOnly ? "logo" : "cover", g_settings.touch);
}

}  // namespace ep

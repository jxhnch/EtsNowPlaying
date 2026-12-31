#include "player_launch.h"

#include "app_match.h"
#include "log.h"
#include "text_util.h"

#include <windows.h>
#include <shobjidl.h>

#include <algorithm>

namespace ep {
namespace {

HWND g_gameWindow = nullptr;  // the game window at launch time (the gamepad only acts while it is in front)
uint64_t g_guardUntilMs = 0;

std::wstring EnvPath(const wchar_t* var, const wchar_t* rest) {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(var, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    return std::wstring(buf) + rest;
}

bool FileExists(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// Only fixed, known locations are started (never a path from the settings or the PATH search), with a fixed argument,
// without a shell, without inherited handles and in the app's own folder (not the game's).
bool StartMinimized(const std::wstring& exe) {
    std::wstring cmd = L"\"" + exe + L"\" --minimized";
    const std::wstring folder = exe.substr(0, exe.find_last_of(L'\\'));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &si, &pi)) {
        Logf("PLAYER launch %ls failed (%lu)", exe.c_str(), GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    Logf("PLAYER launched %ls --minimized", exe.c_str());
    return true;
}

bool ActivateStoreApp() {
    IApplicationActivationManager* mgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&mgr));
    if (FAILED(hr)) {
        Logf("PLAYER activation manager not available (0x%08lx)", static_cast<unsigned long>(hr));
        return false;
    }
    DWORD pid = 0;
    hr = mgr->ActivateApplication(L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify", L"--minimized", AO_NOERRORUI, &pid);
    mgr->Release();
    Logf("PLAYER activate Store Spotify -> 0x%08lx", static_cast<unsigned long>(hr));
    return SUCCEEDED(hr);
}

bool IsSpotifyWindow(HWND w) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    wchar_t path[MAX_PATH];
    DWORD len = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(h, 0, path, &len) != 0;
    CloseHandle(h);
    return ok && FileNameLower(ToUtf8(std::wstring(path, len))) == "spotify.exe";
}

}  // namespace

bool PlayerLaunch(const std::string& appFilter) {
    std::string f = appFilter;
    std::transform(f.begin(), f.end(), f.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    if (!f.empty() && f.find("spotify") == std::string::npos) {
        Logf("PLAYER launch: only Spotify can be started (app_filter='%s')", appFilter.c_str());
        return false;
    }
    const std::wstring desktop = EnvPath(L"APPDATA", L"\\Spotify\\Spotify.exe");
    if (!desktop.empty() && FileExists(desktop) && StartMinimized(desktop)) return true;
    // Store version: its app execution alias takes command line arguments like the desktop exe.
    const std::wstring alias = EnvPath(L"LOCALAPPDATA", L"\\Microsoft\\WindowsApps\\Spotify.exe");
    if (!alias.empty() && FileExists(alias) && StartMinimized(alias)) return true;
    return ActivateStoreApp();
}

void PlayerFocusGuardArm(uint64_t nowMs, uint32_t guardMs) {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    g_gameWindow = pid == GetCurrentProcessId() ? fg : nullptr;
    g_guardUntilMs = g_gameWindow && guardMs ? nowMs + guardMs : 0;
}

void PlayerFocusGuard(uint64_t nowMs) {
    if (!g_guardUntilMs) return;
    if (nowMs >= g_guardUntilMs || !IsWindow(g_gameWindow)) {
        g_guardUntilMs = 0;
        return;
    }
    HWND fg = GetForegroundWindow();
    if (!fg || !IsSpotifyWindow(fg)) return;
    // Minimizing the window that stole the focus hands it back to the window below it, the game; SetForegroundWindow
    // alone is often refused for a process in the background.
    ShowWindowAsync(fg, SW_MINIMIZE);
    SetForegroundWindow(g_gameWindow);
    Logf("PLAYER window took the focus: minimized, game window back in front");
}

}  // namespace ep

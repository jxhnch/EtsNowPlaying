#include "app_volume.h"

#include "app_match.h"
#include "common.h"
#include "log.h"
#include "text_util.h"

#include <appmodel.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace ep {
namespace {

using Microsoft::WRL::ComPtr;

struct ProcessInfo {
    std::string exePath;  // UTF-8
    std::string aumid;    // UTF-8, empty for desktop apps
};

ProcessInfo QueryProcess(DWORD pid) {
    ProcessInfo info;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return info;
    wchar_t path[MAX_PATH * 2];
    DWORD size = static_cast<DWORD>(std::size(path));
    if (QueryFullProcessImageNameW(h, 0, path, &size)) info.exePath = ToUtf8(std::wstring(path, size));
    wchar_t aumid[APPLICATION_USER_MODEL_ID_MAX_LENGTH];
    UINT32 len = static_cast<UINT32>(std::size(aumid));
    if (GetApplicationUserModelId(h, &len, aumid) == ERROR_SUCCESS && len > 1) info.aumid = ToUtf8(std::wstring(aumid, len - 1));
    CloseHandle(h);
    return info;
}

struct Candidate {
    ComPtr<ISimpleAudioVolume> volume;
    bool exact = false;
    bool active = false;  // the session is playing sound right now
};

}  // namespace

int AppVolumeStep(const std::string& mediaAppId, const std::string& filter, int deltaPercent) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(hr)) {
        Logf("VOLUME no device enumerator: 0x%08lx", static_cast<unsigned long>(hr));
        return -1;
    }
    ComPtr<IMMDeviceCollection> devices;
    if (FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devices.GetAddressOf()))) return -1;
    UINT deviceCount = 0;
    devices->GetCount(&deviceCount);

    std::map<DWORD, ProcessInfo> processes;
    std::vector<Candidate> candidates;
    for (UINT d = 0; d < deviceCount; ++d) {
        ComPtr<IMMDevice> device;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        if (FAILED(devices->Item(d, device.GetAddressOf())) ||
            FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(manager.GetAddressOf()))) ||
            FAILED(manager->GetSessionEnumerator(sessions.GetAddressOf()))) {
            continue;
        }
        int count = 0;
        sessions->GetCount(&count);
        for (int i = 0; i < count; ++i) {
            ComPtr<IAudioSessionControl> control;
            ComPtr<IAudioSessionControl2> control2;
            if (FAILED(sessions->GetSession(i, control.GetAddressOf())) || FAILED(control.As(&control2))) continue;
            if (control2->IsSystemSoundsSession() == S_OK) continue;
            DWORD pid = 0;
            if (FAILED(control2->GetProcessId(&pid)) || pid == 0) continue;  // also fails for cross-process sessions
            auto it = processes.find(pid);
            if (it == processes.end()) it = processes.emplace(pid, QueryProcess(pid)).first;
            const ProcessInfo& p = it->second;
            const bool exact = AudioSessionMatchesApp(mediaAppId, p.exePath, p.aumid);
            if (!exact && !AudioSessionMatchesFilter(filter, p.exePath)) continue;
            Candidate c;
            c.exact = exact;
            AudioSessionState state = AudioSessionStateInactive;
            c.active = SUCCEEDED(control2->GetState(&state)) && state == AudioSessionStateActive;
            if (FAILED(control.As(&c.volume))) continue;
            candidates.push_back(std::move(c));
        }
    }

    // Exact matches only, if there are any: the filter is only the fallback.
    const bool anyExact = std::any_of(candidates.begin(), candidates.end(), [](const Candidate& c) { return c.exact; });
    if (anyExact) {
        candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [](const Candidate& c) { return !c.exact; }),
                         candidates.end());
    }
    if (candidates.empty()) {
        Logf("VOLUME no audio session for '%s' (filter '%s')", mediaAppId.c_str(), filter.c_str());
        return -1;
    }
    // The playing session tells the current level (an app can have several, e.g. one per device).
    std::stable_partition(candidates.begin(), candidates.end(), [](const Candidate& c) { return c.active; });
    float current = 0;
    if (FAILED(candidates.front().volume->GetMasterVolume(&current))) current = 0;
    const int level = std::clamp(static_cast<int>(std::lround(current * 100.0f)) + deltaPercent, 0, 100);
    int changed = 0;
    for (const Candidate& c : candidates) {
        if (SUCCEEDED(c.volume->SetMasterVolume(level / 100.0f, nullptr))) ++changed;
        if (deltaPercent > 0) c.volume->SetMute(FALSE, nullptr);  // turning it up should make it audible
    }
    Logf("VOLUME '%s' %d%% -> %d%% (%d of %zu session(s)%s)", mediaAppId.c_str(), static_cast<int>(std::lround(current * 100.0f)), level,
         changed, candidates.size(), anyExact ? "" : ", matched by app_filter");
    return level;
}

}  // namespace ep

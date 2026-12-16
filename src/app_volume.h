#pragma once

#include <string>

namespace ep {

// Changes the volume of one application in the Windows volume mixer (Core Audio, ISimpleAudioVolume of its audio
// sessions on every active output device), not the system volume.
//
// `mediaAppId` is MediaSnapshot::app (the SMTC source app id); `filter` (app_filter) is the fallback when no session
// matches the id exactly. Returns the new volume in percent, or -1 if the app has no audio session (e.g. it was never
// heard since it started). Must be called on a thread with COM initialized; it blocks for a few milliseconds.
int AppVolumeStep(const std::string& mediaAppId, const std::string& filter, int deltaPercent);

}  // namespace ep

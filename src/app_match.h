#pragma once

#include <string>

namespace ep {

// Does an audio session (its process' executable path and, for packaged apps, its AppUserModelID) belong to the media
// app that Windows reports through its media controls (GlobalSystemMediaTransportControlsSession::SourceAppUserModelId)?
//
//   "Spotify.exe"                                   desktop app: compared with the executable's file name
//   "SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify"  Store app: the package name and publisher id in its install path
//   "Chrome", "MSEdge"                              compared with the executable's name without ".exe"
//
// All strings are UTF-8; the comparison ignores ASCII case.
bool AudioSessionMatchesApp(const std::string& mediaAppId, const std::string& exePath, const std::string& processAumid);

// Weaker test, used only when no session matched exactly: the executable's file name contains `filter` (app_filter).
bool AudioSessionMatchesFilter(const std::string& filter, const std::string& exePath);

// Lower-cased file name of a path ("C:\\X\\Spotify.exe" -> "spotify.exe").
std::string FileNameLower(const std::string& path);

}  // namespace ep

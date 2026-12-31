#pragma once

#include <cstdint>
#include <string>

namespace ep {

// Starts the music app in the background (minimized, without taking the focus where possible), for the gamepad's
// source switch when the app is closed. Only Spotify is known: the desktop version (%APPDATA%\Spotify), the Microsoft
// Store version (its "Spotify.exe" app alias or its app id). Returns false when `appFilter` is not Spotify or no
// version could be started. Called on the gamepad thread (COM is initialized there).
bool PlayerLaunch(const std::string& appFilter);

// Spotify windows sometimes come to the front anyway. For `guardMs` after a launch, PlayerFocusGuard() (called
// regularly) minimizes a Spotify window that took the foreground and gives the game window back the focus.
void PlayerFocusGuardArm(uint64_t nowMs, uint32_t guardMs);
void PlayerFocusGuard(uint64_t nowMs);

}  // namespace ep

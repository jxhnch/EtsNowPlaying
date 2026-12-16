#pragma once

namespace ep {

// Gamepad media control (see gamepad_logic.h for the combos). Reads the controller with XInput on its own thread; the
// game keeps reading it as before. Settings: [gamepad] in EtsNowPlaying.ini.
void GamepadStart();
void GamepadStop();

// From the telemetry events: no commands while the game is paused (menus, loading).
void GamepadSetGamePaused(bool paused);

}  // namespace ep

#pragma once

#include "gamepad_logic.h"

namespace ep {

// Which player a gamepad command goes to: exactly the one the cabin screen shows (see Renderer::Frame), and only that
// one. The game's radio while it plays (or switches stations), otherwise the Windows media player whose track is on the
// screen, playing or paused. Nothing on the screen: play/pause may switch the radio on.
enum class MediaTarget { None, Player, Radio };
const char* MediaTargetName(MediaTarget t);

struct SourceState {
    bool radioActive = false;    // the radio stream delivers data
    bool radioHolding = false;   // the stream just closed (station switch), the screen still shows the radio
    bool playerShown = false;    // the screen shows a media player track (session with a title), playing or paused
    bool playerSession = false;  // a media session of the wanted app exists (the app is open)
    bool playerPlaying = false;  // ...and it plays
};

struct RouterOptions {
    bool radioControl = true;    // commands may go to the game's radio at all
    bool idlePlayRadio = true;   // nothing on the screen: play/pause switches the radio on
};

class MediaRouter {
public:
    explicit MediaRouter(const RouterOptions& opt = RouterOptions{}) : opt_(opt) {}
    void SetOptions(const RouterOptions& opt) { opt_ = opt; }

    MediaTarget Route(const SourceState& s, PadAction action) const;

private:
    RouterOptions opt_;
};

}  // namespace ep

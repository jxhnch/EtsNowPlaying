#include "media_router.h"

namespace ep {

const char* MediaTargetName(MediaTarget t) {
    switch (t) {
        case MediaTarget::Player: return "player";
        case MediaTarget::Radio: return "radio";
        default: return "none";
    }
}

MediaTarget MediaRouter::Route(const SourceState& s, PadAction action) const {
    if (action == PadAction::None) return MediaTarget::None;
    const MediaTarget radio = opt_.radioControl ? MediaTarget::Radio : MediaTarget::None;

    // The same order as the screen: radio first, then the media player (also when it is paused, so that play/pause
    // resumes it while the radio is off).
    if (s.radioActive || s.radioHolding) return radio;
    if (s.playerShown) return MediaTarget::Player;

    // The screen shows nothing ("Nothing playing"): only play/pause does something, it switches the game's radio on.
    if (action == PadAction::PlayPause && opt_.idlePlayRadio) return radio;
    return MediaTarget::None;
}

}  // namespace ep

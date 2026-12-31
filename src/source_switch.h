#pragma once

#include "media_router.h"

#include <cstdint>
#include <vector>

namespace ep {

// Manual switch between the media player and the game's radio (the switch_source action).
//
//   player -> radio: pause the player (if it plays), switch the radio on
//   radio -> player: switch the radio off, and once it is off, resume the player
//
// The player and the radio report their new state with a delay (the media thread polls, the radio stream has to
// connect). So a switch is a small state machine: it sends its commands once, then waits until the state confirms the
// switch (or a timeout). While it waits, the commands of the gamepad go to the new source, further switches are
// refused and play/pause is ignored, so that nothing is sent twice. A switch that does not happen in time is undone as
// far as possible, so that the previous source keeps playing and never both play.
//
// With `launchPlayer`, a switch to a closed player starts it first. The radio keeps playing (and gets the commands)
// until the player's media session shows up; then the switch goes on as usual: radio off, player on.
enum class SwitchCommand { PausePlayer, PlayPlayer, ToggleRadio, LaunchPlayer };
const char* SwitchCommandName(SwitchCommand c);

enum class SwitchNotice {
    None,
    ToRadio,            // switching to the radio (shown at once)
    ToPlayer,           // switching to the player
    LaunchingPlayer,    // the player is closed and being started
    RadioUnavailable,   // the radio cannot be controlled or did not start
    PlayerUnavailable,  // no media session (player closed) or it did not start
    Busy,               // a switch is still in progress: ignored
};
const char* SwitchNoticeName(SwitchNotice n);

struct SwitchStep {
    std::vector<SwitchCommand> commands;
    SwitchNotice notice = SwitchNotice::None;
};

struct SwitchOptions {
    uint32_t radioTimeoutMs = 8000;   // the radio stream has to deliver data within this time
    uint32_t playerTimeoutMs = 5000;  // the player has to report "playing" and the radio "off" within this time
    uint32_t settleMs = 1500;         // after the switch, until the screen shows the new source (radio hold time)
    bool launchPlayer = false;        // a closed player is started (instead of "not available")
    uint32_t launchTimeoutMs = 20000; // ...and its media session has to show up within this time
};

class SourceSwitcher {
public:
    explicit SourceSwitcher(const SwitchOptions& opt = SwitchOptions{}) : opt_(opt) {}

    // switch_source was pressed. `radioAvailable`: radio control is on and the game took the input device.
    SwitchStep Request(const SourceState& s, bool radioAvailable, uint64_t nowMs);
    // Called regularly (every few polls) with the current state.
    SwitchStep Update(const SourceState& s, uint64_t nowMs);
    // The LaunchPlayer command could not be carried out (app not installed, start refused).
    SwitchStep LaunchFailed();
    // The player is being started (its window may take the focus meanwhile).
    bool Launching() const { return phase_ == Phase::Waiting && launching_; }

    // The source the gamepad commands go to while a switch runs or settles; None = use the normal routing.
    MediaTarget Override() const { return phase_ == Phase::Idle || launching_ ? MediaTarget::None : target_; }
    // True while commands of the switch may still be on their way (play/pause would collide with them).
    bool InFlight() const { return phase_ == Phase::Waiting && !launching_; }
    void Reset();

private:
    SwitchStep Finish(SwitchStep step);

    enum class Phase { Idle, Waiting, Settling };
    SwitchOptions opt_;
    Phase phase_ = Phase::Idle;
    MediaTarget target_ = MediaTarget::None;
    uint64_t deadlineMs_ = 0;
    bool playerWasPlaying_ = false;
    bool playSent_ = false;  // radio -> player: the player was told to play (after the radio went off)
    bool launching_ = false; // radio -> player: waiting for the started player's media session
};

}  // namespace ep

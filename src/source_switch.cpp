#include "source_switch.h"

namespace ep {

const char* SwitchCommandName(SwitchCommand c) {
    switch (c) {
        case SwitchCommand::PausePlayer: return "pause_player";
        case SwitchCommand::PlayPlayer: return "play_player";
        case SwitchCommand::ToggleRadio: return "toggle_radio";
        case SwitchCommand::LaunchPlayer: return "launch_player";
    }
    return "?";
}

const char* SwitchNoticeName(SwitchNotice n) {
    switch (n) {
        case SwitchNotice::ToRadio: return "to_radio";
        case SwitchNotice::ToPlayer: return "to_player";
        case SwitchNotice::LaunchingPlayer: return "launching_player";
        case SwitchNotice::RadioUnavailable: return "radio_unavailable";
        case SwitchNotice::PlayerUnavailable: return "player_unavailable";
        case SwitchNotice::Busy: return "busy";
        default: return "none";
    }
}

void SourceSwitcher::Reset() {
    phase_ = Phase::Idle;
    target_ = MediaTarget::None;
    deadlineMs_ = 0;
    playerWasPlaying_ = false;
    playSent_ = false;
    launching_ = false;
}

SwitchStep SourceSwitcher::LaunchFailed() {
    SwitchStep step;
    if (!launching_) return step;
    step.notice = SwitchNotice::PlayerUnavailable;  // the radio keeps playing
    return Finish(step);
}

SwitchStep SourceSwitcher::Finish(SwitchStep step) {
    Reset();
    return step;
}

SwitchStep SourceSwitcher::Request(const SourceState& s, bool radioAvailable, uint64_t nowMs) {
    SwitchStep step;
    if (phase_ == Phase::Waiting) {
        step.notice = SwitchNotice::Busy;  // the previous switch is not confirmed yet: never send its commands twice
        return step;
    }
    // What is on now: right after a switch to the player the screen may still hold the radio for a moment.
    MediaTarget current = MediaTarget::None;
    if (phase_ == Phase::Settling) current = target_;
    else if (s.radioActive || s.radioHolding) current = MediaTarget::Radio;
    else if (s.playerShown) current = MediaTarget::Player;

    if (current == MediaTarget::Radio) {
        if (!radioAvailable) {
            step.notice = SwitchNotice::RadioUnavailable;  // could not switch the radio off: do not start a second source
            return step;
        }
        if (!s.playerSession) {
            if (!opt_.launchPlayer) {
                step.notice = SwitchNotice::PlayerUnavailable;  // player closed: the radio keeps playing
                return step;
            }
            // Start the player; the radio stays on until its session is there.
            step.commands = {SwitchCommand::LaunchPlayer};
            step.notice = SwitchNotice::LaunchingPlayer;
            target_ = MediaTarget::Player;
            launching_ = true;
            playSent_ = false;
            deadlineMs_ = nowMs + opt_.launchTimeoutMs;
            phase_ = Phase::Waiting;
            return step;
        }
        step.commands = {SwitchCommand::ToggleRadio};  // the player starts once the radio is off (Update)
        step.notice = SwitchNotice::ToPlayer;
        target_ = MediaTarget::Player;
        playSent_ = false;
        deadlineMs_ = nowMs + opt_.playerTimeoutMs;
    } else {
        if (!radioAvailable) {
            step.notice = SwitchNotice::RadioUnavailable;  // the player keeps playing
            return step;
        }
        playerWasPlaying_ = s.playerPlaying;
        if (s.playerPlaying) step.commands.push_back(SwitchCommand::PausePlayer);  // first, so that both never play
        step.commands.push_back(SwitchCommand::ToggleRadio);
        step.notice = SwitchNotice::ToRadio;
        target_ = MediaTarget::Radio;
        deadlineMs_ = nowMs + opt_.radioTimeoutMs;
    }
    phase_ = Phase::Waiting;
    return step;
}

SwitchStep SourceSwitcher::Update(const SourceState& s, uint64_t nowMs) {
    SwitchStep step;
    if (phase_ == Phase::Idle) return step;

    if (phase_ == Phase::Settling) {
        // Until the screen has let go of the radio (it holds it a moment after the stream closed).
        if (nowMs >= deadlineMs_ || (!s.radioActive && !s.radioHolding)) Reset();
        return step;
    }

    if (target_ == MediaTarget::Radio) {
        if (s.radioActive) {
            // Done. Pause is idempotent: if the player missed the first one it is paused now.
            if (s.playerPlaying) step.commands.push_back(SwitchCommand::PausePlayer);
            return Finish(step);  // the screen and the normal routing show the radio from now on
        }
        if (nowMs >= deadlineMs_) {
            // The radio did not start: give the player back what it had.
            if (playerWasPlaying_ && !s.playerPlaying) step.commands.push_back(SwitchCommand::PlayPlayer);
            step.notice = SwitchNotice::RadioUnavailable;
            return Finish(step);
        }
        return step;
    }

    // target_ == Player
    if (launching_) {
        if (s.playerSession) {
            // The player is up (it usually comes back paused on its last track): now the usual switch.
            launching_ = false;
            if (s.radioActive || s.radioHolding) step.commands.push_back(SwitchCommand::ToggleRadio);
            step.notice = SwitchNotice::ToPlayer;
            deadlineMs_ = nowMs + opt_.playerTimeoutMs;
        } else if (nowMs >= deadlineMs_) {
            step.notice = SwitchNotice::PlayerUnavailable;  // did not start in time: the radio keeps playing
            return Finish(step);
        }
        return step;
    }
    if (!playSent_) {
        if (!s.radioActive) {
            // The radio is off: now the player may start, so that both never play at the same time.
            step.commands.push_back(SwitchCommand::PlayPlayer);
            playSent_ = true;
            deadlineMs_ = nowMs + opt_.playerTimeoutMs;
        } else if (nowMs >= deadlineMs_) {
            step.notice = SwitchNotice::RadioUnavailable;  // the radio did not go off: it keeps playing, alone
            return Finish(step);
        }
        return step;
    }
    if (s.playerPlaying && !s.radioActive) {
        phase_ = Phase::Settling;
        deadlineMs_ = nowMs + opt_.settleMs;
        if (!s.radioHolding) Reset();
        return step;
    }
    if (nowMs >= deadlineMs_) {
        if (s.playerPlaying && s.radioActive) {
            step.commands.push_back(SwitchCommand::PausePlayer);  // the radio came back on its own: keep it alone
        } else if (!s.playerPlaying && !s.radioActive && !s.radioHolding) {
            step.commands.push_back(SwitchCommand::ToggleRadio);  // the player did not start: the radio comes back
        }
        step.notice = SwitchNotice::PlayerUnavailable;
        return Finish(step);
    }
    return step;
}

}  // namespace ep

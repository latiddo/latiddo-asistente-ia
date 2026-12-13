#include "latiddo_claude_rules.h"

namespace latiddo_claude_rules {

Output Notices::Tick(const Input& in, const Settings& s) {
    if (!started_) {
        // nothing from before: only what happens from now on
        started_ = true;
        needs_ack_ = in.needs_seq;
        done_ack_ = in.done_seq;
    }
    needs_seen_ = in.needs_seq;
    Output o;
    const bool needs_free = in.needs_free && !in.needs_stale;
    const bool needs_wanted = s.needs && in.needs_seq != needs_ack_ && in.global == CC_NEEDS;
    if (showing_ && !needs_wanted) {
        // resolved: Claude Code went on (or the setting went off, or it expired)
        showing_ = false;
        needs_ack_ = in.needs_seq;
    } else if (showing_ && !needs_free) {
        showing_ = false;  // a conversation, a Focus block, an alert, no news: it comes back afterwards
    }
    if (needs_wanted && !showing_) {
        if (needs_free) {
            showing_ = true;
            o.needs_new = true;
            o.sound = in.silence || !s.sound ? Sound::kNone : Sound::kToneNeeds;
        } else {
            o.dot = true;
        }
    }
    if (!s.needs && in.needs_seq != needs_ack_) {
        needs_ack_ = in.needs_seq;  // off: never kept for later
    }
    o.needs = showing_;

    // "Listo": now or never (not kept for later, as the Pulse's Done screen)
    if (in.done_seq != done_ack_) {
        done_ack_ = in.done_seq;
        if (s.wink && in.global == CC_DONE && in.done_fresh && in.free && in.face && !in.dimmed && !showing_) {
            o.wink = true;
            // its own tone with "... con sonido" (0.6.12), never in silence mode
            if (o.sound == Sound::kNone && !in.silence && s.sound) {
                o.sound = Sound::kToneDone;
            }
        }
    }
    o.working = s.working && in.global == CC_WORKING && in.free && in.screen != Screen::kOther && !showing_;
    return o;
}

bool Notices::Dismiss() {
    if (!showing_) {
        return false;
    }
    showing_ = false;
    needs_ack_ = needs_seen_;
    return true;
}

bool AtNight(int minute, int start, int end) {
    if (minute < 0 || start == end) {
        return false;
    }
    if (start < end) {
        return minute >= start && minute < end;
    }
    return minute >= start || minute < end;
}

bool JumpAllowed(bool silence, int minute, const Settings& s) {
    return !silence && !AtNight(minute, s.night_start, s.night_end);
}

UsageEvent Usage::Data(int session, int week, int fable, int64_t session_left, int64_t now) {
    UsageEvent e;
    const int64_t reset_at = session_left >= 0 ? now + session_left : -1;
    if (known_) {
        // Fable only from one value to another (0.6.14): with the two scripts of the bridge it
        // comes and goes, and that is not a change
        const bool fable_changed = fable >= 0 && fable_ >= 0 && fable != fable_;
        e.changed = session != session_ || week != week_ || fable_changed;
        const bool later_reset = reset_at >= 0 && reset_at_ >= 0 && reset_at - reset_at_ > kNewSessionSeconds;
        const bool dropped = session <= session_ - kNewSessionDrop;
        if (later_reset || dropped) {
            warned_first_ = false;   // a new session
            warned_second_ = false;
            peak_ = 0;
        }
    }
    known_ = true;
    session_ = session;
    week_ = week;
    if (fable >= 0) {
        fable_ = fable;  // the last value sent (not lost when a data comes without it)
    }
    if (session > peak_) {
        peak_ = session;
    }
    if (reset_at >= 0) {
        reset_at_ = reset_at;
        // 0.6.13: «Ya tienes Claude otra vez» only after a session that reached kWarnSecond (90 %)
        back_armed_ = peak_ >= kWarnSecond;
    }
    if (session >= kWarnSecond && !warned_second_) {
        e.warn_second = true;
        warned_second_ = true;
        warned_first_ = true;   // 90 already says it: no 80 afterwards
    } else if (session >= kWarnFirst && !warned_first_) {
        e.warn_first = true;
        warned_first_ = true;
    }
    return e;
}

bool Usage::SessionBack(int64_t now) {
    if (!back_armed_ || reset_at_ < 0 || now < reset_at_) {
        return false;
    }
    back_armed_ = false;
    warned_first_ = false;   // the next session
    warned_second_ = false;
    peak_ = 0;
    return true;
}

bool JumpBeep::At(int session) {
    if (session < 0) {
        return false;
    }
    if (last_ < 0 || session - last_ >= kJumpBeepPoints) {
        last_ = session;
        return true;
    }
    if (session < last_) {
        last_ = session;  // a new session: counted from here
    }
    return false;
}

std::string WarnText(int percent) {
    return "Llevas el " + std::to_string(percent) + " % de Claude";
}

}  // namespace latiddo_claude_rules

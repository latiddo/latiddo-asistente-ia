#ifndef LATIDDO_CLAUDE_RULES_H
#define LATIDDO_CLAUDE_RULES_H

#include <cstdint>
#include <string>

#include "latiddo_cc_core.h"

// When the robot shows each Claude notice: plain C++ (no ESP-IDF, no LVGL), unit-tested on the PC
// (tests/claude_rules_test.cc). latiddo_claude feeds it and LatiddoDisplay does what it says.
//
// Claude Code (the hooks, latiddo_cc_core.h, as on the Pulse):
// - "Claude te necesita": full screen when the screen is free for it (standby, the face or an
//   info screen, or the Focus break; never a Focus block, a conversation or an alert);
//   otherwise a small dot in a corner and the
//   notice comes when the screen is free again, if Claude Code still needs you. It goes with one
//   click (Dismiss, not announced on screen) or when Claude Code goes on (working, done, end, or
//   it expires). Its own tone when it appears ("... con sonido", on by default; off: no sound),
//   never in silence mode.
// - "Listo": the winking face for kWinkMs with "Claude Code · listo" at the bottom, only on the
//   face, with the screen awake and the done at most kDoneFreshMs old: never kept for later (as
//   the Pulse's Done screen).
// - "Trabajando": small text at the very bottom while Claude Code works, on the face and on the
//   Claude screen (the double press's or the standby one), never over the other info screens;
//   on by default since 0.6.15 (NVS keeps the choice of whoever saved these settings).
//   0.6.15: the automatic turns (the bridge 1.4's "auto") do not count: Input::global comes from
//   latiddo_claude_extras::Extras::Global, not ccGlobal.
// Usage (the bridge's /api/claude data, Usage):
// - a notice at 80 % and at 90 % of the session, once per session (90 replaces 80), at the
//   bottom of the face (the place of "trabajando");
// - "Ya tienes Claude otra vez" once when the session reset time passes, if it had any use;
// - "changed": the session or week differs from the last data (not a heartbeat), or Fable went
//   from one value to another (0.6.14, as the Pulse: its appearing or going does not count, the
//   status line does not send it), for «Mostrar Claude cuando cambie el uso»;
// - that screen never in silence mode nor at night (JumpAllowed, 0.6.14).
namespace latiddo_claude_rules {

constexpr uint32_t kDoneFreshMs = 10 * 1000;
constexpr uint32_t kWinkMs = 3000;
constexpr uint32_t kNeedsStaleMs = 10 * 60 * 1000;  // "te necesita" whose session has not been heard
                                                     // of this long: only the dot in the corner
constexpr uint32_t kBlinkMs = 500;         // "Claude te necesita": bright / dim every 0.5 s (the Pulse's CC_BLINK_MS)
constexpr int kWarnFirst = 80;
constexpr int kWarnSecond = 90;
constexpr int64_t kNewSessionSeconds = 30 * 60;  // a reset time this much later: a new session
constexpr int kNewSessionDrop = 30;              // or the session % this much lower

// The settings of the portal (Ajustes → Claude), NVS in latiddo_claude
struct Settings {
    bool needs = true;     // "Claude te necesita"
    bool sound = true;     // "... con sonido" (0.6.12, NVS "sound"): each notice its own tone
                           // (latiddo_tones); off: no sound at all, only the screen. The old
                           // "voice" key (the recorded phrases, off by default) is not read
    bool wink = true;      // "Listo"
    bool working = true;   // "Trabajando" at the bottom of the face and of the Claude screen (on
                           // by default since 0.6.15)
    bool usage = true;     // notices at 80 % and 90 %
    bool back = false;     // "Ya tienes Claude otra vez"
    bool jump = true;      // «Mostrar Claude cuando cambie el uso» (on by default since 0.6.14,
                           // as the Pulse; NVS keeps the choice of whoever saved these settings)
    int night_start = 23 * 60;  // «De noche no la muestra»: minutes of the local day (0.6.14)
    int night_end = 8 * 60;
    bool jump_sound = false;  // "... con un sonido suave": a short soft beep with the jump (JumpBeep)
    bool operator==(const Settings&) const = default;
};

// What is on screen, for «trabajando» (0.6.15): the face and the Claude screen (the double
// press's or «En reposo, mostrar»'s) show it; the other info screens (Inicio, Reloj, the reminders,
// the habits) do not
enum class Screen { kFace, kClaude, kOther };

enum class Sound { kNone, kBeep, kToneNeeds, kToneDone, kToneBack, kTone80, kTone90 };

struct Input {
    CcState global = CC_NONE;    // ccGlobal() now
    uint32_t needs_seq = 0;      // CcCore::needs_seq
    uint32_t done_seq = 0;
    bool done_fresh = false;     // the last done at most kDoneFreshMs ago
    bool free = false;           // standby, standard UI, no Focus, no conversation, no alert
    bool needs_free = false;     // free for "Claude te necesita": also the Focus break
    bool needs_stale = false;    // no session in needs_you heard of for kNeedsStaleMs
                                 // (latiddo_claude_mirror.h): the dot, not the full screen (it
                                 // comes back, with its sound, when news confirm it)
    bool face = false;           // the face is what is on screen (not an info screen)
    Screen screen = Screen::kFace;  // where «trabajando» may go (0.6.15)
    bool dimmed = false;         // the battery power save dimmed the screen
    bool silence = false;
};

struct Output {
    bool needs = false;          // "Claude te necesita" on screen
    bool needs_new = false;      // ... it has just appeared (wake the screen, close info screens)
    bool dot = false;            // the small dot: a notice waits for the screen
    bool wink = false;           // start the winking face now
    bool working = false;        // «● Claude Code trabajando» at the bottom (face or Claude screen)
    Sound sound = Sound::kNone;
};

class Notices {
public:
    Output Tick(const Input& in, const Settings& s);
    bool showing() const { return showing_; }
    // One click on "Claude te necesita": it goes (until Claude Code needs you again)
    bool Dismiss();

private:
    bool started_ = false;
    bool showing_ = false;
    uint32_t needs_ack_ = 0;
    uint32_t done_ack_ = 0;
    uint32_t needs_seen_ = 0;
};

// The bridge's usage data (POST /api/claude), in the order it arrives
struct UsageEvent {
    bool warn_first = false;     // "Llevas el 80 % de Claude"
    bool warn_second = false;    // "Llevas el 90 % de Claude"
    bool changed = false;        // the values differ from the last data
};

// The night of «De noche no la muestra»: from start to end (minutes of the local day, 0-1439),
// across midnight when start > end; start == end: never night
bool AtNight(int minute, int start, int end);
// Whether the Claude screen may come now for a usage change (besides the screen being free): not
// in silence mode, not at night; minute -1: the clock is not set yet (no night then)
bool JumpAllowed(bool silence, int minute, const Settings& s);

class Usage {
public:
    // session / week / fable % (fable -1: not sent), seconds to the session reset (-1 unknown),
    // now in monotonic seconds
    UsageEvent Data(int session, int week, int fable, int64_t session_left, int64_t now);
    // Every tick: true once when the session reset time passes and the session reached 90 % or
    // more (0.6.13; before, any use): no notice and no sound after a session that stayed lower
    bool SessionBack(int64_t now);

private:
    bool known_ = false;
    int session_ = -1;
    int week_ = -1;
    int fable_ = -1;
    int64_t reset_at_ = -1;      // monotonic seconds of the session reset, -1 unknown
    bool warned_first_ = false;
    bool warned_second_ = false;
    bool back_armed_ = false;
    int peak_ = 0;               // the highest session % of this session
};

// "Saltar a la pantalla de Claude ... con un sonido suave": the beep only when the session % has
// gone up kJumpBeepPoints or more since the last time it sounded (not on every small change). The
// first jump beeps; a new session (the % lower than the reference) only takes the new value.
constexpr int kJumpBeepPoints = 5;
class JumpBeep {
public:
    // A jump to the Claude screen with the session % now: true = beep (and the new reference)
    bool At(int session);

private:
    int last_ = -1;  // the session % when it last sounded; -1 never
};

std::string WarnText(int percent);  // "Llevas el 80 % de Claude"
constexpr const char* kBackText = "Ya tienes Claude otra vez";

}  // namespace latiddo_claude_rules

#endif  // LATIDDO_CLAUDE_RULES_H

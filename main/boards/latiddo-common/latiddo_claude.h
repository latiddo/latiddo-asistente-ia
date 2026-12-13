#ifndef LATIDDO_CLAUDE_H
#define LATIDDO_CLAUDE_H

#include <cstdint>
#include <string>

#include "latiddo_claude_rules.h"
#include "latiddo_info_data.h"

// Claude on the Latiddo robot, besides the usage data itself (latiddo_infos):
// - Claude Code's live state from the bridge's hooks (POST /api/claude-state, the same JSON the
//   Pulse gets at /claude-state: event, state, sid, ts, bridge_version; only the event name, a
//   short session id and the time reach the robot), kept with the Pulse's own logic
//   (latiddo_cc_core.h);
// - the notices and when they show (latiddo_claude_rules): "Claude te necesita" full screen,
//   "Listo" (the winking face), "Trabajando" at the bottom of the face, the 80 % / 90 % usage
//   notices, "Ya tienes Claude otra vez" and the jump to the Claude screen when the usage changes.
//   LatiddoDisplay asks DisplayTick() on its idle tick and draws them;
// - each notice's own tone (latiddo_tones, made by code since 0.6.12, in place of the recorded
//   voice): "Claude te necesita", "Claude ha terminado", "Ya tienes Claude otra vez", 80 % and
//   90 %, with the "... con sonido" setting (on by default; off: no sound), never in silence mode;
// - the settings of the portal (Ajustes → Claude), NVS namespace "latiddo_claude";
// - the voice tool self.claude.usage ("¿cuánto Claude me queda?").
namespace latiddo_claude {

using latiddo_claude_rules::Settings;
using latiddo_claude_rules::Sound;

constexpr int kNoticeMs = 5000;       // the usage notices at the bottom of the face
constexpr int kJumpMs = 10000;        // the Claude screen when the usage changes
constexpr int kMaxPendingSeconds = 30 * 60;  // a notice that waited longer for the screen: dropped
constexpr int kMaxJumpWaitSeconds = 60;

// Once, from the board's InitializeTools(): the settings from NVS and the voice tool
void Init();

// POST /api/claude-state (any task). False and a short Spanish reason when the JSON is not valid.
bool ApplyState(const std::string& json, std::string* error);

// A new usage data from the bridge (latiddo_infos::SetClaude, any task)
void OnUsage(const latiddo_info_data::Claude& c, int64_t mono);

Settings GetSettings();                // any task
void SetSettings(const Settings& s);   // saved in NVS

struct Status {
    const char* state = "none";        // "working", "needs_you", "done", "error", "none"
    int sessions = 0;                  // live Claude Code sessions
    int64_t last_event_s = -1;         // seconds since the last event, -1: none yet
};
Status GetStatus();

// LatiddoDisplay's idle tick (LVGL task): what to show now. free: standby, standard UI, no Focus,
// no conversation, no alert; face: the face is on screen (no info screen); dimmed: the battery
// power save dimmed it.
struct Tick {
    latiddo_claude_rules::Output out;
    std::string bottom;                // for the bottom of the face now ("Llevas el 80 % de Claude",
                                       // "Ya tienes Claude otra vez")
    bool jump = false;                 // show the Claude screen for kJumpMs now
    bool wake = false;                 // a notice waits for the dimmed screen: wake it (activity)
    // 0.6.15, with out.working: the sessions working that count (not automatic) and, with one, its
    // project: «● latiddo-web · trabajando», «● Claude Code · 2 trabajando»
    int working_count = 0;
    std::string working_project;
};
// needs_free: free for "Claude te necesita" (also the Focus break)
// rest (0.6.13): the plain standby face, nothing else of ours on screen (no habit notice, countdown or
// celebration, no timer / reminder alert, no idle scene, no game, no travel menu): the only place
// the jump to the Claude screen comes from
// screen (0.6.15): the face, the Claude screen or another info screen, for «trabajando»
Tick DisplayTick(bool free, bool needs_free, bool face, bool dimmed, bool rest,
                 latiddo_claude_rules::Screen screen);

// The flight mode starts: Claude Code's sessions and the notices waiting are forgotten (nothing
// can come without Wi-Fi to put them right)
void Forget();

// A click while "Claude te necesita" is on screen: it goes (true: the click is used up)
bool HandleButton();

// A notice sound (any task; played in the application task)
void Play(Sound s);

}  // namespace latiddo_claude

#endif  // LATIDDO_CLAUDE_H

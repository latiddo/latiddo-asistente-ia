#ifndef LATIDDO_FOCUS_H
#define LATIDDO_FOCUS_H

#include <cstdint>
#include <functional>
#include <string>

#include "mcp_server.h"  // ToolResult

// Focus mode (pomodoro) of the Latiddo boards.
//
//   kWork      a block: focus.gif, "Focus · bloque N", amber MM:SS countdown and progress bar
//   kWorkDone  bloque_hecho.gif (one pass), soft chime, "Bloque hecho" then "¿Descanso?"
//   kBreak     descanso.gif, "Descanso", cyan countdown and progress bar
//   kBreakDone soft chime, "¿Otro bloque?"
//
// A short button press or self.focus.continue ("vale", "descanso", "otro bloque") goes on from a
// question; nobody answering for kAskSeconds leaves the Focus (no insisting). N = blocks finished
// today (local date; reset at midnight), RAM only: a restart loses the Focus and the count.
//
// Music (0.6.26): only when asked for (none by default): «focus con música» (self.focus.start
// music=true) or «pon música» during the Focus (self.focus.continue what=«música»; «sin música»
// forgets it). Then, with the user's own server, after the answer of a block started by voice
// (self.focus.start, or self.focus.continue to a block) closes the conversation, Latiddo itself sends
// «Pon la música de concentración con el estilo de siempre, sin preguntar» as a new turn
// (Application::WakeWordInvoke, as the reminders): the AI calls the server's poner_musica_concentracion
// and that conversation stays open while it plays (the AI does not chain a second tool call after a
// tool's result). The end of the block, or a stop by the button or the portal, ends it (abort +
// close); the voice already stopped it when the user says «Latiddo». Breaks have none; xiaozhi.me is
// never asked. No music 20 s after the order: that conversation closes.
//
// The logic runs in the application task (MCP tools, a 1 s esp_timer that only schedules Tick()
// there, Schedule() from the button). LatiddoDisplay reads GetView() from the LVGL task and draws
// it while the device is idle in standby; a conversation or an alert hides it and it comes back
// afterwards, still counting.
namespace latiddo_focus {

constexpr int kDefaultWorkMinutes = 25;
constexpr int kDefaultBreakMinutes = 5;   // of a default block (25 min): a fifth, see below
constexpr int kMaxWorkMinutes = 180;
constexpr int kMaxBreakMinutes = 60;
constexpr int kAskSeconds = 5 * 60;          // "¿Descanso?" / "¿Otro bloque?" unanswered: Focus off
constexpr int kDoneTextMs = 2500;            // "Bloque hecho" before "¿Descanso?"

enum class Phase : uint8_t { kOff, kWork, kWorkDone, kBreak, kBreakDone };

// What the screen shows (a copy, safe to use from any task)
struct View {
    Phase phase = Phase::kOff;
    bool shown = false;           // the end of a block / break was presented (chime played)
    const char* face = "";        // emoji name: "focus", "descanso", "bloque_hecho"
    bool face_once = false;       // one-pass GIF: play it only once for face_seq
    uint32_t face_seq = 0;        // changes every time a block ends
    std::string title;            // top bar: "Focus · bloque 2", "Descanso"
    std::string prompt;           // instead of the countdown: "Bloque hecho", "¿Descanso?", "¿Otro bloque?"
    bool cyan = false;            // break colours (cyan) instead of amber
    int64_t end_us = 0;           // countdown: esp_timer_get_time() when the phase ends
    int64_t total_us = 0;         // countdown: length of the phase
};

View GetView();
bool Active();                    // any phase but kOff (any task)

// Application task: one sentence for the model (phase and time left), "" when off. Added to
// self.timer.list, so "¿cuánto me queda?" finds the Focus too.
std::string Summary();

void RegisterTools();             // self.focus.*; call once from the board's InitializeTools()

// Optional: called (application task) every second while the Focus is on and when a phase ends,
// so a board with a power-save timer stays awake (latiddo-waveshare-154: PowerSaveTimer::WakeUp()).
void SetWakeHandler(std::function<void()> handler);

// Board button, any task. HandleButton: true when "¿Descanso?" / "¿Otro bloque?" is on screen
// (the click accepts it and must do nothing else). HandleLongPress / HandleDoubleClick: true when
// a Focus was on (block, break or one of its questions): it is stopped. Outside a Focus they do
// nothing and return false.
bool HandleButton();
bool HandleLongPress();
bool HandleDoubleClick();

// For the web portal (latiddo_portal), application task: the same code as self.focus.start and
// self.focus.stop (without closing a conversation, there is none). break_minutes <= 0: not said,
// a fifth of the block (latiddo_focus_rules::DefaultBreakMinutes: 1-15 min).
ToolResult Start(int work_minutes, int break_minutes);
ToolResult Off();
// self.focus.continue: "descanso", "bloque" or "" (what the robot proposes)
ToolResult Next(const std::string& what);

}  // namespace latiddo_focus

#endif  // LATIDDO_FOCUS_H

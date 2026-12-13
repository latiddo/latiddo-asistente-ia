#ifndef LATIDDO_HABITS_H
#define LATIDDO_HABITS_H

#include <cstdint>
#include <string>
#include <vector>

#include "latiddo_habits_rules.h"
#include "mcp_server.h"  // ToolResult

// Habits of the Latiddo robot. The rules (kinds, notices, today, the streak, names) are
// latiddo_habits_rules; this module keeps them and rings them:
// - Up to 8 habits of three kinds: yes / no, an amount («Beber agua · 8 vasos») and a duration
//   («Leer · 20 min»), with a notice at one time or every N hours between two times, created,
//   changed and deleted from the portal (page «Hábitos»: GET / POST /api/habits, DELETE
//   /api/habits/<id>) or by voice (self.habits.create). NVS, namespace "latiddo_hab", key "data"
//   (latiddo_habits_rules::Serialize), written on every change.
// - At a notice's time, on a day it is due and not complete, its notice on the robot (LatiddoDisplay,
//   LVGL's top layer): the name, the progress («3/8»), and what a click does. One click: done
//   (yes / no), +1 (an amount) or the start of its countdown (a duration: done by itself when it
//   ends, a double press stops it without counting). A double press: «En 15 min» (the notice comes
//   back then, or sooner: with its next notice, which rings instead, or at the end of its window,
//   never after it; rules::SnoozeTo). One notice per habit at a time; a new day drops the waiting
//   ones. Three clicks: «Hoy no» (no more notices for it until tomorrow; for the streak it is
//   not done). On the Waveshare also VOL+ «En 15 min» and VOL- «Hoy no». Untouched, it goes after kAlertSeconds and the habit stays pending. A soft beep
//   (upstream's popup sound), never in silence mode or in travel mode. Like the other notices it
//   never interrupts a Focus block, a conversation, a Claude notice, a timer / reminder alert or the
//   travel mode's own screens: it waits for the screen (at most kMaxWaitMinutes). On battery it
//   wakes the dimmed screen at its time (0.6.2: from the check every kCheckEverySeconds, and a
//   one-shot timer at the second of an «En 15 min»; the dimmed screen stops the display's tick, so
//   it cannot wait for it) and keeps it lit while it is on. A notice that comes back after «En 15
//   min» says its new time and «pospuesto» («Hábito · 18:08 · pospuesto»).
// - A short celebration when a click completes it («¡Hecho!»), and a bigger one when the day is
//   complete (from the robot, the portal or the voice): «¡Todo hecho hoy!» with the streak. The
//   short confirmations («+1 · 4/8», «En 15 min te lo recuerdo», «Vale, hoy no», «Cuenta atrás
//   parada») go at the bottom, under the heart (LatiddoDisplay::ShowConfirmation).
// - «Hoy no» also from the portal (a button next to «Marcar hecho») and by voice
//   (self.habits.skip: «hoy no voy a meditar»). Today's lists show it in grey with «hoy no».
// - The info screens «Hábitos» (the ring with today's complete / due, «Te quedan 2» or «¡Todo
//   hecho!», the streak) and «Hoy» (today's list with its ✓ and progress); skipped without habits.
// - Voice (MCP): self.habits.create, self.habits.today, self.habits.done, self.habits.skip.
// Colours: Latiddo's amber for the habits, a lighter amber for the streak.
// Needs the clock: without it there are no notices, and marking is refused.
namespace latiddo_habits {

using latiddo_habits_rules::Habit;
using latiddo_habits_rules::Kind;
using latiddo_habits_rules::kMaxHabits;

constexpr int kAlertSeconds = 120;
constexpr int kSnoozeMinutes = 15;
constexpr int kCelebrateMs = 2600;
constexpr int kDayCelebrateMs = 4000;
constexpr int kMaxWaitMinutes = 60;
constexpr int kCheckEverySeconds = 10;

// Once, from the board's InitializeTools(): NVS, the timer and the voice tools
void Init();

// ---------------------------------------------------------------- portal (any task)
struct Snapshot {
    bool clock = false;              // the clock is set (else no "today")
    std::vector<Habit> habits;       // as saved (portal order)
    std::vector<int> today;          // ids due today, by first notice
    std::vector<std::pair<int, int>> amounts;  // (id, done today)
    std::vector<int> skipped;        // «hoy no» today
    int streak = 0;                  // as shown: 0 with a «hoy no» today
    bool counted = false;            // today complete
    int timer_id = 0;                // a duration's countdown running (0: none)
    int timer_left_s = 0;
};
Snapshot Get();
// id 0: a new one. The answer in Spanish.
ToolResult Save(const Habit& h);
ToolResult Delete(int id);
ToolResult SetDone(int id, bool done, const char* how);   // complete / not done today
ToolResult AddAmount(int id, int amount, const char* how); // +1 / -1 (yes / no and duration: done / not)
ToolResult Skip(int id, bool on, const char* how);         // «Hoy no» today (on), or taken away (off)
// «¿Qué hábitos me quedan?» (the chat, 0.6.6): the same sentence as the voice tool self.habits.today
ToolResult TodayAnswer();

// ---------------------------------------------------------------- display (LVGL task)
struct Alert {
    enum class Mode { kNone, kNotice, kCelebrate, kTimer };
    Mode mode = Mode::kNone;
    int id = 0;
    std::string name;
    std::string time;                // the notice: "21:00" (after «En 15 min»: the new time)
    bool snoozed = false;            // it comes back after «En 15 min»: «pospuesto»
    Kind kind = Kind::kCheck;
    std::string progress;            // "3/8", "" (not an amount)
    std::string goal;                // "8 vasos", "20 min"
    // the celebration
    bool all_done = false;           // the day complete: «¡Todo hecho hoy!» and the streak
    int streak = 0;
    std::string headline;            // «¡Hecho!», «+1 · 4/8»
    // a duration's countdown
    int left_s = 0;
    int total_s = 0;
    uint32_t seq = 0;                // changes for every new notice / celebration (redraw)
    bool beep = false;               // a new notice or a countdown that ended: its beep (by the caller)
    bool wake = false;               // something waits for the dimmed screen: wake it
};
// free: the screen is free for a habit notice (see above); dimmed: the power save dimmed it
Alert DisplayTick(bool free, bool dimmed);
bool AlertShown();                   // the notice or a celebration is on screen (any task)

// The info screens «Hábitos» and «Hoy»
struct Page {
    bool any = false;                // there are habits (else the pages are skipped)
    bool clock = false;
    int due = 0;                     // today
    int done = 0;                    // complete
    int streak = 0;
    std::string left;                // «Te quedan 2», «¡Todo hecho!», "" nothing due
    struct Row {
        std::string name;
        std::string detail;          // "3/8", "20 min", "09:00", "hoy no"
        bool done = false;
        bool skipped = false;        // «hoy no»: in grey
    };
    std::vector<Row> rows;           // today's, by first notice
};
Page GetPage();
bool Any();

// Buttons (any task). True: the press is used up.
bool HandleButton();                 // the notice: done / +1 / start; a countdown on screen: nothing
bool HandleDoubleClick();            // the notice: «En 15 min»; a countdown: stop it
// Three clicks: the notice «Hoy no». True also just after a notice went (the series began on it):
// three clicks there never open the Wi-Fi setup.
bool HandleTripleClick();
bool NoticeShown();                  // a habit's notice is on screen (VOL+ / VOL- are its keys)
bool HandleSnoozeKey();              // VOL+ on the notice: «En 15 min»
bool HandleSkipKey();                // VOL- on the notice: «Hoy no»

}  // namespace latiddo_habits

#endif  // LATIDDO_HABITS_H

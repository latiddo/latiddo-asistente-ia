#ifndef LATIDDO_SILENCE_H
#define LATIDDO_SILENCE_H

#include <cstdint>

// Silence mode of the Latiddo boards: for a while, no beeps from timers, reminders or the Focus.
// The alerts still show on screen (the button dismisses them as usual), the wake word and the
// conversation keep working, and "Silencio" is in the top bar (LatiddoDisplay). It ends by
// itself at the end of its time. RAM only: a restart ends it.
// MCP self.silence.set (minutes, 60 by default) and self.silence.off; the board may also
// Toggle() it from a button (latiddo-waveshare-154: Vol- long press).
namespace latiddo_silence {

constexpr int kDefaultMinutes = 60;
constexpr int kMaxMinutes = 24 * 60;

bool Active();                 // any task
// No sound now: the silence mode or the flight mode (latiddo_flight). Every notice sound asks this.
bool Muted();                  // any task
int MinutesLeft();             // rounded up; 0 when off
void Set(int minutes);         // any task
void Off();                    // any task
bool Toggle();                 // any task: on for kDefaultMinutes, or off; true when now on

void RegisterTools();          // self.silence.set / off; once, from InitializeTools()

}  // namespace latiddo_silence

#endif  // LATIDDO_SILENCE_H

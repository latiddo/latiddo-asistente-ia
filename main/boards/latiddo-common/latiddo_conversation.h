#ifndef LATIDDO_CONVERSATION_H
#define LATIDDO_CONVERSATION_H

#include "mcp_server.h"

// How a conversation ends on the Latiddo boards, and the idle scenes on request.
//
// - After an order (a device tool that starts, changes or stops something: Focus, timers,
//   reminders, silence, an idle scene, the farewell), the robot closes the conversation once the
//   answer has been said and goes back to standby (or the Focus screen) instead of listening
//   again. Plain chat, and tools that only read (lists, status), keep the usual behaviour.
//   Application::CloseAfterSpeaking() (main/application.*, inside #if of the Latiddo boards).
// - self.conversation.end: the user says goodbye ("adiós", "hasta luego", "modo espera"...).
// - self.idle.play: «Reflejos» for "juega" (0.6.8, latiddo_game), or an idle scene now ("corretea",
//   "tararea", "búscame", "duérmete"), outside the Focus only. LatiddoDisplay starts it as soon as
//   the device is back in standby.
namespace latiddo_conversation {

// Application task (MCP tool callbacks): close the conversation after the current answer. reopen
// (0.6.27): listen Application::kLatiddoLingerMs more first, for another order without «Latiddo»
// (timers, reminders, habits, the list, alarms); never after a farewell, the Focus, the silence mode or
// an idle scene / «Reflejos» (they want the standby screen at once)
void CloseAfterAnswer(bool reopen = false);

// For a tool callback: a successful result also closes the conversation after the answer (reopen: as
// above; the orders' default)
ToolResult Closing(ToolResult result, bool reopen = true);

// Idle scene asked by voice, for LatiddoDisplay (LVGL task): 0 none, 1 run, 2 hum, 3 search,
// 4 sleep (only when the user asks the robot to sleep).
// Taken once; an old request (more than kSceneRequestMs) is dropped.
constexpr int kSceneRequestMs = 60 * 1000;
int TakeSceneRequest();
// «Juega» written in the chat or the portal's key: «Reflejos» (0.6.8; 0.6.7 an idle scene at
// random), as self.idle.play with no scene. False during the Focus (nothing asked).
bool RequestPlay();

void RegisterTools();  // self.conversation.end and self.idle.play; once, from InitializeTools()

}  // namespace latiddo_conversation

#endif  // LATIDDO_CONVERSATION_H

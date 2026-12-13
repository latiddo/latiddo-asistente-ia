#ifndef LATIDDO_GAME_H
#define LATIDDO_GAME_H

#include "latiddo_game_rules.h"

// «Reflejos», the robot's game (0.6.8): what «Juega» starts, from the portal (chat «Juega»,
// latiddo_chat) or by voice (self.idle.play with no scene, latiddo_conversation). The rules are in
// latiddo_game_rules.h, the screen in latiddo_game_ui.h; LatiddoDisplay::GameTick runs it.
//
// - Request(): it starts as soon as the screen is free (standby, no conversation, no alert, no
//   Focus, no travel mode), within kRequestMs; by voice that is when the conversation closes.
// - Only the robot's main button plays (never the portal). A click (or a double) on the start
//   screen or a result: the lights (0.6.13, a race start). PressDown: the time counts to the press
//   down, taken in the button's callback. Held 1 s: out (HoldBack).
// - The record in NVS ("latiddo_game" / "race_best", ms; the old game's "best" is erased). At the click the speaker is woken, so each
//   light's short tone (latiddo_tones kLight) is on time; the lights out make no sound; the success
//   sound on a new record. None in silence mode.
// - The idle scenes still come by themselves; never during the game, and no sleep under it.
namespace latiddo_game {

constexpr int kRequestMs = 60 * 1000;
constexpr int kNoPowerOffMs = 3000;    // after leaving by holding the button: no power off

void Request();                        // any task
bool Active();                         // any task

// The main button (any task). True when the game took it.
bool PressDown();
bool Click();                          // a click or a double click
bool HoldBack();                       // held 1 s: leaves the game
bool BlocksPowerOff();                 // on, or just left by holding (latiddo-waveshare-154)

// LatiddoDisplay (LVGL task): `free` the screen is free for it. Starts a request, ends the game
// when the screen is needed, moves it on; the view to draw (kOff: nothing).
latiddo_game_rules::View Tick(bool free);
void Shown();                          // the lights out are on screen now: the time runs from here

int Best();                            // the record in ms, 0 none

}  // namespace latiddo_game

#endif  // LATIDDO_GAME_H

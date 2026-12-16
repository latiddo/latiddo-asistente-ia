#ifndef LATIDDO_DRAW_H
#define LATIDDO_DRAW_H

// Drawings on the screen while Latiddo explains (0.6.31): the tool self.screen.draw (tipo, datos,
// titulo; latiddo_draw_rules lays it out, latiddo_draw_ui paints it) and the drawing's life on the
// screen. Full screen over everything (LVGL's top layer), on a 240x240 canvas whose buffer
// (115 200 B) is in PSRAM only while it is shown.
//
// It goes away 8 s after Latiddo stops talking (before the answer starts, the wait for it counts as
// talking), after 60 s at most, at the main button's click (that click does nothing else), or when
// another screen takes over (an alarm, a timer or reminder alert, the travel mode, the Wi-Fi setup,
// «Reflejos»). Never in a Telegram turn: nothing of those is shown at home (0.6.29).

#include "latiddo_draw_ui.h"

namespace latiddo_draw {

constexpr int kAfterSpeakingMs = 8000;
constexpr int kMaxMs = 60000;

// From the display's constructor: the fonts of the drawings (Noto 16, 20, 30)
void SetFonts(const latiddo_draw_ui::Fonts& fonts);

// Once, from the board's InitializeTools(): self.screen.draw
void RegisterTools();

// The main button's click (latiddo_buttons::MainClick): with a drawing on screen, takes it away and
// returns true (the click does nothing else). Any task.
bool HandleClick();

// The display's idle tick (LVGL task, display lock held). allowed: no other screen that must win
// (see the top). Shows a new drawing, keeps or takes away the one shown; true while one is shown,
// and `woke` true when one was just put on screen.
bool Tick(bool allowed, bool* woke);

}  // namespace latiddo_draw

#endif  // LATIDDO_DRAW_H

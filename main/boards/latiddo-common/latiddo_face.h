#ifndef LATIDDO_FACE_H
#define LATIDDO_FACE_H

#include <string>

#include <lvgl.h>

#include "latiddo_face_rules.h"

// The face from the portal and the colour of the eyes (0.6.6, Hoy in the portal).
//
// - «Cara: …»: POST /api/action {"action":"face","face":"happy"} (latiddo_portal) asks for one of
//   the 11 faces (latiddo_face_rules::kFaces); LatiddoDisplay shows it for kShowMs when the screen
//   is free (standby, standard UI, no Focus, no travel mode, no info screen, no notice), then the
//   face of before. Asked while the screen is not free, it is dropped after kRequestMs.
// - The eyes: cyan (every robot until it is changed), amber, green, pink or white, saved in NVS
//   ("latiddo_look" / "eyes"), in /api/status settings.eye_color. Every face GIF is opened with its
//   palette recoloured (LvglGif::SetPaletteFilter, installed by Init) and so are the travel mode's
//   and the Focus's faces and the idle scenes; the still wink of «Listo» (Claude) is a recoloured
//   copy in PSRAM (Wink). A change redraws the face on screen (LatiddoDisplay::IdleTick).
// - «En reposo, mostrar» (0.6.14, latiddo_face_rules::Rest): the face, the fixed face, Claude, the
//   clock or the weather in standby. With anything but the plain face: no idle scenes, no sleep,
//   no "sleepy" face when the power save dims the screen. NVS "latiddo_look" / "rest" and "face"
//   (the fixed face); /api/status settings rest and face. A face asked from the portal with the
//   fixed face becomes the chosen one; with an info screen it shows for kShowMs, then that screen.
namespace latiddo_face {

constexpr int kShowMs = 15000;  // 0.6.11: 15 s (was 6 s)
constexpr int kRequestMs = 3000;

// Once, before the first face (LatiddoDisplay::SetupUI): the eyes from NVS, the GIF palette filter
void Init();

// Portal (any task)
bool IsFace(const std::string& id);
void Request(const std::string& id);
std::string TakeRequest();             // display (LVGL task): "" none, or too old

const latiddo_face_rules::Eyes& Eyes();
bool SetEyes(const std::string& id);   // false: unknown; saved; the display redraws the face
bool TakeEyesChanged();                // display: true once after each change (eyes, fixed face)
latiddo_face_rules::Rest GetRest();    // any task
bool Fixed();                          // GetRest() == kFixed
std::string Chosen();                  // the fixed face (any task)
// The setting, with the fixed face ("" keeps it); false: unknown face. Saved; the display redraws.
bool SetRest(latiddo_face_rules::Rest rest, const std::string& face);
bool HasRequest();                     // a face asked from the portal waits (display)

// The still wink of «Listo» with the eyes' colour (display lock held)
const lv_image_dsc_t* Wink();

}  // namespace latiddo_face

#endif  // LATIDDO_FACE_H

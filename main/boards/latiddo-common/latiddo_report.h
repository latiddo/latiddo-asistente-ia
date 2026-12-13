#ifndef LATIDDO_REPORT_H
#define LATIDDO_REPORT_H

#include <string>

// «Contar un fallo» (0.6.13): the portal's form (Ajustes → Ayuda) hands the text to Latiddo, and
// Latiddo itself sends it by HTTPS to latiddo.com/api/fallo (from the local network a browser could
// not pass the web's antispam). The rules, the JSON and what it carries: latiddo_report_rules.h.
// At most kMaxPerDay a day (NVS "latiddo_report": "day", "sent"); one at a time, in its own task.
//   POST /api/report {"text": "...", "tech": true|false}   GET /api/report (latiddo_portal)
namespace latiddo_report {

// Starts a send; "" when it started, else why not (in Spanish, for the portal)
std::string Start(const std::string& text, bool with_tech);
// {"state": "idle"|"sending"|"sent"|"error"|"limit", "sent_today", "max", "preview": {the JSON that
// goes, without the text}}
std::string StatusJson();
// The idle tick (LatiddoDisplay, every 250 ms): the first time Latiddo is idle with «Latido» listening
// (the start-up over: MultiNet and the AFE loaded; or 60 s after power-on, whichever first), the
// internal RAM's lowest mark starts again from there, so its start-up peaks (MultiNet uses all the
// free internal RAM for a moment while it loads) never hide what comes after (0.6.13)
void BootTick(bool idle, bool wake_word_running);

}  // namespace latiddo_report

#endif  // LATIDDO_REPORT_H

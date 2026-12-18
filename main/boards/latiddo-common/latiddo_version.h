#ifndef LATIDDO_VERSION_H
#define LATIDDO_VERSION_H

// The Latiddo firmware version: the ONLY place where it is set. The app version of the image
// (PROJECT_VER in main/CMakeLists.txt, esp_app_get_description()->version) stays upstream's: it is
// the Xiaozhi base ("base Xiaozhi 2.6.0") and the version upstream's OTA check compares.
// Shown in the portal (Ajustes → General) and sent in GET /api/status ("latiddo_version").
#define LATIDDO_VERSION "0.6.32"

#endif  // LATIDDO_VERSION_H

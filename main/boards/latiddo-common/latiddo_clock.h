#ifndef LATIDDO_CLOCK_H
#define LATIDDO_CLOCK_H

#include <string>

#include "board.h"  // NetworkEventCallback

// Clock of the Latiddo boards: the system clock holds real UTC and localtime() applies the
// Spanish time zone (summer time included) through the POSIX TZ rule below.
//
// Time sources:
//  - the version check at boot (server_time in Ota::CheckVersion). Ota keeps the clock in UTC
//    when a TZ rule is set, so call Init() before the network starts.
//  - SNTP, started once the network is up (StartSntp) and re-synced by lwIP every hour.
// Without internet there is no time (the clock starts in 1970): the status bar shows no clock
// and IsValid() is false.
//
// The time zone (latiddo_zones): «Automática» (by default) is the zone of the weather city, which
// Open-Meteo sends with each weather (timezone=auto: its IANA name and the offset in force), kept
// in NVS for the next start-up; a zone not in the list goes by its offset. Or one zone chosen in the
// portal (Ajustes → General). Before 0.6.2 it was always Spain's peninsula (kTimeZone); that is
// still the zone without a city. NVS "latiddo_clock": "tz" (the setting: "auto" or an IANA name),
// "city_tz", "city_off".
namespace latiddo_clock {

constexpr const char* kTimeZone = "CET-1CEST,M3.5.0,M10.5.0/3";  // Peninsula and Balearics
constexpr const char* kSntpServer = "pool.ntp.org";

void Init();        // sets TZ (from NVS); call first thing in the board constructor

struct Zone {
    std::string setting;     // "auto" or the IANA name chosen
    std::string active;      // the IANA name in use ("" a city zone not in the list: by its offset)
    std::string label;       // "España (península y Baleares)", "UTC+05:45"
    std::string city;        // the weather city's zone, "" not known yet
};
Zone GetZone();              // any task
// "auto" or an IANA name of latiddo_zones; false and a Spanish reason. Saved, applied at once.
bool SetZone(const std::string& setting, std::string* error);
// The weather city's zone (latiddo_infos, each weather): applied if the setting is «auto»
void OnCityZone(const std::string& iana, bool has_offset, int offset_s);
void StartSntp();   // once the network is connected; later calls do nothing
bool IsValid();     // the clock has been set (year >= 2025)
void Log(const char* source);  // "<source>: local ..., UTC ..." in the log

// The board's network event callback with StartSntp() on NetworkEvent::Connected first; every
// event is then passed on unchanged. For the board's SetNetworkEventCallback override.
NetworkEventCallback WithSntp(NetworkEventCallback callback);

}  // namespace latiddo_clock

#endif  // LATIDDO_CLOCK_H

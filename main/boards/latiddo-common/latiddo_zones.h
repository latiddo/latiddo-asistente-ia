#ifndef LATIDDO_ZONES_H
#define LATIDDO_ZONES_H

#include <cstddef>
#include <string>

// The time zones the robot knows: IANA name, a Spanish label for the portal and the POSIX TZ rule
// that newlib's localtime() applies (summer time included). Plain C++ (no ESP-IDF), unit-tested on
// the PC (tests/zones_test.cc). latiddo_clock applies them: «Automática» takes the zone of the
// weather city (Open-Meteo's "timezone" for its coordinates), or a zone chosen in the portal.
namespace latiddo_zones {

struct Zone {
    const char* iana;    // "Europe/Madrid"
    const char* label;   // "España (península y Baleares)"
    const char* posix;   // "CET-1CEST,M3.5.0,M10.5.0/3"
};

constexpr const char* kDefault = "Europe/Madrid";  // the robot's zone before 0.6.2

const Zone* All(size_t* count);
const Zone* Find(const std::string& iana);  // nullptr: not in the list

// A fixed offset (seconds east of UTC) as a POSIX rule, for a city zone that is not in the list:
// 3600 -> "<+01>-1", -16200 -> "<-0430>4:30". No summer time: the weather (every 30 min) brings the
// offset in force, so it follows the changes while there is Wi-Fi.
std::string FixedOffset(int seconds);

}  // namespace latiddo_zones

#endif  // LATIDDO_ZONES_H

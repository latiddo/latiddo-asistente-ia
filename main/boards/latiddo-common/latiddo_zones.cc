#include "latiddo_zones.h"

#include <cstdio>
#include <cstdlib>

namespace latiddo_zones {

namespace {

// Rules: EU summer time from the last Sunday of March to the last of October (01:00 UTC); US and
// Canada from the second Sunday of March to the first of November; others as published (2026).
// Only hours 0-24 in the rules (newlib, the ESP-IDF C library, has no glibc extension beyond).
constexpr Zone kZones[] = {
    {"Europe/Madrid", "España (península y Baleares)", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Atlantic/Canary", "España (Canarias)", "WET0WEST,M3.5.0/1,M10.5.0"},
    {"Europe/Lisbon", "Portugal", "WET0WEST,M3.5.0/1,M10.5.0"},
    {"Europe/London", "Reino Unido", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Dublin", "Irlanda", "GMT0IST,M3.5.0/1,M10.5.0"},
    {"Europe/Paris", "Francia", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Brussels", "Bélgica", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Amsterdam", "Países Bajos", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Berlin", "Alemania", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Zurich", "Suiza", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Rome", "Italia", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Andorra", "Andorra", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Vienna", "Austria", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Copenhagen", "Dinamarca", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Oslo", "Noruega", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Stockholm", "Suecia", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Warsaw", "Polonia", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Prague", "Chequia", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Budapest", "Hungría", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Helsinki", "Finlandia", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Europe/Athens", "Grecia", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Europe/Bucharest", "Rumanía", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Europe/Kyiv", "Ucrania", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Europe/Istanbul", "Turquía", "<+03>-3"},
    {"Europe/Moscow", "Rusia (Moscú)", "MSK-3"},
    {"Africa/Casablanca", "Marruecos", "<+01>-1"},
    {"Africa/Algiers", "Argelia", "CET-1"},
    {"Africa/Lagos", "Nigeria", "WAT-1"},
    {"Africa/Cairo", "Egipto", "EET-2EEST,M4.5.5/0,M10.5.5/0"},
    {"Africa/Nairobi", "Kenia", "EAT-3"},
    {"Africa/Johannesburg", "Sudáfrica", "SAST-2"},
    {"Asia/Jerusalem", "Israel", "IST-2IDT,M3.5.5/2,M10.5.0"},
    {"Asia/Dubai", "Emiratos Árabes", "<+04>-4"},
    {"Asia/Kolkata", "India", "IST-5:30"},
    {"Asia/Bangkok", "Tailandia", "<+07>-7"},
    {"Asia/Jakarta", "Indonesia (Yakarta)", "WIB-7"},
    {"Asia/Shanghai", "China", "CST-8"},
    {"Asia/Hong_Kong", "Hong Kong", "HKT-8"},
    {"Asia/Singapore", "Singapur", "<+08>-8"},
    {"Asia/Manila", "Filipinas", "PST-8"},
    {"Asia/Seoul", "Corea del Sur", "KST-9"},
    {"Asia/Tokyo", "Japón", "JST-9"},
    {"Australia/Perth", "Australia (Perth)", "AWST-8"},
    {"Australia/Brisbane", "Australia (Brisbane)", "AEST-10"},
    {"Australia/Sydney", "Australia (Sídney, Melbourne)", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Pacific/Auckland", "Nueva Zelanda", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
    {"Pacific/Honolulu", "EE. UU. (Hawái)", "HST10"},
    {"America/Anchorage", "EE. UU. (Alaska)", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"America/Los_Angeles", "EE. UU. y Canadá (Pacífico)", "PST8PDT,M3.2.0,M11.1.0"},
    {"America/Phoenix", "EE. UU. (Arizona)", "MST7"},
    {"America/Denver", "EE. UU. y Canadá (Montaña)", "MST7MDT,M3.2.0,M11.1.0"},
    {"America/Chicago", "EE. UU. y Canadá (Centro)", "CST6CDT,M3.2.0,M11.1.0"},
    {"America/New_York", "EE. UU. y Canadá (Este)", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Toronto", "Canadá (Toronto)", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Mexico_City", "México (centro)", "CST6"},
    {"America/Cancun", "México (Cancún)", "EST5"},
    {"America/Guatemala", "Guatemala", "CST6"},
    {"America/Panama", "Panamá", "EST5"},
    {"America/Havana", "Cuba", "CST5CDT,M3.2.0/0,M11.1.0/1"},
    {"America/Santo_Domingo", "República Dominicana", "AST4"},
    {"America/Puerto_Rico", "Puerto Rico", "AST4"},
    {"America/Bogota", "Colombia", "<-05>5"},
    {"America/Lima", "Perú", "<-05>5"},
    {"America/Guayaquil", "Ecuador", "<-05>5"},
    {"America/Caracas", "Venezuela", "<-04>4"},
    {"America/La_Paz", "Bolivia", "<-04>4"},
    {"America/Santiago", "Chile", "<-04>4<-03>,M9.1.0/0,M4.1.0/0"},
    {"America/Asuncion", "Paraguay", "<-03>3"},
    {"America/Argentina/Buenos_Aires", "Argentina", "<-03>3"},
    {"America/Montevideo", "Uruguay", "<-03>3"},
    {"America/Sao_Paulo", "Brasil (São Paulo)", "<-03>3"},
    {"UTC", "UTC", "UTC0"},
};

}  // namespace

const Zone* All(size_t* count) {
    *count = sizeof(kZones) / sizeof(kZones[0]);
    return kZones;
}

const Zone* Find(const std::string& iana) {
    for (const auto& z : kZones) {
        if (iana == z.iana) {
            return &z;
        }
    }
    return nullptr;
}

std::string FixedOffset(int seconds) {
    const int a = std::abs(seconds);
    const int h = a / 3600, m = a % 3600 / 60;
    char name[12], rule[32];
    if (m == 0) {
        std::snprintf(name, sizeof(name), "<%c%02d>", seconds < 0 ? '-' : '+', h);
        std::snprintf(rule, sizeof(rule), "%s%s%d", name, seconds > 0 ? "-" : "", h);
    } else {
        std::snprintf(name, sizeof(name), "<%c%02d%02d>", seconds < 0 ? '-' : '+', h, m);
        std::snprintf(rule, sizeof(rule), "%s%s%d:%02d", name, seconds > 0 ? "-" : "", h, m);
    }
    return rule;
}

}  // namespace latiddo_zones

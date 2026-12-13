// Unit tests of latiddo_zones (the time zones the robot knows), on the PC, with the C library's own
// localtime() reading each POSIX rule:
//   g++ -std=c++20 -Wall -Wextra -I.. zones_test.cc ../latiddo_zones.cc -o zones_test
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>
#include <string>

#include "latiddo_zones.h"

using namespace latiddo_zones;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

void SetTz(const char* posix) {
#ifdef _WIN32
    _putenv_s("TZ", posix);
#else
    setenv("TZ", posix, 1);
#endif
    tzset();
}

// The local hour of a UTC time under a POSIX rule
int LocalHour(const char* posix, time_t utc) {
    SetTz(posix);
    struct tm l = {};
    localtime_r(&utc, &l);
    return l.tm_hour;
}

time_t Utc(int y, int mo, int d, int h) {
    SetTz("UTC0");
    struct tm t = {};
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = h;
    return mktime(&t);
}

}  // namespace

int main() {
    size_t n = 0;
    const Zone* zones = All(&n);
    Check("a list of zones", n > 60);
    std::set<std::string> names;
    bool unique = true, filled = true;
    for (size_t i = 0; i < n; i++) {
        unique = unique && names.insert(zones[i].iana).second;
        filled = filled && zones[i].label[0] != '\0' && zones[i].posix[0] != '\0';
    }
    Check("IANA names unique, labels and rules filled", unique && filled);
    Check("the default is the robot's old zone", Find(kDefault) != nullptr &&
                                                     std::string(Find(kDefault)->posix) == "CET-1CEST,M3.5.0,M10.5.0/3");
    Check("Find: unknown", Find("Mars/Olympus") == nullptr);

    for (size_t i = 0; i < n; i++) {
        // newlib (ESP-IDF) reads hours 0-24 only in the rules: no "/25" and beyond
        const std::string r = zones[i].posix;
        for (size_t k = r.find('/'); k != std::string::npos; k = r.find('/', k + 1)) {
            const int hour = std::atoi(r.c_str() + k + 1);
            if (hour > 24) {
                Check((std::string("rule hours 0-24: ") + zones[i].iana).c_str(), false);
            }
        }
    }
#ifdef _WIN32
    printf("(Windows: its C library has no POSIX TZ rules; the summer-time checks run on Linux, in the CI)\n");
#else
    // summer and winter, as the C library reads the rules (glibc on the CI, like newlib on the robot)
    const time_t january = Utc(2026, 1, 15, 12), july = Utc(2026, 7, 15, 12);
    Check("Madrid: 13:00 in winter, 14:00 in summer", LocalHour(Find("Europe/Madrid")->posix, january) == 13 &&
                                                          LocalHour(Find("Europe/Madrid")->posix, july) == 14);
    Check("Canarias: 12:00 / 13:00", LocalHour(Find("Atlantic/Canary")->posix, january) == 12 &&
                                         LocalHour(Find("Atlantic/Canary")->posix, july) == 13);
    Check("New York: 07:00 / 08:00", LocalHour(Find("America/New_York")->posix, january) == 7 &&
                                         LocalHour(Find("America/New_York")->posix, july) == 8);
    Check("Santiago de Chile: summer in January (09:00), winter in July (08:00)",
          LocalHour(Find("America/Santiago")->posix, january) == 9 && LocalHour(Find("America/Santiago")->posix, july) == 8);
    Check("Sydney: summer in January (23:00), winter in July (22:00)",
          LocalHour(Find("Australia/Sydney")->posix, january) == 23 && LocalHour(Find("Australia/Sydney")->posix, july) == 22);
    Check("India: 17:30 (minutes in the offset)", LocalHour(Find("Asia/Kolkata")->posix, january) == 17);
    Check("Madrid: the change at 01:00 UTC on 29-03-2026", LocalHour(Find("Europe/Madrid")->posix, Utc(2026, 3, 29, 0)) == 1 &&
                                                               LocalHour(Find("Europe/Madrid")->posix, Utc(2026, 3, 29, 1)) == 3);

    Check("Chile, Israel, Egypt: their rules read", LocalHour(Find("Asia/Jerusalem")->posix, july) == 15 &&
                                                        LocalHour(Find("Africa/Cairo")->posix, july) == 15);
    Check("FixedOffset +5:45 reads right", LocalHour(FixedOffset(20700).c_str(), Utc(2026, 1, 15, 12)) == 17);
#endif

    // a fixed offset for a zone that is not in the list
    Check("FixedOffset +1 h", FixedOffset(3600) == "<+01>-1");
    Check("FixedOffset -4:30", FixedOffset(-16200) == "<-0430>4:30");
    Check("FixedOffset 0", FixedOffset(0) == "<+00>0");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

// Unit tests of the battery percentage and its smoothing, the low battery warnings
// (latiddo_battery_level.cc) and the battery log (latiddo_battery_log.cc), on the PC.
// Standard library only.
//
//   g++ -std=c++20 -I.. battery_test.cc ../latiddo_battery_level.cc ../latiddo_battery_log.cc -o battery_test

#include <cstdio>

#include <cstring>
#include <string>
#include <vector>

#include "latiddo_battery_level.h"
#include "latiddo_battery_log.h"
#include "latiddo_wifi_rules.h"

using latiddo_battery_level::LowAlerts;
using latiddo_battery_level::Meter;
using latiddo_battery_level::Curve;
using latiddo_battery_level::Percent;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, int got, int want) {
    checks++;
    const bool ok = got == want;
    if (!ok) {
        failures++;
    }
    printf("%s  %-58s got %3d, want %3d\n", ok ? "ok  " : "FAIL", what, got, want);
}

// n readings of the same voltage; returns the last level
int Feed(Meter& m, int n, int mv, bool on_cable) {
    int level = 0;
    for (int i = 0; i < n; i++) {
        level = m.Update(mv, on_cable);
    }
    return level;
}

// n readings of the same voltage with the charger's state (0.6.14); returns the last level
int FeedP(Meter& m, int n, int mv, Meter::Power power) {
    int level = 0;
    for (int i = 0; i < n; i++) {
        level = m.Update(mv, power);
    }
    return level;
}

}  // namespace

int main() {
    printf("-- table\n");
    Check("4.20 V (full)", Percent(4200), 100);
    Check("4.15 V", Percent(4150), 100);
    Check("4.06 V", Percent(4060), 90);
    Check("3.80 V", Percent(3800), 50);
    Check("3.78 V (between 40 and 50)", Percent(3780), 45);
    Check("3.68 V", Percent(3680), 20);
    Check("3.65 V (low battery warning)", Percent(3650), 15);
    Check("3.64 V (old table: 20 %)", Percent(3640), 14);
    Check("3.52 V (old table: 1 %)", Percent(3520), 6);
    Check("3.50 V (connect me)", Percent(3500), 5);
    Check("3.40 V", Percent(3400), 1);
    Check("3.20 V (never 0)", Percent(3200), 1);
    {
        int last = 101;
        bool down = true;
        for (int mv = 3000; mv <= 4300; mv += 5) {
            const int p = Percent(mv);
            if (mv > 3000 && p < last) down = false;
            last = p;
        }
        Check("never goes down as the voltage goes up", down ? 1 : 0, 1);
    }

    printf("\n-- smoothing on battery\n");
    {
        Meter m;
        Check("before any reading", m.level(), 100);
        Check("first reading sets it", m.Update(3800, false), 50);
        Check("bad reading (-1): keeps it", m.Update(-1, false), 50);
        Feed(m, 20, 3800, false);
        // The speaker plays: 0.15 V less for 20 s. The highest of the minute is still 3.80 V.
        Check("loud speaker for 20 s: no jump", Feed(m, 20, 3650, false), 50);
        Check("speaker off again", Feed(m, 5, 3800, false), 50);
        // A spike up (noise) does not raise it on battery
        Check("one high reading: never up on battery", m.Update(3910, false), 50);
        // Real discharge: a whole minute lower
        Check("a minute at 3.76 V: down to 40", Feed(m, 60, 3760, false), 40);
        Check("back up a little: stays at 40", Feed(m, 60, 3780, false), 40);
        Check("the estimate is the highest reading", m.millivolts(), 3780);
    }

    printf("\n-- start-up\n");
    {
        Meter m;
        // The boot sound pulls the first readings down: the first seconds may go up
        m.Update(3700, false);
        Check("warm-up (10 readings): goes up to the real level", Feed(m, 9, 3800, false), 50);
        Check("after the warm-up: not up any more", Feed(m, 60, 3910, false), 50);
    }

    printf("\n-- cable\n");
    {
        Meter m;
        Feed(m, 30, 3800, false);
        // Cable in: the charger pushes the voltage up at once; the level does not jump
        Check("cable in: same level at first", m.Update(4000, true), 50);
        Check("charging: one point up per minute", Feed(m, 60, 4000, true), 51);
        Check("charging: never down", Feed(m, 30, 3700, true), 51);
        Feed(m, 59 * 30, 4000, true);
        Check("charging 30 min more: 30 points more", m.level(), 81);
        // Cable out: back to the voltage at rest, the level goes down to it (no jump up)
        // Cable out: the charger's voltage is gone; down to the level at rest at once, then as usual
        Check("cable out: down to the level at rest", m.Update(3850, false), 60);
        Check("cable out: stays there", Feed(m, 5, 3850, false), 60);
    }
    {
        Meter m;
        Feed(m, 30, 4100, false);
        Check("full on battery", m.level(), 94);
        Check("cable in, full: stays", Feed(m, 200, 4200, true), 97);
    }

    printf("\n-- low battery warnings\n");
    {
        // One discharge from 30 % to 1 %, one reading a second, 3.7 V going down slowly
        LowAlerts a;
        int low = 0, empty = 0, first_low_at = -1, first_empty_at = -1;
        int64_t t = 0;
        for (int level = 30; level >= 1; level--) {
            for (int s = 0; s < 120; s++, t++) {
                const auto r = a.Update(level, true, 3500 + level * 10, t);
                if (r == LowAlerts::Alert::kLow) { low++; if (first_low_at < 0) first_low_at = level; }
                if (r == LowAlerts::Alert::kEmpty) { empty++; if (first_empty_at < 0) first_empty_at = level; }
            }
        }
        Check("discharge: «Batería baja» once", low, 1);
        Check("... at 15 %", first_low_at, 15);
        Check("discharge: «Conéctame al cargador» once", empty, 1);
        Check("... at 5 %", first_empty_at, 5);
    }
    {
        // Started already at 10 % on battery: once, three minutes after start-up, then never again
        LowAlerts a;
        int low = 0, at = -1;
        for (int64_t t = 0; t < 600; t++) {
            if (a.Update(10, true, 3600, t) == LowAlerts::Alert::kLow) { low++; at = static_cast<int>(t); }
        }
        Check("started at 10 %: one warning", low, 1);
        Check("... three minutes after start-up", at, 180);
    }
    {
        LowAlerts a;
        int low = 0, empty = 0;
        for (int64_t t = 0; t < 300; t++) {
            const auto r = a.Update(3, true, 3420, t);
            low += r == LowAlerts::Alert::kLow;
            empty += r == LowAlerts::Alert::kEmpty;
        }
        Check("started at 3 %: only «Conéctame al cargador»", low * 10 + empty, 1);
    }
    {
        // The morning case: cable in at 10 %, the charge pin flickers (on battery for a few
        // seconds now and then): never a warning
        LowAlerts a;
        int any = 0;
        for (int64_t t = 0; t < 3600; t++) {
            const bool pin_says_battery = (t % 50) < 8;
            any += a.Update(10, pin_says_battery, 3700, t) != LowAlerts::Alert::kNone;
        }
        Check("cable in, flickering charge pin: no warning", any, 0);
    }
    {
        // Started on cable with an empty battery, the pin says "battery", the voltage goes up
        // 10 mV a minute (charging)
        LowAlerts a;
        int any = 0;
        for (int64_t t = 0; t < 1800; t++) {
            any += a.Update(10, true, 3500 + static_cast<int>(t / 6), t) != LowAlerts::Alert::kNone;
        }
        Check("voltage rising (charging, pin wrong): no warning", any, 0);
    }
    {
        // Warned at 15 %; cable in up to 18 % and out again: no second warning (not over 20 %)
        LowAlerts a;
        int low = 0;
        int64_t t = 0;
        for (; t < 240; t++) low += a.Update(15, true, 3650, t) == LowAlerts::Alert::kLow;
        for (; t < 400; t++) low += a.Update(18, false, 3900, t) == LowAlerts::Alert::kLow;
        for (; t < 800; t++) low += a.Update(14, true, 3640, t) == LowAlerts::Alert::kLow;
        Check("charged to 18 % only: no new warning", low, 1);
        // Charged to 40 %, then down again: a new warning
        for (; t < 1000; t++) a.Update(40, false, 4000, t);
        for (; t < 1600; t++) low += a.Update(15, true, 3650, t) == LowAlerts::Alert::kLow;
        Check("charged over 20 %: the next discharge warns again", low, 2);
    }

    printf("\n-- battery log\n");
    {
        using namespace latiddo_battery_log;
        std::vector<uint8_t> mem(16 * kSectorSize, 0xFF);
        int erases = 0;
        Flash f;
        f.size = mem.size();
        f.read = [&](size_t o, void* d, size_t n) { std::memcpy(d, mem.data() + o, n); return true; };
        f.write = [&](size_t o, const void* d, size_t n) {
            const auto* p = static_cast<const uint8_t*>(d);
            for (size_t i = 0; i < n; i++) mem[o + i] &= p[i];  // flash: bits only go 1 -> 0
            return true;
        };
        f.erase_sector = [&](size_t o) { std::fill(mem.begin() + o, mem.begin() + o + kSectorSize, 0xFF); erases++; return true; };

        Log log(f);
        Check("empty flash: no entries", static_cast<int>(log.Load()), 0);
        const uint32_t t0 = 1795176000;  // Friday 2026-11-20 12:00 UTC
        for (int i = 0; i < 100; i++) {
            Entry e;
            e.time = t0 + i * kIntervalSeconds;
            e.pct = static_cast<uint8_t>(100 - i);
            e.mv = static_cast<uint16_t>(4150 - i * 7);
            e.flags = kOnBattery;
            log.Append(e);
        }
        Log again(f);
        Check("after a restart: 100 entries back", static_cast<int>(again.Load()), 100);
        auto last = again.Since(0);
        Check("oldest first", last.front().pct, 100);
        Check("newest last", last.back().pct, 1);
        Check("mV kept", last.back().mv, 4150 - 99 * 7);
        // A power cut in the middle of a write: a half-written entry is ignored
        Entry e;
        e.time = t0 + 100 * kIntervalSeconds;
        e.pct = 50;
        uint8_t raw[kEntrySize];
        Encode(1000, e, raw);
        std::memcpy(mem.data() + 100 * kEntrySize, raw, 7);  // only 7 bytes made it
        Log cut(f);
        Check("half-written entry ignored", static_cast<int>(cut.Load()), 100);
        Check("and the next one is written", cut.Append(e) ? cut.Since(0).back().pct : -1, 50);
        Log after_cut(f);
        Check("read back from flash: 101 entries", static_cast<int>(after_cut.Load()), 101);
        Check("the new one intact (not over the half-written slot)", after_cut.Since(0).back().pct, 50);
        // A month of entries (about 9000): the ring wraps, each sector is erased only a few times
        erases = 0;
        Log month(f);
        month.Load();
        for (int i = 0; i < 30 * 288; i++) {
            Entry m;
            m.time = t0 + (200 + i) * kIntervalSeconds;
            m.pct = 50;
            month.Append(m);
        }
        Check("a month: sector erases (16 sectors, ~2 each)", erases, 34);
        Log reload(f);
        reload.Load();
        Check("after the wrap: the newest entry is found", static_cast<int>(reload.Since(0).back().time - t0) / kIntervalSeconds, 200 + 30 * 288 - 1);
        Check("24 h in RAM", static_cast<int>(reload.Since(reload.Since(0).back().time - kDaySeconds + 1).size()), 288);
    }
    {
        using namespace latiddo_battery_log;
        // 12:00 at 30 %, down 1 % every 5 min to 1 %, then off; back on at 22:00 charging
        std::vector<Entry> v;
        const uint32_t t0 = 1795176000;
        for (int i = 0; i < 30; i++) v.push_back({t0 + i * 300, static_cast<uint16_t>(3800 - i * 10), static_cast<uint8_t>(30 - i), kOnBattery});
        const uint32_t off = v.back().time;
        const uint32_t on = t0 + 10 * 3600;
        for (int i = 0; i < 10; i++) v.push_back({on + i * 300, 3900, static_cast<uint8_t>(5 + i), kCharging});
        const Summary s = Analyse(v);
        Check("crossed 15 % at", static_cast<int>(s.crossed_low - t0) / 300, 15);
        Check("crossed 5 % at", static_cast<int>(s.crossed_empty - t0) / 300, 25);
        Check("last off: the last entry before the gap", static_cast<int>(s.last_off - off), 0);
        Check("back on", static_cast<int>(s.back_on - on), 0);
        // Charging up through 15 % is not a crossing
        std::vector<Entry> up;
        for (int i = 0; i < 20; i++) up.push_back({t0 + i * 300, 3900, static_cast<uint8_t>(5 + i), kCharging});
        Check("charging up through 15 %: not a crossing", static_cast<int>(Analyse(up).crossed_low), 0);
        Check("no gap: no «last off»", static_cast<int>(Analyse(up).last_off), 0);
        Check("no gap: no reason", static_cast<int>(Analyse(up).off_reason), 0);

        // Off for 3 minutes: the first entry after start-up has the boot mark, however short
        std::vector<Entry> s3;
        for (int i = 0; i < 6; i++) s3.push_back({t0 + i * 300, 3800, 50, kOnBattery});
        const uint32_t last = s3.back().time;
        s3.push_back({last + 180, 3790, 49, static_cast<uint8_t>(kOnBattery | BootFlags(Boot::kPowerOn))});
        for (int i = 1; i < 4; i++) s3.push_back({last + 180 + i * 300, 3790, 49, kOnBattery});
        const Summary b = Analyse(s3);
        Check("off 3 min: «last off» is the last entry before", static_cast<int>(b.last_off - last), 0);
        Check("off 3 min: back on at the start-up entry", static_cast<int>(b.back_on - (last + 180)), 0);
        Check("off 3 min: reason power on", static_cast<int>(b.off_reason), static_cast<int>(Boot::kPowerOn));
        // Two start-ups: the latest one
        s3.push_back({s3.back().time + 60, 3780, 48, static_cast<uint8_t>(kOnBattery | BootFlags(Boot::kRestart))});
        const Summary b2 = Analyse(s3);
        Check("two start-ups: the latest", static_cast<int>(b2.back_on - s3.back().time), 0);
        Check("... a restart", static_cast<int>(b2.off_reason), static_cast<int>(Boot::kRestart));
        // An old gap without a mark, then a later start-up: the start-up wins
        std::vector<Entry> mix = {{t0, 3800, 50, kOnBattery}, {t0 + 3000, 3800, 50, kOnBattery},
                                  {t0 + 3300, 3800, 50, kOnBattery},
                                  {t0 + 3400, 3800, 50, static_cast<uint8_t>(BootFlags(Boot::kBrownout))}};
        const Summary m = Analyse(mix);
        Check("gap then start-up: the start-up", static_cast<int>(m.back_on - (t0 + 3400)), 0);
        Check("... brownout", static_cast<int>(m.off_reason), static_cast<int>(Boot::kBrownout));
        // A gap without a mark (entries written before the mark existed): reason unknown
        std::vector<Entry> gap = {{t0, 3800, 50, kOnBattery}, {t0 + 3000, 3800, 50, kOnBattery}};
        Check("gap without a mark: found", static_cast<int>(Analyse(gap).back_on - (t0 + 3000)), 0);
        Check("... reason unknown", static_cast<int>(Analyse(gap).off_reason), 0);
        // The boot bits keep the other flags and survive the flash encoding
        uint8_t raw[kEntrySize];
        const Entry boot{t0, 3700, 40, static_cast<uint8_t>(kCharging | kAsleep | BootFlags(Boot::kFault))};
        Encode(7, boot, raw);
        uint32_t seq = 0;
        Entry back;
        Check("boot entry decodes", Decode(raw, &seq, &back) ? 1 : 0, 1);
        Check("... boot reason kept", static_cast<int>(BootOf(back.flags)), static_cast<int>(Boot::kFault));
        Check("... other flags kept", back.flags & (kCharging | kAsleep), kCharging | kAsleep);
        Check("boot names", std::string(BootName(Boot::kPowerOn)) == "power_on" &&
                            std::string(BootName(Boot::kNone)).empty() ? 1 : 0, 1);
    }

    printf("\n-- power source: cable and full, or battery (the charge pin goes off when full)\n");
    {
        using latiddo_battery_level::Source;
        using S = Source::State;
        auto run = [](Source& s, bool pin, int mv, int64_t from, int seconds, int64_t* t) {
            for (int i = 0; i < seconds; i++) {
                s.Update(pin, mv, from + i);
            }
            *t = from + seconds;
            return s.state();
        };
        int64_t t = 0;
        Source a;
        Check("charging", static_cast<int>(run(a, true, 4170, 0, 60, &t)), static_cast<int>(S::kCharging));
        Check("charge ends (pin off, same voltage): cable, full",
              static_cast<int>(run(a, false, 4165, t, 1, &t)), static_cast<int>(S::kCableFull));
        Check("an hour later, on its charger: still cable, full",
              static_cast<int>(run(a, false, 4170, t, 3600, &t)), static_cast<int>(S::kCableFull));
        Check("a noisy reading for 10 s: still cable",
              static_cast<int>(run(a, false, 4090, t, 10, &t)), static_cast<int>(S::kCableFull));
        run(a, false, 4170, t, 10, &t);
        Check("cable out: the voltage falls 60 mV for 30 s: battery",
              static_cast<int>(run(a, false, 4110, t, 31, &t)), static_cast<int>(S::kBattery));
        Check("... and stays battery when it rises a little",
              static_cast<int>(run(a, false, 4130, t, 60, &t)), static_cast<int>(S::kBattery));
        Check("cable in again: charging", static_cast<int>(run(a, true, 4180, t, 1, &t)), static_cast<int>(S::kCharging));

        Source b;
        run(b, true, 4190, 0, 60, &t);
        Check("cable pulled out while charging (voltage drops 90 mV at once): battery at once",
              static_cast<int>(run(b, false, 4100, t, 1, &t)), static_cast<int>(S::kBattery));
        Source c;
        run(c, true, 3900, 0, 60, &t);
        Check("pin off at 3.9 V: battery", static_cast<int>(run(c, false, 3880, t, 1, &t)), static_cast<int>(S::kBattery));

        Source d;
        Check("start-up with a full battery and no pin: cable, full",
              static_cast<int>(run(d, false, 4120, 0, 1, &t)), static_cast<int>(S::kCableFull));
        Check("... on battery after all: falls under 4.03 V for 30 s",
              static_cast<int>(run(d, false, 4020, t, 31, &t)), static_cast<int>(S::kBattery));
        Source e;
        Check("start-up at 3.95 V: battery", static_cast<int>(run(e, false, 3950, 0, 1, &t)), static_cast<int>(S::kBattery));
        Source f;
        Check("no voltage reading: the pin only (off: battery)",
              static_cast<int>(run(f, false, -1, 0, 5, &t)), static_cast<int>(S::kBattery));
        Check("on_battery / charging / full", d.on_battery() + 2 * a.charging() + 4 * e.full(), 3);
    }

    printf("\n-- charging, the Waveshare (0.6.14): the charger pushes the voltage up 130-210 mV\n");
    {
        using P = Meter::Power;
        // 1. 2 Dec 08:40: on battery at 3576 mV (9 %); cable in: 3788 mV at once, 3855 mV 15 min
        // later. After those 15 min, on battery again, it read 3712 mV (28 %)
        Meter m;
        FeedP(m, 120, 3576, P::kBattery);
        int highest = 0;
        for (int s = 0; s < 900; s++) {
            const int lvl = m.Update(3788 + 67 * s / 900, P::kCharging);
            if (lvl > highest) highest = lvl;
        }
        Check("1. 15 min charging from 9 %: at most 28 % (the real one)", highest <= 28 ? 1 : 0, 1);
        Check("   ... and it went up (not stuck at 9 %)", highest > 9 ? 1 : 0, 1);
        // 5. Cable out after those 15 min: 3712 mV on battery (28 %)
        const int before = m.level();
        const int after = FeedP(m, 120, 3712, P::kBattery);
        Check("5. cable out after 15 min: down at most 5 points", before - after <= 5 ? 1 : 0, 1);
    }
    {
        using P = Meter::Power;
        // 2. 08:51: restarted with the cable in at 3827 mV; 13 % kept in RTC memory (0.6.13: 54 %)
        Meter m;
        m.Resume(13);
        Check("2. restart charging, 13 % kept: 13 %, not 54 %", FeedP(m, 30, 3827, P::kCharging), 13);
        // 3. The same without a kept level (a power cut): the compensated voltage
        Meter n;
        Check("3. restart charging, nothing kept: at most 25 %", FeedP(n, 30, 3827, P::kCharging) <= 25 ? 1 : 0, 1);
    }
    {
        using P = Meter::Power;
        // 4. In the middle of a charge the pin says "battery" for 2 s, the voltage at 3700 mV
        Meter m;
        m.Resume(40);
        FeedP(m, 120, 3950, P::kCharging);
        const int before = m.level();
        FeedP(m, 2, 3700, P::kBattery);
        Check("4. 2 s on battery mid-charge: not down", FeedP(m, 60, 3950, P::kCharging) >= before ? 1 : 0, 1);
    }
    {
        using P = Meter::Power;
        // 6. 2 Dec 09:49-10:29: from 3908 mV to 4157 mV (the fast charge's end), then the charger
        // stops
        Meter m;
        m.Resume(37);
        int last = 37;
        bool never_down = true;
        for (int s = 0; s < 40 * 60; s++) {
            const int mv = s < 25 * 60 ? 3908 + 249 * s / (25 * 60) : 4157;
            const int lvl = m.Update(mv, P::kCharging);
            if (lvl < last) never_down = false;
            last = lvl;
        }
        Check("6. charging: never down", never_down ? 1 : 0, 1);
        FeedP(m, 120 * 60, 4157, P::kCharging);
        Check("   at the fast charge's end, long enough: 99 %", m.level(), 99);
        Check("   the charger stops: 100 %", FeedP(m, 5, 4115, P::kFull), 100);
    }
    {
        using P = Meter::Power;
        // 7. The discharge of 2 Dec 11:22-22:24 (battery log, every 30 min): as the table, +-1
        const int mv[] = {4064, 4023, 3994, 3973, 3947, 3905, 3877, 3857, 3831, 3804, 3786, 3752,
                          3729, 3711, 3690, 3669, 3652, 3630, 3603, 3588, 3569, 3560, 3554, 3554};
        Meter m;
        int worst = 0;
        for (int v : mv) {
            const int diff = FeedP(m, 300, v, P::kBattery) - Percent(v);
            if (diff < 0 ? -diff > worst : diff > worst) worst = diff < 0 ? -diff : diff;
        }
        Check("7. a real discharge on battery: as the table (+-1)", worst <= 1 ? 1 : 0, 1);
    }

    printf("\n-- the Waveshare's own table (0.6.14): its full discharge, 2 Dec 11:22 -> 3 Dec 03:52\n");
    {
        const Curve W = Curve::kWaveshare;
        Check("W 4.06 V (a charge just ended)", Percent(4060, W), 100);
        Check("W 3.80 V (11 h 48 min left of 16.5 h)", Percent(3800, W), 72);
        Check("W 3.65 V (8 h 23 min left; the generic table: 15)", Percent(3650, W), 51);
        Check("W 3.58 V (6 h 48 min left: 41 %)", Percent(3580, W), 41);
        Check("W 3.50 V (2 h 07 min left: 13 %)", Percent(3500, W), 13);
        Check("W 3.44 V (switched off at 3.436 V)", Percent(3440, W), 1);
        Check("W 3.30 V (never 0)", Percent(3300, W), 1);
        Check("the generic table stays (3.65 V: 15)", Percent(3650), 15);
        int last = 101;
        bool down = true;
        for (int mv = 3000; mv <= 4300; mv += 5) {
            const int p = Percent(mv, W);
            if (mv > 3000 && p < last) down = false;
            last = p;
        }
        Check("W never goes down as the voltage goes up", down ? 1 : 0, 1);

        // The battery log every 30 min: {minutes since 11:22, mV}; it switched off at minute 989
        struct Entry {
            int minute;
            int mv;
        };
        const Entry log[] = {{0, 4064},   {30, 4023},  {60, 3994},  {90, 3973},  {120, 3947}, {150, 3905},
                             {180, 3877}, {210, 3857}, {240, 3831}, {270, 3804}, {300, 3786}, {330, 3752},
                             {360, 3729}, {390, 3711}, {420, 3690}, {450, 3669}, {480, 3652}, {511, 3630},
                             {541, 3603}, {571, 3588}, {601, 3569}, {631, 3560}, {661, 3554}, {691, 3547},
                             {721, 3537}, {751, 3524}, {781, 3520}, {811, 3515}, {841, 3507}, {871, 3498},
                             {901, 3485}, {931, 3473}, {961, 3455}, {986, 3436}};
        const int kEnd = 989;
        using P = Meter::Power;
        Meter m(W);
        LowAlerts alerts;
        int worst = 0, worst_minute = 0;
        int low_left = -1, empty_left = -1;
        int64_t now = 0;
        for (const Entry& e : log) {
            int shown = 0;
            // 5 min of readings at that voltage (one a second), the warnings once a second too
            for (int s = 0; s < 300; s++, now++) {
                shown = m.Update(e.mv, P::kBattery);
                const auto a = alerts.Update(shown, true, e.mv, now);
                if (a == LowAlerts::Alert::kLow && low_left < 0) low_left = kEnd - e.minute;
                if (a == LowAlerts::Alert::kEmpty && empty_left < 0) empty_left = kEnd - e.minute;
            }
            const int real = (100 * (kEnd - e.minute) + kEnd / 2) / kEnd;
            const int diff = shown > real ? shown - real : real - shown;
            if (diff > worst) {
                worst = diff;
                worst_minute = e.minute;
            }
        }
        printf("      (worst: %d points at minute %d)\n", worst, worst_minute);
        Check("W replay: the level shown is the time left, +-5 points", worst <= 5 ? 1 : 0, 1);
        Check("W replay: «Batería baja» with 1.5-3 h left", low_left >= 90 && low_left <= 180 ? 1 : 0, 1);
        Check("W replay: «Conéctame» with 20-75 min left (log every 30 min)", empty_left >= 20 && empty_left <= 75 ? 1 : 0, 1);
        printf("      («Batería baja» %d min before the end, «Conéctame» %d min)\n", low_left, empty_left);

        // Charging with this table: 2 Dec 08:40, 3576 mV on battery (40-41 % by time), cable in:
        // 3788 mV at once, 3855 15 min later; on battery again 3712 mV (59 %)
        Meter c(W);
        FeedP(c, 120, 3576, P::kBattery);
        Check("W 3576 mV on battery: 40 % (by time, 40-41)", c.level(), 40);
        int highest = 0;
        for (int s = 0; s < 900; s++) {
            const int lvl = c.Update(3788 + 67 * s / 900, P::kCharging);
            if (lvl > highest) highest = lvl;
        }
        Check("W 15 min charging: up, at most the real 59 %", highest > 40 && highest <= 59 ? 1 : 0, 1);
    }

    printf("\n-- Wi-Fi power save (0.6.14): LOW_POWER only on battery\n");
    {
        using latiddo_wifi_rules::Effective;
        Check("Waveshare on battery, standby: LOW_POWER", Effective(0, true, true), 0);
        Check("Waveshare on cable, standby: no power save", Effective(0, true, false), 2);
        Check("DIY without a battery, standby: no power save", Effective(0, false, false), 2);
        Check("... even if its pin said battery", Effective(0, false, true), 2);
        Check("a conversation (PERFORMANCE) on battery: as asked", Effective(2, true, true), 2);
        Check("BALANCED: as asked", Effective(1, true, false), 1);
        Check("on battery with the portal open: no power save", Effective(0, true, true, true), 2);
        Check("DIY without a battery, portal open: no power save", Effective(0, false, false, true), 2);

        latiddo_wifi_rules::PortalWindow w;
        Check("portal never asked: closed", w.Awake(0) ? 1 : 0, 0);
        Check("first request: it opens (the level changes now)", w.Request(1000) ? 1 : 0, 1);
        Check("a request 5 s later: already open (no change)", w.Request(6000) ? 1 : 0, 0);
        Check("1 min 59 s after the last: open", w.Awake(6000 + 119000) ? 1 : 0, 1);
        Check("2 min after the last: closed (LOW_POWER again)", w.Awake(6000 + 120000) ? 1 : 0, 0);
        Check("a request after that: it opens again", w.Request(6000 + 200000) ? 1 : 0, 1);
        // The portal every 5 s for 10 min, then closed: open all the time, closed 2 min later
        latiddo_wifi_rules::PortalWindow p;
        int opens = 0;
        bool always = true;
        for (int64_t t = 0; t <= 600000; t += 5000) {
            if (p.Request(t)) opens++;
            if (!p.Awake(t + 4999)) always = false;
        }
        Check("portal every 5 s for 10 min: one change, open all along", opens == 1 && always ? 1 : 0, 1);
        Check("... and 2 min after its last request, closed", p.Awake(600000 + 120000) ? 1 : 0, 0);
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

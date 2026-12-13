#ifndef LATIDDO_BATTERY_LOG_H
#define LATIDDO_BATTERY_LOG_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Battery log of the Latiddo boards that measure their battery: one entry every kIntervalSeconds
// (time, %, mV, charging, talking / standby), kept in flash so it survives an empty battery.
// Plain C++ (no ESP-IDF): the flash is reached through three functions, so the whole log is
// unit-tested on the PC (tests/battery_test.cc) with a RAM "flash".
//
// Storage: a ring of 16-byte entries in its own flash area (latiddo_power: the "batlog"
// partition, 64 KB), only appended: a sector is erased when the ring enters it, never rewritten.
// 288 entries a day = 4.5 KB a day, so each 4 KB sector is erased about once every two weeks
// (64 KB): far below the flash's 100 000 erase cycles. Each entry has a sequence number and a
// CRC: after a power cut in the middle of a write that entry is ignored, the rest stays.
namespace latiddo_battery_log {

constexpr int kIntervalSeconds = 5 * 60;
constexpr int kDaySeconds = 24 * 3600;
constexpr size_t kEntrySize = 16;
constexpr size_t kSectorSize = 4096;
// A gap longer than this between two entries means the robot was off (or had no clock); a
// shorter one too when the second entry has a boot mark (kBootMask)
constexpr int kOffGapSeconds = 2 * kIntervalSeconds + 60;

enum Flags : uint8_t {
    kCharging = 1,
    kTalking = 2,   // not in standby (a conversation)
    kOnBattery = 4,
    kAsleep = 8,    // dimmed screen (power save)
    // bits 4-6: the first entry after start-up, with why the robot started (Boot, 0 = not one)
    kBootMask = 0x70,
};

// Why the robot started (ESP-IDF's reset reason, latiddo_power), in the first entry after it
enum class Boot : uint8_t {
    kNone = 0,
    kPowerOn = 1,   // it had been off: battery cut, power button, cable into a dead battery
    kRestart = 2,   // a restart from the firmware (portal, update, Wi-Fi setup)
    kFault = 3,     // it restarted by itself: crash or watchdog
    kBrownout = 4,  // the supply voltage fell too low
    kOther = 5,
};
constexpr int kBootShift = 4;
constexpr uint8_t BootFlags(Boot b) {
    return static_cast<uint8_t>(static_cast<uint8_t>(b) << kBootShift);
}
constexpr Boot BootOf(uint8_t flags) {
    return static_cast<Boot>((flags & kBootMask) >> kBootShift);
}
const char* BootName(Boot b);  // "power_on", "restart", "fault", "brownout", "other", "" (none)

struct Entry {
    uint32_t time = 0;  // UTC seconds
    uint16_t mv = 0;
    uint8_t pct = 0;
    uint8_t flags = 0;
};

struct Flash {
    size_t size = 0;  // a multiple of kSectorSize
    std::function<bool(size_t offset, void* data, size_t len)> read;
    std::function<bool(size_t offset, const void* data, size_t len)> write;
    std::function<bool(size_t offset)> erase_sector;
};

class Log {
public:
    explicit Log(Flash flash) : flash_(std::move(flash)) {}

    // Reads the whole area: finds where to write next and keeps the entries in RAM (time order).
    // Returns how many valid entries there are.
    size_t Load();
    bool Append(const Entry& e);
    // The entries since `from` (UTC), oldest first
    std::vector<Entry> Since(uint32_t from) const;
    size_t slots() const { return flash_.size / kEntrySize; }

private:
    Flash flash_;
    uint32_t seq_ = 1;
    size_t next_ = 0;
    std::vector<Entry> entries_;  // the last kKeep, oldest first
    static constexpr size_t kKeep = kDaySeconds / kIntervalSeconds + 32;
};

// Encoding of one entry (sequence number, entry -> 16 bytes with CRC), and back
void Encode(uint32_t seq, const Entry& e, uint8_t out[kEntrySize]);
bool Decode(const uint8_t in[kEntrySize], uint32_t* seq, Entry* e);

// What the portal shows under the chart, from the entries of the last 24 h (oldest first).
// 0 when it did not happen.
struct Summary {
    uint32_t crossed_low = 0;    // the last time it went down through 15 % (on battery)
    uint32_t crossed_empty = 0;  // ... through 5 %
    // The latest time the robot was off or restarted: the first entry after start-up (boot mark),
    // however short the gap, or a gap over kOffGapSeconds (entries written before the boot mark)
    uint32_t last_off = 0;       // the last entry before it
    uint32_t back_on = 0;        // the first entry after it
    Boot off_reason = Boot::kNone;  // kNone: a gap without a boot mark (reason unknown)
};
Summary Analyse(const std::vector<Entry>& entries, int low = 15, int empty = 5);

}  // namespace latiddo_battery_log

#endif  // LATIDDO_BATTERY_LOG_H

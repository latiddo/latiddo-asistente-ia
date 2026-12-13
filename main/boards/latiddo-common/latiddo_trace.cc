#include "latiddo_trace.h"

#include <cstdio>
#include <ctime>
#include <memory>

#include <esp_attr.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

namespace latiddo_trace {

namespace {

constexpr uint32_t kMagic = 0x4C545232;  // "LTR2" (0.6.6: 192 entries; "LTR1" had 96)

struct Entry {
    uint32_t ms;     // since its start-up
    uint32_t utc;    // 0: no clock
    int32_t value;
    uint8_t ev;
};

struct Ring {
    uint32_t magic;
    uint32_t head;   // next slot
    uint32_t count;
    uint32_t boots;
    Entry e[kEntries];
};

RTC_NOINIT_ATTR Ring ring;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

const char* Name(uint8_t ev) {
    switch (static_cast<Ev>(ev)) {
        case Ev::kBoot: return "boot";
        case Ev::kState: return "state";
        case Ev::kTtsStart: return "tts_start";
        case Ev::kTtsStop: return "tts_stop";
        case Ev::kFinishDone: return "answer_played";
        case Ev::kLateAudio: return "late_audio_dropped";
        case Ev::kQueueFull: return "queue_full_dropped";
        case Ev::kAbort: return "abort";
        case Ev::kPowerSave: return "wifi_power_save";
        case Ev::kChannelOpen: return "channel_open";
        case Ev::kChannelClose: return "channel_close";
        case Ev::kWakeWord: return "wake_word";
        case Ev::kBattery: return "battery_mv";
        case Ev::kOnBattery: return "on_battery";
        case Ev::kListening: return "wake_word_on";
        case Ev::kBatteryMin: return "battery_min_mv";
        case Ev::kAudioLost: return "audio_lost";
        case Ev::kAudioOld: return "audio_old";
        case Ev::kLimiter: return "limiter_db10";
        case Ev::kStt: return "heard_chars";
        case Ev::kHeardSpeaking: return "heard_while_speaking";
        case Ev::kRssi: return "rssi";
        case Ev::kListenMode: return "listen_mode";
        case Ev::kToolCall: return "tool_call";
        case Ev::kToolWait: return "tool_wait";
        case Ev::kBatteryRestMin: return "battery_rest_min_mv";
        case Ev::kWifiLost: return "wifi_lost";
        case Ev::kWifiBack: return "wifi_back";
        case Ev::kSearchFail: return "search_fail";
        case Ev::kSearchCode: return "search_code";
        default: return "?";
    }
}

}  // namespace

void Boot(int reset_reason) {
    portENTER_CRITICAL(&lock);
    if (ring.magic != kMagic || ring.head >= kEntries || ring.count > kEntries) {
        ring.magic = kMagic;
        ring.head = 0;
        ring.count = 0;
        ring.boots = 0;
    }
    ring.boots++;
    portEXIT_CRITICAL(&lock);
    Note(Ev::kBoot, reset_reason);
}

void Note(Ev e, int32_t value) {
    const time_t now = time(nullptr);
    Entry x;
    x.ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    x.utc = now > 1735689600 ? static_cast<uint32_t>(now) : 0;  // after 2025-01-01: a real clock
    x.value = value;
    x.ev = static_cast<uint8_t>(e);
    portENTER_CRITICAL(&lock);
    if (ring.magic == kMagic) {
        ring.e[ring.head] = x;
        ring.head = (ring.head + 1) % kEntries;
        if (ring.count < kEntries) {
            ring.count++;
        }
    }
    portEXIT_CRITICAL(&lock);
}

std::string EventsJson(int last) {
    auto held = std::make_unique<Ring>();
    Ring& copy = *held;
    portENTER_CRITICAL(&lock);
    copy = ring;
    portEXIT_CRITICAL(&lock);
    std::string out = "[";
    if (copy.magic == kMagic && last > 0) {
        const uint32_t n = copy.count < static_cast<uint32_t>(last) ? copy.count : static_cast<uint32_t>(last);
        const uint32_t start = (copy.head + kEntries - n) % kEntries;
        char buf[96];
        for (uint32_t k = 0; k < n; k++) {
            const Entry& x = copy.e[(start + k) % kEntries];
            snprintf(buf, sizeof(buf), "%s[%lu,%lu,\"%s\",%ld]", k == 0 ? "" : ",", static_cast<unsigned long>(x.ms),
                     static_cast<unsigned long>(x.utc), Name(x.ev), static_cast<long>(x.value));
            out += buf;
        }
    }
    return out + "]";
}

std::string Json() {
    // a copy on the heap (about 3 KB: too big for the HTTP task's stack frame)
    auto held = std::make_unique<Ring>();
    Ring& copy = *held;
    portENTER_CRITICAL(&lock);
    copy = ring;
    portEXIT_CRITICAL(&lock);
    std::string out = "{\"boots\":" + std::to_string(copy.magic == kMagic ? copy.boots : 0) + ",\"events\":[";
    if (copy.magic == kMagic) {
        const uint32_t start = (copy.head + kEntries - copy.count) % kEntries;
        char buf[96];
        for (uint32_t k = 0; k < copy.count; k++) {
            const Entry& x = copy.e[(start + k) % kEntries];
            snprintf(buf, sizeof(buf), "%s[%lu,%lu,\"%s\",%ld]", k == 0 ? "" : ",", static_cast<unsigned long>(x.ms),
                     static_cast<unsigned long>(x.utc), Name(x.ev), static_cast<long>(x.value));
            out += buf;
        }
    }
    return out + "]}";
}

}  // namespace latiddo_trace

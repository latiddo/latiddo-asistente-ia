#ifndef LATIDDO_TRACE_H
#define LATIDDO_TRACE_H

#include <cstdint>
#include <string>

// A small diary of what happens around a conversation, to find out why a spoken answer was cut:
// the device states, the server's TTS start / stop, audio that came late or did not fit, aborts,
// the Wi-Fi power save, the audio channel, the wake word, and each start-up with its reset reason;
// since 0.6.6 also the cable plugged in / out and «Latido» switched on / off on battery; since 0.6.9
// what happened in each answer (latiddo_answer: the battery's voltage and its dip, lost packets,
// the peak limiter, speech heard while talking, the Wi-Fi signal, the listening mode).
// The last kEntries events, in RTC memory that survives a restart after a fault (not a power cut),
// so the events before a crash can still be read. GET /api/debug/events (latiddo_portal).
namespace latiddo_trace {

constexpr int kEntries = 192;  // 96 until 0.6.5b

enum class Ev : uint8_t {
    kBoot = 1,        // value: esp_reset_reason()
    kState,           // value: the new DeviceState
    kTtsStart,
    kTtsStop,         // value: audio packets still queued
    kFinishDone,      // after a TTS stop, the answer played to the end: value ms waited
    kLateAudio,       // value: packets that came after the answer was over (dropped)
    kQueueFull,       // value: packets that did not fit the decode queue (dropped)
    kAbort,           // value: AbortReason
    kPowerSave,       // value: PowerSaveLevel (0 low power, 1 balanced, 2 performance)
    kChannelOpen,
    kChannelClose,
    kWakeWord,        // value: the state when it was heard
    kBattery,         // value: mV at the start of an answer (0.6.13: on any source)
    kOnBattery,       // the power source changed (0.6.6): value 1 battery, 0 cable
    kListening,       // «Latido» switched on / off by the power save in standby (0.6.6): value 1 / 0
    // per spoken answer (0.6.9, latiddo_answer); kBattery above is noted at its start on battery
    kBatteryMin,      // the lowest voltage while it played, mV (0.6.13: on any source)
    kAudioLost,       // voice packets that never came
    kAudioOld,        // voice packets that came late or twice
    kLimiter,         // on battery, the largest cut of a peak, tenths of a dB
    kStt,             // the server recognised a sentence: its characters
    kHeardSpeaking,   // ... while the robot was talking (it cut the answer): its characters
    kRssi,            // the conversation's channel opened: the Wi-Fi signal, dBm
    kListenMode,      // the listening mode: 0 auto stop, 1 manual, 2 realtime (listens while talking)
    kToolCall,        // the server called one of the device's tools (0.6.13; never its name or data)
    kToolWait,        // an answer that had a tool called in its middle (noted at its end, no wait)
    kBatteryRestMin,  // 0.6.13, at an answer's start: the lowest voltage at rest since the last one, mV
    kWifiLost,        // 0.6.14: the Wi-Fi dropped; value: the reason (wifi_err_reason_t, 200 beacon timeout...)
    kWifiBack,        // 0.6.14: an address again after a drop; value: the signal, dBm
    kSearchFail,      // 0.6.16: a web search failed; value: latiddo_websearch_rules::Failure (3 dns, 5 tls...)
    kSearchCode,      // ... and its code: the esp_err_t (0x801A...) or the HTTP status
};

void Boot(int reset_reason);          // once, first thing at start-up
void Note(Ev e, int32_t value = 0);   // any task (not from an ISR)
// {"boots": n, "events": [[ms since its start-up, utc or 0, "name", value], ...]} oldest first
std::string Json();
// Only the last `last` events, as [[ms, utc, "name", value], ...] («Contar un fallo», 0.6.13): codes
// and numbers only, never a text of the user
std::string EventsJson(int last);

}  // namespace latiddo_trace

#endif  // LATIDDO_TRACE_H

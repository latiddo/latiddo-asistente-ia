#include "latiddo_answer.h"

#include <atomic>

#include <esp_log.h>
#include <wifi_manager.h>

#include "latiddo_power.h"
#include "latiddo_trace.h"

#define TAG "LatiddoAnswer"

namespace latiddo_answer {

namespace {

std::atomic<bool> active{false};
std::atomic<int> lost{0};
std::atomic<int> old{0};
std::atomic<int> limited{0};       // the largest cut, tenths of a dB
bool sag = false;                  // the fast voltage readings run (application task)

}  // namespace

void Start() {
    if (active.exchange(true)) {
        return;  // a second TTS start in the same answer
    }
    lost = 0;
    old = 0;
    limited = 0;
    sag = false;
    if (latiddo_power::Present()) {  // 0.6.13: on any source (was on battery only)
        const latiddo_power::Battery b = latiddo_power::GetBattery();
        if (b.millivolts > 0) {
            latiddo_trace::Note(latiddo_trace::Ev::kBattery, b.millivolts);
        }
        sag = latiddo_power::SagStart();
    }
}

void End() {
    if (!active.exchange(false)) {
        return;
    }
    if (sag) {
        sag = false;
        const int min = latiddo_power::SagStop();
        if (min > 0) {
            latiddo_trace::Note(latiddo_trace::Ev::kBatteryMin, min);
        }
    }
    const int l = lost.exchange(0), o = old.exchange(0), d = limited.exchange(0);
    if (l > 0) {
        latiddo_trace::Note(latiddo_trace::Ev::kAudioLost, l);
    }
    if (o > 0) {
        latiddo_trace::Note(latiddo_trace::Ev::kAudioOld, o);
    }
    if (d > 0) {
        latiddo_trace::Note(latiddo_trace::Ev::kLimiter, d);
    }
    if (l > 0 || o > 0 || d > 0) {
        ESP_LOGI(TAG, "Answer: %d packets lost, %d late, peaks cut by up to %d.%d dB", l, o, d / 10, d % 10);
    }
}

void AudioLost(int packets) {
    if (packets > 0) {
        lost += packets;
    }
}

void AudioOld() {
    old++;
}

void Limited(int db10) {
    int cur = limited.load();
    while (db10 > cur && !limited.compare_exchange_weak(cur, db10)) {
    }
}

void Heard(int chars, bool while_speaking) {
    latiddo_trace::Note(while_speaking ? latiddo_trace::Ev::kHeardSpeaking : latiddo_trace::Ev::kStt, chars);
}

void ChannelOpened() {
    latiddo_trace::Note(latiddo_trace::Ev::kRssi, WifiManager::GetInstance().GetRssi());
}

}  // namespace latiddo_answer

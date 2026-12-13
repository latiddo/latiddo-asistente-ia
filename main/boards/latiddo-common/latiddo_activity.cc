#include "latiddo_activity.h"

#include <atomic>

#include <esp_log.h>
#include <esp_timer.h>

#include "latiddo_power.h"

#define TAG "LatiddoActivity"

namespace latiddo_activity {

namespace {

std::atomic<const char*> pending{nullptr};
std::atomic<int64_t> pending_us{0};

}  // namespace

void Notify(const char* why) {
    pending_us = esp_timer_get_time();
    pending = why != nullptr ? why : "activity";
    ESP_LOGI(TAG, "Activity: %s", why != nullptr ? why : "");
    latiddo_power::WakeUp();  // does nothing without the battery power save
}

const char* Take() {
    const char* why = pending.exchange(nullptr);
    if (why == nullptr) {
        return nullptr;
    }
    if (esp_timer_get_time() - pending_us.load() > static_cast<int64_t>(kMaxAgeMs) * 1000) {
        return nullptr;
    }
    return why;
}

bool Pending() {
    return pending.load() != nullptr;
}

}  // namespace latiddo_activity

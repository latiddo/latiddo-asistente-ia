#include "latiddo_face.h"

#include <atomic>
#include <cstring>
#include <mutex>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "display/lvgl_display/gif/lvgl_gif.h"
#include "settings.h"

#define TAG "LatiddoFace"

LV_IMAGE_DECLARE(latiddo_claude_wink);  // latiddo_claude_images.c

namespace latiddo_face {

namespace {

namespace rules = latiddo_face_rules;

constexpr const char* kNvs = "latiddo_look";

std::atomic<int> eyes{0};                // index in rules::kEyes
std::atomic<bool> eyes_changed{false};
std::atomic<int> rest{0};                // latiddo_face_rules::Rest

std::mutex mu;
std::string chosen = "neutral";          // «Dejar esta cara fija» (0.6.14)
std::string request;                     // the face asked from the portal
int64_t request_us = 0;

// The wink with the eyes' colour: a copy of latiddo_claude_wink (PSRAM), made when first needed
lv_image_dsc_t wink;
uint8_t* wink_data = nullptr;
int wink_eyes = -1;                      // the colour of the copy

// LvglGif: every palette it reads (the global one when a GIF opens, a frame's local one)
void Filter(uint8_t* rgb, int count) {
    rules::RecolorPalette(rgb, count, rules::kEyes[eyes.load()].rgb);
}

}  // namespace

void Init() {
    Settings s(kNvs, false);
    const std::string id = s.GetString("eyes", rules::kEyes[0].id);
    const int i = rules::EyesIndex(id.c_str());
    eyes = i < 0 ? 0 : i;
    LvglGif::SetPaletteFilter(Filter);
    ESP_LOGI(TAG, "Eyes: %s", rules::kEyes[eyes.load()].name);
    const std::string face = s.GetString("face", "neutral");
    {
        std::lock_guard<std::mutex> lock(mu);
        chosen = rules::FaceIndex(face.c_str()) >= 0 ? face : "neutral";
    }
    const std::string r = s.GetString("rest", "face");
    const int ri = rules::RestIndex(r.c_str());
    rest = static_cast<int>(ri < 0 ? rules::Rest::kFace : rules::kRests[ri].rest);
    ESP_LOGI(TAG, "In standby: %s (fixed face %s)", rules::RestId(GetRest()), Chosen().c_str());
}

bool IsFace(const std::string& id) {
    return rules::FaceIndex(id.c_str()) >= 0;
}

void Request(const std::string& id) {
    std::lock_guard<std::mutex> lock(mu);
    request = id;
    request_us = esp_timer_get_time();
}

std::string TakeRequest() {
    std::lock_guard<std::mutex> lock(mu);
    if (request.empty()) {
        return "";
    }
    std::string id;
    id.swap(request);
    if (esp_timer_get_time() - request_us > static_cast<int64_t>(kRequestMs) * 1000) {
        ESP_LOGI(TAG, "Face %s asked too long ago: dropped", id.c_str());
        return "";
    }
    return id;
}

const rules::Eyes& Eyes() {
    return rules::kEyes[eyes.load()];
}

bool SetEyes(const std::string& id) {
    const int i = rules::EyesIndex(id.c_str());
    if (i < 0) {
        return false;
    }
    {
        Settings s(kNvs, true);
        s.SetString("eyes", rules::kEyes[i].id);
    }
    eyes = i;
    eyes_changed = true;
    ESP_LOGI(TAG, "Eyes now %s", rules::kEyes[i].name);
    return true;
}

bool TakeEyesChanged() {
    return eyes_changed.exchange(false);
}

rules::Rest GetRest() {
    return static_cast<rules::Rest>(rest.load());
}

bool Fixed() {
    return GetRest() == rules::Rest::kFixed;
}

bool HasRequest() {
    std::lock_guard<std::mutex> lock(mu);
    return !request.empty();
}

std::string Chosen() {
    std::lock_guard<std::mutex> lock(mu);
    return chosen;
}

bool SetRest(rules::Rest r, const std::string& face) {
    if (!face.empty() && rules::FaceIndex(face.c_str()) < 0) {
        return false;
    }
    std::string now;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (!face.empty()) {
            chosen = face;
        }
        now = chosen;
    }
    {
        Settings s(kNvs, true);
        s.SetString("rest", rules::RestId(r));
        s.SetString("face", now);
    }
    rest = static_cast<int>(r);
    eyes_changed = true;  // the display draws the standby face again
    ESP_LOGI(TAG, "In standby: %s (fixed face %s)", rules::RestId(r), now.c_str());
    return true;
}

const lv_image_dsc_t* Wink() {
    const int e = eyes.load();
    if (e == 0) {
        return &latiddo_claude_wink;  // cyan: the original
    }
    if (wink_data == nullptr) {
        wink_data = static_cast<uint8_t*>(
            heap_caps_malloc(latiddo_claude_wink.data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (wink_data == nullptr) {
            ESP_LOGW(TAG, "No memory for the wink's copy: the cyan one");
            return &latiddo_claude_wink;
        }
        wink = latiddo_claude_wink;
        wink.data = wink_data;
        wink_eyes = -1;
    }
    if (wink_eyes != e) {
        const uint8_t* from = latiddo_claude_wink.data;
        const uint32_t to = rules::kEyes[e].rgb;
        for (uint32_t i = 0; i + 1 < latiddo_claude_wink.data_size; i += 2) {
            const uint16_t px = static_cast<uint16_t>(from[i] | from[i + 1] << 8);
            const uint16_t now = rules::Recolor565(px, to);
            wink_data[i] = static_cast<uint8_t>(now);
            wink_data[i + 1] = static_cast<uint8_t>(now >> 8);
        }
        wink_eyes = e;
    }
    return &wink;
}

}  // namespace latiddo_face

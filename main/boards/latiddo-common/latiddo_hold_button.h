#ifndef LATIDDO_HOLD_BUTTON_H
#define LATIDDO_HOLD_BUTTON_H

#include <array>
#include <cstdint>
#include <functional>
#include <utility>

#include "button.h"

// Upstream's Button with
// - long presses of their own length (espressif/button: a BUTTON_LONG_PRESS_START callback with
//   event_args.long_press.press_time): 1 s back in the travel mode's menu
//   (latiddo_buttons::MainHoldBack) and 3 s to leave it (latiddo_buttons::MainHold). The board's
//   OnLongPress keeps its own time (CONFIG_BUTTON_LONG_PRESS_TIME_MS) and fires on the way;
// - a callback per number of clicks (upstream's OnMultipleClick keeps only one callback): the
//   button component fires BUTTON_MULTIPLE_CLICK at the end of the series, for the exact count, and
//   never a single or double click with it, so 3 and 4 clicks never mix.
class LatiddoButton : public Button {
public:
    using Button::Button;

    // Up to kHolds lengths per button (0.6.3: 1 s back in the travel mode's menu, 3 s leave it)
    void OnHold(uint16_t ms, std::function<void()> callback) {
        if (button_handle_ == nullptr || holds_ >= on_hold_.size()) {
            return;
        }
        on_hold_[holds_] = std::move(callback);
        button_event_args_t args = {};
        args.long_press.press_time = ms;
        iot_button_register_cb(button_handle_, BUTTON_LONG_PRESS_START, &args, [](void* handle, void* usr_data) {
            auto* callback = static_cast<std::function<void()>*>(usr_data);
            if (*callback) {
                (*callback)();
            }
        }, &on_hold_[holds_]);
        holds_++;
    }

    void OnClicks(uint8_t count, std::function<void()> callback) {
        if (button_handle_ == nullptr || count < 3 || count >= on_clicks_.size()) {
            return;
        }
        on_clicks_[count] = std::move(callback);
        button_event_args_t args = {};
        args.multiple_clicks.clicks = count;
        iot_button_register_cb(button_handle_, BUTTON_MULTIPLE_CLICK, &args, [](void* handle, void* usr_data) {
            auto* callback = static_cast<std::function<void()>*>(usr_data);
            if (*callback) {
                (*callback)();
            }
        }, &on_clicks_[count]);
    }

private:
    std::array<std::function<void()>, 3> on_hold_;
    size_t holds_ = 0;
    std::array<std::function<void()>, 6> on_clicks_;  // by count, 3..5
};

#endif  // LATIDDO_HOLD_BUTTON_H

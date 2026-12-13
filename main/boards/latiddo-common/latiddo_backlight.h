#ifndef LATIDDO_BACKLIGHT_H
#define LATIDDO_BACKLIGHT_H

// Latiddo (0.6.11): the PWM backlight of upstream (boards/common/backlight.*, untouched) with
//  - on_off: the PWM only switches the backlight on (any brightness > 0: 100 %) or off (0). Some
//    ST7789 modules ignore the PWM (the new DIY's, 25 Nov 2026: the same brightness at 25 kHz,
//    2 kHz, 1 kHz and 250 Hz, from 10 to 100 %), so the DIY dims by software instead, the same with
//    every module (LatiddoDisplay::SetSoftDim, through the hook below);
//  - a hook called on every step of a change with the brightness (0..100). It runs in the
//    esp_timer task: it must be quick and must not take the display lock;
//  - one serial log line at the end of each change (target reached, not on each 5 ms step).

#include "backlight.h"

#include <cinttypes>
#include <functional>
#include <utility>

#include <driver/ledc.h>
#include <esp_log.h>

class LatiddoPwmBacklight : public PwmBacklight {
public:
    LatiddoPwmBacklight(gpio_num_t pin, bool output_invert, uint32_t freq_hz = 25000, bool on_off = false)
        : PwmBacklight(pin, output_invert, freq_hz), pin_(pin), freq_hz_(freq_hz), on_off_(on_off) {
        ESP_LOGI("Backlight", "PWM on GPIO %d at %" PRIu32 " Hz (asked %" PRIu32 " Hz)%s",
                 static_cast<int>(pin_), ledc_get_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0), freq_hz_,
                 on_off_ ? ", on / off only" : "");
    }

    void OnLevel(std::function<void(uint8_t)> hook) { on_level_ = std::move(hook); }

    void SetBrightnessImpl(uint8_t brightness) override {
        const uint8_t pwm = on_off_ ? (brightness > 0 ? 100 : 0) : brightness;
        PwmBacklight::SetBrightnessImpl(pwm);
        if (on_level_) {
            on_level_(brightness);
        }
        if (brightness == target_brightness_) {
            ESP_LOGI("Backlight", "GPIO %d: %u %% -> duty %" PRIu32 "/1023, %" PRIu32 " Hz",
                     static_cast<int>(pin_), static_cast<unsigned>(brightness),
                     (1023u * pwm) / 100u,  // what upstream sets (the LEDC reads it back a period late)
                     ledc_get_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0));
        }
    }

private:
    gpio_num_t pin_;
    uint32_t freq_hz_;
    bool on_off_;
    std::function<void(uint8_t)> on_level_;
};

#endif  // LATIDDO_BACKLIGHT_H

#ifndef LATIDDO_BATTERY_H
#define LATIDDO_BATTERY_H

#include <driver/gpio.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_oneshot.h>

// A single-cell Li-ion / LiPo battery read on an ADC pin through a resistor divider, for a
// Latiddo board without a power-management chip (latiddo-proto, portable version). Optionally a
// "cable present" pin (USB 5 V through a divider, 68k / 100k: high = on cable).
//
//   battery + --[R top]--+--[R bottom]-- GND        divider = (R top + R bottom) / R bottom
//                        +-- adc_gpio (and 100 nF to GND)
//
// ADC1 pins only (GPIO1-10 on the ESP32-S3): ADC2 does not work while Wi-Fi is on.
class LatiddoBattery {
public:
    LatiddoBattery(gpio_num_t adc_gpio, float divider, gpio_num_t cable_gpio);
    ~LatiddoBattery();

    bool ok() const { return adc_ != nullptr; }
    int Millivolts();  // battery voltage (average of a few readings), -1 when it cannot be read
                       // (percentage and smoothing: latiddo_battery_level)
    bool OnCable();    // the cable pin is high; false without a cable pin

private:
    adc_oneshot_unit_handle_t adc_ = nullptr;
    adc_cali_handle_t cali_ = nullptr;
    adc_channel_t channel_ = ADC_CHANNEL_0;
    float divider_;
    gpio_num_t cable_gpio_;
};

#endif  // LATIDDO_BATTERY_H

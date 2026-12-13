// SPDX-License-Identifier: MIT
// Derived from xiaozhi-esp32 (https://github.com/78/xiaozhi-esp32), main/boards/waveshare/esp32-s3-touch-lcd-1.54/power_manager.h.
// Copyright (c) 2025 Shenzhen Xinzhi Future Technology Co., Ltd.
// Copyright (c) 2025 Project Contributors
// Changes for Latiddo: Copyright (c) 2026 Latiddo (hola@latiddo.com), under the same MIT License.
#pragma once
#include <vector>
#include <functional>
#include <esp_log.h>

#include <esp_timer.h>
#include <driver/gpio.h>
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

#include <math.h>

class PowerManager
{
private:
    gpio_num_t charging_pin_ = GPIO_NUM_NC;
    gpio_num_t bat_adc_pin_ = GPIO_NUM_NC;
    gpio_num_t bat_power_pin_ = GPIO_NUM_NC;
    adc_oneshot_unit_handle_t adc_handle_ = NULL;
    adc_cali_handle_t adc_cali_handle_ = NULL;
    adc_channel_t adc_channel_;
    bool do_calibration = false;
    bool adc_calibration_init(adc_unit_t unit, adc_channel_t channel, adc_atten_t atten, adc_cali_handle_t *out_handle)
    {
        adc_cali_handle_t handle = NULL;
        esp_err_t ret = ESP_FAIL;
        bool calibrated = false;

        if (!calibrated)
        {
            ESP_LOGI("power_manager", "calibration scheme version is %s", "Curve Fitting");
            adc_cali_curve_fitting_config_t cali_config = {
                .unit_id = unit,
                .chan = channel,
                .atten = atten,
                .bitwidth = ADC_BITWIDTH_DEFAULT,
            };
            ret = adc_cali_create_scheme_curve_fitting(&cali_config, &handle);
            if (ret == ESP_OK)
            {
                calibrated = true;
            }
        }

        *out_handle = handle;
        if (ret == ESP_OK)
        {
            ESP_LOGI("power_manager", "Calibration Success");
        }
        else if (ret == ESP_ERR_NOT_SUPPORTED || !calibrated)
        {
            ESP_LOGW("power_manager", "eFuse not burnt, skip software calibration");
        }
        else
        {
            ESP_LOGE("power_manager", "Invalid arg or no memory");
        }
        return calibrated;
    }

public:
    PowerManager(gpio_num_t charging_pin, gpio_num_t bat_adc_pin, gpio_num_t bat_power_pin) : charging_pin_(charging_pin),
                                                                                              bat_adc_pin_(bat_adc_pin),
                                                                                              bat_power_pin_(bat_power_pin)
    {
        // 初始化充电引脚
        if (charging_pin_ != GPIO_NUM_NC)
        {
            gpio_config_t io_conf = {};
            io_conf.intr_type = GPIO_INTR_DISABLE;
            io_conf.mode = GPIO_MODE_INPUT;
            io_conf.pin_bit_mask = 1ULL << charging_pin_;
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
            gpio_config(&io_conf);
        }
        // 初始化电池使能引脚
        if (bat_power_pin_ != GPIO_NUM_NC)
        {
            // Latiddo: high before it becomes an output, so it never drives low for a moment
            gpio_set_level(bat_power_pin_, 1);
            gpio_config_t io_conf = {};
            io_conf.intr_type = GPIO_INTR_DISABLE;
            io_conf.mode = GPIO_MODE_OUTPUT;
            io_conf.pin_bit_mask = 1ULL << bat_power_pin_;
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
            gpio_config(&io_conf);
        }
        
        // 初始化adc
        if (bat_adc_pin_ != GPIO_NUM_NC)
        {
            adc_oneshot_unit_init_cfg_t init_config = {};
            init_config.ulp_mode = ADC_ULP_MODE_DISABLE;
            if (bat_adc_pin_ >= GPIO_NUM_1 && bat_adc_pin_ <= GPIO_NUM_10)
            {
                init_config.unit_id = ADC_UNIT_1;
                adc_channel_ = (adc_channel_t)((int)bat_adc_pin_ - 1);
            }
            else if (bat_adc_pin_ >= GPIO_NUM_11 && bat_adc_pin_ <= GPIO_NUM_20)
            {
                init_config.unit_id = ADC_UNIT_2;
                adc_channel_ = (adc_channel_t)((int)bat_adc_pin_ - 11);
            }
            else
            {
                return;
            }
            ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config, &adc_handle_));
            adc_oneshot_chan_cfg_t config = {};
            config.bitwidth = ADC_BITWIDTH_DEFAULT;
            config.atten = ADC_ATTEN_DB_12;
            ESP_ERROR_CHECK(adc_oneshot_config_channel(adc_handle_, adc_channel_, &config));
            do_calibration = adc_calibration_init(init_config.unit_id, adc_channel_, config.atten, &adc_cali_handle_);
        }
    }

    ~PowerManager()
    {
        if (adc_handle_)
        {
            ESP_ERROR_CHECK(adc_oneshot_del_unit(adc_handle_));
        }
        // if (adc_cali_handle_)
        // {
        //     ESP_ERROR_CHECK(adc_cali_delete_scheme_line_fitting(adc_cali_handle_));
        // }
    }

    // Latiddo: the battery voltage in millivolts (average of 16 readings, times 3 for the divider
    // on the board), or -1 without ADC or calibration. The percentage and the smoothing
    // are latiddo-common/latiddo_battery_level (it used to be a step of 20 here, from 1 reading).
    int GetBatteryMillivolts(void)
    {
        if (adc_handle_ == nullptr || !do_calibration)
        {
            return -1;
        }
        constexpr int kSamples = 16;
        int sum = 0;
        int count = 0;
        for (int i = 0; i < kSamples; i++)
        {
            int raw = 0;
            int mv = 0;
            if (adc_oneshot_read(adc_handle_, adc_channel_, &raw) != ESP_OK ||
                adc_cali_raw_to_voltage(adc_cali_handle_, raw, &mv) != ESP_OK)
            {
                continue;
            }
            sum += mv;
            count++;
        }
        if (count == 0)
        {
            return -1;
        }
        return sum * 3 / count;
    }

    // Latiddo (0.6.9): two readings only, for the voltage's dip during an answer (every 20 ms,
    // latiddo_power::SagStart); -1 without ADC or calibration
    int GetBatteryMillivoltsFast(void)
    {
        if (adc_handle_ == nullptr || !do_calibration)
        {
            return -1;
        }
        int sum = 0;
        int count = 0;
        for (int i = 0; i < 2; i++)
        {
            int raw = 0;
            int mv = 0;
            if (adc_oneshot_read(adc_handle_, adc_channel_, &raw) == ESP_OK &&
                adc_cali_raw_to_voltage(adc_cali_handle_, raw, &mv) == ESP_OK)
            {
                sum += mv;
                count++;
            }
        }
        return count == 0 ? -1 : sum * 3 / count;
    }

    bool IsCharging(void)
    {
        if (charging_pin_ != GPIO_NUM_NC)
        {
            return gpio_get_level(charging_pin_) == 0 ? true : false;
        }
        return false;
    }
    
    bool IsDischarging(void)
    {
        if (charging_pin_ != GPIO_NUM_NC)
        {
            return gpio_get_level(charging_pin_) == 1;
        }
        return true;
    }

    // Latiddo: the battery hold pin (BATTERY_EN_PIN) is also held (gpio_hold_en): its level stays
    // high whatever reconfigures the pad later, and through a restart that is not a power cut
    // (esp_restart, a crash, a watchdog), where it used to drop while the chip booted again, so the
    // board powered itself off on battery. PowerOff releases the hold first.
    void PowerOff(void)
    {
        if (bat_power_pin_ != GPIO_NUM_NC)
        {
            gpio_hold_dis(bat_power_pin_);
            gpio_set_level(bat_power_pin_, 0);
        }
    }
    void PowerON(void)
    {
        if (bat_power_pin_ != GPIO_NUM_NC)
        {
            gpio_set_level(bat_power_pin_, 1);
            gpio_hold_dis(bat_power_pin_);  // a hold left by the run before: the new level first
            gpio_set_level(bat_power_pin_, 1);
            gpio_hold_en(bat_power_pin_);
        }
    }
};

#include "latiddo_battery.h"

#include <esp_adc/adc_cali_scheme.h>
#include <esp_log.h>

#define TAG "LatiddoBattery"

LatiddoBattery::LatiddoBattery(gpio_num_t adc_gpio, float divider, gpio_num_t cable_gpio)
    : divider_(divider), cable_gpio_(cable_gpio) {
    if (cable_gpio_ != GPIO_NUM_NC) {
        gpio_config_t io = {};
        io.pin_bit_mask = 1ULL << cable_gpio_;
        io.mode = GPIO_MODE_INPUT;
        io.pull_up_en = GPIO_PULLUP_DISABLE;
        io.pull_down_en = GPIO_PULLDOWN_DISABLE;  // the divider's bottom resistor pulls it down
        io.intr_type = GPIO_INTR_DISABLE;
        gpio_config(&io);
    }
    if (adc_gpio == GPIO_NUM_NC) {
        return;
    }
    adc_unit_t unit;
    if (adc_oneshot_io_to_channel(adc_gpio, &unit, &channel_) != ESP_OK || unit != ADC_UNIT_1) {
        ESP_LOGE(TAG, "GPIO%d is not an ADC1 pin: no battery reading", adc_gpio);
        return;
    }
    adc_oneshot_unit_init_cfg_t unit_cfg = {};
    unit_cfg.unit_id = ADC_UNIT_1;
    unit_cfg.ulp_mode = ADC_ULP_MODE_DISABLE;
    if (adc_oneshot_new_unit(&unit_cfg, &adc_) != ESP_OK) {
        ESP_LOGE(TAG, "ADC1 not available: no battery reading");
        adc_ = nullptr;
        return;
    }
    adc_oneshot_chan_cfg_t chan_cfg = {};
    chan_cfg.atten = ADC_ATTEN_DB_12;  // up to about 3.1 V on the pin
    chan_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc_, channel_, &chan_cfg));
    adc_cali_curve_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = ADC_UNIT_1;
    cali_cfg.chan = channel_;
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &cali_) != ESP_OK) {
        cali_ = nullptr;
        ESP_LOGW(TAG, "No ADC calibration in eFuse: rough battery reading");
    }
    ESP_LOGI(TAG, "Battery on GPIO%d (divider x%d/100), cable pin %d", adc_gpio,
             static_cast<int>(divider_ * 100), cable_gpio_);
}

LatiddoBattery::~LatiddoBattery() {
    if (cali_ != nullptr) {
        adc_cali_delete_scheme_curve_fitting(cali_);
    }
    if (adc_ != nullptr) {
        adc_oneshot_del_unit(adc_);
    }
}

int LatiddoBattery::Millivolts() {
    if (adc_ == nullptr) {
        return -1;
    }
    constexpr int kSamples = 8;
    int sum = 0;
    int count = 0;
    for (int i = 0; i < kSamples; i++) {
        int raw = 0;
        if (adc_oneshot_read(adc_, channel_, &raw) != ESP_OK) {
            continue;
        }
        int mv = 0;
        if (cali_ == nullptr || adc_cali_raw_to_voltage(cali_, raw, &mv) != ESP_OK) {
            mv = raw * 3100 / 4095;  // no calibration: linear estimate
        }
        sum += mv;
        count++;
    }
    if (count == 0) {
        return -1;
    }
    return static_cast<int>(static_cast<float>(sum) / count * divider_);
}

bool LatiddoBattery::OnCable() {
    return cable_gpio_ != GPIO_NUM_NC && gpio_get_level(cable_gpio_) == 1;
}

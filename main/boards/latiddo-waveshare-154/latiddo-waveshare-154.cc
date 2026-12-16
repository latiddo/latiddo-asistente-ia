// SPDX-License-Identifier: MIT
// Derived from xiaozhi-esp32 (https://github.com/78/xiaozhi-esp32), main/boards/waveshare/esp32-s3-touch-lcd-1.54/esp32-s3-touch-lcd-1.54.cc.
// Copyright (c) 2025 Shenzhen Xinzhi Future Technology Co., Ltd.
// Copyright (c) 2025 Project Contributors
// Changes for Latiddo: Copyright (c) 2026 Latiddo (hola@latiddo.com), under the same MIT License.
#include "wifi_board.h"
#include "codecs/box_audio_codec.h"
#include "display/lcd_display.h"
#include "latiddo_display.h"
#include "latiddo_activity.h"
#include "latiddo_battery_level.h"
#include "latiddo_buttons.h"
#include "latiddo_claude.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_flight.h"
#include "latiddo_alarms.h"
#include "latiddo_focus.h"
#include "latiddo_habits.h"
#include "latiddo_draw.h"
#include "latiddo_shopping.h"
#include "latiddo_home.h"
#include "latiddo_telegram.h"
#include "latiddo_websearch.h"
#include "latiddo_hold_button.h"
#include "latiddo_infos.h"
#include "latiddo_portal.h"
#include "latiddo_power.h"
#include "latiddo_silence.h"
#include "latiddo_trace.h"
#include "latiddo_wifi_rules.h"
#include "latiddo_tuning.h"
#include "latiddo_reminders.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "mcp_server.h"

#include <esp_log.h>
#include <esp_system.h>
#include "i2c_device.h"
#include <driver/i2c_master.h>
#include <wifi_station.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>

#include <esp_attr.h>
#include <esp_timer.h>
#include <mutex>

#include "assets/lang_config.h"

#include <esp_lcd_touch_cst816s.h>
#include <esp_lvgl_port.h>
#include "driver/gpio.h"

#include "iot_button.h"

#include "power_manager.h"
#include "esp_ota_ops.h"

#define TAG "latiddo_waveshare_154"

class CustomButton: public LatiddoButton{
public:
    // Polled as upstream's buttons (no power-save mode: there is no light sleep to wake from);
    // LatiddoButton adds the 3 s press (latiddo_hold_button.h)
    explicit CustomButton(gpio_num_t gpio) : LatiddoButton(gpio) {}
    void OnPressDownDel(void) {
        if (button_handle_ == nullptr) {
            return;
        }
        on_press_down_ = NULL;
        iot_button_unregister_cb(button_handle_, BUTTON_PRESS_DOWN, nullptr);
    }
    void OnPressUpDel(void) {
        if (button_handle_ == nullptr) {
            return;
        }
        on_press_up_ = NULL;
        iot_button_unregister_cb(button_handle_, BUTTON_PRESS_UP, nullptr);
    }
};



class LatiddoWaveshare154 : public WifiBoard {
private:
    CustomButton pwr_button_;
    CustomButton volume_up_button_;
    CustomButton volume_down_button_;
    i2c_master_bus_handle_t i2c_bus_;
    LcdDisplay* display_;
    PowerManager* power_manager_ = nullptr;
    // percentage and smoothing (latiddo-common), with this board's own voltage table (0.6.14)
    latiddo_battery_level::Meter battery_meter_{latiddo_battery_level::Curve::kWaveshare};
    // The charge pin goes off when the battery is full with the cable still in: Source tells
    // "cable, charged" from "on battery" with the voltage (latiddo-common)
    latiddo_battery_level::Source battery_source_;
    std::mutex battery_mutex_;                     // the status bar and get_device_status ask

    void InitializePowerManager() {
        power_manager_ = new PowerManager(BATTERY_CHARGING_PIN, BATTERY_ADC_PIN, BATTERY_EN_PIN);
        power_manager_->PowerON();
        // the voltage's dip during an answer, for the diary (0.6.9)
        static PowerManager* fast_pm = power_manager_;
        latiddo_power::SetFastMillivolts([]() { return fast_pm->GetBatteryMillivoltsFast(); });
    }

    // Latiddo battery power save (latiddo-common/latiddo_power.*): on battery, dimmed screen and
    // "sleepy" face after 60 s idle, never powers off by itself (power off: long press of the
    // power button), never dimmed during the Focus. On cable (the charge pin says charging) it is
    // off. It also wakes the screen for timers and reminders that end.
    void InitializePowerSave() {
        // 0.6.11: «Batería: No» in the portal: USB only. Without a battery the charger reports
        // «charging, 100 %» for ever; no level, no power save, «Sin batería · por USB»
        if (!latiddo_tuning::HasBattery()) {
            latiddo_power::InitNoBattery();
            return;
        }
        // the first reading of the source (pin and voltage: on cable with a full battery too)
        battery_source_.Update(power_manager_->IsCharging(), power_manager_->GetBatteryMillivolts(),
                               esp_timer_get_time() / 1000000);
        latiddo_power::Init(battery_source_.on_battery());
    }

    void InitializeI2c() {
        // Initialize I2C peripheral
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = (i2c_port_t)0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }
    
    void InitializeSpi() {
        ESP_LOGI(TAG, "Initialize QSPI bus");
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_MOSI_PIN;
        buscfg.miso_io_num = DISPLAY_MISO_PIN;
        buscfg.sclk_io_num = DISPLAY_CLK_PIN;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeTouch()
    {
        esp_err_t ret = ESP_OK;
        esp_lcd_touch_handle_t touch_handle;

        esp_lcd_panel_io_handle_t tp_io_handle = NULL;

        esp_lcd_panel_io_i2c_config_t tp_io_config = {};
        tp_io_config.dev_addr = ESP_LCD_TOUCH_IO_I2C_CST816S_ADDRESS;
        tp_io_config.scl_speed_hz = 100000;
        tp_io_config.control_phase_bytes = 1;
        tp_io_config.dc_bit_offset = 0;
        tp_io_config.lcd_cmd_bits = 8;
        tp_io_config.lcd_param_bits = 0;
        tp_io_config.flags.disable_control_phase = 1;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &tp_io_config, &tp_io_handle));

        esp_lcd_touch_config_t tp_cfg = {
            .x_max = DISPLAY_WIDTH,
            .y_max = DISPLAY_HEIGHT,
            .rst_gpio_num = TOOUCH_RST_PIN,
            .int_gpio_num = TOOUCH_INT_PIN,
            .flags = {
                .swap_xy = 0,
                .mirror_x = 0,
                .mirror_y = 0,
            },
        };
        ESP_LOGI(TAG, "Initialize touch controller CST816");
        ret = esp_lcd_touch_new_i2c_cst816s(tp_io_handle, &tp_cfg, &touch_handle);
        if (ret == ESP_OK)
        {
            const lvgl_port_touch_cfg_t touch_cfg = {
                .disp = lv_display_get_default(), 
                .handle = touch_handle,
            };
            lvgl_port_add_touch(&touch_cfg);
            ESP_LOGI(TAG, "Touch panel initialized successfully");
        }
    }

    void InitializeLcdDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;
        // 液晶屏控制IO初始化
        ESP_LOGI(TAG, "Install panel IO");
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = DISPLAY_SPI_MODE;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &io_config, &panel_io));


        // 初始化液晶屏驱动芯片
        ESP_LOGI(TAG, "Install LCD driver");
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = DISPLAY_RGB_ORDER;
        panel_config.bits_per_pixel = 16;

        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel));
         
       
        esp_lcd_panel_reset(panel);
 
        esp_lcd_panel_init(panel);
        esp_lcd_panel_invert_color(panel, DISPLAY_INVERT_COLOR);
        esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY);
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);

        
        // Latiddo screens (boot, Wi-Fi QR, activation), amber bars and idle scenes (latiddo-common)
        display_ = new LatiddoDisplay(panel_io, panel,
                                    DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY
                                    );
    }

    void InitializeButtons() {
        // Any press is activity: idle count from zero, normal face (latiddo_activity). The main
        // button also remembers whether the press found the screen dimmed: then its click only
        // wakes the robot (latiddo_buttons::MainPressDown)
        pwr_button_.OnPressDown([]() { latiddo_buttons::MainPressDown("power button"); });
        // PLUS: the volume at once on the press, outside the travel mode (latiddo_buttons)
        volume_up_button_.OnPressDown([]() { latiddo_buttons::PlusPressDown(); });
        // Vol-: down in the travel mode's menu, at once on the press (latiddo_buttons)
        volume_down_button_.OnPressDown([]() { latiddo_buttons::MinusPressDown(); });

        pwr_button_.OnPressUp([this]() {
            pwr_button_.OnClick([this]() {
                // Dismiss an alert, else answer the Focus question, else talk (latiddo_buttons,
                // shared with the web portal)
                latiddo_buttons::MainClick();
            });
            pwr_button_.OnLongPress([this]() {
                printf("Power button long press\n");
                // Latiddo: not in flight mode, where the press goes on to 3 s and leaves it
                if (!latiddo_buttons::PowerOffAllowed()) {
                    return;
                }
                // gpio_set_level(BATTERY_EN_PIN, 0);
                if (power_manager_ != nullptr){
                    power_manager_->PowerOff();
                }
            });
            // Latiddo: held 3 s, leave the flight mode (latiddo_flight)
            pwr_button_.OnHold(latiddo_buttons::kHoldMs, []() { latiddo_buttons::MainHold(); });

            // Latiddo: during the Focus (block, break or "¿Descanso?" / "¿Otro bloque?") a double
            // press leaves it; outside the Focus it shows the info screens (Inicio, Recordatorio,
            // Claude; latiddo_buttons::DoubleClick). Single, double and triple press (Wi-Fi
            // setup) never mix: the button component waits for the end of the series and fires
            // one of them.
            pwr_button_.OnDoubleClick([this]() {
                latiddo_buttons::DoubleClick();
            });
            // 3 clicks: the Wi-Fi setup, except on a habit's notice («Hoy no», also when the notice
            // went during the series) and in travel mode (nothing); 5 clicks: «¿Activar?» the
            // travel mode
            pwr_button_.OnClicks(3, [this]() {
                if (!latiddo_buttons::TripleClick()) {
                    EnterWifiConfigMode();
                }
            });
            pwr_button_.OnClicks(4, []() { latiddo_buttons::QuadClick(); });
            pwr_button_.OnClicks(5, []() { latiddo_buttons::FiveClicks(); });  // «¿Activar?»
            // Held 1 s: back in the travel mode's menu. Registered last, so the long press (power
            // off, 1.5 s) keeps its own time (latiddo_hold_button.h)
            pwr_button_.OnHold(latiddo_buttons::kBackHoldMs, []() { latiddo_buttons::MainHoldBack(); });
            pwr_button_.OnPressUpDel();
        });

        // Latiddo: "Volumen 60 %" for a moment, then the clock again (latiddo_buttons, shared
        // with the web portal). PLUS: everything happens on its press (PlusPressDown: the volume,
        // or up in the travel mode's menu)
        volume_up_button_.OnLongPress([this]() {
            if (!latiddo_buttons::PlusMaxAllowed()) {
                return;  // the travel mode's menu or a habit's notice: not the volume
            }
            Board::GetInstance().GetAudioCodec()->SetOutputVolume(100);
            GetDisplay()->ShowNotification(Lang::Strings::MAX_VOLUME);
        });

        // Vol-: a step down; on a habit's notice «Hoy no» (latiddo_buttons::MinusClick)
        volume_down_button_.OnClick([this]() {
            latiddo_buttons::MinusClick();
        });

        // Latiddo: Vol- long press turns the silence mode (latiddo_silence) on for 60 min, or off.
        // It used to set the volume to 0 ("Silenciado"); Vol- clicks still go down to 0.
        volume_down_button_.OnLongPress([this]() {
            if (latiddo_flight::TakesKeys()) {
                return;  // the travel mode's menu (and its silence) keeps it
            }
            latiddo_buttons::Silence(!latiddo_silence::Active());
        });

#if CONFIG_USE_DEVICE_AEC
        // 0.6.13: «Escucharte siempre mientras habla» on / off, saved (upstream switched the echo
        // canceller, not saved); the echo canceller itself stays on
        volume_down_button_.OnDoubleClick([this]() {
            auto& app = Application::GetInstance();
            // not in the travel mode's menu: VOL- twice there is two boxes down
            if (app.GetDeviceState() == kDeviceStateIdle && !latiddo_flight::TakesKeys()) {
                const bool on = !latiddo_power::TalkOver();
                latiddo_power::SetTalkOver(on);
                GetDisplay()->ShowNotification(on ? "Escucha siempre: sí"
                                                  : "Escucha siempre: no");  // 146-154 px of 240
            }
        });
#endif
    }

    // 初始化工具
    void InitializeTools() {
        auto &mcp_server = McpServer::GetInstance();
        mcp_server.AddTool("self.system.reconfigure_wifi",
            "Reboot the device and enter WiFi configuration mode.\n"
            "**CAUTION** You must ask the user to confirm this action.",
            PropertyList(), [this](const PropertyList& properties) {
                EnterWifiConfigMode();
                return true;
            });
        // self.timer.* and self.reminder.* (latiddo-common), as on latiddo-proto. A timer or
        // reminder that ends while the power save has dimmed the screen wakes it up
        // (latiddo_power sets the wake handler).
        latiddo_reminders::RegisterTools();          // self.timer.start / list / cancel
        latiddo_reminders::RegisterReminderTools();  // self.reminder.add / list / update / delete
        // self.focus.* (latiddo-common). The power save stays awake during the Focus (no dimming,
        // no "sleepy" face while it lasts; latiddo_power sets the wake handler). The long press of
        // the power button keeps powering off; the Focus is stopped by voice or a double press.
        latiddo_focus::RegisterTools();              // self.focus.start / stop / status / continue
        latiddo_alarms::Init();                      // alarms (lnvs), self.alarm.set / delete (0.6.27)
        latiddo_conversation::RegisterTools();       // self.conversation.end, self.idle.play
        latiddo_silence::RegisterTools();            // self.silence.set / off
        latiddo_portal::RegisterTools();             // self.portal.address
        latiddo_infos::Init();                       // info screens: city (NVS) and weather
        latiddo_claude::Init();                      // Claude notices (NVS), self.claude.usage
        latiddo_habits::Init();                      // habits (NVS), self.habits.today / done
        latiddo_shopping::Init();                    // shopping list (lnvs), self.shopping
        latiddo_draw::RegisterTools();               // self.screen.draw (0.6.31)
        latiddo_websearch::Init();                   // «Buscar en internet»: self.web.search (if not xiaozhi.me)
        latiddo_home::Init();                        // Home Assistant: self.home (only with address and token)
        latiddo_telegram::Init();                    // Telegram: the bot (0.6.23; its task only with a token)
    }

public:
    LatiddoWaveshare154() :
        pwr_button_(PWR_BUTTON_GPIO),
        volume_up_button_(VOLUME_UP_BUTTON_GPIO),
        volume_down_button_(VOLUME_DOWN_BUTTON_GPIO) {
        // Latiddo: the battery hold pin first (high and held, power_manager.h): on battery the board
        // stays on only while it is high
        InitializePowerManager();
        latiddo_trace::Boot(static_cast<int>(esp_reset_reason()));  // the diagnostic diary (RTC memory)
        latiddo_clock::Init();  // TZ before the version check sets the clock
        latiddo_flight::Init();  // a flight mode saved before a restart (NVS)
        latiddo_tuning::Init();  // «Latido» sensitivity (NVS), before the audio service loads the model
        InitializePowerSave();
        InitializeI2c();
        InitializeSpi();
        InitializeLcdDisplay();
        InitializeTouch();
        InitializeButtons();
        InitializeTools();
        GetBacklight()->RestoreBrightness();
    }

    // Flight mode saved before a restart: no network at all (latiddo_flight takes the device to
    // standby without it); leaving the flight mode restarts the robot to connect
    virtual void StartNetwork() override {
        if (latiddo_flight::OfflineBoot()) {
            return;
        }
        WifiBoard::StartNetwork();
    }

    // Start SNTP the first time the network comes up, then pass every event on unchanged
    virtual void SetNetworkEventCallback(NetworkEventCallback callback) override {
        // and the web portal (latiddo_portal) while connected to the home Wi-Fi
        WifiBoard::SetNetworkEventCallback(
            latiddo_portal::WithPortal(latiddo_clock::WithSntp(latiddo_flight::WithFlight(std::move(callback)))));
    }

    // Setup network and DHCP hostname: "Latiddo-XXXX" instead of "Xiaozhi-XXXX"
    virtual std::string GetSsidPrefix() override {
        return "Latiddo";
    }

    virtual AudioCodec* GetAudioCodec() override {
       static BoxAudioCodec audio_codec(
            i2c_bus_, 
            AUDIO_INPUT_SAMPLE_RATE, 
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, 
            AUDIO_I2S_GPIO_BCLK, 
            AUDIO_I2S_GPIO_WS, 
            AUDIO_I2S_GPIO_DOUT, 
            AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, 
            AUDIO_CODEC_ES8311_ADDR, 
            AUDIO_CODEC_ES7210_ADDR, 
            true);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
    
    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }

    // Battery level for the top bar and self.get_device_status (about every second): the common
    // percentage and smoothing (latiddo_battery_level), then latiddo_power (power save, number in
    // the top bar, cable and low battery notices, chat and portal)
    // 0.6.14: the level shown is kept in RTC memory (it survives a restart, not a power cut):
    // after a restart with the cable in, the charger's voltage would say 30-45 points too many
    static constexpr uint32_t kKeptMagic = 0x4C415400;  // "LAT" and the level in the low byte
    virtual bool GetBatteryLevel(int &level, bool& charging, bool& discharging) override {
        if (!latiddo_tuning::HasBattery()) {
            return false;  // 0.6.11: no battery fitted (portal setting): no icon, no level
        }
        std::lock_guard<std::mutex> lock(battery_mutex_);
        static RTC_NOINIT_ATTR uint32_t kept_level;
        static bool resumed = false;
        if (!resumed) {
            resumed = true;
            const esp_reset_reason_t why = esp_reset_reason();
            if ((kept_level & 0xFFFFFF00) == kKeptMagic && why != ESP_RST_POWERON && why != ESP_RST_BROWNOUT) {
                battery_meter_.Resume(static_cast<int>(kept_level & 0xFF));
            }
        }
        const int mv = power_manager_->GetBatteryMillivolts();
        battery_source_.Update(power_manager_->IsCharging(), mv, esp_timer_get_time() / 1000000);
        charging = battery_source_.charging();
        discharging = battery_source_.on_battery();
        using Power = latiddo_battery_level::Meter::Power;
        level = battery_meter_.Update(mv, charging ? Power::kCharging : discharging ? Power::kBattery : Power::kFull);
        if (mv > 0) {
            kept_level = kKeptMagic | static_cast<uint32_t>(level);
        }
        latiddo_power::Report(level, charging, discharging, battery_meter_.millivolts(), battery_source_.full());
        return true;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) {
            latiddo_power::WakeUp();
        }
        // 0.6.14: LOW_POWER only on battery and with the portal quiet (latiddo_wifi_rules); the
        // source changing and the portal's window set it again (latiddo_power). The log keeps the
        // level set, not the one asked.
        latiddo_power::NoteWifiAsked(static_cast<int>(level));
        const auto set = static_cast<PowerSaveLevel>(latiddo_wifi_rules::Effective(
            static_cast<int>(level), latiddo_power::Present(), latiddo_power::OnBattery(),
            latiddo_power::PortalAwake()));
        latiddo_trace::Note(latiddo_trace::Ev::kPowerSave, static_cast<int32_t>(set));
        WifiBoard::SetPowerSaveLevel(set);
    }
};

DECLARE_BOARD(LatiddoWaveshare154);

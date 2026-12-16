// SPDX-License-Identifier: MIT
// Derived from xiaozhi-esp32 (https://github.com/78/xiaozhi-esp32), main/boards/wk-esp32s3-dev/wk-esp32s3-dev.cc.
// Copyright (c) 2025 Shenzhen Xinzhi Future Technology Co., Ltd.
// Copyright (c) 2025 Project Contributors
// Changes for Latiddo: Copyright (c) 2026 Latiddo (hola@latiddo.com), under the same MIT License.
#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/lcd_display.h"
#include "latiddo_display.h"
#include "latiddo_backlight.h"
#include "latiddo_battery.h"
#include "latiddo_battery_level.h"
#include "latiddo_buttons.h"
#include "latiddo_claude.h"
#include "latiddo_activity.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_flight.h"
#include "latiddo_menu.h"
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
#include "latiddo_server.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "led/single_led.h"
#include "assets/lang_config.h"
#include <esp_log.h>
#include <esp_system.h>
#include <mutex>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <driver/spi_common.h>

#define TAG "LatiddoProto"

// Latiddo proto: ESP32-S3 N16R8, INMP441 + MAX98357A (simplex I2S),
// ST7789 240x240 (CS on GPIO 11 since 0.6.9, SPI mode 3), Vol+/Vol- buttons and one LED.
// Based on wk-esp32s3-dev (no motor control, LCD variant).
class LatiddoProto : public WifiBoard {
private:
    // Portable version (LATIDDO_BATTERY in config.h, off by default). Compiled always, used only
    // when it is on: with cable only nothing here runs.
    static constexpr bool kBattery = LATIDDO_BATTERY != 0;
    LatiddoBattery* battery_ = nullptr;
    latiddo_battery_level::Meter battery_meter_;  // percentage and smoothing (latiddo-common)
    std::mutex battery_mutex_;                     // the status bar and get_device_status ask

    LatiddoButton boot_button_;  // + the 3 s press (latiddo_hold_button.h)
    LatiddoButton volume_up_button_;  // PLUS: + the 2 s press (travel mode)
    Button volume_down_button_;
    Display* display_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_MOSI_PIN;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = DISPLAY_CLK_PIN;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeLcdDisplay() {
        ESP_LOGD(TAG, "Install LCD panel IO");
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = DISPLAY_SPI_MODE;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &io_config, &panel_io_));

        ESP_LOGD(TAG, "Install LCD driver");
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = DISPLAY_RGB_ORDER;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io_, &panel_config, &panel_));

        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_, DISPLAY_INVERT_COLOR));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel_, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel_, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));

        display_ = new LatiddoDisplay(panel_io_, panel_,
                                     DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                     DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
                                     DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y,
                                     DISPLAY_SWAP_XY);
    }

    void InitializeButtons() {
        // Any press is activity: idle count from zero, normal face (latiddo_activity)
        boot_button_.OnPressDown([]() { latiddo_buttons::MainPressDown("BOOT"); });
        // PLUS: the volume at once on the press, outside the travel mode (latiddo_buttons)
        volume_up_button_.OnPressDown([]() { latiddo_buttons::PlusPressDown(); });
        // Vol-: down in the travel mode's menu, at once on the press (latiddo_buttons)
        volume_down_button_.OnPressDown([]() { latiddo_buttons::MinusPressDown(); });

        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            // 0.6.20: «¿Cambiar de servidor?» on screen (also while a server that does not answer
            // keeps Latiddo starting): the click is its «sí», not the Wi-Fi setup
            if (app.GetDeviceState() == kDeviceStateStarting && !latiddo_server::Pending()) {
                EnterWifiConfigMode();
                return;
            }
            // Dismiss an alert, else answer the Focus question, else talk (latiddo_buttons,
            // shared with the web portal)
            latiddo_buttons::MainClick();
        });

        // Long press: stop the Focus mode (BOOT had no long press before; outside a Focus it
        // does nothing)
        boot_button_.OnLongPress([this]() {
            if (latiddo_alarms::HandleStop("long press")) {
                return;  // an alarm: stopped (0.6.27)
            }
            latiddo_focus::HandleLongPress();
        });
        // Held 3 s: leave the travel mode (latiddo_flight; the long press above comes first, on
        // the way, and does nothing then: there is no Focus in travel mode)
        boot_button_.OnHold(latiddo_buttons::kHoldMs, []() { latiddo_buttons::MainHold(); });
        // Held 1 s: back in the travel mode's menu. After the long press above, so that one keeps
        // its own time (latiddo_hold_button.h)
        boot_button_.OnHold(latiddo_buttons::kBackHoldMs, []() { latiddo_buttons::MainHoldBack(); });
        // 3, 4, 5 clicks: in the travel mode's menu that many boxes down; 5 clicks outside it:
        // «¿Activar?» the travel mode
        boot_button_.OnClicks(3, []() { latiddo_buttons::TripleClick(); });
        boot_button_.OnClicks(4, []() { latiddo_buttons::QuadClick(); });
        boot_button_.OnClicks(5, []() { latiddo_buttons::FiveClicks(); });

        // Double press: stops the Focus, as on latiddo-waveshare-154; outside a Focus, the info
        // screens (latiddo_buttons::DoubleClick). The button component fires either the click or
        // the double press at the end of the series, never both.
        boot_button_.OnDoubleClick([this]() {
            latiddo_buttons::DoubleClick();
        });

        // Latiddo: "Volumen 60 %" for a moment, then the clock again (latiddo_buttons, shared
        // with the web portal). PLUS: everything happens on its press (PlusPressDown: the volume,
        // or up in the travel mode's menu)
        volume_up_button_.OnLongPress([this]() {
            if (!latiddo_buttons::PlusMaxAllowed()) {
                return;  // the travel mode's menu or a habit's notice: not the volume
            }
            GetAudioCodec()->SetOutputVolume(100);
            GetDisplay()->ShowNotification(Lang::Strings::MAX_VOLUME);
        });

        // Vol-: a step down; on a habit's notice «Hoy no» (latiddo_buttons::MinusClick)
        volume_down_button_.OnClick([this]() {
            latiddo_buttons::MinusClick();
        });

        // Vol- long press: the silence mode (latiddo_silence) on for 60 min, or off, as on
        // latiddo-waveshare-154 (0.6.11; it was volume 0). Vol- clicks still go down to 0.
        volume_down_button_.OnLongPress([this]() {
            if (latiddo_flight::TakesKeys()) {
                return;  // the travel mode's menu (and its silence) keeps it
            }
            latiddo_buttons::Silence(!latiddo_silence::Active());
        });
    }

    // Device tools (MCP self.*) shared by the Latiddo boards
    void InitializeTools() {
        latiddo_reminders::RegisterTools();          // self.timer.start / list / cancel
        latiddo_reminders::RegisterReminderTools();  // self.reminder.add / list / delete (NVS)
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
    LatiddoProto() :
        boot_button_(BOOT_BUTTON_GPIO),
        volume_up_button_(VOLUME_UP_BUTTON_GPIO),
        volume_down_button_(VOLUME_DOWN_BUTTON_GPIO) {
        latiddo_trace::Boot(static_cast<int>(esp_reset_reason()));  // the diagnostic diary (RTC memory)
        // «Latido» sensitivity (NVS), before the audio service loads the model; and the buttons
        latiddo_tuning::Init();
        // the menus' keys, before the display: 3 buttons (VOL+ / VOL- wired) as on the Waveshare,
        // or the main button alone; a setting of the portal since 0.6.11 (was LATIDDO_VOLUME_KEYS)
        latiddo_menu::SetBoardKeys(latiddo_tuning::Buttons() == 3 ? latiddo_menu::Keys::kVolume
                                                                  : latiddo_menu::Keys::kOneButton);
        latiddo_clock::Init();  // TZ before the version check sets the clock
        latiddo_flight::Init();  // a flight mode saved before a restart (NVS)
        if (kBattery) {
            battery_ = new LatiddoBattery(LATIDDO_BATTERY_ADC_GPIO, LATIDDO_BATTERY_DIVIDER,
                                          LATIDDO_BATTERY_CABLE_GPIO);
            latiddo_power::Init(!battery_->OnCable());
        }
        InitializeSpi();
        InitializeLcdDisplay();
        InitializeButtons();
        InitializeTools();
        // 0.6.11: the brightness by software (a black layer: none, 50 %, 90 %), the same with every
        // display module (some ignore the PWM); the PWM (25 kHz) only switches the backlight on / off
        auto* display = static_cast<LatiddoDisplay*>(display_);
        PwmLight().OnLevel([display](uint8_t brightness) { display->SetSoftDim(brightness); });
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

    virtual Led* GetLed() override {
        static SingleLed led(BUILTIN_LED_GPIO);
        return &led;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static NoAudioCodecSimplex audio_codec(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK, AUDIO_I2S_SPK_GPIO_DOUT, I2S_STD_SLOT_RIGHT,
            AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN, I2S_STD_SLOT_LEFT);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Backlight* GetBacklight() override {
        return &PwmLight();
    }

    static LatiddoPwmBacklight& PwmLight() {
        // 0.6.11: on / off only (brightness > 0: 100 %); the dimming is the black layer
        static LatiddoPwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT, 25000, true);
        return backlight;
    }

    // Portable version only: battery level for the top bar, and the power save on battery
    virtual bool GetBatteryLevel(int& level, bool& charging, bool& discharging) override {
        if (battery_ == nullptr || !battery_->ok()) {
            return WifiBoard::GetBatteryLevel(level, charging, discharging);
        }
        std::lock_guard<std::mutex> lock(battery_mutex_);
        const bool on_battery = !battery_->OnCable();
        level = battery_meter_.Update(battery_->Millivolts(), !on_battery);
        charging = !on_battery && level < 100;
        discharging = on_battery;
        // Power save, number in the top bar, cable and low battery notices, chat and portal
        latiddo_power::Report(level, charging, on_battery, battery_meter_.millivolts());
        return true;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) {
            latiddo_power::WakeUp();  // does nothing without the battery power save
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

DECLARE_BOARD(LatiddoProto);

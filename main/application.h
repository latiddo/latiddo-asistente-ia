#ifndef _APPLICATION_H_
#define _APPLICATION_H_

#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>
#include <esp_timer.h>

#include <string>
#include <mutex>
#include <deque>
#include <atomic>
#include <memory>
#include <functional>
#include <cstdint>
#include <vector>

#include "protocol.h"
#include "ota.h"
#include "audio_service.h"
#include "device_state.h"
#include "device_state_machine.h"
#include "notify/notify_player.h"

// Main event bits
#define MAIN_EVENT_SCHEDULE             (1 << 0)
#define MAIN_EVENT_SEND_AUDIO           (1 << 1)
#define MAIN_EVENT_WAKE_WORD_DETECTED   (1 << 2)
#define MAIN_EVENT_VAD_CHANGE           (1 << 3)
#define MAIN_EVENT_ERROR                (1 << 4)
#define MAIN_EVENT_ACTIVATION_DONE      (1 << 5)
#define MAIN_EVENT_CLOCK_TICK           (1 << 6)
#define MAIN_EVENT_NETWORK_CONNECTED    (1 << 7)
#define MAIN_EVENT_NETWORK_DISCONNECTED (1 << 8)
#define MAIN_EVENT_TOGGLE_CHAT          (1 << 9)
#define MAIN_EVENT_START_LISTENING      (1 << 10)
#define MAIN_EVENT_STOP_LISTENING       (1 << 11)
#define MAIN_EVENT_STATE_CHANGED        (1 << 12)
#define MAIN_EVENT_PLAYBACK_DRAINED     (1 << 13)
#define MAIN_EVENT_STARTUP_HINT_TIMEOUT (1 << 14)
#define MAIN_EVENT_PROTOCOL_PENDING (1 << 15)

enum AecMode {
    kAecOff,
    kAecOnDeviceSide,
    kAecOnServerSide,
};

class Application {
public:
    static Application& GetInstance() {
        static Application instance;
        return instance;
    }
    // Delete copy constructor and assignment operator
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    /**
     * Initialize the application
     * This sets up display, audio, network callbacks, etc.
     * Network connection starts asynchronously.
     */
    void Initialize();

    /**
     * Run the main event loop
     * This function runs in the main task and never returns.
     * It handles all events including network, state changes, and user interactions.
     */
    void Run();

    DeviceState GetDeviceState() const { return state_machine_.GetState(); }
    bool IsVoiceDetected() const { return audio_service_.IsVoiceDetected(); }
    
    /**
     * Request state transition
     * Returns true if transition was successful
     */
    bool SetDeviceState(DeviceState state);

    /**
     * Schedule a callback to be executed in the main task
     */
    void Schedule(std::function<void()>&& callback);
    void NotifyProtocolPending() { xEventGroupSetBits(event_group_, MAIN_EVENT_PROTOCOL_PENDING); }

    /**
     * Alert with status, message, emotion and optional sound
     */
    void Alert(const char* status, const char* message, const char* emotion = "", const std::string_view& sound = "");
    void DismissAlert();

    void AbortSpeaking(AbortReason reason);

    /**
     * Toggle chat state (event-based, thread-safe)
     * Sends MAIN_EVENT_TOGGLE_CHAT to be handled in Run()
     */
    void ToggleChatState();

    /**
     * Start listening (event-based, thread-safe)
     * Sends MAIN_EVENT_START_LISTENING to be handled in Run()
     */
    void StartListening();

    /**
     * Stop listening (event-based, thread-safe)
     * Sends MAIN_EVENT_STOP_LISTENING to be handled in Run()
     */
    void StopListening();

    void Reboot();
    void WakeWordInvoke(const std::string& wake_word);
    bool UpgradeFirmware(const std::string& url, const std::string& version = "");
    bool CanEnterSleepMode();
    void SendMcpMessage(const std::string& payload);
    void RegisterMcpBroadcastCallback(std::function<void(const std::string&)> callback);
    void SetAecMode(AecMode mode);
    AecMode GetAecMode() const { return aec_mode_; }
    void PlaySound(const std::string_view& sound);
    AudioService& GetAudioService() { return audio_service_; }
#if CONFIG_BOARD_TYPE_LATIDDO_PROTO || CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154
    // Latiddo: an order was carried out in this turn (a device tool asked for it): when the answer
    // has been said, close the conversation instead of listening again. Application task only.
    // 0.6.27: reopen = listen kLatiddoLingerMs more first (another order without «Latiddo»); several
    // orders in one turn reopen only if all of them ask for it (a farewell never does)
    void CloseAfterSpeaking(bool reopen = false) {
        latiddo_reopen_mic_ = latiddo_close_after_speaking_ ? (latiddo_reopen_mic_ && reopen) : reopen;
        latiddo_close_after_speaking_ = true;
    }
    static constexpr int kLatiddoLingerMs = 2000;
    // Latiddo (0.6.16): xiaozhi.me reads the device's tools when it connects, not when one is shown or
    // hidden (self.web.search after choosing a search in the portal): connect to it again, at once if
    // Latiddo is idle, otherwise when the conversation ends. Any task; the portal shows the state.
    // 0.6.21: idle with the conversation's channel still open, it closes it first (it waited forever).
    enum class LatiddoApply : uint8_t { kNone, kWaiting, kConnecting, kDone, kFailed };
    void LatiddoReconnectServer();
    LatiddoApply LatiddoApplyState() const { return latiddo_apply_.load(); }
    // Latiddo (0.6.26): end the conversation now (the Focus music at the end of a block): the server
    // told to stop sending (abort), the channel closed, idle. Nothing when no channel is open.
    // Application task only.
    void LatiddoEndConversation(const char* why);
    // Latiddo (0.6.28): a written message for the AI (latiddo_textchat), sent as listen/detect with its
    // text, escaped, without the wake word's audio; then listening as after a wake word, but the
    // microphone sends nothing until the turn is over. False when not idle. Application task only.
    // `fresh` (0.6.31): a new connection even if one is open (a message from the other channel: the
    // server forgets the conversation)
    bool LatiddoSendText(const std::string& text, bool fresh = false, const std::string& source = "");
    // Latiddo (0.6.29): the audio channel is open (a written conversation kept open after its answer)
    bool LatiddoChannelOpen() const { return protocol_ && protocol_->IsAudioChannelOpened(); }
    // 0.6.31: a channel exists, even timed out (it can still be closed)
    bool LatiddoChannelExists() const { return protocol_ && protocol_->HasAudioChannel(); }
#endif
    
    /**
     * Reset protocol resources (thread-safe)
     * Can be called from any task to release resources allocated after network connected
     * This includes closing audio channel, resetting protocol and ota objects
     */
    void ResetProtocol();

private:
    Application();
    ~Application();

    std::mutex mutex_;
    std::deque<std::function<void()>> main_tasks_;
    std::unique_ptr<Protocol> protocol_;
    EventGroupHandle_t event_group_ = nullptr;
    esp_timer_handle_t clock_timer_handle_ = nullptr;
    esp_timer_handle_t startup_wake_word_hint_timer_ = nullptr;
    DeviceStateMachine state_machine_;
    ListeningMode listening_mode_ = kListeningModeAutoStop;
    AecMode aec_mode_ = kAecOff;
    std::string last_error_message_;
    std::string startup_wake_word_hint_message_;
    AudioService audio_service_;
    NotifyPlayer notify_player_;
    uint32_t notification_playback_id_ = 0;
    std::unique_ptr<Ota> ota_;

    std::function<void(const std::string&)> mcp_broadcast_callback_;

    bool has_server_time_ = false;
    bool startup_completed_ = false;
    bool pending_startup_wake_word_hint_ = false;
    bool aborted_ = false;
    bool assets_version_checked_ = false;
    bool play_popup_on_listening_ = false;  // Flag to play popup sound after state changes to listening
    bool pending_listening_start_ = false;  // Waiting for playback to drain before starting listening (auto mode)
    int clock_ticks_ = 0;
    TaskHandle_t activation_task_handle_ = nullptr;
#if CONFIG_BOARD_TYPE_LATIDDO_PROTO || CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154
    bool latiddo_close_after_speaking_ = false;  // asked in this turn (CloseAfterSpeaking)
    int64_t latiddo_closing_since_us_ = 0;       // TTS stop seen: close once the playback drains
    void LatiddoCheckClose();
    // 0.6.27: after an order, listening kLatiddoLingerMs before closing; voice (VAD) or an STT keeps the
    // conversation going, silence closes it (LatiddoCheckLinger)
    bool latiddo_reopen_mic_ = false;
    int64_t latiddo_linger_since_us_ = 0;
    esp_timer_handle_t latiddo_linger_timer_ = nullptr;
    void LatiddoCheckLinger();
    // The TTS stop (MQTT) may come before the last audio packets (UDP): stay in speaking until the
    // answer has been played to the end (LatiddoCheckFinish), so no word is dropped
    int64_t latiddo_finish_since_us_ = 0;
    std::atomic<int64_t> latiddo_last_audio_us_{0};
    // 0.6.13: a tool called in the middle of an answer (after its last TTS start): only for the
    // diary (tool_call, tool_wait)
    std::atomic<int64_t> latiddo_tool_call_us_{0};
    int64_t latiddo_tts_start_us_ = 0;
    bool latiddo_tool_wait_noted_ = false;
    std::atomic<int> latiddo_dropped_full_{0};   // packets that did not fit the decode queue
    std::atomic<int> latiddo_dropped_late_{0};   // packets after the answer was over
    void LatiddoCheckFinish();
    // 0.6.28: a written message waiting for the last page of tools (McpServer::ToolsListedUs) before
    // its listen/detect goes; checked every kLatiddoTextPollMs (application task)
    std::string latiddo_text_pending_;
    std::string latiddo_text_source_;  // 0.6.32: its "source" ("telegram" or "")
    int64_t latiddo_text_since_us_ = 0;  // 0: none waiting
    esp_timer_handle_t latiddo_text_timer_ = nullptr;
    void LatiddoSendTextWhenReady();
    std::atomic<LatiddoApply> latiddo_apply_{LatiddoApply::kNone};  // LatiddoReconnectServer
    void LatiddoTryReconnect();                                     // application task
#endif


    // Event handlers
    void HandleStateChangedEvent();
    void HandleToggleChatEvent();
    void HandleStartListeningEvent();
    void HandleStopListeningEvent();
    void HandleNetworkConnectedEvent();
    void HandleNetworkDisconnectedEvent();
    void HandleActivationDoneEvent();
    void HandleWakeWordDetectedEvent();
    void ContinueOpenAudioChannel(ListeningMode mode);
    void BeginWakeWordInvoke(const std::string& wake_word);
    void ContinueWakeWordInvoke(const std::string& wake_word);
    void StartListeningAudio();
    void ConfigureWakeWordForListening();
    void ShowStartupWakeWordHint();
    void HideStartupWakeWordHint();
    void StartNotification(std::string audio_url, std::vector<NotifySubtitle> subtitles);
    void StopNotification();
    void HandleNotificationFinished(uint32_t playback_id, bool success);

    // Activation task (runs in background)
    void ActivationTask();

    // Helper methods
    void CheckAssetsVersion();
    void CheckNewVersion();
    void InitializeProtocol();
    void ShowActivationCode(const std::string& code, const std::string& message);
    void SetListeningMode(ListeningMode mode);
    ListeningMode GetDefaultListeningMode() const;
    
    // State change handler called by state machine
    void OnStateChanged(DeviceState old_state, DeviceState new_state);
};


class TaskPriorityReset {
public:
    TaskPriorityReset(BaseType_t priority) {
        original_priority_ = uxTaskPriorityGet(NULL);
        vTaskPrioritySet(NULL, priority);
    }
    ~TaskPriorityReset() {
        vTaskPrioritySet(NULL, original_priority_);
    }

private:
    BaseType_t original_priority_;
};

#endif // _APPLICATION_H_

#pragma once

#include "../ai_service.h"
#include "../ai_service_credentials.h"
#include "../voice_session_types.h"
#include "gemini_downlink_pipeline.h"
#include "gemini_live_protocol.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#ifdef ESP_PLATFORM
#include <application.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>
#include <web_socket.h>
#endif

namespace qubito::ai {

// Direct Cloud AI provider adapter for Google Gemini Live (models/gemini-live-1,
// v1beta BidiGenerateContentConstrained).
//
// 3-actor concurrency architecture (PR #5 / Feedback 3–4):
//   1. WebSocket::OnData (ssl_receive, 4 KB stack): copies raw frames into a bounded
//      PSRAM inbox (512 KiB, 500 ms interruptible sliced wait -> stream-loss error on
//      overflow). Zero JSON parsing, zero base64 decode, zero AudioService calls.
//   2. gemini_downlink task (Core 0, 8 KiB PSRAM stack via xTaskCreatePinnedToCoreWithCaps):
//      parses JSON/base64, tracks generation-aware cancellation, splits PCM into 60 ms frames
//      (<= 120 ms), buffers up to 12 s (576,000 B) in PSRAM waiting when full, and drains to
//      AudioService with a 2 s stalled-speaker watchdog. Reaped synchronously by gemini_live
//      via vTaskDeleteWithCaps(handle) after entering suspended state.
//   3. gemini_live task (Core 0, 12 KiB PSRAM stack via xTaskCreatePinnedToCoreWithCaps):
//      manages SNTP, ephemeral token minting, TLS/WSS connect, and 100% independent microphone
//      AEC uplink. Self-deletes via vTaskDeleteWithCaps(nullptr) after all session resources
//      and internal SRAM headroom are released.
class GeminiLiveProvider final : public AIService {
public:
    GeminiLiveProvider();
    // Destructor fails closed (PR5-04 / R2-03): waits until both session and downlink tasks
    // definitively exit before destroying session_events_ or member state. Must not be
    // destroyed while tasks are unjoinably blocked.
    ~GeminiLiveProvider() override;

    AIServiceResult initialize(const AIServiceConfig& config, EventCallback callback) override;
    AIServiceResult connect() override;
    AIServiceResult disconnect() override;
    AIServiceResult startListening() override;
    AIServiceResult stopListening() override;
    AIServiceResult sendAudio(const AudioFrame& frame) override;
    AIServiceResult sendText(const std::string& text) override;
    AIServiceResult abortConversation() override;

    AIServiceState state() const override;
    AIServiceCapabilities capabilities() const override;

    VoiceCapabilityMatrix voiceCapabilities() const;

    // F7 diagnostic toggle: when enabled, mutes microphone uplink during Speaking
    // so initial hardware tests can separate playback validation from full-duplex AEC.
    void setHalfDuplexMicMute(bool enabled) { half_duplex_mic_mute_.store(enabled); }
    bool isHalfDuplexMicMute() const { return half_duplex_mic_mute_.load(); }

private:
#ifdef ESP_PLATFORM
    struct SessionMetrics {
        std::uint32_t uplink_frames_sent = 0;
        std::uint32_t uplink_frames_muted_half_duplex = 0;
        std::uint32_t uplink_send_failures = 0;
        std::uint32_t uplink_send_max_ms = 0;
        std::uint32_t downlink_chunks_received = 0;
        std::uint32_t downlink_chunks_suppressed = 0;
        std::uint32_t downlink_format_mismatches = 0;
        std::uint32_t downlink_parse_max_us = 0;
        std::uint32_t turns_completed = 0;
        std::uint32_t barge_in_count = 0;
        bool raw_mime_logged = false;
    };

    void handleExternalAction(ExternalAppAction action);
    void setState(AIServiceState next_state);
    void emitError(const std::string& message);
    void scheduleDeviceState(DeviceState target_state);
    void scheduleDeviceStateWithCaption(DeviceState target_state,
                                        const std::string& system_caption);
    void scheduleDisplayMessage(const char* role, const std::string& text);
    void scheduleAlert(const char* status, const std::string& message, const char* emotion);

    bool waitForSntpTimeSync(std::uint32_t max_wait_ms);
    bool mintEphemeralToken(EphemeralTokenGrant& grant, std::string& error_out);
    void runSessionTask(std::uint32_t session_id);
    void runDownlinkTask(std::uint32_t session_id);
    void processRawServerFrame(const char* data, std::size_t len,
                               const GeminiDownlinkPipeline::SinkSubmitFn& drain_sink);
    void logResourceTelemetry(const char* phase, std::uint32_t session_id,
                              const SessionMetrics& metrics);
    bool requestSessionStop(bool wait_for_exit, std::uint32_t timeout_ms = 3500);
    void publishDownlinkExit();
    void publishSessionExit();

    std::shared_ptr<GeminiDownlinkPipeline> activePipeline() const;

    Application* app_ = nullptr;
    EventGroupHandle_t session_events_ = nullptr;

    mutable std::mutex mutex_;
    std::mutex ws_mutex_;
    std::mutex tracker_mutex_;
    std::unique_ptr<WebSocket> websocket_;
    std::shared_ptr<GeminiDownlinkPipeline> pipeline_;
    GeminiTurnCancellationTracker cancellation_tracker_;
    SessionLifecycleGate lifecycle_gate_;

    AIServiceConfig config_;
    DeviceIssuerCredentials credentials_;
    std::string voice_name_;
    EventCallback callback_;

    std::atomic<bool> initialized_{false};
    std::atomic<bool> armed_{false};
    std::atomic<bool> session_running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> user_stop_requested_{false};
    std::atomic<bool> setup_completed_{false};
    std::atomic<bool> alert_shown_this_session_{false};
    std::atomic<bool> capture_enabled_{false};
    std::atomic<bool> half_duplex_mic_mute_{false};
    std::atomic<AIServiceState> state_{AIServiceState::Uninitialized};

    std::atomic<std::uint64_t> listening_started_ms_{0};
    std::atomic<std::uint32_t> next_session_id_{1};
    std::atomic<std::uint32_t> active_session_id_{0};
    std::atomic<std::uint32_t> active_lease_id_{0};
    std::atomic<std::uint32_t> capture_turn_id_{1};
    std::atomic<std::uint32_t> playback_sequence_{0};
    std::atomic<std::uint32_t> native_playback_rate_hz_{24000};
    std::atomic<std::uint32_t> downlink_stack_hwm_bytes_{0};
    SessionMetrics metrics_;
#else
    std::atomic<bool> half_duplex_mic_mute_{false};
#endif
};

}  // namespace qubito::ai

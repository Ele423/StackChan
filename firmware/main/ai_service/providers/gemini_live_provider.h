#pragma once

#include "../ai_service.h"
#include "../ai_service_credentials.h"
#include "../voice_session_types.h"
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
// Invariants enforced:
//   - AudioService remains the sole physical microphone reader and speaker writer
//     (acquired via Application::AcquireExternalAudioRoute with CoreS3 AEC tap).
//   - Long-lived GEMINI_API_KEY never touches the device; only short-lived
//     ephemeral tokens fetched from services/token-issuer live in RAM and are
//     wiped on teardown.
//   - Preserves original StackChan avatar, emotions, and servo behaviors by
//     driving only standard Application DeviceState transitions.
class GeminiLiveProvider final : public AIService {
public:
    GeminiLiveProvider();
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

private:
#ifdef ESP_PLATFORM
    struct SessionMetrics {
        std::uint32_t uplink_frames_sent = 0;
        std::uint32_t uplink_send_failures = 0;
        std::uint32_t downlink_chunks_received = 0;
        std::uint32_t downlink_chunks_accepted = 0;
        std::uint32_t downlink_chunks_dropped = 0;
        std::uint32_t downlink_format_mismatches = 0;
        std::uint32_t turns_completed = 0;
        std::uint32_t barge_in_count = 0;
        bool raw_mime_logged = false;
    };

    void handleExternalAction(ExternalAppAction action);
    void setState(AIServiceState next_state);
    void emitError(const std::string& message);
    void scheduleDeviceState(DeviceState target_state);
    void scheduleDisplayMessage(const char* role, const std::string& text);
    void scheduleAlert(const char* status, const std::string& message, const char* emotion);

    bool waitForSntpTimeSync(std::uint32_t max_wait_ms);
    bool mintEphemeralToken(EphemeralTokenGrant& grant, std::string& error_out);
    void runSessionTask(std::uint32_t session_id);
    void handleIncomingWsData(const char* data, std::size_t len, bool binary);
    void logResourceTelemetry(const char* phase, std::uint32_t session_id,
                              const SessionMetrics& metrics);
    void requestSessionStop(bool wait_for_exit);

    Application* app_ = nullptr;
    EventGroupHandle_t session_events_ = nullptr;
    TaskHandle_t session_task_handle_ = nullptr;

    mutable std::mutex mutex_;
    std::mutex ws_mutex_;
    std::unique_ptr<WebSocket> websocket_;

    AIServiceConfig config_;
    DeviceIssuerCredentials credentials_;
    std::string voice_name_;
    EventCallback callback_;

    std::atomic<bool> initialized_{false};
    std::atomic<bool> armed_{false};
    std::atomic<bool> session_running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> capture_enabled_{false};
    std::atomic<bool> turn_complete_pending_{false};
    std::atomic<AIServiceState> state_{AIServiceState::Uninitialized};

    std::atomic<std::uint32_t> next_session_id_{1};
    std::atomic<std::uint32_t> active_session_id_{0};
    std::atomic<std::uint32_t> active_lease_id_{0};
    std::atomic<std::uint32_t> capture_turn_id_{1};
    std::atomic<std::uint32_t> playback_turn_id_{1};
    std::atomic<std::uint32_t> playback_sequence_{0};
    std::atomic<std::uint32_t> native_playback_rate_hz_{24000};
    SessionMetrics metrics_;
#endif
};

}  // namespace qubito::ai

#include "gemini_live_provider.h"

#ifdef ESP_PLATFORM

#include <audio_service.h>
#include <board.h>
#include <display.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <http.h>
#include <network_interface.h>
#include <wifi_manager.h>

#include <ctime>
#include <utility>

namespace qubito::ai {
namespace {

constexpr const char* TAG = "GeminiLive";

constexpr EventBits_t kEventSetupComplete = (1 << 0);
constexpr EventBits_t kEventWsDisconnected = (1 << 1);
constexpr EventBits_t kEventGoAway = (1 << 2);
constexpr EventBits_t kEventStopRequested = (1 << 3);
constexpr EventBits_t kEventTaskExited = (1 << 4);
constexpr EventBits_t kEventDownlinkExited = (1 << 5);
constexpr EventBits_t kEventStreamFailure = (1 << 6);

// C3-03 / R4-04: Keep gemini_live at 12 KiB until E4 HWM measurements justify changes.
// gemini_downlink is sized at 8 KiB provisionally and logs its HWM on CoreS3.
constexpr std::uint32_t kSessionTaskStackBytes = 12288;
constexpr std::uint32_t kDownlinkTaskStackBytes = 8192;
constexpr UBaseType_t kSessionTaskPriority = 4;
constexpr UBaseType_t kDownlinkTaskPriority = 4;
constexpr BaseType_t kNetworkTaskCore = 0;  // Keep network/JSON off Core 1 (AFE/Opus audio).

constexpr std::uint32_t kHttpTimeoutMs = 10000;
constexpr std::uint32_t kSetupWaitTimeoutMs = 10000;
constexpr std::uint32_t kSntpWaitMaxMs = 5000;
constexpr std::uint32_t kCapturePopTimeoutMs = 40;
constexpr std::int64_t kTelemetryIntervalUs = 15LL * 1000 * 1000;
constexpr std::time_t kMinValidEpochSeconds = 1700000000;  // 2023-11-14 sanity floor for TLS.

std::uint64_t EspNowMs() {
    return static_cast<std::uint64_t>(esp_timer_get_time() / 1000);
}

void EspSleepMs(std::uint32_t ms) {
    if (ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
}

void* PsramAlloc(std::size_t bytes) {
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void PsramFree(void* ptr) {
    if (ptr != nullptr) {
        heap_caps_free(ptr);
    }
}

}  // namespace

GeminiLiveProvider::GeminiLiveProvider() {
    session_events_ = xEventGroupCreate();
    if (session_events_ != nullptr) {
        xEventGroupSetBits(session_events_, kEventTaskExited | kEventDownlinkExited);
    }
}

GeminiLiveProvider::~GeminiLiveProvider() {
    if (app_ != nullptr) {
        app_->SetExternalActionHandler(nullptr);
    }
    requestSessionStop(true);
    if (session_events_ != nullptr) {
        vEventGroupDelete(session_events_);
        session_events_ = nullptr;
    }
    for (char& ch : credentials_.device_token) {
        ch = '\0';
    }
    credentials_.device_token.clear();
}

VoiceCapabilityMatrix GeminiLiveProvider::voiceCapabilities() const {
    // R3-03 / R4-03: Report orthogonal code-level evidence honestly.
    // device_verified remains false until E4 physical CoreS3 validation passes;
    // build/test provenance is recorded in gemini-live-work-package.md.
    CapabilityEvidence impl_and_host;
    impl_and_host.documented = true;
    impl_and_host.implemented = true;
    impl_and_host.host_tested = true;
    impl_and_host.build_verified = false;
    impl_and_host.device_verified = false;

    CapabilityEvidence impl_only = CapabilityEvidence::ImplementedOnly();

    VoiceCapabilityMatrix caps;
    caps.native_session = impl_and_host;
    caps.audio_input = impl_only;
    caps.audio_output = impl_and_host;
    caps.audio_formats = impl_and_host;
    caps.transport_auth = impl_and_host;
    caps.streaming_input = impl_only;
    caps.streaming_output = impl_and_host;
    caps.interruption = impl_and_host;
    caps.continuity = impl_only;
    return caps;
}

AIServiceResult GeminiLiveProvider::initialize(const AIServiceConfig& config,
                                               EventCallback callback) {
    if (initialized_.load()) {
        return AIServiceResult::InvalidState;
    }
    if (config.provider != AIServiceProvider::GeminiLive) {
        return AIServiceResult::InvalidArgument;
    }
    if (session_events_ == nullptr) {
        return AIServiceResult::InvalidState;
    }

    const auto resolution =
        ResolveVoiceMode(VoiceModePreference::NativeRealtime, voiceCapabilities(),
                         CapabilityReadinessGate::ImplementedForValidation);
    if (!resolution.ok()) {
        ESP_LOGE(TAG, "Voice mode resolution failed: %s", resolution.reason.c_str());
        return AIServiceResult::Unsupported;
    }

    DeviceIssuerCredentials creds;
    if (!LoadDeviceIssuerCredentials(creds)) {
        ESP_LOGE(TAG, "Failed to read Direct Cloud AI device credentials from NVS");
        return AIServiceResult::InvalidState;
    }
    if (creds.issuer_url.empty() && !config.endpoint.empty() &&
        IsValidIssuerUrl(config.endpoint)) {
        creds.issuer_url = NormalizeIssuerUrl(config.endpoint);
    }
    if (!IsValidIssuerUrl(creds.issuer_url) || !IsValidDeviceBearerToken(creds.device_token)) {
        ESP_LOGW(TAG, "Gemini Live credentials not configured (set HTTPS or LAN IP issuer URL & Device Token in Setup)");
        return AIServiceResult::InvalidArgument;
    }

    if (IsInsecureHttpIssuerUrl(creds.issuer_url)) {
        ESP_LOGW(TAG, "Using temporary insecure LAN HTTP issuer (%s); move to HTTPS before off-LAN use",
                 RedactUrlForLog(creds.issuer_url).c_str());
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        app_ = &Application::GetInstance();
        config_ = config;
        if (config_.model.empty()) {
            config_.model = kDefaultGeminiLiveModel;
        }
        credentials_ = std::move(creds);
        voice_name_ = config.voice_id;
        callback_ = std::move(callback);
    }

    app_->SetExternalActionHandler(
        [this](ExternalAppAction action) { handleExternalAction(action); });

    initialized_.store(true);
    setState(AIServiceState::Disconnected);
    ESP_LOGI(TAG, "Initialized Gemini Live provider (issuer=%s, model=%s)",
             RedactUrlForLog(credentials_.issuer_url).c_str(), config_.model.c_str());
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::connect() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }

    armed_.store(true);
    setState(AIServiceState::Connected);

    if (WifiManager::GetInstance().IsConnected() && app_ != nullptr) {
        auto* const app = app_;
        app_->Schedule([app]() {
            const auto dev_state = app->GetDeviceState();
            if (dev_state == kDeviceStateStarting || dev_state == kDeviceStateWifiConfiguring) {
                app->SetDeviceState(kDeviceStateActivating);
                app->SetDeviceState(kDeviceStateIdle);
            }
        });
    }
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::disconnect() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    requestSessionStop(false);
    setState(AIServiceState::Disconnected);
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::startListening() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (!WifiManager::GetInstance().IsConnected()) {
        scheduleAlert("Gemini Live", "Wi-Fi not connected", "cloud_off");
        return AIServiceResult::InvalidState;
    }

    if (session_running_.load()) {
        abortConversation();
        const std::uint32_t lease = active_lease_id_.load();
        const std::uint32_t sid = active_session_id_.load();
        if (lease != 0 && sid != 0 && app_ != nullptr && !capture_enabled_.exchange(true)) {
            const std::uint32_t cap_turn = capture_turn_id_.fetch_add(1) + 1;
            app_->GetAudioService().StartExternalCapture(lease, sid, cap_turn);
        }
        return AIServiceResult::Ok;
    }

    if ((xEventGroupGetBits(session_events_) & kEventTaskExited) == 0) {
        xEventGroupWaitBits(session_events_, kEventTaskExited, pdFALSE, pdTRUE, pdMS_TO_TICKS(1500));
        if ((xEventGroupGetBits(session_events_) & kEventTaskExited) == 0) {
            ESP_LOGW(TAG, "Previous Gemini session still shutting down");
            return AIServiceResult::InvalidState;
        }
    }

    std::uint32_t session_id = next_session_id_.fetch_add(1);
    if (session_id == 0) {
        session_id = next_session_id_.fetch_add(1);
    }

    stop_requested_.store(false);
    session_running_.store(true);
    xEventGroupClearBits(session_events_, kEventSetupComplete | kEventWsDisconnected |
                                              kEventGoAway | kEventStopRequested |
                                              kEventTaskExited | kEventStreamFailure);

    struct TaskArgs {
        GeminiLiveProvider* self;
        std::uint32_t session_id;
    };
    auto* args = new TaskArgs{this, session_id};
    BaseType_t created = xTaskCreatePinnedToCore(
        [](void* raw) {
            std::unique_ptr<TaskArgs> task_args(static_cast<TaskArgs*>(raw));
            task_args->self->runSessionTask(task_args->session_id);
            vTaskDelete(nullptr);
        },
        "gemini_live", kSessionTaskStackBytes, args, kSessionTaskPriority, &session_task_handle_,
        kNetworkTaskCore);
    if (created != pdPASS) {
        delete args;
        session_running_.store(false);
        xEventGroupSetBits(session_events_, kEventTaskExited);
        ESP_LOGE(TAG, "Failed to create gemini_live session task");
        scheduleAlert("Gemini Live", "Low memory starting session", "warning");
        return AIServiceResult::InvalidState;
    }

    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::stopListening() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (!session_running_.load()) {
        return AIServiceResult::InvalidState;
    }
    requestSessionStop(false);
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::sendAudio(const AudioFrame& frame) {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (!session_running_.load() || frame.encoding != AudioEncoding::PcmS16Le ||
        frame.channels != 1 || (frame.data.size() % 2) != 0) {
        return AIServiceResult::InvalidArgument;
    }

    std::string payload;
    BuildGeminiRealtimeAudioJson(reinterpret_cast<const std::int16_t*>(frame.data.data()),
                                 frame.data.size() / sizeof(std::int16_t), frame.sample_rate_hz,
                                 payload);
    std::lock_guard<std::mutex> lock(ws_mutex_);
    if (!websocket_ || !websocket_->IsConnected()) {
        return AIServiceResult::InvalidState;
    }
    return websocket_->Send(payload) ? AIServiceResult::Ok : AIServiceResult::InvalidState;
}

AIServiceResult GeminiLiveProvider::sendText(const std::string& text) {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (text.empty()) {
        return AIServiceResult::InvalidArgument;
    }

    // R4-01: Allocate explicit client generation ID before sending a text turn.
    {
        std::lock_guard<std::mutex> lock(tracker_mutex_);
        cancellation_tracker_.BeginClientGeneration();
    }

    const std::string payload = BuildGeminiClientTextTurnJson(text);
    std::lock_guard<std::mutex> lock(ws_mutex_);
    if (!websocket_ || !websocket_->IsConnected()) {
        return AIServiceResult::InvalidState;
    }
    return websocket_->Send(payload) ? AIServiceResult::Ok : AIServiceResult::InvalidState;
}

AIServiceResult GeminiLiveProvider::abortConversation() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (!session_running_.load()) {
        return AIServiceResult::InvalidState;
    }

    // F5 / R2-03 / Claude §3.1: Consult generation-aware cancellation state machine.
    AbortDecision decision;
    {
        std::lock_guard<std::mutex> lock(tracker_mutex_);
        decision = cancellation_tracker_.OnLocalAbort(EspNowMs());
    }

    if (auto pipe = activePipeline()) {
        if (decision.cancelled_generation_id != 0) {
            pipe->FlushGeneration(decision.cancelled_generation_id);
        } else {
            pipe->FlushAllAudio();
        }
    }

    const std::uint32_t lease = active_lease_id_.load();
    const std::uint32_t sid = active_session_id_.load();
    if (lease != 0 && sid != 0 && app_ != nullptr) {
        const std::uint32_t cancelled_turn = playback_turn_id_.fetch_add(1);
        app_->GetAudioService().CancelExternalPlayback(lease, sid, cancelled_turn);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++metrics_.barge_in_count;
        }
        scheduleDeviceState(kDeviceStateListening);
        setState(AIServiceState::Listening);
        ESP_LOGI(TAG, "Local abort: turn=%lu gen=%lu suppress=%d",
                 static_cast<unsigned long>(cancelled_turn),
                 static_cast<unsigned long>(decision.cancelled_generation_id),
                 decision.armed_suppression ? 1 : 0);
    }
    return AIServiceResult::Ok;
}

AIServiceState GeminiLiveProvider::state() const { return state_.load(); }

AIServiceCapabilities GeminiLiveProvider::capabilities() const {
    AIServiceCapabilities caps;
    caps.audio_input = true;
    caps.audio_output = true;
    caps.text_input = true;
    caps.text_output = true;
    caps.interruption = true;
    caps.streaming = true;
    caps.speech_input = true;
    caps.speech_output = true;
    caps.realtime_audio = true;
    return caps;
}

void GeminiLiveProvider::handleExternalAction(ExternalAppAction action) {
    switch (action) {
        case ExternalAppAction::kToggleChat: {
            if (!session_running_.load()) {
                startListening();
            } else if (app_ != nullptr && app_->GetDeviceState() == kDeviceStateSpeaking) {
                abortConversation();
            } else {
                stopListening();
            }
            break;
        }
        case ExternalAppAction::kStartListening:
            startListening();
            break;
        case ExternalAppAction::kStopListening:
            stopListening();
            break;
        case ExternalAppAction::kAbortSpeaking:
            abortConversation();
            break;
        case ExternalAppAction::kNetworkConnected:
            ESP_LOGI(TAG, "Wi-Fi connected; Gemini Live ready for voice session");
            setState(AIServiceState::Connected);
            break;
        case ExternalAppAction::kNetworkDisconnected:
            ESP_LOGW(TAG, "Wi-Fi disconnected; ending active Gemini Live session");
            requestSessionStop(false);
            setState(AIServiceState::Disconnected);
            break;
    }
}

void GeminiLiveProvider::setState(AIServiceState next_state) {
    const auto prev = state_.exchange(next_state);
    if (prev == next_state) {
        return;
    }
    EventCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cb = callback_;
    }
    if (cb && app_ != nullptr) {
        app_->Schedule([cb = std::move(cb), next_state]() {
            AIServiceEvent ev;
            ev.type = AIServiceEventType::StateChanged;
            ev.state = next_state;
            cb(ev);
        });
    }
}

void GeminiLiveProvider::emitError(const std::string& message) {
    EventCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cb = callback_;
    }
    if (cb && app_ != nullptr) {
        app_->Schedule([cb = std::move(cb), message]() {
            AIServiceEvent ev;
            ev.type = AIServiceEventType::Error;
            ev.state = AIServiceState::Error;
            ev.message = message;
            cb(ev);
        });
    }
}

void GeminiLiveProvider::scheduleDeviceState(DeviceState target_state) {
    if (app_ == nullptr) {
        return;
    }
    auto* const app = app_;
    app_->Schedule([app, target_state]() {
        const auto cur = app->GetDeviceState();
        if (cur == target_state) {
            return;
        }
        if ((cur == kDeviceStateStarting || cur == kDeviceStateWifiConfiguring) &&
            target_state != kDeviceStateWifiConfiguring) {
            app->SetDeviceState(kDeviceStateActivating);
            app->SetDeviceState(kDeviceStateIdle);
        }
        app->SetDeviceState(target_state);
    });
}

void GeminiLiveProvider::scheduleDisplayMessage(const char* role, const std::string& text) {
    if (app_ == nullptr || text.empty()) {
        return;
    }
    app_->Schedule([role, text]() {
        auto* display = Board::GetInstance().GetDisplay();
        if (display != nullptr) {
            display->SetChatMessage(role, text.c_str());
        }
    });
}

void GeminiLiveProvider::scheduleAlert(const char* status, const std::string& message,
                                       const char* emotion) {
    if (app_ == nullptr) {
        return;
    }
    auto* const app = app_;
    app_->Schedule([app, status, message, emotion]() {
        app->Alert(status, message.c_str(), emotion);
    });
}

bool GeminiLiveProvider::waitForSntpTimeSync(std::uint32_t max_wait_ms) {
    if (std::time(nullptr) >= kMinValidEpochSeconds) {
        return true;
    }
    ESP_LOGI(TAG, "Waiting for SNTP time sync before TLS handshake...");
    std::uint32_t waited = 0;
    while (waited < max_wait_ms && !stop_requested_.load()) {
        if (std::time(nullptr) >= kMinValidEpochSeconds) {
            ESP_LOGI(TAG, "SNTP time ready after %lu ms", static_cast<unsigned long>(waited));
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
        waited += 100;
    }
    return std::time(nullptr) >= kMinValidEpochSeconds;
}

bool GeminiLiveProvider::mintEphemeralToken(EphemeralTokenGrant& grant, std::string& error_out) {
    std::string issuer_url;
    std::string device_token;
    std::string voice_name;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        issuer_url = credentials_.issuer_url;
        device_token = credentials_.device_token;
        voice_name = voice_name_;
    }

    auto* network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        error_out = "Network unavailable";
        return false;
    }
    auto http = network->CreateHttp(0);
    if (!http) {
        error_out = "Failed to allocate HTTP client";
        return false;
    }

    const std::string endpoint = issuer_url + "/v1/gemini/ephemeral-token";
    http->SetTimeout(static_cast<int>(kHttpTimeoutMs));
    http->SetHeader("Content-Type", "application/json");
    http->SetHeader("Accept", "application/json");
    http->SetHeader("Authorization", "Bearer " + device_token);
    http->SetContent(BuildTokenIssuerRequestJson(voice_name));

    for (char& ch : device_token) {
        ch = '\0';
    }
    device_token.clear();

    ESP_LOGI(TAG, "Requesting ephemeral token from %s", RedactUrlForLog(endpoint).c_str());
    auto opened = http->Open("POST", endpoint);
    if (!opened) {
        const std::string err_str = opened.error().ToString();
        // C3-04: Surface a specific host-not-found error when DNS resolution fails.
        if (err_str.find("DNS") != std::string::npos || err_str.find("dns") != std::string::npos ||
            err_str.find("host") != std::string::npos) {
            error_out = "Issuer host not found";
        } else {
            error_out = "Token issuer unreachable";
        }
        ESP_LOGE(TAG, "Token issuer Open() failed: %s", err_str.c_str());
        return false;
    }

    auto status = http->GetStatusCode();
    if (!status) {
        http->Close();
        error_out = "Token issuer status error";
        ESP_LOGE(TAG, "Token issuer status failed: %s", status.error().ToString().c_str());
        return false;
    }

    const std::string response_body = http->ReadAll();
    http->Close();

    if (*status == 401) {
        error_out = "Device token rejected (401)";
        ESP_LOGE(TAG, "Token issuer rejected device bearer token (HTTP 401)");
        return false;
    }
    if (*status == 429) {
        error_out = "Token issuer rate limited (429)";
        ESP_LOGW(TAG, "Token issuer rate limit hit (HTTP 429)");
        return false;
    }
    if (*status != 200) {
        error_out = "Token issuer HTTP " + std::to_string(*status);
        ESP_LOGE(TAG, "Token issuer returned HTTP %d", *status);
        return false;
    }

    if (!ParseTokenIssuerResponse(response_body, grant)) {
        error_out = "Issuer response failed pinning/validation";
        ESP_LOGE(TAG, "Failed to validate ephemeral token grant JSON (len=%u)",
                 static_cast<unsigned>(response_body.size()));
        return false;
    }

    ESP_LOGI(TAG, "Ephemeral token minted (model=%s, api=%s, expire=%s, in=%luHz, out=%luHz)",
             grant.model.c_str(), grant.api_version.c_str(), grant.expire_time.c_str(),
             static_cast<unsigned long>(grant.input_sample_rate_hz),
             static_cast<unsigned long>(grant.output_sample_rate_hz));
    return true;
}

void GeminiLiveProvider::processRawServerFrame(
    const char* data, std::size_t len, const GeminiDownlinkPipeline::SinkSubmitFn& drain_sink) {
    if (data == nullptr || len == 0 || stop_requested_.load()) {
        return;
    }

    std::string_view payload(data, len);
    while (!payload.empty() && (payload.front() == ' ' || payload.front() == '\t' ||
                                payload.front() == '\r' || payload.front() == '\n')) {
        payload.remove_prefix(1);
    }
    if (payload.empty() || payload.front() != '{') {
        ESP_LOGW(TAG, "Ignoring non-JSON Gemini WS frame (len=%u)", static_cast<unsigned>(len));
        return;
    }

    GeminiServerEvent event;
    if (!ParseGeminiServerMessage(payload, event)) {
        ESP_LOGW(TAG, "Failed to parse Gemini WS JSON frame (len=%u)", static_cast<unsigned>(len));
        return;
    }

    if (event.has_setup_complete) {
        ESP_LOGI(TAG, "Gemini Live setupComplete received");
        xEventGroupSetBits(session_events_, kEventSetupComplete);
    }

    if (event.has_error) {
        ESP_LOGE(TAG, "Gemini server error: %s", event.error_message.c_str());
        emitError(event.error_message);
    }

    if (event.has_go_away) {
        ESP_LOGW(TAG, "Gemini Live goAway received (timeLeft=%s)", event.go_away_time_left.c_str());
        xEventGroupSetBits(session_events_, kEventGoAway);
    }

    if (!event.has_server_content) {
        return;
    }

    const std::uint32_t lease = active_lease_id_.load();
    const std::uint32_t sid = active_session_id_.load();

    auto pipe = activePipeline();
    if (event.interrupted) {
        TerminalDecision term;
        {
            std::lock_guard<std::mutex> lock(tracker_mutex_);
            term = cancellation_tracker_.OnServerTerminalEvent(TerminalEventKind::kInterrupted);
        }
        if (pipe) {
            if (term.generation_id != 0) {
                pipe->FlushGeneration(term.generation_id);
            } else {
                pipe->FlushAllAudio();
            }
        }
        if (lease != 0 && sid != 0 && app_ != nullptr) {
            const std::uint32_t cancelled_turn = playback_turn_id_.fetch_add(1);
            app_->GetAudioService().CancelExternalPlayback(lease, sid, cancelled_turn);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                ++metrics_.barge_in_count;
            }
            scheduleDeviceState(kDeviceStateListening);
            setState(AIServiceState::Listening);
            ESP_LOGI(TAG, "Gemini server interrupted playback turn %lu (gen=%lu)",
                     static_cast<unsigned long>(cancelled_turn),
                     static_cast<unsigned long>(term.generation_id));
        }
    }

    // Input/output transcriptions (Claude R4: inputTranscription does NOT open a model generation).
    if (!event.input_transcript.empty()) {
        ESP_LOGD(TAG, "User transcript chunk (len=%u)",
                 static_cast<unsigned>(event.input_transcript.size()));
        scheduleDisplayMessage("user", event.input_transcript);
    }
    if (!event.output_transcript.empty()) {
        ESP_LOGD(TAG, "Assistant transcript chunk (len=%u)",
                 static_cast<unsigned>(event.output_transcript.size()));
        scheduleDisplayMessage("assistant", event.output_transcript);
    }

    // R4-01 + Claude R4: Voice generation opens on first serverContent.modelTurn.
    if (event.has_model_turn && !event.audio_chunks.empty() && pipe) {
        std::uint32_t gen_id = 0;
        bool accept_audio = false;
        {
            std::lock_guard<std::mutex> lock(tracker_mutex_);
            accept_audio = cancellation_tracker_.OnServerModelTurn(EspNowMs(), gen_id);
        }

        if (!accept_audio) {
            std::lock_guard<std::mutex> lock(mutex_);
            metrics_.downlink_chunks_suppressed +=
                static_cast<std::uint32_t>(event.audio_chunks.size());
        } else {
            const std::uint32_t native_rate = native_playback_rate_hz_.load();
            for (const auto& chunk : event.audio_chunks) {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    ++metrics_.downlink_chunks_received;
                    if (!metrics_.raw_mime_logged) {
                        metrics_.raw_mime_logged = true;
                        ESP_LOGI(TAG,
                                 "Observed raw Gemini output audio metadata: mimeType=%s rate=%luHz samples=%u",
                                 chunk.mime_type.c_str(),
                                 static_cast<unsigned long>(chunk.sample_rate_hz),
                                 static_cast<unsigned>(chunk.pcm.size()));
                    }
                }

                if (chunk.sample_rate_hz != native_rate && chunk.sample_rate_hz != 16000) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    ++metrics_.downlink_format_mismatches;
                    ESP_LOGW(TAG, "Unsupported Gemini output rate %lu Hz (native=%lu Hz)",
                             static_cast<unsigned long>(chunk.sample_rate_hz),
                             static_cast<unsigned long>(native_rate));
                    continue;
                }

                // F3 / C3-02: Splits into 60 ms frames and waits (never drops) if the 12 s
                // PSRAM buffer is full, keeping AudioService fed via drain_sink and propagating
                // backpressure cleanly to raw inbox -> OnData -> TCP flow control.
                if (!pipe->PushDecodedFramesWait(gen_id, chunk.sample_rate_hz, chunk.pcm,
                                                 drain_sink)) {
                    break;
                }
            }
        }
    }

    if (event.generation_complete) {
        std::lock_guard<std::mutex> lock(tracker_mutex_);
        cancellation_tracker_.OnServerTerminalEvent(TerminalEventKind::kGenerationComplete);
    }

    if (event.turn_complete) {
        TerminalDecision term;
        {
            std::lock_guard<std::mutex> lock(tracker_mutex_);
            term = cancellation_tracker_.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
        }
        if (pipe && !term.ignored_stale) {
            pipe->SetTurnCompletePending(true);
        }
        std::lock_guard<std::mutex> lock(mutex_);
        ++metrics_.turns_completed;
    }
}

void GeminiLiveProvider::runDownlinkTask(std::uint32_t session_id) {
    auto& audio = app_->GetAudioService();
    auto pipe = activePipeline();
    ManagedByteBuffer raw_frame;
    std::uint32_t pending_seq = 0;
    std::uint32_t pending_turn_id = 0;

    auto sink_submit = [&](DecodedPcmFrame& frame) -> SinkWriteResult {
        const std::uint32_t lease = active_lease_id_.load();
        const std::uint32_t sid = active_session_id_.load();
        if (lease == 0 || sid == 0 || stop_requested_.load()) {
            return SinkWriteResult::kClosed;
        }

        if (state_.load() != AIServiceState::Speaking) {
            scheduleDeviceState(kDeviceStateSpeaking);
            setState(AIServiceState::Speaking);
        }

        const std::uint32_t turn_id = playback_turn_id_.load();
        if (pending_seq == 0 || pending_turn_id != turn_id) {
            pending_turn_id = turn_id;
            pending_seq = playback_sequence_.fetch_add(1) + 1;
        }
        const auto res = audio.SubmitExternalPcm(
            lease, sid, turn_id, pending_seq, frame.sample_rate_hz,
            static_cast<std::uint64_t>(esp_timer_get_time()), std::move(frame.pcm));

        switch (res) {
            case ExternalAudioWriteResult::kAccepted:
                pending_seq = 0;
                return SinkWriteResult::kAccepted;
            case ExternalAudioWriteResult::kWouldBlock:
                // AudioService leaves frame.pcm untouched on kWouldBlock; keep same pending_seq.
                return SinkWriteResult::kWouldBlock;
            case ExternalAudioWriteResult::kClosed:
                pending_seq = 0;
                return SinkWriteResult::kClosed;
            case ExternalAudioWriteResult::kStaleSession:
            case ExternalAudioWriteResult::kUnsupportedFormat:
                pending_seq = 0;
                return SinkWriteResult::kError;
        }
        return SinkWriteResult::kError;
    };

    while (!stop_requested_.load() && pipe != nullptr) {
        if (pipe->HasStreamFailure()) {
            xEventGroupSetBits(session_events_, kEventStreamFailure);
            break;
        }

        if (!pipe->IsDecodedBufferEmpty()) {
            if (!pipe->DrainDecodedToSink(sink_submit, false)) {
                if (pipe->HasStreamFailure()) {
                    xEventGroupSetBits(session_events_, kEventStreamFailure);
                }
                break;
            }
        }

        // C3-02: Only pop the next raw WS frame when decoded PSRAM buffer has room for a full
        // decoded WS frame; otherwise pause inbox consumption so backpressure propagates cleanly
        // to raw_inbox -> OnData 500 ms wait -> TCP flow control while AudioService drains.
        const bool has_decoded_headroom = pipe->DecodedBufferFreeBytes() >= kMaxWsFrameBytes;
        const std::uint32_t pop_wait_ms = pipe->IsDecodedBufferEmpty() ? 20 : 5;
        if (has_decoded_headroom && pipe->PopRawFrame(raw_frame, pop_wait_ms)) {
            processRawServerFrame(raw_frame.data(), raw_frame.size(), sink_submit);
        } else if (!pipe->IsDecodedBufferEmpty()) {
            vTaskDelay(pdMS_TO_TICKS(kSinkRetrySliceMs));
        }

        // C3-01: Transition Speaking -> Listening and advance playback_turn_id_ ONLY when
        // turnComplete received AND inbox empty AND decoded buffer empty AND AudioService idle.
        if (pipe->IsReplyPlaybackFinished(audio.IsPlaybackIdle())) {
            pipe->SetTurnCompletePending(false);
            playback_turn_id_.fetch_add(1);
            pending_seq = 0;
            if (state_.load() == AIServiceState::Speaking) {
                scheduleDeviceState(kDeviceStateListening);
                setState(AIServiceState::Listening);
            }
        }

        const UBaseType_t hwm_words = uxTaskGetStackHighWaterMark(nullptr);
        downlink_stack_hwm_bytes_.store(
            static_cast<std::uint32_t>(hwm_words * sizeof(StackType_t)));
    }

    (void)session_id;
    downlink_task_handle_ = nullptr;
    xEventGroupSetBits(session_events_, kEventDownlinkExited);
}

std::shared_ptr<GeminiDownlinkPipeline> GeminiLiveProvider::activePipeline() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pipeline_;
}

void GeminiLiveProvider::logResourceTelemetry(const char* phase, std::uint32_t session_id,
                                              const SessionMetrics& m) {
    const std::size_t free_internal =
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const std::size_t min_free_internal =
        heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const std::size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const UBaseType_t live_hwm_bytes =
        static_cast<UBaseType_t>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
    const std::uint32_t dl_hwm_bytes = downlink_stack_hwm_bytes_.load();
    const std::uint32_t cap_drops =
        app_ != nullptr ? app_->GetAudioService().GetExternalCaptureDropCount() : 0;
    auto pipe = activePipeline();
    const PipelineTelemetry pt = pipe ? pipe->Telemetry() : PipelineTelemetry{};

    ESP_LOGI(TAG,
             "[%s] sid=%lu heap_int=%u(min=%u) psram=%u stack_live=%uB stack_dl=%uB "
             "up=%lu(mute=%lu,fail=%lu) dn_rx=%lu(sub=%lu,sup=%lu,badfmt=%lu) "
             "inbox_pk=%uB(w=%lu/%lums,drop=%lu) dec_pk=%uB(retry=%lu,stall=%lu,loss=%lu) "
             "cap_drop=%lu turns=%lu barge=%lu",
             phase, static_cast<unsigned long>(session_id),
             static_cast<unsigned>(free_internal), static_cast<unsigned>(min_free_internal),
             static_cast<unsigned>(free_psram), static_cast<unsigned>(live_hwm_bytes),
             static_cast<unsigned>(dl_hwm_bytes),
             static_cast<unsigned long>(m.uplink_frames_sent),
             static_cast<unsigned long>(m.uplink_frames_muted_half_duplex),
             static_cast<unsigned long>(m.uplink_send_failures),
             static_cast<unsigned long>(m.downlink_chunks_received),
             static_cast<unsigned long>(pt.frames_split_submitted),
             static_cast<unsigned long>(m.downlink_chunks_suppressed),
             static_cast<unsigned long>(m.downlink_format_mismatches),
             static_cast<unsigned>(pt.inbox_peak_bytes),
             static_cast<unsigned long>(pt.inbox_waits),
             static_cast<unsigned long>(pt.inbox_wait_ms),
             static_cast<unsigned long>(pt.inbox_drops),
             static_cast<unsigned>(pt.decoded_peak_bytes),
             static_cast<unsigned long>(pt.sink_would_block_retries),
             static_cast<unsigned long>(pt.stalled_failures),
             static_cast<unsigned long>(pt.stream_loss_failures),
             static_cast<unsigned long>(cap_drops),
             static_cast<unsigned long>(m.turns_completed),
             static_cast<unsigned long>(m.barge_in_count));
}

void GeminiLiveProvider::runSessionTask(std::uint32_t session_id) {
    std::uint32_t lease_id = 0;
    EphemeralTokenGrant grant;
    auto& board = Board::GetInstance();
    auto& audio = app_->GetAudioService();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        metrics_ = SessionMetrics{};
    }
    {
        std::lock_guard<std::mutex> lock(tracker_mutex_);
        cancellation_tracker_.Reset();
    }
    active_session_id_.store(session_id);
    active_lease_id_.store(0);
    capture_turn_id_.store(1);
    playback_turn_id_.store(1);
    playback_sequence_.store(0);
    capture_enabled_.store(false);
    downlink_stack_hwm_bytes_.store(0);

    auto cleanup = [&]() {
        // Claude §3.3 deterministic shutdown order:
        // 1. Signal stop and wake all pipeline waits FIRST so OnData exits immediately
        //    and EspSsl::Disconnect() never stalls.
        stop_requested_.store(true);
        if (auto pipe = activePipeline()) {
            pipe->RequestStop();
        }

        // 2. Stop microphone capture.
        if (lease_id != 0) {
            audio.StopExternalCapture(lease_id, session_id, 0);
        }
        capture_enabled_.store(false);

        // 3. Close and destroy WebSocket outside ws_mutex_.
        std::unique_ptr<WebSocket> ws_to_close;
        {
            std::lock_guard<std::mutex> lock(ws_mutex_);
            ws_to_close = std::move(websocket_);
        }
        if (ws_to_close) {
            if (ws_to_close->IsConnected()) {
                ws_to_close->Send(BuildGeminiAudioStreamEndJson());
                ws_to_close->Close();
            }
            ws_to_close.reset();
        }

        // 4. Join gemini_downlink BEFORE releasing AudioService route or pipeline.
        xEventGroupWaitBits(session_events_, kEventDownlinkExited, pdFALSE, pdTRUE,
                            pdMS_TO_TICKS(3000));

        // 5. Cancel playback, release AudioService route, wipe secrets, release PSRAM buffers.
        if (lease_id != 0) {
            audio.CancelExternalPlayback(lease_id, session_id, 0);
            app_->ReleaseExternalAudioRoute(lease_id);
            lease_id = 0;
        }

        grant.WipeSecrets();
        active_lease_id_.store(0);
        active_session_id_.store(0);
        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);

        SessionMetrics final_metrics;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            final_metrics = metrics_;
        }
        logResourceTelemetry("session_end", session_id, final_metrics);

        std::shared_ptr<GeminiDownlinkPipeline> old_pipe;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            old_pipe = std::move(pipeline_);
        }
        if (old_pipe) {
            old_pipe->ReleaseSessionPool();
            old_pipe.reset();
        }

        scheduleDeviceState(kDeviceStateIdle);
        setState(WifiManager::GetInstance().IsConnected() ? AIServiceState::Connected
                                                          : AIServiceState::Disconnected);
        session_running_.store(false);
        session_task_handle_ = nullptr;
        xEventGroupSetBits(session_events_, kEventTaskExited);
    };

    setState(AIServiceState::Connecting);
    scheduleDeviceState(kDeviceStateConnecting);
    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);

    // 1. F6: Wait for SNTP clock sync with 1 retry; fail cleanly if clock is still invalid.
    bool clock_ready = waitForSntpTimeSync(kSntpWaitMaxMs);
    if (!clock_ready && !stop_requested_.load()) {
        ESP_LOGW(TAG, "SNTP clock not synced on first wait; retrying once...");
        clock_ready = waitForSntpTimeSync(kSntpWaitMaxMs);
    }
    if (!clock_ready) {
        ESP_LOGE(TAG, "SNTP clock still unsynchronized (%lld); aborting before TLS",
                 static_cast<long long>(std::time(nullptr)));
        emitError("Clock not synced (SNTP)");
        scheduleAlert("Gemini Live", "Clock not synced (SNTP)", "warning");
        cleanup();
        return;
    }
    if (stop_requested_.load()) {
        cleanup();
        return;
    }

    // 2. R3-02 / C3-03: Initialize PSRAM-backed downlink pipeline upfront and fail cleanly on OOM.
    auto new_pipe = std::make_shared<GeminiDownlinkPipeline>(
        PipelineConfig{}, EspNowMs, EspSleepMs, PsramAlloc, PsramFree);
    if (!new_pipe->InitializeSessionPool()) {
        ESP_LOGE(TAG, "Insufficient PSRAM for Gemini downlink buffers");
        emitError("Low PSRAM for audio buffers");
        scheduleAlert("Gemini Live", "Low PSRAM for audio", "warning");
        cleanup();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pipeline_ = new_pipe;
    }

    // 3. Mint short-lived, constrained ephemeral token from services/token-issuer.
    std::string mint_error;
    if (!mintEphemeralToken(grant, mint_error)) {
        emitError(mint_error);
        scheduleAlert("Gemini Live", mint_error, "warning");
        cleanup();
        return;
    }
    if (stop_requested_.load()) {
        cleanup();
        return;
    }

    // 4. Acquire exclusive AudioService PCM route with CoreS3 AEC capture tap.
    if (!app_->AcquireExternalAudioRoute(session_id, lease_id,
                                         ExternalCaptureMode::kAfeProcessed16k)) {
        ESP_LOGE(TAG, "Failed to acquire exclusive AudioService external route");
        emitError("Audio route busy");
        scheduleAlert("Gemini Live", "Audio route unavailable", "warning");
        cleanup();
        return;
    }
    active_lease_id_.store(lease_id);

    const ExternalAudioFormat fmt = audio.GetExternalAudioFormat();
    native_playback_rate_hz_.store(fmt.native_playback_sample_rate_hz);
    ESP_LOGI(TAG,
             "AudioService route acquired (lease=%lu, cap=%luHz/%ums/aec=%d, out_native=%luHz, half_duplex=%d)",
             static_cast<unsigned long>(lease_id),
             static_cast<unsigned long>(fmt.capture_sample_rate_hz),
             static_cast<unsigned>(fmt.capture_frame_duration_ms),
             fmt.capture_aec_active ? 1 : 0,
             static_cast<unsigned long>(fmt.native_playback_sample_rate_hz),
             half_duplex_mic_mute_.load() ? 1 : 0);

    // 5. Start dedicated gemini_downlink consumer task (Core 0, 8 KiB provisional stack).
    xEventGroupClearBits(session_events_, kEventDownlinkExited);
    struct DownlinkArgs {
        GeminiLiveProvider* self;
        std::uint32_t session_id;
    };
    auto* dl_args = new DownlinkArgs{this, session_id};
    BaseType_t dl_created = xTaskCreatePinnedToCore(
        [](void* raw) {
            std::unique_ptr<DownlinkArgs> a(static_cast<DownlinkArgs*>(raw));
            a->self->runDownlinkTask(a->session_id);
            vTaskDelete(nullptr);
        },
        "gemini_downlink", kDownlinkTaskStackBytes, dl_args, kDownlinkTaskPriority,
        &downlink_task_handle_, kNetworkTaskCore);
    if (dl_created != pdPASS) {
        delete dl_args;
        xEventGroupSetBits(session_events_, kEventDownlinkExited);
        ESP_LOGE(TAG, "Failed to create gemini_downlink task");
        emitError("Low memory starting downlink");
        scheduleAlert("Gemini Live", "Low memory starting audio", "warning");
        cleanup();
        return;
    }

    // 6. Open direct WSS/TLS connection to pinned Gemini Live endpoint (F4 / R2-02).
    auto* network = board.GetNetwork();
    auto ws = network != nullptr ? network->CreateWebSocket(1) : nullptr;
    if (!ws) {
        ESP_LOGE(TAG, "Failed to create WebSocket instance");
        emitError("WebSocket allocation failed");
        scheduleAlert("Gemini Live", "Network socket unavailable", "warning");
        cleanup();
        return;
    }

    {
        std::string auth_value = std::string(kPinnedGeminiAuthHeaderPrefix) + grant.token;
        ws->SetHeader(kPinnedGeminiAuthHeaderName, auth_value.c_str());
        for (char& ch : auth_value) {
            ch = '\0';
        }
    }

    // F3 / R2-01 / R4-02: OnData runs inside ssl_receive (4 KB stack).
    // Performs ONLY bounded inbox copy; zero JSON/base64 decoding or AudioService calls.
    ws->OnData([this, pipe = new_pipe](const char* data, std::size_t len, bool binary) {
        (void)binary;  // Gemini Live may send UTF-8 JSON in text or binary frames.
        if (stop_requested_.load() || !pipe) {
            return;
        }
        const auto res = pipe->PushRawFrame(data, len);
        if (res == InboxPushResult::kOverflowStreamLost || res == InboxPushResult::kOversized ||
            res == InboxPushResult::kAllocFailed) {
            xEventGroupSetBits(session_events_, kEventStreamFailure);
        }
    });
    ws->OnError([this](const NetworkError& err) {
        ESP_LOGE(TAG, "Gemini WebSocket error: %s", err.ToString().c_str());
    });
    ws->OnDisconnected([this]() {
        ESP_LOGI(TAG, "Gemini WebSocket disconnected");
        xEventGroupSetBits(session_events_, kEventWsDisconnected);
    });

    ESP_LOGI(TAG, "Connecting WSS to %s", RedactUrlForLog(kPinnedGeminiLiveWsUrl).c_str());
    auto connected = ws->Connect(kPinnedGeminiLiveWsUrl);
    grant.WipeSecrets();
    if (!connected) {
        ESP_LOGE(TAG, "Gemini WebSocket Connect() failed: %s",
                 connected.error().ToString().c_str());
        emitError("Gemini Live connection failed");
        scheduleAlert("Gemini Live", "TLS/WSS connect failed", "cloud_off");
        cleanup();
        return;
    }

    // C3-03 / R4-04: Log internal heap right after TLS handshake.
    {
        SessionMetrics tls_metrics;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            tls_metrics = metrics_;
        }
        logResourceTelemetry("post_tls", session_id, tls_metrics);
    }

    {
        std::lock_guard<std::mutex> lock(ws_mutex_);
        websocket_ = std::move(ws);
    }

    // 7. Send setup message and wait for setupComplete.
    {
        const std::string setup_json = BuildGeminiSetupJson(grant.model);
        std::lock_guard<std::mutex> lock(ws_mutex_);
        if (!websocket_ || !websocket_->Send(setup_json)) {
            ESP_LOGE(TAG, "Failed to send Gemini Live setup frame");
            emitError("Gemini setup send failed");
            cleanup();
            return;
        }
    }

    const EventBits_t setup_bits = xEventGroupWaitBits(
        session_events_,
        kEventSetupComplete | kEventWsDisconnected | kEventStopRequested | kEventStreamFailure,
        pdFALSE, pdFALSE, pdMS_TO_TICKS(kSetupWaitTimeoutMs));
    if ((setup_bits & kEventSetupComplete) == 0) {
        ESP_LOGE(TAG, "Timed out or failed waiting for Gemini setupComplete (bits=0x%lx)",
                 static_cast<unsigned long>(setup_bits));
        emitError("Gemini setup timeout");
        scheduleAlert("Gemini Live", "Setup timed out", "warning");
        cleanup();
        return;
    }

    // 8. Start microphone AEC capture turn and enter Listening state.
    if (!audio.StartExternalCapture(lease_id, session_id, capture_turn_id_.load())) {
        ESP_LOGE(TAG, "Failed to start external microphone capture");
        emitError("Microphone capture failed");
        cleanup();
        return;
    }
    capture_enabled_.store(true);
    scheduleDeviceState(kDeviceStateListening);
    setState(AIServiceState::Listening);

    {
        SessionMetrics start_metrics;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            start_metrics = metrics_;
        }
        logResourceTelemetry("session_start", session_id, start_metrics);
    }

    // 9. R2-01: Independent microphone uplink loop (NEVER waits on playback congestion).
    std::string uplink_json;
    uplink_json.reserve(4096);
    ExternalAudioFrame frame;
    std::int64_t last_telemetry_us = esp_timer_get_time();

    while (!stop_requested_.load()) {
        const EventBits_t bits = xEventGroupGetBits(session_events_);
        if (bits & (kEventWsDisconnected | kEventStopRequested | kEventGoAway | kEventStreamFailure)) {
            if (bits & kEventStreamFailure) {
                auto pipe = activePipeline();
                const std::string reason =
                    pipe ? pipe->StreamFailureReason() : "Audio stream lost";
                ESP_LOGE(TAG, "Ending session on stream integrity/stall failure: %s",
                         reason.c_str());
                emitError(reason);
                scheduleAlert("Gemini Live", reason, "warning");
            } else if (bits & kEventGoAway) {
                ESP_LOGI(TAG, "Closing session cleanly on Gemini goAway");
            }
            break;
        }

        if (capture_enabled_.load() &&
            audio.PopExternalCapturedPcm(lease_id, session_id, frame, kCapturePopTimeoutMs)) {
            if (!frame.pcm.empty()) {
                // F7: Optional half-duplex diagnostic mute during Speaking.
                if (half_duplex_mic_mute_.load() && state_.load() == AIServiceState::Speaking) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    ++metrics_.uplink_frames_muted_half_duplex;
                } else {
                    BuildGeminiRealtimeAudioJson(frame.pcm.data(), frame.pcm.size(),
                                                 frame.sample_rate_hz, uplink_json);
                    bool sent = false;
                    {
                        std::lock_guard<std::mutex> lock(ws_mutex_);
                        if (websocket_ && websocket_->IsConnected()) {
                            sent = websocket_->Send(uplink_json);
                        }
                    }
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (sent) {
                        ++metrics_.uplink_frames_sent;
                    } else {
                        ++metrics_.uplink_send_failures;
                    }
                }
            }
        } else if (!capture_enabled_.load()) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }

        const std::int64_t now_us = esp_timer_get_time();
        if (now_us - last_telemetry_us >= kTelemetryIntervalUs) {
            last_telemetry_us = now_us;
            SessionMetrics snap;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                snap = metrics_;
            }
            logResourceTelemetry("session_tick", session_id, snap);
        }
    }

    cleanup();
}

void GeminiLiveProvider::requestSessionStop(bool wait_for_exit) {
    stop_requested_.store(true);
    if (auto pipe = activePipeline()) {
        pipe->RequestStop();
    }
    if (session_events_ != nullptr) {
        xEventGroupSetBits(session_events_, kEventStopRequested);
        if (wait_for_exit) {
            xEventGroupWaitBits(session_events_, kEventTaskExited, pdFALSE, pdTRUE,
                                pdMS_TO_TICKS(3500));
        }
    }
}

}  // namespace qubito::ai

#endif  // ESP_PLATFORM

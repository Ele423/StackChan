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

constexpr std::uint32_t kSessionTaskStackBytes = 12288;
constexpr UBaseType_t kSessionTaskPriority = 4;
constexpr BaseType_t kSessionTaskCore = 0;  // Keep network/JSON off Core 1 (AFE/Opus audio).
constexpr std::uint32_t kHttpTimeoutMs = 10000;
constexpr std::uint32_t kSetupWaitTimeoutMs = 10000;
constexpr std::uint32_t kSntpWaitMaxMs = 5000;
constexpr std::uint32_t kCapturePopTimeoutMs = 40;
constexpr std::int64_t kTelemetryIntervalUs = 15LL * 1000 * 1000;
constexpr std::time_t kMinValidEpochSeconds = 1700000000;  // 2023-11-14 sanity floor for TLS.
constexpr std::size_t kWsReceiveBufferBytes = 8192;

}  // namespace

GeminiLiveProvider::GeminiLiveProvider() {
    session_events_ = xEventGroupCreate();
    if (session_events_ != nullptr) {
        xEventGroupSetBits(session_events_, kEventTaskExited);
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
    VoiceCapabilityMatrix caps;
    caps.native_session = CapabilityStatus::Verified;
    caps.audio_input = CapabilityStatus::Verified;
    caps.audio_output = CapabilityStatus::Verified;
    caps.audio_formats = CapabilityStatus::Verified;
    caps.transport_auth = CapabilityStatus::Verified;
    caps.streaming_input = CapabilityStatus::Verified;
    caps.streaming_output = CapabilityStatus::Verified;
    caps.interruption = CapabilityStatus::Configured;
    caps.continuity = CapabilityStatus::Configured;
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
        ResolveVoiceMode(VoiceModePreference::NativeRealtime, voiceCapabilities());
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
        ESP_LOGW(TAG, "Gemini Live credentials not configured (set Token Issuer URL and Device Token in Setup)");
        return AIServiceResult::InvalidArgument;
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

    // If Wi-Fi was already connected before Application::Initialize(), bring the
    // state machine cleanly to Idle via its legal Starting -> Activating -> Idle path
    // so StackChan touch/button triggers and audio route leases are immediately ready.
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

    // If a session is already running, treat startListening as barge-in / resume capture.
    if (session_running_.load()) {
        const std::uint32_t lease = active_lease_id_.load();
        const std::uint32_t sid = active_session_id_.load();
        if (lease != 0 && sid != 0 && app_ != nullptr) {
            auto& audio = app_->GetAudioService();
            const std::uint32_t prev_turn = playback_turn_id_.fetch_add(1);
            audio.CancelExternalPlayback(lease, sid, prev_turn);
            turn_complete_pending_.store(false);
            if (!capture_enabled_.exchange(true)) {
                const std::uint32_t cap_turn = capture_turn_id_.fetch_add(1) + 1;
                audio.StartExternalCapture(lease, sid, cap_turn);
            }
            scheduleDeviceState(kDeviceStateListening);
            setState(AIServiceState::Listening);
        }
        return AIServiceResult::Ok;
    }

    // Wait briefly if a previous session task is still winding down.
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
                                              kEventTaskExited);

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
        kSessionTaskCore);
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

    const std::uint32_t lease = active_lease_id_.load();
    const std::uint32_t sid = active_session_id_.load();
    if (lease != 0 && sid != 0 && app_ != nullptr) {
        const std::uint32_t cancelled_turn = playback_turn_id_.fetch_add(1);
        app_->GetAudioService().CancelExternalPlayback(lease, sid, cancelled_turn);
        turn_complete_pending_.store(false);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++metrics_.barge_in_count;
        }
        scheduleDeviceState(kDeviceStateListening);
        setState(AIServiceState::Listening);
        ESP_LOGI(TAG, "Barge-in: cancelled playback turn %lu",
                 static_cast<unsigned long>(cancelled_turn));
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
    ESP_LOGW(TAG, "SNTP time still unsynchronized (%lld); TLS cert validation may fail",
             static_cast<long long>(std::time(nullptr)));
    return false;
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

    // Wipe local copy of device token immediately after passing to HTTP header.
    for (char& ch : device_token) {
        ch = '\0';
    }
    device_token.clear();

    ESP_LOGI(TAG, "Requesting ephemeral token from %s", RedactUrlForLog(endpoint).c_str());
    auto opened = http->Open("POST", endpoint);
    if (!opened) {
        error_out = "Token issuer unreachable";
        ESP_LOGE(TAG, "Token issuer Open() failed: %s", opened.error().ToString().c_str());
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
        error_out = "Invalid token issuer response";
        ESP_LOGE(TAG, "Failed to parse ephemeral token grant JSON (len=%u)",
                 static_cast<unsigned>(response_body.size()));
        return false;
    }

    ESP_LOGI(TAG, "Ephemeral token minted (model=%s, api=%s, expire=%s, in=%luHz, out=%luHz)",
             grant.model.c_str(), grant.api_version.c_str(), grant.expire_time.c_str(),
             static_cast<unsigned long>(grant.input_sample_rate_hz),
             static_cast<unsigned long>(grant.output_sample_rate_hz));
    return true;
}

void GeminiLiveProvider::handleIncomingWsData(const char* data, std::size_t len, bool binary) {
    (void)binary;  // Gemini Live may send UTF-8 JSON in text or binary frames.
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

    if (event.interrupted && lease != 0 && sid != 0 && app_ != nullptr) {
        const std::uint32_t cancelled_turn = playback_turn_id_.fetch_add(1);
        app_->GetAudioService().CancelExternalPlayback(lease, sid, cancelled_turn);
        turn_complete_pending_.store(false);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++metrics_.barge_in_count;
        }
        scheduleDeviceState(kDeviceStateListening);
        setState(AIServiceState::Listening);
        ESP_LOGI(TAG, "Gemini server interrupted playback turn %lu",
                 static_cast<unsigned long>(cancelled_turn));
    }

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

    if (!event.audio_chunks.empty() && lease != 0 && sid != 0 && app_ != nullptr) {
        auto& audio = app_->GetAudioService();
        const std::uint32_t turn_id = playback_turn_id_.load();
        const std::uint32_t native_rate = native_playback_rate_hz_.load();

        for (auto& chunk : event.audio_chunks) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                ++metrics_.downlink_chunks_received;
                if (!metrics_.raw_mime_logged) {
                    metrics_.raw_mime_logged = true;
                    ESP_LOGI(TAG, "Observed raw Gemini output audio metadata: mimeType=%s rate=%luHz samples=%u",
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

            if (state_.load() != AIServiceState::Speaking) {
                scheduleDeviceState(kDeviceStateSpeaking);
                setState(AIServiceState::Speaking);
            }

            const std::uint32_t seq = playback_sequence_.fetch_add(1) + 1;
            const auto res = audio.SubmitExternalPcm(
                lease, sid, turn_id, seq, chunk.sample_rate_hz,
                static_cast<std::uint64_t>(esp_timer_get_time()), std::move(chunk.pcm));

            std::lock_guard<std::mutex> lock(mutex_);
            if (res == ExternalAudioWriteResult::kAccepted) {
                ++metrics_.downlink_chunks_accepted;
            } else if (res == ExternalAudioWriteResult::kWouldBlock) {
                ++metrics_.downlink_chunks_dropped;
            } else if (res == ExternalAudioWriteResult::kUnsupportedFormat) {
                ++metrics_.downlink_format_mismatches;
            }
        }
    }

    if (event.turn_complete) {
        turn_complete_pending_.store(true);
        std::lock_guard<std::mutex> lock(mutex_);
        ++metrics_.turns_completed;
    }
}

void GeminiLiveProvider::logResourceTelemetry(const char* phase, std::uint32_t session_id,
                                              const SessionMetrics& m) {
    const std::size_t free_internal =
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const std::size_t min_free_internal =
        heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const std::size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const UBaseType_t stack_hwm_words = uxTaskGetStackHighWaterMark(nullptr);
    const std::uint32_t cap_drops =
        app_ != nullptr ? app_->GetAudioService().GetExternalCaptureDropCount() : 0;

    ESP_LOGI(TAG,
             "[%s] sid=%lu heap_int=%u (min=%u) psram=%u stack_hwm=%uB "
             "up=%lu(fail=%lu) dn=%lu/%lu(drop=%lu,badfmt=%lu) cap_drop=%lu turns=%lu barge=%lu",
             phase, static_cast<unsigned long>(session_id),
             static_cast<unsigned>(free_internal), static_cast<unsigned>(min_free_internal),
             static_cast<unsigned>(free_psram),
             static_cast<unsigned>(stack_hwm_words * sizeof(StackType_t)),
             static_cast<unsigned long>(m.uplink_frames_sent),
             static_cast<unsigned long>(m.uplink_send_failures),
             static_cast<unsigned long>(m.downlink_chunks_accepted),
             static_cast<unsigned long>(m.downlink_chunks_received),
             static_cast<unsigned long>(m.downlink_chunks_dropped),
             static_cast<unsigned long>(m.downlink_format_mismatches),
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
    active_session_id_.store(session_id);
    active_lease_id_.store(0);
    capture_turn_id_.store(1);
    playback_turn_id_.store(1);
    playback_sequence_.store(0);
    turn_complete_pending_.store(false);
    capture_enabled_.store(false);

    auto cleanup = [&]() {
        if (lease_id != 0) {
            audio.StopExternalCapture(lease_id, session_id, 0);
        }
        capture_enabled_.store(false);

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

        if (lease_id != 0) {
            audio.CancelExternalPlayback(lease_id, session_id, 0);
            app_->ReleaseExternalAudioRoute(lease_id);
            lease_id = 0;
        }

        grant.WipeSecrets();
        active_lease_id_.store(0);
        active_session_id_.store(0);
        turn_complete_pending_.store(false);
        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);

        SessionMetrics final_metrics;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            final_metrics = metrics_;
        }
        logResourceTelemetry("session_end", session_id, final_metrics);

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

    // 1. Wait briefly for SNTP clock sync before TLS handshake (T27).
    waitForSntpTimeSync(kSntpWaitMaxMs);
    if (stop_requested_.load()) {
        cleanup();
        return;
    }

    // 2. Mint short-lived, constrained ephemeral token from services/token-issuer.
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

    // 3. Acquire exclusive AudioService PCM route with CoreS3 AEC capture tap.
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
             "AudioService route acquired (lease=%lu, cap=%luHz/%ums/aec=%d, out_native=%luHz)",
             static_cast<unsigned long>(lease_id),
             static_cast<unsigned long>(fmt.capture_sample_rate_hz),
             static_cast<unsigned>(fmt.capture_frame_duration_ms),
             fmt.capture_aec_active ? 1 : 0,
             static_cast<unsigned long>(fmt.native_playback_sample_rate_hz));

    // 4. Open direct WSS/TLS connection to Gemini Live BidiGenerateContentConstrained.
    auto* network = board.GetNetwork();
    auto ws = network != nullptr ? network->CreateWebSocket(1) : nullptr;
    if (!ws) {
        ESP_LOGE(TAG, "Failed to create WebSocket instance");
        emitError("WebSocket allocation failed");
        scheduleAlert("Gemini Live", "Network socket unavailable", "warning");
        cleanup();
        return;
    }

    ws->SetReceiveBufferSize(kWsReceiveBufferBytes);
    {
        std::string auth_value = grant.auth_header_prefix + grant.token;
        ws->SetHeader(grant.auth_header_name.c_str(), auth_value.c_str());
        for (char& ch : auth_value) {
            ch = '\0';
        }
    }

    ws->OnData([this](const char* data, std::size_t len, bool binary) {
        handleIncomingWsData(data, len, binary);
    });
    ws->OnError([this](const NetworkError& err) {
        ESP_LOGE(TAG, "Gemini WebSocket error: %s", err.ToString().c_str());
    });
    ws->OnDisconnected([this]() {
        ESP_LOGI(TAG, "Gemini WebSocket disconnected");
        xEventGroupSetBits(session_events_, kEventWsDisconnected);
    });

    ESP_LOGI(TAG, "Connecting WSS to %s", RedactUrlForLog(grant.ws_url).c_str());
    auto connected = ws->Connect(grant.ws_url.c_str());
    // Ephemeral token is no longer needed in our grant struct after handshake.
    grant.WipeSecrets();
    if (!connected) {
        ESP_LOGE(TAG, "Gemini WebSocket Connect() failed: %s",
                 connected.error().ToString().c_str());
        emitError("Gemini Live connection failed");
        scheduleAlert("Gemini Live", "TLS/WSS connect failed", "cloud_off");
        cleanup();
        return;
    }

    {
        std::lock_guard<std::mutex> lock(ws_mutex_);
        websocket_ = std::move(ws);
    }

    // 5. Send setup message and wait for setupComplete.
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
        kEventSetupComplete | kEventWsDisconnected | kEventStopRequested,
        pdFALSE, pdFALSE, pdMS_TO_TICKS(kSetupWaitTimeoutMs));
    if ((setup_bits & kEventSetupComplete) == 0) {
        ESP_LOGE(TAG, "Timed out or disconnected waiting for Gemini setupComplete (bits=0x%lx)",
                 static_cast<unsigned long>(setup_bits));
        emitError("Gemini setup timeout");
        scheduleAlert("Gemini Live", "Setup timed out", "warning");
        cleanup();
        return;
    }

    // 6. Start microphone AEC capture turn and enter Listening state.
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
        std::lock_guard<std::mutex> lock(mutex_);
        start_metrics = metrics_;
        logResourceTelemetry("session_start", session_id, start_metrics);
    }

    // 7. Main bidirectional voice streaming loop.
    std::string uplink_json;
    uplink_json.reserve(4096);
    ExternalAudioFrame frame;
    std::int64_t last_telemetry_us = esp_timer_get_time();

    while (!stop_requested_.load()) {
        const EventBits_t bits = xEventGroupGetBits(session_events_);
        if (bits & (kEventWsDisconnected | kEventStopRequested | kEventGoAway)) {
            if (bits & kEventGoAway) {
                ESP_LOGI(TAG, "Closing session cleanly on Gemini goAway");
            }
            break;
        }

        if (capture_enabled_.load() &&
            audio.PopExternalCapturedPcm(lease_id, session_id, frame, kCapturePopTimeoutMs)) {
            if (!frame.pcm.empty()) {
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
        } else if (!capture_enabled_.load()) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }

        // Transition Speaking -> Listening cleanly once AudioService finishes draining playback.
        if (turn_complete_pending_.load() && audio.IsPlaybackIdle()) {
            turn_complete_pending_.store(false);
            playback_turn_id_.fetch_add(1);
            if (state_.load() == AIServiceState::Speaking) {
                scheduleDeviceState(kDeviceStateListening);
                setState(AIServiceState::Listening);
            }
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
    if (session_events_ != nullptr) {
        xEventGroupSetBits(session_events_, kEventStopRequested);
        if (wait_for_exit) {
            xEventGroupWaitBits(session_events_, kEventTaskExited, pdFALSE, pdTRUE,
                                pdMS_TO_TICKS(3000));
        }
    }
}

}  // namespace qubito::ai

#endif  // ESP_PLATFORM

#include "gemini_live_provider.h"

#ifdef ESP_PLATFORM

#include <audio_service.h>
#include <board.h>
#include <display.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_memory_utils.h>
#include <esp_timer.h>
#include <freertos/idf_additions.h>
#include <http.h>
#include <network_interface.h>
#include <wifi_manager.h>

#include <ctime>
#include <new>
#include <utility>

#if !defined(CONFIG_SPIRAM) || !CONFIG_SPIRAM
#error "GeminiLiveProvider PSRAM task stacks require CONFIG_SPIRAM=y"
#endif
#if !defined(CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM) || !CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM
#error "GeminiLiveProvider PSRAM task stacks require CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y"
#endif
#if defined(CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC) && CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC && \
    defined(CONFIG_MBEDTLS_HARDWARE_AES) && CONFIG_MBEDTLS_HARDWARE_AES
#error "GeminiLiveProvider requires CONFIG_MBEDTLS_HARDWARE_AES=n when CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y to prevent esp-aes DMA internal SRAM allocation failures"
#endif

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

// PR #6: Move ONLY gemini_live (12 KiB) and gemini_downlink (8 KiB) stacks to PSRAM via
// xTaskCreatePinnedToCoreWithCaps(..., kPsramTaskStackCaps), paired strictly with
// vTaskDeleteWithCaps(). Neither task performs flash/NVS writes or cache-disabled code.
// PR #7: Run both Gemini tasks at priority 3 (below AudioService's unpinned audio_output at
// priority 4) so speaker I2S output can always preempt JSON/base64/TLS work without altering
// AudioService or XiaoZhi task priorities.
constexpr std::uint32_t kSessionTaskStackBytes = 12288;
constexpr std::uint32_t kDownlinkTaskStackBytes = 8192;
constexpr UBaseType_t kSessionTaskPriority = 3;
constexpr UBaseType_t kDownlinkTaskPriority = 3;
constexpr BaseType_t kNetworkTaskCore = 0;  // Keep network/JSON off Core 1 (AFE/Opus audio).
constexpr UBaseType_t kPsramTaskStackCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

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

std::size_t PsramFreeBytes() {
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

MemoryDiagnostics CaptureMemoryDiagnostics() {
    MemoryDiagnostics mem;
    mem.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    mem.min_free_internal = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    mem.largest_internal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    mem.free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    mem.largest_psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return mem;
}

void LogMemoryCheckpoint(const char* checkpoint, std::uint32_t session_id,
                         const MemoryDiagnostics& mem) {
    ESP_LOGI(TAG,
             "[mem:%s] sid=%lu heap_int=%u(min=%u,largest=%u) psram=%u(largest=%u)",
             checkpoint, static_cast<unsigned long>(session_id),
             static_cast<unsigned>(mem.free_internal),
             static_cast<unsigned>(mem.min_free_internal),
             static_cast<unsigned>(mem.largest_internal),
             static_cast<unsigned>(mem.free_psram),
             static_cast<unsigned>(mem.largest_psram));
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
    // PR5-04 / R2-03: Wait past the full 10 s HTTP timeout and fail closed until both
    // session and downlink tasks have definitively exited so no task can dereference this
    // or session_events_ after destruction.
    if (!requestSessionStop(true, kHttpTimeoutMs + 2000)) {
        ESP_LOGE(TAG, "Shutdown wait exceeded %u ms in destructor; waiting fail-closed for tasks",
                 static_cast<unsigned>(kHttpTimeoutMs + 2000));
        lifecycle_gate_.WaitUntilAllExited(50);
    }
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
    LogMemoryCheckpoint("init", 0, CaptureMemoryDiagnostics());
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::connect() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (lifecycle_gate_.IsShutdownFaulted()) {
        scheduleAlert("Gemini Live", "Audio stuck — please restart Qubito", "warning");
        return AIServiceResult::InvalidState;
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
    user_stop_requested_.store(true);
    requestSessionStop(false);
    setState(AIServiceState::Disconnected);
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::startListening() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    // PR5-04 / R2-03 / Claude §2.3: Refuse restarts fail-closed if a prior task join timed out.
    if (lifecycle_gate_.IsShutdownFaulted()) {
        ESP_LOGE(TAG, "Refusing startListening: prior shutdown timed out; restart required");
        scheduleAlert("Gemini Live", "Audio stuck — please restart Qubito", "warning");
        return AIServiceResult::InvalidState;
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

    if (!lifecycle_gate_.CanStartNewSession()) {
        // PR5-R3-01 / Claude §3.6: Wait on the lifecycle gate with a non-latching wait so
        // startListening() never observes event bits before the gate transitions to idle and
        // never falsely latches shutdown_faulted_ on a brief busy timeout.
        lifecycle_gate_.WaitForIdle(1500);
    }
    if (!lifecycle_gate_.TryBeginSession()) {
        if (lifecycle_gate_.IsShutdownFaulted()) {
            scheduleAlert("Gemini Live", "Audio stuck — please restart Qubito", "warning");
        } else {
            ESP_LOGW(TAG, "Previous Gemini session still shutting down");
        }
        return AIServiceResult::InvalidState;
    }

    std::uint32_t session_id = next_session_id_.fetch_add(1);
    if (session_id == 0) {
        session_id = next_session_id_.fetch_add(1);
    }

    stop_requested_.store(false);
    user_stop_requested_.store(false);
    setup_completed_.store(false);
    alert_shown_this_session_.store(false);
    listening_started_ms_.store(0);
    setState(AIServiceState::Connecting);
    session_running_.store(true);
    xEventGroupClearBits(session_events_, kEventSetupComplete | kEventWsDisconnected |
                                              kEventGoAway | kEventStopRequested |
                                              kEventTaskExited | kEventStreamFailure);

    const MemoryDiagnostics pre_mem = CaptureMemoryDiagnostics();
    LogMemoryCheckpoint("pre_session_task", session_id, pre_mem);

    struct TaskArgs {
        GeminiLiveProvider* self;
        std::uint32_t session_id;
    };
    auto* args = new (std::nothrow) TaskArgs{this, session_id};
    TaskHandle_t created_handle = nullptr;
    BaseType_t created = errCOULD_NOT_ALLOCATE_REQUIRED_MEMORY;
    if (args != nullptr) {
        created = xTaskCreatePinnedToCoreWithCaps(
            [](void* raw) {
                auto* task_args = static_cast<TaskArgs*>(raw);
                GeminiLiveProvider* self = task_args->self;
                const std::uint32_t sid = task_args->session_id;
                delete task_args;
                self->runSessionTask(sid);
                // All runSessionTask locals are now destroyed.
                // Publish exit event + mark gate exited as the final access to `self`.
                self->publishSessionExit();
                // Strictly paired with xTaskCreatePinnedToCoreWithCaps(). At this point
                // downlink, WebSocket/TLS, audio route, and PSRAM pool are already freed,
                // leaving full internal SRAM headroom for FreeRTOS WithCaps cleanup.
                vTaskDeleteWithCaps(nullptr);
            },
            "gemini_live", kSessionTaskStackBytes, args, kSessionTaskPriority, &created_handle,
            kNetworkTaskCore, kPsramTaskStackCaps);
    }
    if (args == nullptr || created != pdPASS) {
        const bool args_allocated = (args != nullptr);
        const MemoryDiagnostics fail_mem = CaptureMemoryDiagnostics();
        const TaskCreateFailureKind cause = ClassifyTaskCreateFailure(
            kSessionTaskStackBytes, sizeof(StaticTask_t), true, fail_mem);
        delete args;
        session_running_.store(false);
        setState(WifiManager::GetInstance().IsConnected() ? AIServiceState::Connected
                                                          : AIServiceState::Disconnected);
        ESP_LOGE(TAG,
                 "Failed to create gemini_live task (sid=%lu, ret=%d, args_ok=%d, "
                 "req_stack=%uB, caps=0x%x, tcb_need=%uB, cause=%s, "
                 "heap_int=%u, min_int=%u, largest_int=%u, psram=%u, largest_psram=%u)",
                 static_cast<unsigned long>(session_id), static_cast<int>(created),
                 args_allocated ? 1 : 0, static_cast<unsigned>(kSessionTaskStackBytes),
                 static_cast<unsigned>(kPsramTaskStackCaps),
                 static_cast<unsigned>(sizeof(StaticTask_t)),
                 TaskCreateFailureKindName(cause),
                 static_cast<unsigned>(fail_mem.free_internal),
                 static_cast<unsigned>(fail_mem.min_free_internal),
                 static_cast<unsigned>(fail_mem.largest_internal),
                 static_cast<unsigned>(fail_mem.free_psram),
                 static_cast<unsigned>(fail_mem.largest_psram));
        scheduleAlert("Gemini Live", "Low memory starting session", "warning");
        publishSessionExit();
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
    user_stop_requested_.store(true);
    requestSessionStop(false);
    return AIServiceResult::Ok;
}

AIServiceResult GeminiLiveProvider::sendAudio(const AudioFrame& frame) {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (lifecycle_gate_.IsShutdownFaulted() || !session_running_.load() ||
        frame.encoding != AudioEncoding::PcmS16Le || frame.channels != 1 ||
        (frame.data.size() % 2) != 0) {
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
    if (lifecycle_gate_.IsShutdownFaulted() || !session_running_.load()) {
        return AIServiceResult::InvalidState;
    }
    if (text.empty()) {
        return AIServiceResult::InvalidArgument;
    }

    // R4-01 / PR7-R2-01 / PR7-R3-02: Confirm WebSocket is connected under ws_mutex_ BEFORE
    // allocating/publishing the client generation, publish before Send(), and roll back on failure.
    const std::string payload = BuildGeminiClientTextTurnJson(text);
    auto pipe = activePipeline();
    std::lock_guard<std::mutex> ws_lock(ws_mutex_);
    const bool sent = SendClientTextTurnSynchronized(
        cancellation_tracker_, pipe.get(), tracker_mutex_,
        [this]() { return websocket_ && websocket_->IsConnected(); },
        [this, &payload](std::uint32_t /*gen_id*/) {
            return websocket_ && websocket_->Send(payload);
        });
    return sent ? AIServiceResult::Ok : AIServiceResult::InvalidState;
}

AIServiceResult GeminiLiveProvider::abortConversation() {
    if (!initialized_.load()) {
        return AIServiceResult::NotInitialized;
    }
    if (lifecycle_gate_.IsShutdownFaulted() || !session_running_.load()) {
        return AIServiceResult::InvalidState;
    }

    // F5 / R2-03 / Claude §3.1: Consult generation-aware cancellation state machine.
    AbortDecision decision;
    {
        std::lock_guard<std::mutex> lock(tracker_mutex_);
        decision = cancellation_tracker_.OnLocalAbort(EspNowMs());
    }

    // PR5-02 / Claude §2.1 & §2.2:
    // 1. Raise provider cancellation floor BEFORE calling AudioService::CancelExternalPlayback
    //    so any in-flight sink submission sees the raised floor and classifies kStaleSession as
    //    a quiet cancelled drop (never a session failure).
    // 2. When cancelled_generation_id == 0 (no reply has arrived yet), flush only provider queues
    //    and SKIP CancelExternalPlayback so turn_id == 0 (external_cancel_all_) is never set
    //    mid-session.
    const std::uint32_t cancelled_gen = decision.cancelled_generation_id;
    if (auto pipe = activePipeline()) {
        if (cancelled_gen != 0) {
            pipe->FlushGeneration(cancelled_gen);
        } else {
            pipe->FlushAllAudio();
        }
    }

    const std::uint32_t lease = active_lease_id_.load();
    const std::uint32_t sid = active_session_id_.load();
    if (lease != 0 && sid != 0 && app_ != nullptr) {
        if (cancelled_gen != 0) {
            app_->GetAudioService().CancelExternalPlayback(lease, sid, cancelled_gen);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++metrics_.barge_in_count;
        }
        scheduleDeviceState(kDeviceStateListening);
        setState(AIServiceState::Listening);
        ESP_LOGI(TAG, "Local abort: gen=%lu suppress=%d cancel_audio=%d",
                 static_cast<unsigned long>(cancelled_gen),
                 decision.armed_suppression ? 1 : 0, cancelled_gen != 0 ? 1 : 0);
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
            const auto svc_state = state_.load();
            const auto dev_state = app_ != nullptr ? app_->GetDeviceState() : kDeviceStateIdle;
            ToggleChatPhase phase = ToggleChatPhase::kIdle;
            if (dev_state == kDeviceStateSpeaking || svc_state == AIServiceState::Speaking) {
                phase = ToggleChatPhase::kSpeaking;
            } else if (svc_state == AIServiceState::Connecting ||
                       dev_state == kDeviceStateConnecting) {
                phase = ToggleChatPhase::kConnecting;
            } else if (svc_state == AIServiceState::Listening ||
                       dev_state == kDeviceStateListening) {
                phase = ToggleChatPhase::kListening;
            }
            const auto decision = EvaluateToggleChatAction(
                session_running_.load(), phase, EspNowMs(), listening_started_ms_.load(),
                kListeningStopGraceMs);
            switch (decision) {
                case ToggleChatDecision::kStartSession:
                    startListening();
                    break;
                case ToggleChatDecision::kIgnoreWhileConnecting:
                    ESP_LOGI(TAG, "Ignoring touch toggle while Gemini Live is connecting");
                    break;
                case ToggleChatDecision::kAbortSpeaking:
                    abortConversation();
                    break;
                case ToggleChatDecision::kIgnoreDuringListeningGrace:
                    ESP_LOGI(TAG, "Ignoring touch toggle during %u ms listening grace window",
                             static_cast<unsigned>(kListeningStopGraceMs));
                    break;
                case ToggleChatDecision::kStopSession:
                    stopListening();
                    break;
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

void GeminiLiveProvider::scheduleDeviceStateWithCaption(DeviceState target_state,
                                                        const std::string& system_caption) {
    if (app_ == nullptr) {
        return;
    }
    auto* const app = app_;
    app_->Schedule([app, target_state, system_caption]() {
        const auto cur = app->GetDeviceState();
        if (cur != target_state) {
            if ((cur == kDeviceStateStarting || cur == kDeviceStateWifiConfiguring) &&
                target_state != kDeviceStateWifiConfiguring) {
                app->SetDeviceState(kDeviceStateActivating);
                app->SetDeviceState(kDeviceStateIdle);
            }
            app->SetDeviceState(target_state);
        }
        if (system_caption.empty()) {
            return;
        }
        // PR #7: Application::Run() processes MAIN_EVENT_STATE_CHANGED before MAIN_EVENT_SCHEDULE,
        // so nesting the system caption in a second Schedule() guarantees it renders strictly AFTER
        // HandleStateChangedEvent() clears system chat messages, without modifying application.cc.
        app->Schedule([app, target_state, system_caption]() {
            if (app->GetDeviceState() != target_state) {
                return;
            }
            auto* display = Board::GetInstance().GetDisplay();
            if (display != nullptr) {
                display->SetChatMessage("system", system_caption.c_str());
            }
        });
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
    alert_shown_this_session_.store(true);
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

    if (stop_requested_.load()) {
        error_out = "Session stopped";
        return false;
    }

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

    if (stop_requested_.load()) {
        http->Close();
        error_out = "Session stopped";
        return false;
    }

    auto status = http->GetStatusCode();
    if (!status) {
        http->Close();
        error_out = "Token issuer status error";
        ESP_LOGE(TAG, "Token issuer status failed: %s", status.error().ToString().c_str());
        return false;
    }

    if (stop_requested_.load()) {
        http->Close();
        error_out = "Session stopped";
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

    const std::int64_t parse_start_us = esp_timer_get_time();
    GeminiServerEvent event;
    const bool parsed = ParseGeminiServerMessage(payload, event);
    const std::int64_t parse_elapsed_us = esp_timer_get_time() - parse_start_us;
    if (parse_elapsed_us > 0) {
        const auto elapsed_u32 = static_cast<std::uint32_t>(parse_elapsed_us);
        std::lock_guard<std::mutex> lock(mutex_);
        if (elapsed_u32 > metrics_.downlink_parse_max_us) {
            metrics_.downlink_parse_max_us = elapsed_u32;
        }
    }
    if (!parsed) {
        ESP_LOGW(TAG, "Failed to parse Gemini WS JSON frame (len=%u)", static_cast<unsigned>(len));
        return;
    }

    if (event.has_setup_complete) {
        ESP_LOGI(TAG, "Gemini Live setupComplete received");
        setup_completed_.store(true);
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
            // Claude §2.2: Never pass turn_id == 0 (cancel-all) mid-session.
            if (term.generation_id != 0) {
                app_->GetAudioService().CancelExternalPlayback(lease, sid, term.generation_id);
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                ++metrics_.barge_in_count;
            }
            scheduleDeviceState(kDeviceStateListening);
            setState(AIServiceState::Listening);
            ESP_LOGI(TAG, "Gemini server interrupted playback (gen=%lu)",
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

    // R4-01 + Claude R4 + PR5-05 + PR7-R2-01: Voice generation opens on ANY serverContent.modelTurn,
    // even when that event contains no audio chunks yet. Notify the pipeline immediately on accepted
    // modelTurn (never when suppressed) so an older generation's completion cannot end Speaking early.
    if (event.has_model_turn) {
        std::uint32_t gen_id = 0;
        bool accept_audio = false;
        {
            std::lock_guard<std::mutex> lock(tracker_mutex_);
            accept_audio = cancellation_tracker_.OnServerModelTurn(EspNowMs(), gen_id);
        }
        if (accept_audio && pipe) {
            pipe->MarkGenerationOpened(gen_id);
        }

        if (!event.audio_chunks.empty() && pipe) {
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

                    // F3 / C3-02 / PR5-01 / R2-02: Streams one 60 ms PSRAM frame at a time and
                    // waits (never drops) if the 12 s PSRAM buffer is full, keeping AudioService
                    // fed via drain_sink and propagating backpressure cleanly to TCP.
                    if (!pipe->PushDecodedFramesWait(gen_id, chunk.sample_rate_hz, chunk.pcm,
                                                     drain_sink)) {
                        break;
                    }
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
            pipe->SetTurnCompletePending(true, term.generation_id);
        }
        std::lock_guard<std::mutex> lock(mutex_);
        ++metrics_.turns_completed;
    }
}

void GeminiLiveProvider::runDownlinkTask(std::uint32_t session_id) {
    int stack_probe = 0;
    const bool stack_in_psram = esp_ptr_external_ram(&stack_probe);
    const MemoryDiagnostics entry_mem = CaptureMemoryDiagnostics();
    ESP_LOGI(TAG,
             "gemini_downlink started (sid=%lu, stack=%p, psram_stack=%d, req=%uB, "
             "heap_int=%u, largest_int=%u, psram=%u, largest_psram=%u)",
             static_cast<unsigned long>(session_id), static_cast<const void*>(&stack_probe),
             stack_in_psram ? 1 : 0, static_cast<unsigned>(kDownlinkTaskStackBytes),
             static_cast<unsigned>(entry_mem.free_internal),
             static_cast<unsigned>(entry_mem.largest_internal),
             static_cast<unsigned>(entry_mem.free_psram),
             static_cast<unsigned>(entry_mem.largest_psram));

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

        // PR5-02 / C-PR5-02 / R2-01: Drop cancelled generations before touching AudioService.
        if (pipe && pipe->IsGenerationCancelled(frame.generation_id)) {
            pending_seq = 0;
            return SinkWriteResult::kDroppedCancelled;
        }

        if (state_.load() != AIServiceState::Speaking) {
            scheduleDeviceState(kDeviceStateSpeaking);
            setState(AIServiceState::Speaking);
        }

        // PR5-02 / R2-01: Bind AudioService turn_id directly to immutable frame.generation_id
        // (session-scoped monotonic 1, 2, 3..., reset on ReleaseExternalAudioRoute).
        const std::uint32_t turn_id = frame.generation_id;
        if (pending_seq == 0 || pending_turn_id != turn_id) {
            pending_turn_id = turn_id;
            pending_seq = playback_sequence_.fetch_add(1) + 1;
        }

        // Single transient <= 60 ms (<= 2,880 B) handoff vector for AudioService API
        // (placed in PSRAM via CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512).
        std::vector<std::int16_t> pcm_vec(frame.pcm.data(),
                                          frame.pcm.data() + frame.pcm.sample_count());
        const auto res = audio.SubmitExternalPcm(
            lease, sid, turn_id, pending_seq, frame.sample_rate_hz,
            static_cast<std::uint64_t>(esp_timer_get_time()), std::move(pcm_vec));

        switch (res) {
            case ExternalAudioWriteResult::kAccepted:
                pending_seq = 0;
                return SinkWriteResult::kAccepted;
            case ExternalAudioWriteResult::kWouldBlock:
                // frame.pcm (ManagedPcmBuffer) stays intact; keep same pending_seq for retry.
                return SinkWriteResult::kWouldBlock;
            case ExternalAudioWriteResult::kClosed:
                pending_seq = 0;
                return SinkWriteResult::kClosed;
            case ExternalAudioWriteResult::kStaleSession:
                pending_seq = 0;
                // Claude §2.1 / R2-01 / R2-04: AudioService returns kStaleSession BOTH when
                // turn_id <= external_cancelled_turn_id_ (expected after concurrent abort) AND
                // when lease/session is gone (real failure). Split via cancelled generation floor.
                if (pipe && pipe->IsGenerationCancelled(frame.generation_id)) {
                    return SinkWriteResult::kDroppedCancelled;
                }
                return SinkWriteResult::kClosed;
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

        // C3-01 / PR7-R3-01: Atomically check, consume turn completion, and transition
        // Speaking -> Listening under tracker_mutex_ so no concurrent sendText() generation can
        // open in the gap between check, clear, and state transition.
        TryConsumeReplyPlaybackFinished(
            *pipe, tracker_mutex_, audio.IsPlaybackIdle(),
            [this, &pending_seq](std::uint32_t /*consumed_gen*/) {
                pending_seq = 0;
                if (state_.load() == AIServiceState::Speaking) {
                    scheduleDeviceState(kDeviceStateListening);
                    setState(AIServiceState::Listening);
                }
            });

        const UBaseType_t hwm_words = uxTaskGetStackHighWaterMark(nullptr);
        downlink_stack_hwm_bytes_.store(
            static_cast<std::uint32_t>(hwm_words * sizeof(StackType_t)));
    }
}

void GeminiLiveProvider::publishDownlinkExit() {
    lifecycle_gate_.PublishAndMarkDownlinkExited([this]() {
        if (session_events_ != nullptr) {
            xEventGroupSetBits(session_events_, kEventDownlinkExited);
        }
    });
}

void GeminiLiveProvider::publishSessionExit() {
    lifecycle_gate_.PublishAndMarkSessionExited([this]() {
        if (session_events_ != nullptr) {
            xEventGroupSetBits(session_events_, kEventTaskExited);
        }
    });
}

std::shared_ptr<GeminiDownlinkPipeline> GeminiLiveProvider::activePipeline() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pipeline_;
}

void GeminiLiveProvider::logResourceTelemetry(const char* phase, std::uint32_t session_id,
                                              const SessionMetrics& m) {
    const MemoryDiagnostics mem = CaptureMemoryDiagnostics();
    const UBaseType_t live_hwm_bytes =
        static_cast<UBaseType_t>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
    const std::uint32_t dl_hwm_bytes = downlink_stack_hwm_bytes_.load();
    const std::uint32_t cap_drops =
        app_ != nullptr ? app_->GetAudioService().GetExternalCaptureDropCount() : 0;
    auto pipe = activePipeline();
    const PipelineTelemetry pt = pipe ? pipe->Telemetry() : PipelineTelemetry{};

    ESP_LOGI(TAG,
             "[%s] sid=%lu heap_int=%u(min=%u,largest=%u) psram=%u(largest=%u) "
             "stack_live=%uB stack_dl=%uB "
             "up=%lu(mute=%lu,fail=%lu,tx_max=%lums) "
             "dn_rx=%lu(sub=%lu,sup=%lu,cnd=%lu,badfmt=%lu,dec_max=%luus) "
             "inbox_pk=%uB(maxf=%uB,ovf=%lu,w=%lu/%lums,drop=%lu) "
             "dec_pk=%uB(retry=%lu,stall=%lu,loss=%lu,sinkf=%lu,prebuf=%lu/%luto) "
             "cap_drop=%lu turns=%lu barge=%lu",
             phase, static_cast<unsigned long>(session_id),
             static_cast<unsigned>(mem.free_internal),
             static_cast<unsigned>(mem.min_free_internal),
             static_cast<unsigned>(mem.largest_internal),
             static_cast<unsigned>(mem.free_psram),
             static_cast<unsigned>(mem.largest_psram),
             static_cast<unsigned>(live_hwm_bytes),
             static_cast<unsigned>(dl_hwm_bytes),
             static_cast<unsigned long>(m.uplink_frames_sent),
             static_cast<unsigned long>(m.uplink_frames_muted_half_duplex),
             static_cast<unsigned long>(m.uplink_send_failures),
             static_cast<unsigned long>(m.uplink_send_max_ms),
             static_cast<unsigned long>(m.downlink_chunks_received),
             static_cast<unsigned long>(pt.frames_split_submitted),
             static_cast<unsigned long>(m.downlink_chunks_suppressed),
             static_cast<unsigned long>(pt.cancelled_frames_dropped),
             static_cast<unsigned long>(m.downlink_format_mismatches),
             static_cast<unsigned long>(m.downlink_parse_max_us),
             static_cast<unsigned>(pt.inbox_peak_bytes),
             static_cast<unsigned>(pt.inbox_max_frame_bytes),
             static_cast<unsigned long>(pt.inbox_oversized_rejections),
             static_cast<unsigned long>(pt.inbox_waits),
             static_cast<unsigned long>(pt.inbox_wait_ms),
             static_cast<unsigned long>(pt.inbox_drops),
             static_cast<unsigned>(pt.decoded_peak_bytes),
             static_cast<unsigned long>(pt.sink_would_block_retries),
             static_cast<unsigned long>(pt.stalled_failures),
             static_cast<unsigned long>(pt.stream_loss_failures),
             static_cast<unsigned long>(pt.sink_failures),
             static_cast<unsigned long>(pt.prebuffer_releases),
             static_cast<unsigned long>(pt.prebuffer_timeout_releases),
             static_cast<unsigned long>(cap_drops),
             static_cast<unsigned long>(m.turns_completed),
             static_cast<unsigned long>(m.barge_in_count));
}

void GeminiLiveProvider::runSessionTask(std::uint32_t session_id) {
    int stack_probe = 0;
    const bool stack_in_psram = esp_ptr_external_ram(&stack_probe);
    const MemoryDiagnostics entry_mem = CaptureMemoryDiagnostics();
    ESP_LOGI(TAG,
             "gemini_live started (sid=%lu, stack=%p, psram_stack=%d, req=%uB, "
             "heap_int=%u, largest_int=%u, psram=%u, largest_psram=%u)",
             static_cast<unsigned long>(session_id), static_cast<const void*>(&stack_probe),
             stack_in_psram ? 1 : 0, static_cast<unsigned>(kSessionTaskStackBytes),
             static_cast<unsigned>(entry_mem.free_internal),
             static_cast<unsigned>(entry_mem.largest_internal),
             static_cast<unsigned>(entry_mem.free_psram),
             static_cast<unsigned>(entry_mem.largest_psram));

    std::uint32_t lease_id = 0;
    TaskHandle_t downlink_handle = nullptr;
    bool downlink_started = false;
    bool capture_start_failed = false;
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
    playback_sequence_.store(0);
    capture_enabled_.store(false);
    downlink_stack_hwm_bytes_.store(0);

    auto cleanup = [&]() {
        // Snapshot exit bits & stream failure BEFORE our own local stop/ws->Close() runs
        // so we classify remote disconnect vs intentional user stop accurately.
        const EventBits_t end_bits = xEventGroupGetBits(session_events_);
        auto pipe_snapshot = activePipeline();
        const bool had_stream_failure = ((end_bits & kEventStreamFailure) != 0) ||
                                        (pipe_snapshot && pipe_snapshot->HasStreamFailure());

        // Claude §3.3 deterministic shutdown order:
        // 1. Signal stop and wake all pipeline waits FIRST so OnData exits immediately
        //    and EspSsl::Disconnect() never stalls.
        stop_requested_.store(true);
        listening_started_ms_.store(0);
        if (pipe_snapshot) {
            pipe_snapshot->RequestStop();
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

        // 4. PR5-04 / R2-03 / Claude §2.3 / PR #6: Join gemini_downlink and synchronously reap
        //    its WithCaps task via peer vTaskDeleteWithCaps(downlink_handle) BEFORE releasing
        //    AudioService route or pipeline. If join or suspend wait times out, latch
        //    shutdown_faulted_ fail-closed, hold route/pipeline intact, refuse future sessions,
        //    and alert the user to restart.
        bool downlink_exited = lifecycle_gate_.WaitForDownlinkExit(3000);
        if (downlink_exited && downlink_handle != nullptr) {
            const bool reaped = WaitAndReapSuspendedCapsTask(
                [downlink_handle]() { return eTaskGetState(downlink_handle) == eSuspended; },
                [&downlink_handle]() {
                    vTaskDeleteWithCaps(downlink_handle);
                    downlink_handle = nullptr;
                },
                EspSleepMs, 200, 10, EspNowMs);
            if (!reaped) {
                ESP_LOGE(TAG,
                         "gemini_downlink did not enter eSuspended within 200 ms; "
                         "latching fail-closed fault without unsafe deletion");
                lifecycle_gate_.LatchShutdownFault();
                downlink_exited = false;
            }
        }
        grant.WipeSecrets();
        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);

        SessionMetrics final_metrics;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            final_metrics = metrics_;
        }

        if (!downlink_exited) {
            ESP_LOGE(TAG,
                     "gemini_downlink failed to exit/reap cleanly; latching fail-closed fault "
                     "(holding audio route and pipeline until restart)");
            emitError("Audio stuck — please restart Qubito");
            scheduleAlert("Gemini Live", "Audio stuck — please restart Qubito", "warning");
            logResourceTelemetry("session_end_timeout", session_id, final_metrics);
            setState(AIServiceState::Error);
            session_running_.store(false);
            return;
        }

        // 5. Safe teardown after downlink exit: cancel-all (turn_id == 0 teardown-only),
        //    release AudioService route, and release PSRAM buffers.
        if (lease_id != 0) {
            audio.CancelExternalPlayback(lease_id, session_id, 0);
            app_->ReleaseExternalAudioRoute(lease_id);
            lease_id = 0;
        }

        active_lease_id_.store(0);
        active_session_id_.store(0);

        const bool wifi_connected = WifiManager::GetInstance().IsConnected();
        SessionEndInput end_input;
        end_input.user_stop_requested = user_stop_requested_.load();
        end_input.wifi_connected = wifi_connected;
        end_input.setup_completed = setup_completed_.load();
        end_input.capture_start_failed = capture_start_failed;
        end_input.ws_disconnected = (end_bits & kEventWsDisconnected) != 0;
        end_input.go_away = (end_bits & kEventGoAway) != 0;
        end_input.stream_failure = had_stream_failure;
        end_input.downlink_exited_unexpectedly =
            downlink_started && ((end_bits & kEventDownlinkExited) != 0) &&
            !end_input.user_stop_requested;
        end_input.alert_already_shown = alert_shown_this_session_.load();
        const SessionEndClassification end_info = ClassifySessionEndReason(end_input);

        ESP_LOGI(TAG, "Session ending (sid=%lu, phase=%s, cause=%s, bits=0x%lx)",
                 static_cast<unsigned long>(session_id), end_info.phase, end_info.cause,
                 static_cast<unsigned long>(end_bits));
        logResourceTelemetry("session_end", session_id, final_metrics);

        pipe_snapshot.reset();
        std::shared_ptr<GeminiDownlinkPipeline> old_pipe;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            old_pipe = std::move(pipeline_);
        }
        if (old_pipe) {
            old_pipe->ReleaseSessionPool();
            old_pipe.reset();
        }

        if (end_info.user_notice != nullptr) {
            scheduleDeviceStateWithCaption(kDeviceStateIdle, end_info.user_notice);
        } else {
            scheduleDeviceState(kDeviceStateIdle);
        }
        setState(wifi_connected ? AIServiceState::Connected : AIServiceState::Disconnected);
        session_running_.store(false);
    };

    setState(AIServiceState::Connecting);
    scheduleDeviceStateWithCaption(kDeviceStateConnecting, "Connecting...");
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

    // 2. PR5-01 / R2-02 / C3-03 / PR #7: Upfront PSRAM admission headroom check (1,536 KiB) +
    //    turn-start jitter prebuffer (4 x 60 ms = 240 ms, 300 ms max hold cap).
    PipelineConfig pipe_cfg;
    pipe_cfg.prebuffer_frames = kDefaultPlaybackPrebufferFrames;
    pipe_cfg.prebuffer_max_wait_ms = kDefaultPrebufferMaxWaitMs;
    auto new_pipe = std::make_shared<GeminiDownlinkPipeline>(
        pipe_cfg, EspNowMs, EspSleepMs, PsramAlloc, PsramFree, PsramFreeBytes);
    if (!new_pipe->InitializeSessionPool()) {
        const MemoryDiagnostics oom_mem = CaptureMemoryDiagnostics();
        const std::string oom_reason = new_pipe->HasStreamFailure()
                                           ? new_pipe->StreamFailureReason()
                                           : "Low PSRAM for audio buffers";
        ESP_LOGE(TAG,
                 "PSRAM admission check failed: %s (heap_int=%u, largest_int=%u, "
                 "psram=%u, largest_psram=%u)",
                 oom_reason.c_str(), static_cast<unsigned>(oom_mem.free_internal),
                 static_cast<unsigned>(oom_mem.largest_internal),
                 static_cast<unsigned>(oom_mem.free_psram),
                 static_cast<unsigned>(oom_mem.largest_psram));
        emitError(oom_reason);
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
        if (!stop_requested_.load()) {
            emitError(mint_error);
            scheduleAlert("Gemini Live", mint_error, "warning");
        }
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

    // 5. Start dedicated gemini_downlink consumer task (Core 0, 8 KiB PSRAM stack).
    const MemoryDiagnostics pre_dl_mem = CaptureMemoryDiagnostics();
    LogMemoryCheckpoint("pre_downlink_task", session_id, pre_dl_mem);

    xEventGroupClearBits(session_events_, kEventDownlinkExited);
    lifecycle_gate_.MarkDownlinkStarted();
    struct DownlinkArgs {
        GeminiLiveProvider* self;
        std::uint32_t session_id;
    };
    auto* dl_args = new (std::nothrow) DownlinkArgs{this, session_id};
    downlink_handle = nullptr;
    BaseType_t dl_created = errCOULD_NOT_ALLOCATE_REQUIRED_MEMORY;
    if (dl_args != nullptr) {
        dl_created = xTaskCreatePinnedToCoreWithCaps(
            [](void* raw) {
                auto* a = static_cast<DownlinkArgs*>(raw);
                GeminiLiveProvider* self = a->self;
                const std::uint32_t sid = a->session_id;
                delete a;
                self->runDownlinkTask(sid);
                // All runDownlinkTask locals are now destroyed.
                // Publish exit event + mark gate exited as the final access to `self`.
                self->publishDownlinkExit();
                // Park suspended so gemini_live reaps this task synchronously via
                // peer vTaskDeleteWithCaps(downlink_handle) without spawning a
                // self-delete cleanup task under low internal SRAM (ESP-IDF #19559).
                for (;;) {
                    vTaskSuspend(nullptr);
                }
            },
            "gemini_downlink", kDownlinkTaskStackBytes, dl_args, kDownlinkTaskPriority,
            &downlink_handle, kNetworkTaskCore, kPsramTaskStackCaps);
    }
    if (dl_args == nullptr || dl_created != pdPASS) {
        const bool dl_args_allocated = (dl_args != nullptr);
        const MemoryDiagnostics fail_mem = CaptureMemoryDiagnostics();
        const TaskCreateFailureKind cause = ClassifyTaskCreateFailure(
            kDownlinkTaskStackBytes, sizeof(StaticTask_t), true, fail_mem);
        downlink_handle = nullptr;
        delete dl_args;
        publishDownlinkExit();
        ESP_LOGE(TAG,
                 "Failed to create gemini_downlink task (sid=%lu, ret=%d, args_ok=%d, "
                 "req_stack=%uB, caps=0x%x, tcb_need=%uB, cause=%s, "
                 "heap_int=%u, min_int=%u, largest_int=%u, psram=%u, largest_psram=%u)",
                 static_cast<unsigned long>(session_id), static_cast<int>(dl_created),
                 dl_args_allocated ? 1 : 0, static_cast<unsigned>(kDownlinkTaskStackBytes),
                 static_cast<unsigned>(kPsramTaskStackCaps),
                 static_cast<unsigned>(sizeof(StaticTask_t)),
                 TaskCreateFailureKindName(cause),
                 static_cast<unsigned>(fail_mem.free_internal),
                 static_cast<unsigned>(fail_mem.min_free_internal),
                 static_cast<unsigned>(fail_mem.largest_internal),
                 static_cast<unsigned>(fail_mem.free_psram),
                 static_cast<unsigned>(fail_mem.largest_psram));
        emitError("Low memory starting downlink");
        scheduleAlert("Gemini Live", "Low memory starting audio", "warning");
        cleanup();
        return;
    }
    downlink_started = true;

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
        ESP_LOGI(TAG, "Gemini WebSocket disconnected (phase=%s, local_stop=%d)",
                 setup_completed_.load() ? "post-setup" : "pre-setup",
                 stop_requested_.load() ? 1 : 0);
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
        kEventSetupComplete | kEventWsDisconnected | kEventStopRequested | kEventStreamFailure |
            kEventDownlinkExited,
        pdFALSE, pdFALSE, pdMS_TO_TICKS(kSetupWaitTimeoutMs));
    if ((setup_bits & kEventSetupComplete) == 0) {
        ESP_LOGE(TAG, "Timed out or failed waiting for Gemini setupComplete (bits=0x%lx)",
                 static_cast<unsigned long>(setup_bits));
        if (setup_bits & kEventStreamFailure) {
            auto pipe = activePipeline();
            const std::string reason =
                pipe ? pipe->StreamFailureReason() : "Audio stream lost";
            emitError(reason);
            scheduleAlert("Gemini Live", reason, "warning");
        } else if ((setup_bits & kEventDownlinkExited) && !stop_requested_.load()) {
            emitError("Audio playback task stopped");
            scheduleAlert("Gemini Live", "Audio playback task stopped", "warning");
        } else if ((setup_bits & kEventWsDisconnected) && !stop_requested_.load()) {
            emitError("Disconnected during setup");
            scheduleAlert("Gemini Live", "Disconnected during setup", "cloud_off");
        } else if (!stop_requested_.load()) {
            emitError("Gemini setup timeout");
            scheduleAlert("Gemini Live", "Setup timed out", "warning");
        }
        cleanup();
        return;
    }

    // PR7-02: Server protocol setupComplete is distinct from local microphone capture startup.
    setup_completed_.store(true);

    // 8. Start microphone AEC capture turn and enter Listening state.
    if (!audio.StartExternalCapture(lease_id, session_id, capture_turn_id_.load())) {
        capture_start_failed = true;
        ESP_LOGE(TAG, "Failed to start external microphone capture");
        emitError("Microphone capture failed");
        scheduleAlert("Gemini Live", "Microphone capture failed", "warning");
        cleanup();
        return;
    }
    listening_started_ms_.store(EspNowMs());
    capture_enabled_.store(true);
    scheduleDeviceStateWithCaption(kDeviceStateListening, "Listening...");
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
        if (bits & (kEventWsDisconnected | kEventStopRequested | kEventGoAway |
                    kEventStreamFailure | kEventDownlinkExited)) {
            if (bits & kEventStreamFailure) {
                auto pipe = activePipeline();
                const std::string reason =
                    pipe ? pipe->StreamFailureReason() : "Audio stream lost";
                ESP_LOGE(TAG, "Ending session on stream/sink failure: %s", reason.c_str());
                emitError(reason);
                scheduleAlert("Gemini Live", reason, "warning");
            } else if ((bits & kEventDownlinkExited) && !stop_requested_.load()) {
                // PR5-03 / C-PR5-01: Downlink worker exited unexpectedly without stop.
                ESP_LOGE(TAG, "Ending session: gemini_downlink task exited unexpectedly");
                emitError("Audio playback task stopped");
                scheduleAlert("Gemini Live", "Audio playback task stopped", "warning");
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
                    const std::int64_t send_start_us = esp_timer_get_time();
                    bool sent = false;
                    {
                        std::lock_guard<std::mutex> lock(ws_mutex_);
                        if (websocket_ && websocket_->IsConnected()) {
                            sent = websocket_->Send(uplink_json);
                        }
                    }
                    const std::int64_t send_elapsed_ms = (esp_timer_get_time() - send_start_us) / 1000;
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (send_elapsed_ms > 0) {
                        const auto ms_u32 = static_cast<std::uint32_t>(send_elapsed_ms);
                        if (ms_u32 > metrics_.uplink_send_max_ms) {
                            metrics_.uplink_send_max_ms = ms_u32;
                        }
                    }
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

bool GeminiLiveProvider::requestSessionStop(bool wait_for_exit, std::uint32_t timeout_ms) {
    stop_requested_.store(true);
    if (auto pipe = activePipeline()) {
        pipe->RequestStop();
    }
    if (session_events_ != nullptr) {
        xEventGroupSetBits(session_events_, kEventStopRequested);
    }
    if (!wait_for_exit) {
        return !lifecycle_gate_.IsAnyTaskActive();
    }
    return lifecycle_gate_.WaitForAllExited(timeout_ms);
}

}  // namespace qubito::ai

#endif  // ESP_PLATFORM

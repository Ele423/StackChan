#include "gemini_downlink_pipeline.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace qubito::ai {

namespace {

std::uint64_t DefaultClockMs() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void DefaultSleepMs(std::uint32_t ms) {
    if (ms > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

void* DefaultAlloc(std::size_t size) { return std::malloc(size); }

void DefaultFree(void* ptr) { std::free(ptr); }

}  // namespace

// ============================================================================
// GeminiTurnCancellationTracker
// ============================================================================

GeminiTurnCancellationTracker::GeminiTurnCancellationTracker(std::uint64_t suppress_timeout_ms)
    : suppress_timeout_ms_(suppress_timeout_ms) {}

void GeminiTurnCancellationTracker::Reset() {
    next_generation_id_ = 1;
    active_generation_id_ = 0;
    cancelled_generation_id_ = 0;
    state_ = GenerationState::kIdle;
    suppress_started_ms_ = 0;
}

std::uint32_t GeminiTurnCancellationTracker::AllocateGenerationId() {
    std::uint32_t id = next_generation_id_++;
    if (id == 0) {
        id = next_generation_id_++;
    }
    return id;
}

std::uint32_t GeminiTurnCancellationTracker::BeginClientGeneration(
    ClientGenerationRollback* out_rollback) {
    if (out_rollback != nullptr) {
        out_rollback->prev_active_generation_id = active_generation_id_;
        out_rollback->prev_state = state_;
        out_rollback->prev_suppress_started_ms = suppress_started_ms_;
    }
    active_generation_id_ = AllocateGenerationId();
    state_ = GenerationState::kOpen;
    suppress_started_ms_ = 0;
    if (out_rollback != nullptr) {
        out_rollback->generation_id = active_generation_id_;
    }
    return active_generation_id_;
}

bool GeminiTurnCancellationTracker::RollbackClientGeneration(
    const ClientGenerationRollback& rollback) {
    if (rollback.generation_id == 0 || active_generation_id_ != rollback.generation_id ||
        state_ != GenerationState::kOpen) {
        return false;
    }
    active_generation_id_ = rollback.prev_active_generation_id;
    state_ = rollback.prev_state;
    suppress_started_ms_ = rollback.prev_suppress_started_ms;
    return true;
}

bool GeminiTurnCancellationTracker::OnServerModelTurn(std::uint64_t now_ms,
                                                      std::uint32_t& out_generation_id) {
    if (state_ == GenerationState::kIdle) {
        // R4-01 / Claude R4 / PR5-05: Voice-mode generation opens on the first modelTurn
        // (even if that event has no audio chunks; never on inputTranscription).
        active_generation_id_ = AllocateGenerationId();
        state_ = GenerationState::kOpen;
        suppress_started_ms_ = 0;
        out_generation_id = active_generation_id_;
        return true;
    }

    if (state_ == GenerationState::kOpen) {
        out_generation_id = active_generation_id_;
        return true;
    }

    // kSuppressingCancelled: discard late audio until terminal event or safety timeout (C3-05).
    if (now_ms >= suppress_started_ms_ &&
        (now_ms - suppress_started_ms_) >= suppress_timeout_ms_) {
        active_generation_id_ = AllocateGenerationId();
        state_ = GenerationState::kOpen;
        suppress_started_ms_ = 0;
        out_generation_id = active_generation_id_;
        return true;
    }

    out_generation_id = cancelled_generation_id_;
    return false;
}

AbortDecision GeminiTurnCancellationTracker::OnLocalAbort(std::uint64_t now_ms) {
    AbortDecision decision;
    decision.cancel_local_playback = true;

    if (state_ == GenerationState::kOpen) {
        cancelled_generation_id_ = active_generation_id_;
        state_ = GenerationState::kSuppressingCancelled;
        suppress_started_ms_ = now_ms;
        decision.armed_suppression = true;
        decision.cancelled_generation_id = cancelled_generation_id_;
    } else if (state_ == GenerationState::kSuppressingCancelled) {
        decision.armed_suppression = true;
        decision.cancelled_generation_id = cancelled_generation_id_;
    } else {
        // Claude §3.1: Generation already closed (e.g., generationComplete/turnComplete
        // arrived while local audio was still playing). Cancel local audio ONLY; do NOT
        // arm suppression or the next reply would be silently swallowed.
        // If active_generation_id_ == 0 (no reply has arrived yet), caller must skip
        // AudioService::CancelExternalPlayback (Claude §2.2).
        decision.armed_suppression = false;
        decision.cancelled_generation_id = active_generation_id_;
    }
    return decision;
}

TerminalDecision GeminiTurnCancellationTracker::OnServerTerminalEvent(
    TerminalEventKind kind, std::uint32_t event_generation_id) {
    TerminalDecision decision;

    // R3-01: Delayed terminal event from an older generation must never close a newer one.
    if (event_generation_id != 0 && active_generation_id_ != 0 &&
        event_generation_id < active_generation_id_) {
        decision.ignored_stale = true;
        decision.generation_id = event_generation_id;
        return decision;
    }

    decision.generation_id = active_generation_id_;
    if (kind == TerminalEventKind::kInterrupted) {
        decision.cancel_local_playback = true;
        if (active_generation_id_ != 0) {
            cancelled_generation_id_ = active_generation_id_;
        }
    }

    if (state_ != GenerationState::kIdle) {
        decision.closed_active_generation = true;
        state_ = GenerationState::kIdle;
        suppress_started_ms_ = 0;
    }
    return decision;
}

// ============================================================================
// SessionLifecycleGate
// ============================================================================

bool SessionLifecycleGate::TryBeginSession() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (shutdown_faulted_ || session_active_ || downlink_active_) {
        return false;
    }
    session_active_ = true;
    return true;
}

void SessionLifecycleGate::MarkDownlinkStarted() {
    std::lock_guard<std::mutex> lock(mutex_);
    downlink_active_ = true;
}

void SessionLifecycleGate::MarkDownlinkExited() {
    std::lock_guard<std::mutex> lock(mutex_);
    downlink_active_ = false;
    // PR5-R3-01 / Claude §3.6: Notify while holding mutex_ so a waiter returning from
    // WaitUntilAllExited() cannot destroy cv_ before notify_all() completes.
    cv_.notify_all();
}

void SessionLifecycleGate::MarkSessionExited() {
    std::lock_guard<std::mutex> lock(mutex_);
    session_active_ = false;
    // PR5-R3-01 / Claude §3.6: Notify while holding mutex_ so a waiter returning from
    // WaitUntilAllExited() cannot destroy cv_ before notify_all() completes.
    cv_.notify_all();
}

void SessionLifecycleGate::PublishAndMarkDownlinkExited(
    const std::function<void()>& publish_fn) {
    if (publish_fn) {
        publish_fn();
    }
    MarkDownlinkExited();
}

void SessionLifecycleGate::PublishAndMarkSessionExited(
    const std::function<void()>& publish_fn) {
    if (publish_fn) {
        publish_fn();
    }
    MarkSessionExited();
}

bool SessionLifecycleGate::WaitForIdle(std::uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lock(mutex_);
    return cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                        [this]() { return !session_active_ && !downlink_active_; });
}

bool SessionLifecycleGate::WaitForDownlinkExit(std::uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lock(mutex_);
    const bool exited = cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                     [this]() { return !downlink_active_; });
    if (!exited) {
        shutdown_faulted_ = true;
    }
    return exited;
}

bool SessionLifecycleGate::WaitForAllExited(std::uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lock(mutex_);
    const bool exited = cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                     [this]() { return !session_active_ && !downlink_active_; });
    if (!exited) {
        shutdown_faulted_ = true;
    }
    return exited;
}

void SessionLifecycleGate::WaitUntilAllExited(std::uint32_t poll_slice_ms) {
    const std::uint32_t slice = std::max<std::uint32_t>(1, poll_slice_ms);
    std::unique_lock<std::mutex> lock(mutex_);
    while (session_active_ || downlink_active_) {
        cv_.wait_for(lock, std::chrono::milliseconds(slice),
                     [this]() { return !session_active_ && !downlink_active_; });
    }
}

void SessionLifecycleGate::LatchShutdownFault() {
    std::lock_guard<std::mutex> lock(mutex_);
    shutdown_faulted_ = true;
    cv_.notify_all();
}

bool SessionLifecycleGate::IsShutdownFaulted() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return shutdown_faulted_;
}

bool SessionLifecycleGate::IsAnyTaskActive() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return session_active_ || downlink_active_;
}

bool SessionLifecycleGate::CanStartNewSession() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !shutdown_faulted_ && !session_active_ && !downlink_active_;
}

TaskCreateFailureKind ClassifyTaskCreateFailure(std::size_t requested_stack_bytes,
                                                std::size_t tcb_internal_bytes,
                                                bool stack_in_psram,
                                                const MemoryDiagnostics& mem) {
    if (stack_in_psram) {
        if (mem.largest_psram < requested_stack_bytes) {
            return TaskCreateFailureKind::kPsramStackExhausted;
        }
        if (mem.largest_internal < tcb_internal_bytes) {
            return TaskCreateFailureKind::kInternalTcbExhausted;
        }
        return TaskCreateFailureKind::kUnknownOrFragmentation;
    }
    if (mem.largest_internal < requested_stack_bytes) {
        return TaskCreateFailureKind::kInternalStackExhausted;
    }
    return TaskCreateFailureKind::kUnknownOrFragmentation;
}

const char* TaskCreateFailureKindName(TaskCreateFailureKind kind) {
    switch (kind) {
        case TaskCreateFailureKind::kPsramStackExhausted:
            return "psram_stack_exhausted";
        case TaskCreateFailureKind::kInternalStackExhausted:
            return "internal_stack_exhausted";
        case TaskCreateFailureKind::kInternalTcbExhausted:
            return "internal_tcb_exhausted";
        case TaskCreateFailureKind::kUnknownOrFragmentation:
            return "unknown_or_fragmentation";
    }
    return "unknown_or_fragmentation";
}

bool WaitAndReapSuspendedCapsTask(const std::function<bool()>& is_suspended_fn,
                                  const std::function<void()>& delete_with_caps_fn,
                                  const std::function<void(std::uint32_t)>& sleep_ms_fn,
                                  std::uint32_t max_wait_ms,
                                  std::uint32_t poll_ms,
                                  const std::function<std::uint64_t()>& clock_ms_fn) {
    if (!is_suspended_fn || !delete_with_caps_fn) {
        return false;
    }
    const std::uint32_t step = std::max<std::uint32_t>(1, poll_ms);
    const std::uint64_t start_ms = clock_ms_fn ? clock_ms_fn() : 0;
    std::uint32_t waited_ms = 0;
    while (!is_suspended_fn()) {
        const std::uint64_t elapsed_ms =
            clock_ms_fn ? (clock_ms_fn() - start_ms) : static_cast<std::uint64_t>(waited_ms);
        if (elapsed_ms >= max_wait_ms) {
            return false;
        }
        const std::uint32_t remaining_ms =
            static_cast<std::uint32_t>(max_wait_ms - elapsed_ms);
        const std::uint32_t slice = std::min<std::uint32_t>(step, remaining_ms);
        if (sleep_ms_fn) {
            sleep_ms_fn(slice);
        }
        waited_ms += slice;
    }
    delete_with_caps_fn();
    return true;
}

ToggleChatDecision EvaluateToggleChatAction(bool session_running, ToggleChatPhase phase,
                                            std::uint64_t now_ms,
                                            std::uint64_t listening_started_ms,
                                            std::uint32_t listening_grace_ms) {
    if (!session_running) {
        return ToggleChatDecision::kStartSession;
    }
    if (phase == ToggleChatPhase::kConnecting || phase == ToggleChatPhase::kIdle) {
        return ToggleChatDecision::kIgnoreWhileConnecting;
    }
    if (phase == ToggleChatPhase::kSpeaking) {
        return ToggleChatDecision::kAbortSpeaking;
    }
    if (listening_grace_ms > 0 && listening_started_ms != 0 && now_ms >= listening_started_ms &&
        (now_ms - listening_started_ms) < listening_grace_ms) {
        return ToggleChatDecision::kIgnoreDuringListeningGrace;
    }
    return ToggleChatDecision::kStopSession;
}

SessionEndClassification ClassifySessionEndReason(const SessionEndInput& input) {
    SessionEndClassification out;
    out.phase = input.setup_completed ? "post-setup" : "pre-setup";
    if (input.user_stop_requested) {
        out.cause = "user_stop";
        out.user_notice = nullptr;
        return out;
    }
    if (!input.wifi_connected) {
        out.cause = "wifi_disconnected";
        out.user_notice = input.alert_already_shown ? nullptr : "Wi-Fi disconnected";
        return out;
    }
    if (input.capture_start_failed) {
        out.cause = "capture_start_failed";
        out.user_notice = input.alert_already_shown ? nullptr : "Microphone capture failed";
        return out;
    }
    if (input.stream_failure) {
        out.cause = "stream_failure";
        out.user_notice = input.alert_already_shown ? nullptr : "Audio stream lost";
        return out;
    }
    if (input.downlink_exited_unexpectedly) {
        out.cause = "downlink_exited";
        out.user_notice = input.alert_already_shown ? nullptr : "Audio playback stopped";
        return out;
    }
    if (input.go_away) {
        out.cause = "go_away";
        out.user_notice = input.alert_already_shown ? nullptr : "Session ended - tap to talk";
        return out;
    }
    if (input.ws_disconnected) {
        out.cause = "remote_ws_disconnect";
        out.user_notice =
            input.alert_already_shown ? nullptr : "Connection lost - tap to retry";
        return out;
    }
    if (!input.setup_completed) {
        out.cause = "setup_failed";
        out.user_notice =
            input.alert_already_shown ? nullptr : "Connection failed - tap to retry";
        return out;
    }
    out.cause = "normal";
    out.user_notice = nullptr;
    return out;
}

// ============================================================================
// SplitPcm16Frames
// ============================================================================

std::vector<std::vector<std::int16_t>> SplitPcm16Frames(
    const std::vector<std::int16_t>& pcm, std::uint32_t sample_rate_hz,
    std::uint32_t max_chunk_ms) {
    std::vector<std::vector<std::int16_t>> chunks;
    if (pcm.empty() || sample_rate_hz == 0) {
        return chunks;
    }
    const std::uint32_t clamped_ms = std::clamp<std::uint32_t>(max_chunk_ms, 10, 120);
    const std::size_t max_samples =
        std::max<std::size_t>(1, (static_cast<std::size_t>(sample_rate_hz) * clamped_ms) / 1000);

    std::size_t offset = 0;
    while (offset < pcm.size()) {
        const std::size_t take = std::min(max_samples, pcm.size() - offset);
        chunks.emplace_back(pcm.begin() + static_cast<std::ptrdiff_t>(offset),
                            pcm.begin() + static_cast<std::ptrdiff_t>(offset + take));
        offset += take;
    }
    return chunks;
}

// ============================================================================
// ManagedByteBuffer
// ============================================================================

ManagedByteBuffer::ManagedByteBuffer(void* ptr, std::size_t size, FreeFn free_fn)
    : ptr_(ptr), size_(size), free_fn_(std::move(free_fn)) {}

ManagedByteBuffer::~ManagedByteBuffer() { Reset(); }

ManagedByteBuffer::ManagedByteBuffer(ManagedByteBuffer&& other) noexcept
    : ptr_(other.ptr_), size_(other.size_), free_fn_(std::move(other.free_fn_)) {
    other.ptr_ = nullptr;
    other.size_ = 0;
}

ManagedByteBuffer& ManagedByteBuffer::operator=(ManagedByteBuffer&& other) noexcept {
    if (this != &other) {
        Reset();
        ptr_ = other.ptr_;
        size_ = other.size_;
        free_fn_ = std::move(other.free_fn_);
        other.ptr_ = nullptr;
        other.size_ = 0;
    }
    return *this;
}

void ManagedByteBuffer::Reset() {
    if (ptr_ != nullptr) {
        if (free_fn_) {
            free_fn_(ptr_);
        } else {
            std::free(ptr_);
        }
        ptr_ = nullptr;
    }
    size_ = 0;
}

// ============================================================================
// ManagedPcmBuffer
// ============================================================================

ManagedPcmBuffer::ManagedPcmBuffer(std::int16_t* ptr, std::size_t sample_count, FreeFn free_fn)
    : ptr_(ptr), sample_count_(sample_count), free_fn_(std::move(free_fn)) {}

ManagedPcmBuffer::~ManagedPcmBuffer() { Reset(); }

ManagedPcmBuffer::ManagedPcmBuffer(ManagedPcmBuffer&& other) noexcept
    : ptr_(other.ptr_), sample_count_(other.sample_count_), free_fn_(std::move(other.free_fn_)) {
    other.ptr_ = nullptr;
    other.sample_count_ = 0;
}

ManagedPcmBuffer& ManagedPcmBuffer::operator=(ManagedPcmBuffer&& other) noexcept {
    if (this != &other) {
        Reset();
        ptr_ = other.ptr_;
        sample_count_ = other.sample_count_;
        free_fn_ = std::move(other.free_fn_);
        other.ptr_ = nullptr;
        other.sample_count_ = 0;
    }
    return *this;
}

void ManagedPcmBuffer::Reset() {
    if (ptr_ != nullptr) {
        if (free_fn_) {
            free_fn_(ptr_);
        } else {
            std::free(ptr_);
        }
        ptr_ = nullptr;
    }
    sample_count_ = 0;
}

// ============================================================================
// GeminiDownlinkPipeline
// ============================================================================

GeminiDownlinkPipeline::GeminiDownlinkPipeline(PipelineConfig config, ClockMsFn clock_ms,
                                               SleepMsFn sleep_ms, AllocFn alloc_fn,
                                               FreeFn free_fn, FreePoolBytesFn free_pool_bytes_fn)
    : config_(config),
      clock_ms_(clock_ms ? std::move(clock_ms) : ClockMsFn(DefaultClockMs)),
      sleep_ms_(sleep_ms ? std::move(sleep_ms) : SleepMsFn(DefaultSleepMs)),
      alloc_fn_(alloc_fn ? std::move(alloc_fn) : AllocFn(DefaultAlloc)),
      free_fn_(free_fn ? std::move(free_fn) : FreeFn(DefaultFree)),
      free_pool_bytes_fn_(std::move(free_pool_bytes_fn)) {}

GeminiDownlinkPipeline::~GeminiDownlinkPipeline() {
    RequestStop();
    FlushAllAudio();
    ReleaseSessionPool();
}

bool GeminiDownlinkPipeline::InitializeSessionPool() {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_requested_.store(false, std::memory_order_release);
    cancelled_generation_floor_.store(0, std::memory_order_release);
    turn_complete_pending_ = false;
    turn_complete_generation_id_ = 0;
    latest_opened_generation_id_ = 0;
    latest_decoded_generation_id_ = 0;
    stream_failed_ = false;
    stream_failure_reason_.clear();
    stall_started_ms_ = 0;
    prebuffer_released_generation_ = 0;
    prebuffer_waiting_generation_ = 0;
    prebuffer_started_ms_ = 0;
    telemetry_ = PipelineTelemetry{};
    raw_inbox_.clear();
    raw_inbox_bytes_ = 0;
    decoded_queue_.clear();
    decoded_queue_bytes_ = 0;

    // PR5-01 / R2-02: Upfront PSRAM admission headroom check (not a static reservation).
    if (free_pool_bytes_fn_ && config_.min_psram_headroom_bytes > 0) {
        if (free_pool_bytes_fn_() < config_.min_psram_headroom_bytes) {
            ++telemetry_.alloc_failures;
            MarkStreamFailureLocked("Low PSRAM headroom for audio buffers", false, false);
            return false;
        }
    }

    // Verify upfront that the PSRAM allocator can satisfy the largest single frame cleanly.
    const std::size_t probe_bytes =
        std::min<std::size_t>(config_.max_ws_frame_bytes, config_.max_inbox_bytes);
    if (probe_bytes > 0) {
        void* probe = alloc_fn_(probe_bytes);
        if (probe == nullptr) {
            ++telemetry_.alloc_failures;
            MarkStreamFailureLocked("Low PSRAM for audio buffers", false, false);
            return false;
        }
        free_fn_(probe);
    }
    return true;
}

void GeminiDownlinkPipeline::ReleaseSessionPool() {
    std::lock_guard<std::mutex> lock(mutex_);
    raw_inbox_.clear();
    raw_inbox_bytes_ = 0;
    decoded_queue_.clear();
    decoded_queue_bytes_ = 0;
    turn_complete_pending_ = false;
    turn_complete_generation_id_ = 0;
    latest_opened_generation_id_ = 0;
    latest_decoded_generation_id_ = 0;
    prebuffer_released_generation_ = 0;
    prebuffer_waiting_generation_ = 0;
    prebuffer_started_ms_ = 0;
}

void GeminiDownlinkPipeline::RequestStop() {
    stop_requested_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Lock ensures condition variable waiters see stop_requested_ before sleeping.
    }
    inbox_not_empty_cv_.notify_all();
    inbox_not_full_cv_.notify_all();
    decoded_not_full_cv_.notify_all();
    decoded_not_empty_cv_.notify_all();
}

void GeminiDownlinkPipeline::MarkStreamFailureLocked(const std::string& reason, bool is_stall,
                                                     bool is_stream_loss, bool is_sink_failure) {
    if (!stream_failed_) {
        stream_failed_ = true;
        stream_failure_reason_ = reason;
    }
    if (is_stall) {
        ++telemetry_.stalled_failures;
    }
    if (is_stream_loss) {
        ++telemetry_.stream_loss_failures;
    }
    if (is_sink_failure) {
        ++telemetry_.sink_failures;
    }
    decoded_queue_.clear();
    decoded_queue_bytes_ = 0;
    raw_inbox_.clear();
    raw_inbox_bytes_ = 0;
    turn_complete_pending_ = false;
    turn_complete_generation_id_ = 0;
    latest_opened_generation_id_ = 0;
    latest_decoded_generation_id_ = 0;
    prebuffer_released_generation_ = 0;
    prebuffer_waiting_generation_ = 0;
    prebuffer_started_ms_ = 0;
    stop_requested_.store(true, std::memory_order_release);
}

InboxPushResult GeminiDownlinkPipeline::PushRawFrame(const char* data, std::size_t len) {
    if (stop_requested_.load(std::memory_order_acquire)) {
        return InboxPushResult::kStopped;
    }
    if (data == nullptr || len == 0) {
        return InboxPushResult::kEnqueued;
    }

    // C-PR5-03 / R2-05: Record largest observed frame size BEFORE oversize rejection
    // so E4 telemetry reveals true worst-case server frame sizes.
    if (len > config_.max_ws_frame_bytes || len > config_.max_inbox_bytes) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (len > telemetry_.inbox_max_frame_bytes) {
            telemetry_.inbox_max_frame_bytes = len;
        }
        ++telemetry_.inbox_oversized_rejections;
        ++telemetry_.inbox_drops;
        MarkStreamFailureLocked("Audio stream lost (oversized WS frame)", false, true);
        inbox_not_empty_cv_.notify_all();
        decoded_not_full_cv_.notify_all();
        return InboxPushResult::kOversized;
    }

    // Allocate frame buffer outside mutex (explicit PSRAM on CoreS3).
    void* mem = alloc_fn_(len);
    if (mem == nullptr) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (len > telemetry_.inbox_max_frame_bytes) {
            telemetry_.inbox_max_frame_bytes = len;
        }
        ++telemetry_.alloc_failures;
        ++telemetry_.inbox_drops;
        MarkStreamFailureLocked("Audio stream lost (PSRAM OOM)", false, true);
        inbox_not_empty_cv_.notify_all();
        return InboxPushResult::kAllocFailed;
    }
    std::memcpy(mem, data, len);
    ManagedByteBuffer frame(mem, len, free_fn_);

    std::unique_lock<std::mutex> lock(mutex_);
    if (len > telemetry_.inbox_max_frame_bytes) {
        telemetry_.inbox_max_frame_bytes = len;
    }

    const std::uint64_t start_ms = clock_ms_();
    bool counted_wait = false;

    while (!stop_requested_.load(std::memory_order_acquire) && !stream_failed_ &&
           (raw_inbox_.size() >= config_.max_inbox_frames ||
            raw_inbox_bytes_ + len > config_.max_inbox_bytes)) {
        const std::uint64_t elapsed_ms = clock_ms_() - start_ms;
        if (elapsed_ms >= config_.inbox_wait_budget_ms) {
            // R4-02: Receiving frame loss is a stream-integrity failure (may lose control
            // messages such as turnComplete or goAway). Fail cleanly and flush.
            ++telemetry_.inbox_drops;
            telemetry_.inbox_wait_ms += static_cast<std::uint32_t>(elapsed_ms);
            MarkStreamFailureLocked("Audio stream lost", false, true);
            lock.unlock();
            inbox_not_empty_cv_.notify_all();
            decoded_not_full_cv_.notify_all();
            decoded_not_empty_cv_.notify_all();
            return InboxPushResult::kOverflowStreamLost;
        }
        if (!counted_wait) {
            ++telemetry_.inbox_waits;
            counted_wait = true;
        }
        const std::uint32_t remaining =
            static_cast<std::uint32_t>(config_.inbox_wait_budget_ms - elapsed_ms);
        const std::uint32_t slice = std::min(config_.inbox_wait_slice_ms, remaining);
        inbox_not_full_cv_.wait_for(lock, std::chrono::milliseconds(slice));
    }

    if (counted_wait) {
        telemetry_.inbox_wait_ms += static_cast<std::uint32_t>(clock_ms_() - start_ms);
    }
    if (stop_requested_.load(std::memory_order_acquire) || stream_failed_) {
        return InboxPushResult::kStopped;
    }

    raw_inbox_bytes_ += len;
    if (raw_inbox_bytes_ > telemetry_.inbox_peak_bytes) {
        telemetry_.inbox_peak_bytes = raw_inbox_bytes_;
    }
    ++telemetry_.inbox_frames_received;
    raw_inbox_.push_back(std::move(frame));
    lock.unlock();
    inbox_not_empty_cv_.notify_one();
    return InboxPushResult::kEnqueued;
}

bool GeminiDownlinkPipeline::PopRawFrame(ManagedByteBuffer& out_frame, std::uint32_t wait_ms) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (raw_inbox_.empty() && wait_ms > 0 && !stop_requested_.load(std::memory_order_acquire) &&
        !stream_failed_) {
        inbox_not_empty_cv_.wait_for(lock, std::chrono::milliseconds(wait_ms), [this]() {
            return !raw_inbox_.empty() || stop_requested_.load(std::memory_order_acquire) ||
                   stream_failed_;
        });
    }
    if (raw_inbox_.empty() || stop_requested_.load(std::memory_order_acquire) || stream_failed_) {
        return false;
    }
    out_frame = std::move(raw_inbox_.front());
    raw_inbox_.pop_front();
    raw_inbox_bytes_ =
        (raw_inbox_bytes_ >= out_frame.size()) ? (raw_inbox_bytes_ - out_frame.size()) : 0;
    lock.unlock();
    inbox_not_full_cv_.notify_all();
    return true;
}

bool GeminiDownlinkPipeline::PushDecodedFramesWait(std::uint32_t generation_id,
                                                   std::uint32_t sample_rate_hz,
                                                   const std::vector<std::int16_t>& pcm,
                                                   const SinkSubmitFn& drain_sink) {
    if (pcm.empty() || sample_rate_hz == 0) {
        return true;
    }

    // R2-02: Slice one bounded frame (<= 60 ms, <= 120 ms AudioService cap) at a time directly
    // into an explicit PSRAM ManagedPcmBuffer, avoiding any temporary vector-of-vectors peak.
    const std::uint32_t clamped_ms = std::clamp<std::uint32_t>(config_.target_chunk_ms, 10, 120);
    const std::size_t max_samples =
        std::max<std::size_t>(1, (static_cast<std::size_t>(sample_rate_hz) * clamped_ms) / 1000);

    std::size_t offset = 0;
    while (offset < pcm.size()) {
        const std::size_t take_samples = std::min(max_samples, pcm.size() - offset);
        const std::size_t chunk_bytes = take_samples * sizeof(std::int16_t);

        {
            std::unique_lock<std::mutex> lock(mutex_);

            // C3-02: Wait (do NOT drop) when decoded buffer is full so backpressure propagates
            // naturally to raw inbox -> OnData 500 ms wait -> TCP flow control.
            while (!stop_requested_.load(std::memory_order_acquire) && !stream_failed_ &&
                   !IsGenerationCancelled(generation_id) &&
                   decoded_queue_bytes_ + chunk_bytes > config_.max_decoded_bytes) {
                if (drain_sink) {
                    const std::size_t before_bytes = decoded_queue_bytes_;
                    lock.unlock();
                    if (!DrainDecodedToSink(drain_sink, false)) {
                        return false;
                    }
                    lock.lock();
                    if (!stop_requested_.load(std::memory_order_acquire) && !stream_failed_ &&
                        decoded_queue_bytes_ >= before_bytes) {
                        lock.unlock();
                        sleep_ms_(config_.decoded_wait_slice_ms);
                        lock.lock();
                    }
                } else {
                    decoded_not_full_cv_.wait_for(
                        lock, std::chrono::milliseconds(config_.decoded_wait_slice_ms));
                }
            }

            if (stop_requested_.load(std::memory_order_acquire) || stream_failed_ ||
                IsGenerationCancelled(generation_id)) {
                return false;
            }
        }

        // PR5-01 / R2-02: Explicitly allocate decoded PCM chunk via PSRAM allocator outside lock.
        void* mem = alloc_fn_(chunk_bytes);
        if (mem == nullptr) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++telemetry_.alloc_failures;
            MarkStreamFailureLocked("Audio stream lost (PSRAM OOM)", false, true);
            inbox_not_full_cv_.notify_all();
            inbox_not_empty_cv_.notify_all();
            decoded_not_full_cv_.notify_all();
            decoded_not_empty_cv_.notify_all();
            return false;
        }
        std::memcpy(mem, pcm.data() + offset, chunk_bytes);
        ManagedPcmBuffer chunk_buf(static_cast<std::int16_t*>(mem), take_samples, free_fn_);

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_requested_.load(std::memory_order_acquire) || stream_failed_ ||
                IsGenerationCancelled(generation_id)) {
                return false;  // chunk_buf RAII releases cleanly via free_fn_.
            }

            DecodedPcmFrame frame;
            frame.generation_id = generation_id;
            frame.sample_rate_hz = sample_rate_hz;
            frame.pcm = std::move(chunk_buf);
            if (generation_id > latest_decoded_generation_id_) {
                latest_decoded_generation_id_ = generation_id;
            }
            decoded_queue_bytes_ += chunk_bytes;
            if (decoded_queue_bytes_ > telemetry_.decoded_peak_bytes) {
                telemetry_.decoded_peak_bytes = decoded_queue_bytes_;
            }
            decoded_queue_.push_back(std::move(frame));
        }
        decoded_not_empty_cv_.notify_one();
        offset += take_samples;
    }
    return true;
}

bool GeminiDownlinkPipeline::ShouldHoldForPrebufferLocked(std::uint32_t front_gen) {
    if (config_.prebuffer_frames <= 1 || front_gen == 0 ||
        front_gen == prebuffer_released_generation_) {
        return false;
    }

    const std::uint64_t now_ms = clock_ms_();
    if (prebuffer_waiting_generation_ != front_gen) {
        prebuffer_waiting_generation_ = front_gen;
        prebuffer_started_ms_ = now_ms;
    }

    std::uint32_t gen_frames = 0;
    bool has_newer_gen = false;
    for (const auto& f : decoded_queue_) {
        if (f.generation_id == front_gen) {
            ++gen_frames;
        } else if (f.generation_id > front_gen) {
            has_newer_gen = true;
            break;
        }
    }

    const auto& front = decoded_queue_.front();
    const std::uint32_t clamped_ms = std::clamp<std::uint32_t>(config_.target_chunk_ms, 10, 120);
    const std::size_t target_chunk_bytes =
        std::max<std::size_t>(sizeof(std::int16_t),
                              ((static_cast<std::size_t>(front.sample_rate_hz) * clamped_ms) / 1000) *
                                  sizeof(std::int16_t));
    const std::size_t probe_bytes = std::max(front.pcm.byte_size(), target_chunk_bytes);
    const bool near_capacity = (decoded_queue_bytes_ + probe_bytes > config_.max_decoded_bytes);
    const bool timed_out =
        (config_.prebuffer_max_wait_ms > 0 && now_ms >= prebuffer_started_ms_ &&
         (now_ms - prebuffer_started_ms_) >= config_.prebuffer_max_wait_ms);
    // PR7-01: Only a turnComplete belonging specifically to front_gen may release its prebuffer.
    const bool gen_turn_complete =
        turn_complete_pending_ && (turn_complete_generation_id_ == front_gen);

    const bool ready = (gen_frames >= config_.prebuffer_frames) || gen_turn_complete ||
                       has_newer_gen || near_capacity || timed_out;
    if (!ready) {
        return true;
    }

    prebuffer_released_generation_ = front_gen;
    prebuffer_waiting_generation_ = 0;
    prebuffer_started_ms_ = 0;
    ++telemetry_.prebuffer_releases;
    if (timed_out && gen_frames < config_.prebuffer_frames && !gen_turn_complete &&
        !has_newer_gen && !near_capacity) {
        ++telemetry_.prebuffer_timeout_releases;
    }
    return false;
}

bool GeminiDownlinkPipeline::DrainDecodedToSink(const SinkSubmitFn& submit_fn, bool drain_all) {
    while (!stop_requested_.load(std::memory_order_acquire)) {
        DecodedPcmFrame front;
        bool holding_prebuffer = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stream_failed_) {
                return false;
            }
            // Skip any frames already superseded by cancellation floor.
            const std::uint32_t floor_id =
                cancelled_generation_floor_.load(std::memory_order_acquire);
            while (!decoded_queue_.empty() && decoded_queue_.front().generation_id <= floor_id) {
                const std::size_t drop_bytes = decoded_queue_.front().pcm.byte_size();
                decoded_queue_bytes_ =
                    decoded_queue_bytes_ >= drop_bytes ? decoded_queue_bytes_ - drop_bytes : 0;
                decoded_queue_.pop_front();
                ++telemetry_.cancelled_frames_dropped;
                decoded_not_full_cv_.notify_all();
            }
            if (decoded_queue_.empty()) {
                stall_started_ms_ = 0;
                return true;
            }
            // PR #7: Hold turn start briefly to build a jitter cushion before handing to
            // AudioService (releases immediately on threshold, turnComplete, capacity, or timeout).
            if (ShouldHoldForPrebufferLocked(decoded_queue_.front().generation_id)) {
                stall_started_ms_ = 0;
                if (!drain_all) {
                    return true;
                }
                holding_prebuffer = true;
            } else {
                front = std::move(decoded_queue_.front());
                const std::size_t front_bytes = front.pcm.byte_size();
                decoded_queue_bytes_ =
                    decoded_queue_bytes_ >= front_bytes ? decoded_queue_bytes_ - front_bytes : 0;
                decoded_queue_.pop_front();
            }
        }
        if (holding_prebuffer) {
            sleep_ms_(config_.decoded_wait_slice_ms);
            continue;
        }

        // PR5-02 / C-PR5-02: Re-check cancellation floor immediately before invoking sink.
        if (IsGenerationCancelled(front.generation_id)) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++telemetry_.cancelled_frames_dropped;
            stall_started_ms_ = 0;
            decoded_not_full_cv_.notify_all();
            if (!drain_all) {
                return true;
            }
            continue;
        }

        const std::size_t front_bytes = front.pcm.byte_size();
        const auto res = submit_fn(front);

        if (res == SinkWriteResult::kAccepted) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++telemetry_.frames_split_submitted;
            stall_started_ms_ = 0;
            decoded_not_full_cv_.notify_all();
            if (!drain_all) {
                return true;
            }
            continue;
        }

        if (res == SinkWriteResult::kDroppedCancelled) {
            // Claude §2.1: AudioService rejected stale turn after concurrent abort; quiet drop.
            std::lock_guard<std::mutex> lock(mutex_);
            ++telemetry_.cancelled_frames_dropped;
            stall_started_ms_ = 0;
            decoded_not_full_cv_.notify_all();
            if (!drain_all) {
                return true;
            }
            continue;
        }

        if (res == SinkWriteResult::kWouldBlock) {
            // Re-insert at front only if generation is still valid; otherwise discard.
            bool stalled = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                ++telemetry_.sink_would_block_retries;
                if (!IsGenerationCancelled(front.generation_id) &&
                    !stop_requested_.load(std::memory_order_acquire) && !stream_failed_) {
                    decoded_queue_.push_front(std::move(front));
                    decoded_queue_bytes_ += front_bytes;
                    const std::uint64_t now_ms = clock_ms_();
                    if (stall_started_ms_ == 0) {
                        stall_started_ms_ = now_ms;
                    } else if (now_ms >= stall_started_ms_ &&
                               (now_ms - stall_started_ms_) >= config_.playback_stall_timeout_ms) {
                        // C3-02 / R3-02: Speaker consumer stalled > 2 s with queued frames.
                        MarkStreamFailureLocked("Audio playback stalled", true, false);
                        stalled = true;
                    }
                } else {
                    ++telemetry_.cancelled_frames_dropped;
                    stall_started_ms_ = 0;
                    decoded_not_full_cv_.notify_all();
                }
            }
            if (stalled) {
                inbox_not_full_cv_.notify_all();
                inbox_not_empty_cv_.notify_all();
                decoded_not_full_cv_.notify_all();
                return false;
            }
            if (!drain_all) {
                return true;
            }
            sleep_ms_(config_.sink_retry_slice_ms);
            continue;
        }

        // PR5-03 / C-PR5-01 / R2-04: Unexpected kClosed or kError must fail the session cleanly.
        if (res == SinkWriteResult::kClosed) {
            if (!stop_requested_.load(std::memory_order_acquire)) {
                std::lock_guard<std::mutex> lock(mutex_);
                MarkStreamFailureLocked("Audio playback route closed", false, false, true);
            }
            inbox_not_full_cv_.notify_all();
            inbox_not_empty_cv_.notify_all();
            decoded_not_full_cv_.notify_all();
            return false;
        }

        // SinkWriteResult::kError (e.g., unsupported format).
        {
            std::lock_guard<std::mutex> lock(mutex_);
            MarkStreamFailureLocked("Audio playback sink error", false, false, true);
        }
        inbox_not_full_cv_.notify_all();
        inbox_not_empty_cv_.notify_all();
        decoded_not_full_cv_.notify_all();
        return false;
    }
    return false;
}

void GeminiDownlinkPipeline::FlushGeneration(std::uint32_t cancelled_generation_id) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cancelled_generation_id > cancelled_generation_floor_.load(std::memory_order_acquire)) {
            cancelled_generation_floor_.store(cancelled_generation_id, std::memory_order_release);
        }
        auto it = decoded_queue_.begin();
        while (it != decoded_queue_.end()) {
            if (it->generation_id <= cancelled_generation_id) {
                const std::size_t b = it->pcm.byte_size();
                decoded_queue_bytes_ = decoded_queue_bytes_ >= b ? decoded_queue_bytes_ - b : 0;
                it = decoded_queue_.erase(it);
                ++telemetry_.cancelled_frames_dropped;
            } else {
                ++it;
            }
        }
        // PR7-01: Invalidate completion state for cancelled generations without clearing
        // a newer generation's completion state.
        if (turn_complete_pending_ && turn_complete_generation_id_ <= cancelled_generation_id) {
            turn_complete_pending_ = false;
            turn_complete_generation_id_ = 0;
        }
        if (prebuffer_waiting_generation_ <= cancelled_generation_id) {
            prebuffer_waiting_generation_ = 0;
            prebuffer_started_ms_ = 0;
        }
        if (prebuffer_released_generation_ <= cancelled_generation_id) {
            prebuffer_released_generation_ = 0;
        }
        if (decoded_queue_.empty()) {
            stall_started_ms_ = 0;
        }
    }
    decoded_not_full_cv_.notify_all();
}

void GeminiDownlinkPipeline::FlushAllAudio() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        decoded_queue_.clear();
        decoded_queue_bytes_ = 0;
        turn_complete_pending_ = false;
        turn_complete_generation_id_ = 0;
        latest_opened_generation_id_ = 0;
        latest_decoded_generation_id_ = 0;
        stall_started_ms_ = 0;
        prebuffer_released_generation_ = 0;
        prebuffer_waiting_generation_ = 0;
        prebuffer_started_ms_ = 0;
    }
    decoded_not_full_cv_.notify_all();
}

bool GeminiDownlinkPipeline::MarkGenerationOpened(std::uint32_t generation_id,
                                                  std::uint32_t* out_prev_opened) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (out_prev_opened != nullptr) {
        *out_prev_opened = latest_opened_generation_id_;
    }
    if (generation_id == 0 || IsGenerationCancelled(generation_id)) {
        return false;
    }
    if (generation_id > latest_opened_generation_id_) {
        latest_opened_generation_id_ = generation_id;
        return true;
    }
    return false;
}

bool GeminiDownlinkPipeline::RollbackOpenedGeneration(std::uint32_t generation_id,
                                                      std::uint32_t prev_opened_generation_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (generation_id == 0 || latest_opened_generation_id_ != generation_id ||
        latest_decoded_generation_id_ >= generation_id ||
        (turn_complete_pending_ && turn_complete_generation_id_ >= generation_id)) {
        return false;
    }
    latest_opened_generation_id_ = prev_opened_generation_id;
    return true;
}

std::uint32_t GeminiDownlinkPipeline::LatestOpenedGenerationId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_opened_generation_id_;
}

void GeminiDownlinkPipeline::SetTurnCompletePending(bool pending, std::uint32_t generation_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!pending) {
        turn_complete_pending_ = false;
        turn_complete_generation_id_ = 0;
        return;
    }
    // PR7-01: Ignore stale completions for cancelled or older generations.
    if (generation_id != 0 && IsGenerationCancelled(generation_id)) {
        return;
    }
    if (turn_complete_pending_ && generation_id < turn_complete_generation_id_) {
        return;
    }
    turn_complete_pending_ = true;
    turn_complete_generation_id_ = generation_id;
}

bool GeminiDownlinkPipeline::IsTurnCompletePending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return turn_complete_pending_;
}

std::uint32_t GeminiDownlinkPipeline::TurnCompleteGenerationId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return turn_complete_generation_id_;
}

bool GeminiDownlinkPipeline::IsReplyPlaybackFinished(bool audio_service_playback_idle) const {
    std::lock_guard<std::mutex> lock(mutex_);
    // C3-01 / PR7-01 / PR7-R2-01: Require pending completion to cover BOTH the latest opened
    // generation (even before its first audio chunk arrives) and the latest decoded generation.
    const std::uint32_t required_gen =
        std::max(latest_opened_generation_id_, latest_decoded_generation_id_);
    return turn_complete_pending_ && (turn_complete_generation_id_ >= required_gen) &&
           raw_inbox_.empty() && decoded_queue_.empty() && audio_service_playback_idle;
}

bool GeminiDownlinkPipeline::ConsumeReplyPlaybackFinished(
    bool audio_service_playback_idle, std::uint32_t* out_consumed_generation_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint32_t required_gen =
        std::max(latest_opened_generation_id_, latest_decoded_generation_id_);
    if (!turn_complete_pending_ || (turn_complete_generation_id_ < required_gen) ||
        !raw_inbox_.empty() || !decoded_queue_.empty() || !audio_service_playback_idle) {
        return false;
    }
    if (out_consumed_generation_id != nullptr) {
        *out_consumed_generation_id = turn_complete_generation_id_;
    }
    turn_complete_pending_ = false;
    turn_complete_generation_id_ = 0;
    return true;
}

bool GeminiDownlinkPipeline::HasStreamFailure() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stream_failed_;
}

std::string GeminiDownlinkPipeline::StreamFailureReason() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stream_failure_reason_;
}

bool GeminiDownlinkPipeline::IsInboxEmpty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return raw_inbox_.empty();
}

bool GeminiDownlinkPipeline::IsDecodedBufferEmpty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return decoded_queue_.empty();
}

std::size_t GeminiDownlinkPipeline::DecodedBufferFreeBytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return decoded_queue_bytes_ < config_.max_decoded_bytes
               ? (config_.max_decoded_bytes - decoded_queue_bytes_)
               : 0;
}

PipelineTelemetry GeminiDownlinkPipeline::Telemetry() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return telemetry_;
}

bool TryConsumeReplyPlaybackFinished(
    GeminiDownlinkPipeline& pipe, std::mutex& tracker_mutex, bool audio_service_playback_idle,
    const std::function<void(std::uint32_t)>& on_finished_locked,
    std::uint32_t* out_consumed_generation_id) {
    std::lock_guard<std::mutex> lock(tracker_mutex);
    std::uint32_t consumed_gen = 0;
    if (!pipe.ConsumeReplyPlaybackFinished(audio_service_playback_idle, &consumed_gen)) {
        return false;
    }
    if (out_consumed_generation_id != nullptr) {
        *out_consumed_generation_id = consumed_gen;
    }
    if (on_finished_locked) {
        on_finished_locked(consumed_gen);
    }
    return true;
}

bool SendClientTextTurnSynchronized(
    GeminiTurnCancellationTracker& tracker, GeminiDownlinkPipeline* pipe, std::mutex& tracker_mutex,
    const std::function<bool()>& is_connected_fn,
    const std::function<bool(std::uint32_t)>& send_fn,
    std::uint32_t* out_generation_id) {
    if (!is_connected_fn || !send_fn || !is_connected_fn()) {
        return false;
    }

    ClientGenerationRollback rollback;
    std::uint32_t gen_id = 0;
    std::uint32_t prev_opened = 0;
    bool pipe_advanced = false;
    {
        std::lock_guard<std::mutex> lock(tracker_mutex);
        gen_id = tracker.BeginClientGeneration(&rollback);
        if (pipe != nullptr) {
            pipe_advanced = pipe->MarkGenerationOpened(gen_id, &prev_opened);
        }
    }

    if (!send_fn(gen_id)) {
        std::lock_guard<std::mutex> lock(tracker_mutex);
        tracker.RollbackClientGeneration(rollback);
        if (pipe != nullptr && pipe_advanced) {
            pipe->RollbackOpenedGeneration(gen_id, prev_opened);
        }
        return false;
    }

    if (out_generation_id != nullptr) {
        *out_generation_id = gen_id;
    }
    return true;
}

}  // namespace qubito::ai

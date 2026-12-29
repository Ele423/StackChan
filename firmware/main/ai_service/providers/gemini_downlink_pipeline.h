#pragma once

#include "gemini_live_protocol.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace qubito::ai {

// Itemized provider-owned memory budget (R4-04 / PR5-01 / R2-02):
//   Raw WS inbox:          524,288 B (512 KiB, max 16 frames, max 64 KiB/frame, explicit MALLOC_CAP_SPIRAM)
//   Decoded 24 kHz PCM16:  576,000 B (12 s = 200 x 60 ms frames x 2,880 B, explicit MALLOC_CAP_SPIRAM)
//   Provider-owned total: 1,100,288 B (~1.05 MiB explicitly in PSRAM)
//   Transient handoff:       2,880 B (1 x 60 ms std::vector<int16_t> passed to AudioService;
//                                     placed in PSRAM via CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512)
//   Existing AudioService:  46,080 B (16 x 60 ms frames = 0.96 s; PSRAM via sdkconfig threshold)
//   Combined audio path:  1,146,368 B (~1.09 MiB)
//   Admission headroom:   1,572,864 B (1,536 KiB free PSRAM required at session start; headroom
//                                     check only, NOT a static reservation)
// Internal-heap overhead (std::deque control blocks <= 512 B, transient JSON/base64 decode strings,
// and WebSocket/TLS buffers) is outside PSRAM and tracked via CoreS3 live heap_int/min telemetry.
constexpr std::size_t kMaxWsFrameBytes = 64 * 1024;
constexpr std::size_t kMaxInboxFrames = 16;
constexpr std::size_t kMaxInboxBytes = 512 * 1024;
constexpr std::size_t kDecodedBufferMaxBytes = 576000;
constexpr std::size_t kMinSessionPsramHeadroomBytes = 1536 * 1024;
constexpr std::uint32_t kTargetPlaybackChunkMs = 60;
constexpr std::uint32_t kInboxWaitBudgetMs = 500;
constexpr std::uint32_t kInboxWaitSliceMs = 10;
constexpr std::uint32_t kDecodedWaitSliceMs = 10;
constexpr std::uint32_t kSinkRetrySliceMs = 15;
constexpr std::uint32_t kPlaybackStallTimeoutMs = 2000;
constexpr std::uint64_t kCancellationSuppressTimeoutMs = 5000;
// PR #7: Turn-start jitter prebuffer (4 x 60 ms = 240 ms) and max hold cap (300 ms).
constexpr std::uint32_t kDefaultPlaybackPrebufferFrames = 4;
constexpr std::uint32_t kDefaultPrebufferMaxWaitMs = 300;
// PR #7: Grace period after entering Listening before a tap can stop the new session.
constexpr std::uint32_t kListeningStopGraceMs = 1200;

enum class GenerationState : std::uint8_t {
    kIdle = 0,
    kOpen = 1,
    kSuppressingCancelled = 2,
};

enum class TerminalEventKind : std::uint8_t {
    kGenerationComplete = 0,
    kTurnComplete = 1,
    kInterrupted = 2,
};

struct AbortDecision {
    bool cancel_local_playback = false;
    bool armed_suppression = false;
    std::uint32_t cancelled_generation_id = 0;
};

struct TerminalDecision {
    bool cancel_local_playback = false;
    bool closed_active_generation = false;
    bool ignored_stale = false;
    std::uint32_t generation_id = 0;
};

// Generation-aware cancellation state machine (R2-03 / Claude §3.1 / R3-01 / C3-05 / R4-01 / PR5-05).
// Pure C++17 (host-testable) tracker that:
//   - Opens voice generations on first serverContent.modelTurn (even without audio chunks; never on
//     inputTranscription).
//   - Allows explicit client-allocated generations before sending text turns (BeginClientGeneration).
//   - Arms suppression on local abort ONLY while a generation is currently open, preventing
//     a late user tap (after generationComplete/turnComplete) from swallowing the next reply.
//   - Rejects stale terminal events belonging to older generation IDs.
//   - Recovers via a bounded 5 s timeout if a terminal event is never received (C3-05).
//   - Shares the same session-scoped monotonic generation namespace (1, 2, 3, ...) as AudioService's
//     external turn_id (reset to 0 when ReleaseExternalAudioRoute runs).
struct ClientGenerationRollback {
    std::uint32_t generation_id = 0;
    std::uint32_t prev_active_generation_id = 0;
    GenerationState prev_state = GenerationState::kIdle;
    std::uint64_t prev_suppress_started_ms = 0;
};

class GeminiTurnCancellationTracker {
public:
    explicit GeminiTurnCancellationTracker(
        std::uint64_t suppress_timeout_ms = kCancellationSuppressTimeoutMs);

    void Reset();

    // Allocates a monotonic generation ID before sending an explicit client turn (R4-01).
    // Optionally captures a rollback token in case transport send fails (PR7-R3-02).
    std::uint32_t BeginClientGeneration(ClientGenerationRollback* out_rollback = nullptr);

    // Rolls back an unconfirmed client generation if Send() failed and no newer transition
    // superseded it (generation IDs remain monotonic).
    bool RollbackClientGeneration(const ClientGenerationRollback& rollback);

    // Called on incoming serverContent.modelTurn (R4-01 / Claude R4 / PR5-05).
    // Returns true if audio for this modelTurn should be accepted; false if suppressed.
    bool OnServerModelTurn(std::uint64_t now_ms, std::uint32_t& out_generation_id);

    // Called when the user triggers local touch/button abort.
    AbortDecision OnLocalAbort(std::uint64_t now_ms);

    // Called on generationComplete, turnComplete, or interrupted.
    // If event_generation_id != 0 and older than active_generation_id_, ignores as stale.
    TerminalDecision OnServerTerminalEvent(TerminalEventKind kind,
                                           std::uint32_t event_generation_id = 0);

    GenerationState state() const { return state_; }
    std::uint32_t active_generation_id() const { return active_generation_id_; }
    std::uint32_t cancelled_generation_id() const { return cancelled_generation_id_; }

private:
    std::uint32_t AllocateGenerationId();

    std::uint64_t suppress_timeout_ms_;
    std::uint32_t next_generation_id_ = 1;
    std::uint32_t active_generation_id_ = 0;
    std::uint32_t cancelled_generation_id_ = 0;
    GenerationState state_ = GenerationState::kIdle;
    std::uint64_t suppress_started_ms_ = 0;
};

// Fail-closed task lifecycle gate (PR5-04 / R2-03 / Claude §2.3).
// Tracks session + downlink task liveness and latches shutdown_faulted_ if a join times out,
// refusing restarts and preventing premature destruction while any task may still access state.
class SessionLifecycleGate {
public:
    bool TryBeginSession();
    void MarkDownlinkStarted();
    void MarkDownlinkExited();
    void MarkSessionExited();

    // PR5-R3-01 / Claude §3.6: Execute external exit publication (e.g., xEventGroupSetBits)
    // strictly BEFORE marking the task exited under mutex_ so no waiter can destroy the
    // event group or provider object while publication is still running.
    void PublishAndMarkDownlinkExited(const std::function<void()>& publish_fn = nullptr);
    void PublishAndMarkSessionExited(const std::function<void()>& publish_fn = nullptr);

    // Non-latching wait used by startListening() to let a normal prior shutdown finish
    // without falsely latching shutdown_faulted_ on a brief busy timeout (Claude §3.6).
    bool WaitForIdle(std::uint32_t timeout_ms);

    // Waits up to timeout_ms for downlink task exit. On timeout, latches shutdown_faulted_.
    bool WaitForDownlinkExit(std::uint32_t timeout_ms);

    // Waits up to timeout_ms for both session and downlink tasks to exit.
    bool WaitForAllExited(std::uint32_t timeout_ms);

    // Fail-closed destructor wait: blocks until both tasks have definitively exited.
    void WaitUntilAllExited(std::uint32_t poll_slice_ms = 50);

    // Explicitly latches shutdown_faulted_ fail-closed when a task cannot be safely reaped.
    void LatchShutdownFault();

    bool IsShutdownFaulted() const;
    bool IsAnyTaskActive() const;
    bool CanStartNewSession() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool session_active_ = false;
    bool downlink_active_ = false;
    bool shutdown_faulted_ = false;
};

// Point-in-time internal SRAM and external PSRAM heap metrics captured at
// initialization, task-creation, TLS, and session telemetry checkpoints (PR #6).
struct MemoryDiagnostics {
    std::size_t free_internal = 0;
    std::size_t min_free_internal = 0;
    std::size_t largest_internal = 0;
    std::size_t free_psram = 0;
    std::size_t largest_psram = 0;
};

enum class TaskCreateFailureKind : std::uint8_t {
    kPsramStackExhausted = 0,
    kInternalStackExhausted = 1,
    kInternalTcbExhausted = 2,
    kUnknownOrFragmentation = 3,
};

// Classifies a failed FreeRTOS task creation against observed heap headroom so
// hardware logs confirm stack vs TCB allocation failures rather than assuming from free totals.
TaskCreateFailureKind ClassifyTaskCreateFailure(std::size_t requested_stack_bytes,
                                                std::size_t tcb_internal_bytes,
                                                bool stack_in_psram,
                                                const MemoryDiagnostics& mem);

const char* TaskCreateFailureKindName(TaskCreateFailureKind kind);

// Waits until a peer xTaskCreatePinnedToCoreWithCaps() task enters suspended state
// (after its exit publication completes) before invoking delete_with_caps_fn().
// Uses whole-tick polling (default 10 ms so pdMS_TO_TICKS(10) >= 1 at 100 Hz) and optional
// wall-clock deadline tracking (Claude §3.1) so brief yields never prematurely exhaust max_wait_ms.
// Returns true if cleanly reaped; false on timeout (caller must latch shutdown_faulted_
// fail-closed and MUST NOT delete a task that has not reached suspended state).
bool WaitAndReapSuspendedCapsTask(const std::function<bool()>& is_suspended_fn,
                                  const std::function<void()>& delete_with_caps_fn,
                                  const std::function<void(std::uint32_t)>& sleep_ms_fn,
                                  std::uint32_t max_wait_ms = 200,
                                  std::uint32_t poll_ms = 10,
                                  const std::function<std::uint64_t()>& clock_ms_fn = nullptr);

// PR #7: Deterministic touch-to-wake decision helper (host-testable).
// Prevents retry taps during the 3–4 s cold TLS/setupComplete handshake or immediately after
// entering Listening from silently cancelling a brand-new Gemini session.
enum class ToggleChatPhase : std::uint8_t {
    kIdle = 0,
    kConnecting = 1,
    kListening = 2,
    kSpeaking = 3,
};

enum class ToggleChatDecision : std::uint8_t {
    kStartSession = 0,
    kIgnoreWhileConnecting = 1,
    kAbortSpeaking = 2,
    kIgnoreDuringListeningGrace = 3,
    kStopSession = 4,
};

ToggleChatDecision EvaluateToggleChatAction(bool session_running, ToggleChatPhase phase,
                                            std::uint64_t now_ms,
                                            std::uint64_t listening_started_ms,
                                            std::uint32_t listening_grace_ms = kListeningStopGraceMs);

// PR #7: Explicit session-end phase and disconnect cause classification (inspired by Backup A
// phase/reason diagnostics; host-testable). Distinguishes intentional user stop from unexpected
// server disconnect, goAway, Wi-Fi loss, or stream/downlink failure so UI never drops silently.
struct SessionEndInput {
    bool user_stop_requested = false;
    bool wifi_connected = true;
    bool setup_completed = false;
    bool capture_start_failed = false;
    bool ws_disconnected = false;
    bool go_away = false;
    bool stream_failure = false;
    bool downlink_exited_unexpectedly = false;
    bool alert_already_shown = false;
};

struct SessionEndClassification {
    const char* phase = "pre-setup";
    const char* cause = "normal";
    const char* user_notice = nullptr;  // Non-null only when an idle notice should be shown.
};

SessionEndClassification ClassifySessionEndReason(const SessionEndInput& input);

// Splits a PCM16 mono chunk into sub-frames of at most max_chunk_ms (default 60 ms,
// always <= AudioService's 120 ms hard cap). Helper retained for unit testing;
// GeminiDownlinkPipeline::PushDecodedFramesWait slices one frame at a time without
// allocating a temporary vector-of-vectors (R2-02).
std::vector<std::vector<std::int16_t>> SplitPcm16Frames(
    const std::vector<std::int16_t>& pcm, std::uint32_t sample_rate_hz,
    std::uint32_t max_chunk_ms = kTargetPlaybackChunkMs);

enum class InboxPushResult : std::uint8_t {
    kEnqueued = 0,
    kStopped = 1,
    kOversized = 2,
    kAllocFailed = 3,
    kOverflowStreamLost = 4,
};

enum class SinkWriteResult : std::uint8_t {
    kAccepted = 0,
    kWouldBlock = 1,
    kClosed = 2,
    kError = 3,
    kDroppedCancelled = 4,
};

// Custom byte buffer backed by an injectable allocator (PSRAM on ESP32-S3, malloc on host).
class ManagedByteBuffer {
public:
    using AllocFn = std::function<void*(std::size_t)>;
    using FreeFn = std::function<void(void*)>;

    ManagedByteBuffer() = default;
    ManagedByteBuffer(void* ptr, std::size_t size, FreeFn free_fn);
    ~ManagedByteBuffer();

    ManagedByteBuffer(const ManagedByteBuffer&) = delete;
    ManagedByteBuffer& operator=(const ManagedByteBuffer&) = delete;
    ManagedByteBuffer(ManagedByteBuffer&& other) noexcept;
    ManagedByteBuffer& operator=(ManagedByteBuffer&& other) noexcept;

    const char* data() const { return static_cast<const char*>(ptr_); }
    std::size_t size() const { return size_; }
    bool empty() const { return ptr_ == nullptr || size_ == 0; }

private:
    void Reset();

    void* ptr_ = nullptr;
    std::size_t size_ = 0;
    FreeFn free_fn_;
};

// Custom PCM16 buffer backed by an injectable allocator (PSRAM on ESP32-S3, malloc on host)
// so decoded playback queues have explicit PSRAM placement and deterministic OOM handling (PR5-01).
class ManagedPcmBuffer {
public:
    using FreeFn = ManagedByteBuffer::FreeFn;

    ManagedPcmBuffer() = default;
    ManagedPcmBuffer(std::int16_t* ptr, std::size_t sample_count, FreeFn free_fn);
    ~ManagedPcmBuffer();

    ManagedPcmBuffer(const ManagedPcmBuffer&) = delete;
    ManagedPcmBuffer& operator=(const ManagedPcmBuffer&) = delete;
    ManagedPcmBuffer(ManagedPcmBuffer&& other) noexcept;
    ManagedPcmBuffer& operator=(ManagedPcmBuffer&& other) noexcept;

    const std::int16_t* data() const { return ptr_; }
    std::int16_t* data() { return ptr_; }
    std::size_t sample_count() const { return sample_count_; }
    std::size_t byte_size() const { return sample_count_ * sizeof(std::int16_t); }
    bool empty() const { return ptr_ == nullptr || sample_count_ == 0; }

private:
    void Reset();

    std::int16_t* ptr_ = nullptr;
    std::size_t sample_count_ = 0;
    FreeFn free_fn_;
};

struct DecodedPcmFrame {
    std::uint32_t generation_id = 0;
    std::uint32_t sample_rate_hz = 24000;
    ManagedPcmBuffer pcm;
};

struct PipelineTelemetry {
    std::uint32_t inbox_frames_received = 0;
    std::uint32_t inbox_waits = 0;
    std::uint32_t inbox_wait_ms = 0;
    std::uint32_t inbox_drops = 0;
    std::uint32_t inbox_oversized_rejections = 0;
    std::size_t inbox_peak_bytes = 0;
    std::size_t inbox_max_frame_bytes = 0;
    std::size_t decoded_peak_bytes = 0;
    std::uint32_t frames_split_submitted = 0;
    std::uint32_t cancelled_frames_dropped = 0;
    std::uint32_t sink_would_block_retries = 0;
    std::uint32_t stalled_failures = 0;
    std::uint32_t alloc_failures = 0;
    std::uint32_t stream_loss_failures = 0;
    std::uint32_t sink_failures = 0;
    std::uint32_t prebuffer_releases = 0;
    std::uint32_t prebuffer_timeout_releases = 0;
};

struct PipelineConfig {
    std::size_t max_ws_frame_bytes = kMaxWsFrameBytes;
    std::size_t max_inbox_frames = kMaxInboxFrames;
    std::size_t max_inbox_bytes = kMaxInboxBytes;
    std::size_t max_decoded_bytes = kDecodedBufferMaxBytes;
    std::size_t min_psram_headroom_bytes = kMinSessionPsramHeadroomBytes;
    std::uint32_t target_chunk_ms = kTargetPlaybackChunkMs;
    std::uint32_t inbox_wait_budget_ms = kInboxWaitBudgetMs;
    std::uint32_t inbox_wait_slice_ms = kInboxWaitSliceMs;
    std::uint32_t decoded_wait_slice_ms = kDecodedWaitSliceMs;
    std::uint32_t sink_retry_slice_ms = kSinkRetrySliceMs;
    std::uint32_t playback_stall_timeout_ms = kPlaybackStallTimeoutMs;
    std::uint64_t suppress_timeout_ms = kCancellationSuppressTimeoutMs;
    // PR #7: Optional turn-start jitter prebuffer (0 disables; GeminiLiveProvider uses 4 = 240 ms).
    std::uint32_t prebuffer_frames = 0;
    std::uint32_t prebuffer_max_wait_ms = kDefaultPrebufferMaxWaitMs;
};

// Bounded PSRAM-backed downlink queue + backpressure coordinator (F3 / R2-01 / C3-01 / C3-02 / R4-02).
// Separates OnData (4 KB stack) from JSON/base64 decoding and AudioService submission.
class GeminiDownlinkPipeline {
public:
    using ClockMsFn = std::function<std::uint64_t()>;
    using SleepMsFn = std::function<void(std::uint32_t)>;
    using AllocFn = ManagedByteBuffer::AllocFn;
    using FreeFn = ManagedByteBuffer::FreeFn;
    using FreePoolBytesFn = std::function<std::size_t()>;
    using SinkSubmitFn = std::function<SinkWriteResult(DecodedPcmFrame& frame)>;

    explicit GeminiDownlinkPipeline(PipelineConfig config = {},
                                    ClockMsFn clock_ms = nullptr,
                                    SleepMsFn sleep_ms = nullptr,
                                    AllocFn alloc_fn = nullptr,
                                    FreeFn free_fn = nullptr,
                                    FreePoolBytesFn free_pool_bytes_fn = nullptr);
    ~GeminiDownlinkPipeline();

    // Upfront PSRAM admission headroom check + single-frame probe (PR5-01 / R2-02 / C3-03).
    // This is an admission check (not a static reservation); fails cleanly if headroom or
    // probe allocation fails.
    bool InitializeSessionPool();
    void ReleaseSessionPool();

    // Signals stop so all bounded waits (OnData inbox wait, decoded buffer wait, sink retry)
    // exit immediately without deadlocking EspSsl::Disconnect() (Claude §3.3).
    void RequestStop();
    bool IsStopRequested() const { return stop_requested_.load(std::memory_order_acquire); }

    // Called inside WebSocket::OnData (4 KB stack). Zero JSON parsing or base64 decoding.
    // Records inbox_max_frame_bytes BEFORE oversize rejection (R2-05).
    // On 500 ms wait expiration, marks stream_integrity_failed ("Audio stream lost") per R4-02.
    InboxPushResult PushRawFrame(const char* data, std::size_t len);

    // Pops next raw frame for the downlink worker task; returns false if empty/stopped.
    bool PopRawFrame(ManagedByteBuffer& out_frame, std::uint32_t wait_ms);

    // Streams 60 ms PSRAM-backed ManagedPcmBuffer frames one at a time into the bounded 12 s
    // playback buffer without allocating a temporary vector-of-vectors (PR5-01 / R2-02).
    // Per C3-02: waits in short slices when full (never drops) so backpressure propagates
    // to raw inbox -> OnData -> TCP flow control.
    // Returns false if stopped, failed (including OOM), or generation cancelled.
    bool PushDecodedFramesWait(std::uint32_t generation_id, std::uint32_t sample_rate_hz,
                               const std::vector<std::int16_t>& pcm,
                               const SinkSubmitFn& drain_sink = nullptr);

    // Drains queued decoded frames into AudioService sink, retrying kWouldBlock every 15 ms.
    // Enforces C3-02/R3-02 2 s stalled-speaker watchdog, PR5-03/R2-04 explicit sink failure
    // propagation, PR #7 turn-start jitter prebuffer, and Claude §2.1 quiet drop for kDroppedCancelled.
    // Returns false if stopped or a stream/sink/stall failure occurred.
    bool DrainDecodedToSink(const SinkSubmitFn& submit_fn, bool drain_all);

    // Flushes decoded chunks belonging to cancelled_generation_id (<= inclusive) and raises floor.
    void FlushGeneration(std::uint32_t cancelled_generation_id);
    void FlushAllAudio();

    // PR5-02 / Claude §2.1: Checks if generation_id is at or below the cancelled generation floor.
    bool IsGenerationCancelled(std::uint32_t generation_id) const {
        return generation_id != 0 &&
               generation_id <= cancelled_generation_floor_.load(std::memory_order_acquire);
    }

    // PR7-R2-01 / PR7-R3-02: Records that an accepted modelTurn or client turn opened
    // generation_id before its first decoded audio frame arrives. Returns true if
    // latest_opened_generation_id_ advanced (and optionally outputs its previous value for
    // rollback on failed client Send()).
    bool MarkGenerationOpened(std::uint32_t generation_id,
                              std::uint32_t* out_prev_opened = nullptr);
    bool RollbackOpenedGeneration(std::uint32_t generation_id,
                                  std::uint32_t prev_opened_generation_id);
    std::uint32_t LatestOpenedGenerationId() const;

    // Marks turnComplete received for generation_id (PR7-01: generation-scoped so an older
    // or cancelled generation's completion can never release a newer generation's prebuffer
    // or trigger an early Speaking -> Listening transition).
    void SetTurnCompletePending(bool pending, std::uint32_t generation_id = 0);
    bool IsTurnCompletePending() const;
    std::uint32_t TurnCompleteGenerationId() const;

    // C3-01 / PR7-01 / PR7-R2-01: True ONLY when turnComplete covers both the latest opened and
    // latest decoded generation AND inbox empty AND decoded buffer empty AND AudioService idle.
    bool IsReplyPlaybackFinished(bool audio_service_playback_idle) const;

    // PR7-R3-01: Atomically checks IsReplyPlaybackFinished() and clears pending completion
    // under the pipeline mutex so a concurrently opened generation cannot be lost in a
    // check-then-clear gap.
    bool ConsumeReplyPlaybackFinished(bool audio_service_playback_idle,
                                      std::uint32_t* out_consumed_generation_id = nullptr);

    bool HasStreamFailure() const;
    std::string StreamFailureReason() const;

    bool IsInboxEmpty() const;
    bool IsDecodedBufferEmpty() const;
    std::size_t DecodedBufferFreeBytes() const;
    PipelineTelemetry Telemetry() const;

private:
    bool ShouldHoldForPrebufferLocked(std::uint32_t front_gen);
    void MarkStreamFailureLocked(const std::string& reason, bool is_stall, bool is_stream_loss,
                                 bool is_sink_failure = false);

    PipelineConfig config_;
    ClockMsFn clock_ms_;
    SleepMsFn sleep_ms_;
    AllocFn alloc_fn_;
    FreeFn free_fn_;
    FreePoolBytesFn free_pool_bytes_fn_;

    mutable std::mutex mutex_;
    std::condition_variable inbox_not_empty_cv_;
    std::condition_variable inbox_not_full_cv_;
    std::condition_variable decoded_not_full_cv_;
    std::condition_variable decoded_not_empty_cv_;

    std::atomic<bool> stop_requested_{false};
    std::atomic<std::uint32_t> cancelled_generation_floor_{0};
    bool turn_complete_pending_ = false;
    std::uint32_t turn_complete_generation_id_ = 0;
    std::uint32_t latest_opened_generation_id_ = 0;
    std::uint32_t latest_decoded_generation_id_ = 0;
    bool stream_failed_ = false;
    std::string stream_failure_reason_;

    std::deque<ManagedByteBuffer> raw_inbox_;
    std::size_t raw_inbox_bytes_ = 0;

    std::deque<DecodedPcmFrame> decoded_queue_;
    std::size_t decoded_queue_bytes_ = 0;

    std::uint32_t prebuffer_released_generation_ = 0;
    std::uint32_t prebuffer_waiting_generation_ = 0;
    std::uint64_t prebuffer_started_ms_ = 0;

    std::uint64_t stall_started_ms_ = 0;
    PipelineTelemetry telemetry_;
};

// PR7-R3-01: Synchronizes atomic completion consumption with the provider's state transition
// under tracker_mutex so no concurrent client generation can open between check, consume, and
// Speaking -> Listening transition. Lock order: ws_mutex_ -> tracker_mutex_ -> pipe->mutex_ -> mutex_.
bool TryConsumeReplyPlaybackFinished(
    GeminiDownlinkPipeline& pipe, std::mutex& tracker_mutex, bool audio_service_playback_idle,
    const std::function<void(std::uint32_t)>& on_finished_locked,
    std::uint32_t* out_consumed_generation_id = nullptr);

// PR7-R3-02: Synchronizes client text-turn generation admission with transport readiness and send
// outcome. Checks is_connected_fn() BEFORE allocating/publishing a generation; publishes before
// send_fn() (preserving publication-before-response ordering); and rolls back both tracker and
// pipeline if send_fn() fails so no phantom generation strands a prior valid completion.
bool SendClientTextTurnSynchronized(
    GeminiTurnCancellationTracker& tracker, GeminiDownlinkPipeline* pipe, std::mutex& tracker_mutex,
    const std::function<bool()>& is_connected_fn,
    const std::function<bool(std::uint32_t)>& send_fn,
    std::uint32_t* out_generation_id = nullptr);

}  // namespace qubito::ai

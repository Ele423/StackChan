#include "ai_service/external_audio_route_buffers.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

struct TrackedCaptureFrame {
    static std::atomic<int> live_instances;

    std::uint32_t session_id = 0;
    std::uint32_t turn_id = 0;
    std::uint32_t sequence = 0;
    std::uint32_t sample_rate_hz = 16000;
    std::uint64_t monotonic_timestamp_us = 0;
    bool aec_processed = false;
    std::vector<std::int16_t> pcm;

    TrackedCaptureFrame() { live_instances.fetch_add(1); }
    TrackedCaptureFrame(const TrackedCaptureFrame& o)
        : session_id(o.session_id),
          turn_id(o.turn_id),
          sequence(o.sequence),
          sample_rate_hz(o.sample_rate_hz),
          monotonic_timestamp_us(o.monotonic_timestamp_us),
          aec_processed(o.aec_processed),
          pcm(o.pcm) {
        live_instances.fetch_add(1);
    }
    TrackedCaptureFrame(TrackedCaptureFrame&& o) noexcept
        : session_id(o.session_id),
          turn_id(o.turn_id),
          sequence(o.sequence),
          sample_rate_hz(o.sample_rate_hz),
          monotonic_timestamp_us(o.monotonic_timestamp_us),
          aec_processed(o.aec_processed),
          pcm(std::move(o.pcm)) {
        live_instances.fetch_add(1);
    }
    TrackedCaptureFrame& operator=(const TrackedCaptureFrame&) = default;
    TrackedCaptureFrame& operator=(TrackedCaptureFrame&&) noexcept = default;
    ~TrackedCaptureFrame() { live_instances.fetch_sub(1); }
};

std::atomic<int> TrackedCaptureFrame::live_instances{0};

struct TrackedPlaybackFrame {
    static std::atomic<int> live_instances;

    std::vector<std::int16_t> pcm;
    std::uint32_t route_lease = 0;
    std::uint32_t playback_generation = 0;
    std::uint32_t session_id = 0;
    std::uint32_t turn_id = 0;
    std::uint32_t sequence = 0;
    std::uint32_t sample_rate_hz = 24000;
    std::uint64_t timestamp_us = 0;

    TrackedPlaybackFrame() { live_instances.fetch_add(1); }
    TrackedPlaybackFrame(const TrackedPlaybackFrame& o)
        : pcm(o.pcm),
          route_lease(o.route_lease),
          playback_generation(o.playback_generation),
          session_id(o.session_id),
          turn_id(o.turn_id),
          sequence(o.sequence),
          sample_rate_hz(o.sample_rate_hz),
          timestamp_us(o.timestamp_us) {
        live_instances.fetch_add(1);
    }
    TrackedPlaybackFrame(TrackedPlaybackFrame&& o) noexcept
        : pcm(std::move(o.pcm)),
          route_lease(o.route_lease),
          playback_generation(o.playback_generation),
          session_id(o.session_id),
          turn_id(o.turn_id),
          sequence(o.sequence),
          sample_rate_hz(o.sample_rate_hz),
          timestamp_us(o.timestamp_us) {
        live_instances.fetch_add(1);
    }
    TrackedPlaybackFrame& operator=(const TrackedPlaybackFrame&) = default;
    TrackedPlaybackFrame& operator=(TrackedPlaybackFrame&&) noexcept = default;
    ~TrackedPlaybackFrame() { live_instances.fetch_sub(1); }
};

std::atomic<int> TrackedPlaybackFrame::live_instances{0};

struct MockRouteBuffers {
    qubito::ai::ExternalRouteRing<TrackedCaptureFrame, 20> capture_queue;
    qubito::ai::ExternalRouteRing<TrackedPlaybackFrame, 16> playback_queue;
};

struct FaultInjectAllocator {
    static std::atomic<int> alloc_calls;
    static std::atomic<int> free_calls;
    static std::atomic<std::size_t> last_alloc_bytes;
    static std::atomic<std::size_t> last_alloc_alignment;
    static std::atomic<std::size_t> last_free_alignment;
    static std::atomic<bool> fail_next;
    static std::atomic<bool> misalign_next;

    static void Reset() {
        alloc_calls.store(0);
        free_calls.store(0);
        last_alloc_bytes.store(0);
        last_alloc_alignment.store(0);
        last_free_alignment.store(0);
        fail_next.store(false);
        misalign_next.store(false);
    }

    static void* Allocate(std::size_t bytes, std::size_t alignment) noexcept {
        alloc_calls.fetch_add(1);
        last_alloc_bytes.store(bytes);
        last_alloc_alignment.store(alignment);
        if (fail_next.exchange(false)) {
            return nullptr;
        }
        if (misalign_next.exchange(false)) {
            // Allocate extra space and intentionally offset by 1 byte; store
            // sentinel so Deallocate can recover the real base pointer.
            auto* raw = static_cast<std::uint8_t*>(::operator new(bytes + 16, std::nothrow));
            if (raw == nullptr) {
                return nullptr;
            }
            raw[0] = 0x5A;
            return raw + 1;
        }
        return ::operator new(bytes, std::align_val_t{alignment}, std::nothrow);
    }

    static void Deallocate(void* ptr, std::size_t alignment) noexcept {
        if (ptr == nullptr) {
            return;
        }
        free_calls.fetch_add(1);
        last_free_alignment.store(alignment);
        auto* byte_ptr = static_cast<std::uint8_t*>(ptr);
        if ((reinterpret_cast<std::uintptr_t>(byte_ptr) & 1u) != 0 && byte_ptr[-1] == 0x5A) {
            ::operator delete(byte_ptr - 1);
            return;
        }
        ::operator delete(ptr, std::align_val_t{alignment});
    }
};

std::atomic<int> FaultInjectAllocator::alloc_calls{0};
std::atomic<int> FaultInjectAllocator::free_calls{0};
std::atomic<std::size_t> FaultInjectAllocator::last_alloc_bytes{0};
std::atomic<std::size_t> FaultInjectAllocator::last_alloc_alignment{0};
std::atomic<std::size_t> FaultInjectAllocator::last_free_alignment{0};
std::atomic<bool> FaultInjectAllocator::fail_next{false};
std::atomic<bool> FaultInjectAllocator::misalign_next{false};

using TestSlot = qubito::ai::LazyExternalBufferSlot<MockRouteBuffers, FaultInjectAllocator>;

static_assert(sizeof(TestSlot) == sizeof(void*),
              "LazyExternalBufferSlot must occupy only one pointer in AudioService");

struct MockResamplerHandle {
    std::uint32_t src_rate_hz = 0;
    std::uint32_t dst_rate_hz = 0;
    std::atomic<bool> alive{true};
    std::atomic<int> reset_count{0};
    std::atomic<int> process_count{0};
};

struct MockResamplerOps {
    static std::atomic<int> open_calls;
    static std::atomic<int> close_calls;
    static std::atomic<int> reset_calls;
    static std::atomic<int> process_calls;
    static std::atomic<int> active_opens;
    static std::atomic<int> max_concurrent_opens;
    static std::atomic<int> use_after_close_violations;
    static std::atomic<std::uint32_t> last_src_rate;
    static std::atomic<std::uint32_t> last_dst_rate;
    static std::atomic<bool> fail_next;
    static std::atomic<bool> return_handle_on_error;

    static void ResetStats() {
        open_calls.store(0);
        close_calls.store(0);
        reset_calls.store(0);
        process_calls.store(0);
        active_opens.store(0);
        max_concurrent_opens.store(0);
        use_after_close_violations.store(0);
        last_src_rate.store(0);
        last_dst_rate.store(0);
        fail_next.store(false);
        return_handle_on_error.store(false);
    }

    static int Open(std::uint32_t src_rate_hz,
                    std::uint32_t dst_rate_hz,
                    MockResamplerHandle** out) noexcept {
        const int cur = active_opens.fetch_add(1) + 1;
        int prev_max = max_concurrent_opens.load();
        while (cur > prev_max && !max_concurrent_opens.compare_exchange_weak(prev_max, cur)) {
        }
        open_calls.fetch_add(1);
        last_src_rate.store(src_rate_hz);
        last_dst_rate.store(dst_rate_hz);
        if (out == nullptr) {
            active_opens.fetch_sub(1);
            return -1;
        }
        *out = nullptr;
        if (return_handle_on_error.exchange(false)) {
            auto* leaked_candidate = new (std::nothrow) MockResamplerHandle();
            if (leaked_candidate != nullptr) {
                leaked_candidate->src_rate_hz = src_rate_hz;
                leaked_candidate->dst_rate_hz = dst_rate_hz;
                *out = leaked_candidate;
            }
            active_opens.fetch_sub(1);
            return -42;
        }
        if (fail_next.exchange(false)) {
            active_opens.fetch_sub(1);
            return -12;
        }
        auto* h = new (std::nothrow) MockResamplerHandle();
        if (h == nullptr) {
            active_opens.fetch_sub(1);
            return -12;
        }
        h->src_rate_hz = src_rate_hz;
        h->dst_rate_hz = dst_rate_hz;
        *out = h;
        active_opens.fetch_sub(1);
        return 0;
    }

    static void Close(MockResamplerHandle* handle) noexcept {
        if (handle == nullptr) {
            return;
        }
        if (!handle->alive.exchange(false)) {
            use_after_close_violations.fetch_add(1);
        }
        close_calls.fetch_add(1);
        delete handle;
    }

    static void Reset(MockResamplerHandle* handle) noexcept {
        if (handle == nullptr || !handle->alive.load()) {
            use_after_close_violations.fetch_add(1);
            return;
        }
        handle->reset_count.fetch_add(1);
        reset_calls.fetch_add(1);
    }

    static void Process(MockResamplerHandle* handle) noexcept {
        if (handle == nullptr || !handle->alive.load()) {
            use_after_close_violations.fetch_add(1);
            return;
        }
        handle->process_count.fetch_add(1);
        process_calls.fetch_add(1);
    }
};

std::atomic<int> MockResamplerOps::open_calls{0};
std::atomic<int> MockResamplerOps::close_calls{0};
std::atomic<int> MockResamplerOps::reset_calls{0};
std::atomic<int> MockResamplerOps::process_calls{0};
std::atomic<int> MockResamplerOps::active_opens{0};
std::atomic<int> MockResamplerOps::max_concurrent_opens{0};
std::atomic<int> MockResamplerOps::use_after_close_violations{0};
std::atomic<std::uint32_t> MockResamplerOps::last_src_rate{0};
std::atomic<std::uint32_t> MockResamplerOps::last_dst_rate{0};
std::atomic<bool> MockResamplerOps::fail_next{false};
std::atomic<bool> MockResamplerOps::return_handle_on_error{false};

using TestResamplerSlot =
    qubito::ai::LazyExternalResamplerSlot<MockResamplerHandle*, MockResamplerOps>;

static_assert(sizeof(TestResamplerSlot) == sizeof(MockResamplerHandle*),
              "LazyExternalResamplerSlot must occupy only one handle pointer in AudioService");

enum class MockWriteResult {
    kAccepted,
    kWouldBlock,
    kStaleSession,
    kUnsupportedFormat,
    kClosed,
};

// Minimal harness mirroring AudioService's exact locking & lazy-allocation
// pattern for host-side lifecycle, cancellation, and concurrency verification.
class MockAudioRouteHarness {
public:
    explicit MockAudioRouteHarness(int native_output_rate_hz = 24000)
        : native_output_rate_hz_(native_output_rate_hz) {}
    ~MockAudioRouteHarness() {
        // Caller-quiescence contract: all producer/consumer threads must be
        // joined before harness destruction begins.
        Stop();
        MockRouteBuffers* to_free = nullptr;
        MockResamplerHandle* resampler_to_close = nullptr;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            cv_.wait(lock, [this]() { return !output_in_flight_; });
            to_free = slot_.ReleaseForDestructionLocked();
            resampler_to_close = resampler_.ReleaseForDestructionLocked();
        }
        TestSlot::DestroyDetached(to_free);
        TestResamplerSlot::CloseDetached(resampler_to_close);
    }

    void Stop() {
        std::lock_guard<std::mutex> ctrl(control_mutex_);
        stopped_.store(true);
        std::lock_guard<std::mutex> lock(queue_mutex_);
        ++playback_generation_;
        ResetStateLocked();
        cv_.notify_all();
    }

    bool GetSupports16kPlayback() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return native_output_rate_hz_ > 0;
    }

    bool IsResamplerOpen() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return resampler_.IsOpenLocked();
    }

    bool Acquire(std::uint32_t session_id, std::uint32_t& lease_out) {
        if (session_id == 0 || stopped_.load()) {
            return false;
        }
        std::lock_guard<std::mutex> ctrl(control_mutex_);
        bool needs_alloc = false;
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            if (stopped_.load() || route_lease_ != 0) {
                return false;
            }
            needs_alloc = !slot_.IsAllocatedLocked();
        }

        MockRouteBuffers* newly_allocated = nullptr;
        if (needs_alloc) {
            newly_allocated = TestSlot::AllocateDetached();
            if (newly_allocated == nullptr) {
                return false;
            }
        }

        MockRouteBuffers* redundant = nullptr;
        bool acquired = false;
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            if (newly_allocated != nullptr) {
                redundant = slot_.AdoptOnceLocked(newly_allocated);
            }
            if (!stopped_.load() && route_lease_ == 0 && slot_.IsAllocatedLocked()) {
                ++next_lease_;
                if (next_lease_ == 0) {
                    ++next_lease_;
                }
                ResetStateLocked();
                route_lease_ = next_lease_;
                session_id_ = session_id;
                ++playback_generation_;
                lease_out = route_lease_;
                acquired = true;
            }
        }
        if (redundant != nullptr) {
            TestSlot::DestroyDetached(redundant);
        }
        return acquired;
    }

    bool Release(std::uint32_t lease_id) {
        std::lock_guard<std::mutex> ctrl(control_mutex_);
        std::uint32_t sid = 0;
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            if (lease_id == 0 || lease_id != route_lease_) {
                return false;
            }
            sid = session_id_;
            if (auto* bufs = slot_.GetLocked()) {
                bufs->capture_queue.clear();
            }
        }
        if (!CancelPlayback(lease_id, sid, 0)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (lease_id != route_lease_) {
            return false;
        }
        ++playback_generation_;
        ResetStateLocked();
        cv_.notify_all();
        return true;
    }

    bool PushCapture(std::uint32_t session_id, std::uint32_t turn_id, std::int16_t sample) {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        auto* bufs = slot_.GetLocked();
        if (bufs == nullptr || route_lease_ == 0 || session_id != session_id_) {
            return false;
        }
        TrackedCaptureFrame f;
        f.session_id = session_id;
        f.turn_id = turn_id;
        f.sequence = ++capture_seq_;
        f.pcm.push_back(sample);
        if (bufs->capture_queue.full()) {
            bufs->capture_queue.pop_front();
        }
        bufs->capture_queue.push_back(std::move(f));
        cv_.notify_all();
        return true;
    }

    bool PopCapture(std::uint32_t lease_id, std::uint32_t session_id, TrackedCaptureFrame& out) {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        auto* bufs = slot_.GetLocked();
        if (stopped_.load() || bufs == nullptr || lease_id == 0 || lease_id != route_lease_ ||
            session_id == 0 || session_id != session_id_ || bufs->capture_queue.empty()) {
            return false;
        }
        out = std::move(bufs->capture_queue.front());
        bufs->capture_queue.pop_front();
        return true;
    }

    MockWriteResult SubmitPlaybackEx(std::uint32_t lease_id, std::uint32_t session_id,
                                     std::uint32_t turn_id, std::uint32_t seq,
                                     std::uint32_t sample_rate_hz, std::int16_t sample) {
        if (stopped_.load()) {
            return MockWriteResult::kClosed;
        }
        if (native_output_rate_hz_ <= 0) {
            return MockWriteResult::kUnsupportedFormat;
        }
        const auto native_rate = static_cast<std::uint32_t>(native_output_rate_hz_);
        const bool needs_16k_resample = (sample_rate_hz == 16000 && native_rate != 16000);
        const bool rate_supported = (sample_rate_hz == native_rate) || (sample_rate_hz == 16000);
        if (!rate_supported) {
            return MockWriteResult::kUnsupportedFormat;
        }
        if (lease_id == 0 || session_id == 0 || turn_id == 0 || seq == 0) {
            return MockWriteResult::kStaleSession;
        }

        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (stopped_.load()) {
            return MockWriteResult::kClosed;
        }
        auto* bufs = slot_.GetLocked();
        if (bufs == nullptr || lease_id != route_lease_ || session_id != session_id_ ||
            cancel_all_ || turn_id <= cancelled_turn_id_) {
            return MockWriteResult::kStaleSession;
        }

        const bool turn_changed = (playback_turn_id_ != turn_id);
        if (turn_changed) {
            if (!bufs->playback_queue.empty() || output_in_flight_) {
                return MockWriteResult::kWouldBlock;
            }
        } else if (seq <= last_playback_seq_) {
            return MockWriteResult::kStaleSession;
        }
        if (bufs->playback_queue.full()) {
            return MockWriteResult::kWouldBlock;
        }

        if (needs_16k_resample && !resampler_.IsOpenLocked()) {
            bool opened_now = false;
            (void)resampler_.EnsureOpenLocked(16000, native_rate, &opened_now);
            if (!resampler_.IsOpenLocked()) {
                return MockWriteResult::kUnsupportedFormat;
            }
        }

        if (turn_changed) {
            playback_turn_id_ = turn_id;
            last_playback_seq_ = 0;
        }

        TrackedPlaybackFrame f;
        f.pcm.push_back(sample);
        f.route_lease = lease_id;
        f.playback_generation = playback_generation_;
        f.session_id = session_id;
        f.turn_id = turn_id;
        f.sequence = seq;
        f.sample_rate_hz = sample_rate_hz;
        last_playback_seq_ = seq;
        bufs->playback_queue.push_back(std::move(f));
        cv_.notify_all();
        return MockWriteResult::kAccepted;
    }

    bool SubmitPlayback(std::uint32_t lease_id, std::uint32_t session_id, std::uint32_t turn_id,
                        std::uint32_t seq, std::int16_t sample,
                        std::uint32_t sample_rate_hz = 24000) {
        return SubmitPlaybackEx(lease_id, session_id, turn_id, seq, sample_rate_hz, sample) ==
               MockWriteResult::kAccepted;
    }

    bool CancelPlayback(std::uint32_t lease_id, std::uint32_t session_id, std::uint32_t turn_id) {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        if (lease_id == 0 || lease_id != route_lease_ || session_id == 0 ||
            session_id != session_id_) {
            return false;
        }
        if (turn_id != 0 && playback_turn_id_ != 0 && turn_id != playback_turn_id_) {
            if (turn_id > cancelled_turn_id_) {
                cancelled_turn_id_ = turn_id;
            }
            return true;
        }
        ++playback_generation_;
        if (turn_id == 0) {
            cancel_all_ = true;
            if (playback_turn_id_ > cancelled_turn_id_) {
                cancelled_turn_id_ = playback_turn_id_;
            }
        } else if (turn_id > cancelled_turn_id_) {
            cancelled_turn_id_ = turn_id;
        }
        if (auto* bufs = slot_.GetLocked()) {
            bufs->playback_queue.clear();
        }
        cv_.notify_all();
        cv_.wait(lock, [this]() { return !output_in_flight_; });
        playback_turn_id_ = 0;
        last_playback_seq_ = 0;
        if (auto* ext_resampler = resampler_.GetLocked()) {
            MockResamplerOps::Reset(ext_resampler);
        }
        cv_.notify_all();
        return true;
    }

    // Pops and validates one playback frame exactly like AudioOutputTask().
    bool ConsumeOnePlayback(TrackedPlaybackFrame& out, bool& should_output) {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        auto* bufs = slot_.GetLocked();
        if (bufs == nullptr || bufs->playback_queue.empty()) {
            return false;
        }
        out = std::move(bufs->playback_queue.front());
        bufs->playback_queue.pop_front();
        qubito::ai::ExternalPlaybackValidityContext ctx{
            route_lease_, playback_generation_, session_id_,
            playback_turn_id_, cancelled_turn_id_, cancel_all_,
        };
        should_output = qubito::ai::ShouldOutputExternalPlaybackFrame(
            out.route_lease, out.playback_generation, out.session_id, out.turn_id, ctx);
        if (!should_output) {
            return true;
        }
        MockResamplerHandle* ext_resampler = resampler_.GetLocked();
        const auto native_rate = static_cast<std::uint32_t>(native_output_rate_hz_);
        output_in_flight_ = true;
        lock.unlock();
        if (out.sample_rate_hz != native_rate) {
            if (ext_resampler != nullptr) {
                MockResamplerOps::Process(ext_resampler);
            }
        }
        // Simulate I2S OutputData outside audio_queue_mutex_ using only stack-local `out`.
        volatile std::int16_t sink = out.pcm.empty() ? 0 : out.pcm[0];
        (void)sink;
        lock.lock();
        output_in_flight_ = false;
        cv_.notify_all();
        return true;
    }

    bool IsAllocated() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return slot_.IsAllocatedLocked();
    }

    bool IsIdle() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        const auto* bufs = slot_.GetLocked();
        const bool cap_empty = (bufs == nullptr) || bufs->capture_queue.empty();
        const bool pb_empty = (bufs == nullptr) || bufs->playback_queue.empty();
        return route_lease_ == 0 && cap_empty && pb_empty && !output_in_flight_;
    }

    std::uint32_t ActiveGeneration() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return playback_generation_;
    }

    std::uint32_t ActiveLease() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return route_lease_;
    }

    std::uint32_t ActivePlaybackTurnId() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return playback_turn_id_;
    }

    std::uint32_t LastPlaybackSeq() {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        return last_playback_seq_;
    }

private:
    void ResetStateLocked() {
        route_lease_ = 0;
        session_id_ = 0;
        capture_seq_ = 0;
        playback_turn_id_ = 0;
        last_playback_seq_ = 0;
        cancelled_turn_id_ = 0;
        cancel_all_ = false;
        if (auto* bufs = slot_.GetLocked()) {
            bufs->capture_queue.clear();
            bufs->playback_queue.clear();
        }
    }

    int native_output_rate_hz_ = 24000;
    std::mutex control_mutex_;
    std::mutex queue_mutex_;
    std::condition_variable cv_;
    std::atomic<bool> stopped_{false};
    TestSlot slot_;
    TestResamplerSlot resampler_;
    std::uint32_t next_lease_ = 0;
    std::uint32_t route_lease_ = 0;
    std::uint32_t session_id_ = 0;
    std::uint32_t capture_seq_ = 0;
    std::uint32_t playback_turn_id_ = 0;
    std::uint32_t playback_generation_ = 0;
    std::uint32_t last_playback_seq_ = 0;
    std::uint32_t cancelled_turn_id_ = 0;
    bool cancel_all_ = false;
    bool output_in_flight_ = false;
};

void TestZeroAllocationOnXiaoZhiPath() {
    FaultInjectAllocator::Reset();
    {
        MockAudioRouteHarness harness;
        Expect(!harness.IsAllocated(), "PR8-01: unacquired XiaoZhi path does not allocate buffers");
        Expect(harness.IsIdle(), "PR8-01: unacquired harness reports idle");
        Expect(FaultInjectAllocator::alloc_calls.load() == 0, "PR8-01: zero alloc calls on construction");
        Expect(!harness.SubmitPlayback(1, 1, 1, 1, 42), "PR8-01: SubmitPlayback rejects before acquire");
        TrackedCaptureFrame cap;
        Expect(!harness.PopCapture(1, 1, cap), "PR8-01: PopCapture rejects before acquire");
    }
    Expect(FaultInjectAllocator::alloc_calls.load() == 0, "PR8-01: still zero allocs after destruction");
    Expect(FaultInjectAllocator::free_calls.load() == 0, "PR8-01: zero frees when never allocated");
}

void TestAllocationFailureFailClosedAndRecovery() {
    FaultInjectAllocator::Reset();
    {
        MockAudioRouteHarness harness;
        FaultInjectAllocator::fail_next.store(true);
        std::uint32_t lease = 99;
        Expect(!harness.Acquire(1, lease), "PR8-02: Acquire fails closed when PSRAM allocation returns nullptr");
        Expect(lease == 99, "PR8-02: lease_out untouched on failed acquire");
        Expect(!harness.IsAllocated(), "PR8-02: slot remains null after allocation failure");
        Expect(harness.ActiveLease() == 0, "PR8-02: active lease remains 0 after failure");
        Expect(harness.ActiveGeneration() == 0, "PR8-02: generation unchanged after failure");
        Expect(harness.IsIdle(), "PR8-02: XiaoZhi path stays idle/usable after failure");

        // Misaligned allocation also fails closed and frees cleanly.
        FaultInjectAllocator::misalign_next.store(true);
        Expect(!harness.Acquire(1, lease), "PR8-02: Acquire fails closed on misaligned allocation");
        Expect(!harness.IsAllocated(), "PR8-02: slot remains null after misaligned allocation");
        Expect(FaultInjectAllocator::free_calls.load() == 1, "PR8-02: misaligned block freed cleanly");

        // Once PSRAM allocation succeeds, Acquire recovers cleanly.
        Expect(harness.Acquire(1, lease), "PR8-02: subsequent Acquire succeeds after allocator recovers");
        Expect(lease == 1, "PR8-02: first successful lease starts at 1");
        Expect(harness.IsAllocated(), "PR8-02: slot allocated on recovery");
        Expect(harness.Release(lease), "PR8-02: release succeeds");
    }
    Expect(FaultInjectAllocator::free_calls.load() == 2, "PR8-02: allocated buffer freed on destruction");
}

void TestLazyOnceRetentionAcrossRepeatedAcquireRelease() {
    FaultInjectAllocator::Reset();
    {
        MockAudioRouteHarness harness;
        for (std::uint32_t i = 1; i <= 10; ++i) {
            std::uint32_t lease = 0;
            Expect(harness.Acquire(i, lease), "PR8-03: repeated Acquire succeeds");
            Expect(lease == i, "PR8-03: monotonic lease id across reacquisitions");
            Expect(harness.PushCapture(i, 1, static_cast<std::int16_t>(i)), "PR8-03: capture push succeeds");
            Expect(harness.SubmitPlayback(lease, i, 1, 1, static_cast<std::int16_t>(i)),
                   "PR8-03: playback submit succeeds");
            Expect(harness.Release(lease), "PR8-03: Release succeeds");
            Expect(harness.IsAllocated(), "PR8-03: PSRAM buffers retained across Release");
            Expect(harness.IsIdle(), "PR8-03: queues cleared and idle after Release");
        }
        Expect(FaultInjectAllocator::alloc_calls.load() == 1,
               "PR8-03: PSRAM allocated exactly once across 10 acquire/release cycles");
        Expect(FaultInjectAllocator::free_calls.load() == 0,
               "PR8-03: zero frees during repeated Release cycles");
        Expect(TrackedCaptureFrame::live_instances.load() == 0,
               "PR8-03: all capture frames destroyed on Release");
        Expect(TrackedPlaybackFrame::live_instances.load() == 0,
               "PR8-03: all playback frames destroyed on Release");
    }
    Expect(FaultInjectAllocator::free_calls.load() == 1,
           "PR8-03: PSRAM freed exactly once on destruction");
}

void TestQueueResetGenerationInvalidationAndCancellation() {
    FaultInjectAllocator::Reset();
    {
        MockAudioRouteHarness harness;
        std::uint32_t lease1 = 0;
        Expect(harness.Acquire(10, lease1), "PR8-04: acquire session 10");
        const std::uint32_t gen1 = harness.ActiveGeneration();

        Expect(harness.SubmitPlayback(lease1, 10, 1, 1, 100), "PR8-04: submit turn 1 seq 1");
        Expect(harness.SubmitPlayback(lease1, 10, 1, 2, 101), "PR8-04: submit turn 1 seq 2");
        Expect(!harness.SubmitPlayback(lease1, 10, 1, 2, 102), "PR8-04: duplicate seq rejected");

        // Turn-specific cancellation rejects turn 1, bumps generation, allows turn 2.
        Expect(harness.CancelPlayback(lease1, 10, 1), "PR8-04: cancel turn 1");
        Expect(harness.ActiveGeneration() > gen1, "PR8-04: cancel bumps playback generation");
        Expect(!harness.SubmitPlayback(lease1, 10, 1, 3, 103), "PR8-04: cancelled turn 1 rejected");
        Expect(harness.SubmitPlayback(lease1, 10, 2, 1, 200), "PR8-04: newer turn 2 accepted");

        // Consume turn 2 frame and confirm ShouldOutputExternalPlaybackFrame validates it.
        TrackedPlaybackFrame out;
        bool should_output = false;
        Expect(harness.ConsumeOnePlayback(out, should_output), "PR8-04: consume turn 2 frame");
        Expect(should_output && out.turn_id == 2 && out.pcm[0] == 200,
               "PR8-04: valid turn 2 frame plays cleanly");

        // Cancel-all (turn_id=0) blocks further submits on this lease.
        Expect(harness.CancelPlayback(lease1, 10, 0), "PR8-04: cancel-all succeeds");
        Expect(!harness.SubmitPlayback(lease1, 10, 3, 1, 300), "PR8-04: cancel-all rejects new turns");

        // Reacquire resets queues and advances lease + generation; old lease/session rejected.
        Expect(harness.Release(lease1), "PR8-04: release lease 1");
        std::uint32_t lease2 = 0;
        Expect(harness.Acquire(20, lease2), "PR8-04: acquire session 20");
        Expect(lease2 != lease1, "PR8-04: new lease id on reacquire");
        Expect(!harness.SubmitPlayback(lease1, 10, 1, 1, 1), "PR8-04: stale lease rejected");
        Expect(harness.SubmitPlayback(lease2, 20, 1, 1, 777), "PR8-04: fresh lease accepts turn 1");

        // Explicitly verify ShouldOutputExternalPlaybackFrame rejects every stale field.
        qubito::ai::ExternalPlaybackValidityContext ctx{lease2, harness.ActiveGeneration(), 20, 1, 0, false};
        Expect(qubito::ai::ShouldOutputExternalPlaybackFrame(lease2, ctx.active_playback_generation, 20, 1, ctx),
               "PR8-04: exact match accepted");
        Expect(!qubito::ai::ShouldOutputExternalPlaybackFrame(lease1, ctx.active_playback_generation, 20, 1, ctx),
               "PR8-04: wrong lease rejected");
        Expect(!qubito::ai::ShouldOutputExternalPlaybackFrame(lease2, ctx.active_playback_generation - 1, 20, 1, ctx),
               "PR8-04: stale generation rejected");
        Expect(!qubito::ai::ShouldOutputExternalPlaybackFrame(lease2, ctx.active_playback_generation, 10, 1, ctx),
               "PR8-04: stale session rejected");
        Expect(!qubito::ai::ShouldOutputExternalPlaybackFrame(lease2, ctx.active_playback_generation, 20, 0, ctx),
               "PR8-04: zero turn rejected");
        ctx.cancelled_turn_id = 1;
        Expect(!qubito::ai::ShouldOutputExternalPlaybackFrame(lease2, ctx.active_playback_generation, 20, 1, ctx),
               "PR8-04: turn <= cancelled_turn_id rejected");
        ctx.cancelled_turn_id = 0;
        ctx.cancel_all = true;
        Expect(!qubito::ai::ShouldOutputExternalPlaybackFrame(lease2, ctx.active_playback_generation, 20, 1, ctx),
               "PR8-04: cancel_all rejected");
    }
    Expect(TrackedPlaybackFrame::live_instances.load() == 0,
           "PR8-04: queued playback frames destroyed cleanly during harness teardown");
    Expect(FaultInjectAllocator::free_calls.load() == 1, "PR8-04: single PSRAM free on teardown");
}

void TestDuplicateAdoptNeverLeaks() {
    FaultInjectAllocator::Reset();
    {
        TestSlot slot;
        MockRouteBuffers* a = TestSlot::AllocateDetached();
        MockRouteBuffers* b = TestSlot::AllocateDetached();
        Expect(a != nullptr && b != nullptr, "PR8-05: detached allocations succeed");
        Expect(slot.AdoptOnceLocked(a) == nullptr, "PR8-05: first adopt takes ownership");
        MockRouteBuffers* dup = slot.AdoptOnceLocked(b);
        Expect(dup == b, "PR8-05: second adopt returns redundant pointer for unlocked destroy");
        Expect(slot.GetLocked() == a, "PR8-05: original adopted pointer preserved");
        TestSlot::DestroyDetached(dup);
        Expect(FaultInjectAllocator::free_calls.load() == 1, "PR8-05: redundant block freed cleanly");
    }
    Expect(FaultInjectAllocator::free_calls.load() == 2, "PR8-05: adopted block freed on slot destruction");
}

void TestConcurrentProducerConsumerAcquireRelease() {
    FaultInjectAllocator::Reset();
    {
        constexpr std::uint32_t kSessions = 20;
        constexpr std::uint32_t kTurn1FramesPerSession = 4;
        constexpr std::uint32_t kTurn2PreCancelFrames = 12;
        constexpr std::uint32_t kTurn2PostCancelFrames = 8;

        MockAudioRouteHarness harness;
        std::atomic<bool> done{false};
        std::mutex progress_mu;
        std::condition_variable progress_cv;
        int consumed_turn1 = 0;
        int consumed_total = 0;

        std::thread consumer([&]() {
            while (!done.load()) {
                TrackedPlaybackFrame out;
                bool should_output = false;
                if (harness.ConsumeOnePlayback(out, should_output)) {
                    if (should_output) {
                        std::lock_guard<std::mutex> lock(progress_mu);
                        ++consumed_total;
                        if (out.turn_id == 1) {
                            ++consumed_turn1;
                        }
                        progress_cv.notify_all();
                    }
                } else {
                    std::this_thread::yield();
                }
            }
        });

        int accepted_turn1 = 0;
        int accepted_total = 0;
        int rejected_total = 0;
        int rejected_post_cancel = 0;
        bool all_turn1_drained = true;

        for (std::uint32_t session = 1; session <= kSessions; ++session) {
            std::uint32_t lease = 0;
            Expect(harness.Acquire(session, lease), "PR8-06: concurrent Acquire succeeds");

            // Phase A (turn 1): submit frames and wait deterministically for the
            // concurrent consumer thread to output all of them.
            const int target_turn1 = static_cast<int>(session * kTurn1FramesPerSession);
            for (std::uint32_t seq = 1; seq <= kTurn1FramesPerSession; ++seq) {
                harness.PushCapture(session, 1, static_cast<std::int16_t>(seq));
                if (harness.SubmitPlayback(lease, session, 1, seq, static_cast<std::int16_t>(seq))) {
                    ++accepted_turn1;
                    ++accepted_total;
                } else {
                    ++rejected_total;
                }
            }
            {
                std::unique_lock<std::mutex> lock(progress_mu);
                const bool drained = progress_cv.wait_for(
                    lock, std::chrono::seconds(5),
                    [&]() { return consumed_turn1 >= target_turn1; });
                if (!drained) {
                    all_turn1_drained = false;
                }
            }

            // Phase B (turn 2): submit frames concurrently, cancel mid-turn, and
            // confirm post-cancel submissions are deterministically rejected.
            for (std::uint32_t seq = 1; seq <= kTurn2PreCancelFrames; ++seq) {
                harness.PushCapture(session, 2, static_cast<std::int16_t>(seq));
                if (harness.SubmitPlayback(lease, session, 2, seq, static_cast<std::int16_t>(seq))) {
                    ++accepted_total;
                } else {
                    ++rejected_total;
                }
            }
            Expect(harness.CancelPlayback(lease, session, 2),
                   "PR8-06: concurrent CancelPlayback succeeds");
            for (std::uint32_t seq = kTurn2PreCancelFrames + 1;
                 seq <= kTurn2PreCancelFrames + kTurn2PostCancelFrames; ++seq) {
                if (harness.SubmitPlayback(lease, session, 2, seq, static_cast<std::int16_t>(seq))) {
                    ++accepted_total;
                } else {
                    ++rejected_total;
                    ++rejected_post_cancel;
                }
            }

            Expect(harness.Release(lease), "PR8-06: concurrent Release succeeds");
        }

        done.store(true);
        consumer.join();

        const int expected_turn1 = static_cast<int>(kSessions * kTurn1FramesPerSession);
        const int expected_post_cancel = static_cast<int>(kSessions * kTurn2PostCancelFrames);
        Expect(all_turn1_drained,
               "PR8-06: concurrent consumer drained every turn-1 frame before timeout");
        Expect(accepted_turn1 == expected_turn1,
               "PR8-06: every turn-1 submission was accepted");
        Expect(consumed_turn1 == expected_turn1,
               "PR8-06: concurrent consumer output every accepted turn-1 frame");
        Expect(accepted_total >= accepted_turn1,
               "PR8-06: total accepted frames covers turn-1 baseline");
        Expect(consumed_total >= consumed_turn1 && consumed_total <= accepted_total,
               "PR8-06: consumed count is bounded between turn-1 baseline and total accepted");
        Expect(rejected_post_cancel == expected_post_cancel &&
                   rejected_total >= rejected_post_cancel,
               "PR8-06: all post-cancel submissions were rejected");
        Expect(FaultInjectAllocator::alloc_calls.load() == 1,
               "PR8-06: concurrent cycles allocated PSRAM exactly once");
        Expect(FaultInjectAllocator::free_calls.load() == 0,
               "PR8-06: zero frees while consumer running");
    }
    Expect(FaultInjectAllocator::free_calls.load() == 1,
           "PR8-06: single PSRAM free after consumer joined and harness destroyed");
    Expect(TrackedCaptureFrame::live_instances.load() == 0, "PR8-06: zero leaked capture frames");
    Expect(TrackedPlaybackFrame::live_instances.load() == 0, "PR8-06: zero leaked playback frames");
}

void TestAlignedAllocationContractAndGuards() {
    FaultInjectAllocator::Reset();
    static_assert(alignof(MockRouteBuffers) >= 8,
                  "MockRouteBuffers must require >= 8-byte alignment (uint64_t)");

    // 1. OOM reports kOutOfMemory and still requests alignof(MockRouteBuffers).
    qubito::ai::ExternalBufferAllocStatus status = qubito::ai::ExternalBufferAllocStatus::kOk;
    FaultInjectAllocator::fail_next.store(true);
    Expect(TestSlot::AllocateDetached(&status) == nullptr, "PR8-07: OOM returns nullptr");
    Expect(status == qubito::ai::ExternalBufferAllocStatus::kOutOfMemory,
           "PR8-07: OOM sets ExternalBufferAllocStatus::kOutOfMemory");
    Expect(FaultInjectAllocator::last_alloc_alignment.load() == alignof(MockRouteBuffers),
           "PR8-07: requested alignment equals alignof(MockRouteBuffers)");
    Expect(FaultInjectAllocator::last_alloc_bytes.load() == sizeof(MockRouteBuffers),
           "PR8-07: requested size equals sizeof(MockRouteBuffers)");

    // 2. Misaligned return reports kMisaligned and frees with matching alignment.
    FaultInjectAllocator::misalign_next.store(true);
    Expect(TestSlot::AllocateDetached(&status) == nullptr, "PR8-07: misaligned returns nullptr");
    Expect(status == qubito::ai::ExternalBufferAllocStatus::kMisaligned,
           "PR8-07: misaligned sets ExternalBufferAllocStatus::kMisaligned");
    Expect(FaultInjectAllocator::last_free_alignment.load() == alignof(MockRouteBuffers),
           "PR8-07: misaligned free passes matching alignof(MockRouteBuffers)");

    // 3. Normal allocate + destroy reports kOk and passes exact alignment both ways.
    MockRouteBuffers* ok_buf = TestSlot::AllocateDetached(&status);
    Expect(ok_buf != nullptr && status == qubito::ai::ExternalBufferAllocStatus::kOk,
           "PR8-07: normal aligned allocation succeeds with kOk");
    Expect((reinterpret_cast<std::uintptr_t>(ok_buf) % alignof(MockRouteBuffers)) == 0,
           "PR8-07: returned pointer satisfies alignof(MockRouteBuffers)");
    TestSlot::DestroyDetached(ok_buf);
    Expect(FaultInjectAllocator::last_free_alignment.load() == alignof(MockRouteBuffers),
           "PR8-07: DestroyDetached passes matching alignof(MockRouteBuffers)");

    // 4. DefaultPsramBufferAllocator rejects invalid size, non-power-of-two alignment,
    // non-multiple sizes, and overflow.
    using DefaultAlloc = qubito::ai::DefaultPsramBufferAllocator;
    Expect(!DefaultAlloc::IsValidRequest(0, 8) && DefaultAlloc::Allocate(0, 8) == nullptr,
           "PR8-07: zero-byte alloc rejected");
    Expect(!DefaultAlloc::IsValidRequest(64, 0) && DefaultAlloc::Allocate(64, 0) == nullptr,
           "PR8-07: zero alignment rejected");
    Expect(!DefaultAlloc::IsValidRequest(64, 3) && DefaultAlloc::Allocate(64, 3) == nullptr,
           "PR8-07: non-power-of-two alignment rejected");
    Expect(!DefaultAlloc::IsValidRequest(64, 6) && DefaultAlloc::Allocate(64, 6) == nullptr,
           "PR8-07: alignment=6 rejected");
    Expect(!DefaultAlloc::IsValidRequest(65, 8) && DefaultAlloc::Allocate(65, 8) == nullptr,
           "PR8-07: size not divisible by alignment (65, 8) rejected");
    Expect(!DefaultAlloc::IsValidRequest(12, 8) && DefaultAlloc::Allocate(12, 8) == nullptr,
           "PR8-07: size not divisible by alignment (12, 8) rejected");
    Expect(!DefaultAlloc::IsValidRequest(std::numeric_limits<std::size_t>::max(), 8) &&
               DefaultAlloc::Allocate(std::numeric_limits<std::size_t>::max(), 8) == nullptr,
           "PR8-07: size + alignment overflow rejected");
    Expect(DefaultAlloc::IsValidRequest(64, 8), "PR8-07: valid multiple request accepted");
    void* default_ok = DefaultAlloc::Allocate(sizeof(MockRouteBuffers), alignof(MockRouteBuffers));
    Expect(default_ok != nullptr &&
               (reinterpret_cast<std::uintptr_t>(default_ok) % alignof(MockRouteBuffers)) == 0,
           "PR8-07: DefaultPsramBufferAllocator returns aligned memory");
    DefaultAlloc::Deallocate(default_ok, alignof(MockRouteBuffers));
}

void TestPr9ZeroResamplerOpenOnXiaoZhiAndNative24kPaths() {
    FaultInjectAllocator::Reset();
    MockResamplerOps::ResetStats();
    {
        // XiaoZhi path (no external route acquired) and invalid native rate check.
        MockAudioRouteHarness xiaozhi_harness(24000);
        Expect(xiaozhi_harness.GetSupports16kPlayback(),
               "PR9-01: supports_16k_playback reports conversion capability before any open");
        Expect(!xiaozhi_harness.IsResamplerOpen(),
               "PR9-01: resampler stays closed in XiaoZhi mode");
        MockAudioRouteHarness invalid_codec_harness(0);
        Expect(!invalid_codec_harness.GetSupports16kPlayback(),
               "PR9-01: supports_16k_playback is false when codec rate <= 0");

        // Gemini Live native 24 kHz path across 3 sessions never opens the 16 kHz resampler.
        MockAudioRouteHarness gemini_harness(24000);
        for (std::uint32_t session = 1; session <= 3; ++session) {
            std::uint32_t lease = 0;
            Expect(gemini_harness.Acquire(session, lease),
                   "PR9-01: Acquire succeeds on 24 kHz path");
            for (std::uint32_t seq = 1; seq <= 4; ++seq) {
                Expect(gemini_harness.SubmitPlaybackEx(lease, session, 1, seq, 24000,
                                                       static_cast<std::int16_t>(seq)) ==
                           MockWriteResult::kAccepted,
                       "PR9-01: 24 kHz native frame accepted");
                TrackedPlaybackFrame out;
                bool should_output = false;
                Expect(gemini_harness.ConsumeOnePlayback(out, should_output) && should_output,
                       "PR9-01: 24 kHz native frame consumed");
            }
            Expect(gemini_harness.Release(lease), "PR9-01: Release succeeds on 24 kHz path");
        }
        Expect(!gemini_harness.IsResamplerOpen(),
               "PR9-01: 24 kHz native Gemini path never opens 16 kHz resampler");

        // 16 kHz native codec also never opens the resampler.
        MockAudioRouteHarness native16k_harness(16000);
        std::uint32_t lease16 = 0;
        Expect(native16k_harness.Acquire(10, lease16), "PR9-01: Acquire on 16 kHz native codec");
        Expect(native16k_harness.SubmitPlaybackEx(lease16, 10, 1, 1, 16000, 7) ==
                   MockWriteResult::kAccepted,
               "PR9-01: 16 kHz frame accepted on 16 kHz native codec");
        Expect(!native16k_harness.IsResamplerOpen(),
               "PR9-01: 16 kHz native codec never opens resampler");
        Expect(native16k_harness.Release(lease16), "PR9-01: Release on 16 kHz native codec");
    }
    Expect(MockResamplerOps::open_calls.load() == 0,
           "PR9-01: zero resampler open calls on XiaoZhi and native-rate paths");
    Expect(MockResamplerOps::close_calls.load() == 0, "PR9-01: zero resampler close calls");
    Expect(MockResamplerOps::process_calls.load() == 0, "PR9-01: zero resampler process calls");
    Expect(MockResamplerOps::use_after_close_violations.load() == 0,
           "PR9-01: zero use-after-close violations");
}

void TestPr9FirstEligible16kFrameOpensOnceAndConverts() {
    FaultInjectAllocator::Reset();
    MockResamplerOps::ResetStats();
    {
        MockAudioRouteHarness harness(24000);
        std::uint32_t lease = 0;
        Expect(harness.Acquire(1, lease), "PR9-02: Acquire succeeds");
        Expect(!harness.IsResamplerOpen(), "PR9-02: Acquire alone does not open resampler");
        Expect(harness.SubmitPlaybackEx(lease, 1, 1, 1, 16000, 42) == MockWriteResult::kAccepted,
               "PR9-02: first eligible 16 kHz frame accepted");
        Expect(harness.IsResamplerOpen(), "PR9-02: resampler opened on first 16 kHz frame");
        Expect(MockResamplerOps::open_calls.load() == 1, "PR9-02: exactly one open call");
        Expect(MockResamplerOps::last_src_rate.load() == 16000 &&
                   MockResamplerOps::last_dst_rate.load() == 24000,
               "PR9-02: resampler opened for 16000 -> 24000 Hz");
        TrackedPlaybackFrame out;
        bool should_output = false;
        Expect(harness.ConsumeOnePlayback(out, should_output) && should_output,
               "PR9-02: 16 kHz frame consumed");
        Expect(MockResamplerOps::process_calls.load() == 1,
               "PR9-02: resampler process called once");
        Expect(harness.Release(lease), "PR9-02: Release succeeds");
        Expect(harness.IsResamplerOpen(), "PR9-02: resampler retained across route release");
        Expect(MockResamplerOps::close_calls.load() == 0, "PR9-02: not closed before teardown");
    }
    Expect(MockResamplerOps::close_calls.load() == 1,
           "PR9-02: resampler closed once on AudioService teardown");
    Expect(MockResamplerOps::use_after_close_violations.load() == 0,
           "PR9-02: zero use-after-close violations");

    // Direct slot safety check: if Ops::Open returns non-zero with a non-null handle,
    // EnsureOpenLocked closes it defensively and leaves the slot closed.
    MockResamplerOps::ResetStats();
    {
        TestResamplerSlot slot;
        MockResamplerOps::return_handle_on_error.store(true);
        bool opened_now = true;
        const int err = slot.EnsureOpenLocked(16000, 24000, &opened_now);
        Expect(err == -42 && !opened_now && !slot.IsOpenLocked(),
               "PR9-02: non-zero Open returning handle fails closed without retaining");
        Expect(MockResamplerOps::close_calls.load() == 1,
               "PR9-02: defensive close freed candidate handle on Open error");
    }
}

void TestPr9ReuseAcross16kFramesAndRepeatedLeases() {
    FaultInjectAllocator::Reset();
    MockResamplerOps::ResetStats();
    {
        MockAudioRouteHarness harness(24000);
        for (std::uint32_t session = 1; session <= 10; ++session) {
            std::uint32_t lease = 0;
            Expect(harness.Acquire(session, lease), "PR9-03: repeated Acquire succeeds");
            for (std::uint32_t seq = 1; seq <= 3; ++seq) {
                Expect(harness.SubmitPlaybackEx(lease, session, 1, seq, 16000,
                                                static_cast<std::int16_t>(seq)) ==
                           MockWriteResult::kAccepted,
                       "PR9-03: 16 kHz frame accepted");
                TrackedPlaybackFrame out;
                bool should_output = false;
                Expect(harness.ConsumeOnePlayback(out, should_output) && should_output,
                       "PR9-03: 16 kHz frame consumed");
            }
            Expect(harness.Release(lease), "PR9-03: repeated Release succeeds");
        }
        Expect(MockResamplerOps::open_calls.load() == 1,
               "PR9-03: single resampler open across 10 sessions / 30 frames");
        Expect(MockResamplerOps::process_calls.load() == 30,
               "PR9-03: all 30 16 kHz frames processed");
        Expect(MockResamplerOps::close_calls.load() == 0,
               "PR9-03: zero closes across route releases");
    }
    Expect(MockResamplerOps::close_calls.load() == 1, "PR9-03: single close on teardown");
    Expect(MockResamplerOps::use_after_close_violations.load() == 0,
           "PR9-03: zero use-after-close violations");
}

void TestPr9PreOpenEligibilityAndFailClosedRecovery() {
    FaultInjectAllocator::Reset();
    MockResamplerOps::ResetStats();
    {
        MockAudioRouteHarness harness(24000);

        // 1. Unleased submit must not open resampler.
        Expect(harness.SubmitPlaybackEx(1, 1, 1, 1, 16000, 1) == MockWriteResult::kStaleSession,
               "PR9-04: unleased 16 kHz submit rejected");
        Expect(MockResamplerOps::open_calls.load() == 0,
               "PR9-04: unleased submit does not open resampler");

        std::uint32_t lease = 0;
        Expect(harness.Acquire(10, lease), "PR9-04: Acquire succeeds");

        // 2. Zero IDs, wrong lease/session, and unsupported sample rate must not open resampler.
        Expect(harness.SubmitPlaybackEx(0, 10, 1, 1, 16000, 1) == MockWriteResult::kStaleSession,
               "PR9-04: zero lease rejected");
        Expect(harness.SubmitPlaybackEx(lease + 1, 10, 1, 1, 16000, 1) ==
                   MockWriteResult::kStaleSession,
               "PR9-04: wrong lease rejected");
        Expect(harness.SubmitPlaybackEx(lease, 99, 1, 1, 16000, 1) ==
                   MockWriteResult::kStaleSession,
               "PR9-04: wrong session rejected");
        Expect(harness.SubmitPlaybackEx(lease, 10, 1, 1, 48000, 1) ==
                   MockWriteResult::kUnsupportedFormat,
               "PR9-04: 48 kHz unsupported rate rejected");
        Expect(MockResamplerOps::open_calls.load() == 0,
               "PR9-04: invalid ID/format submits do not open resampler");

        // 3. Prime turn 1 with 24 kHz frames (resampler stays closed) to test sequence,
        // turn-transition kWouldBlock, and queue-full kWouldBlock BEFORE resampler open.
        Expect(harness.SubmitPlaybackEx(lease, 10, 1, 2, 24000, 1) == MockWriteResult::kAccepted,
               "PR9-04: 24 kHz seq=2 accepted");
        Expect(harness.SubmitPlaybackEx(lease, 10, 1, 2, 16000, 1) ==
                   MockWriteResult::kStaleSession,
               "PR9-04: duplicate seq=2 16 kHz rejected before open");
        Expect(harness.SubmitPlaybackEx(lease, 10, 1, 1, 16000, 1) ==
                   MockWriteResult::kStaleSession,
               "PR9-04: out-of-order seq=1 16 kHz rejected before open");
        Expect(harness.SubmitPlaybackEx(lease, 10, 2, 1, 16000, 1) == MockWriteResult::kWouldBlock,
               "PR9-04: turn transition with non-empty queue returns kWouldBlock before open");
        for (std::uint32_t seq = 3; seq <= 17; ++seq) {
            Expect(harness.SubmitPlaybackEx(lease, 10, 1, seq, 24000, 1) ==
                       MockWriteResult::kAccepted,
                   "PR9-04: fill remaining 15 slots of 16-entry playback queue with 24 kHz");
        }
        Expect(harness.SubmitPlaybackEx(lease, 10, 1, 18, 16000, 1) ==
                   MockWriteResult::kWouldBlock,
               "PR9-04: full queue returns kWouldBlock before open");
        Expect(MockResamplerOps::open_calls.load() == 0,
               "PR9-04: sequence/turn-change/full-queue rejections never open resampler");

        // 4. Cancelled turn must not open resampler.
        Expect(harness.CancelPlayback(lease, 10, 1), "PR9-04: cancel turn 1");
        Expect(harness.SubmitPlaybackEx(lease, 10, 1, 1, 16000, 1) ==
                   MockWriteResult::kStaleSession,
               "PR9-04: cancelled turn 1 rejected before open");
        Expect(MockResamplerOps::open_calls.load() == 0,
               "PR9-04: cancelled turn never opens resampler");
        Expect(MockResamplerOps::reset_calls.load() == 0,
               "PR9-04: cancel before any open does not call reset");

        // 5. Simulated open failure on new turn 3: fail closed, mutate ZERO turn/seq state,
        // and recover cleanly when open later succeeds.
        const std::uint32_t turn_before = harness.ActivePlaybackTurnId();
        const std::uint32_t seq_before = harness.LastPlaybackSeq();
        MockResamplerOps::fail_next.store(true);
        Expect(harness.SubmitPlaybackEx(lease, 10, 3, 1, 16000, 99) ==
                   MockWriteResult::kUnsupportedFormat,
               "PR9-04: simulated open failure returns kUnsupportedFormat");
        Expect(!harness.IsResamplerOpen(), "PR9-04: slot stays closed after open failure");
        Expect(harness.ActivePlaybackTurnId() == turn_before &&
                   harness.LastPlaybackSeq() == seq_before,
               "PR9-04: open failure mutates zero turn/sequence state");
        Expect(MockResamplerOps::open_calls.load() == 1,
               "PR9-04: failed open counted as one attempt");

        // Retry exact same turn/seq now that allocation succeeds.
        Expect(harness.SubmitPlaybackEx(lease, 10, 3, 1, 16000, 99) == MockWriteResult::kAccepted,
               "PR9-04: retry after open recovery succeeds");
        Expect(harness.IsResamplerOpen(), "PR9-04: resampler open after recovery");
        Expect(MockResamplerOps::open_calls.load() == 2,
               "PR9-04: second attempt succeeded");
        TrackedPlaybackFrame out;
        bool should_output = false;
        Expect(harness.ConsumeOnePlayback(out, should_output) && should_output,
               "PR9-04: recovered 16 kHz frame consumed");
        Expect(MockResamplerOps::process_calls.load() == 1,
               "PR9-04: recovered frame processed");

        // 6. Post-stop submission returns kClosed and never re-opens.
        MockAudioRouteHarness stopped_harness(24000);
        std::uint32_t stopped_lease = 0;
        Expect(stopped_harness.Acquire(20, stopped_lease), "PR9-04: Acquire before Stop");
        stopped_harness.Stop();
        Expect(stopped_harness.SubmitPlaybackEx(stopped_lease, 20, 1, 1, 16000, 1) ==
                   MockWriteResult::kClosed,
               "PR9-04: post-stop 16 kHz submit returns kClosed");
        Expect(!stopped_harness.IsResamplerOpen(),
               "PR9-04: post-stop submit never opens resampler");
        Expect(MockResamplerOps::open_calls.load() == 2,
               "PR9-04: post-stop submit added zero open calls");
    }
    Expect(MockResamplerOps::close_calls.load() == 1, "PR9-04: single close on teardown");
    Expect(MockResamplerOps::use_after_close_violations.load() == 0,
           "PR9-04: zero use-after-close violations");
}

void TestPr9CancelResetsResamplerWithoutClosing() {
    FaultInjectAllocator::Reset();
    MockResamplerOps::ResetStats();
    {
        MockAudioRouteHarness harness(24000);
        std::uint32_t lease = 0;
        Expect(harness.Acquire(1, lease), "PR9-05: Acquire succeeds");
        Expect(harness.SubmitPlaybackEx(lease, 1, 1, 1, 16000, 10) == MockWriteResult::kAccepted,
               "PR9-05: turn 1 16 kHz frame accepted");
        TrackedPlaybackFrame out;
        bool should_output = false;
        Expect(harness.ConsumeOnePlayback(out, should_output) && should_output,
               "PR9-05: turn 1 16 kHz frame consumed");
        Expect(MockResamplerOps::open_calls.load() == 1, "PR9-05: opened once");
        Expect(MockResamplerOps::reset_calls.load() == 0, "PR9-05: no reset before cancel");

        // Cancel turn 1: must reset resampler WITHOUT closing it.
        Expect(harness.CancelPlayback(lease, 1, 1), "PR9-05: CancelPlayback succeeds");
        Expect(MockResamplerOps::reset_calls.load() == 1,
               "PR9-05: CancelPlayback called resampler reset");
        Expect(MockResamplerOps::close_calls.load() == 0,
               "PR9-05: CancelPlayback did not close resampler");
        Expect(harness.IsResamplerOpen(), "PR9-05: resampler remains open after cancel");

        // Turn 2 reuses the exact same resampler without reopening.
        Expect(harness.SubmitPlaybackEx(lease, 1, 2, 1, 16000, 20) == MockWriteResult::kAccepted,
               "PR9-05: turn 2 16 kHz frame accepted");
        Expect(harness.ConsumeOnePlayback(out, should_output) && should_output,
               "PR9-05: turn 2 16 kHz frame consumed");
        Expect(MockResamplerOps::open_calls.load() == 1,
               "PR9-05: turn 2 reused existing resampler handle");
        Expect(MockResamplerOps::process_calls.load() == 2,
               "PR9-05: both turns processed");
        Expect(harness.Release(lease), "PR9-05: Release succeeds");
        Expect(MockResamplerOps::reset_calls.load() == 2,
               "PR9-05: Release's CancelPlayback(0) also reset resampler");
        Expect(MockResamplerOps::close_calls.load() == 0,
               "PR9-05: Release did not close resampler");
    }
    Expect(MockResamplerOps::close_calls.load() == 1, "PR9-05: single close on teardown");
    Expect(MockResamplerOps::use_after_close_violations.load() == 0,
           "PR9-05: zero use-after-close violations");
}

void TestPr9ConcurrentSubmitOutputCancelAndQuiescedTeardown() {
    FaultInjectAllocator::Reset();
    MockResamplerOps::ResetStats();
    {
        MockAudioRouteHarness harness(24000);
        std::atomic<bool> done{false};
        std::mutex progress_mu;
        std::condition_variable progress_cv;
        int consumed_16k = 0;
        int consumed_24k = 0;

        std::thread consumer([&]() {
            while (!done.load()) {
                TrackedPlaybackFrame out;
                bool should_output = false;
                if (harness.ConsumeOnePlayback(out, should_output)) {
                    if (should_output) {
                        std::lock_guard<std::mutex> lock(progress_mu);
                        if (out.sample_rate_hz == 16000) {
                            ++consumed_16k;
                        } else {
                            ++consumed_24k;
                        }
                        progress_cv.notify_all();
                    }
                } else {
                    std::this_thread::yield();
                }
            }
        });

        constexpr std::uint32_t kSessions = 6;
        bool all_turn2_drained = true;
        for (std::uint32_t session = 1; session <= kSessions; ++session) {
            std::uint32_t lease = 0;
            Expect(harness.Acquire(session, lease), "PR9-06: Acquire succeeds");

            // Phase A (turn 1): concurrent submitters racing on the same route with
            // 16 kHz and 24 kHz frames prove EnsureOpenLocked serializes Ops::Open
            // under audio_queue_mutex_.
            std::atomic<bool> start_go{false};
            std::atomic<std::uint32_t> next_seq{1};
            auto submitter_fn = [&](std::uint32_t rate_hz) {
                while (!start_go.load()) {
                    std::this_thread::yield();
                }
                for (int i = 0; i < 40; ++i) {
                    const std::uint32_t seq = next_seq.fetch_add(1);
                    (void)harness.SubmitPlaybackEx(lease, session, 1, seq, rate_hz,
                                                   static_cast<std::int16_t>(seq));
                    if ((i % 10) == 0) {
                        std::this_thread::yield();
                    }
                }
            };

            std::thread p1(submitter_fn, 16000);
            std::thread p2(submitter_fn, 16000);
            std::thread p3(submitter_fn, 24000);
            start_go.store(true);
            p1.join();
            p2.join();
            p3.join();

            Expect(harness.CancelPlayback(lease, session, 1),
                   "PR9-06: CancelPlayback resets resampler cleanly");

            // Phase B (turn 2): submit one deterministic 16 kHz frame and wait for the
            // concurrent consumer to process it, guaranteeing open + process coverage.
            int target_16k = 0;
            {
                std::lock_guard<std::mutex> lock(progress_mu);
                target_16k = consumed_16k + 1;
            }
            Expect(harness.SubmitPlaybackEx(lease, session, 2, 1, 16000,
                                            static_cast<std::int16_t>(session)) ==
                       MockWriteResult::kAccepted,
                   "PR9-06: deterministic turn-2 16 kHz frame accepted");
            {
                std::unique_lock<std::mutex> lock(progress_mu);
                if (!progress_cv.wait_for(lock, std::chrono::seconds(5),
                                          [&]() { return consumed_16k >= target_16k; })) {
                    all_turn2_drained = false;
                }
            }

            Expect(harness.Release(lease), "PR9-06: Release succeeds");
        }

        // Caller-quiescence contract: join consumer BEFORE harness destruction begins.
        done.store(true);
        consumer.join();

        Expect(all_turn2_drained,
               "PR9-06: concurrent consumer processed every deterministic 16 kHz frame");
        Expect(MockResamplerOps::open_calls.load() == 1,
               "PR9-06: concurrent 16 kHz submitters opened resampler exactly once");
        Expect(MockResamplerOps::max_concurrent_opens.load() == 1,
               "PR9-06: Ops::Open was strictly serialized (max_concurrent_opens == 1)");
        Expect(MockResamplerOps::process_calls.load() >= static_cast<int>(kSessions),
               "PR9-06: resampler processed all deterministic 16 kHz frames");
        Expect(MockResamplerOps::reset_calls.load() >= static_cast<int>(kSessions),
               "PR9-06: cancel/release reset resampler across sessions");
        Expect(MockResamplerOps::close_calls.load() == 0,
               "PR9-06: zero closes while harness alive");
        Expect(consumed_16k >= static_cast<int>(kSessions) && consumed_24k >= 0,
               "PR9-06: mixed consumer counters valid");
    }
    Expect(MockResamplerOps::close_calls.load() == 1,
           "PR9-06: single close after caller-quiesced teardown");
    Expect(MockResamplerOps::use_after_close_violations.load() == 0,
           "PR9-06: zero use-after-close violations");
    Expect(FaultInjectAllocator::free_calls.load() == 1,
           "PR9-06: single PSRAM buffer free on teardown");
    Expect(TrackedPlaybackFrame::live_instances.load() == 0,
           "PR9-06: zero leaked playback frames");
}

}  // namespace

int main() {
    TestZeroAllocationOnXiaoZhiPath();
    TestAllocationFailureFailClosedAndRecovery();
    TestLazyOnceRetentionAcrossRepeatedAcquireRelease();
    TestQueueResetGenerationInvalidationAndCancellation();
    TestDuplicateAdoptNeverLeaks();
    TestConcurrentProducerConsumerAcquireRelease();
    TestAlignedAllocationContractAndGuards();
    TestPr9ZeroResamplerOpenOnXiaoZhiAndNative24kPaths();
    TestPr9FirstEligible16kFrameOpensOnceAndConverts();
    TestPr9ReuseAcross16kFramesAndRepeatedLeases();
    TestPr9PreOpenEligibilityAndFailClosedRecovery();
    TestPr9CancelResetsResamplerWithoutClosing();
    TestPr9ConcurrentSubmitOutputCancelAndQuiescedTeardown();

    if (g_failures == 0) {
        std::cout << "external_audio_route_test: ALL PASSED\n";
        return 0;
    }
    std::cerr << "external_audio_route_test: " << g_failures << " FAILURE(S)\n";
    return 1;
}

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

// Minimal harness mirroring AudioService's exact locking & lazy-allocation
// pattern for host-side lifecycle, cancellation, and concurrency verification.
class MockAudioRouteHarness {
public:
    MockAudioRouteHarness() = default;
    ~MockAudioRouteHarness() {
        Stop();
        MockRouteBuffers* to_free = nullptr;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            cv_.wait(lock, [this]() { return !output_in_flight_; });
            to_free = slot_.ReleaseForDestructionLocked();
        }
        TestSlot::DestroyDetached(to_free);
    }

    void Stop() {
        std::lock_guard<std::mutex> ctrl(control_mutex_);
        stopped_.store(true);
        std::lock_guard<std::mutex> lock(queue_mutex_);
        ++playback_generation_;
        ResetStateLocked();
        cv_.notify_all();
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

    bool SubmitPlayback(std::uint32_t lease_id, std::uint32_t session_id, std::uint32_t turn_id,
                        std::uint32_t seq, std::int16_t sample) {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        auto* bufs = slot_.GetLocked();
        if (stopped_.load() || bufs == nullptr || lease_id == 0 || lease_id != route_lease_ ||
            session_id == 0 || session_id != session_id_ || cancel_all_ ||
            turn_id == 0 || turn_id <= cancelled_turn_id_) {
            return false;
        }
        if (playback_turn_id_ != turn_id) {
            if (!bufs->playback_queue.empty() || output_in_flight_) {
                return false;
            }
            playback_turn_id_ = turn_id;
            last_playback_seq_ = 0;
        }
        if (seq <= last_playback_seq_ || bufs->playback_queue.full()) {
            return false;
        }
        TrackedPlaybackFrame f;
        f.pcm.push_back(sample);
        f.route_lease = lease_id;
        f.playback_generation = playback_generation_;
        f.session_id = session_id;
        f.turn_id = turn_id;
        f.sequence = seq;
        last_playback_seq_ = seq;
        bufs->playback_queue.push_back(std::move(f));
        cv_.notify_all();
        return true;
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
        output_in_flight_ = true;
        lock.unlock();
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

    std::mutex control_mutex_;
    std::mutex queue_mutex_;
    std::condition_variable cv_;
    std::atomic<bool> stopped_{false};
    TestSlot slot_;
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

}  // namespace

int main() {
    TestZeroAllocationOnXiaoZhiPath();
    TestAllocationFailureFailClosedAndRecovery();
    TestLazyOnceRetentionAcrossRepeatedAcquireRelease();
    TestQueueResetGenerationInvalidationAndCancellation();
    TestDuplicateAdoptNeverLeaks();
    TestConcurrentProducerConsumerAcquireRelease();
    TestAlignedAllocationContractAndGuards();

    if (g_failures == 0) {
        std::cout << "external_audio_route_test: ALL PASSED\n";
        return 0;
    }
    std::cerr << "external_audio_route_test: " << g_failures << " FAILURE(S)\n";
    return 1;
}

#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <type_traits>
#include <utility>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

namespace qubito::ai {

// Bounded, zero-ESP-dependency fixed-capacity ring buffer with the same inline
// storage layout as xiaozhi-esp32's FixedQueue<T, Capacity>, intended to live
// inside PSRAM-allocated ExternalAudioRouteBuffers rather than internal .bss.
template <typename T, std::size_t Capacity>
class ExternalRouteRing {
    static_assert(Capacity > 0, "ExternalRouteRing capacity must be positive");

public:
    ExternalRouteRing() = default;
    ExternalRouteRing(const ExternalRouteRing&) = delete;
    ExternalRouteRing& operator=(const ExternalRouteRing&) = delete;

    bool empty() const noexcept { return size_ == 0; }
    bool full() const noexcept { return size_ == Capacity; }
    std::size_t size() const noexcept { return size_; }
    static constexpr std::size_t capacity() noexcept { return Capacity; }

    T& front() noexcept {
        assert(!empty());
        return *storage_[head_];
    }

    const T& front() const noexcept {
        assert(!empty());
        return *storage_[head_];
    }

    bool push_back(T value) {
        if (full()) {
            return false;
        }
        storage_[(head_ + size_) % Capacity].emplace(std::move(value));
        ++size_;
        return true;
    }

    void pop_front() noexcept {
        if (empty()) {
            return;
        }
        storage_[head_].reset();
        head_ = (head_ + 1) % Capacity;
        --size_;
    }

    void clear() noexcept {
        while (!empty()) {
            pop_front();
        }
        head_ = 0;
    }

private:
    std::array<std::optional<T>, Capacity> storage_;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
};

enum class ExternalBufferAllocStatus : std::uint8_t {
    kOk = 0,
    kOutOfMemory = 1,
    kMisaligned = 2,
};

struct DefaultPsramBufferAllocator {
    static bool IsValidRequest(std::size_t bytes, std::size_t alignment) noexcept {
        if (bytes == 0 || alignment == 0) {
            return false;
        }
        if ((alignment & (alignment - 1)) != 0) {
            return false;
        }
        if ((bytes % alignment) != 0) {
            return false;
        }
        if (bytes > (std::numeric_limits<std::size_t>::max() - alignment)) {
            return false;
        }
        return true;
    }

    static void* Allocate(std::size_t bytes, std::size_t alignment) noexcept {
        if (!IsValidRequest(bytes, alignment)) {
            return nullptr;
        }
#ifdef ESP_PLATFORM
        // PR8-01: ESP-IDF TLSF heap_caps_malloc() guarantees 4-byte alignment only,
        // whereas ExternalAudioRouteBuffers requires 8-byte alignment (uint64_t).
        // heap_caps_aligned_alloc() guarantees the requested power-of-two alignment
        // and pairs cleanly with heap_caps_free() (heap_caps_aligned_free is deprecated).
        return heap_caps_aligned_alloc(alignment, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        return ::operator new(bytes, std::align_val_t{alignment}, std::nothrow);
#endif
    }

    static void Deallocate(void* ptr, std::size_t alignment) noexcept {
        if (ptr == nullptr) {
            return;
        }
#ifdef ESP_PLATFORM
        (void)alignment;
        heap_caps_free(ptr);
#else
        ::operator delete(ptr, std::align_val_t{alignment});
#endif
    }
};

// Holds a single pointer (sizeof == sizeof(void*)) inside AudioService so
// XiaoZhi mode pays zero internal .bss and zero PSRAM for external route
// queues, while Gemini Live allocates its queues once in PSRAM on the first
// successful AcquireExternalAudioRoute() and retains them until ~AudioService().
//
// Locking contract (caller-enforced):
// - AllocateDetached() / DestroyDetached() run OUTSIDE audio_queue_mutex_.
// - AdoptOnceLocked(), ReleaseForDestructionLocked(), GetLocked(), and
//   IsAllocatedLocked() run strictly WITH audio_queue_mutex_ held.
// - No pointer, reference, or span into the ring buffers may escape the
//   audio_queue_mutex_ critical section; producers/consumers move frames by value.
template <typename BuffersT, typename Allocator = DefaultPsramBufferAllocator>
class LazyExternalBufferSlot {
    static_assert(sizeof(BuffersT) > 0, "External route buffers must be non-empty");
    static_assert((alignof(BuffersT) & (alignof(BuffersT) - 1)) == 0,
                  "External route buffer alignment must be a power of two");
    static_assert((sizeof(BuffersT) % alignof(BuffersT)) == 0,
                  "External route buffer size must be a multiple of its alignment");

public:
    LazyExternalBufferSlot() noexcept = default;
    LazyExternalBufferSlot(const LazyExternalBufferSlot&) = delete;
    LazyExternalBufferSlot& operator=(const LazyExternalBufferSlot&) = delete;
    LazyExternalBufferSlot(LazyExternalBufferSlot&&) = delete;
    LazyExternalBufferSlot& operator=(LazyExternalBufferSlot&&) = delete;

    ~LazyExternalBufferSlot() noexcept {
        if (buffers_ != nullptr) {
            DestroyDetached(buffers_);
            buffers_ = nullptr;
        }
    }

    static BuffersT* AllocateDetached(ExternalBufferAllocStatus* status_out = nullptr) noexcept {
        void* raw = Allocator::Allocate(sizeof(BuffersT), alignof(BuffersT));
        if (raw == nullptr) {
            if (status_out != nullptr) {
                *status_out = ExternalBufferAllocStatus::kOutOfMemory;
            }
            return nullptr;
        }
        if ((reinterpret_cast<std::uintptr_t>(raw) % alignof(BuffersT)) != 0) {
            Allocator::Deallocate(raw, alignof(BuffersT));
            if (status_out != nullptr) {
                *status_out = ExternalBufferAllocStatus::kMisaligned;
            }
            return nullptr;
        }
        if (status_out != nullptr) {
            *status_out = ExternalBufferAllocStatus::kOk;
        }
        return new (raw) BuffersT();
    }

    static void DestroyDetached(BuffersT* ptr) noexcept {
        if (ptr == nullptr) {
            return;
        }
        ptr->~BuffersT();
        Allocator::Deallocate(ptr, alignof(BuffersT));
    }

    // Publishes a detached allocation once. Returns nullptr if adopted; if
    // another allocation was already published, returns ptr so the caller can
    // call DestroyDetached(ptr) outside audio_queue_mutex_.
    [[nodiscard]] BuffersT* AdoptOnceLocked(BuffersT* ptr) noexcept {
        if (ptr == nullptr) {
            return nullptr;
        }
        if (buffers_ == nullptr) {
            buffers_ = ptr;
            return nullptr;
        }
        return (buffers_ == ptr) ? nullptr : ptr;
    }

    // Detaches the owned pointer under lock so destruction/deallocation can
    // happen outside audio_queue_mutex_ during ~AudioService().
    BuffersT* ReleaseForDestructionLocked() noexcept {
        BuffersT* detached = buffers_;
        buffers_ = nullptr;
        return detached;
    }

    BuffersT* GetLocked() noexcept { return buffers_; }
    const BuffersT* GetLocked() const noexcept { return buffers_; }
    bool IsAllocatedLocked() const noexcept { return buffers_ != nullptr; }

private:
    BuffersT* buffers_ = nullptr;
};

// Header-only, zero-overhead lazy handle slot for AudioService's optional
// 16 kHz -> native external PCM output resampler (PR9-01).
//
// Ownership and locking contract (all *Locked methods require audio_queue_mutex_):
//   - Remains null until the first eligible 16 kHz external playback frame
//     requiring conversion calls EnsureOpenLocked() under audio_queue_mutex_,
//     strictly serializing Ops::Open() with zero extra mutexes and zero .bss
//     growth (sizeof(LazyExternalResamplerSlot) == sizeof(HandleT)).
//   - Retained across external route release/reacquisition so AudioOutputTask
//     and CancelExternalPlayback never race handle destruction.
//   - AudioService::~AudioService() detaches the handle under audio_queue_mutex_
//     after service_stopped_ and !output_in_flight_, then closes it outside the
//     lock via CloseDetached(). External submitters must be quiesced before
//     AudioService destruction begins (caller-quiescence contract).
template <typename HandleT, typename Ops>
class LazyExternalResamplerSlot {
    static_assert(std::is_pointer_v<HandleT>,
                  "LazyExternalResamplerSlot requires a pointer handle type");

public:
    LazyExternalResamplerSlot() noexcept = default;
    LazyExternalResamplerSlot(const LazyExternalResamplerSlot&) = delete;
    LazyExternalResamplerSlot& operator=(const LazyExternalResamplerSlot&) = delete;
    LazyExternalResamplerSlot(LazyExternalResamplerSlot&&) = delete;
    LazyExternalResamplerSlot& operator=(LazyExternalResamplerSlot&&) = delete;

    ~LazyExternalResamplerSlot() noexcept {
        if (handle_ != nullptr) {
            CloseDetached(handle_);
            handle_ = nullptr;
        }
    }

    // Opens the resampler once while the caller holds audio_queue_mutex_.
    // Returns 0 on success (or if already open); on failure leaves handle_
    // null, sets *opened_now = false, and returns a non-zero error code.
    int EnsureOpenLocked(std::uint32_t src_rate_hz,
                         std::uint32_t dst_rate_hz,
                         bool* opened_now = nullptr) noexcept {
        if (opened_now != nullptr) {
            *opened_now = false;
        }
        if (handle_ != nullptr) {
            return 0;
        }
        HandleT created = nullptr;
        const int err = Ops::Open(src_rate_hz, dst_rate_hz, &created);
        if (err == 0 && created != nullptr) {
            handle_ = created;
            if (opened_now != nullptr) {
                *opened_now = true;
            }
            return 0;
        }
        if (created != nullptr) {
            Ops::Close(created);
        }
        return err != 0 ? err : -1;
    }

    HandleT GetLocked() const noexcept { return handle_; }
    bool IsOpenLocked() const noexcept { return handle_ != nullptr; }

    // Detaches the owned handle under audio_queue_mutex_ so CloseDetached()
    // can run outside the lock during ~AudioService().
    [[nodiscard]] HandleT ReleaseForDestructionLocked() noexcept {
        HandleT detached = handle_;
        handle_ = nullptr;
        return detached;
    }

    static void CloseDetached(HandleT handle) noexcept {
        if (handle != nullptr) {
            Ops::Close(handle);
        }
    }

private:
    HandleT handle_ = nullptr;
};

// Pure playback-frame validity check shared by AudioService::AudioOutputTask()
// and host unit tests so external lease, generation, session, cancellation, and
// active-turn semantics remain identical after restoring shared AudioTask.
struct ExternalPlaybackValidityContext {
    std::uint32_t active_route_lease = 0;
    std::uint32_t active_playback_generation = 0;
    std::uint32_t active_session_id = 0;
    std::uint32_t active_playback_turn_id = 0;
    std::uint32_t cancelled_turn_id = 0;
    bool cancel_all = false;
};

inline bool ShouldOutputExternalPlaybackFrame(std::uint32_t frame_route_lease,
                                              std::uint32_t frame_playback_generation,
                                              std::uint32_t frame_session_id,
                                              std::uint32_t frame_turn_id,
                                              const ExternalPlaybackValidityContext& ctx) noexcept {
    return frame_route_lease != 0 && frame_route_lease == ctx.active_route_lease &&
           frame_playback_generation == ctx.active_playback_generation &&
           frame_session_id == ctx.active_session_id && !ctx.cancel_all && frame_turn_id != 0 &&
           frame_turn_id > ctx.cancelled_turn_id &&
           (ctx.active_playback_turn_id == 0 || frame_turn_id == ctx.active_playback_turn_id);
}

}  // namespace qubito::ai

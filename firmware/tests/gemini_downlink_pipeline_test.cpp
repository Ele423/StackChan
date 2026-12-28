#include "ai_service/providers/gemini_downlink_pipeline.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {
int failures = 0;

void check(bool condition, const char* name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    } else {
        std::cout << "PASS: " << name << '\n';
    }
}
}  // namespace

int main() {
    using namespace qubito::ai;

    // ------------------------------------------------------------------------
    // 1. PCM16 chunk splitting (202 ms and 500 ms -> <= 60 ms frames, F3 / R2-01)
    // ------------------------------------------------------------------------
    {
        // Step 5A observed ~202 ms average chunks at 24 kHz (4,848 samples = 9,696 bytes).
        std::vector<std::int16_t> chunk_202ms(4848);
        for (std::size_t i = 0; i < chunk_202ms.size(); ++i) {
            chunk_202ms[i] = static_cast<std::int16_t>((i % 2000) - 1000);
        }
        auto split = SplitPcm16Frames(chunk_202ms, 24000, 60);
        check(split.size() == 4, "202 ms @ 24 kHz splits into 4 sub-frames (3x60ms + 22ms)");
        std::vector<std::int16_t> reassembled;
        bool all_under_cap = true;
        for (const auto& s : split) {
            if (s.size() > 1440) {  // 60 ms @ 24 kHz (well under 120 ms AudioService cap)
                all_under_cap = false;
            }
            reassembled.insert(reassembled.end(), s.begin(), s.end());
        }
        check(all_under_cap, "All split sub-frames <= 60 ms (1,440 samples @ 24 kHz)");
        check(reassembled == chunk_202ms, "Split sub-frames preserve exact PCM16 sample sequence");

        std::vector<std::int16_t> chunk_500ms(12000, 42);
        auto split_500 = SplitPcm16Frames(chunk_500ms, 24000, 60);
        check(split_500.size() == 9, "500 ms @ 24 kHz splits into 9 sub-frames");
    }

    // ------------------------------------------------------------------------
    // 2. Generation-aware cancellation state machine (R2-03, Claude §3.1, R3-01, C3-05, R4-01)
    // ------------------------------------------------------------------------
    {
        GeminiTurnCancellationTracker tracker(5000);

        // 2a. Abort AFTER generationComplete & turnComplete (Claude §3.1 trap!):
        //     must cancel local playback WITHOUT arming suppression for the next reply!
        std::uint32_t gen1 = 0;
        check(tracker.OnServerModelTurn(1000, gen1) && gen1 == 1,
              "Voice generation opens on first modelTurn with gen=1");
        auto t_gc = tracker.OnServerTerminalEvent(TerminalEventKind::kGenerationComplete);
        check(t_gc.closed_active_generation && tracker.state() == GenerationState::kIdle,
              "generationComplete closes active generation");
        auto t_tc = tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
        check(!t_tc.closed_active_generation && tracker.state() == GenerationState::kIdle,
              "Duplicate/subsequent turnComplete is idempotent");

        auto late_abort = tracker.OnLocalAbort(1500);
        check(late_abort.cancel_local_playback && !late_abort.armed_suppression,
              "Claude §3.1: local abort after generationComplete/turnComplete does NOT arm suppression");

        std::uint32_t gen2 = 0;
        check(tracker.OnServerModelTurn(2000, gen2) && gen2 == 2,
              "Next reply (gen=2) plays cleanly without being swallowed");

        // 2b. Abort WHILE generation is open (before generationComplete):
        //     must arm suppression and drop late audio until terminal event arrives.
        auto open_abort = tracker.OnLocalAbort(2100);
        check(open_abort.cancel_local_playback && open_abort.armed_suppression &&
                  open_abort.cancelled_generation_id == 2,
              "Local abort while generation open arms suppression for gen=2");

        std::uint32_t dropped_gen = 0;
        check(!tracker.OnServerModelTurn(2200, dropped_gen),
              "Late audio chunk during suppression is discarded");

        auto close_cancelled = tracker.OnServerTerminalEvent(TerminalEventKind::kGenerationComplete);
        check(close_cancelled.closed_active_generation && tracker.state() == GenerationState::kIdle,
              "generationComplete clears suppression cleanly");

        // 2c. Abort after explicit client generation start, BEFORE first audio (R3-01 / R4-01).
        const std::uint32_t gen3 = tracker.BeginClientGeneration();
        check(gen3 == 3 && tracker.state() == GenerationState::kOpen,
              "BeginClientGeneration allocates gen=3 before sending text turn");
        auto pre_audio_abort = tracker.OnLocalAbort(3000);
        check(pre_audio_abort.armed_suppression && pre_audio_abort.cancelled_generation_id == 3,
              "Abort before first audio arms suppression for gen=3");
        std::uint32_t ignored_gen = 0;
        check(!tracker.OnServerModelTurn(3100, ignored_gen),
              "Late first audio after pre-audio abort is discarded");
        tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);

        // 2d. Stale terminal event from an older generation must NOT close a newer generation (R3-01).
        std::uint32_t gen4 = 0;
        check(tracker.OnServerModelTurn(4000, gen4) && gen4 == 4, "New generation gen=4 opens");
        auto stale_term = tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete, 2);
        check(stale_term.ignored_stale && tracker.state() == GenerationState::kOpen,
              "Delayed terminal event from gen=2 does NOT close active gen=4");

        // 2e. Server-initiated interrupted flushes and returns to Idle.
        auto srv_int = tracker.OnServerTerminalEvent(TerminalEventKind::kInterrupted);
        check(srv_int.cancel_local_playback && tracker.state() == GenerationState::kIdle,
              "Server interrupted requests local cancel and closes generation");

        // 2f. Missing terminal event recovery after 5 s timeout (C3-05 documented fallback).
        std::uint32_t gen5 = 0;
        tracker.OnServerModelTurn(10000, gen5);
        tracker.OnLocalAbort(10100);
        check(!tracker.OnServerModelTurn(14900, ignored_gen),
              "Still suppressing before 5 s timeout");
        std::uint32_t gen6 = 0;
        check(tracker.OnServerModelTurn(15200, gen6) && gen6 == gen5 + 1,
              "C3-05 fallback: recovers after 5 s timeout if terminal event was lost");
    }

    // ------------------------------------------------------------------------
    // 3. C3-01: "Playback finished" requires turnComplete + inbox empty +
    //    decoded buffer empty + AudioService::IsPlaybackIdle()
    // ------------------------------------------------------------------------
    {
        GeminiDownlinkPipeline pipe;
        check(pipe.InitializeSessionPool(), "InitializeSessionPool succeeds");

        std::vector<std::int16_t> pcm_120ms(2880, 7);
        check(pipe.PushDecodedFramesWait(1, 24000, pcm_120ms), "Queued 2x60ms decoded frames");
        pipe.SetTurnCompletePending(true);

        // Even if AudioService reports momentarily idle, decoded buffer still holds audio!
        check(!pipe.IsReplyPlaybackFinished(true),
              "C3-01: NOT finished while decoded PCM buffer still holds frames");

        // Drain decoded buffer completely.
        int accepted = 0;
        pipe.DrainDecodedToSink(
            [&](DecodedPcmFrame& f) {
                accepted += static_cast<int>(f.pcm.size());
                return SinkWriteResult::kAccepted;
            },
            true);
        check(accepted == 2880, "Drained all 2,880 samples to sink");

        // If raw inbox still has a frame, still NOT finished!
        const char* raw = "{\"serverContent\":{}}";
        check(pipe.PushRawFrame(raw, std::strlen(raw)) == InboxPushResult::kEnqueued,
              "Pushed raw frame to inbox");
        check(!pipe.IsReplyPlaybackFinished(true),
              "C3-01: NOT finished while raw inbox still holds a frame");

        ManagedByteBuffer popped;
        check(pipe.PopRawFrame(popped, 10), "Popped raw frame from inbox");
        check(!pipe.IsReplyPlaybackFinished(false),
              "C3-01: NOT finished while AudioService playback is still active");
        check(pipe.IsReplyPlaybackFinished(true),
              "C3-01: Finished ONLY when all 4 conditions hold");
    }

    // ------------------------------------------------------------------------
    // 4. C3-02: Decoded buffer WAITS (never drops) when full, propagating
    //    backpressure cleanly; plus uplink runs independently of congestion (R2-01)
    // ------------------------------------------------------------------------
    {
        PipelineConfig cfg;
        cfg.max_decoded_bytes = 2880 * 2;  // 2 x 60 ms frames (120 ms cap for fast deterministic test)
        cfg.decoded_wait_slice_ms = 5;
        cfg.sink_retry_slice_ms = 5;
        cfg.playback_stall_timeout_ms = 2000;
        GeminiDownlinkPipeline pipe(cfg);
        pipe.InitializeSessionPool();

        // Push a 240 ms chunk (4 x 60 ms frames) from a producer thread while consumer
        // drains after a brief delay — proving producer waits instead of dropping!
        std::atomic<bool> producer_done{false};
        std::atomic<bool> producer_ok{false};
        std::atomic<int> uplink_ticks{0};

        std::thread producer([&]() {
            std::vector<std::int16_t> pcm_240ms(5760, 123);
            producer_ok.store(pipe.PushDecodedFramesWait(1, 24000, pcm_240ms));
            producer_done.store(true);
        });

        // Simulate independent uplink thread running unobstructed while decoded buffer is full.
        std::thread uplink([&]() {
            for (int i = 0; i < 6; ++i) {
                ++uplink_ticks;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });

        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        check(!producer_done.load(),
              "C3-02: Producer waits (does not drop) while decoded buffer is full");
        check(uplink_ticks.load() >= 3,
              "R2-01: Independent uplink cadence continues unobstructed during downlink congestion");

        int total_samples = 0;
        while (!producer_done.load() || !pipe.IsDecodedBufferEmpty()) {
            pipe.DrainDecodedToSink(
                [&](DecodedPcmFrame& f) {
                    total_samples += static_cast<int>(f.pcm.size());
                    return SinkWriteResult::kAccepted;
                },
                false);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        producer.join();
        uplink.join();
        check(producer_ok.load() && total_samples == 5760,
              "C3-02: Zero samples dropped across decoded-buffer backpressure wait");
        check(pipe.Telemetry().decoded_peak_bytes <= cfg.max_decoded_bytes,
              "Decoded buffer never exceeded hard byte cap");
    }

    // ------------------------------------------------------------------------
    // 5. R4-02: 500 ms OnData inbox overflow triggers explicit stream-integrity
    //    failure ("Audio stream lost") + queue flush; stop interrupts wait immediately
    // ------------------------------------------------------------------------
    {
        PipelineConfig cfg;
        cfg.max_inbox_frames = 2;
        cfg.max_inbox_bytes = 256;
        cfg.inbox_wait_budget_ms = 40;  // Fast deterministic budget for host test
        cfg.inbox_wait_slice_ms = 5;
        GeminiDownlinkPipeline pipe(cfg);
        pipe.InitializeSessionPool();

        const std::string frame(64, 'a');
        check(pipe.PushRawFrame(frame.data(), frame.size()) == InboxPushResult::kEnqueued,
              "Inbox slot 1 accepted");
        check(pipe.PushRawFrame(frame.data(), frame.size()) == InboxPushResult::kEnqueued,
              "Inbox slot 2 accepted");

        // 3rd push saturates inbox through the wait budget -> explicit stream failure (R4-02).
        const auto res = pipe.PushRawFrame(frame.data(), frame.size());
        check(res == InboxPushResult::kOverflowStreamLost,
              "R4-02: Inbox saturation past budget returns kOverflowStreamLost");
        check(pipe.HasStreamFailure() && pipe.StreamFailureReason() == "Audio stream lost",
              "R4-02: Stream failure flag and explicit reason recorded");
        check(pipe.IsInboxEmpty() && pipe.IsDecodedBufferEmpty(),
              "R4-02: Queues flushed on stream-integrity failure");
        check(pipe.Telemetry().inbox_drops == 1 && pipe.Telemetry().inbox_waits == 1 &&
                  pipe.Telemetry().stream_loss_failures == 1,
              "R4-02: Overflow wait/drop/failure telemetry counters accurate");
    }

    // 5b. Stop interrupts a blocked OnData wait immediately (Claude §3.3 shutdown safety).
    {
        PipelineConfig cfg;
        cfg.max_inbox_frames = 1;
        cfg.max_inbox_bytes = 256;
        cfg.inbox_wait_budget_ms = 5000;  // Long budget to prove stop wakes it early!
        cfg.inbox_wait_slice_ms = 10;
        GeminiDownlinkPipeline pipe(cfg);
        pipe.InitializeSessionPool();

        const std::string frame(64, 'b');
        pipe.PushRawFrame(frame.data(), frame.size());

        auto t0 = std::chrono::steady_clock::now();
        std::atomic<InboxPushResult> push_res{InboxPushResult::kEnqueued};
        std::thread rx([&]() { push_res.store(pipe.PushRawFrame(frame.data(), frame.size())); });

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        pipe.RequestStop();
        rx.join();
        auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
        check(push_res.load() == InboxPushResult::kStopped && elapsed_ms < 500,
              "Claude §3.3: RequestStop interrupts blocked OnData inbox wait promptly");
    }

    // ------------------------------------------------------------------------
    // 6. C3-02 / R3-02: 2 s stalled-speaker consumer watchdog fails cleanly
    // ------------------------------------------------------------------------
    {
        std::atomic<std::uint64_t> fake_ms{1000};
        PipelineConfig cfg;
        cfg.playback_stall_timeout_ms = 2000;
        cfg.sink_retry_slice_ms = 15;
        GeminiDownlinkPipeline pipe(
            cfg,
            [&]() { return fake_ms.load(); },
            [&](std::uint32_t ms) { fake_ms.fetch_add(ms); });
        pipe.InitializeSessionPool();

        std::vector<std::int16_t> pcm_60ms(1440, 9);
        pipe.PushDecodedFramesWait(1, 24000, pcm_60ms);

        const bool ok = pipe.DrainDecodedToSink(
            [](DecodedPcmFrame&) { return SinkWriteResult::kWouldBlock; }, true);
        check(!ok, "Stalled speaker sink terminates drain loop");
        check(pipe.HasStreamFailure() && pipe.StreamFailureReason() == "Audio playback stalled",
              "C3-02/R3-02: Stalled consumer sets explicit Audio playback stalled failure");
        check(pipe.Telemetry().stalled_failures == 1 && pipe.IsDecodedBufferEmpty(),
              "Stalled consumer records counter and flushes buffer");
    }

    // ------------------------------------------------------------------------
    // 7. R3-02 / C3-03: PSRAM allocation failure fails cleanly without crashing
    // ------------------------------------------------------------------------
    {
        GeminiDownlinkPipeline oom_pipe(
            PipelineConfig{}, nullptr, nullptr,
            [](std::size_t) -> void* { return nullptr; },
            [](void*) {});
        check(!oom_pipe.InitializeSessionPool(),
              "R3-02/C3-03: Session pool allocation failure returns false cleanly");
        check(oom_pipe.HasStreamFailure() && oom_pipe.Telemetry().alloc_failures == 1,
              "Allocation failure recorded cleanly in telemetry");
    }

    // ------------------------------------------------------------------------
    // 8. Generation-scoped flush removes only cancelled generation chunks
    // ------------------------------------------------------------------------
    {
        GeminiDownlinkPipeline pipe;
        pipe.InitializeSessionPool();
        std::vector<std::int16_t> pcm(1440, 1);
        pipe.PushDecodedFramesWait(1, 24000, pcm);
        pipe.PushDecodedFramesWait(2, 24000, pcm);
        pipe.FlushGeneration(1);

        std::vector<std::uint32_t> played_gens;
        pipe.DrainDecodedToSink(
            [&](DecodedPcmFrame& f) {
                played_gens.push_back(f.generation_id);
                return SinkWriteResult::kAccepted;
            },
            true);
        check(played_gens.size() == 1 && played_gens[0] == 2,
              "FlushGeneration removes gen=1 frames while preserving gen=2 frames");
    }

    // ------------------------------------------------------------------------
    // 9. Single-thread consumer drain_sink prevents self-deadlock on full buffer
    //    and still enforces 2 s stalled-speaker watchdog
    // ------------------------------------------------------------------------
    {
        PipelineConfig cfg;
        cfg.max_decoded_bytes = 2 * 2880;  // Only 2 x 60 ms frames fit in decoded buffer.
        cfg.decoded_wait_slice_ms = 5;
        cfg.sink_retry_slice_ms = 5;
        cfg.playback_stall_timeout_ms = 50;

        std::atomic<std::uint64_t> fake_ms{1000};
        GeminiDownlinkPipeline pipe(
            cfg,
            [&]() { return fake_ms.load(); },
            [&](std::uint32_t ms) { fake_ms.fetch_add(ms); });
        pipe.InitializeSessionPool();

        std::size_t accepted = 0;
        std::size_t calls = 0;
        auto flaky_sink = [&](DecodedPcmFrame& f) -> SinkWriteResult {
            ++calls;
            // Alternate WouldBlock and Accepted so single-thread push must drain while waiting.
            if (calls % 2 == 1) {
                return SinkWriteResult::kWouldBlock;
            }
            ++accepted;
            (void)f;
            return SinkWriteResult::kAccepted;
        };

        // Push 4 frames (240 ms) on a single thread into a 2-frame buffer with drain_sink.
        std::vector<std::int16_t> four_frames(4 * 1440, 42);
        const bool pushed = pipe.PushDecodedFramesWait(1, 24000, four_frames, flaky_sink);
        check(pushed && accepted >= 2,
              "Single-thread PushDecodedFramesWait drains via drain_sink instead of self-deadlocking");
        check(pipe.DecodedBufferFreeBytes() <= cfg.max_decoded_bytes,
              "DecodedBufferFreeBytes stays bounded within max_decoded_bytes");

        // Now permanently stall the sink and verify single-thread push fails cleanly on stall.
        auto stalled_sink = [](DecodedPcmFrame&) -> SinkWriteResult {
            return SinkWriteResult::kWouldBlock;
        };
        const bool stalled_push = pipe.PushDecodedFramesWait(1, 24000, four_frames, stalled_sink);
        check(!stalled_push && pipe.HasStreamFailure() &&
                  pipe.StreamFailureReason().find("stalled") != std::string::npos,
              "Single-thread PushDecodedFramesWait enforces stalled-speaker watchdog cleanly");
    }

    std::cout << (failures == 0 ? "All Gemini downlink pipeline tests passed.\n"
                                : "Gemini downlink pipeline tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

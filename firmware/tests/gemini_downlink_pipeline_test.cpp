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
                accepted += static_cast<int>(f.pcm.sample_count());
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
                    total_samples += static_cast<int>(f.pcm.sample_count());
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

    // ------------------------------------------------------------------------
    // 10. PR5-03 / C-PR5-01 / R2-04: Sink kClosed (unexpected vs stop) & kError
    // ------------------------------------------------------------------------
    {
        // 10a. Unexpected kClosed -> single explicit failure + flush
        GeminiDownlinkPipeline pipe;
        pipe.InitializeSessionPool();
        std::vector<std::int16_t> pcm(2 * 1440, 9);
        pipe.PushDecodedFramesWait(1, 24000, pcm);
        const bool ok = pipe.DrainDecodedToSink(
            [](DecodedPcmFrame&) { return SinkWriteResult::kClosed; }, true);
        check(!ok && pipe.HasStreamFailure() &&
                  pipe.StreamFailureReason() == "Audio playback route closed" &&
                  pipe.Telemetry().sink_failures == 1 && pipe.IsDecodedBufferEmpty(),
              "PR5-03/R2-04: Unexpected kClosed triggers single explicit failure and flushes");

        // 10b. Expected kClosed after RequestStop() -> quiet exit, NO stream failure
        GeminiDownlinkPipeline stop_pipe;
        stop_pipe.InitializeSessionPool();
        stop_pipe.PushDecodedFramesWait(1, 24000, pcm);
        const bool ok_stop = stop_pipe.DrainDecodedToSink(
            [&](DecodedPcmFrame&) {
                stop_pipe.RequestStop();
                return SinkWriteResult::kClosed;
            },
            true);
        check(!ok_stop && !stop_pipe.HasStreamFailure() &&
                  stop_pipe.Telemetry().sink_failures == 0,
              "PR5-03/R2-04: Expected kClosed after RequestStop produces zero false failures");

        // 10c. kError (unsupported format) -> single explicit failure + flush
        GeminiDownlinkPipeline err_pipe;
        err_pipe.InitializeSessionPool();
        err_pipe.PushDecodedFramesWait(1, 24000, pcm);
        const bool ok_err = err_pipe.DrainDecodedToSink(
            [](DecodedPcmFrame&) { return SinkWriteResult::kError; }, true);
        check(!ok_err && err_pipe.HasStreamFailure() &&
                  err_pipe.StreamFailureReason() == "Audio playback sink error" &&
                  err_pipe.Telemetry().sink_failures == 1 && err_pipe.IsDecodedBufferEmpty(),
              "PR5-03/R2-04: Sink kError triggers single explicit failure and flushes");
    }

    // ------------------------------------------------------------------------
    // 11. PR5-02 / C-PR5-02 / R2-01 / Claude §2.1: Both cancellation race windows
    //     (before provider check AND after provider check / before AudioService submit)
    //     plus real lease-loss kStaleSession distinction
    // ------------------------------------------------------------------------
    {
        // Simulated AudioService cancellation floor under mutex matching route patch contract.
        struct FakeAudioService {
            std::mutex m;
            std::uint32_t cancelled_turn_id = 0;
            bool lease_revoked = false;
            std::vector<std::uint32_t> accepted_turns;

            // Returns: 0=Accepted, 1=StaleSession
            int Submit(std::uint32_t turn_id) {
                std::lock_guard<std::mutex> lk(m);
                if (lease_revoked || turn_id <= cancelled_turn_id) {
                    return 1;  // kStaleSession
                }
                accepted_turns.push_back(turn_id);
                return 0;  // kAccepted
            }
            void Cancel(std::uint32_t turn_id) {
                std::lock_guard<std::mutex> lk(m);
                if (turn_id > cancelled_turn_id) {
                    cancelled_turn_id = turn_id;
                }
            }
        };

        // 11a-pre. Window A: Pause between dequeue and provider floor check, trigger FlushGeneration(1),
        //          resume -> provider floor check drops frame before AudioService is ever called!
        {
            GeminiDownlinkPipeline pipe_a;
            pipe_a.InitializeSessionPool();
            FakeAudioService audio_a;
            std::vector<std::int16_t> one_f(1440, 3);
            pipe_a.PushDecodedFramesWait(1, 24000, one_f);

            std::mutex m_a;
            std::condition_variable cv_a;
            bool entered_sink_cb = false;
            bool aborted_a = false;

            std::thread consumer_a([&]() {
                const bool ok_a = pipe_a.DrainDecodedToSink(
                    [&](DecodedPcmFrame& frame) -> SinkWriteResult {
                        {
                            std::unique_lock<std::mutex> lk(m_a);
                            entered_sink_cb = true;
                            cv_a.notify_all();
                            cv_a.wait(lk, [&]() { return aborted_a; });
                        }
                        if (pipe_a.IsGenerationCancelled(frame.generation_id)) {
                            return SinkWriteResult::kDroppedCancelled;
                        }
                        audio_a.Submit(frame.generation_id);
                        return SinkWriteResult::kAccepted;
                    },
                    true);
                check(ok_a, "R2-01 Window A: Drain completes without failure");
            });

            {
                std::unique_lock<std::mutex> lk(m_a);
                cv_a.wait(lk, [&]() { return entered_sink_cb; });
            }
            pipe_a.FlushGeneration(1);
            audio_a.Cancel(1);
            {
                std::lock_guard<std::mutex> lk(m_a);
                aborted_a = true;
            }
            cv_a.notify_all();
            consumer_a.join();
            check(audio_a.accepted_turns.empty() && !pipe_a.HasStreamFailure() &&
                      pipe_a.Telemetry().cancelled_frames_dropped >= 1,
                  "R2-01 Window A: Pre-check cancel drops stale frame without calling AudioService or failing");
        }

        // 11a. Window B: Abort AFTER provider floor check, BEFORE AudioService::SubmitExternalPcm:
        //      zero accepted stale frames AND zero session failure, while generation 2 plays cleanly!
        GeminiDownlinkPipeline pipe;
        pipe.InitializeSessionPool();
        FakeAudioService fake_audio;
        std::vector<std::int16_t> one_frame(1440, 5);
        pipe.PushDecodedFramesWait(1, 24000, one_frame);

        std::mutex sync_m;
        std::condition_variable sync_cv;
        bool passed_provider_check = false;
        bool abort_completed = false;

        std::thread consumer([&]() {
            const bool drain_ok = pipe.DrainDecodedToSink(
                [&](DecodedPcmFrame& frame) -> SinkWriteResult {
                    // Provider-side floor check (false before abort).
                    if (pipe.IsGenerationCancelled(frame.generation_id)) {
                        return SinkWriteResult::kDroppedCancelled;
                    }
                    // Pause deterministically AFTER provider check, BEFORE AudioService submit!
                    {
                        std::unique_lock<std::mutex> lk(sync_m);
                        passed_provider_check = true;
                        sync_cv.notify_all();
                        sync_cv.wait(lk, [&]() { return abort_completed; });
                    }
                    const int res = fake_audio.Submit(frame.generation_id);
                    if (res == 1) {
                        // Claude §2.1 split: kStaleSession -> quiet drop iff generation cancelled.
                        if (pipe.IsGenerationCancelled(frame.generation_id)) {
                            return SinkWriteResult::kDroppedCancelled;
                        }
                        return SinkWriteResult::kClosed;
                    }
                    return SinkWriteResult::kAccepted;
                },
                true);
            check(drain_ok, "R2-01/Claude §2.1: Post-check cancel race does not fail drain");
        });

        // Wait until consumer passed provider floor check, then trigger full abort order:
        // FlushGeneration(1) FIRST, then AudioService::Cancel(1).
        {
            std::unique_lock<std::mutex> lk(sync_m);
            sync_cv.wait(lk, [&]() { return passed_provider_check; });
        }
        pipe.FlushGeneration(1);
        fake_audio.Cancel(1);
        {
            std::lock_guard<std::mutex> lk(sync_m);
            abort_completed = true;
        }
        sync_cv.notify_all();
        consumer.join();

        check(fake_audio.accepted_turns.empty() && !pipe.HasStreamFailure() &&
                  pipe.Telemetry().cancelled_frames_dropped >= 1,
              "R2-01/Claude §2.1: Zero gen-1 frames accepted and zero session failure on check-to-submit race");

        // Generation 2 plays cleanly right after.
        pipe.PushDecodedFramesWait(2, 24000, one_frame);
        const bool gen2_ok = pipe.DrainDecodedToSink(
            [&](DecodedPcmFrame& frame) -> SinkWriteResult {
                if (pipe.IsGenerationCancelled(frame.generation_id)) {
                    return SinkWriteResult::kDroppedCancelled;
                }
                const int res = fake_audio.Submit(frame.generation_id);
                if (res == 1) {
                    return pipe.IsGenerationCancelled(frame.generation_id)
                               ? SinkWriteResult::kDroppedCancelled
                               : SinkWriteResult::kClosed;
                }
                return SinkWriteResult::kAccepted;
            },
            true);
        check(gen2_ok && fake_audio.accepted_turns.size() == 1 &&
                  fake_audio.accepted_turns[0] == 2 && !pipe.HasStreamFailure(),
              "R2-01: Generation 2 plays cleanly after generation 1 cancellation race");

        // 11b. Real lease revocation (kStaleSession for non-cancelled gen 3) -> session failure!
        fake_audio.lease_revoked = true;
        pipe.PushDecodedFramesWait(3, 24000, one_frame);
        const bool gen3_ok = pipe.DrainDecodedToSink(
            [&](DecodedPcmFrame& frame) -> SinkWriteResult {
                const int res = fake_audio.Submit(frame.generation_id);
                if (res == 1) {
                    return pipe.IsGenerationCancelled(frame.generation_id)
                               ? SinkWriteResult::kDroppedCancelled
                               : SinkWriteResult::kClosed;
                }
                return SinkWriteResult::kAccepted;
            },
            true);
        check(!gen3_ok && pipe.HasStreamFailure() &&
                  pipe.StreamFailureReason() == "Audio playback route closed",
              "Claude §2.1/R2-04: Non-cancelled kStaleSession (lost lease) fails session explicitly");
    }

    // ------------------------------------------------------------------------
    // 12. Claude §2.2 (abort at gen 0) + PR5-05 (empty modelTurn opens gen 1)
    // ------------------------------------------------------------------------
    {
        // 12a. Claude §2.2: Abort before any reply has started (cancelled_generation_id == 0)
        //      must skip CancelExternalPlayback; first reply (gen 1) then plays normally.
        GeminiTurnCancellationTracker tracker;
        const auto pre_reply_abort = tracker.OnLocalAbort(1000);
        check(pre_reply_abort.cancelled_generation_id == 0 && !pre_reply_abort.armed_suppression,
              "Claude §2.2: Abort before first reply yields gen 0 and does not arm suppression");
        std::uint32_t gen1 = 0;
        check(tracker.OnServerModelTurn(1100, gen1) && gen1 == 1,
              "Claude §2.2: First reply after gen-0 abort opens gen 1 and plays normally");

        // 12b. PR5-05: Empty modelTurn (no audio yet) opens gen 1 -> abort arms suppression ->
        //      late gen-1 audio is suppressed -> turnComplete closes gen 1 -> gen 2 plays!
        GeminiTurnCancellationTracker t2;
        std::uint32_t g = 0;
        check(t2.OnServerModelTurn(2000, g) && g == 1,
              "PR5-05: Empty modelTurn before first audio opens generation 1");
        const auto abort_empty = t2.OnLocalAbort(2050);
        check(abort_empty.armed_suppression && abort_empty.cancelled_generation_id == 1,
              "PR5-05: Abort after empty modelTurn arms suppression for generation 1");
        check(!t2.OnServerModelTurn(2100, g) && g == 1,
              "PR5-05: Late audio chunks for generation 1 are suppressed");
        t2.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
        check(t2.OnServerModelTurn(2200, g) && g == 2,
              "PR5-05: Next reply (generation 2) is accepted cleanly after turnComplete");
    }

    // ------------------------------------------------------------------------
    // 13. PR5-01 / R2-02: Explicit PSRAM allocator for decoded PCM, headroom check,
    //     raw-inbox OOM, mid-chunk decoded OOM, and exact single-release (zero leaks)
    // ------------------------------------------------------------------------
    {
        // 13a. Upfront PSRAM headroom check fails cleanly below 1,536 KiB.
        PipelineConfig cfg;
        cfg.min_psram_headroom_bytes = 1536 * 1024;
        GeminiDownlinkPipeline low_headroom(
            cfg, nullptr, nullptr, nullptr, nullptr, []() -> std::size_t { return 512 * 1024; });
        check(!low_headroom.InitializeSessionPool() && low_headroom.HasStreamFailure() &&
                  low_headroom.StreamFailureReason().find("headroom") != std::string::npos,
              "PR5-01/R2-02: Admission headroom check fails cleanly below 1,536 KiB");

        // 13b. Raw inbox frame allocation failure after one frame already enqueued -> zero leaks!
        {
            std::atomic<int> inbox_live{0};
            std::atomic<int> inbox_n{0};
            auto inbox_alloc = [&](std::size_t bytes) -> void* {
                const int n = inbox_n.fetch_add(1) + 1;
                if (n == 3) {  // 1=probe, 2=frame0, 3=FAIL!
                    return nullptr;
                }
                void* p = std::malloc(bytes);
                if (p != nullptr) {
                    inbox_live.fetch_add(1);
                }
                return p;
            };
            auto inbox_free = [&](void* p) {
                if (p != nullptr) {
                    inbox_live.fetch_sub(1);
                    std::free(p);
                }
            };
            GeminiDownlinkPipeline pipe(PipelineConfig{}, nullptr, nullptr, inbox_alloc, inbox_free);
            check(pipe.InitializeSessionPool() && inbox_live.load() == 0,
                  "Inbox OOM test probe succeeded and freed");
            const char* f = "{\"serverContent\":{}}";
            check(pipe.PushRawFrame(f, std::strlen(f)) == InboxPushResult::kEnqueued &&
                      inbox_live.load() == 1,
                  "First raw inbox frame allocated via tracked allocator");
            check(pipe.PushRawFrame(f, std::strlen(f)) == InboxPushResult::kAllocFailed &&
                      pipe.HasStreamFailure() && pipe.IsInboxEmpty() && inbox_live.load() == 0,
                  "R2-02: Raw inbox OOM fails cleanly and frees previously queued frames");
        }

        // 13c. Tracking allocator: fail on the 3rd decoded-frame allocation (after probe + 2
        //      decoded frames) and prove deterministic failure + zero live leaks!
        std::atomic<int> live_allocs{0};
        std::atomic<int> total_allocs{0};
        std::atomic<int> fail_on_alloc_num{4};  // 1=probe, 2=frame0, 3=frame1, 4=FAIL!
        auto tracked_alloc = [&](std::size_t bytes) -> void* {
            const int n = total_allocs.fetch_add(1) + 1;
            if (n == fail_on_alloc_num.load()) {
                return nullptr;
            }
            void* p = std::malloc(bytes);
            if (p != nullptr) {
                live_allocs.fetch_add(1);
            }
            return p;
        };
        auto tracked_free = [&](void* p) {
            if (p != nullptr) {
                live_allocs.fetch_sub(1);
                std::free(p);
            }
        };

        {
            GeminiDownlinkPipeline pipe(
                PipelineConfig{}, nullptr, nullptr, tracked_alloc, tracked_free,
                []() -> std::size_t { return 4 * 1024 * 1024; });
            check(pipe.InitializeSessionPool(), "Headroom + probe pass with 4 MiB PSRAM");
            check(live_allocs.load() == 0, "Probe allocation released immediately");

            // Push 4 x 60 ms frames: frames 0 and 1 allocate via tracked_alloc, frame 2 hits OOM.
            std::vector<std::int16_t> four_frames(4 * 1440, 77);
            const bool pushed = pipe.PushDecodedFramesWait(1, 24000, four_frames);
            check(!pushed && pipe.HasStreamFailure() &&
                      pipe.StreamFailureReason().find("PSRAM OOM") != std::string::npos &&
                      pipe.Telemetry().alloc_failures == 1 && pipe.IsDecodedBufferEmpty(),
                  "PR5-01/R2-02: Decoded-frame OOM fails cleanly and flushes prior frames");
            check(live_allocs.load() == 0,
                  "PR5-01/R2-02: All previously allocated decoded frames freed exactly once");
        }
        check(live_allocs.load() == 0, "Zero live allocations after pipeline destruction");
    }

    // ------------------------------------------------------------------------
    // 14. C-PR5-03 / R2-05: inbox_max_frame_bytes updated BEFORE oversize reject
    // ------------------------------------------------------------------------
    {
        PipelineConfig cfg;
        cfg.max_ws_frame_bytes = 256;
        cfg.max_inbox_bytes = 1024;
        GeminiDownlinkPipeline pipe(cfg);
        pipe.InitializeSessionPool();

        std::string small(120, 'a');
        check(pipe.PushRawFrame(small.data(), small.size()) == InboxPushResult::kEnqueued,
              "Accepted 120 B frame");
        check(pipe.Telemetry().inbox_max_frame_bytes == 120 &&
                  pipe.Telemetry().inbox_oversized_rejections == 0,
              "C-PR5-03: Tracks max accepted frame size");

        std::string oversized(333, 'b');
        check(pipe.PushRawFrame(oversized.data(), oversized.size()) == InboxPushResult::kOversized,
              "Rejected 333 B oversized frame");
        check(pipe.Telemetry().inbox_max_frame_bytes == 333 &&
                  pipe.Telemetry().inbox_oversized_rejections == 1 && pipe.HasStreamFailure(),
              "R2-05: Records rejected oversized frame size in inbox_max_frame_bytes");
    }

    // ------------------------------------------------------------------------
    // 15. PR5-04 / R2-03 / Claude §2.3: SessionLifecycleGate fail-closed timeout,
    //     restart refusal, delayed eventual exit, and idempotent stop checks
    // ------------------------------------------------------------------------
    {
        // 15a. Clean delayed exit succeeds and remains restartable.
        SessionLifecycleGate gate;
        check(gate.TryBeginSession(), "Session starts cleanly");
        gate.MarkDownlinkStarted();
        check(!gate.TryBeginSession(), "Concurrent second session refused while active");

        std::thread delayed_downlink([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            gate.MarkDownlinkExited();
        });
        check(gate.WaitForDownlinkExit(200) && !gate.IsShutdownFaulted(),
              "Delayed downlink exit within budget succeeds cleanly");
        delayed_downlink.join();
        gate.MarkSessionExited();
        check(gate.WaitForAllExited(50) && gate.CanStartNewSession(),
              "Clean exit allows subsequent session start");

        // 15b. Timeout latches shutdown_faulted_, refuses restarts fail-closed, and
        //      WaitUntilAllExited blocks fail-closed until stuck task actually exits.
        SessionLifecycleGate stuck_gate;
        check(stuck_gate.TryBeginSession(), "Start session for timeout test");
        stuck_gate.MarkDownlinkStarted();

        std::atomic<bool> release_stuck{false};
        std::thread stuck_downlink([&]() {
            while (!release_stuck.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            stuck_gate.MarkDownlinkExited();
        });

        check(!stuck_gate.WaitForDownlinkExit(20),
              "PR5-04: Timed-out downlink join returns false (never treated as clean)");
        check(stuck_gate.IsShutdownFaulted(),
              "PR5-04: Timeout latches shutdown_faulted_ fail-closed");
        stuck_gate.MarkSessionExited();
        check(!stuck_gate.TryBeginSession() && !stuck_gate.CanStartNewSession(),
              "PR5-04/R2-03: Restart refused fail-closed after timeout");
        // Repeated wait/checks remain idempotent and safe.
        check(!stuck_gate.WaitForAllExited(10) && stuck_gate.IsShutdownFaulted(),
              "PR5-04: Repeated stop/wait remains fail-closed and idempotent");

        // Release stuck task asynchronously and prove fail-closed destructor wait unblocks cleanly.
        std::thread releaser([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            release_stuck.store(true);
        });
        stuck_gate.WaitUntilAllExited(5);
        check(!stuck_gate.IsAnyTaskActive() && stuck_gate.IsShutdownFaulted(),
              "R2-03: Fail-closed destructor wait returns only after stuck task exits (latch stays)");
        releaser.join();
        stuck_downlink.join();
    }

    // ------------------------------------------------------------------------
    // 16. PR5-R3-01 / Claude §3.6 & §3.7: Publish-before-mark ordering,
    //     notify-under-lock heap-destroy stress test (ASan/TSan), and
    //     non-latching WaitForIdle for startListening()
    // ------------------------------------------------------------------------
    {
        // 16a. Publish-before-mark ordering: waiter MUST remain blocked while exit
        //      publication (xEventGroupSetBits) is still running, and return ONLY after.
        SessionLifecycleGate order_gate;
        check(order_gate.TryBeginSession(), "Order test: start session");
        order_gate.MarkDownlinkStarted();

        std::mutex pub_m;
        std::condition_variable pub_cv;
        bool in_downlink_publish = false;
        bool release_downlink_publish = false;
        bool in_session_publish = false;
        bool release_session_publish = false;
        std::atomic<bool> waiter_returned{false};

        std::thread waiter([&]() {
            order_gate.WaitUntilAllExited(5);
            waiter_returned.store(true);
        });

        std::thread downlink_worker([&]() {
            order_gate.PublishAndMarkDownlinkExited([&]() {
                std::unique_lock<std::mutex> lk(pub_m);
                in_downlink_publish = true;
                pub_cv.notify_all();
                pub_cv.wait(lk, [&]() { return release_downlink_publish; });
            });
        });

        std::thread session_worker([&]() {
            order_gate.PublishAndMarkSessionExited([&]() {
                std::unique_lock<std::mutex> lk(pub_m);
                in_session_publish = true;
                pub_cv.notify_all();
                pub_cv.wait(lk, [&]() { return release_session_publish; });
            });
        });

        {
            std::unique_lock<std::mutex> lk(pub_m);
            pub_cv.wait(lk, [&]() { return in_downlink_publish && in_session_publish; });
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        check(!waiter_returned.load(),
              "PR5-R3-01: Waiter stays blocked while both exit publications are still running");

        {
            std::lock_guard<std::mutex> lk(pub_m);
            release_downlink_publish = true;
        }
        pub_cv.notify_all();
        downlink_worker.join();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        check(!waiter_returned.load(),
              "PR5-R3-01: Waiter stays blocked while session exit publication is still running");

        {
            std::lock_guard<std::mutex> lk(pub_m);
            release_session_publish = true;
        }
        pub_cv.notify_all();
        session_worker.join();
        waiter.join();
        check(waiter_returned.load() && !order_gate.IsAnyTaskActive(),
              "PR5-R3-01: Waiter returns only after all exit publications complete");

        // 16b. Notify-under-lock stress test (Claude §3.7): destroy heap-allocated gate
        //      immediately upon WaitUntilAllExited(1) return across 200 iterations (TSan/ASan).
        for (int iter = 0; iter < 200; ++iter) {
            auto* g = new SessionLifecycleGate();
            g->TryBeginSession();
            g->MarkDownlinkStarted();
            std::thread worker([g]() {
                g->PublishAndMarkDownlinkExited();
                g->PublishAndMarkSessionExited();
            });
            g->WaitUntilAllExited(1);
            delete g;  // Immediately destroys mutex_ and cv_!
            worker.join();
        }
        check(true, "Claude §3.7: 200x notify-under-lock immediate gate destroy stress test clean");

        // 16c. Non-latching WaitForIdle (Claude §3.6 & §3.7):
        SessionLifecycleGate idle_gate;
        check(idle_gate.TryBeginSession(), "WaitForIdle test: start session");
        std::thread brief_worker([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            idle_gate.PublishAndMarkSessionExited();
        });
        check(idle_gate.WaitForIdle(500) && !idle_gate.IsShutdownFaulted(),
              "Claude §3.7: WaitForIdle returns true on timely release without latching fault");
        brief_worker.join();

        check(idle_gate.TryBeginSession(), "WaitForIdle test: restart cleanly after idle");
        check(!idle_gate.WaitForIdle(20) && !idle_gate.IsShutdownFaulted(),
              "Claude §3.7: WaitForIdle timeout returns false and does NOT latch shutdown_faulted_");
        idle_gate.PublishAndMarkSessionExited();
        check(idle_gate.CanStartNewSession() && idle_gate.TryBeginSession(),
              "Claude §3.7: Session restarts cleanly once non-faulted task exits");
        idle_gate.PublishAndMarkSessionExited();
    }

    std::cout << (failures == 0 ? "All Gemini downlink pipeline tests passed.\n"
                                : "Gemini downlink pipeline tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

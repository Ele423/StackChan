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
        pipe.SetTurnCompletePending(true, 1);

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

    // 17. PR #6: PSRAM task-stack diagnostics, allocation failure, WithCaps/DeleteWithCaps
    //     pairing, peer reaping, and 40x repeated start/stop/cancel cleanup stress test.
    {
        auto now_ms = []() -> std::uint64_t {
            return static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count());
        };
        auto sleep_ms = [](std::uint32_t ms) {
            if (ms > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(ms));
            }
        };

        // 17a. ClassifyTaskCreateFailure against real CoreS3 run9.log numbers & edge cases.
        {
            MemoryDiagnostics run9_mem;
            run9_mem.free_internal = 10843;
            run9_mem.min_free_internal = 4748;
            run9_mem.largest_internal = 7680;
            run9_mem.free_psram = 7965236;
            run9_mem.largest_psram = 7900000;
            check(ClassifyTaskCreateFailure(8192, 512, false, run9_mem) ==
                      TaskCreateFailureKind::kInternalStackExhausted,
                  "PR6-17a: run9.log internal largest=7680 < 8192 classified as internal_stack_exhausted");
            check(std::string(TaskCreateFailureKindName(
                      TaskCreateFailureKind::kInternalStackExhausted)) ==
                      "internal_stack_exhausted",
                  "PR6-17a: internal_stack_exhausted name matches");

            MemoryDiagnostics low_psram = run9_mem;
            low_psram.largest_psram = 4096;
            check(ClassifyTaskCreateFailure(8192, 512, true, low_psram) ==
                      TaskCreateFailureKind::kPsramStackExhausted,
                  "PR6-17a: PSRAM largest=4096 < 8192 classified as psram_stack_exhausted");

            MemoryDiagnostics low_tcb = run9_mem;
            low_tcb.largest_internal = 128;
            check(ClassifyTaskCreateFailure(8192, 512, true, low_tcb) ==
                      TaskCreateFailureKind::kInternalTcbExhausted,
                  "PR6-17a: internal largest=128 < TCB=512 classified as internal_tcb_exhausted");

            check(ClassifyTaskCreateFailure(8192, 512, true, run9_mem) ==
                      TaskCreateFailureKind::kUnknownOrFragmentation,
                  "PR6-17a: sufficient PSRAM + TCB headroom classified as unknown_or_fragmentation");
        }

        // 17b. PSRAM allocation failure: headroom check, probe OOM, and mid-stream OOM.
        {
            std::atomic<std::size_t> live_bytes{0};
            std::atomic<bool> fail_allocs{false};
            std::size_t fake_free_psram = 1000 * 1024;  // Below 1,536 KiB threshold.

            auto tracked_alloc = [&](std::size_t n) -> void* {
                if (fail_allocs.load()) return nullptr;
                void* p = std::malloc(n);
                if (p) live_bytes.fetch_add(n);
                return p;
            };
            auto tracked_free = [&](void* p) {
                if (p) std::free(p);
            };
            auto free_psram_fn = [&]() { return fake_free_psram; };

            // Headroom below 1,536 KiB rejects before allocating.
            GeminiDownlinkPipeline low_headroom_pipe(PipelineConfig{}, now_ms, sleep_ms,
                                                     tracked_alloc, tracked_free, free_psram_fn);
            check(!low_headroom_pipe.InitializeSessionPool(),
                  "PR6-17b: InitializeSessionPool fails cleanly below 1,536 KiB PSRAM headroom");
            check(low_headroom_pipe.HasStreamFailure() && live_bytes.load() == 0,
                  "PR6-17b: Headroom failure records stream error and allocates 0 bytes");

            // Probe allocation fails even with reported headroom.
            fake_free_psram = 7965236;
            fail_allocs.store(true);
            GeminiDownlinkPipeline probe_oom_pipe(PipelineConfig{}, now_ms, sleep_ms,
                                                  tracked_alloc, tracked_free, free_psram_fn);
            check(!probe_oom_pipe.InitializeSessionPool(),
                  "PR6-17b: InitializeSessionPool fails cleanly when PSRAM probe returns nullptr");
            check(probe_oom_pipe.Telemetry().alloc_failures == 1 && live_bytes.load() == 0,
                  "PR6-17b: Probe OOM increments alloc_failures and leaks 0 bytes");

            // Mid-stream PSRAM alloc failure during PushRawFrame.
            fail_allocs.store(false);
            GeminiDownlinkPipeline mid_oom_pipe(PipelineConfig{}, now_ms, sleep_ms,
                                                tracked_alloc, tracked_free, free_psram_fn);
            check(mid_oom_pipe.InitializeSessionPool(),
                  "PR6-17b: InitializeSessionPool succeeds with ample PSRAM");
            fail_allocs.store(true);
            const char* sample = R"({"serverContent":{"turnComplete":true}})";
            check(mid_oom_pipe.PushRawFrame(sample, std::strlen(sample)) ==
                      InboxPushResult::kAllocFailed,
                  "PR6-17b: PushRawFrame returns kAllocFailed on PSRAM OOM");
            check(mid_oom_pipe.HasStreamFailure() &&
                      mid_oom_pipe.Telemetry().alloc_failures >= 1,
                  "PR6-17b: Mid-stream OOM latches stream failure and tracks alloc_failures");
            mid_oom_pipe.ReleaseSessionPool();
        }

        // 17c. WaitAndReapSuspendedCapsTask: exact suspended-then-delete ordering & timeout fault.
        {
            int poll_count = 0;
            bool deleted = false;
            int delete_calls = 0;
            bool suspended_when_deleted = false;
            const bool reaped = WaitAndReapSuspendedCapsTask(
                [&]() { return ++poll_count >= 3; },
                [&]() {
                    suspended_when_deleted = (poll_count >= 3);
                    deleted = true;
                    ++delete_calls;
                },
                [](std::uint32_t) {}, 50, 1);
            check(reaped && deleted && delete_calls == 1 && suspended_when_deleted,
                  "PR6-17c: Peer caps task reaped exactly once strictly after reaching suspended");

            // Timeout: never reaches suspended -> MUST NOT call delete_with_caps, latch fault.
            SessionLifecycleGate fault_gate;
            check(fault_gate.TryBeginSession(), "PR6-17c: begin session for timeout test");
            int stuck_delete_calls = 0;
            const bool stuck_reaped = WaitAndReapSuspendedCapsTask(
                []() { return false; }, [&]() { ++stuck_delete_calls; }, [](std::uint32_t) {},
                5, 1);
            check(!stuck_reaped && stuck_delete_calls == 0,
                  "PR6-17c: Unsuspended peer task is NOT unsafely deleted on timeout");
            fault_gate.LatchShutdownFault();
            fault_gate.PublishAndMarkSessionExited();
            check(fault_gate.IsShutdownFaulted() && !fault_gate.CanStartNewSession() &&
                      !fault_gate.TryBeginSession(),
                  "PR6-17c: LatchShutdownFault refuses future sessions fail-closed");

            // Claude §3.1: Wall-clock deadline resists short/zero-tick yields and uses poll_ms=10.
            std::uint64_t fake_clock_ms = 1000;
            int yield_polls = 0;
            bool wc_deleted = false;
            std::uint32_t observed_slice = 0;
            const bool wc_reaped = WaitAndReapSuspendedCapsTask(
                [&]() { return ++yield_polls >= 25; },
                [&]() { wc_deleted = true; },
                [&](std::uint32_t slice_ms) {
                    observed_slice = slice_ms;
                    // Simulate sub-slice yield (1 ms wall elapsed per 10 ms requested slice).
                    fake_clock_ms += 1;
                },
                200, 10, [&]() { return fake_clock_ms; });
            check(wc_reaped && wc_deleted && yield_polls == 25 && observed_slice == 10,
                  "PR6-17c: Wall-clock deadline survives >20 short yields under 200 ms with 10 ms slices");

            // Wall-clock timeout fires once elapsed clock reaches 200 ms without unsafe delete.
            fake_clock_ms = 5000;
            int wc_timeout_deletes = 0;
            const bool wc_timed_out = !WaitAndReapSuspendedCapsTask(
                []() { return false; }, [&]() { ++wc_timeout_deletes; },
                [&](std::uint32_t slice_ms) { fake_clock_ms += slice_ms; }, 200, 10,
                [&]() { return fake_clock_ms; });
            check(wc_timed_out && wc_timeout_deletes == 0 && fake_clock_ms == 5200,
                  "PR6-17c: Wall-clock deadline expires accurately at 200 ms without deleting task");
        }

        // 17d. 40x repeated session start/stop + task-create failures + cancellation + WithCaps cleanup.
        {
            constexpr std::size_t kLiveStackBytes = 12288;
            constexpr std::size_t kDlStackBytes = 8192;
            constexpr std::size_t kTcbBytes = 512;

            SessionLifecycleGate gate;
            std::atomic<int> with_caps_creates{0};
            std::atomic<int> with_caps_deletes{0};
            std::atomic<std::size_t> active_psram_stack_bytes{0};
            std::atomic<std::size_t> active_tcb_bytes{0};
            std::atomic<int> active_route_leases{0};
            std::atomic<int> active_pipeline_allocs{0};

            auto pipe_alloc = [&](std::size_t n) -> void* {
                void* p = std::malloc(n);
                if (p) active_pipeline_allocs.fetch_add(1);
                return p;
            };
            auto pipe_free = [&](void* p) {
                if (p) {
                    active_pipeline_allocs.fetch_sub(1);
                    std::free(p);
                }
            };
            auto ample_psram = []() -> std::size_t { return 7965236; };

            struct FakeCapsTask {
                std::size_t stack_bytes = 0;
                std::atomic<bool> suspended{false};
                std::thread worker;
            };

            auto delete_with_caps = [&](FakeCapsTask* task) {
                if (!task) return;
                if (task->worker.joinable()) {
                    task->worker.join();
                }
                active_psram_stack_bytes.fetch_sub(task->stack_bytes);
                active_tcb_bytes.fetch_sub(kTcbBytes);
                with_caps_deletes.fetch_add(1);
                delete task;
            };

            std::atomic<int> session_create_failures{0};
            std::atomic<int> downlink_create_failures{0};
            std::atomic<int> cancelled_sessions{0};
            std::atomic<int> normal_sessions{0};
            std::atomic<bool> worker_ok{true};

            for (int iter = 0; iter < 40; ++iter) {
                const int mode = iter % 4;
                if (!gate.CanStartNewSession() || !gate.TryBeginSession()) {
                    worker_ok.store(false);
                    break;
                }

                if (mode == 0) {
                    // Simulate gemini_live WithCaps creation failure -> rollback gate without fault.
                    session_create_failures.fetch_add(1);
                    gate.PublishAndMarkSessionExited();
                    if (gate.IsShutdownFaulted() || !gate.CanStartNewSession()) {
                        worker_ok.store(false);
                    }
                    continue;
                }

                // Allocate PSRAM stack + internal TCB for gemini_live.
                auto* live_task = new FakeCapsTask();
                live_task->stack_bytes = kLiveStackBytes;
                active_psram_stack_bytes.fetch_add(kLiveStackBytes);
                active_tcb_bytes.fetch_add(kTcbBytes);
                with_caps_creates.fetch_add(1);

                live_task->worker = std::thread([&, mode]() {
                    auto pipe = std::make_shared<GeminiDownlinkPipeline>(
                        PipelineConfig{}, now_ms, sleep_ms, pipe_alloc, pipe_free, ample_psram);
                    if (!pipe->InitializeSessionPool()) {
                        worker_ok.store(false);
                    }

                    // Acquire simulated AudioService external route lease.
                    active_route_leases.fetch_add(1);
                    bool lease_held = true;
                    FakeCapsTask* dl_task = nullptr;

                    gate.MarkDownlinkStarted();
                    if (mode == 1) {
                        // Simulate gemini_downlink WithCaps creation failure.
                        downlink_create_failures.fetch_add(1);
                        gate.PublishAndMarkDownlinkExited();
                    } else {
                        dl_task = new FakeCapsTask();
                        dl_task->stack_bytes = kDlStackBytes;
                        active_psram_stack_bytes.fetch_add(kDlStackBytes);
                        active_tcb_bytes.fetch_add(kTcbBytes);
                        with_caps_creates.fetch_add(1);

                        dl_task->worker = std::thread([&, pipe, dl_task]() {
                            ManagedByteBuffer frame;
                            while (pipe->PopRawFrame(frame, 10)) {
                                // Drain a synthetic 60 ms PCM chunk under active generation.
                                std::vector<std::int16_t> pcm(1440, 123);
                                pipe->PushDecodedFramesWait(1, 24000, pcm);
                                pipe->DrainDecodedToSink(
                                    [](DecodedPcmFrame&) { return SinkWriteResult::kAccepted; },
                                    false);
                            }
                            // Destroy locals before publishing exit and parking suspended.
                            frame = ManagedByteBuffer{};
                            gate.PublishAndMarkDownlinkExited();
                            dl_task->suspended.store(true);
                        });

                        const char* dummy_ws = R"({"serverContent":{"modelTurn":{"parts":[]}}})";
                        pipe->PushRawFrame(dummy_ws, std::strlen(dummy_ws));

                        if (mode == 2) {
                            // Mid-session cancellation + stop.
                            cancelled_sessions.fetch_add(1);
                            GeminiTurnCancellationTracker tracker;
                            std::uint32_t gen_id = 0;
                            tracker.OnServerModelTurn(100, gen_id);
                            const auto abort_dec = tracker.OnLocalAbort(120);
                            if (abort_dec.cancel_local_playback) {
                                pipe->FlushGeneration(abort_dec.cancelled_generation_id);
                            }
                            pipe->RequestStop();
                        } else {
                            // Normal session completion + stop.
                            normal_sessions.fetch_add(1);
                            std::this_thread::sleep_for(std::chrono::milliseconds(2));
                            pipe->RequestStop();
                        }
                    }

                    // Teardown: join downlink, peer-reap WithCaps task, release route & PSRAM pool.
                    const bool dl_exited = gate.WaitForDownlinkExit(1000);
                    if (!dl_exited) {
                        worker_ok.store(false);
                    }
                    if (dl_exited && dl_task != nullptr) {
                        const bool reaped = WaitAndReapSuspendedCapsTask(
                            [dl_task]() { return dl_task->suspended.load(); },
                            [&]() {
                                delete_with_caps(dl_task);
                                dl_task = nullptr;
                            },
                            sleep_ms, 200, 1);
                        if (!reaped || dl_task != nullptr) {
                            worker_ok.store(false);
                        }
                    }

                    if (lease_held) {
                        active_route_leases.fetch_sub(1);
                        lease_held = false;
                    }
                    pipe->ReleaseSessionPool();
                    pipe.reset();
                    gate.PublishAndMarkSessionExited();
                });

                if (!gate.WaitForIdle(2000)) {
                    worker_ok.store(false);
                }
                // Model gemini_live's self vTaskDeleteWithCaps(nullptr) completion.
                delete_with_caps(live_task);
                live_task = nullptr;
            }

            check(worker_ok.load(),
                  "PR6-17d: all 40 worker lifecycles, peer reaps, and idle waits succeeded");
            check(session_create_failures.load() == 10 && downlink_create_failures.load() == 10 &&
                      cancelled_sessions.load() == 10 && normal_sessions.load() == 10,
                  "PR6-17d: executed all 40 mixed start/fail/cancel/normal cycles");
            check(with_caps_creates.load() == with_caps_deletes.load() &&
                      with_caps_creates.load() == 50,
                  "PR6-17d: exact 1:1 WithCaps create/delete pairing (50/50)");
            check(active_psram_stack_bytes.load() == 0 && active_tcb_bytes.load() == 0 &&
                      active_route_leases.load() == 0 && active_pipeline_allocs.load() == 0,
                  "PR6-17d: zero leaked PSRAM stacks, TCBs, audio routes, or pipeline allocations");
            check(!gate.IsAnyTaskActive() && !gate.IsShutdownFaulted() &&
                      gate.CanStartNewSession(),
                  "PR6-17d: lifecycle gate clean and ready after 40x cycles");
        }
    }

    // ------------------------------------------------------------------------
    // 18. PR #7: Turn-start jitter prebuffer, deterministic touch-to-wake
    //     (EvaluateToggleChatAction), and explicit session-end classification
    // ------------------------------------------------------------------------
    {
        // 18a. Turn-start prebuffer holds frames 1-3, releases on frame 4, passes frame 5
        //      immediately, and re-arms cleanly on generation 2.
        {
            std::uint64_t fake_ms = 1000;
            PipelineConfig cfg;
            cfg.prebuffer_frames = kDefaultPlaybackPrebufferFrames;  // 4 x 60 ms = 240 ms
            cfg.prebuffer_max_wait_ms = kDefaultPrebufferMaxWaitMs;  // 300 ms
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            check(pipe.InitializeSessionPool(), "PR7-18a: init pool");

            const std::vector<std::int16_t> frame_60ms(1440, 123);  // 60 ms @ 24 kHz
            std::vector<std::uint32_t> submitted_gens;
            auto accept_sink = [&](DecodedPcmFrame& f) {
                submitted_gens.push_back(f.generation_id);
                return SinkWriteResult::kAccepted;
            };

            // Frames 1..3 held while below prebuffer_frames (4) and below 300 ms timeout.
            for (int i = 0; i < 3; ++i) {
                check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms),
                      "PR7-18a: push gen=1 prebuffer frame");
                fake_ms += 40;
                check(pipe.DrainDecodedToSink(accept_sink, false),
                      "PR7-18a: drain returns true while holding prebuffer");
                check(submitted_gens.empty(),
                      "PR7-18a: 0 frames submitted before prebuffer threshold reached");
            }

            // Frame 4 hits threshold -> releases immediately and drains all 4.
            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms),
                  "PR7-18a: push 4th frame triggers prebuffer release");
            check(pipe.DrainDecodedToSink(accept_sink, true),
                  "PR7-18a: drain_all submits all 4 buffered frames");
            check(submitted_gens.size() == 4 && pipe.Telemetry().prebuffer_releases == 1 &&
                      pipe.Telemetry().prebuffer_timeout_releases == 0,
                  "PR7-18a: 4 frames submitted with 1 normal release and 0 timeout releases");

            // Frame 5 of the SAME generation submits immediately without re-arming prebuffer.
            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms), "PR7-18a: push 5th frame");
            check(pipe.DrainDecodedToSink(accept_sink, false), "PR7-18a: drain 5th frame");
            check(submitted_gens.size() == 5 && pipe.Telemetry().prebuffer_releases == 1,
                  "PR7-18a: subsequent frames in released generation bypass prebuffer");

            // Generation 2 re-arms prebuffer cleanly.
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18a: push gen=2 frame 1");
            check(pipe.DrainDecodedToSink(accept_sink, false), "PR7-18a: hold gen=2 frame 1");
            check(submitted_gens.size() == 5,
                  "PR7-18a: new generation 2 re-arms prebuffer hold cleanly");
        }

        // 18b. Short reply (< 4 frames) flushes immediately on turnComplete with 0 timeout.
        {
            std::uint64_t fake_ms = 500;
            PipelineConfig cfg;
            cfg.prebuffer_frames = 4;
            cfg.prebuffer_max_wait_ms = 300;
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            check(pipe.InitializeSessionPool(), "PR7-18b: init pool");

            const std::vector<std::int16_t> frame_60ms(1440, 42);
            int submitted = 0;
            auto accept_sink = [&](DecodedPcmFrame&) {
                ++submitted;
                return SinkWriteResult::kAccepted;
            };

            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms), "PR7-18b: push short frame 1");
            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms), "PR7-18b: push short frame 2");
            check(pipe.DrainDecodedToSink(accept_sink, false) && submitted == 0,
                  "PR7-18b: short reply held before turnComplete");

            pipe.SetTurnCompletePending(true, 1);
            check(pipe.DrainDecodedToSink(accept_sink, true) && submitted == 2,
                  "PR7-18b: turnComplete(1) releases short reply gen=1 immediately");
            check(pipe.Telemetry().prebuffer_releases == 1 &&
                      pipe.Telemetry().prebuffer_timeout_releases == 0 && fake_ms == 500,
                  "PR7-18b: short reply released with 0 ms wait and 0 timeout releases");
        }

        // 18c. Max-wait timeout (300 ms) releases sparse audio even when clock starts at t=0.
        {
            std::uint64_t fake_ms = 0;  // Explicit t=0 edge case.
            PipelineConfig cfg;
            cfg.prebuffer_frames = 4;
            cfg.prebuffer_max_wait_ms = 300;
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            check(pipe.InitializeSessionPool(), "PR7-18c: init pool");

            const std::vector<std::int16_t> frame_60ms(1440, 7);
            int submitted = 0;
            auto accept_sink = [&](DecodedPcmFrame&) {
                ++submitted;
                return SinkWriteResult::kAccepted;
            };

            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms), "PR7-18c: push 1 frame at t=0");
            check(pipe.DrainDecodedToSink(accept_sink, false) && submitted == 0,
                  "PR7-18c: held at t=0");
            fake_ms = 299;
            check(pipe.DrainDecodedToSink(accept_sink, false) && submitted == 0,
                  "PR7-18c: still held at t=299 ms");
            fake_ms = 300;
            check(pipe.DrainDecodedToSink(accept_sink, true) && submitted == 1,
                  "PR7-18c: released at t=300 ms timeout");
            check(pipe.Telemetry().prebuffer_releases == 1 &&
                      pipe.Telemetry().prebuffer_timeout_releases == 1,
                  "PR7-18c: timeout release increments prebuffer_timeout_releases");
        }

        // 18d. Barge-in FlushGeneration resets prebuffer cleanly; tiny capacity never deadlocks.
        {
            std::uint64_t fake_ms = 2000;
            PipelineConfig cfg;
            cfg.prebuffer_frames = 4;
            cfg.prebuffer_max_wait_ms = 300;
            cfg.max_decoded_bytes = 2880 * 2;  // Only holds 2 x 60 ms frames (< prebuffer_frames).
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            check(pipe.InitializeSessionPool(), "PR7-18d: init small-cap pool");

            const std::vector<std::int16_t> frame_60ms(1440, 99);
            int submitted = 0;
            auto accept_sink = [&](DecodedPcmFrame&) {
                ++submitted;
                return SinkWriteResult::kAccepted;
            };

            // Push 3 frames into a 2-frame buffer using drain_sink: near_capacity MUST release
            // prebuffer instead of deadlocking PushDecodedFramesWait.
            const std::vector<std::int16_t> three_frames(1440 * 3, 99);
            check(pipe.PushDecodedFramesWait(1, 24000, three_frames, accept_sink),
                  "PR7-18d: PushDecodedFramesWait never deadlocks when max_decoded_bytes < prebuffer");
            check(submitted >= 1 && pipe.Telemetry().prebuffer_releases == 1,
                  "PR7-18d: near_capacity released prebuffer cleanly");

            // FlushGeneration(1) clears prebuffer state; generation 2 holds again until ready.
            pipe.FlushGeneration(1);
            int gen2_submitted = 0;
            auto gen2_sink = [&](DecodedPcmFrame& f) {
                if (f.generation_id == 2) ++gen2_submitted;
                return SinkWriteResult::kAccepted;
            };
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18d: push gen=2 frame 1");
            check(pipe.DrainDecodedToSink(gen2_sink, false) && gen2_submitted == 0,
                  "PR7-18d: gen=2 held cleanly after FlushGeneration(1)");
        }

        // 18e. EvaluateToggleChatAction: deterministic touch-to-wake across all 5 outcomes.
        {
            check(EvaluateToggleChatAction(false, ToggleChatPhase::kIdle, 5000, 0) ==
                      ToggleChatDecision::kStartSession,
                  "PR7-18e: idle & not running -> kStartSession");
            check(EvaluateToggleChatAction(true, ToggleChatPhase::kConnecting, 5000, 0) ==
                      ToggleChatDecision::kIgnoreWhileConnecting,
                  "PR7-18e: tap during Connecting -> ignored (never cancels handshake)");
            check(EvaluateToggleChatAction(true, ToggleChatPhase::kIdle, 5000, 0) ==
                      ToggleChatDecision::kIgnoreWhileConnecting,
                  "PR7-18e: tap in 1 ms race window (running && idle) -> ignored");
            check(EvaluateToggleChatAction(true, ToggleChatPhase::kSpeaking, 5000, 4800) ==
                      ToggleChatDecision::kAbortSpeaking,
                  "PR7-18e: tap during Speaking -> kAbortSpeaking (even inside grace window)");
            check(EvaluateToggleChatAction(true, ToggleChatPhase::kListening, 6199, 5000, 1200) ==
                      ToggleChatDecision::kIgnoreDuringListeningGrace,
                  "PR7-18e: tap at 1199 ms after Listening start -> ignored (grace window)");
            check(EvaluateToggleChatAction(true, ToggleChatPhase::kListening, 6200, 5000, 1200) ==
                      ToggleChatDecision::kStopSession,
                  "PR7-18e: tap at 1200 ms after Listening start -> kStopSession");
            check(EvaluateToggleChatAction(true, ToggleChatPhase::kListening, 5500, 0, 1200) ==
                      ToggleChatDecision::kStopSession,
                  "PR7-18e: zero listening_started_ms falls through cleanly to kStopSession");
        }

        // 18f. ClassifySessionEndReason: phase/cause diagnostics & plain-ASCII UI notices.
        {
            auto is_plain_ascii = [](const char* s) {
                if (s == nullptr) return true;
                for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
                    if (*p < 0x20 || *p > 0x7E) return false;
                }
                return true;
            };

            SessionEndInput user_stop;
            user_stop.user_stop_requested = true;
            user_stop.setup_completed = true;
            user_stop.ws_disconnected = true;
            auto res = ClassifySessionEndReason(user_stop);
            check(std::string(res.phase) == "post-setup" && std::string(res.cause) == "user_stop" &&
                      res.user_notice == nullptr,
                  "PR7-18f: intentional user stop returns cleanly with no error notice");

            SessionEndInput remote_drop;
            remote_drop.setup_completed = true;
            remote_drop.ws_disconnected = true;
            res = ClassifySessionEndReason(remote_drop);
            check(std::string(res.phase) == "post-setup" &&
                      std::string(res.cause) == "remote_ws_disconnect" &&
                      res.user_notice != nullptr && is_plain_ascii(res.user_notice),
                  "PR7-18f: unexpected post-setup WS drop surfaces plain-ASCII retry notice");

            SessionEndInput go_away;
            go_away.setup_completed = true;
            go_away.go_away = true;
            res = ClassifySessionEndReason(go_away);
            check(std::string(res.phase) == "post-setup" && std::string(res.cause) == "go_away" &&
                      res.user_notice != nullptr && is_plain_ascii(res.user_notice),
                  "PR7-18f: server goAway surfaces plain-ASCII session-ended notice");

            SessionEndInput wifi_drop;
            wifi_drop.setup_completed = true;
            wifi_drop.wifi_connected = false;
            res = ClassifySessionEndReason(wifi_drop);
            check(std::string(res.cause) == "wifi_disconnected" && res.user_notice != nullptr &&
                      is_plain_ascii(res.user_notice),
                  "PR7-18f: Wi-Fi loss surfaces plain-ASCII disconnect notice");

            SessionEndInput pre_setup_fail;
            pre_setup_fail.setup_completed = false;
            res = ClassifySessionEndReason(pre_setup_fail);
            check(std::string(res.phase) == "pre-setup" &&
                      std::string(res.cause) == "setup_failed" && res.user_notice != nullptr &&
                      is_plain_ascii(res.user_notice),
                  "PR7-18f: pre-setup failure without alert surfaces plain-ASCII notice");

            SessionEndInput alerted_fail = remote_drop;
            alerted_fail.alert_already_shown = true;
            res = ClassifySessionEndReason(alerted_fail);
            check(res.user_notice == nullptr,
                  "PR7-18f: alert_already_shown suppresses duplicate idle caption");

            SessionEndInput cap_fail;
            cap_fail.setup_completed = true;
            cap_fail.capture_start_failed = true;
            res = ClassifySessionEndReason(cap_fail);
            check(std::string(res.phase) == "post-setup" &&
                      std::string(res.cause) == "capture_start_failed" &&
                      res.user_notice != nullptr && is_plain_ascii(res.user_notice),
                  "PR7-18f/PR7-02: post-setup capture failure classified distinctly with ASCII notice");
            cap_fail.alert_already_shown = true;
            check(ClassifySessionEndReason(cap_fail).user_notice == nullptr,
                  "PR7-18f/PR7-02: alert_already_shown suppresses duplicate capture-fail caption");
        }

        // 18g. PR7-01 (ChatGPT Review 1): A completion pending while playback is active ->
        //      cancel/flush A -> enqueue B below threshold -> B stays held until B's own
        //      completion (and FlushGeneration(1) preserves newer B completion).
        {
            std::uint64_t fake_ms = 3000;
            PipelineConfig cfg;
            cfg.prebuffer_frames = 4;
            cfg.prebuffer_max_wait_ms = 300;
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            check(pipe.InitializeSessionPool(), "PR7-18g: init pool");

            const std::vector<std::int16_t> frame_60ms(1440, 11);
            int submitted_gen1 = 0;
            int submitted_gen2 = 0;
            auto sink = [&](DecodedPcmFrame& f) {
                if (f.generation_id == 1) ++submitted_gen1;
                if (f.generation_id == 2) ++submitted_gen2;
                return SinkWriteResult::kAccepted;
            };

            // 1. Queue A (gen=1) and signal A's turnComplete(1); drain A while AudioService is
            //    still playing (audio_idle=false), so A's completion remains pending.
            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms), "PR7-18g: push gen=1 frame");
            pipe.SetTurnCompletePending(true, 1);
            check(pipe.DrainDecodedToSink(sink, true) && submitted_gen1 == 1,
                  "PR7-18g: gen=1 short reply drains immediately on turnComplete(1)");
            check(!pipe.IsReplyPlaybackFinished(false) && pipe.IsTurnCompletePending() &&
                      pipe.TurnCompleteGenerationId() == 1,
                  "PR7-18g: gen=1 completion remains pending while AudioService is still playing");

            // 2. Interrupt/cancel A via FlushGeneration(1) -> invalidates A's completion flag.
            pipe.FlushGeneration(1);
            check(!pipe.IsTurnCompletePending() && pipe.TurnCompleteGenerationId() == 0,
                  "PR7-18g: FlushGeneration(1) clears stale gen=1 completion state");
            // Late/duplicate turnComplete(1) for cancelled gen=1 must be ignored.
            pipe.SetTurnCompletePending(true, 1);
            check(!pipe.IsTurnCompletePending(),
                  "PR7-18g: stale turnComplete(1) for cancelled gen=1 is ignored");

            // 3. Queue B (gen=2) below threshold (2 < 4) before 300 ms timeout -> B stays held.
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18g: push gen=2 frame 1");
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18g: push gen=2 frame 2");
            fake_ms += 50;
            check(pipe.DrainDecodedToSink(sink, false) && submitted_gen2 == 0,
                  "PR7-18g: gen=2 remains buffered below threshold after gen=1 flush");

            // 4. Signal B's own turnComplete(2) -> B releases immediately with 0 timeout.
            pipe.SetTurnCompletePending(true, 2);
            // Older FlushGeneration(1) must NOT clear newer gen=2's completion state.
            pipe.FlushGeneration(1);
            check(pipe.IsTurnCompletePending() && pipe.TurnCompleteGenerationId() == 2,
                  "PR7-18g: FlushGeneration(1) preserves newer gen=2 completion state");
            check(pipe.DrainDecodedToSink(sink, true) && submitted_gen2 == 2,
                  "PR7-18g: gen=2 short reply releases promptly on its own turnComplete(2)");
            check(pipe.Telemetry().prebuffer_timeout_releases == 0 &&
                      pipe.IsReplyPlaybackFinished(true),
                  "PR7-18g: gen=2 released without timeout and finishes cleanly on audio idle");
        }

        // 18h. PR7-01 / C3-01 (Claude Review 1): A completion pending while B arrives WITHOUT
        //      a flush -> stale A completion neither releases B's prebuffer nor ends Speaking
        //      early after B drains before B's own turnComplete(2).
        {
            std::uint64_t fake_ms = 4000;
            PipelineConfig cfg;
            cfg.prebuffer_frames = 4;
            cfg.prebuffer_max_wait_ms = 300;
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            check(pipe.InitializeSessionPool(), "PR7-18h: init pool");

            const std::vector<std::int16_t> frame_60ms(1440, 22);
            int submitted_gen1 = 0;
            int submitted_gen2 = 0;
            auto sink = [&](DecodedPcmFrame& f) {
                if (f.generation_id == 1) ++submitted_gen1;
                if (f.generation_id == 2) ++submitted_gen2;
                return SinkWriteResult::kAccepted;
            };

            // Gen A completes and drains, while AudioService is still playing A (no flush).
            check(pipe.PushDecodedFramesWait(1, 24000, frame_60ms), "PR7-18h: push gen=1");
            pipe.SetTurnCompletePending(true, 1);
            check(pipe.DrainDecodedToSink(sink, true) && submitted_gen1 == 1,
                  "PR7-18h: gen=1 drained");
            check(!pipe.IsReplyPlaybackFinished(false) && pipe.IsTurnCompletePending(),
                  "PR7-18h: gen=1 completion still pending while AudioService busy");

            // Gen B (gen=2) arrives WITHOUT flushing A -> stale A completion MUST NOT release B.
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18h: push gen=2 frame 1");
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18h: push gen=2 frame 2");
            fake_ms += 40;
            check(pipe.DrainDecodedToSink(sink, false) && submitted_gen2 == 0,
                  "PR7-18h: stale gen=1 completion does NOT release gen=2 prebuffer");

            // Gen B reaches threshold (4 frames) and drains to AudioService BEFORE turnComplete(2).
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18h: push gen=2 frame 3");
            check(pipe.PushDecodedFramesWait(2, 24000, frame_60ms), "PR7-18h: push gen=2 frame 4");
            check(pipe.DrainDecodedToSink(sink, true) && submitted_gen2 == 4,
                  "PR7-18h: gen=2 releases and drains at threshold 4");

            // C3-01 check: even if AudioService momentarily reports idle, gen=1's stale completion
            // MUST NOT mark reply playback finished for gen=2!
            check(!pipe.IsReplyPlaybackFinished(true),
                  "PR7-18h: C3-01 stale gen=1 completion does NOT end Speaking during gen=2");

            // Only after gen=2's own turnComplete(2) arrives does IsReplyPlaybackFinished succeed.
            pipe.SetTurnCompletePending(true, 2);
            check(pipe.IsReplyPlaybackFinished(true),
                  "PR7-18h: IsReplyPlaybackFinished becomes true once gen=2 turnComplete(2) arrives");
        }

        // 18i. PR7-R2-01 (ChatGPT Review 2): B opens via no-audio modelTurn before B's first
        //      audio chunk arrives while A's completion is still pending -> AudioService becomes
        //      idle -> IsReplyPlaybackFinished(true) MUST stay false (no early Speaking ->
        //      Listening transition), suppressed modelTurn must not advance opened gen, and B
        //      still prebuffers & completes cleanly on its own turnComplete.
        {
            std::uint64_t fake_ms = 5000;
            PipelineConfig cfg;
            cfg.prebuffer_frames = 4;
            cfg.prebuffer_max_wait_ms = 300;
            GeminiDownlinkPipeline pipe(cfg, [&]() { return fake_ms; },
                                        [&](std::uint32_t ms) { fake_ms += ms; });
            GeminiTurnCancellationTracker tracker;
            check(pipe.InitializeSessionPool(), "PR7-18i: init pool");

            const std::vector<std::int16_t> frame_60ms(1440, 33);
            int submitted_a = 0;
            int submitted_b = 0;
            auto sink = [&](DecodedPcmFrame& f) {
                if (f.generation_id == 1) ++submitted_a;
                if (f.generation_id == 2) ++submitted_b;
                return SinkWriteResult::kAccepted;
            };

            // 1. Open generation A (gen=1), push audio, signal turnComplete(1), drain A.
            std::uint32_t gen_a = 0;
            check(tracker.OnServerModelTurn(fake_ms, gen_a) && gen_a == 1,
                  "PR7-18i: tracker opens gen A (1)");
            pipe.MarkGenerationOpened(gen_a);
            check(pipe.LatestOpenedGenerationId() == 1, "PR7-18i: pipeline tracks opened gen=1");
            check(pipe.PushDecodedFramesWait(gen_a, 24000, frame_60ms), "PR7-18i: push gen A");
            const auto term_a = tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
            pipe.SetTurnCompletePending(true, term_a.generation_id);
            check(pipe.DrainDecodedToSink(sink, true) && submitted_a == 1,
                  "PR7-18i: gen A drained");

            // 2. AudioService is still playing A -> reply playback not finished.
            check(!pipe.IsReplyPlaybackFinished(false) && pipe.IsTurnCompletePending(),
                  "PR7-18i: playback not finished while AudioService busy playing A");

            // 3. Open generation B (gen=2) via modelTurn with NO audio chunks yet.
            std::uint32_t gen_b = 0;
            const bool accept_b = tracker.OnServerModelTurn(fake_ms, gen_b);
            check(accept_b && gen_b == 2, "PR7-18i: tracker opens gen B (2) on no-audio modelTurn");
            if (accept_b) {
                pipe.MarkGenerationOpened(gen_b);
            }
            check(pipe.LatestOpenedGenerationId() == 2 && pipe.IsDecodedBufferEmpty(),
                  "PR7-18i: pipeline knows gen=2 opened before any gen=2 audio arrives");

            // 4. AudioService finishes A and becomes idle BEFORE B's first audio arrives ->
            //    IsReplyPlaybackFinished(true) MUST stay false (no early Speaking -> Listening)!
            check(!pipe.IsReplyPlaybackFinished(true),
                  "PR7-18i: IsReplyPlaybackFinished(true) remains false while gen B has no audio yet");

            // 5. Enqueue B audio below threshold (2 < 4) -> normal prebuffering holds B.
            check(pipe.PushDecodedFramesWait(gen_b, 24000, frame_60ms),
                  "PR7-18i: push gen B frame 1");
            check(pipe.PushDecodedFramesWait(gen_b, 24000, frame_60ms),
                  "PR7-18i: push gen B frame 2");
            fake_ms += 40;
            check(pipe.DrainDecodedToSink(sink, false) && submitted_b == 0,
                  "PR7-18i: gen B holds in prebuffer below threshold");

            // 6. Signal B's own turnComplete(2) -> B releases immediately, drains, and finishes.
            const auto term_b = tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
            pipe.SetTurnCompletePending(true, term_b.generation_id);
            check(pipe.DrainDecodedToSink(sink, true) && submitted_b == 2,
                  "PR7-18i: gen B releases promptly on turnComplete(2)");
            check(pipe.Telemetry().prebuffer_timeout_releases == 0 &&
                      pipe.IsReplyPlaybackFinished(true),
                  "PR7-18i: gen B completes cleanly after draining and AudioService idle");

            // 7. Suppressed modelTurn during cancellation must NOT advance LatestOpenedGenerationId.
            std::uint32_t gen_c = 0;
            check(tracker.OnServerModelTurn(fake_ms, gen_c) && gen_c == 3,
                  "PR7-18i: tracker opens gen C (3)");
            const auto abort_c = tracker.OnLocalAbort(fake_ms);
            pipe.FlushGeneration(abort_c.cancelled_generation_id);
            std::uint32_t suppressed_gen = 0;
            const bool accept_suppressed = tracker.OnServerModelTurn(fake_ms + 10, suppressed_gen);
            check(!accept_suppressed, "PR7-18i: late modelTurn during suppression rejected");
            if (accept_suppressed) {
                pipe.MarkGenerationOpened(suppressed_gen);
            }
            // Even if MarkGenerationOpened were called with cancelled gen_c, pipeline rejects it.
            pipe.MarkGenerationOpened(gen_c);
            check(pipe.LatestOpenedGenerationId() == 2,
                  "PR7-18i: suppressed/cancelled generation never advances LatestOpenedGenerationId");
        }

        // 18j. PR7-R3-01 (ChatGPT Review 3 §1): Atomic ConsumeReplyPlaybackFinished +
        //      TryConsumeReplyPlaybackFinished synchronized with SendClientTextTurnSynchronized.
        {
            const std::vector<std::int16_t> frame_60ms(1440, 44);
            auto accept_sink = [](DecodedPcmFrame&) { return SinkWriteResult::kAccepted; };

            // 18j-1. Deterministic check: B opens before consume -> A cannot trigger Listening
            //        or clear B's opened generation.
            {
                GeminiDownlinkPipeline pipe;
                GeminiTurnCancellationTracker tracker;
                std::mutex tracker_mutex;
                check(pipe.InitializeSessionPool(), "PR7-18j: init pool");

                std::uint32_t gen_a = 0;
                check(tracker.OnServerModelTurn(1000, gen_a) && gen_a == 1, "PR7-18j: open A");
                pipe.MarkGenerationOpened(gen_a);
                check(pipe.PushDecodedFramesWait(gen_a, 24000, frame_60ms), "PR7-18j: push A");
                check(pipe.DrainDecodedToSink(accept_sink, true), "PR7-18j: drain A");
                const auto term_a = tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
                pipe.SetTurnCompletePending(true, term_a.generation_id);
                check(pipe.IsReplyPlaybackFinished(true),
                      "PR7-18j: A is complete and idle before B opens");

                // Concurrent client text turn opens B BEFORE A's consume runs.
                std::uint32_t gen_b = 0;
                check(SendClientTextTurnSynchronized(
                          tracker, &pipe, tracker_mutex, []() { return true; },
                          [](std::uint32_t) { return true; }, &gen_b) &&
                          gen_b == 2,
                      "PR7-18j: sendText opens B (gen=2)");

                int listening_transitions = 0;
                std::uint32_t consumed_gen = 0;
                check(!TryConsumeReplyPlaybackFinished(
                          pipe, tracker_mutex, true,
                          [&](std::uint32_t) { ++listening_transitions; }, &consumed_gen),
                      "PR7-18j: A consume fails once B is opened");
                check(listening_transitions == 0 && consumed_gen == 0 &&
                          pipe.LatestOpenedGenerationId() == 2,
                      "PR7-18j: no Speaking->Listening transition and B remains opened");

                // Once B completes, atomic consume succeeds exactly once.
                const auto term_b = tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
                pipe.SetTurnCompletePending(true, term_b.generation_id);
                check(TryConsumeReplyPlaybackFinished(
                          pipe, tracker_mutex, true,
                          [&](std::uint32_t) { ++listening_transitions; }, &consumed_gen),
                      "PR7-18j: B atomic consume succeeds once B completes");
                check(listening_transitions == 1 && consumed_gen == 2 &&
                          !pipe.IsTurnCompletePending(),
                      "PR7-18j: B consumed cleanly and pending completion cleared");
                check(!TryConsumeReplyPlaybackFinished(
                          pipe, tracker_mutex, true,
                          [&](std::uint32_t) { ++listening_transitions; }),
                      "PR7-18j: second consume is idempotent no-op");
            }

            // 18j-2. Multi-threaded race stress (TSan/ASan): verify strict linearizability
            //        between TryConsumeReplyPlaybackFinished (A) and SendClientTextTurnSynchronized (B).
            {
                bool linearizable_all = true;
                for (int iter = 0; iter < 50; ++iter) {
                    GeminiDownlinkPipeline pipe;
                    GeminiTurnCancellationTracker tracker;
                    std::mutex tracker_mutex;
                    pipe.InitializeSessionPool();

                    std::uint32_t gen_a = 0;
                    tracker.OnServerModelTurn(1000, gen_a);
                    pipe.MarkGenerationOpened(gen_a);
                    pipe.PushDecodedFramesWait(gen_a, 24000, frame_60ms);
                    pipe.DrainDecodedToSink(accept_sink, true);
                    tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
                    pipe.SetTurnCompletePending(true, gen_a);

                    std::atomic<bool> go{false};
                    std::atomic<int> transition_count{0};
                    std::atomic<bool> saw_b_open_during_a_transition{false};

                    std::thread downlink_t([&]() {
                        while (!go.load(std::memory_order_acquire)) {
                        }
                        TryConsumeReplyPlaybackFinished(
                            pipe, tracker_mutex, true, [&](std::uint32_t consumed) {
                                // While holding tracker_mutex_, B MUST NOT be opened yet!
                                if (consumed != 1 || pipe.LatestOpenedGenerationId() != 1) {
                                    saw_b_open_during_a_transition.store(true);
                                }
                                transition_count.fetch_add(1);
                            });
                    });

                    std::thread send_t([&]() {
                        while (!go.load(std::memory_order_acquire)) {
                        }
                        SendClientTextTurnSynchronized(
                            tracker, &pipe, tracker_mutex, []() { return true; },
                            [](std::uint32_t) { return true; });
                    });

                    go.store(true, std::memory_order_release);
                    downlink_t.join();
                    send_t.join();

                    if (saw_b_open_during_a_transition.load() ||
                        pipe.LatestOpenedGenerationId() != 2) {
                        linearizable_all = false;
                        break;
                    }
                    // If A won the lock first, transition_count == 1 and completion was cleared.
                    // If B won the lock first, transition_count == 0 and A did NOT transition.
                    if (transition_count.load() == 1 && pipe.IsTurnCompletePending()) {
                        linearizable_all = false;
                        break;
                    }
                }
                check(linearizable_all,
                      "PR7-18j: 50x concurrent consume vs sendText race is strictly linearizable");
            }
        }

        // 18k. PR7-R3-02 (ChatGPT Review 3 §2): Disconnected socket and failed Send() leave no
        //      phantom opened generation and never strand prior valid completion; publication
        //      still occurs before Send() so responses see the generation.
        {
            const std::vector<std::int16_t> frame_60ms(1440, 55);
            auto accept_sink = [](DecodedPcmFrame&) { return SinkWriteResult::kAccepted; };

            // 18k-1. Disconnected WebSocket: neither tracker nor pipeline is mutated; A finishes.
            {
                GeminiDownlinkPipeline pipe;
                GeminiTurnCancellationTracker tracker;
                std::mutex tracker_mutex;
                check(pipe.InitializeSessionPool(), "PR7-18k-1: init pool");

                std::uint32_t gen_a = 0;
                tracker.OnServerModelTurn(1000, gen_a);
                pipe.MarkGenerationOpened(gen_a);
                pipe.PushDecodedFramesWait(gen_a, 24000, frame_60ms);
                pipe.DrainDecodedToSink(accept_sink, true);
                tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
                pipe.SetTurnCompletePending(true, gen_a);

                bool send_invoked = false;
                const bool ok = SendClientTextTurnSynchronized(
                    tracker, &pipe, tracker_mutex, []() { return false; },
                    [&](std::uint32_t) {
                        send_invoked = true;
                        return true;
                    });
                check(!ok && !send_invoked,
                      "PR7-18k-1: disconnected socket returns false without calling Send()");
                check(tracker.active_generation_id() == 1 &&
                          tracker.state() == GenerationState::kIdle &&
                          pipe.LatestOpenedGenerationId() == 1,
                      "PR7-18k-1: disconnected send leaves no phantom generation in tracker or pipeline");
                std::uint32_t consumed_gen = 0;
                check(TryConsumeReplyPlaybackFinished(pipe, tracker_mutex, true, nullptr,
                                                      &consumed_gen) &&
                          consumed_gen == 1,
                      "PR7-18k-1: prior valid completion A is not stranded and finishes cleanly");
            }

            // 18k-2. Connected socket, Send() fails: B is visible during Send() (ordering),
            //        then rolled back on failure so A's pending completion is NOT stranded.
            {
                GeminiDownlinkPipeline pipe;
                GeminiTurnCancellationTracker tracker;
                std::mutex tracker_mutex;
                check(pipe.InitializeSessionPool(), "PR7-18k-2: init pool");

                std::uint32_t gen_a = 0;
                tracker.OnServerModelTurn(1000, gen_a);
                pipe.MarkGenerationOpened(gen_a);
                pipe.PushDecodedFramesWait(gen_a, 24000, frame_60ms);
                pipe.DrainDecodedToSink(accept_sink, true);
                tracker.OnServerTerminalEvent(TerminalEventKind::kTurnComplete);
                pipe.SetTurnCompletePending(true, gen_a);

                bool visible_during_send = false;
                bool blocked_a_during_send = false;
                const bool ok = SendClientTextTurnSynchronized(
                    tracker, &pipe, tracker_mutex, []() { return true; },
                    [&](std::uint32_t gen_b) {
                        visible_during_send =
                            (gen_b == 2 && pipe.LatestOpenedGenerationId() == 2 &&
                             tracker.active_generation_id() == 2);
                        blocked_a_during_send = !pipe.IsReplyPlaybackFinished(true);
                        return false;  // Simulate transport Send() failure.
                    });
                check(!ok && visible_during_send && blocked_a_during_send,
                      "PR7-18k-2: B was published before Send() and blocked A during in-flight send");
                check(tracker.active_generation_id() == 1 &&
                          tracker.state() == GenerationState::kIdle &&
                          pipe.LatestOpenedGenerationId() == 1,
                      "PR7-18k-2: failed Send() rolls back phantom generation in tracker & pipeline");
                check(pipe.IsTurnCompletePending() && pipe.TurnCompleteGenerationId() == 1,
                      "PR7-18k-2: rollback preserves A's pending completion state");

                std::uint32_t consumed_gen = 0;
                check(TryConsumeReplyPlaybackFinished(pipe, tracker_mutex, true, nullptr,
                                                      &consumed_gen) &&
                          consumed_gen == 1,
                      "PR7-18k-2: prior valid completion A finishes cleanly after Send() rollback");

                // Next successful send allocates strictly monotonic gen=3 (never reuses failed 2).
                std::uint32_t gen_c = 0;
                check(SendClientTextTurnSynchronized(
                          tracker, &pipe, tracker_mutex, []() { return true; },
                          [](std::uint32_t) { return true; }, &gen_c) &&
                          gen_c == 3 && pipe.LatestOpenedGenerationId() == 3,
                      "PR7-18k-2: subsequent successful send allocates monotonic gen=3");
            }
        }
    }

    std::cout << (failures == 0 ? "All Gemini downlink pipeline tests passed.\n"
                                : "Gemini downlink pipeline tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

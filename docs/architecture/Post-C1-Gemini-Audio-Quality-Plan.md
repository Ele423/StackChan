# Post-C1 Gemini Live Audio-Quality Investigation Plan (`AQ-1` & `AQ-2`) — Revision 2

**Date:** 2026-12-31 *(Revision 2; incorporates all six ChatGPT Review 1 clarifications [`71b15dc`](reviews/review_PostC1_AudioQuality_Plan_ChatGPT_2026-12-31_Review-1.md) and both Claude Review 1 additions [`568c762`](reviews/review_PostC1_AudioQuality_Plan_Claude_2026-12-31_Review-1.md))*  
**Repository:** `Ele423/StackChan`  
**Status:** **LOCKED PLAN — PHASE 1 DEFERRED PENDING C2 EXPERIENCE.** The diagnostic-only branch `post-c1-audio-quality-phase1-diagnostics` is preserved at the PR #9 baseline (`9ccda24`), with no implementation commits. No Phase 1 implementation, CI/build, or device activity is currently planned.  
**Closure Preservation:** Phase C1 remains **CLOSED** under the owner-chosen Gemini-only qualification on PR #9 (`9ccda24`) recorded in [`C1-PR9-Gemini-Only-Closure-Report.md`](C1-PR9-Gemini-Only-Closure-Report.md) (`7030d4b`). This plan tracks two post-closure voice-UX quality issues independently without reopening Phase C1.

---

## 1. Two Separate Post-C1 Audio-Quality Work Items

| ID | User-Observed Symptom | First Objective | Explicitly Deferred (Do NOT Do Yet) |
|---|---|---|---|
| **`AQ-1` — Caption Synchronization** | Assistant caption runs several seconds ahead of spoken voice (e.g., while counting aloud, voice is at `4` while caption is already at `1x`). | Measure `output_transcript` arrival timing against actual `AudioService` codec-submission progress on a reproducible baseline. | Do **not** add arbitrary fixed caption delays. |
| **`AQ-2` — Voice Continuity / Breakup** | Assistant voice still breaks up intermittently during replies. | Identify the exact pipeline stage where audio continuity is lost (timed empty-output interval, duration, elapsed reply offset, and cause). | Do **not** increase buffers, change task priorities, or tune prebuffer thresholds before collecting stage-level evidence. |

*(While `AQ-1` and `AQ-2` both involve the Gemini Live playback pipeline, they are independent defects: captions can outrun healthy audio, and audio can starve even with synced captions. Address them one demonstrated root cause at a time.)*

---

## 2. What Existing Source & PR #9 Logs Already Establish *(Zero New Device Run Needed)*

Using the preserved PR #9 (`9ccda24`) hardware logs (`6ecf8772...d2a4`, `c58778b6...a0b9`, `e5cf3581...76cc`) and source tree (`9ccda24`):

### 2.1 `AQ-1` (Caption Lead) — Mechanism Confirmed; End-to-End Lead Still to Be Measured
- **Code path:** `GeminiLiveProvider::processRawServerFrame()` (`firmware/main/ai_service/providers/gemini_live_provider.cpp:885-889`) calls `scheduleDisplayMessage("assistant", event.output_transcript)` **immediately upon JSON parse**, before handling `event.has_model_turn` / audio chunks in the same server event, and before decoded `24 kHz` mono S16LE PCM (`48 B/ms`) has drained through:
  1. `GeminiDownlinkPipeline`'s PSRAM decoded queue (`kDecodedBufferMaxBytes = 576,000 B`, `dec_pk=` peak occupancy), and
  2. `AudioService`'s `external_buffers_->playback_queue` (`MAX_EXTERNAL_PLAYBACK_FRAMES = 16` × `60 ms` = `960 ms` theoretical capacity bound).
- **Decoded-queue high-water evidence (NOT yet an exact end-to-end caption-lead measurement):** Existing PR #9 logs record multi-second decoded-queue high-water marks (`dec_pk / 48` = `3.36–7.24 s`: `g3.log` `sid=1` `6.88 s`, `sid=2` `7.24 s`; `combined.log` `sid=2` `6.10 s`, `sid=3` `4.86 s`; `bargein.log` `sid=1` `3.36 s`). Adding `AudioService`'s `960 ms` theoretical capacity gives an illustrative combined-backlog upper bound (`~4.3–8.2 s`), not proof of simultaneous occupancy at transcript-arrival timestamps. Actual end-to-end lead against a monotonic clock will be measured directly in Phase 1.

### 2.2 `AQ-2` (Voice Breakup) — Ruled-Out Causes vs. Unmeasured Suspects
Testing the three candidate causes against our existing PR #9 logs:
1. **False barge-ins (`barge=`): Ruled out as primary cause in measured sessions.** `g3.log` recorded `barge=0` across all 13 turns; `combined.log` recorded `barge=0` across all 8 turns in `sid=1` and `sid=3` (`barge=1` in `sid=2` corresponded to the deliberate user interruption).
2. **Turn-start prebuffer timeout (`prebuf=X/Yto`): Ruled out.** Every session across all three PR #9 logs recorded **`0to`** (`prebuf=4/0to`, `9/0to`, `5/0to`, `6/0to`).
3. **Mid-reply playback-queue starvation / Core 0 contention (Leading suspect — NOT YET DIRECTLY PROVEN):**
   - Existing PR #9 logs show three correlated Core 0 signals: single-frame `dec_max = 379.5–781.7 ms` inside `gemini_downlink` (Core 0, priority `3`), `cap_drop = 47–123` dropped mic frames, and `tx_max = 569–2,431 ms` uplink sends. *(Source check: `esp-ml307` `EspSsl` holds `tls_mutex_` only around individual `esp_tls_conn_read`/`write` calls, so any coupling between uplink and downlink is CPU or Wi-Fi contention, not a mutex deadlock.)*
   - `gemini_downlink` runs a single loop (`gemini_live_provider.cpp:1052-1070`) that both drains `decoded_queue_` into `AudioService::SubmitExternalPcm()` and parses/base64-decodes the next raw WebSocket frame (`processRawServerFrame()`). A `475–782 ms` stall right after releasing the `240 ms` (`4 × 60 ms`) turn-start prebuffer could drain `AudioService`'s playback queue mid-reply.
   - **What remains unmeasured (must be measured before fixing):** `AudioService::AudioOutputTask()` currently has no timed empty-queue interval telemetry, no `codec_->OutputData()` duration/gap check, and no per-task Core 0 runtime share breakdown distinguishing pure JSON/base64 CPU cost from Core 0 preemption or upstream WebSocket gaps.

---

## 3. Locked Three-Phase Investigation & Fix Sequence

*(Phase 1 -> Phase 2 -> Phase 3 is a **controlled sequencing decision** to keep root causes isolated; `AQ-1` and `AQ-2` are technically independent, and neither phase automatically authorizes the next or speculative changes if an earlier phase is inconclusive.)*

### Phase 1 — Isolated Diagnostic-Only Baseline *(Deferred; Not Implemented)*

**Deferral record (2026-12-30):** Phase 1 implementation is intentionally deferred until experience with C2 (OpenAI) provides a useful cross-provider comparison. The existing branch [`post-c1-audio-quality-phase1-diagnostics`](https://github.com/Ele423/StackChan/tree/post-c1-audio-quality-phase1-diagnostics) is retained as a reference workspace based on PR #9 (`9ccda24`); it is currently identical to that baseline and contains no diagnostic implementation. This is a deferred investigation, **not a failed implementation**. No CI/build, flashing, OTA, slot switching, reboot, NVS, or device testing was performed for this deferral. Reconsider AQ-1 and AQ-2 as a separate post-C2 investigation; C2 does not automatically authorize Phase 1 work.

#### 3.1 Hard Engineering & Overhead Constraints
- **Zero behavioral changes:** Isolated on a dedicated diagnostic branch — **no** buffer resizing, **no** task-priority changes, **no** prebuffer tuning, **no** caption-delay changes, and **zero `sdkconfig` edits**. Diagnostic code is **not** merged into production unless explicitly approved.
- **Zero `AudioService` / `.bss` growth:** All Phase 1 counters, timed interval records, and progress state live inside PR #8's lazily allocated PSRAM `ExternalAudioRouteBuffers` (`0 B` in `AudioService` / `.bss`, preserving `Application::GetInstance()::instance = 3,784 B` and its `116 B` headroom under the `3,900 B` CI guard).
- **Verified lock-free 32-bit progress representation (ESP32-S3 Xtensa):** Do **not** assume `std::atomic<uint64_t>` is lock-free on 32-bit Xtensa (it may lower to libatomic locks). Use a **verified lock-free 32-bit representation** enforced at compile time (`static_assert(std::atomic<uint32_t>::is_always_lock_free)`): specifically, a single monotonic session-scoped `std::atomic<uint32_t>` `last_submitted_sequence_` (since `playback_sequence_` is already strictly monotonic across generations within a session), or a lock-free `uint32_t` seqlock (`seq_`, `turn_id_`, `frame_seq_`) inside `ExternalAudioRouteBuffers` — zero blocking locks and zero callbacks in `AudioOutputTask()`.
- **Low-overhead budget:**
  - **Zero per-frame hot-path `ESP_LOG*` calls** in `AudioOutputTask()` or `SubmitExternalPcm()`.
  - Record counters and timestamped events in a **bounded PSRAM ring buffer** inside `ExternalAudioRouteBuffers` and emit summaries only on `session_tick` / `session_end`.
  - Track and report any **dropped/overwritten diagnostic records** (`diag_overflow_count`).
  - Verify task-stack HWMs (`stack_live`, `stack_dl`), internal SRAM (`free`/`min`/`largest`), and PSRAM overhead explicitly on the CoreS3 build (separately from static `.bss`).

#### 3.2 Exact Phase 1 Measurements & Semantics
1. **`AQ-2` Timed Empty-Queue & Output-Path Intervals (`AudioOutputTask`):**
   - Do **not** classify instantaneous `playback_queue.empty()` while `Speaking` as an audible underrun.
   - For every empty-queue interval while an external route session is active, record a **raw interval record** containing:
     - `generation_id` and **elapsed `ms` since that generation's first `OutputData()` submission** (directly separating turn-start `< 1 s` vs. steady-state starvation);
     - monotonic interval start, end, and **duration (`ms`)**;
     - whether `AudioOutputTask()` was actively waiting on `audio_queue_cv_` and whether the `CoreS3AudioCodec` / I2S DMA ring had drained;
     - `playback_queue` depth immediately before and after the interval;
     - terminal flags observed at interval start (`turn_complete`, `cancelled`, `interrupted`, `teardown`).
   - **Underrun classification rule:** Classify an interval as a **mid-turn output underrun** only when it is a sustained empty-output interval while audio is expected and the output device has exhausted its available samples — explicitly excluding `turn_complete`, cancellation/interruption, teardown, and legitimate silence. Preserve all raw intervals in the diagnostic dump.
   - Separately record `codec_->OutputData()` call duration (`min`/`max` `ms`) and inter-return gap (`ms`) to distinguish five stages cleanly: (a) no WS audio arriving, (b) decoded PCM waiting in `decoded_queue_` not submitted to `AudioService`, (c) `AudioService` `playback_queue` empty, (d) `codec_->OutputData()` blocking/falling behind, or (e) hardware DMA ring underrun.
2. **Downlink, Uplink & Core 0 Runtime-Share Metrics (Zero `sdkconfig` Edits):**
   - `gemini_downlink` max gap between consecutive `SubmitExternalPcm()` calls during active turns (`ms`);
   - `ParseServerMessage()` wall-clock max (`dec_max`) paired with frame byte length (`bytes`);
   - Max WebSocket audio-chunk inter-arrival gap (`ms`) while `decoded_queue_` is empty mid-turn;
   - **Core 0 runtime share (covering `dec_max`, `cap_drop`, and `tx_max` together):** Verified already enabled in `firmware/sdkconfig.defaults:49` on `9ccda24` (`CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS=y`). Sample `uxTaskGetSystemState()` delta over each `session_tick` window to report per-task CPU time (`delta(ulRunTimeCounter) / delta(ulTotalRunTime)`) for `gemini_downlink`, `gemini_live`, `audio_input`, `audio_output`, `wifi`, `tiT`, and `IDLE0`, with **Core 0 busy share = `1 - delta(IDLE0) / delta(ulTotalRunTime)`**. *(If any platform discrepancy prevents trustworthy per-core share without editing `sdkconfig`, report only the validated per-task counters + parse wall time and mark Core 0 share unavailable — never alter `sdkconfig` or fabricate a percentage.)*
3. **`AQ-1` Codec-Submission Watermark & Transcript Mapping:**
   - **Watermark semantics:** `CoreS3AudioCodec::Write()` (`xiaozhi-esp32-stackchan-baseline.patch:500-524`) writes `10 ms` `AUDIO_CODEC_DMA_FRAME_NUM` chunks into `esp_codec_dev_write()`, so `OutputData()` returning means the frame was **submitted to the codec/I2S DMA ring** (not yet acoustically emitted from the speaker; DMA ring buffering remains downstream). Name and report this strictly as a **codec-submission watermark** (`submitted_seq`), never as "audible completion."
   - **Transcript-to-audio sequence mapping:** Because `processRawServerFrame()` parses both `output_transcript` and `event.audio_chunks` in the same server event, capture the transcript diagnostic anchor **after** that event's audio chunks are enqueued (recording `generation_id`, monotonic arrival timestamp, enqueued audio sequence range `[seq_start..seq_end]` or last enqueued `seq` if the event carried no audio, current `decoded_queue_` bytes, current `AudioService` `playback_queue` depth, and current `last_submitted_sequence_`). Do **not** assume `1` transcript chunk equals `1 × 60 ms` audio frame; explicitly note that Gemini Live does not provide word-to-frame alignment.

#### 3.3 Bounded Phase 1 Workload, Outcomes & Stop Conditions
- **Workload:** Reproducible Gemini Live run on CoreS3 — up to **`2` sessions (`<= 10` total turns)** combining slow counting (*"count slowly from 1 to 15"* × 2), multi-sentence replies, and `>= 1` deliberate barge-in. Finite cap: **no unbounded retries**.
- **Outcomes:**
  - **Diagnosed (`>= 2` observed breakup intervals with clear stage attribution):** Proceed to separately authorized Phase 2 plan targeting that exact measured stage.
  - **`NOT REPRODUCED / INCONCLUSIVE` (`0` breakup intervals observed or `< 2` attributable events within the `2`-session / `10`-turn cap):** Stop, publish the negative/inconclusive diagnostic evidence honestly, and do **not** claim the breakup defect is absent or start speculative tuning.

### Phase 2 — Fix `AQ-2` (Audio Continuity) Strictly From Phase 1 Data *(Separate Authorization)*
- Implement **only** the single minimal root-cause fix justified by Phase 1 measurements — no speculative buffer/priority changes.
- Validate via host unit tests + sanitizers + CoreS3 CI (`Application::GetInstance()::instance <= 3,900 B`, zero `sdkconfig` changes) + the same reproducible Gemini Live CoreS3 baseline confirming `0` mid-turn underruns and clean audible continuity.

### Phase 3 — Fix `AQ-1` (Codec-Submission-Anchored Caption Sync + Barge-In Discard) *(Separate Authorization)*
- Reuse the verified lock-free 32-bit codec-submission watermark from Phase 1: hold each `output_transcript` chunk (stored in PSRAM, anchored to its generation + post-enqueue audio sequence watermark) until `last_submitted_sequence_` reaches its anchor, then emit via `Application::Schedule()`. Zero arbitrary fixed timer delays; zero callbacks in `AudioOutputTask()`.
- Discard all pending unrendered captions immediately on barge-in (`event.interrupted`), generation cancellation, or session teardown so stale captions never flash after interruption.
- Validate via host unit tests (ordering, back-to-back generations, transcript-without-audio event, barge-in discard, teardown clear) + ASan/UBSan/TSan + CoreS3 *"count slowly from 1 to 15"* + barge-in test.

---

## 4. Safety & Governance Guardrails (Unchanged From C1)
- **Phase C1 stays closed (`7030d4b`).** No automatic PR series or scope expansion.
- **Frozen B2 (`ota_1`, `10aa7140...6df`) stays untouched** and verified read-only after every hardware test.
- **Gemini Live mode only:** Keep Qubito out of XiaoZhi mode throughout (the mandatory Layer 2 firmware-download-host block is not deployed; XiaoZhi remains held).
- **Phase 1 is deferred**; the existing diagnostic branch is preserved but contains no implementation. Any future implementation, CI/build, flashing, or device run requires a fresh, separately scoped owner decision.

# Post-C1 Gemini Live Audio-Quality Investigation Plan (`AQ-1` & `AQ-2`)

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Status:** **PLAN ONLY — FOR INDEPENDENT ALIGNMENT (CLAUDE & CHATGPT).** Zero code, `sdkconfig`, workflow, or device changes are made or authorized by this document.  
**Closure Preservation:** Phase C1 remains **CLOSED** under the owner-chosen Gemini-only qualification on PR #9 (`9ccda24`) recorded in [`C1-PR9-Gemini-Only-Closure-Report.md`](C1-PR9-Gemini-Only-Closure-Report.md) (`7030d4b`). This plan tracks two post-closure voice-UX quality issues independently without reopening Phase C1.

---

## 1. Two Separate Post-C1 Audio-Quality Work Items

| ID | User-Observed Symptom | First Objective | Explicitly Deferred (Do NOT Do Yet) |
|---|---|---|---|
| **`AQ-1` — Caption Synchronization** | Assistant caption runs several seconds ahead of spoken voice (e.g., while counting aloud, voice is at `4` while caption is already at `1x`). | Measure `output_transcript` arrival timing against actual `AudioService` playback progress on a reproducible baseline. | Do **not** add arbitrary fixed caption delays. |
| **`AQ-2` — Voice Continuity / Breakup** | Assistant voice still breaks up intermittently during replies. | Identify the exact pipeline stage where audio continuity is lost (underrun location, duration, and cause). | Do **not** increase buffers, change task priorities, or tune prebuffer thresholds before collecting stage-level evidence. |

*(While `AQ-1` and `AQ-2` both involve the Gemini Live playback pipeline, they are distinct problems: captions can outrun healthy audio, and audio can starve even with synced captions. Address them one root cause at a time.)*

---

## 2. What Existing Source & PR #9 Logs Already Establish *(Zero New Device Run Needed)*

Using the preserved PR #9 (`9ccda24`) hardware logs (`6ecf8772...d2a4`, `c58778b6...a0b9`, `e5cf3581...76cc`) and source tree (`9ccda24`):

### 2.1 `AQ-1` (Caption Lead) — Mechanism & Magnitude Already Measured
- **Code path:** `GeminiLiveProvider::processRawServerFrame()` (`firmware/main/ai_service/providers/gemini_live_provider.cpp:885-889`) calls `scheduleDisplayMessage("assistant", event.output_transcript)` **immediately upon JSON parse**, before the accompanying `24 kHz` mono S16LE PCM (`48 B/ms`) has drained through:
  1. `GeminiDownlinkPipeline`'s PSRAM decoded queue (`dec_pk=`), and
  2. `AudioService`'s `external_buffers_->playback_queue` (`MAX_EXTERNAL_PLAYBACK_FRAMES = 16` × `60 ms` = up to `960 ms`).
- **Already-measured backlog in PR #9 logs (`dec_pk / 48` = ms queued in `decoded_queue_` alone, before up to `960 ms` in `AudioService`):**
  - `g3.log` `sid=1`: `330,240 B` -> **`6.88 s`** (`~7.8 s` total ceiling)
  - `g3.log` `sid=2`: `347,520 B` -> **`7.24 s`** (`~8.2 s` total ceiling)
  - `combined.log` `sid=2`: `292,800 B` -> **`6.10 s`** (`~7.1 s` total ceiling)
  - `combined.log` `sid=3`: `233,280 B` -> **`4.86 s`** (`~5.8 s` total ceiling)
  - `bargein.log` `sid=1`: `161,280 B` -> **`3.36 s`** (`~4.3 s` total ceiling)

### 2.2 `AQ-2` (Voice Breakup) — Ruled-Out Causes vs. Unmeasured Suspects
Testing the three candidate causes against our existing PR #9 logs:
1. **False barge-ins (`barge=`): Ruled out as primary cause in measured sessions.** `g3.log` recorded `barge=0` across all 13 turns; `combined.log` recorded `barge=0` across all 8 turns in `sid=1` and `sid=3` (`barge=1` in `sid=2` corresponded to the deliberate user interruption).
2. **Turn-start prebuffer timeout (`prebuf=X/Yto`): Ruled out.** Every session across all three PR #9 logs recorded **`0to`** (`prebuf=4/0to`, `9/0to`, `5/0to`, `6/0to`).
3. **Mid-reply playback-queue starvation / downlink stalls (Leading suspect — NOT YET DIRECTLY PROVEN):**
   - Existing PR #9 logs show large single-frame `dec_max=` times inside `gemini_downlink` (Core 0, priority `3`): **`781.7 ms`** (`g3.log` `sid=1`), **`640.5 ms`** (`g3.log` `sid=2`), **`606.5 ms`** (`g3.log` `sid=3`), **`474.8 ms`** (`combined.log` `sid=3`), and **`379.5 ms`** (`bargein.log`), alongside `cap_drop = 47–123` and `tx_max = 569–2,431 ms`.
   - `gemini_downlink` runs a single loop (`gemini_live_provider.cpp:1052-1070`) that both drains `decoded_queue_` into `AudioService::SubmitExternalPcm()` and parses/base64-decodes the next WebSocket JSON frame (`processRawServerFrame()`). A `475–782 ms` stall right after releasing a `240 ms` (`4 × 60 ms`) turn-start prebuffer could drain `AudioService`'s playback queue mid-reply.
   - **What remains unmeasured (must be measured before fixing):** `AudioService::AudioOutputTask()` currently has no counter for mid-turn empty-queue underruns, no inter-`OutputData()` gap timer (`ms`), no `codec_->OutputData()` duration check, and `dec_max` does not distinguish pure JSON/base64 CPU cost from Core 0 preemption (Wi-Fi/AFE/mic) or WebSocket arrival gaps.

---

## 3. Three-Phase Investigation & Fix Sequence

### Phase 1 — Isolated Diagnostic-Only Baseline *(Zero Behavioral Changes)*
- **Strict constraint:** Measurement-only instrumentation on a dedicated diagnostic branch — **no** buffer resizing, **no** task-priority changes, **no** prebuffer tuning, **no** caption-delay changes, **no** `sdkconfig` edits, and **`Application::GetInstance()::instance <= 3,900 B`** (`0 B` internal `.bss` regression). Diagnostic code is kept isolated and is **not** merged into production unless explicitly approved.
- **Exact measurements to capture on a reproducible Gemini Live baseline** (*e.g., 2 turns of "count slowly from 1 to 15" + 1 multi-sentence reply + 1 deliberate barge-in*):
  1. **`AudioOutputTask` continuity metrics:**
     - Mid-turn underrun count (`external_buffers_->playback_queue.empty()` while `Speaking` and current generation is neither `turnComplete` nor cancelled);
     - Max inter-frame gap between consecutive `codec_->OutputData()` returns (`ms`) and `codec_->OutputData()` call duration (`min`/`max` `ms`);
     - Playback-queue depth low-water mark (`0..16`) during active turns.
  2. **Downlink & network timing metrics:**
     - `gemini_downlink` max gap between consecutive `SubmitExternalPcm()` calls during active turns (`ms`);
     - `ParseServerMessage()` wall-clock max vs. frame size (`bytes`) and FreeRTOS task-runtime share on Core 0 (separating CPU decode time from preemption by Wi-Fi/AFE/mic);
     - Max WebSocket audio-chunk inter-arrival gap (`ms`) when `decoded_queue_` is empty mid-turn (distinguishing upstream network jitter from local starvation).
  3. **`AQ-1` caption lead metric:**
     - On each `output_transcript` arrival: log generation ID, current queued decoded PCM (`ms`) + `AudioService` queued PCM (`ms`), and current played-frame sequence vs. arrived-frame sequence (`ms` lead).
- **Exit criterion for Phase 1:** Pinpoint the exact stage and mechanism of every observed breakup event (underrun count > 0 with cause: decode stall, Core 0 preemption, network gap, or `OutputData()` stall) and quantify exact `AQ-1` lead vs. spoken count.

### Phase 2 — Fix `AQ-2` (Audio Continuity) Strictly From Phase 1 Data
- Implement **only** the single minimal root-cause fix justified by Phase 1 measurements (e.g., decoupling/yielding decode vs. playback drain, reducing parse/base64 blocking, or addressing measured Core/I2S contention — **not** speculative tweaks).
- Validate on host unit tests + sanitizers + CoreS3 CI (`Application::GetInstance()::instance <= 3,900 B`, zero `sdkconfig` changes) + the exact same reproducible Gemini Live CoreS3 baseline confirming `0` mid-turn underruns and clean audible continuity.

### Phase 3 — Fix `AQ-1` (Playback-Anchored Caption Sync + Barge-In Discard)
- Anchor each `output_transcript` chunk to actual playback progress (`generation_id` + playback sequence watermark at arrival), releasing it when `AudioService` begins playing that frame (zero arbitrary fixed timers).
- Drop all queued unrendered captions immediately on barge-in (`event.interrupted`), generation cancellation, or session teardown so stale captions never flash after an interruption.
- Validate via host unit tests (ordering, back-to-back generations, barge-in discard, teardown clear) + ASan/UBSan/TSan + CoreS3 *"count slowly from 1 to 15"* + barge-in test confirming caption tracks voice within `<= 1–2` frames (`~60–120 ms`) and clears cleanly on barge-in.

---

## 4. Safety & Governance Guardrails (Unchanged From C1)
- **Frozen B2 (`ota_1`, `10aa7140...6df`) stays untouched** and verified read-only after every hardware test.
- **Gemini Live mode only:** Keep Qubito out of XiaoZhi mode throughout (the mandatory Layer 2 firmware-download-host block is not deployed; XiaoZhi remains held).
- **No automatic scope expansion:** Every firmware flash or device run requires explicit owner authorization, and all CI/static-SRAM invariants (`DRAM_DATA_BSS`, `Application::GetInstance()::instance <= 3,900 B`, `sdkconfig` assertions) remain enforced.

---

## 5. Alignment Questions for Claude & ChatGPT
1. **Phase 1 metrics:** Are the three metric groups in §3 Phase 1 sufficient to isolate `AQ-2`'s exact breakup stage cleanly, or is any additional counter needed (while staying lightweight and zero-`.bss`-impact)?
2. **Phase 3 (`AQ-1`) progress hook:** Should playback-sequence progress be exposed from `AudioService` via a lock-free `std::atomic<uint32_t>` (packing or pairing `last_played_turn_id_` + `last_played_sequence_` polled in `gemini_downlink`) rather than invoking a callback from `AudioOutputTask`, to avoid lock-order and UI-scheduling coupling inside the real-time audio output thread?
3. **Sequencing:** Confirm agreement on the strict 3-phase order (`Phase 1 diagnostics` -> `Phase 2 AQ-2 fix` -> `Phase 3 AQ-1 fix`) with no combined speculative PR before Phase 1 evidence is collected.

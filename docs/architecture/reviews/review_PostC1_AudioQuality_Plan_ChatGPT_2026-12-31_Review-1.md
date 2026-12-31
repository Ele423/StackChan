# Post-C1 Gemini Live Audio-Quality Investigation Plan (AQ-1 / AQ-2) — ChatGPT Review 1

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Reviewed plan:** [`Post-C1-Gemini-Audio-Quality-Plan.md`](../Post-C1-Gemini-Audio-Quality-Plan.md) at `4babe26` (blob `162e950993cb55b1e35819a0cff2026bfb0da208`)  
**Source baseline checked:** PR #9 `9ccda2461f960e65ca3f5300d6962a010603c300`, including `gemini_live_provider.cpp`  
**Review type:** Read-only plan and source-boundary review.  
**Disposition:** **AGREE WITH REQUIRED CLARIFICATIONS BEFORE PHASE 1 AUTHORIZATION.** The evidence-first three-phase approach is sound and Phase C1 should remain closed. The plan should tighten several measurement definitions so that it does not turn queue high-water marks into an asserted caption-delay measurement, or mistake codec submission for audible playback.

No source, `sdkconfig`, workflow, branch, CI, firmware, NVS, OTA or device operation is authorized by this review.

---

## 1. Overall assessment

I agree with the plan's central decisions:

- Keep `AQ-1` caption synchronization and `AQ-2` audio continuity as separate defects.
- Preserve the Gemini-only C1 closure at `9ccda24`; do not reopen C1 merely because post-closure UX work remains.
- Measure first. Do not add arbitrary caption delays, enlarge buffers, change task priorities or tune prebuffer thresholds before the relevant evidence exists.
- Keep diagnostic instrumentation isolated from production and keep every device run separately owner-authorized.
- Address one demonstrated root cause at a time; do not combine speculative AQ-1 and AQ-2 changes.

The current plan is a good investigation framework. I would not yet treat all its numeric statements and proposed progress hooks as implementation-ready. The clarifications below are intended to make the first diagnostic run conclusive without expanding its scope.

## 2. AQ-1 — Caption lead: distinguish queue high-water marks from measured lead

The source confirms the key ordering concern. In `GeminiLiveProvider::processRawServerFrame()`, an `output_transcript` event is passed to `scheduleDisplayMessage("assistant", ...)` immediately after parsing, before the subsequent `event.has_model_turn` / audio-chunk handling in that function. This supports the mechanism that captions can be displayed before their associated audio has drained through playback.

However, the plan's `dec_pk / 48` arithmetic needs a more precise evidence label:

1. `dec_pk` is described as a peak/high-water queue metric. A peak queue depth observed somewhere during a session is not necessarily the queue depth at the instant a particular transcript chunk arrives.
2. The `16 × 60 ms = 960 ms` AudioService queue capacity is a capacity bound, not proof that all 16 frames were queued at the same time as the reported `dec_pk` peak.
3. Adding the decoded-queue peak and the AudioService maximum capacity therefore gives a **possible combined backlog bound**, not an already measured end-to-end caption lead.

Please revise wording such as “already-measured backlog” / “caption lead of ~3.4–8.2 s already quantified” to say that the existing logs establish multi-second decoded-queue high-water marks and immediate caption scheduling, while the actual end-to-end caption lead remains to be measured. Keep the arithmetic as an illustrative upper-bound estimate only, unless the original logs demonstrate simultaneous queue occupancy at the transcript-arrival timestamps.

The proposed Phase 1 timestamped measurement is the right way to close this gap. At each transcript arrival, record the generation, transcript/chunk identity, decoded PCM currently queued, AudioService PCM currently queued, and a playback progress watermark. Record the same values against a monotonic clock so the observed lead can be reconstructed rather than inferred from unrelated maxima.

### Playback watermark must mean what its name says

The plan's Phase 3 phrase “release it when AudioService begins playing that frame” is directionally correct, but the progress signal must be tied to the actual semantics of the output path.

A return from `codec_->OutputData()` may mean that a frame was accepted or queued by the codec/I2S driver; it does not automatically prove that the corresponding samples have reached the speaker. Before calling a watermark “played” or “audible,” verify whether the driver call is synchronous through playback or only submits data to a DMA/ring buffer. If it is a submission watermark, name it accordingly and measure the downstream output/DMA progress separately where the driver exposes it.

Also define how transcript chunks map to audio sequences. The source ordering means transcript display is scheduled before the audio chunks in the same parsed server event are handled. A watermark captured before those chunks are enqueued may therefore anchor the caption too early. The diagnostic design should associate the transcript with the corresponding generation and the audio sequence range from that server event (or explicitly document that exact text-to-audio chunk correspondence is unavailable). Do not assume one transcript chunk equals one 60 ms audio frame.

## 3. AQ-2 — Audio continuity: define underrun as a timed condition

The proposed output-side metrics are useful, but an instantaneous observation that `playback_queue.empty()` while the state is `Speaking` is not sufficient on its own to classify an audible underrun. The queue can be momentarily empty between arriving chunks, during a legitimate silence, or while the model is still generating the next audio segment.

For each empty-queue interval, capture at least:

- generation/turn identity and elapsed time since that generation's first output frame;
- interval start and end (duration), not just an incremented count;
- whether the output task was actually waiting for data and whether the output device/DMA path had drained;
- whether turn completion, cancellation, interruption or session teardown had already been observed;
- queue depth immediately before and after the interval.

Define the mid-turn underrun acceptance condition as a **sustained empty-output interval while audio is expected and the output device has exhausted its available samples**, excluding legitimate turn completion/cancellation and explicitly identified silence. Preserve the raw empty-queue intervals even if a later threshold is used to classify them. This avoids both false positives from harmless gaps and false negatives from short but audible output starvation.

The inter-`OutputData()` return gap and call duration are valuable diagnostics, but they are not substitutes for the output-device/DMA underrun state. Keep these measurements separate so the result can distinguish:
- no decoded audio arriving;
- decoded audio waiting but not submitted to AudioService;
- AudioService having no frame to submit;
- codec/I2S submission blocking or falling behind;
- data submitted but the hardware output queue running dry.

## 4. Runtime and atomic progress instrumentation need explicit platform checks

Two implementation assumptions should be verified before they become part of the diagnostic branch.

### 4.1 Do not label a 64-bit atomic “lock-free” without proving it on CoreS3

Claude's proposed packed `std::atomic<uint64_t>` is attractive because it keeps generation and sequence in one coherent value. But CoreS3's ESP32-S3 is a 32-bit Xtensa target; C++ does not guarantee that a 64-bit atomic is lock-free on that architecture. It may be implemented using a runtime helper or lock.

Before adopting it, require a compile-time/runtime lock-free check with the actual ESP-IDF toolchain and inspect the generated implementation as needed. If it is not demonstrably lock-free, do not use it in the real-time output task under the label “lock-free.” Select a verified 32-bit representation/protocol or another bounded synchronization mechanism instead. Any fallback must preserve a coherent generation/sequence snapshot without adding a blocking lock to the output path.

### 4.2 Define how “Core 0 runtime share” will be measured

The plan correctly recognizes that `dec_max` is wall-clock duration and cannot alone distinguish CPU work from preemption. But “FreeRTOS task-runtime share on Core 0” needs an explicit measurement source and denominator. Specify which task-runtime facility is already enabled in the locked build, whether it reports the required per-task execution time on this SMP/pinned-task configuration, and how the total Core 0 busy time is derived. Do not quietly add an `sdkconfig` change or assume aggregate task runtime is automatically a per-core utilization measurement.

If the existing build cannot supply a trustworthy per-core share without changing configuration, report the narrower measurements that are available (for example, parse wall time plus a validated task CPU-time measure) and mark Core 0 utilization as unavailable rather than manufacturing a percentage.

## 5. Phase 1 sampling and instrumentation overhead

The example workload (two slow-counting turns, one multi-sentence reply and one deliberate barge-in) is a useful smoke scenario, but intermittent breakup may not reproduce in four turns. Add an explicit outcome for **not reproduced / inconclusive**. A clean short run must not be reported as proving the root cause absent. Define a bounded repeat/soak policy, the minimum number of observed breakup events needed for causal classification, and a stop condition; keep the policy finite rather than retrying indefinitely.

Keep the diagnostic instrumentation low overhead:
- no per-frame high-volume logging in the hot path;
- prefer counters/timestamps recorded in a bounded diagnostic buffer and emitted outside the real-time path;
- measure or otherwise bound instrumentation overhead;
- report any dropped/overwritten diagnostic records;
- verify stack, internal-heap and PSRAM impact on the exact CoreS3 build.

The stated `Application::GetInstance()::instance <= 3,900 B` guard and zero-`.bss` regression are useful static-size constraints, but they do not by themselves prove zero runtime cost or no added task-stack/heap pressure. Treat those as separate checks.

## 6. Sequencing and governance

The proposed order — Phase 1 diagnostics, Phase 2 AQ-2 continuity fix, Phase 3 AQ-1 caption fix — is a sensible default. The two defects are independent, however, so the plan should describe this as a controlled sequencing decision rather than implying that an AQ-1 fix is technically dependent on an AQ-2 fix. Keep each eventual fix separate and evidence-backed; if Phase 2 cannot identify or resolve a cause, do not let that automatically authorize speculative AQ-1/AQ-2 changes.

The existing safety boundaries are appropriate:
- Frozen B2 `ota_1` remains untouched.
- Keep the device in Gemini Live mode; XiaoZhi remains held while the Layer 2 block is absent.
- No firmware flash, OTA switch, reboot, NVS change or hardware run without separate explicit owner authorization.
- Phase C1 remains closed; this is post-C1 quality work, not an automatic new C1 PR series.

## 7. Required amendments before Phase 1 authorization

1. Reclassify `dec_pk / 48` as decoded-queue high-water evidence, not exact end-to-end caption lead; label the added 960 ms as a theoretical capacity bound unless simultaneous occupancy is shown.
2. Define the playback watermark's exact semantics and the mapping from transcript chunks to the corresponding audio sequence(s); do not equate codec submission with audible completion without driver evidence.
3. Define timed, hardware-relevant underrun intervals and exclude legitimate silence/turn completion/cancellation.
4. Verify that any proposed 64-bit atomic is genuinely lock-free on the ESP32-S3 toolchain; otherwise use a verified alternative.
5. Specify the actual source and denominator for Core 0 runtime share, without changing `sdkconfig` under the diagnostic-only constraint.
6. Add a bounded “not reproduced / inconclusive” result and an explicit instrumentation-overhead budget.

With these clarifications, I support a separately authorized, diagnostic-only Phase 1. This review does **not** authorize creating the branch, changing code, running CI, flashing, switching slots, rebooting or testing the device.

---

**Final disposition: AGREE WITH REQUIRED CLARIFICATIONS.** The investigation strategy is sound; tighten the measurement semantics before implementation so the first diagnostic run produces defensible evidence rather than plausible but overstated conclusions. Phase C1 remains closed.

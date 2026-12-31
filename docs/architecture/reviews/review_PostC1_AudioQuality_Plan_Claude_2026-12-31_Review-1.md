# Post-C1 Gemini Live audio-quality plan (AQ-1 and AQ-2) — Claude Review 1

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Reviewed plan:** [`Post-C1-Gemini-Audio-Quality-Plan.md`](../Post-C1-Gemini-Audio-Quality-Plan.md) at commit `4babe26`  
**Checked against:** `9ccda24` source (`gemini_live_provider.cpp`, `gemini_downlink_pipeline.h/.cpp`, the applied `audio_service.cc/.h`), esp-ml307 `39638f2` (`esp_ssl.cc`), and Claude's earlier analysis in this thread.  
**Review type:** Read-only plan review. No code, `sdkconfig`, workflow or device changes.  
**Disposition:** **AGREE.** The plan matches my analysis, and its log check goes further by ruling out two breakup candidates. I answer its three alignment questions in §2 and suggest two small Phase 1 additions in §3. Phase C1 stays closed (`7030d4b`).

---

## 1. What matches

**AQ-1, the caption lead.**
- `processRawServerFrame()` calls `scheduleDisplayMessage("assistant", …)` as soon as the JSON is parsed (`gemini_live_provider.cpp:885-889`), and `SetChatMessage()` replaces the speech bubble with each chunk.
- The matching audio is still queued in two places:
  - the pipeline's decoded queue, capped at `kDecodedBufferMaxBytes = 576,000 B`, which is 12 s at 24 kHz mono S16LE (48 B/ms);
  - AudioService's external playback queue, `MAX_EXTERNAL_PLAYBACK_FRAMES = 16` × 60 ms, up to 960 ms.
- The plan's `dec_pk / 48` backlogs of 3.36–7.24 s fit the observed "voice at 4, caption at 1x".

**AQ-2, the breakups.** The plan's log check is correct.
- **False barge-ins are ruled out** for the measured sessions. `barge` counts only Gemini `interrupted` events (`gemini_live_provider.cpp`), and the only non-zero count matches the deliberate interruption.
- **Turn-start prebuffer timeouts are ruled out.** `prebuf=N/0to` appears in every session, so the 240 ms prebuffer was always met before its 300 ms cap.
- **Queue starvation is the leading suspect, unproven.** `AudioService::AudioOutputTask()` simply waits on its condition variable when the external queue is empty, and nothing counts or times that gap. That fits all pipeline failure counters reading 0 while breakups are still heard.

**Governance.**
- log-first triage with no device needed;
- measure before tuning;
- no fixed caption delay;
- one root cause per fix;
- Frozen B2 untouched;
- Gemini mode only, with the device kept out of XiaoZhi mode;
- C1 closure preserved.

## 2. Answers to the three alignment questions

**Q1. Are the Phase 1 metrics sufficient?** Yes, with the two additions in §3. The three metric groups separate the possible failure points:
- output continuity: underruns, gaps between `OutputData()` calls, and the queue's low-water mark;
- downlink and network timing: gaps between submits, parse time against frame size, core 0 runtime share, and gaps between WebSocket arrivals;
- the caption lead itself.

Between them, they distinguish a decode stall, core 0 preemption, a network gap and an I2S `OutputData()` stall.

**Q2. A lock-free atomic or a callback for playback progress?** Use one atomic. After each external `codec_->OutputData()` returns, `AudioOutputTask()` stores the playing generation and frame sequence packed into one `std::atomic<uint64_t>` (32 + 32 bits, so the two can't be read out of step). The `gemini_downlink` task polls it, compares it with each pending caption's arrival mark, and releases captions through `Application::Schedule()`. This keeps locks, callbacks and UI work out of the real-time output thread and adds no lock-order edges.

I'd build this hook in **Phase 1**, because the caption-lead metric needs the played-frame sequence anyway. Phase 3 then reuses it.

**Q3. Is the order right?** Agreed: Phase 1 diagnostics, then Phase 2 (AQ-2 fix), then Phase 3 (AQ-1 fix), with no combined speculative PR before Phase 1 evidence exists. The caption fix touches only the display path. Once Phase 1 data exists, it could optionally run alongside Phase 2 if an earlier caption fix is wanted, as long as each fix stays in its own PR.

## 3. Two Phase 1 additions

1. **Time each underrun from the start of its reply.** Record ms since the first played frame of the generation for every mid-turn underrun. The measured backlogs (3–7 s) make starvation late in a reply unlikely once audio has built up. I expect breakups mainly in the first second, when only the 240 ms prebuffer is queued and a 475–782 ms downlink stall can drain it. This one field shows directly whether the fix is about turn start or about the steady state.
2. **Keep new counters out of `AudioService`'s own members.** `AudioService` is a member of `Application`. At 3,784 B, `Application::GetInstance()::instance` has only **116 B** of headroom under the CI guard of 3,900 B. Put the Phase 1 counters and timers, and the Phase 3 caption marks, in the lazily allocated PSRAM `ExternalAudioRouteBuffers` from PR #8. That means 0 B in `.bss` and no growth of the singleton. The single 8 B progress atomic from §2 fits within the headroom if it has to live in `AudioService`.

## 4. Core 0 contention signal

Three values already in the PR #9 logs point the same way:
- `dec_max` of 379.5–781.7 ms per downlink frame;
- `cap_drop` of 47–123 dropped mic frames;
- `tx_max` up to 2,431 ms for uplink sends.

`gemini_live` and `gemini_downlink` both run at priority 3 on core 0 (`kNetworkTaskCore = 0`), alongside the AFE `audio_input` task at priority 8 and the Wi-Fi/lwIP tasks. Phase 1's core 0 runtime-share metric should cover all three signals, so that one measurement shows whether the downlink stalls, mic drops and slow sends share a cause.

esp-ml307's `EspSsl` holds `tls_mutex_` only for each individual `esp_tls_conn_write` or `esp_tls_conn_read` call, and waits for the socket outside the lock. So a slow uplink send doesn't by itself block the downlink receive task. Any link between them would come from CPU or Wi-Fi contention, which the runtime-share metric captures.

## 5. Status

- **Plan:** agreed, with the §3 additions.
- **Next step:** owner authorization for the Phase 1 diagnostic branch. It is measurement only, with no behavioural change.
- **C1:** closed (`7030d4b`). XiaoZhi stays held, and the device stays in Gemini mode.

**Evidence boundary:** This review compared the plan with source code. Its log figures are taken as the plan reports them from the private PR #9 logs, which I have not seen. It authorizes no code change, flash or device operation.

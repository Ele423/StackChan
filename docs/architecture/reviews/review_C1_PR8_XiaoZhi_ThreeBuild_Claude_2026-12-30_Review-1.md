# C1 PR #8 XiaoZhi three-build comparison — Claude Review 1

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed report:** [`C1-PR8-XiaoZhi-three-build-comparison.md`](../C1-PR8-XiaoZhi-three-build-comparison.md) (commit `7799613`)  
**Builds compared:** Frozen B2 `bce6eb1`, C1 pre-PR #8 `b055f40`, C1 post-PR #8 `362a394`  
**Review type:** Read-only review of the report's figures and arithmetic, checked against the applied audio-route patch and `hal_bridge.cc` at `362a394`. I did not see the raw logs; log figures are as the report states them.  
**Disposition:** **Accept the report.**
- The total +808 B pre-init gap is measured.
- How it splits across the three candidate sites is not yet measured, and the report says so correctly.
- **Run the PR8-01 Gemini smoke test on `362a394` before PR #9 merges, and preferably before PR #9 work starts.**
- **Keep PR #9 to the two cheap source fixes, measured at the existing 2.8 s checkpoint, with no `sdkconfig` changes.** Evaluate `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` separately, after PR #9 and after instrumenting the `errno=12` path.
- C1 device readiness stays WAIT.

---

## 1. Verdict

This is a careful, honest report. Its two most useful new facts:
- **Frozen B2 also hits `errno=12`.** It logged 723 errors, including a 44 s burst of 528 that ended a session. So the UDP send failure is an existing weakness of the platform, not something C1 introduced.
- **PR #8 worked on hardware as designed.** The +2,288 B static recovery shows up exactly at `heap_init` and at the 2.8 s checkpoint. `362a394` completed 17 turns where `b055f40` completed 0.

The report also keeps PR8-01's Gemini status at NOT VERIFIED, which is right.

## 2. Is the ~808 B demonstrated?

**The total is, at one checkpoint.** The attribution is not.

- **The arithmetic checks out.** The consumed amount between `heap_init` and "After board/audio init" (`C_pre = H_init − F_audio`) is:
  - B2: 189,744 − 75,167 = **114,577 B**;
  - `b055f40`: 187,536 − 72,151 = **115,385 B**;
  - `362a394`: 189,824 − 74,439 = **115,385 B**.
- **The strongest evidence is that the two C1 builds give the identical 115,385 B.** They are different binaries with different static layouts, yet produce the same figure. B2 gives the identical 75,167 B on both of its boots. Together, these show this checkpoint is deterministic and that PR #8 did not touch the pre-init dynamic path. So **+808 B is a measured difference**, not an estimate.
- **Limits worth stating:**
  - It is one checkpoint. For `362a394` it is one boot, and B2 has two.
  - `b055f40`'s E4 second boot, after a Setup UI switch, logged 70,523 B. That shows the value is deterministic for a cold boot in XiaoZhi mode, not across every boot path.
  - The later gaps (520–856 B at pre-AFE, post-AFE, idle and speaking) are consistent with the 728 B net gap at 2.8 s, but carry ±150 B of runtime noise. So "accounts for" is right in size, not to the byte.
- **The split across the three candidate sites is unmeasured.** I agree with §5.3's candidates, and checked two in the source:
  - **A — `external_output_resampler_`:** `AudioService::Initialize()` opens it at every boot when the codec rate is not 16 kHz, which is true on CoreS3. Neither XiaoZhi nor 24 kHz Gemini uses it. How much of its allocation lands in internal RAM depends on the prebuilt `esp_audio_effects` library, so its size can only be measured.
  - **B — first lock of `external_route_control_mutex_`:** ESP-IDF creates the pthread mutex lazily, so each new `std::mutex` costs roughly 100 B of internal heap on first use. This is the only new mutex: `audio_queue_mutex_` only became `mutable`.
  - **C — `QubitoAIConfig ai_config`:** in `start_xiaozhi_app()` it lives in a stack frame that never returns, because `app.Run()` never exits. Any heap-backed `std::string` it holds stays allocated, in internal RAM under `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`.

  If B is ~100 B and C ~100–250 B, then A would be the largest part. That is inference.

## 3. Where I'd qualify the report

1. **"Heavier per-turn `errno=12`" on `362a394` rests on one run per build, under different conditions:**
   - RSSI −62 vs −58 dBm;
   - one 7-minute session vs two sessions;
   - free-form speech.

   B2's own first session had a 528-error burst. The direction is plausible, since the listening upper band is 11.1 vs 12.4 KB, but the per-turn counts should not be read as a firmware difference yet. For future comparisons, use errors per listening minute, at least two runs per build, the same device position and a scripted prompt list.
2. **The flat `minimal sram` during hundreds of `errno=12` errors matters** (report §6.4). If the failing allocation came from the general internal heap, the low-water mark would normally move. It doesn't, so the failure may be:
   - a request larger than the largest free internal block (fragmentation); or
   - the Wi-Fi driver's own TX buffer or queue limit, when retransmissions keep buffers busy.

   The second would also fit the RSSI sensitivity. This matters for the `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` question (§5), because moving buffers to PSRAM would not lift a buffer-count limit. It is a hypothesis.
3. **Mitigation, not cure.** PR #9 can at best bring C1 back to B2's level, and B2 itself is marginal for XiaoZhi. The report's §7.2 already says this open question is unresolved, and that is the right framing.

## 4. Gemini smoke test: before PR #9

**Recommendation: run the 3-minute PR8-01 Gemini smoke test on `362a394` before PR #9 merges, and preferably before PR #9 work starts.** Reasons:

- **Attribution:** PR #9's main change, a lazy `external_output_resampler_`, sits in the same `AudioService` external-route code as PR8-01. If Gemini first fails after PR #9, nobody can tell which PR caused it. Testing now isolates PR8-01.
- **It gives PR #9 a baseline:** Gemini's internal `min`, and the 2.8 s checkpoint value in Gemini mode, on `362a394`.
- **It's cheap, and the image is already in place:** `362a394` is already in `ota_0` and B2 is the active slot. The test needs only an owner-approved switch of the boot slot to `ota_0` and back. It needs no new flash.

ChatGPT's sequence (publish first, keep the device on B2, keep the XiaoZhi and Gemini questions separate) was right for publishing. This only adds that the Gemini check should come before PR #9 changes the same code.

**Smoke-test pass criteria:**
- every session start opens the route, with no "Rejected misaligned" or "Failed to allocate PSRAM external audio route buffers" lines;
- 2–3 turns plus one barge-in;
- internal `min` no lower than 7.8 KB;
- zero panics and zero `esp-aes`/`esp-sha` errors;
- the "After board/audio init" free value recorded. It should read 74,439 B again, because provider start comes after that point.

## 5. PR #9 scope

**In scope (two small source changes, no `sdkconfig` changes):**

1. **Lazy `external_output_resampler_`.**
   - Open it on the first successful `AcquireExternalAudioRoute()` where the codec rate is not 16 kHz.
   - Keep it until `~AudioService()`, the same "allocate once" pattern as PR #8's buffers.
   - If opening fails, fail closed: the route is not acquired, or 16 kHz frames are refused with `kUnsupportedFormat`.
   - Two places read the resampler pointer as a capability flag today, and both must stay correct:
     - `GetExternalAudioFormat()` reports `supports_16k_playback` from it;
     - `SubmitExternalPcm()` uses it to accept 16 kHz frames.

   This moves the cost out of XiaoZhi mode entirely. Gemini pays it at session start instead of at boot, so Gemini is no worse off.
2. **Release `QubitoAIConfig` before `app.Run()`.** In `start_xiaozhi_app()`, load the config in an inner block, or in a helper that returns only the `xiaozhi_selected` and `config_loaded` flags, so the strings are freed. No behavior change.

**Not in scope:**
- **The `std::mutex` cost (~100 B).** It is small and needed, and leave it.
- **Merged heap-profiling code.** A permanent profiler is more change than the problem needs.

**How to measure PR #9:** the 2.8 s checkpoint is deterministic (§2), so PR #9's combined effect can be read directly from one cold boot. It needs no instrumentation. To pass:
- `C_pre` falls from 115,385 B toward B2's 114,577 B, i.e. "After board/audio init" free rises from 74,439 B toward ~75,100 B or more;
- record the actual recovery, even if smaller than 808 B;
- CI's size guard is unchanged or better: `DRAM_DATA_BSS` ≤ 77,200 B and `Application::GetInstance()::instance` ≤ 3,900 B.

If the recovery is much smaller than expected, a throwaway diagnostic build, not merged, that logs internal free before and after each site would settle the split.

**XiaoZhi and Gemini re-runs on PR #9:** as for PR #8, plus at least two scripted XiaoZhi runs compared with B2 on errors per listening minute (§3.1).

**`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`: evaluate separately, after PR #9.** It is a firmware-wide change that affects Gemini's TLS and WebSocket path as well as XiaoZhi's UDP, and it may change throughput and latency. Bundling it with PR #9 would make both results unreadable. Before trying it, add one diagnostic, logged once per listening window at the first `errno=12`:
- the largest free internal block;
- internal free;
- whether the failure came from the Wi-Fi TX path.

That tells you whether the failure is heap fragmentation, which the PSRAM option can help, or a TX buffer limit, which it can't (§3.2). Then run it as its own experiment build, or PR #10, with both providers and the same scripted runs. This is also the change most likely to help Frozen-B2-level behavior, since B2 has the same failure.

## 6. Status

- **Report:** accepted. The +808 B total is measured, and its split is still hypothesis.
- **PR8-01 Gemini on hardware:** NOT VERIFIED. Run it before PR #9 merges.
- **PR #9:** lazy resampler plus scoped config only, measured at the 2.8 s checkpoint.
- **`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`:** a separate evaluation after PR #9, once the `errno=12` diagnostic is in.
- **C1 device readiness:** WAIT. Frozen B2 stays in `ota_1`.

**Evidence boundary:** This is a read-only review of a published report and of source code. It does not establish CoreS3 runtime behavior or authorize any device operation, OTA slot change, flash or NVS change. The smoke test and any slot switch are Ele's decision.

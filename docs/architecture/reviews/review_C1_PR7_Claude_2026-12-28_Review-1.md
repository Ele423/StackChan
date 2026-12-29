# C1 PR #7 — Claude Review 1 (Stability & UX: head `5d0a993` / CI run `#52437316221`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — software AES under PSRAM TLS, turn prebuffer, touch-to-wake UX](https://github.com/Ele423/StackChan/pull/7)  
**Reviewed head:** `5d0a993c97b09d0d4753b4f0fde6f0676a84b22e` (commits `b472556` + `5d0a993`; `5d0a993` changes only the CI workflow)  
**CI run:** [#52437316221](https://github.com/Ele423/StackChan/actions/runs/52437316221)  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08` (merged PR #6)  
**Responds to:** [Gemini PR #7 Review Handoff](handoff_C1_PR7_ChatGPT_Claude_2026-12-28.md) (main `1ae29f0`) and [ChatGPT PR #7 Review 1](review_C1_PR7_ChatGPT_2026-12-28_Review-1.md)  
**Review type:** Read-only source review, CI check, local host-test and sanitizer runs, and spot checks against the upstream ESP-IDF and xiaozhi-esp32 sources  
**Disposition:** **REQUEST CHANGES BEFORE MERGE (one small fix: PR7-01). C1 device readiness remains WAIT.**

---

## 1. Verdict

PR #7 addresses the four problems the `3027e0c` hardware run exposed, and three of the four fixes look correct as written. I agree with ChatGPT that turn completion must become generation-aware before merge (PR7-01). I rate its impact lower than "High" (§3), but it is a small, contained fix and the current prebuffer tests do not cover it.

The other items in this review do not block the merge. One correction to the handoff matters for the hardware run: the AES change is global, so it **does** touch XiaoZhi mode (§4, Q4), and the next E4 run must include a XiaoZhi regression check.

## 2. CI and local verification

- **CI:** run `#52437316221` reports `head_sha` = `5d0a993c…` (`pull_request` event). Both jobs passed. Artifact `18110107399`, digest `sha256:737e246e…bcebf`, expires 2027-01-12 03:06 UTC (checked through the GitHub API). PR #7 is mergeable into `qubito-c1-provider-framework`, which is still at `3027e0c`.
- **Same sources:** `b472556` → `5d0a993` changes no file under `firmware/` or `services/`, so the handoff's local results on `b472556` apply to the head.
- **Local, run by Claude on `5d0a993`:**
  - Host CTest: 7/7 passed.
  - `gemini_downlink_pipeline_test` (169 checks, including the PR7-18a to 18f groups): clean under ThreadSanitizer on 5 runs, and under AddressSanitizer + UndefinedBehaviorSanitizer.
  - `gemini_live_protocol_test`: clean under AddressSanitizer + UndefinedBehaviorSanitizer.
  - Token issuer: 12/12.
- **Not verified by me:** the binary SHA-256 `50bf1d1a…c61c414`, because this session cannot download artifacts.
- **Hardware:** none for PR #7 yet.

## 3. Position on ChatGPT PR #7 Review 1

### PR7-01 — generation-aware turn completion: agree, fix before merge (impact Medium, not High)

ChatGPT's code reading is correct:

- `turn_complete_pending_` is one pipeline-wide flag.
- `FlushGeneration()` leaves it set.
- `ShouldHoldForPrebufferLocked()` treats it as a release condition for whichever generation is at the front of the queue.

**Why I rate it lower:**

- **The flag is usually cleared before the next reply arrives.** After a touch stop or server interrupt, `CancelExternalPlayback` clears AudioService's queue and waits for output to finish. The next pass of the downlink loop then sees `IsReplyPlaybackFinished()` (inbox, decoded queue and AudioService all empty) and clears the flag. That happens tens of milliseconds after the flush, while generation B normally arrives seconds later, after the user has spoken.
- **The worst case is mild.** It occurs when AudioService is still playing an *older* generation, the case noted in my PR #5 Review 3 §5.2. Then B starts without its 240 ms cushion, which is the same behavior as before PR #7. No audio is dropped and nothing fails.

**Why fix it now anyway:**

- The change is small: store the generation ID with the pending completion and match it in both the prebuffer check and `IsReplyPlaybackFinished()`.
- It also closes the older, pre-existing variant of the same flaw. A stale or shared completion flag can switch Speaking → Listening one turn early (C3-01).

Add ChatGPT's regression test, plus one case where A's completion is pending while B's first frames arrive *without* a flush. That second case is the C3-01 variant.

### PR7-02 — `setup_completed_` set after capture start: agree, low

Set `setup_completed_` when `setupComplete` arrives, and report a capture-start failure as its own cause. It is diagnostic only.

## 4. Answers to the handoff's review questions

**Q1. Software AES/GCM (`CONFIG_MBEDTLS_HARDWARE_AES=n`).**

- **Wi-Fi:** CCMP data encryption is done by the Wi-Fi MAC hardware, not by mbedTLS, so it is unaffected. WPA2 handshakes use mbedTLS software crypto and are tiny.
- **OTA and image validation:** these use SHA and the bootloader's own checks. Flash encryption, if it is ever enabled, uses its own hardware block. None of them depend on `MBEDTLS_HARDWARE_AES`.
- **CPU:** software AES-GCM at roughly 50–100 KB/s of combined TLS traffic should cost a few percent of one core at 240 MHz. That is acceptable, but measure it. The new `tx_max` and `dec_max` telemetry is the right tool.
- **Watch item:** `CONFIG_MBEDTLS_HARDWARE_SHA` stays on. If an `esp-sha` allocation error ever appears in the logs, SHA's DMA path has the same internal-bounce-buffer issue, and `CONFIG_MBEDTLS_HARDWARE_SHA=n` is the analogous fix. No change is needed now.

**Q2. Prebuffer edge cases.**

- **Across generations:** see PR7-01; that is the only generation-boundary defect I found.
- **Pacing:** with `drain_all=false`, a held generation returns without progress. The downlink loop then waits at most 5 ms in `PopRawFrame`, and the clock-based 300 ms cap still applies, so release is not delayed beyond the cap.
- **Capacity:** in `PushDecodedFramesWait`, the near-capacity escape prevents a deadlock (test 18d).
- **`FlushGeneration`:** it resets the waiting and released markers only for generations at or below the cancelled one. Generation IDs are monotonic, so a stale "released" ID can never match a new generation.
- **Stall watchdog:** it is suspended while holding, so a 300 ms hold cannot trigger "Audio playback stalled".

**Q3. Touch-to-wake and `cleanup()` ordering.**

- **`EvaluateToggleChatAction`:** correct, and the 1 ms startup window is closed by treating "running but idle" as connecting.
- **End-reason snapshot:** `end_bits` and `had_stream_failure` are captured before the local stop. `downlink_started` prevents reading the constructor's initial `kEventDownlinkExited` bit.
- **`alert_shown_this_session_`:** it is reset in `startListening()` *after* the early "Wi-Fi not connected" alert, which is the right order.
- **Nested `Schedule` for captions:** I checked upstream xiaozhi-esp32 v2.5.2 `application.cc`. `Run()` handles `MAIN_EVENT_STATE_CHANGED` (line 211) before `MAIN_EVENT_SCHEDULE` (line 265), and it moves `main_tasks_` out before running them. So the inner `Schedule` runs on the next loop pass, after `HandleStateChangedEvent()`. None of the four pinned patches touches these events.
- **UX trade-off (not a defect):** taps are now ignored for the whole Connecting phase. If the handshake hangs, the user cannot cancel by touch until the timeouts end it: up to 10 s for the token request plus 10 s for setup. That is acceptable for C1. A long-press cancel could come later.

**Q4. XiaoZhi / StackChan isolation — correction to the handoff.**

- The provider source changes are isolated to the Gemini path.
- But `CONFIG_MBEDTLS_HARDWARE_AES=n` and `CONFIG_MBEDTLS_HARDWARE_GCM=n` are **firmware-wide**. XiaoZhi mode's TLS, and its MQTT+UDP audio encryption (`mqtt_protocol.cc` uses PSA AES with a per-packet nonce), now run in software too.
- This should be functionally identical and costs a little more CPU. But "zero impact on XiaoZhi mode" is not accurate.
- **Requirement for the E4 run:** repeat one XiaoZhi voice conversation on the PR #7 build. No code change is needed.

**Task priority 4 → 3.** Letting the unpinned `audio_output` (priority 4) pre-empt Gemini JSON, base64 and TLS work is a reasonable choice. TLS receive (`ssl_receive`) was already below both. Confirm on the device with `tx_max`, `dec_max`, `retry` and `stall` that uplink and downlink still keep up.

## 5. Next steps

1. **Before merge:** fix PR7-01 with a generation-aware completion marker used by both the prebuffer check and `IsReplyPlaybackFinished()`. Add the two regression tests from §3, and optionally do PR7-02. Publish the new head with matching CI for a short re-review.
2. **After merge, E4 run on the merged build:**
   - Check for zero `esp-aes` and `esp-sha` allocation errors over a session of several minutes.
   - Count prebuffer releases versus timeouts.
   - Record `tx_max` and `dec_max` during sustained two-way audio.
   - Check that the voice no longer breaks up.
   - Test touch during Connecting (ignored), Listening (grace period, then stop) and Speaking (abort).
   - Check the captions: "Connecting...", "Listening...", and the notice after an unexpected disconnect.
   - Repeat one XiaoZhi conversation.
   - Flash only the inactive slot using the approved procedure, and keep frozen B2 in `ota_1`. Never use `idf.py flash` or the generic `esptool` command printed in CI logs.

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize merging, changing OTA boot selection or flashing Qubito.

# C1 E4 — Claude Review 2 (XiaoZhi regression report, Revision 3; PR #8 proposal)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Reviewed report:** [`C1-E4-XiaoZhi-regression-validation.md`](../C1-E4-XiaoZhi-regression-validation.md), Revision 3 at `f910c4e` (Revision 2 at `34f0a9f`)  
**Firmware under test:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a`; reference builds B2 `bce6eb1` and PR #5 `8aa7233`  
**Previous Claude review:** [Claude E4 XiaoZhi Review 1](review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-1.md)  
**Review type:** Read-only review of the report, checked against the C1 audio-route patch at `b055f40` and xiaozhi-esp32 `v2.5.2`. I did not rerun the size builds or see the raw logs; build and log figures are as the report states them.  
**Disposition:** **Accept Revision 3. §7 attribution confirmed. APPROVE the PR #8 scope WITH CHANGES (§4): keep the PSRAM buffers allocated for the service's lifetime, not freed on every release; add a CI size guard; and state that PR #8 may not be enough on its own. Work Item 3 stays FAIL and C1 device readiness stays WAIT until the post-PR #8 hardware re-run passes.**

---

## 1. Verdict

Revision 3 closes the attribution question well. The static part of the XiaoZhi memory loss is now measured, not inferred. The proposed PR #8 targets the right thing, and its non-goals are correctly narrow. My changes are about making the fix simpler and safer, and about setting the right expectation for what it can recover.

## 2. §7 attribution — confirmed

- **It matches my Review 1 estimate.** I estimated the new queue storage plus route fields at about 2.3 KB (2,272 B of queue storage plus ~60–100 B of fields). The measured growth of `Application::GetInstance()::instance` is **+2,360 B**, within that range.
- **The −148 B from software AES is a useful finding.** It explains why the net static change is +2,208 B, not +2,360 B. It also confirms that switching to software AES did not cost internal RAM; it saved a little.
- **The third data point cross-checks §7 independently.** `8aa7233` had hardware AES on and the same patches. Its `heap_init` deficit against B2 is 2,352 B. Taking away the 148 B that AES now saves gives 2,204 B, which is within 4 B (section alignment) of `b055f40`'s 2,208 B. Two separate builds and their boot logs agree.
- **§7.3 and §7.4** settle that no Gemini or AI object uses internal DRAM, and that no Wi-Fi, lwIP, SPIRAM or heap setting differs from B2. That rules out the main alternative explanations for the static gap.
- **§4's open items are stated honestly.** The ~808 B dynamic delta and the failing `errno=12` allocation site are still unprofiled, and the report says so.

**One small correction for the next revision:** the README disposition still says PR #5 passed a "Stage 1 XiaoZhi/StackChan regression". The Stage 1 log used here is boot-to-idle only. Unless another Stage 1 log shows a voice session, that line should not be read as an active XiaoZhi voice pass. It also shows `min=16 B` after WakeNet, so `8aa7233` was already near zero.

## 3. What PR #8 can and cannot recover

- **Static:** about 2.27 KB back, bringing `Application::GetInstance()::instance` close to B2's 3,712 B. Net static DRAM ends near B2's level, as §8.3 says.
- **Dynamic:** the ~808 B post-boot delta is untouched, so XiaoZhi will still sit somewhat below B2 at runtime.
- **B2 itself is not a proven target.** B2's lowest free internal heap after WakeNet was 2,796 B, and there is no archived B2 log of an active XiaoZhi voice session. Getting back to "B2 level" therefore does not guarantee zero `errno=12`.

So PR #8 is **necessary and the right first step, but may not be sufficient**. The hardware re-run decides. If it still shows `errno=12`, the next steps should already be agreed:
1. Profile the ~808 B dynamic delta (heap tracing at the 2.8 s and idle checkpoints).
2. As a separate PR with its own Gemini and XiaoZhi regression, try `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`.

I suggest §8.3 say this in one sentence, so a partial improvement isn't read as the fix failing.

## 4. PR #8 design — requested changes

### 4.1 Allocate once; do not free on every route release (main change)

The goal is to move about 2.1 KB out of internal `.bss`. Where the buffers live afterwards matters; how often they are created does not, because PSRAM has 7.9 MB free. Freeing them on every `ReleaseExternalAudioRoute()` adds a use-after-free risk for no memory benefit.

At `b055f40`, the external queues are read:
- in `AudioOutputTask`'s wait predicate and pop;
- in `PopExternalCapturedPcm`'s wait predicate;
- by the input and codec paths and by the idle checks.

Freeing on release would require every one of those paths to null-check under `audio_queue_mutex_`, including predicates evaluated during `wait_for`. It would also require the free to wait for `output_in_flight_` and every task drain.

**Simplest safe design:** allocate `ExternalAudioRouteBuffers` in PSRAM once. Do it either at `AudioService` initialization or on the first successful `AcquireExternalAudioRoute()`. Keep it until `~AudioService()`. On release, `clear()` the queues as today.
- Gemini still recovers the full ~2.1 KB of internal RAM.
- XiaoZhi recovers it too: with allocation on first acquire, XiaoZhi never allocates the buffers. With allocation at init, they sit in PSRAM, not internal RAM.
- Allocation failure stays fail-closed: the route is not acquired.
- Only the pointer check remains (`external_buffers_ != nullptr`), and it can only change once.

If Gemini prefers free-on-release anyway, the PR description should list every access path and show each is null-safe under `audio_queue_mutex_`. Reviewers should then treat that as the main review item.

### 4.2 Splitting `AudioTask` (the ~160 B part): acceptable, keep it contained

`AudioOutputTask` currently pops both queues into one `AudioTask` and uses its `external_route_lease` and `external_playback_generation` fields to decide whether to output the frame. Moving those fields into a separate `ExternalPlaybackFrame` changes that core loop.

That is acceptable if XiaoZhi's playback path stays byte-for-byte the same and the external path keeps its lease and generation checks. If the change grows beyond that, defer it: it is about 7% of the gain and carries most of the risk.

### 4.3 Add a CI guard so this can't come back silently

Add one check to the CoreS3 CI job: `Application::GetInstance()::instance` must stay at or below a set size (for example 3,900 B), read with `nm -S` from the built ELF. The original 2.3 KB growth went unnoticed for three PRs because nothing measured it. This guard is small and catches the next one.

### 4.4 Keep as proposed

- No `sdkconfig.defaults` changes.
- `CONFIG_MBEDTLS_HARDWARE_AES` stays off.
- No Wi-Fi or lwIP buffer settings bundled in.
- No Gemini pipeline, prebuffer, priority or UI changes.

## 5. Pass criteria for the post-PR #8 run

Keep §8.3 as written, which uses my Review 1 criteria, and add:
- **Before any device step:** the PR #8 CI ELF shows `Application::GetInstance()::instance` near 3.8 KB, and the binary SHA-256 is recorded.
- **XiaoZhi, 10 turns:**
  - zero `EspUdp errno=12`;
  - `free sram` during `listening` at or above ~8 KB;
  - the post-WakeNet `minimal sram` watermark logged for comparison with B2's 2,796 B;
  - zero panics, reboots, or AES/SHA errors.
- **Gemini, same build:** the E4 checks, including touch, barge-in and captions, with no new `esp-aes` errors and internal `min` no lower than the 7.8 KB seen on `b055f40`.
- **Device steps:** write `ota_0` only, by the approved single-slot procedure, with B2 kept in `ota_1`. Never use `idf.py flash` or the generic `esptool` command from CI logs. Flashing needs Ele's separate approval.

## 6. Status

- **Work Item 3:** FAIL (unchanged).
- **§7 attribution:** confirmed.
- **PR #8 scope:** approved with the changes in §4.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a read-only review of a published report and of source code. It does not establish CoreS3 runtime behavior or authorize any device operation, OTA slot change or NVS change.

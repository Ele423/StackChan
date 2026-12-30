# C1 PR8-01 Gemini smoke test (Revision 2: run3/run4 on `362a394`) — Claude Review 2

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed evidence:** [`C1-PR8-01-Gemini-smoke-test-evidence.md`](../C1-PR8-01-Gemini-smoke-test-evidence.md), Revision 2 (commit `3b8a44e`)  
**Firmware:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (`ota_0`)  
**Previous Claude review:** [Review 1](review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-1.md) (`81093ee`)  
**Review type:** Read-only review of Revision 2. The run figures are as the report states them; I did not see the raw logs. I checked the connect-timeout finding against ESP-IDF `v6.1.1`'s `esp-tls` sources, and checked the results against my Review 1 §4 run3 criteria.  
**Disposition:** **PR8-01 hardware gate: CLOSED (PASS).** **PR #9 plan (PR9-01 lazy resampler + PR9-02 shorter `QubitoAIConfig` scope, no `sdkconfig` changes): APPROVED to draft.** The connect-timeout gap is confirmed to be stronger than my Review 1 said (§3). It stays a separate item, but I'd schedule it soon after PR #9. C1 device readiness: WAIT, pending PR #9's XiaoZhi recovery.

---

## 1. Verdict

run3 and run4 meet every run3 criterion from my Review 1. The pre-run network check did its job: the device was power-cycled, associated at −37 dBm with no `[ADDBA]` warnings, and the issuer answered in under 3 ms. PR8-01 is verified on hardware, so PR #9 can proceed.

## 2. Gate check against Review 1 §4

| Review 1 run3 criterion | Result |
|---|---|
| Route acquired, no "Rejected misaligned" or "Failed to allocate PSRAM" lines | **Met.** Zero such lines across run2, run3 and run4, on every acquire. |
| `setupComplete`, green light, 2–3 turns | **Met.** 18 completed turns: run3 8 + 4, and run4 6. All pipeline counters are zero (`ovf`, `drop`, `stall`, `loss`, `sinkf`). |
| One barge-in | **Met in run4.** `barge=2`: two server interruptions (`gen=2`, `gen=5`), with 44 and 110 stale frames cancelled. run3's `barge=0` is explained, since the "stop" came at end of turn. |
| Clean teardown, route released | **Met.** All four active sessions returned to idle. Release is confirmed by the later sessions acquiring leases 2 and 3. Free SRAM after idle was 34,651 B and 34,855 B. |
| **Second session in the same boot reuses the route with no new allocation** | **Met, twice.** In run3, PSRAM free is 7,945,960 B before and after acquiring both lease 2 and lease 3. That is direct hardware evidence of PR #8's allocate-once design. |
| Internal `min` ≥ 7.8 KB | **Met.** 11,320 B (run3) and 10,108 B (run4), against 7.8 KB on `b055f40`. |
| Zero panics, `esp-aes`/`esp-sha` errors | **Met** across all four runs. |
| Log captured through idle | **Met.** |

**Observations that don't block closure:**
- **run3 `sid=1`:** the server closed TLS (`-0x7200` peer close-notify) right after the first audio chunk. The provider handled it as a clean remote disconnect. One occurrence, server-initiated. Worth noting if it repeats.
- **run3 `sid=3`:** the WSS TCP connect took 4.84 s, against ~1.6–1.7 s in the other sessions. That is network variance, and it is in the area the connect-timeout item covers.
- **Cold-boot checkpoint:** "After board/audio init" was 74,327 B on all four boots with the Gemini provider set, against 74,439 B with XiaoZhi set. Both are deterministic for their provider setting. This matters for measuring PR #9 (§4).

## 3. Connect timeout: correcting my Review 1

Revision 2 §4.1 is right, and my Review 1 §2 understated the problem. I had read ESP-IDF **v6.0**'s `esp-tls`. In v6.0, `esp_tls_conn_new_sync()` checks `cfg->timeout_ms >= 0`, so a zero timeout gives up on the first stalled handshake read. In **v6.1.1**, which this firmware uses, the check at `esp_tls.c:598` is `cfg->timeout_ms > 0`. I confirmed this in the v6.1.1 source.

So with `EspSsl::Connect()` leaving `timeout_ms = 0`:
- each stalled handshake read times out after 10 s and returns "want read";
- the outer loop then retries without limit.

On v6.1.1, a TLS handshake against a stalled network or server can therefore block indefinitely. A 64 s silence is consistent with a genuinely unbounded wait, not just bounded steps adding up, as I suggested. DNS is still uncovered too, and the connect still can't be cancelled. Revision 2 §4.2 also confirms that a stalled connect holds the route lease and blocks cleanup for its whole duration.

**What this changes:** the item stays separate from PR #9, but its priority goes up. It can strand a Gemini session in `connecting` until reboot. The smallest useful fix is likely a one-line pinned patch setting `cfg.timeout_ms` (e.g. 15000) in `EspSsl::Connect()`. That bounds the TLS loop, though not DNS or cancellation. A fuller fix (overall deadline including DNS, a cancellable connect, and logging which phase failed) can follow. I suggest scheduling the one-line bound as its own small PR right after PR #9, with its own Gemini and XiaoZhi check, since XiaoZhi also uses this transport.

## 4. PR #9 plan: approved to draft

The scope matches my three-build Review 1 §5:

- **PR9-01: lazy `external_output_resampler_`.**
  - Open it on the first successful `AcquireExternalAudioRoute()` where the codec rate is not 16 kHz.
  - Keep it until `~AudioService()`, the same allocate-once pattern as PR #8's buffers.
  - Fail closed if opening fails.
  - Keep `GetExternalAudioFormat()`'s `supports_16k_playback` and `SubmitExternalPcm()`'s 16 kHz acceptance correct. Both read that pointer today.
- **PR9-02: release `QubitoAIConfig` before `app.Run()`.** Load it in an inner scope or a helper that returns only the flags needed.
- **No `sdkconfig` changes.** No `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`, no connect-timeout change, and no merged profiling code.

**Acceptance for PR #9:**
1. **CI:**
   - size guard unchanged or better (`DRAM_DATA_BSS` ≤ 77,200 B, `Application::GetInstance()::instance` ≤ 3,900 B);
   - the three `sdkconfig` lines unchanged;
   - host tests pass, plus a host test for the lazy-open contract if the helper is testable on host.
2. **Cold-boot checkpoint, comparing boots with the same provider setting:**
   - in XiaoZhi mode, "After board/audio init" rises from 74,439 B toward B2's 75,167 B;
   - in Gemini mode, it rises from 74,327 B;
   - record the actual recovery, whatever it is.
3. **XiaoZhi:**
   - at least two scripted runs, compared with Frozen B2 on `errno=12` errors per listening minute;
   - zero panics and zero AES/SHA errors.
4. **Gemini repeat smoke test, because PR9-01 changes route acquisition:**
   - multi-session reuse (lease 2 and 3 with no new allocation, now including the resampler);
   - one barge-in;
   - internal `min` compared with run3/run4's 10.1–11.3 KB.

## 5. Status

- **PR8-01 hardware gate:** closed, PASS on `362a394`.
- **PR #9:** plan approved to draft, scoped as above.
- **Connect timeout:** confirmed unbounded on v6.1.1. A separate small PR is recommended right after PR #9.
- **C1 device readiness:** WAIT, pending PR #9's XiaoZhi recovery.

**Evidence boundary:** This is a read-only review of a published evidence document and of source code. It does not establish anything beyond the runs as reported, and does not authorize any device operation, slot change, flash or NVS change.

# C1 PR #9 Stage A Frozen B2 diagnostics — Claude Review 1

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed report:** [`C1-PR9-StageA-B2-Fallback-Diagnostics.md`](../C1-PR9-StageA-B2-Fallback-Diagnostics.md) (commit `d424ff3`)  
**Builds:**
- Frozen B2 `bce6eb1` in `ota_1` (`10aa7140…6df`);
- merged PR #9 `9ccda24` (artifact `18277533603`), not written to the device.

**Review type:** Read-only review of the report, checked against:
- the pinned `78/esp-ml307` (`39638f2`);
- xiaozhi-esp32 `v2.5.2`;
- ESP-IDF `v6.1.1` (`freertos`, `esp-tls`).

I did not see the raw logs.

**Disposition:** **Accept the report.** Both root causes check out in the source.
- **(1) B2 fallback gate:** recovery safety is already proven, so it does not need to block Stage B. Run one settled B2 voice check first as a comparison baseline, using a fixed settle protocol that then applies to every build (§3). A "largest block > 3 KB" gate can't be read from B2's logs, so the gate has to be behavioral.
- **(2) Sequencing:**
  1. PR #9 Stage B measurement;
  2. PR #10, the one-line TLS timeout bound;
  3. a separate XiaoZhi headroom PR that moves `esp-ml307`'s receive-task stacks to PSRAM, designed with PR #6's teardown lessons.

C1 device readiness stays WAIT.

---

## 1. Verdict

The report is careful. It separates facts from hypotheses, records exactly what was and wasn't written (5 `otadata` bytes only), and stops correctly. Both Stage A4 failures are pre-existing defects in code shared by B2 and C1: the vendor libraries and the upstream app. Neither comes from PR #8 or PR #9. The most important new fact: **Frozen B2 itself sits on a contiguous-block cliff for XiaoZhi's UDP channel.** On 2 of the 3 B2 boots that reached AFE creation, the largest free internal block was below 3,072 B.

## 2. Root causes, checked in the source

**Issue 2: `EspUdp` `native=12`.** Confirmed.
- `esp-ml307` `src/esp/esp_udp.cc:62–67` creates `"udp_receive"` with plain `xTaskCreate(..., 3072, ...)` and maps a failure to `ENOMEM`.
- In ESP-IDF v6.1.1:
  - `portSTACK_TYPE` is `uint8_t` (`portmacro.h:78`), so the depth is in bytes;
  - the stack comes from `pvPortMallocStack`, which is `pvPortMalloc`, which is `heap_caps_malloc(..., MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` (`heap_idf.c:43,55`).
- So the stack needs **one contiguous internal block of 3,072 B plus a small allocator header**, and the TCB needs a second, separate block of roughly 350–380 B.
- `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM` only relaxes the stack-pointer validity check (`xPortcheckValidStackMem`). It doesn't make plain `xTaskCreate()` use PSRAM.
- The same pattern is used for `ssl_receive` (4,096 B, `esp_ssl.cc:100`) and the TCP receive task (`esp_tcp.cc:111`), so Gemini's TLS session also takes a 4 KB internal block.

**Issue 1: `Ota::CheckVersion()` hang.** Confirmed.
- `ota.cc` creates its HTTP client with `CreateHttp(0)` and never calls `SetTimeout()`, so `HttpClient` keeps its default `timeout_ms_ = 30000` (`http_client.h:102`). That matches the exact 30,000 ms header timeout in Retry 1.
- The 73+ s stall on attempt 2 is the same `EspSsl::Connect()` `cfg.timeout_ms = 0` defect that my smoke-test Review 2 confirmed for v6.1.1. With that setting, the outer handshake loop in `esp_tls_conn_new_sync()` has no deadline.

## 3. Question 1: the B2 fallback gate

**Recovery safety is already met, so it doesn't need to block Stage B.** The fallback exists so the device can be returned to a working image if PR #9 misbehaves. The report already shows:
- `ota_1` matches the B2 archive by readback;
- the slot switch is a verified 5-byte `otadata` change;
- B2 boots from `0x510000` on 2/2 boots, reaches idle on Run 1, and keeps its settings;
- zero panics.

Stage B writes `ota_0` only. A B2 voice failure caused by B2's own upstream defects doesn't make the fallback less recoverable.

**Still, I suggest one settled B2 voice check before Stage B, as a baseline rather than a gate.** It takes a few minutes and uses that day's network. It also tests the settle protocol itself, which then applies unchanged to every PR #9 run. Suggested protocol for every build:
1. **Before booting:** confirm `api.tenclass.net` responds from the host with a quick HTTPS request. If it doesn't, wait. That is the cloud or WAN, not the device.
2. **Boot with no touches** until all of these hold:
   - SNTP synced;
   - `idle` reached;
   - at least 60 s since boot;
   - two consecutive idle `SystemInfo` lines with steady free SRAM.

   Touches reset the `SystemInfo` timer, which is why Run 1 logged none.
3. **Tap once,** record free SRAM at the tap, and note whether the UDP channel opens.
4. **Pass for the baseline:** the first settled session opens and completes at least 2 turns, on up to 2 boots.
5. **If `CheckVersion` stalls for more than 60 s,** stop and treat it as a network event (Issue 1), not a memory result.

**On "largest block above 3 KB" as the gate:** it is the right *physical* condition, ≥ ~3.1 KB contiguous internal plus room for the TCB. But it **can't be read** in XiaoZhi idle today. `SystemInfo` logs only free and min, and the largest block is logged only at AFE creation. B2 is frozen, and PR #9's code is locked, so for now the gate has to be **behavioral**: the first settled tap opens the UDP channel. Whether a 60 s settle actually restores the largest block is **unproven**:
- B2 Run 2, which connected at 54.9 s, already had 3,456 B right after AFE creation;
- Run 1 (2,944 B) never tried a voice session.

The settled B2 check is the first test of that.

**If B2 fails the settled check on 2 boots,** record it and proceed to Stage B anyway. Then retire "no worse than B2" as the bar, in favor of a fixed target. Suggested target for C1:
- the first settled tap opens the UDP channel in at least 9 of 10 sessions across runs;
- `errno=12` per listening minute at or below B2's best observed run;
- once logging exists (§4), idle largest internal block ≥ 4 KB. That covers the 3,072 B stack, the TCB and headers, with ~0.5 KB margin.

## 4. Question 2: sequencing

1. **PR #9 Stage B now**, after the B2 baseline, using the same settle protocol and the gates from my PR #9 code review:
   - same-provider cold-boot checkpoints;
   - no resampler-open line;
   - two scripted XiaoZhi runs;
   - a Gemini repeat.

   PR #9 is merged, and keeping its scope frozen is right.
2. **PR #10, a TLS timeout bound, next.** The smallest effective change is a pinned `esp-ml307` patch setting `cfg.timeout_ms` (e.g. 15000) in `EspSsl::Connect()`. It fixes both the XiaoZhi `CheckVersion` hang and the Gemini `ws->Connect()` hang. Optionally, `Ota::SetupHttp()` could set a shorter header timeout than 30 s. Keep the deadline that also covers DNS, and connect cancellation, as a second step unless they are cheap. Verify on both providers.
3. **The XiaoZhi headroom PR after PR #10.** The biggest lever the report found is not `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`. It is the **3 KB internal stack that `udp_receive` takes on every XiaoZhi session**, plus `ssl_receive`'s 4 KB for Gemini.
   - Moving those receive-task stacks to PSRAM with `xTaskCreateWithCaps(..., MALLOC_CAP_SPIRAM)`, via a pinned `esp-ml307` patch, removes the cliff directly. C1 already enables `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM`.
   - **Apply PR #6's lesson:** these tasks end with `vTaskDelete(NULL)`. A task created with caps must not self-delete into IDF's helper path, which needs internal RAM. The patch needs the park-and-reap-by-owner pattern PR #6 used, plus a review of anything the task does while the flash cache is disabled.
   - The same PR should add one line of telemetry: the largest internal block at idle and at listening start. That makes the 4 KB target measurable.
   - Evaluate `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` only afterwards, and separately, as my earlier reviews recommended.

## 5. Small notes on the report

- The −100 B shift at 2.83 s on the byte-identical B2 binary (75,067 B today against 75,167 B earlier) fits the NVS-entry explanation the report offers. It is another reason to compare boots with the same provider setting and NVS state.
- After AFE creation, B2 played the activation sound, which keeps audio output powered for about 15 s. Taps in that window run with less free memory, which is another reason to wait for the settle protocol.

## 6. Status

- **Report:** accepted. Both causes are confirmed in source, and both are pre-existing and shared by B2 and C1.
- **B2 fallback:** safety met. One settled baseline check is suggested before Stage B, and it is not a blocker.
- **Order:** PR #9 Stage B, then PR #10 (TLS timeout), then the XiaoZhi headroom PR (receive-task stacks to PSRAM plus largest-block telemetry), then any `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` evaluation.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a read-only review of a published report and of source code. It authorizes no device operation, slot change, flash or NVS change. Stage B and any B2 check are Ele's decision.

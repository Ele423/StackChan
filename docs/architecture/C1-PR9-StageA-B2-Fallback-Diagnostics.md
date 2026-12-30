# C1 PR #9 Stage A — Frozen B2 Fallback Diagnostics (`Ota::CheckVersion()` Hang & `EspUdp` `native=12`)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Merged C1 PR #9 Head:** `qubito-c1-provider-framework` @ `9ccda2461f960e65ca3f5300d6962a010603c300` (post-merge CI [`#52840740417`](https://github.com/Ele423/StackChan/actions/runs/52840740417), locked artifact `18277533603`, `stack-chan.bin` SHA-256 `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`)  
**Tested Fallback Firmware (`ota_1`):** Frozen B2 (`bce6eb161620ccdc50f017654a5f42bd7c05551c`, `0x510000`, `3,817,536 B` / `0x3a4040`, SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`, Compile time `Dec 25 2026 20:56:19`, ELF SHA-256 `757eec46e...`)  
**Related Documents:**
- [`C1-PR8-XiaoZhi-three-build-comparison.md`](C1-PR8-XiaoZhi-three-build-comparison.md) (`7799613`)
- [`C1-PR8-01-Gemini-smoke-test-evidence.md`](C1-PR8-01-Gemini-smoke-test-evidence.md) Revision 2 (`3b8a44e`)
- [`reviews/handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md`](reviews/handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md) Revision 2 (`e8e0bef`)
- [`reviews/review_C1_PR9_Claude_2026-12-30_Review-1.md`](reviews/review_C1_PR9_Claude_2026-12-30_Review-1.md) (`7e8bcc6`) & [`reviews/review_C1_PR9_ChatGPT_2026-12-30_Review-2.md`](reviews/review_C1_PR9_ChatGPT_2026-12-30_Review-2.md) (`1cf5a37`)

**Status:** **ALL DEVICE TESTING STOPPED.** Stage B (`ota_0` write of PR #9 artifact `18277533603`) remains **UNAUTHORIZED / HELD**. Zero firmware writes, zero `ota_0` modifications, and zero NVS edits were performed. Device remains on untouched Frozen B2 (`ota_1`, `seq=12`). **Overall C1 device readiness remains WAIT.**

---

## 1. Executive Summary

During the mandatory pre-flash **Stage A** fallback verification of untouched **Frozen B2 (`ota_1`)** prior to considering PR #9 Stage B (`ota_0` write), all artifact provenance, partition-fit, instrumentation, `otadata`, and Frozen B2 boot-identity gates **PASSED**, but two **independent, pre-existing upstream defects** prevented the Stage A4 Frozen B2 operational voice check from completing:

1. **Issue 1 — `Ota::CheckVersion()` Activation Timeout & `73+ s` Hang** *(Stage A4 Retry 1, log `b5631c91...6d61`)*:
   - Attempt 1 to `api.tenclass.net:443` took `6,180 ms` to establish TLS and then timed out after `30,000 ms` (`HttpClient::timeout_ms_ = 30000`) waiting for HTTP response headers.
   - Attempt 2 (`54.492 s -> 127.842 s+`) stalled indefinitely (`73+ s`) inside `esp_tls_conn_new_sync()` because `78/esp-ml307@39638f2a` `EspSsl::Connect()` leaves `esp_tls_cfg_t::timeout_ms = 0`, which disables ESP-IDF v6.1.1's outer handshake deadline (`esp_tls.c:598`: `else if (ret == 0 && cfg->timeout_ms > 0)`).
   - **Not an OOM:** internal SRAM remained `16,303–24,995 B` (`min=14,008 B`) throughout `activating`.
2. **Issue 2 — `EspUdp` Receive-Task Creation Failure (`native=12` / `ENOMEM`)** *(Stage A4 Run 1, log `80889042...456f`)*:
   - Frozen B2 booted cleanly from `ota_1`, connected Wi-Fi and MQTT, created WakeNet AFE (`free=10,287 B`, **`largest=2,816 B`**), and reached `idle`.
   - Five voice-session attempts (`19.51 s`–`40.43 s`) all failed in `EspUdp::Connect()` (`src/esp/esp_udp.cc:62-75`) when plain `xTaskCreate(..., "udp_receive", 3072, ...)` returned `pdFAIL` -> `ENOMEM` (`12`).
   - On ESP-IDF v6.1.1, `portSTACK_TYPE` is `uint8_t` (`portmacro.h:78,81`) and `xTaskCreate()` allocates from `MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT` (`heap_idf.c:43,55`) — **never PSRAM**, even when `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y` is enabled in C1. Thus `EspUdp::Connect()` requires a **contiguous `>= 3,072 B` internal-SRAM block** (+ TCB ~352–376 B + heap headers), whereas Frozen B2 itself had `largest = 2,816 B` (`256 B` short) immediately after AFE creation.

**Crucial provenance conclusion:** Both defects exist identically in **Frozen B2 (`bce6eb1`)** and **C1 (`9ccda24`)** because both share `xiaozhi-esp32 v2.5.2`, `78/esp-ml307@39638f2a`, and `espressif/esp-idf@v6.1.1`. Neither was introduced by PR #8 or PR #9.

---

## 2. Phase 0 & Stage A Provenance and Preflight Checklist

### 2.1 Locked PR #9 Target Artifact (Not Written to Device)
*(Pre-merge PR artifact `18277475909` from run `#52837547438` / `a201207` is explicitly excluded; only the post-merge branch artifact is locked.)*

| Field | Verified Value |
|---|---|
| **Merged Commit** | `9ccda2461f960e65ca3f5300d6962a010603c300` (`qubito-c1-provider-framework`) |
| **Post-Merge CI Run** | [`#52840740417`](https://github.com/Ele423/StackChan/actions/runs/52840740417) (`event=push`, `conclusion=success`) |
| **Artifact ID / Name** | **`18277533603`** / `qubito-c1-cores3-firmware` |
| **ZIP Size / SHA-256** | `2,334,459 B` / `70fd0090061433db6f470e65b59cba1c62a01c9c9fe9db91b004de4a44276b43` |
| **`stack-chan.bin` Size / Fit** | `3,879,216 B` (`0x3b3130`) vs. `ota_0` `5,177,344 B` (`0x4f0000`) -> `1,298,128 B` (`25.07%`) free |
| **`stack-chan.bin` SHA-256** | `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865` |
| **Compile Time / ELF SHA-256** | `Dec 30 2026 21:14:15` / `0f59640885fc3aae940ee3ed0173ac832c83b35b154306f81cf50a526b7cadab` |
| **ELF Static DRAM / Singleton** | `DRAM_DATA_BSS = 77,200 B` / `Application::GetInstance()::instance = 3,784 B` |
| **Binary Instrumentation Proof** | `.rodata` verified in extracted `stack-chan.bin`: `0x0074f2` `"Lazily opened external PCM output resampler (16000 -> %lu Hz)"`, `0x00749b` `"Failed to lazily open external PCM output resampler (16000 -> %lu Hz): %d"`; default `INFO` log level; zero `esp_log_level_set`/`LOG_LOCAL_LEVEL` overrides. |

### 2.2 Stage A Device Inspection & Switch Provenance (Zero Firmware Writes)

| Artifact / Capture | SHA-256 | Verified Contents |
|---|---|---|
| Live `ota_0` readback (`0x20000`, `3,878,864 B`, Stage A2) | `7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065` | Exact C1 PR #8 (`362a394`) image, untouched |
| Live `ota_1` readback (`0x510000`, `3,817,536 B`, Stage A2) | `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df` | Exact archived Frozen B2 (`bce6eb1`) image, untouched |
| `pre-stageA3-otadata.bin` (`0xd000..0xefff`) | `88a7673f9f576ed099b58d4f7da2d50ea9de1b4471088ce2d28bb193daa7cbe9` | Sector 0: `seq=10 (ota_1) VALID crc=0x90421f9b`; Sector 1: `seq=11 (ota_0) UNDEFINED crc=0x28fe78fe` |
| `post-stageA3-otadata.bin` (`0xd000..0xefff`) | `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` | Sector 0: `seq=12 (ota_1) VALID crc=0xb5294047`; Sector 1: `seq=11 (ota_0) UNDEFINED crc=0x28fe78fe`; **only 5 bytes changed** (`0x0`, `0x1c..0x1f`) in Sector 0 |
| `stageA4-b2-fallback-boot.log` (Run 1) | `8088904268044cf04fc23d525c54f18a70e260527e4280d769ff7c174740456f` | Booted B2 (`0x510000`), reached `idle`, 5/5 voice attempts failed (`EspUdp` `native=12`) |
| `stageA4-b2-fallback-retry1.log` (Retry 1) | `b5631c91dc1a32c6cbee6b43d95700c184dcbf31430d287db70eeaa2c17e6d61` | Booted B2 (`0x510000`), blocked in `activating` by `api.tenclass.net:443` 30 s HTTP timeout + `73+ s` TLS stall |

### 2.3 Preflight Checklist (`PASS` / `FAIL` / `NOT VERIFIED`)

| # | Check | Status |
|---|---|---|
| **P1–P6** | Post-merge CI `#52840740417` (`9ccda24`), artifact `18277533603` ZIP/BIN hashes (VM + host), `ota_0` partition fit, compiled-in resampler instrumentation | **PASS** |
| **P7** | Single CoreS3 USB port; live partition table + `ota_0` (`362a394`) + `ota_1` (Frozen B2 `10aa7140...6df`) + `otadata` CRCs verified read-only (Stage A2) | **PASS** |
| **P8a** | Stage A3: `otadata` switched to `ota_1`, pre/post dumps preserved, CRCs valid, `max(seq)=12` selects `ota_1`, 5-byte diff strictly in Sector 0 | **PASS** |
| **P8b** | Stage A4 boot & settings: Frozen B2 booted from `0x510000` (`Dec 25 2026 20:56:19`, `ELF 757eec46e...`) on 2/2 boots, Wi-Fi connected, zero panics/AES/SHA errors | **PASS** |
| **P8c** | Stage A4 operational voice check on Frozen B2 (`ota_1`) | **FAIL / INCOMPLETE** *(Run 1: 5/5 `EspUdp` `native=12`; Retry 1: blocked in `Ota::CheckVersion()`)* |
| **P9** | Live runtime `INFO` log emission & hardware gates on PR #9 build (`ota_0`) | **NOT VERIFIED** *(Stage B UNAUTHORIZED / HELD)* |

---

## 3. Issue 1 — Source-Level Root Cause: `Ota::CheckVersion()` Timeout & `73+ s` Hang

### 3.1 Exact Call Path
1. **`Application::HandleNetworkConnectedEvent()`** (`firmware/xiaozhi-esp32/main/application.cc:315-328`): transitions to `kDeviceStateActivating` and creates FreeRTOS task `"activation"` (`4096 * 2` = `8,192 B` internal-SRAM stack via `xTaskCreate()`).
2. **`Application::ActivationTask()` -> `CheckNewVersion()`** (`application.cc:396-411`, `475-524`): loops up to `MAX_RETRY` calling `ota_->CheckVersion()` with exponential retry delay starting at `retry_delay = 10` seconds (`application.cc:477,513-520`).
3. **`Ota::CheckVersion()` -> `Ota::SetupHttp()`** (`firmware/xiaozhi-esp32/main/ota.cc:65-82`, `87-123`): creates `Http` via `network->CreateHttp(0)` (`ota.cc:68`), sets headers, and calls `http->Open("POST", url)` (`ota.cc:107`) followed by `http->GetStatusCode()` (`ota.cc:112`).
4. **`Ota::SetupHttp()` never calls `http->SetTimeout(...)`**: `HttpClient` (`78/esp-ml307@39638f2a`, `include/http_client.h:102`) therefore uses its default `timeout_ms_ = 30000` (`30 s`).
5. **`HttpClient::Open()` -> `EspSsl::Connect()`** (`src/http_client.cc:213`, `src/esp/esp_ssl.cc:47-114`):
   ```cpp
   esp_tls_cfg_t cfg = {};
   cfg.crt_bundle_attach = esp_crt_bundle_attach;
   int ret = esp_tls_conn_new_sync(host.c_str(), host.length(), port, &cfg, tls_client_);
   ```
   **`cfg.timeout_ms` is left at `0`.**

### 3.2 Exact Timeout Behavior vs. `stageA4-b2-fallback-retry1.log`

| Phase in Retry 1 Log | Observed Timestamp & Log | Exact Source Mechanism |
|---|---|---|
| **Attempt 1 TLS connect** | `8.122 s -> 14.302 s` (`cost=6,180 ms`) | `esp_tls.c:308-321,430,444` (ESP-IDF v6.1.1): with `cfg->timeout_ms == 0`, `SO_RCVTIMEO`/`SO_SNDTIMEO` and the TCP `select()` default to `ESP_TLS_DEFAULT_CONN_TIMEOUT = 10 s`; DNS (`esp_tls_hostname_to_fd()`) has no explicit deadline. TLS handshake completed slowly in `6.18 s`. |
| **Attempt 1 HTTP header wait** | `14.302 s -> 44.302 s` (**exact `30,000 ms`**): `E (44302) HttpClient: Wait for HTTP headers receive timeout` | `http_client.cc:634-646`: `HttpClient::GetStatusCode()` waits `pdMS_TO_TICKS(timeout_ms_)` = `30,000 ms` on `EC801E_HTTP_EVENT_HEADERS_RECEIVED \| EC801E_HTTP_EVENT_ERROR`, then returns `NetworkError::Timeout()`. |
| **Retry backoff** | `44.312 s -> 54.492 s` (`~10.18 s`) | `application.cc:509-519`: shows `cloud_off` alert, sleeps `retry_delay = 10 s`, doubles `retry_delay` to `20 s`. |
| **Attempt 2 `73+ s` stall** | `54.492 s -> 127.842 s+` (no `Established new connection`, no timeout error before user stopped monitor) | `esp_tls_mbedtls.c:283-316`: when `mbedtls_ssl_handshake()` hits `SO_RCVTIMEO` (`10 s`) waiting on a stalled peer, it returns `ESP_TLS_ERR_SSL_WANT_READ` -> `esp_mbedtls_handshake()` returns **`0`**. In `esp_tls_conn_new_sync()` (`esp_tls.c:591-606`), the outer loop checks `else if (ret == 0 && cfg->timeout_ms > 0)`. Because `EspSsl::Connect()` left **`cfg.timeout_ms == 0`**, the deadline check is **disabled** and `while (1)` loops indefinitely unless the peer sends TCP RST/FIN. |

### 3.3 Memory Status During Retry 1
- Internal SRAM stayed at `16,303–24,995 B` (`min=14,008 B`) from `17.8 s` through `127.8 s` (before AFE creation). Retry 1 was **not** a memory failure; it was an external `api.tenclass.net:443` latency/stall compounded by `EspSsl::Connect()`'s `cfg.timeout_ms = 0` infinite-handshake defect.

---

## 4. Issue 2 — Source-Level Root Cause: `EspUdp` Receive-Task Creation Failure (`native=12`)

### 4.1 Exact Call Path
1. **`Application::ContinueOpenAudioChannel()`** (`application.cc:893-904`) -> **`MqttProtocol::OpenAudioChannel()`** (`firmware/xiaozhi-esp32/main/protocols/mqtt_protocol.cc:274-385`).
2. MQTT `hello` succeeds (`MQTT: Session ID: ...`), and `mqtt_protocol.cc:371` calls `udp->Connect(udp_server_, udp_port_)`.
3. **`EspUdp::Connect()`** (`78/esp-ml307@39638f2a`, `src/esp/esp_udp.cc:62-75`):
   ```cpp
   BaseType_t rc = xTaskCreate([](void* arg) {
       EspUdp* udp = (EspUdp*)arg;
       udp->ReceiveTask();
       xEventGroupSetBits(udp->event_group_, ESP_UDP_EVENT_RECEIVE_TASK_EXIT);
       vTaskDelete(NULL);
   }, "udp_receive", 3072, this, 1, &receive_task_handle_);
   if (rc != pdPASS) {
       ESP_LOGE(TAG, "Failed to create receive task");
       connected_ = false;
       receive_task_handle_ = nullptr;
       close(udp_fd_);
       udp_fd_ = -1;
       return Fail(NetworkError::FromErrno(ENOMEM));
   }
   ```
   `ENOMEM == 12` -> `mqtt_protocol.cc:372` logs `Failed to connect UDP audio channel: Connection failed (connect_failed, native=12)`.

### 4.2 Exact Memory Requirements (Verified in ESP-IDF v6.1.1)
1. **Stack size in bytes:** In ESP-IDF v6.1.1 Xtensa (`components/freertos/FreeRTOS-Kernel/portable/xtensa/include/freertos/portmacro.h:78,81`), `#define portSTACK_TYPE uint8_t` / `typedef portSTACK_TYPE StackType_t;`. Therefore `usStackDepth = 3072` allocates one **contiguous `3,072`-byte stack**, plus one separate **`sizeof(TCB_t)` (~352–376 B) TCB** (plus allocator block metadata).
2. **Hard-coded internal-SRAM capability:** Plain `xTaskCreate()` allocates via `pvPortMalloc()` (`components/freertos/heap_idf.c:43,55`):
   ```c
   #define portFREERTOS_HEAP_CAPS ( MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT )
   pvReturn = heap_caps_malloc(xWantedSize, portFREERTOS_HEAP_CAPS);
   ```
3. **Why `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y` does not change `EspUdp`:** Even in C1 (where `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y` is enabled in `sdkconfig.defaults`, whereas Frozen B2 does not enable it), **plain `xTaskCreate()` never allocates from PSRAM** — only explicit `xTaskCreateWithCaps(..., MALLOC_CAP_SPIRAM)` / `xTaskCreatePinnedToCoreWithCaps(...)` uses PSRAM (`components/freertos/esp_additions/idf_additions.c:31-51`).
4. **Hard admission threshold:** Opening a XiaoZhi UDP audio channel in **either** Frozen B2 or C1 requires **`heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= 3,072 B`** (plus block overhead), regardless of total fragmented internal SRAM or free PSRAM.

### 4.3 Three-Way Quantitative Comparison Across Identical Frozen B2 (`ota_1`, `10aa7140...6df`)

| Metric / Checkpoint | Earlier B2 Run 1 (`phase1-b2-boot.log`) | Earlier B2 Run 2 (`b2-xiaozhi-active-baseline.log`) | Stage A4 Run 1 (`stageA4-b2-fallback-boot.log`) | Stage A4 Retry 1 (`stageA4-b2-fallback-retry1.log`) |
|---|---|---|---|---|
| **Boot identity** | `0x510000`, `Dec 25 2026 20:56:19`, `757eec46e...` | Same | Same | Same |
| **`heap_init` internal RAM** | `185 + 21 + 32 KiB` | Same | Same | Same |
| **`2.83 s` `After board/audio init`** | `free=75,167 B`, `min=39,828 B` | `free=75,167 B`, `min=39,828 B` | **`free=75,067 B`, `min=40,084 B`** (`-100 B`) | **`free=75,067 B`, `min=40,084 B`** (`-100 B`) |
| **`Before AFE create`** | `free=22,867`, `largest=8,704 B` | `free=22,619`, `largest=8,192 B` | `free=22,719`, `largest=8,192 B` | Not reached |
| **`After AFE create` vs. `3,072 B` `udp_receive` threshold** | `free=10,787`, **`largest=2,944 B`** (`-128 B` below `3,072 B`) | `free=10,775`, **`largest=3,456 B`** (`+384 B` above `3,072 B`) | `free=10,287`, **`largest=2,816 B`** (`-256 B` below `3,072 B`) | Not reached |
| **`SNTP time synchronized`** | Yes | Yes (before `19.84 s`) | Not logged by `40.86 s` | Not reached |
| **Settled `idle` `SystemInfo`** | `16,355 B` (`22.8 s`) | `16,331–16,375 B` (`19.8–49.8 s`) | Not logged *(taps every 3–8 s reset `clock_ticks_ = 0` at `application.cc:1094`)* | Not reached |
| **1st `idle -> connecting` outcome** | Not tested (boot-only) | `54.93 s` -> **Connected** (12 turns across 2 sessions) | `19.51–40.43 s` -> **5/5 FAIL** (`EspUdp: Failed to create receive task`, `native=12`) | Not reached (`activating` hang) |

Additional startup-window detail in Stage A4 Run 1: immediately after `After AFE create` (`12.31 s`), `HandleActivationDoneEvent()` (`application.cc:391`) played `OGG_SUCCESS` (`12.36–12.38 s`), enabling speaker output (`AUDIO_POWER_TIMEOUT_MS = 15,000 ms`, `audio_service.h:51`, through `~27.4 s`), and repeated taps at `19.51 s`, `26.08 s`, `34.42 s`, `37.64 s`, and `40.43 s` reset `clock_ticks_ = 0` (`application.cc:1094`), preventing any 10-second `SystemInfo` log line from printing.

---

## 5. What the Previous Evidence Establishes (Facts vs. Unproven Hypotheses)

### 5.1 Established Facts (Measured or Source-Proven)
1. **Frozen B2 in `ota_1` (`10aa7140...6df`) is uncorrupted and bootable:** It verified identically by flash readback (Stage A2), booted from `0x510000` on 2/2 Stage A4 boots (`Dec 25 2026 20:56:19`, `ELF 757eec46e...`), connected to saved Wi-Fi, and exhibited zero panics or AES/SHA errors.
2. **Both Issue 1 and Issue 2 are pre-existing upstream (`78/esp-ml307` / `xiaozhi-esp32` / Frozen B2) defects** — neither was introduced by PR #8 or PR #9.
3. **Frozen B2 itself operates on a razor-thin contiguous-block cliff for `EspUdp`:** On **2 of 3** observed Frozen B2 boots that reached AFE creation (`2,944 B` in Run 1 and `2,816 B` in Stage A4 Run 1), `largest` immediately after AFE creation was **below** the `3,072 B` contiguous internal-SRAM requirement of `xTaskCreate("udp_receive", 3072)`.
4. **Stage A4 Retry 1 neither confirms nor refutes Issue 2**, because it blocked inside `Ota::CheckVersion()` before reaching `MQTT: Connected`, `AFE`, `SNTP`, or `idle`.

### 5.2 Unproven Hypotheses (Explicitly Not Claimed as Fact)
1. **Whether Stage A4 Run 1's `largest` block would have recovered `>= 3,072 B` if left undisturbed in `idle` for 45–55 s:** Unobserved because Run 1 tapped between `19.5–40.4 s` and Retry 1 never reached `idle`.
2. **Root cause of the `-100 B` deterministic shift at `2.83 s` (`75,167 B` 2/2 earlier -> `75,067 B` 2/2 today) on the byte-identical Frozen B2 binary:** Plausibly extra NVS entries written into `qubito_ai` during Gemini Live setup increasing NVS RAM cache slightly during boot; not independently verified via NVS inspection.
3. **Whether `api.tenclass.net:443` latency/stall in Retry 1 was a transient cloud outage or local WAN/AP packet loss:** Not independently checked from the host.

---

## 6. Recommended Next Steps & Governance Questions for Independent Review

**No further hardware retry is proposed here.** Before authorizing any additional device operation, Claude and ChatGPT are asked to review this diagnostic record and advise on three decoupled decisions:

1. **Frozen B2 Fallback Gate Ruling (Before PR #9 Stage B):**
   - Given that Frozen B2 (`10aa7140...6df`) is hash-verified, boots cleanly from `0x510000`, preserves settings, and its Stage A4 failures stem from **two proven pre-existing upstream/B2 defects** (`EspSsl` `cfg.timeout_ms=0` + `EspUdp` `3,072 B` internal-SRAM stack against B2's `2,816–3,456 B` post-AFE `largest` block):
   - Should we **(a)** verify `api.tenclass.net` reachability from the host first and run one clean 45 s settled B2 fallback check once the cloud is healthy, **or (b)** treat Frozen B2's `ota_1` bootability + hash integrity as verified recovery safety and proceed under separate authorization to PR #9 Stage B (`ota_0` write of `18277533603`) to measure PR #9's actual pre-init internal-SRAM recovery?
2. **Keep PR #9 (`9ccda24`) Scope Frozen:**
   - Do **not** mix timeout or `EspUdp` changes into PR #9; PR #9 is already merged, reviewed, and verified (`18277533603`) for the C1-specific `+808 B` pre-init runtime SRAM delta.
3. **Sequencing of Two Dedicated Follow-Up PRs (After PR #9 Measurement):**
   - **Proposed PR #10 — Connection-Timeout Hardening (`EspSsl` / WSS / HTTP):** Fix `EspSsl::Connect()` leaving `cfg.timeout_ms = 0` (plus DNS/overall deadline & cancellation), eliminating **both** the XiaoZhi `Ota::CheckVersion()` `73+ s` hang and the Gemini Live `ws->Connect()` `64+ s` hang (`PR8-01 run2`).
   - **Dedicated XiaoZhi Internal-SRAM Headroom PR (Separate from PR #9 and PR #10):** Address the `3,072 B` `EspUdp` `udp_receive` internal-SRAM cliff and active-listening `EspUdp errno=12` (e.g., evaluating PSRAM-backed `udp_receive` stack via `xTaskCreateWithCaps(..., MALLOC_CAP_SPIRAM)` where safe and/or `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` with targeted `largest`-block telemetry).

---

## 7. Evidence & Authorization Boundary

- This document is a **read-only diagnostic report**.
- Zero firmware edits, zero PR/merge actions, zero OTA slot changes, zero NVS modifications, and zero device operations were performed in preparing this report.
- **Stage B (`ota_0` write) remains UNAUTHORIZED / HELD. Overall C1 device readiness remains WAIT.**

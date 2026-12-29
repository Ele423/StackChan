# Qubito C1 Post-E4 XiaoZhi Regression Validation (Work Item 3)

**Status:** **FAIL** (Revision 3 — adds byte-exact ELF / `idf.py size-components` / `sdkconfig` attribution for `bce6eb1` vs. `b055f40` and tightly scoped PR #8 proposal for ChatGPT & Claude review; C1 branch `b055f40` untouched; zero firmware code or device changes made)  
**Date:** 2026-12-29  
**Firmware Tested:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (`ota_0`, `0x20000`, `Dec 29 2026 04:52:47`, `ELF 3f722a979...`, SHA-256 `f1b3aecf48053e4d3cbfc28a55939bf227de0e38ee34d89c680195d92f736ff3`)

### Preserved Reference Logs (Retained in Controlled Local Evidence Archive; Raw Logs Not Published to Protect Network/Device Privacy)
- **Work Item 3 controlled run (`b055f40`):** `xiaozhi-10turn.log` — SHA-256 `0121142bf6033b6eac6d45608e882fc4adc3f06dd9c657b40b5a92476d5358d6`
- **Earlier E4 Part B run (`b055f40`):** `c1-xiaozhi-e4-regression.log` — SHA-256 `92bd11b6b4d97918cd1213c8be72483641ee4095a77ddf66384bf09dc957576b`
- **PR #5 Stage 1 boot-to-idle reference (`8aa7233`, pre-PR #6 & pre-PR #7, hardware AES enabled):** `c1-boot-stage1.log` — SHA-256 `18aeaa45775a6a09b21dbf2eb3f35cb64e66c1a1ce9b2a777f4327f968d60f32` (`Dec 28 2026 19:37:05`, `ELF b34855854...`)
- **Frozen B2 boot-to-idle memory reference (`bce6eb1`, `ota_1`):** `phase1-b2-boot.log` — SHA-256 `95a61240f09e48bc162a3e54e3dbf1a2dac680441775b9b2492f37c80270a3bc` (`Dec 25 2026 20:56:19`, `ELF 757eec46e...`)

---

## 1. Executive Summary & Disposition

**Disposition: FAIL (C1 Device Readiness: WAIT)**

On unmodified `b055f40`, the controlled Work Item 3 XiaoZhi run **failed on the first voice session (`0` turns completed)**:
- Zero `esp-aes` errors, zero `esp-sha` errors, and zero panics or unexpected reboots occurred.
- Immediately after entering `listening` (MQTT + UDP audio channel open, `82.477 s`), repeated **`EspUdp: Send failed: ret=-1, errno=12`** (`ENOMEM`) errors occurred continuously from `83.307 s` to `100.527 s` (`17.22 s`), with `SystemInfo: free sram: 5,399 B` recorded at `91.847 s` (`minimal sram: 160 B` is the historical low-water mark recorded earlier during AFE/WakeNet initialization, not the free SRAM at failure).
- At `100.557 s`, XiaoZhi closed the audio channel (`MQTT: Closing audio channel, send_goodbye: 1`, `listening -> idle`) with zero turns completed.
- Corroborating evidence from the earlier E4 Part B run (`c1-xiaozhi-e4-regression.log`) confirms this was not isolated: that run also recorded **`142` total `EspUdp: Send failed: ret=-1, errno=12`** errors starting immediately upon entering `listening` (`59.520 s`, `free sram: 4,899 B` at `68.250 s`, historical watermark `minimal sram: 316 B`), before later recovering as free SRAM rose to `8,387–10,499 B`.
- **New third data point (Claude Review 1 §5):** Inspecting the archived PR #5 (`8aa7233`, hardware AES still enabled) Stage 1 XiaoZhi boot-to-idle log (`c1-boot-stage1.log`) demonstrates that **the ~2.3 KB `heap_init` deficit and ~3.0 KB post-AFE/idle internal-SRAM loss already existed in `8aa7233`**, **before** PR #6 (PSRAM task stacks) and PR #7 (`CONFIG_MBEDTLS_HARDWARE_AES=n`).

---

## 2. Measured Evidence: Four-Way Internal SRAM Comparison (B2 vs. `8aa7233` vs. `b055f40`)

*Scope note (`XZ-R4`):* Frozen B2 (`phase1-b2-boot.log`) and PR #5 (`c1-boot-stage1.log`) are **boot-to-idle memory references**, not controlled active multi-turn voice sessions. All measurements below are direct serial-log values from the same physical CoreS3 device:

| Boot / Lifecycle Checkpoint | Frozen B2 (`phase1-b2-boot.log`, `bce6eb1`, boot-to-idle ref) | PR #5 (`c1-boot-stage1.log`, `8aa7233`, HW AES ON, boot-to-idle ref) | C1 `b055f40` Earlier Run (`c1-xiaozhi-e4-regression.log`, 2nd boot) | C1 `b055f40` WI3 Run (`xiaozhi-10turn.log`) | Delta (`b055f40` WI3 vs. Frozen B2) |
|---|---|---|---|---|---|
| **Boot dynamic RAM pool (`heap_init`, lines 52–56)** | `0x0002E530` (`185 KiB`) + `21 KiB` + `32 KiB` | `0x0002DC00` (`183 KiB`, **`-2,352 B`** vs B2) | *(2nd boot after setup UI)* | `0x0002DC90` (`183 KiB`) + `21 KiB` + `32 KiB` | **`-2,208 B`** (`b055f40` is `+144 B` higher than `8aa7233`) |
| **After board & audio init (`~2.8 s`, line 148)** | `free=75,167 B`, `min=39,828 B` | `free=72,071 B`, `min=42,168 B` (`-3,096 B`) | `free=70,523 B`, `min=40,620 B` *(1st boot: `72,151 B`)* | `free=72,151 B`, `min=42,248 B` | **`-3,016 B`** |
| **MQTT connected (`activating -> idle`)** | `free=27,151 B`, `min=14,808 B` (`13.3 s`, L236) | `free=14,659 B`, `min=11,376 B` (`127.2 s`, L288) | `free=16,335 B`, `min=14,480 B` (`56.3 s`, L602) | `free=15,455 B`, `min=13,588 B` (`18.1 s`, L237) | **`-11,696 B`** *(transient delta also present in `8aa7233` with HW AES ON)* |
| **Before `AfeAudioEngine` create (`WakeNet`)** | `free=22,867 B`, `min=14,808 B`, `largest=8,704 B` (L246) | `free=23,635 B`, `min=11,376 B`, `largest=8,704 B` (L298) | `free=20,895 B`, `min=14,480 B`, `largest=8,704 B` (L612) | `free=19,763 B`, `min=13,168 B`, `largest=8,704 B` (L247) | **`-3,104 B`** |
| **After `AfeAudioEngine` create (`WakeNet`)** | `free=10,787 B`, **`min=2,796 B`**, `largest=2,944 B` (L255) | `free=7,795 B`, **`min=16 B`**, `largest=5,120 B` (L307) | `free=8,503 B`, **`min=316 B`**, `largest=3,840 B` (L621) | `free=7,679 B`, **`min=160 B`**, `largest=3,328 B` (L256) | **`-3,108 B`** (historical `min` watermark down `-2,636 B`) |
| **Settled pre-conversation `idle`** | `free=16,355 B`, `min=2,796 B` (`22.8 s`, L274) | `free=13,959 -> 13,971 B`, `min=16 B` (`136.8–426.8 s`, L329–358) | *(session started at `59.2 s`)* | `free=13,491 -> 13,483 B`, `min=160 B` (`27.8–77.8 s`, L277–282) | **`-2,864 B` to `-2,872 B`** |
| **Active `listening` (MQTT + UDP open)** | *(not exercised in boot-to-idle ref)* | *(not exercised; stayed `idle`, `0` `EspUdp` errors)* | `free=4,899 B` (`68.2 s`, L742), later `8,387–10,499 B`; **`142` `EspUdp errno=12` errors** | `free=5,399 B` (`91.8 s`); **continuous `EspUdp errno=12` (`83.3–100.5 s`, L296+); session aborted** | Voice session failed on WI3 run |
| **Settled post-conversation `idle`** | *(not exercised)* | *(stayed `idle`)* | `free=14,371 B`, `min=316 B` (`291–361 s`) | *(monitor stopped after failed session close)* | — |

---

## 3. Detailed Event Timeline & Evidence Locators (`xiaozhi-10turn.log`)

- **L36–47 (`0.661–0.696 s`):** Booted `b055f40` from `ota_0` (`0x20000`, `Dec 29 2026 04:52:47`, `ELF 3f722a979...`).
- **L148 (`2.837 s`):** Board + audio init complete (`free sram: 72,151 B`, `minimal sram: 42,248 B`).
- **L219 (`5.197 s`):** `MODEL_LOADER: Successfully load srmodels`.
- **L230–232 (`13.367–13.407 s`):** `Ota: Running partition: ota_0`; MQTT connecting to XiaoZhi endpoint.
- **L235–238 (`18.067–18.077 s`):** MQTT connected (`free sram: 15,455 B`, `minimal sram: 13,588 B`), `State: activating -> idle`.
- **L245–256 (`18.247–18.417 s`):** `AfeAudioEngine` created with `WakeNet(wn9l_histackchan_tts3)`:
  - Before (L247): `free=19,763 B`, `min=13,168 B`, `largest=8,704 B`
  - After (L256): `free=7,679 B`, `min=160 B` *(historical low-water mark established here)*, `largest=3,328 B`
- **L277–282 (`27.847–77.847 s`):** Settled `idle` for 50 s (`free sram: 13,491 -> 13,483 B`, watermark `minimal sram: 160 B`).
- **L283–293 (`82.177–82.477 s`):** User woke Qubito (`idle -> connecting -> listening`, `MQTT: Session ID: 62df4296`).
- **L296+ (`83.307–100.527 s`):** Continuous `E (...) EspUdp: Send failed: ret=-1, errno=12` (`ENOMEM`) at ~60 ms cadence for `17.22 s`. At `91.847 s`, `SystemInfo: free sram: 5,399 B` (watermark `minimal sram: 160 B`).
- **`100.557 s`:** `MQTT: Closing audio channel, send_goodbye: 1`, `State: listening -> idle` (`0` turns completed).

---

## 4. Measured Facts vs. Remaining Open Runtime Items (`XZ-R2`, `XZ-R3`)

### Verified Measured Facts
1. **Zero AES/SHA errors and zero panics:** No `esp-aes`, `esp-sha`, `Abort`, `Guru`, `panic`, or `assert` lines appeared in `c1-xiaozhi-e4-regression.log`, `xiaozhi-10turn.log`, or `c1-boot-stage1.log`.
2. **Lower internal-heap headroom relative to Frozen B2 boot-to-idle reference:** `b055f40` reports a `2,208 B` lower free dynamic heap at `heap_init`, `~3,016–3,108 B` lower free heap across post-audio init, pre-AFE, and post-AFE checkpoints, and `~2,864–2,872 B` lower settled idle free heap compared to `phase1-b2-boot.log`.
3. **Regression predates PR #6 and PR #7 (`8aa7233` evidence):** PR #5 (`8aa7233`, with hardware AES still enabled and before PSRAM task stacks) already showed a `2,352 B` lower `heap_init` pool (`0x2DC00`), `7,795 B` post-AFE free SRAM (`min=16 B`), `14,659 B` post-MQTT free SRAM, and `13,959–13,971 B` settled idle SRAM. Thus neither PR #6 nor PR #7 (`CONFIG_MBEDTLS_HARDWARE_AES=n`) introduced the XiaoZhi internal-SRAM loss.
4. **Static internal-DRAM growth (`+2,208 B`) is now ELF-proven (`XZ-R2` resolved for static portion; see §7):** Clean ESP-IDF v6.1.1 builds of Frozen B2 (`bce6eb1`) and C1 (`b055f40`) reproduce exact CI binary sizes (`0x3a4040` and `0x3b31f0`) and show **100% of the static internal-DRAM growth** comes from a single `.bss` symbol in `libmain.a`: **`Application::GetInstance()::instance` (`3,712 B -> 6,072 B`, `+2,360 B`)**, partially offset by `-148 B` saved in internal DRAM from disabling `CONFIG_MBEDTLS_HARDWARE_AES` (net `+2,208 B` total DRAM, matching the live hardware `heap_init` delta to the exact byte).
5. **UDP transmission failures during active listening (`XZ-R3`):** The repeated `EspUdp: Send failed: ret=-1, errno=12` failures at `~5,399 B` free SRAM (`~4,899 B` in the earlier run) are **consistent with allocation pressure in the UDP transmission path**. The exact failing allocation site and required heap-capability pool remain uninstrumented in existing logs.

### Remaining Unattributed Runtime Delta (Open, Not Yet Directly Profiled)
1. **Additional `~808 B` post-boot dynamic internal SRAM delta (`-3,016 B` at `2.8 s` minus `-2,208 B` static DRAM) and transient post-MQTT delta (`15,455 B` / `14,659 B` vs. `27,151 B`):** Not yet attributed by heap tracing. Likely contributors include dynamic `std::mutex` FreeRTOS semaphore creation on first lock of `AudioService::external_route_control_mutex_` and small (`< 512 B`, internal-SRAM-placed under `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`) `AIServiceRuntime` / `XiaoZhiProvider` objects. This remains a hypothesis until measured after static `.bss` recovery.

---

## 5. Telemetry Limitations in XiaoZhi Mode (Refinement #3)

- `SystemInfo::PrintHeapStats()` logs only `free sram` and historical `minimal sram` every 10 s; it does **not** report `largest_internal` contiguous block size or PSRAM availability during XiaoZhi sessions (except at `AfeAudioEngine` create, which logged `largest=3,328 B`).
- Frozen B2 (`phase1-b2-boot.log`) and PR #5 (`c1-boot-stage1.log`) are boot-to-idle logs only; no active multi-turn Frozen B2 XiaoZhi log is archived under the current read-only device boundary.

---

## 6. Acceptance Criteria Check (`XZ-R5` — Separating FAIL from NOT VERIFIED)

| Acceptance Item | Status | Supporting Evidence / Reason |
|---|---|---|
| **XiaoZhi voice conversation** | **FAIL** | Zero turns completed; repeated `EspUdp errno=12` send failures until session close (`83.3–100.5 s`) |
| **Captions** | **NOT VERIFIED** | No completed turn in WI3 run to assess caption behavior |
| **Avatar and motion** | **NOT VERIFIED** | No completed turn in WI3 run to assess response behavior |
| **No conversation broken by allocation failure** | **FAIL** | Attempted voice session aborted during sustained allocation-related UDP errors (`errno=12`) |
| **No panic or unexpected reboot** | **PASS** | Zero panics, aborts, or unexpected resets in `xiaozhi-10turn.log` |
| **No AES/SHA errors** | **PASS** | Zero `esp-aes` or `esp-sha` errors in `xiaozhi-10turn.log` |
| **Adequate memory headroom for tested voice path** | **FAIL** | Active listening (`~5,399 B` free SRAM) encountered sustained UDP send failures |
| **No progressive memory deterioration** | **NOT VERIFIED** | A single failed session does not establish a multi-turn trend |

---

## 7. Byte-Exact ELF, `idf.py size-components`, and `sdkconfig` Attribution (`bce6eb1` vs. `b055f40`)

Two isolated read-only ESP-IDF v6.1.1 CoreS3 builds were run from clean detached checkouts of Frozen B2 (`bce6eb161620ccdc50f017654a5f42bd7c05551c`) and C1 (`b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a`). Both builds reproduced exact CI binary sizes (`0x3a4040` bytes for B2, `0x3b31f0` bytes for C1).

### 7.1 ELF Internal DRAM / IRAM Section Totals (`xtensa-esp32s3-elf-readelf -S` / `idf.py size`)

| ELF Section | Frozen B2 (`bce6eb1`) | C1 (`b055f40`) | Delta (`C1 - B2`) |
|---|---|---|---|
| `.dram0.data` | `37,088 B` | `37,032 B` | **`-56 B`** |
| `.dram0.bss` | `40,192 B` | `42,456 B` | **`+2,264 B`** |
| **Total Static Internal DRAM (`.data` + `.bss`)** | **`77,280 B`** | **`79,488 B`** | **`+2,208 B`** *(exact match to hardware `heap_init` delta `0x2E530 - 0x2DC90 = 2,208 B`)* |
| `.iram0.text` | `130,863 B` | `130,819 B` | `-44 B` |
| `.iram0.vectors` | `1,028 B` | `1,028 B` | `0 B` |
| `.ext_ram.bss` | `0 B` | `0 B` | `0 B` |
| **DIRAM Used / Remaining (out of `341,760 B`)** | `209,171 B` / `132,589 B` | `211,335 B` / `130,425 B` | `+2,164 B` / `-2,164 B` |

### 7.2 Complete Internal DRAM Symbol Delta (`xtensa-esp32s3-elf-nm -S -C`, `0x3FC80000..0x3FD00000`, `|delta| >= 8 B`)

| Delta | Symbol Kind | Frozen B2 (`bce6eb1`) | C1 (`b055f40`) | Demangled Symbol |
|---|---|---|---|---|
| **`+2,360 B`** | `V -> V` | `3,712 B` | `6,072 B` | **`Application::GetInstance()::instance`** |
| `-92 B` | `b -> -` | `92 B` | `0 B` | `op_sem_buf$2` *(removed HW AES driver semaphore)* |
| `-16 B` | `d -> -` | `16 B` | `0 B` | `s_stream_out` *(removed HW AES DMA state)* |
| `-16 B` | `d -> -` | `16 B` | `0 B` | `s_stream_in` *(removed HW AES DMA state)* |
| `-12 B` | `d -> -` | `12 B` | `0 B` | `s_stream_out_desc` *(removed HW AES DMA descriptor)* |
| `-12 B` | `d -> -` | `12 B` | `0 B` | `s_stream_in_desc` *(removed HW AES DMA descriptor)* |
| **`+2,212 B`** | *(Sum listed)* | | | *(Net `+2,208 B` with 4 B section alignment)* |

### 7.3 Component & Object-File Accounting (`idf.py size-components` / `idf.py size-files`)

- **`libmain.a`:** `.bss` grew from `13,211 B` (B2) to `15,571 B` (C1) = **`+2,360 B`** (`.data` unchanged at `1,161 B`).
- **Every C1 AI / Gemini translation unit uses `0 B` DIRAM:** `gemini_live_provider.cpp.obj` (`0 B`), `gemini_downlink_pipeline.cpp.obj` (`0 B`), `gemini_live_protocol.cpp.obj` (`0 B`), `ai_service_credentials.cpp.obj` (`0 B`), `ai_service_settings.cpp.obj` (`0 B`), `xiaozhi_provider.cpp.obj` (`0 B`), `ai_service_factory.cpp.obj` (`0 B`), `ai_service_model_discovery.cpp.obj` (`0 B`).
- **`liblwip.a` (`4,148 B`), `libmbedtls.a` (`4 B` + `72 B`), `libesp_wifi.a` (`864 B`), `libespressif__esp-sr.a` (`28 B`), `libespressif__mqtt.a` (`0 B`):** All **0 B delta** in DIRAM between B2 and C1.
- **`aes.c.obj` (`8,744 B` `.rodata`, `0 B` DIRAM) and `gcm.c.obj` (`32 B` `.rodata`, `0 B` DIRAM):** Software AES tables live in flash `.rodata`, adding `0 B` of internal DRAM.

### 7.4 Effective `sdkconfig` Diff (Memory / SPIRAM / Wi-Fi / LwIP / mbedTLS / FreeRTOS / AES)

Every `SPIRAM`, `HEAP`, `WIFI`, `LWIP`, `FREERTOS`, `ROLLBACK`, and `BT`/`NIMBLE` option in the generated `sdkconfig` is **identical** between B2 (`bce6eb1`) and C1 (`b055f40`). The **only** configuration change in this domain is:
- `-B2`: `CONFIG_MBEDTLS_HARDWARE_AES=y` (plus dependent `CONFIG_MBEDTLS_AES_USE_INTERRUPT=y`, `CONFIG_MBEDTLS_AES_INTERRUPT_LEVEL=0`, `CONFIG_MBEDTLS_AES_HW_SMALL_DATA_LEN_OPTIM=y`, `CONFIG_MBEDTLS_GCM_SUPPORT_NON_AES_CIPHER=y`, `# CONFIG_MBEDTLS_AES_SOFT_FALLBACK is not set`)
- `+C1`: `# CONFIG_MBEDTLS_HARDWARE_AES is not set`

---

## 8. Proposed Narrowly Scoped PR #8 (For Independent Review Before Implementation)

**Status:** Proposal only — **zero code changes, commits, PRs, or device operations have been performed.**

### 8.1 Target Bottleneck (Single Isolated Cause)
`Application::GetInstance()::instance` in internal `.bss` grew by **`+2,360 B`** (`3,712 B -> 6,072 B`) because `AudioService` (embedded by value in static `Application`) holds inline external-route storage on every boot even when XiaoZhi is active:
1. `FixedQueue<ExternalAudioFrame, 20> external_capture_queue_` (~960 B)
2. `FixedQueue<AudioTask, 16> external_playback_queue_` (~1,152 B)
3. Seven `external_*` fields added to shared `AudioTask` (inflating the 4 existing `audio_encode_queue_` + `audio_playback_queue_` slots by ~160 B)
4. Route control fields / mutex / resampler handle + `Application` external-action handler (~88 B)

### 8.2 Proposed Surgical Design (Patch-Only Scope in `xiaozhi-esp32-qubito-audio-route.patch`)
1. **Restore shared `AudioTask` to exact B2 layout:** Remove the 7 `external_*` fields from `AudioTask` so `audio_encode_queue_` and `audio_playback_queue_` return to B2 size.
2. **Introduce dedicated `ExternalPlaybackFrame` + on-demand PSRAM-allocated `ExternalAudioRouteBuffers`:**
   - Move `FixedQueue<ExternalAudioFrame, 20> capture_queue` and `FixedQueue<ExternalPlaybackFrame, 16> playback_queue` out of static `AudioService` into a `struct ExternalAudioRouteBuffers`.
   - Hold only a pointer (`ExternalAudioRouteBuffers* external_buffers_ = nullptr`) in `AudioService`.
   - Allocate `ExternalAudioRouteBuffers` explicitly in PSRAM (`heap_caps_malloc(sizeof(ExternalAudioRouteBuffers), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` + placement `new`, with host-test `new` fallback under `#ifndef ESP_PLATFORM`) **only** when `AcquireExternalAudioRoute()` succeeds; fail closed (return `false` without acquiring lease) if allocation fails.
   - Destroy (`~ExternalAudioRouteBuffers()`) and free (`heap_caps_free` / `delete`) cleanly inside `ReleaseExternalAudioRoute()` and `~AudioService()` only after `AudioOutputTask` / `AudioInputTask` no longer reference the queues (preserving lock ordering under `external_route_control_mutex_` + `audio_queue_mutex_`, plus ensuring `output_in_flight_` / task drain safety before freeing).
3. **Explicit Non-Goals (Out of Scope for PR #8):**
   - Do **not** modify `sdkconfig.defaults` (keep `CONFIG_MBEDTLS_HARDWARE_AES=n` unchanged; do **not** bundle `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`).
   - Do **not** modify Gemini downlink prebuffer, task priorities, cancellation tracking, or StackChan avatar/motion/UI behavior.

### 8.3 Expected Memory Impact & Verification Plan
- **Expected static DRAM recovery:** **`~2,272 B`** removed from `Application::GetInstance()::instance` (`6,072 B -> ~3,800 B`, within ~90 B of Frozen B2's `3,712 B`, bringing net static DRAM delta vs. B2 down to **`~-64 B`** thanks to the `-148 B` saved by disabling HW AES!).
- **Dual-provider benefit:** Restores XiaoZhi's internal SRAM headroom to Frozen B2's static baseline **and** frees `+2.2 KB` of internal SRAM during active Gemini Live sessions (moving external-route queue metadata from internal `.bss` to PSRAM).
- **Pre-merge verification (CI & Host):**
  - Host CTest suite (7/7 + new/extended AudioService route acquire/release/allocation-failure tests if applicable).
  - ESP-IDF v6.1.1 CoreS3 CI build + verbatim `sdkconfig` assertions + ELF `Application::GetInstance()::instance` size verification (`idf.py size` / `nm`).
- **Post-merge hardware validation (separate owner authorization required before any flashing):**
  - Single-slot write to `ota_0` only (keeping Frozen B2 untouched in `ota_1`).
  - Re-run **Work Item 3 (10-turn XiaoZhi regression)**: pass criteria per Claude Review 1 §6 #4 — 10 completed turns, **zero** `EspUdp errno=12`, `free sram` during `listening` no lower than ~8 KB, zero panics/reboots/AES/SHA errors, and settled post-session SRAM recovery.
  - Re-run **Gemini Live E4 checks** on the exact same build, then proceed to **Work Item 2 (audio breakup investigation)** and **Work Item 4 (60-minute endurance)**.


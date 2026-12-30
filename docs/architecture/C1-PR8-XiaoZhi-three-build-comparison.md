# Qubito C1 PR #8 — Three-Build XiaoZhi Hardware Comparison Report

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Builds Compared:**
1. **Frozen B2 baseline:** `bce6eb161620ccdc50f017654a5f42bd7c05551c` (`qubito-b2-foundation`, `ota_1`)
2. **C1 pre-PR #8 baseline:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (`qubito-c1-provider-framework`, previously in `ota_0`)
3. **C1 post-PR #8 merged build (includes `PR8-01`):** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (`qubito-c1-provider-framework`, `ota_0`)

**Document Type:** Documentation-only hardware comparison baseline for independent Claude and ChatGPT review prior to finalizing any PR #9 scope. Does not overwrite [`C1-E4-XiaoZhi-regression-validation.md`](C1-E4-XiaoZhi-regression-validation.md) or [`C1-post-E4-firmware-baseline.md`](C1-post-E4-firmware-baseline.md).  
**Device / Code Boundaries Honored:** Zero OTA slot switches, zero flash/erase/write operations, zero firmware edits, zero PR/merge actions, and zero new device runs were performed during preparation of this report.

> [!IMPORTANT]
> **PR8-01 Hardware Status — Explicit Boundary:**  
> **PR8-01 has NOT yet been validated on the physical CoreS3.** Although `362a394` contains the `heap_caps_aligned_alloc` change (`PR8-01`), **no Gemini Live route-open or session-start hardware result on this commit is established by this report.** Source inspection, host unit tests, and green CoreS3 CI are **not** hardware validation. **`362a394` is NOT a Gemini Live pass.** A successful Gemini Live E4 smoke test on `362a394` remains an outstanding validation gate.

---

## 1. Executive Summary

| Dimension | Frozen B2 (`bce6eb1`) | C1 pre-PR #8 (`b055f40`) | C1 post-PR #8 (`362a394`) |
|---|---|---|---|
| **Static internal DRAM (`DRAM_DATA_BSS`, ELF)** | `77,280 B` | `79,488 B` (`+2,208 B` vs. B2) | **`77,200 B` (`-80 B` vs. B2, `-2,288 B` vs. `b055f40`)** |
| **Static `Application::GetInstance()::instance`** | `3,712 B` | `6,072 B` (`+2,360 B` vs. B2) | **`3,784 B` (`+72 B` vs. B2, `-2,288 B` vs. `b055f40`)** |
| **Live `heap_init` primary RAM pool** | `189,744 B` (`0x2E530`) | `187,536 B` (`0x2DC90`, `-2,208 B`) | **`189,824 B` (`0x2E580`, `+80 B` vs. B2)** |
| **Live `After board/audio init` free SRAM** | `75,167 B` (2/2 boots) | `72,151 B` (`-3,016 B` vs. B2) | **`74,439 B` (`-728 B` vs. B2, `+2,288 B` vs. `b055f40`)** |
| **Derived pre-init dynamic delta vs. B2** | `0 B` (reference) | `+808 B` | **`+808 B`** (unchanged by PR #8, as expected) |
| **Live `After AFE create` (`free / min / largest`)** | Run 1: `10,787 / 2,796 / 2,944 B`<br>Run 2: `10,775 / 1,924 / 3,456 B` | WI3: `7,679 / 160 / 3,328 B`<br>E4: `8,503 / 316 / 3,840 B` | **`9,931 / 1,516 / 2,816 B`** |
| **Settled pre-conversation `idle` free SRAM** | Run 1: `16,355 B`<br>Run 2: `16,331–16,375 B` | WI3: `13,483–13,491 B` | **`15,715–15,779 B`** (`-604` to `-648 B` vs. B2) |
| **Active XiaoZhi turns completed** | **`12` turns** (2 sessions) | WI3: **`0` turns** (stalled)<br>E4: multi-turn after initial stall | **`17` turns** (1 continuous 7-min session) |
| **Active `listening` floor `free sram`** | `7,719 B` (`min=1,924 B`) | WI3: `5,399 B` (`min=160 B`)<br>E4: `4,899 B` (`min=316 B`) | **`7,711 B` (`min=1,516 B`)** |
| **`EspUdp: Send failed (errno=12)` count** | **`723` total** (Session 1: `636` incl. `528` over 44 s; Session 2: `87`, with `0–4` in 7/8 turns) | WI3: continuous over `17.22 s` (`0` turns)<br>E4: `142` | **`1,252` total** across 17 turns (`28–351` in 14/17 turns) |
| **Panics, unexpected reboots, AES/SHA errors** | `0` | `0` | `0` |
| **XiaoZhi hardware result** | **Baseline with pre-existing `errno=12` exposure** (more natural/stable in Session 2) | **FAIL** (severe internal-SRAM starvation; WI3 run stalled at `0` turns) | **PARTIAL RECOVERY / BELOW B2 PARITY** (static `.bss` recovered & 17 turns completed, but heavier per-turn `errno=12` and `-604` to `-856 B` lower post-AFE/idle SRAM than B2) |
| **PR8-01 Gemini Live hardware status** | N/A (pre-C1) | Earlier E4 only (pre-PR #8) | **NOT VERIFIED** |
| **Overall C1 device readiness** | — | **WAIT** | **WAIT** |

---

## 2. Exact Firmware, CI, Device Slot, and Log Provenance

All hardware logs were captured from the same physical M5Stack CoreS3 StackChan device over USB-Serial/JTAG (`115200` baud). Raw logs are retained in the owner's controlled local archive and are not committed verbatim to GitHub to avoid exposing Wi-Fi SSID/BSSID, LAN IPs, or device identifiers.

### 2.1 Build, CI, and Flash-Slot Provenance

| Provenance Field | Frozen B2 (`bce6eb1`) | C1 pre-PR #8 (`b055f40`) | C1 post-PR #8 (`362a394`) |
|---|---|---|---|
| **Source commit** | `bce6eb161620ccdc50f017654a5f42bd7c05551c` (`qubito-b2-foundation`) | `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (`qubito-c1-provider-framework`) | `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (`qubito-c1-provider-framework`, squash of PR #8 `9aaca75`) |
| **CI workflow run** | [`#51846444199`](https://github.com/Ele423/StackChan/actions/runs/51846444199) (`Qubito B1 clean build`, `success`) | [`#52451580837`](https://github.com/Ele423/StackChan/actions/runs/52451580837) (`Qubito C1 AudioService integration build`, `success`, 7/7 host CTest) | [`#52670874657`](https://github.com/Ele423/StackChan/actions/runs/52670874657) (`Qubito C1 AudioService integration build`, `success`, 8/8 host CTest) |
| **CI artifact** | `17872566227` (`qubito-b2-esp32s3-firmware`, zip `3,395,229 B`, digest `sha256:1615629edbd375f91ab24a81e731ee533ce92367568a0e98241158db947eff83`) | `18115699408` (`qubito-c1-cores3-firmware`, zip `2,334,398 B`, digest `sha256:94d57e337fca12793cde5579329bd2f62075457d34c356f876b42693164e9fb6`) | `18207682279` (`qubito-c1-cores3-firmware`, zip `2,334,124 B`, digest `sha256:c30a12354ceda760ebd140a68bdf14a06ed91b1ddd4143f3986b50d5d5d6d429`) |
| **Firmware binary size** | `3,817,536 B` (`0x3a4040`) | `3,879,408 B` (`0x3b31f0`) | `3,878,864 B` (`0x3b2fd0`) |
| **Firmware binary SHA-256** | `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df` | `f1b3aecf48053e4d3cbfc28a55939bf227de0e38ee34d89c680195d92f736ff3` | `7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065` |
| **Embedded App Descriptor** | `stack-chan` `1.6.2`, ESP-IDF `v6.1.1`, `Dec 25 2026 20:56:19`, ELF `757eec46e26520dbd774d073c2cb58e3d1c287d0b54985b5058cb485c4aae64a` (`757eec46e...`) | `stack-chan` `1.6.2`, ESP-IDF `v6.1.1`, `Dec 29 2026 04:52:47`, ELF `3f722a97909cc9e76c1911b7ca6d7ea1776b7a8afacafaf6540de190f8f459eb` (`3f722a979...`) | `stack-chan` `1.6.2`, ESP-IDF `v6.1.1`, `Dec 30 2026 03:29:20`, ELF `e6386b7c203e177921425d29bde01442433b99c490fa576805341bfa19b4aa4c` (`e6386b7c2...`) |
| **Image footer (`esptool image-info`)** | Valid (archived B2 release) | Valid (verified in WI1) | Checksum `0xe7 (valid)`, Validation hash `9bc32e6c866bb7f75d1ec10b632bef73983ab29abb1c5d1e8aacaff10eb32b27 (valid)` |
| **OTA slot & flash verification** | `ota_1` (`0x510000`), verified intact by dual-slot SHA-256 readback during both WI1 and `362a394` Phase 2 (`10aa7140...`). Active boot slot after baseline run (`seq=10`, untouched during this report). | `ota_0` (`0x20000`), verified by SHA-256 readback during WI1 (`f1b3aecf...`); later replaced in `ota_0` by `362a394` during owner-approved single-slot Phase 2. | `ota_0` (`0x20000`), written via single-slot `esptool write-flash 0x20000` and verified by dual-slot SHA-256 readback (`ota_0=7cef0e5e...`, `ota_1=10aa7140...`) before boot at `seq=9`. |

### 2.2 Hardware Log Inventory & SHA-256 Digests

| Log Filename (Local Archive) | Build / Slot | Type | SHA-256 | Boot Banner Confirmed |
|---|---|---|---|---|
| `phase1-b2-boot.log` | Frozen B2 (`bce6eb1`) / `ota_1` | Boot-to-idle memory reference | `95a61240f09e48bc162a3e54e3dbf1a2dac680441775b9b2492f37c80270a3bc` | `0x510000`, `Dec 25 2026 20:56:19`, `757eec46e...` |
| `b2-xiaozhi-active-baseline.log` | Frozen B2 (`bce6eb1`) / `ota_1` | Active XiaoZhi voice baseline (12 turns, 2 sessions) | `207b2305b61fd8431b0795490fa8922b08a3ff19d64724768df128a5cf1fe7a3` | `0x510000`, `Dec 25 2026 20:56:19`, `757eec46e...` |
| `c1-xiaozhi-e4-regression.log` | C1 `b055f40` / `ota_0` | Earlier E4 Part B XiaoZhi run (after Setup UI switch) | `92bd11b6b4d97918cd1213c8be72483641ee4095a77ddf66384bf09dc957576b` | `0x20000`, `Dec 29 2026 04:52:47`, `3f722a979...` |
| `xiaozhi-10turn.log` | C1 `b055f40` / `ota_0` | Controlled Work Item 3 XiaoZhi run (`0` turns completed) | `0121142bf6033b6eac6d45608e882fc4adc3f06dd9c657b40b5a92476d5358d6` | `0x20000`, `Dec 29 2026 04:52:47`, `3f722a979...` |
| `c1-pr8-362a394-xiaozhi-10turn.log` | C1 `362a394` / `ota_0` | Post-PR #8 XiaoZhi run (17 turns, 1 session) | `bc5f4ffb3c364d6dd619bc379e4dc5a189a36400488f3f310967a1053bd8c713` | `0x20000`, `Dec 30 2026 03:29:20`, `e6386b7c2...` |

---

## 3. XiaoZhi Voice Functionality, Stability, and Naturalness Comparison

### 3.1 Objective Session & Error Summary

| Behavioral Metric | Frozen B2 (`b2-xiaozhi-active-baseline.log`) | C1 `b055f40` (`xiaozhi-10turn.log` / `c1-xiaozhi-e4-regression.log`) | C1 `362a394` (`c1-pr8-362a394-xiaozhi-10turn.log`) |
|---|---|---|---|
| **Active voice duration** | `~5.2 min` (`54.9 s -> 368.8 s`, across 2 sessions) | WI3: `18.1 s` (`82.5 s -> 100.6 s`, aborted)<br>E4: `~6 min` | `~7.0 min` (`88.5 s -> 511.7 s`, 1 continuous session) |
| **Completed turns (`listening -> speaking`)** | **`12`** (Session 1: `3`; Session 2: `9`) | WI3: **`0`**<br>E4: `10+` after initial stall | **`17`** |
| **Total `EspUdp: Send failed (errno=12)`** | **`723`** (`60.25 / turn` overall) | WI3: continuous for `17.22 s` (`0` turns)<br>E4: `142` | **`1,252`** (`73.65 / turn` overall) |
| **Per-turn `errno=12` distribution** | **Session 1 (Turns 1–3 + timeout):** `25`, `19`, `70`, then **`528` consecutive errors over `44.0 s`** (`96.98 s -> 141.00 s`) ending in `MQTT: Closing audio channel, send_goodbye: 1`.<br>**Session 2 (Turns 4–12):** `2`, `0`, `3`, `72`, `0`, `4`, `0`, `0`, `0` (**7 of 8 post-wake turns had `0–4` errors; 4 turns had `0` errors**). | WI3: Immediate continuous errors upon entering `listening` (`83.31 s -> 100.53 s`), session closed with `0` turns.<br>E4: Burst upon entering `listening` (`free=4,899 B`), later subsided as `free` rose to `8.4–10.5 KB`. | **Turns 1–2:** `0`, `0`.<br>**Turns 3–17:** `5`, `29`, `106`, `351` (`87+119+117+28`), `38`, `57`, `88`, `41`, `34`, `89`, `144`, `162`, `75` (`+1` during speaking), `28`, `4`, `0` (**14 of 17 turns had `28–351` errors**). |
| **Clean idle return (`listening -> idle`)** | Yes (both Session 1 & Session 2) | WI3: Aborted to idle after 17.2 s stall | Yes (`511.7 s`, `send_goodbye: 1`, `Start idle motion`, `Chat messages cleared`) |
| **Panics, aborts, unexpected reboots, AES/SHA errors** | `0` (`rst:0x15` initial USB monitor open only) | `0` | `0` (`rst:0x15` initial USB monitor open only) |

### 3.2 Observed Naturalness & Stability (Subjective Owner Impression vs. Objective Evidence)

- **Owner observation (subjective, recorded verbatim as qualitative context — NOT an objective pass criterion):** Following back-to-back live voice conversations on `362a394` (17 turns) and Frozen B2 (12 turns), the device owner reported: *"I think the 12 turns on Frozen B2 is more natural and stable."*
- **Objective telemetry context that aligns with (without proving) this impression:**
  - Although **both** Frozen B2 and `362a394` hit `EspUdp: Send failed: ret=-1, errno=12` when active listening SRAM sat near `~7.7 KB` — proving that `EspUdp errno=12` is **not exclusively introduced by C1** — the **frequency and persistence across turns differed materially**:
    - On **Frozen B2**, after Session 1's 44 s timeout burst (`528` errors), Session 2 ran cleanly with `free sram` holding at **`11,239–12,363 B`** across long listening windows (`298 s -> 359 s`), yielding **`0–4` UDP send errors on 7 of 8 turns** (and `0` errors on 4 consecutive late turns).
    - On **`362a394`**, `free sram` repeatedly dropped into the **`7,711–8,579 B`** band during listening across 14 of 17 turns, generating `28–351` UDP send errors per turn (uplink Opus frame drops while listening).
  - Conversely, **`362a394` showed a major stability improvement over `b055f40`**: where `b055f40` stalled on Turn 1 (`free=5,399 B`, `min=160 B`, `0` turns completed), `362a394` maintained `min=1,516 B` across 7 minutes, completed all 17 turns without hanging or rebooting, and cleanly exited to idle.

---

## 4. Complete Measured Internal SRAM Comparison & Checkpoint Reconciliation

### 4.1 Static ELF Measurements (Independently Reproducible from Build Artifacts)

| Static ELF Metric | Frozen B2 (`bce6eb1`) | C1 `b055f40` | C1 `362a394` | Delta (`362a394 - B2`) | Delta (`362a394 - b055f40`) |
|---|---:|---:|---:|---:|---:|
| `.dram0.data` | `37,088 B` | `37,032 B` | **`37,032 B`** | `-56 B` | `0 B` |
| `.dram0.bss` | `40,192 B` | `42,456 B` | **`40,168 B`** | `-24 B` | **`-2,288 B`** |
| **`DRAM_DATA_BSS` (`.dram0.data + .dram0.bss`)** | **`77,280 B`** | **`79,488 B`** | **`77,200 B`** | **`-80 B`** | **`-2,288 B`** |
| **`Application::GetInstance()::instance`** (`nm -S -C`) | **`3,712 B`** | **`6,072 B`** | **`3,784 B`** | **`+72 B`** | **`-2,288 B`** |
| `sizeof(AudioTask)` (Xtensa target) | `28 B` | `64 B` *(unconstrained)* | **`28 B`** *(target `static_assert`)* | `0 B` | `-36 B` |
| `idf.py size` DIRAM Used / Remain (`341,760 B` total) | `209,171 B` / `132,589 B` | `211,335 B` / `130,425 B` | **`209,047 B` / `132,713 B`** | `-124 B` / `+124 B` | `-2,288 B` / `+2,288 B` |

*(Source: B2 & `b055f40` clean ESP-IDF v6.1.1 local builds recorded in [`C1-E4-XiaoZhi-regression-validation.md`](C1-E4-XiaoZhi-regression-validation.md) §7; `362a394` post-merge CoreS3 CI run [`#52670874657`](https://github.com/Ele423/StackChan/actions/runs/52670874657).)*

### 4.2 Live Hardware Internal SRAM Checkpoints Across All Logs

| Checkpoint | Frozen B2 Run 1 (`phase1-b2-boot.log`) | Frozen B2 Run 2 (`b2-xiaozhi-active-baseline.log`) | C1 `b055f40` WI3 (`xiaozhi-10turn.log`) | C1 `362a394` (`c1-pr8-362a394-xiaozhi-10turn.log`) | Measured Delta (`362a394` vs. B2 Run 1 / Run 2) |
|---|---|---|---|---|---|
| **1. `heap_init` primary RAM pool** | `0x3FCBB1E0`, len `0x2E530` (`189,744 B`) | `0x3FCBB1E0`, len `0x2E530` (`189,744 B`) | `0x3FCBBA80`, len `0x2DC90` (`187,536 B`) | **`0x3FCBB190`, len `0x2E580` (`189,824 B`)** | **`+80 B` / `+80 B`** *(exact match to ELF `-80 B`)* |
| **2. `After board/audio init` (`~2.8 s`)** | `free=75,167 B`, `min=39,828 B` | `free=75,167 B`, `min=39,828 B` | `free=72,151 B`, `min=42,248 B` | **`free=74,439 B`, `min=40,436 B`** | **`-728 B` / `-728 B`** (`+2,288 B` vs. `b055f40`) |
| **3. `MQTT connected` (`activating -> idle`)** | `free=27,151 B`, `min=14,808 B` (`13.3 s`) | `free=18,615 B`, `min=14,772 B` (`10.4 s`) | `free=15,455 B`, `min=13,588 B` (`18.1 s`) | **`free=17,243 B`, `min=15,568 B`** (`11.1 s`) | `-9,908 B` / `-1,372 B` *(transient; see §4.3)* |
| **4. `Before AFE create` (`WakeNet`)** | `free=22,867 B`, `min=14,808 B`, `largest=8,704 B` | `free=22,619 B`, `min=14,772 B`, `largest=8,192 B` | `free=19,763 B`, `min=13,168 B`, `largest=8,704 B` | **`free=22,099 B`, `min=15,568 B`, `largest=8,704 B`** | **`-768 B` / `-520 B`** free; `+760` to `+796 B` min; `0` to `+512 B` largest |
| **5. `After AFE create` (`WakeNet`)** | `free=10,787 B`, `min=2,796 B`, `largest=2,944 B` | `free=10,775 B`, `min=1,924 B`, `largest=3,456 B` | `free=7,679 B`, `min=160 B`, `largest=3,328 B` | **`free=9,931 B`, `min=1,516 B`, `largest=2,816 B`** | **`-856 B` / `-844 B`** free; `-1,280` / `-408 B` min; `-128` / `-640 B` largest |
| **6. Settled pre-session `idle`** | `free=16,355 B`, `min=2,796 B` (`22.8 s`) | `free=16,331–16,375 B`, `min=1,924 B` (`19.8–49.8 s`) | `free=13,483–13,491 B`, `min=160 B` (`27.8–77.8 s`) | **`free=15,715–15,779 B` (steady `15,719–15,727 B`), `min=1,516 B`** (`20.8–80.8 s`) | **`-628 B` / `-648 B`** (steady) |
| **7. Active `listening` `free sram`** | *(not exercised)* | `7,719–12,363 B` (`min=1,924 B`) | `5,399 B` (`min=160 B`) *(E4: `4,899–10,499 B`)* | **`7,711–11,099 B` (`min=1,516 B`)** | Floor: **`-8 B`** (`7,711` vs. `7,719 B`); upper range lower (`11,099` vs. `12,363 B`) |
| **8. Active `speaking` `free sram`** | *(not exercised)* | `12,019–12,451 B` (`min=1,924 B`) | *(no completed turn in WI3)* | **`11,511–11,767 B` (`min=1,516 B`)** | **`-508` to `-684 B`** |
| **9. Post-conversation settled `idle`** | *(not exercised)* | *(monitor stopped right after `368.8 s` idle)* | *(monitor stopped after failed session)* | *(monitor stopped 1.1 s after `511.7 s` idle)* | **Not comparable** (no 20 s post-idle sample in either run) |

### 4.3 Reconciling the Earlier Observed Checkpoint Differences (MQTT-Connected, Pre-AFE, Post-AFE, Settled Idle)

1. **MQTT-connected (`activating -> idle`) large delta (`-11,696 B` previously reported) is now reconciled as transient async handshake/buffer release timing, NOT a permanent C1 memory loss:**
   - In [`C1-E4-XiaoZhi-regression-validation.md`](C1-E4-XiaoZhi-regression-validation.md) §2, comparing `phase1-b2-boot.log` (`27,151 B`) against `b055f40` (`15,455 B`) showed an apparent `-11,696 B` gap.
   - **New evidence from Frozen B2 Run 2 (`b2-xiaozhi-active-baseline.log`)** shows the **exact same Frozen B2 binary** reporting `18,615 B` at `MQTT: Connected to endpoint` (`10.412 s`) — an **`8,536 B` boot-to-boot variance on B2 alone** — and then jumping up **`+4,004 B`** just `70 ms` later at `Before AFE create` (`10.482 s`, `22,619 B`).
   - Identically, `362a394` logged `17,243 B` at `MQTT: Connected` (`11.077 s`, only `-1,372 B` below B2 Run 2) and jumped up **`+4,856 B`** just `70 ms` later at `Before AFE create` (`11.147 s`, `22,099 B`).
   - **Interpretation (hypothesis):** The `MQTT: Connected` print occurs while asynchronous Wi-Fi/LwIP/TLS handshake buffers (`CONFIG_MBEDTLS_DYNAMIC_BUFFER=y`, Wi-Fi dynamic RX buffers, and temporary OTA/HTTP/DNS buffers) are mid-teardown across FreeRTOS tasks, making single-sample `MQTT connected` `free sram` unsuitable as a steady-state comparison metric.
2. **Pre-AFE, Post-AFE, and Settled-Idle checkpoints all track the same `~728 B` net post-init offset within normal `±150 B` runtime variance:**
   - `After board/audio init`: **`-728 B`** (`74,439` vs. `75,167 B`, deterministic across boots).
   - `Before AFE create`: **`-520 B`** vs. B2 Run 2 (`22,099` vs. `22,619 B`) and **`-768 B`** vs. B2 Run 1 (`22,099` vs. `22,867 B`).
   - `After AFE create` `free`: **`-844 B`** vs. B2 Run 2 (`9,931` vs. `10,775 B`) and **`-856 B`** vs. B2 Run 1 (`9,931` vs. `10,787 B`).
   - `Settled idle` `free`: **`-628 B`** vs. B2 Run 1 (`15,727` vs. `16,355 B`) and **`-648 B`** vs. B2 Run 2 (`15,727` vs. `16,375 B`).
   - `Active speaking` `free`: **`-508` to `-684 B`** (`11,511–11,767 B` vs. `12,019–12,451 B`).
3. **Post-AFE `min` watermark and `largest` contiguous block exhibit significant run-to-run sensitivity even on Frozen B2:**
   - Across two boots of identical Frozen B2, `After AFE create` `min` varied by **`872 B`** (`2,796 B` vs. `1,924 B`) and `largest` varied by **`512 B`** (`2,944 B` vs. `3,456 B`), even though `free` differed by only `12 B` (`10,787` vs. `10,775 B`).
   - On `362a394`, `After AFE create` `min=1,516 B` (`-408 B` vs. B2 Run 2, `-1,280 B` vs. B2 Run 1) and `largest=2,816 B` (`-640 B` vs. B2 Run 2, `-128 B` vs. B2 Run 1) are consistently lower than B2, consistent with starting WakeNet allocation with `~520–768 B` less free internal SRAM.

---

## 5. Substantiation of the `~808 B` Pre-Init Dynamic Delta

This section separates **measured values**, **derived arithmetic**, **static reproducibility limits**, and **source-level hypotheses**.

### 5.1 Exact Calculation and Inputs (Measured -> Calculated)

Using only directly measured serial-log values from `heap_init` (`~0.7 s`) and `Application: After board/audio init` (`~2.8 s`):

| Quantity | Type | Frozen B2 (`bce6eb1`) | C1 `b055f40` | C1 `362a394` |
|---|---|---:|---:|---:|
| `H_init`: Primary `heap_init` RAM pool (`At 3FCBB...`) | **Measured** (reproducible from ELF) | `189,744 B` (`0x2E530`) | `187,536 B` (`0x2DC90`) | `189,824 B` (`0x2E580`) |
| Secondary `heap_init` pools (`21 KiB` + `32 KiB` + `7 KiB` RTC) | **Measured** (identical across all 3 builds) | `0x5724 + 0x8000 + 0x1FE8` | Identical | Identical |
| `F_audio`: `SystemInfo: free sram` at `After board/audio init` (`~2.8 s`) | **Measured** (hardware log; 2/2 identical on B2) | `75,167 B` | `72,151 B` | `74,439 B` |
| `C_pre = H_init - F_audio` *(net internal RAM consumed from primary pool + constant pools between `0.7 s` and `2.8 s`)* | **Calculated** | `114,577 B` | `115,385 B` | `115,385 B` |
| **`Δ_static = H_init(build) - H_init(B2)`** | **Calculated** (matches ELF `-Δ DRAM_DATA_BSS`) | `0 B` | `-2,208 B` | **`+80 B`** |
| **`Δ_dynamic_pre_init = C_pre(build) - C_pre(B2)`** | **Calculated** | `0 B` | **`+808 B`** | **`+808 B`** |
| **`Δ_net_at_2.8s = F_audio(build) - F_audio(B2)`** (`= Δ_static - Δ_dynamic_pre_init`) | **Measured & verified** | `0 B` | `-3,016 B` | **`-728 B`** |

**Verification of arithmetic:**
- `b055f40`: `Δ_static (-2,208 B) - Δ_dynamic_pre_init (+808 B) = -3,016 B` (`72,151 - 75,167 = -3,016 B`).
- `362a394`: `Δ_static (+80 B) - Δ_dynamic_pre_init (+808 B) = -728 B` (`74,439 - 75,167 = -728 B`).
- Both `b055f40` and `362a394` produce the **exact same `+808 B` pre-init dynamic delta**, confirming PR #8 recovered `100%` of the static `.bss` delta (`+2,288 B`) while leaving the pre-init dynamic delta untouched, as designed.

*(Side note on `minimal sram` at `~2.8 s`: Frozen B2 logged `min=39,828 B`, whereas `362a394` logged `min=40,436 B` (`+608 B` higher transient minimum) and `b055f40` logged `min=42,248 B`. The cause of B2's lower transient minimum during early camera/display/HAL init has not been profiled and remains an open observation.)*

### 5.2 Reproducibility from Linker Maps, `idf.py size-components`, and ELF Analysis

- **What IS independently reproducible from ELF / `idf.py size-components` / linker maps:**
  - The static component **`Δ_static = +80 B`** (`362a394` vs. B2) and **`-2,288 B`** (`362a394` vs. `b055f40`) are **100% independently reproducible** from `xtensa-esp32s3-elf-readelf -S`, `xtensa-esp32s3-elf-nm -S -C`, and `idf.py size`.
  - From [`C1-E4-XiaoZhi-regression-validation.md`](C1-E4-XiaoZhi-regression-validation.md) §7.4, every generated `sdkconfig` setting for `SPIRAM`, `HEAP`, `WIFI`, `LWIP`, `FREERTOS`, `ROLLBACK`, and `BT/NIMBLE` is **identical** between B2 and C1 (only `CONFIG_MBEDTLS_HARDWARE_AES` changed, which saved `-148 B` static DRAM and is already included in `Δ_static`).
- **What is NOT reproducible from ELF / linker maps / `idf.py size-components`:**
  - The **`+808 B` dynamic delta (`Δ_dynamic_pre_init`) is NOT reproducible from linker maps, ELF symbol tables, or `idf.py size-components`**, because it consists entirely of **runtime dynamic heap allocations** executed on-device between `heap_init` (`0.7 s`) and `Application: After board/audio init` (`2.8 s`).
  - Reproducing the per-site breakdown objectively requires **on-device runtime heap instrumentation** (e.g., logging `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)` before/after each candidate call) or an isolated build-and-measure A/B experiment on CoreS3.

### 5.3 Source-Diff Audit of Pre-Init Execution Path (`bce6eb1..362a394`) — Candidate Hypotheses

Inspecting the full `git diff bce6eb1..362a394 -- firmware/` along the execution path from `app_main()` -> `start_xiaozhi_app()` -> `Application::Initialize()` -> `audio_service_.Initialize(codec)` -> `audio_service_.Start()` -> `After board/audio init` (`application.cc:73-77`) identifies **only three new C1 dynamic-allocation sites** that execute before `After board/audio init` in XiaoZhi mode (note: `StartConfiguredAIService()` runs **after** `app.Initialize()` returns, so neither `AIServiceRuntime` nor `XiaoZhiProvider` has been created yet at `2.8 s`):

| Candidate | Exact Source Location (`362a394`) | Mechanism | Status / Uncertainty |
|---|---|---|---|
| **Hypothesis A (Primary Suspect):** Eager external PCM output resampler | `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` (`AudioService::Initialize()`, `audio_service.cc:96-103`) | Unconditionally calls `esp_ae_rate_cvt_open(&external_output_cfg, &external_output_resampler_)` on every boot because CoreS3 `codec->output_sample_rate() == 24000 != 16000`. Neither XiaoZhi nor 24 kHz Gemini Live uses this resampler. Under `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`, any internal struct/filter allocation `<= 512 B` lands in internal SRAM. | **HYPOTHESIS (unmeasured).** `esp_ae_rate_cvt_open()` lives in prebuilt `espressif__esp_audio_effects`; its exact internal-SRAM vs. PSRAM allocation footprint is **not** statically derivable from source or ELF and has **not** been measured individually on CoreS3. |
| **Hypothesis B:** Lazy FreeRTOS semaphore allocation on new `std::mutex` first lock | `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` (`AudioService::Start()`, `audio_service.cc:153` locking `external_route_control_mutex_`; and potentially `audio_service.cc:269` locking `input_resampler_mutex_` if `AudioInputTask` executes before line 76) | In ESP-IDF `libstdc++`/`pthread`, each `std::mutex` is 4 B in `.bss` and lazily allocates a FreeRTOS mutex semaphore (~88 B + TLSF overhead, ~96 B) in internal SRAM upon its first `lock()`. `external_route_control_mutex_` is guaranteed to be locked inside `AudioService::Start()` before `After board/audio init`. | **HYPOTHESIS (confirmed code path, estimated ~96–192 B, unmeasured directly).** Whether `input_resampler_mutex_` also locks before line 76 depends on FreeRTOS task scheduling between `AudioService::Start()` and `PrintHeapStats()`. |
| **Hypothesis C:** Outer-scope `QubitoAIConfig ai_config` retained for lifetime of `start_xiaozhi_app()` | `firmware/main/hal/board/hal_bridge.cc:121-152` (`start_xiaozhi_app()` calls `LoadQubitoAIConfig(ai_config)` before `app.Initialize()` and never exits `app.Run()`) | `QubitoAIConfig` contains `std::string` fields (`gateway.gateway_url` defaults to 24 chars `"http://qubito.local:PORT"` > 15-char SSO threshold, plus any NVS-loaded `direct_cloud.endpoint`, `model_id`, `custom_model_id`, `voice_id`, `legacy_b1_direct_model_id`). Heap-allocated strings `<= 512 B` land in internal SRAM (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`) and remain allocated permanently because `ai_config` is never destroyed before `app.Run()`. | **HYPOTHESIS (confirmed code path, estimated ~100–250 B depending on NVS values, unmeasured directly).** Exact byte count depends on the specific string lengths stored in the device's NVS `config_v2` namespace. |
| **Excluded / Ruled Out at `2.8 s`:** | `AIServiceRuntime`, `XiaoZhiProvider`, `GeminiLiveProvider`, `ExternalAudioRouteBuffers`, `sdkconfig` Wi-Fi/LwIP/SPIRAM/FreeRTOS flags | `StartConfiguredAIService()` runs **after** `app.Initialize()` (`hal_bridge.cc:133`); `ExternalAudioRouteBuffers` is lazy (`0 B` in XiaoZhi); generated `sdkconfig` memory/Wi-Fi/LwIP/FreeRTOS options match B2 except `CONFIG_MBEDTLS_HARDWARE_AES=n`. | **Ruled out** as direct contributors to the `2.8 s` delta (though `StartConfiguredAIService()` runs between `2.8 s` and `idle` and may contribute small post-init allocations). |

**Bottom line on the `~808 B` attribution:**
- **Proven (measured + exact arithmetic):** Both `b055f40` and `362a394` consume exactly **`+808 B`** more dynamic internal SRAM between `heap_init` and `After board/audio init` than Frozen B2.
- **Unproven (hypotheses pending runtime measurement):** The exact byte split across `external_output_resampler_` (Hypothesis A), lazy `std::mutex` semaphore creation (Hypothesis B), retained `QubitoAIConfig` strings (Hypothesis C), and any TLSF fragmentation/overhead is **not yet individually measured** and must **not** be treated as a proven single-cause root cause without instrumentation or isolated A/B verification.

---

## 6. Comparison Fairness, Test-Condition Differences, and Evidence Limitations

To keep this three-build comparison fair and prevent over-claiming, the following differences and limitations are explicitly recorded:

1. **Wi-Fi RF conditions differed slightly across runs:**
   - Frozen B2 Run 2 (`b2-xiaozhi-active-baseline.log`) and C1 `362a394` (`c1-pr8-362a394-xiaozhi-10turn.log`) connected to the same LAN Wi-Fi AP on channel 1 (BW20, WPA2-PSK), with reported association RSSI `-58 dBm` (B2) vs. `-62 dBm` (`362a394`). `b055f40` (`xiaozhi-10turn.log`) ran on a separate earlier session on the same LAN. Transient Wi-Fi airtime/retransmission variance can influence UDP TX buffer occupancy independently of firmware changes.
2. **Session structure and turn counts were not scripted identically:**
   - Frozen B2 Run 2 ran **12 turns across 2 sessions** (Session 1 timed out to `idle` after 3 turns + 44 s of continuous `errno=12`; Session 2 ran 9 clean turns).
   - C1 `362a394` ran **17 turns in 1 continuous session** (`7.0 min`) without timing out.
   - C1 `b055f40` WI3 stalled on Turn 1 (`0` turns completed); `b055f40` earlier E4 (`c1-xiaozhi-e4-regression.log`) ran after a Setup UI provider switch rather than a cold XiaoZhi boot.
   - Live spoken prompts were free-form user speech rather than identical replayed audio clips.
3. **Post-conversation idle recovery was not captured in the new runs:**
   - Both `b2-xiaozhi-active-baseline.log` and `c1-pr8-362a394-xiaozhi-10turn.log` ended shortly after `listening -> idle`, before the next 10-second `SystemInfo` tick; therefore post-session idle SRAM recovery cannot be compared directly across these two logs.
4. **XiaoZhi telemetry gaps:**
   - `SystemInfo::PrintHeapStats()` logs only total `free sram` and cumulative historical `minimal sram` every 10 s; it does **not** log `largest_free_block` during active `listening` or `speaking`, nor does it log the exact allocation size/capability requested by the failing `EspUdp` / Wi-Fi / LwIP `sendto()` call.
   - Because `minimal sram` stayed flat (`1,924 B` on B2; `1,516 B` on `362a394`) throughout hundreds of `EspUdp errno=12` errors, the exact failing internal allocation site / pool (e.g., contiguous `~1.6 KB` internal DMA/Wi-Fi TX buffer vs. Wi-Fi dynamic TX buffer pool exhaustion) remains **uninstrumented and unconfirmed**.
5. **Subjective naturalness vs. objective metrics:**
   - The owner's observation that Frozen B2 felt more natural and stable is recorded transparently alongside per-turn `EspUdp errno=12` counts, but is **not** treated as an objective pass/fail metric on its own.
6. **Sample size:**
   - Active multi-turn XiaoZhi voice data consists of **one** run on Frozen B2 and **one** run on `362a394`, which cannot fully characterize run-to-run variance (already shown to be up to `872 B` on post-AFE `min` and `512 B` on `largest` across two boots of identical Frozen B2).

---

## 7. Conclusions and Readiness Disposition

### 7.1 XiaoZhi Hardware Comparison Result by Build

1. **Frozen B2 (`bce6eb1`, `ota_1`):** Establishes for the first time that **even Frozen B2 encounters `EspUdp: Send failed: ret=-1, errno=12` (`723` total, including a 44 s / 528-error burst in Session 1)** when active listening SRAM drops to `~7,719 B`. However, B2 held `+604` to `+856 B` higher steady post-AFE/idle/speaking SRAM than `362a394`, achieved `0–4` UDP send errors across 7 of 8 turns in Session 2 (`free sram` `11.2–12.4 KB`), and felt more natural and stable to the owner.
2. **C1 pre-PR #8 (`b055f40`):** **FAIL.** Severe internal-SRAM deficit (`-2,208 B` static + `-808 B` dynamic = `-3,016 B` at `2.8 s`; `min=160 B` post-AFE; `free=5,399 B` active listening), causing continuous `EspUdp errno=12` and `0` completed turns in Work Item 3.
3. **C1 post-PR #8 (`362a394`):** **PARTIAL RECOVERY — STILL BELOW FROZEN B2 PARITY.** PR #8 achieved its exact static `.bss` goal on real hardware (`+2,288 B` recovered at `heap_init` and `After board/audio init`; `heap_init` is `+80 B` better than B2; `min=1,516 B` never dropped further over 7 min; 17 turns completed with zero panics/reboots/AES/SHA errors). However, `362a394` remains `-604` to `-856 B` below Frozen B2 at post-AFE/idle/speaking checkpoints and experienced substantially higher per-turn `EspUdp errno=12` incidence (`1,252` across 17 turns; `28–351` errors in 14 of 17 turns) than B2 Session 2.

### 7.2 What the `~808 B` Attribution Establishes vs. What Remains Uncertain

- **Established:** Both `b055f40` and `362a394` incur an exact calculated **`+808 B`** extra dynamic internal-SRAM consumption between `heap_init` and `After board/audio init` relative to Frozen B2, accounting for the persistent `-520` to `-856 B` gap seen at `After board/audio init`, `Before AFE`, `After AFE`, `Settled idle`, and `Speaking` checkpoints. The earlier `-11,696 B` `MQTT connected` discrepancy is reconciled as transient async handshake/teardown variance.
- **Uncertain (Not Yet Proven):**
  1. The exact byte breakdown of the `+808 B` across Hypothesis A (`external_output_resampler_`), Hypothesis B (lazy `std::mutex` semaphores), and Hypothesis C (`QubitoAIConfig` outer-scope strings) has **not** been individually measured on hardware.
  2. Whether recovering `~808 B` alone is sufficient to bring C1's per-turn `EspUdp errno=12` rate down to (or below) Frozen B2 — or whether eliminating `EspUdp errno=12` altogether requires addressing the pre-existing B2/upstream internal-SRAM Wi-Fi/LwIP allocation bottleneck (e.g., evaluating `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` in a separate controlled change) — remains **open** for Claude and ChatGPT review before finalizing PR #9.

### 7.3 PR8-01 Gemini Live Hardware Status

- **PR8-01 (`heap_caps_aligned_alloc`) Gemini Live hardware status: NOT VERIFIED.**
- No Gemini Live session, audio-route acquisition, or E4 validation has been executed on `362a394`. A successful Gemini Live E4 smoke test on `362a394` (confirming clean PSRAM route acquisition with zero `"Rejected misaligned"` / `"Failed to allocate PSRAM external audio route buffers"` errors and internal `min >= 7.8 KB`) remains an **outstanding validation gate**.

### 7.4 Overall C1 Device Readiness

- **Overall C1 Device Readiness: WAIT.**
- Frozen B2 remains preserved untouched in `ota_1` (`10aa7140...`). No firmware edits, PR changes, merges, OTA changes, or device flashes are authorized by this report.

# Phase C1 Closure Report — Owner-Chosen Gemini-Only Qualification on PR #9 (`9ccda24`)

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Closure Classification:** **Owner-Chosen Gemini-Only C1 Closure — PR #9 (`9ccda24`) QUALIFIED FOR GEMINI LIVE; XIAOZHI ON `9ccda24` UNTESTED / HELD; FROZEN B2 (`ota_1`) PRESERVED AS PROTECTED RECOVERY BASELINE & XIAOZHI FALLBACK.**  
*(Note: This is an explicit owner-chosen Gemini-only closure, **not** Exit Matrix Outcome 3's G4-failure trigger — G1-XiaoZhi, G4, and G5-post-XiaoZhi were intentionally not executed.)*

**Governing Procedure & Independent Reviews:**
- Final Procedure (Revision 3): [`C1-PR9-StageB2-B3-Final-Procedure.md`](C1-PR9-StageB2-B3-Final-Procedure.md) (`01de547`), reviewed by Claude ([`963f3af`](reviews/review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-3.md)) and ChatGPT ([`b2e543c`](reviews/review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-3.md))
- Prior Stage B1 / Stage B2 / Revised Stage B3 Report: [`C1-PR9-StageB2-B3-Gemini-Validation-Report.md`](C1-PR9-StageB2-B3-Gemini-Validation-Report.md) (`e0b8e44`), reviewed by Claude ([`cbaee8f`](reviews/review_C1_PR9_GeminiValidation_Claude_2026-12-31_Review-1.md)) and ChatGPT ([`4dce1e0`](reviews/review_C1_PR9_Gemini-Validation-ChatGPT_2026-12-31.md))
- Owner Authorizations: Separate explicit authorizations for Stage B1 ONLY (`2026-12-30`), Stage B2 ONLY (`2026-12-31`), Revised Stage B3 — Gemini Live only (`2026-12-31`), and ONE bounded combined Gemini-only run + read-only `362a394` `run3` I2S grep (`2026-12-31`).

---

> **OPERATIONAL SAFETY WARNING (MANDATORY):**  
> The CoreS3 currently boots **PR #9 (`9ccda24`) from `ota_0`** with NVS in **Gemini Live mode**, and **the mandatory Layer 2 firmware-download-host block is NOT in place**. **Do NOT switch the active AI provider to XiaoZhi in device settings while PR #9 is active in `ota_0`** — doing so makes both `Ota::CheckVersion()` and the `self.upgrade_firmware` MCP tool reachable, both of which target inactive `ota_1` where Frozen B2 resides. Keep Qubito in Gemini Live mode until either:
> 1. A separate owner-authorized XiaoZhi campaign configures and proves both parts of the Revision 3 Layer 2 firmware-download-host block (without involving the device in an update attempt); **OR**
> 2. XiaoZhi usage returns to Frozen B2 in `ota_1` via the USB-verified §5 recovery procedure.

---

## 1. Final Disposition Matrix & Scope Freeze

| Gate / Scope | Final Disposition | Key Evidence |
|---|---|---|
| **Stage B1** *(inactive `ota_0` write + dual-slot readback, `--after no-reset`)* | **PASS** | `ota_0` verified exact `9ccda24` (`dfdc17ba...c865`); `ota_1` B2 untouched (`10aa7140...6df`); `otadata` unchanged (`41848809...aca`); zero reboot. |
| **Stage B2** *(off-device copies, NVS guard, host-built `otadata` switch `--after no-reset`, logged first cold boot)* | **PASS** | Exact 5-byte Sector 1 write (`bb76a1f8...148`), `Staying in bootloader.` (zero unlogged boot); first cold boot confirmed PR #9 `ota_0`, positive OTA bypass, `0` errors, G1 `75,035 B`. |
| **G1 — Gemini Live Cold-Boot SRAM** *(`After board/audio init`, `2.837 s`, per-boot, never averaged)* | **PASS** | **4/4 independent cold boots** identical at **`75,035 B`** (`min=40,052 B`) — strictly **`+708 B`** above PR #8 (`362a394`, `74,327 B` across 4/4 Gemini boots). |
| **G2 — Instrumentation & Lazy Resampler** *(with explicit 16 kHz host-only boundary)* | **PASS (HOST-ONLY 16 kHz BOUNDARY)** | Live `I (...)` logs active across all 4 boots and 7 voice sessions; **`0`** resampler open/fail lines. **Mandatory disclosure:** CoreS3 hardware does **NOT** exercise the 16 kHz external-PCM lazy-open path (Gemini Live plays native `24 kHz`); 16 kHz lazy open, single-open reuse, fail-closed recovery, and `CancelExternalPlayback()` reset remain validated by host unit tests `PR9-01`–`PR9-06` + ASan/UBSan + 5/5 TSan + source review only. |
| **G3 — Sustained Gemini Live Operation** *(unconditional single combined run)* | **PASS** | Single combined run (`e5cf3581...76cc`): **`3` consecutive route leases (`lease=1, 2, 3`)**, **`0 B` net PSRAM leak/reallocation**, **`17` completed voice turns** (`3 + 9 + 5`), **`barge=1` (`cnd=105`) on reused `lease=2`** (followed by 7 clean turns on `lease=2` and 5 on `lease=3`), all pipeline counters **`0`**, internal SRAM **`min = 11,940 B`** (`>= 9,500 B`), settled idle **`35,619–35,667 B`** (`>= 30,000 B`), `0` panics/reboots/AES/SHA errors. Earlier split runs (`6ecf8772...d2a4`, `c58778b6...a0b9`) retained as corroborating evidence. |
| **Final Read-Only `ota_1` Frozen B2 Integrity** *(`--after no-reset`)* | **PASS** | Exact `3,817,536 B`, SHA-256 **`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`** verified after all three Stage B3 runs. |
| **XiaoZhi Mode (`G1` XiaoZhi, `G4`, `G5` post-XiaoZhi)** | **NOT EXECUTED / HELD** | NVS preserved in Gemini Live mode throughout; no XiaoZhi boot executed; **no XiaoZhi hardware qualification or XiaoZhi memory gain is claimed for `9ccda24`**. |
| **Fallback Hierarchy & Scope Freeze** | **LOCKED** | 1. **PR #9 (`9ccda24`, `ota_0`)** — Qualified Gemini Live firmware.<br>2. **Frozen B2 (`bce6eb1`, `ota_1`)** — Protected recovery baseline (verified bootable; documented upstream XiaoZhi voice limitation in [`C1-PR9-StageA-B2-Fallback-Diagnostics.md`](C1-PR9-StageA-B2-Fallback-Diagnostics.md)) and XiaoZhi fallback.<br>3. **PR #8 (`362a394`)** — Gemini Live comparison reference only.<br>**No automatic PR #10 or PR #11.** Upstream TLS (`EspSsl` `cfg.timeout_ms=0`) and `EspUdp` (`3,072 B` internal-SRAM stack) defects remain separate platform-maintenance items. |

---

## 2. Firmware, Recovery & Preserved Evidence Provenance

### 2.1 Qualified Candidate & Protected Recovery Images
- **Qualified Candidate (`ota_0`, `0x20000`, active):**
  - Branch / Commit: `qubito-c1-provider-framework` @ `9ccda2461f960e65ca3f5300d6962a010603c300`
  - Post-Merge CI Run: [`#52840740417`](https://github.com/Ele423/StackChan/actions/runs/52840740417) (`push`, `PASS`)
  - Locked Artifact: `18277533603` (`qubito-c1-cores3-firmware`, ZIP `2,334,459 B`, SHA-256 `70fd0090061433db6f470e65b59cba1c62a01c9c9fe9db91b004de4a44276b43`)
  - `stack-chan.bin`: `3,879,216 B` (`0x3b3130`), SHA-256 `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`
  - Runtime Boot Identity (4/4 boots): `App version: 1.6.2`, `Compile time: Dec 30 2026 21:14:15`, `ELF file SHA256: 0f5964088...`
- **Protected Recovery Baseline & XiaoZhi Fallback (`ota_1`, `0x510000`, untouched & verified):**
  - Frozen B2 (`bce6eb161620ccdc50f017654a5f42bd7c05551c`): `3,817,536 B` (`0x3a4040`), SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`, Compile time `Dec 25 2026 20:56:19`, ELF SHA-256 `757eec46e...`
- **OTA Selection Metadata (`0xd000..0xefff`, `8,192 B`):**
  - Active post-Stage-B2 `otadata`: SHA-256 `bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148` (Sector 0 `seq=12 ota_1 VALID crc=0xb5294047`; Sector 1 `seq=13 ota_0 UNDEFINED crc=0x0d952722`).
  - Preserved pre-switch `otadata`: SHA-256 `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` (`ota_1`, `seq=12`, `VALID`).
  - Protected off-device recovery copies (`protected-b2-ota1.bin`, `protected-preB2-otadata.bin`) preserved and hash-verified in **two** separate off-device directories (`chmod 444` read-only precaution; not an immutability guarantee).
  - **Rollback disclosure:** Automatic crash-triggered bootloader rollback is **not** active for `ESP_OTA_IMG_UNDEFINED`; rollback to Frozen B2 relies on the explicit USB-verified §5 recovery procedure (requiring verified cold boot from `0x510000`).

### 2.2 Complete Preserved Private Log Inventory (Host-Stored, Sanitized Before Publication)

| Stage / Run | Private Log Filename | Scope | Exact Log SHA-256 |
|---|---|---|---|
| **Stage B1** | `stageB1-write-readback.log` | Inactive `ota_0` write + dual readback (`--after no-reset`) | `7424da20f5e42ca7cf5ed50b4c8df8a43424831865a6b5b32ba83707c8ca09fb` |
| **Stage B2 Step 3** | `stageB2-step3-write-readback.log` | Host-built `otadata` write + readback (`--after no-reset`) | `65e799c0751cf2916123044c8112f0959acd1bc21ac95fd3ab02e32f64e68eb9` |
| **Stage B2 Step 4** | `stageB2-pr9-gemini-boot.log` | Deliberate logged first cold boot (`ota_0`, Gemini idle) | `80d6cdcb0549eb87a8ace416d66cdc55f85059a566e3a150a059130d9af4c2f0` |
| **Stage B3 Split Run 1** | `stageB3-pr9-gemini-g3.log` | Corroborating: 3 leases, 13 turns, `barge=0`, `min=12,744 B` | `6ecf8772d5f67fdd559d7bb5744d4389503f610fa3f2cda20fd14e098183d2a4` |
| **Stage B3 Split Run 2** | `stageB3-pr9-gemini-bargein.log` | Corroborating: 1 lease, 6 turns, `barge=2` (`cnd=70`), `min=11,572 B` | `c58778b602310bd72c33ebdb9c25f72bfa841c51d1780c2924800596f718a0b9` |
| **Stage B3 Combined Run (Qualifying)** | **`stageB3-pr9-gemini-combined.log`** | **Single combined run: 3 consecutive leases, 17 turns, `barge=1` (`cnd=105`) on reused `lease=2`, `min=11,940 B`** | **`e5cf3581818f92f9506707ae00f9f1e03a4142e1367d64c617eee05e33bc76cc`** |
| **Comparison Reference (`362a394`)** | `c1-pr8-01-362a394-gemini-smoke-run3.log` | Read-only I2S-log provenance check (`0` `i2s_channel_disable`) | `307f14d8718dfdf479319f1cea95edad84d7e04a25c205be99b15001750360aa` |

---

## 3. Qualifying Single Combined Run Evidence (`stageB3-pr9-gemini-combined.log`)

### 3.1 Cold-Boot Identity & Per-Boot G1 Verification *(Independent Per Boot, Never Averaged)*

| Cold Boot | Log SHA-256 | `heap_init` Dynamic RAM | `After board/audio init` (`2.837 s`) | Gemini G1 Gate (`> 74,327 B`) |
|---|---|---:|---|---|
| **Boot 1 (Stage B2)** | `80d6cdcb...c2f0` | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B` vs. `362a394`) |
| **Boot 2 (Stage B3 Split Run 1)** | `6ecf8772...d2a4` | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B` vs. `362a394`) |
| **Boot 3 (Stage B3 Split Run 2)** | `c58778b6...a0b9` | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B` vs. `362a394`) |
| **Boot 4 (Stage B3 Combined Run)** | **`e5cf3581...76cc`** | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B` vs. `362a394`) |

### 3.2 Combined Run Per-Lease G3 Telemetry (`e5cf3581...76cc`)

| Session / Lease | `post_tls` PSRAM | `session_end` PSRAM | Turns | Barge / `cnd` | Pipeline (`ovf/drop/stall/loss/sinkf/badfmt/up_fail`) | `minimal sram` (`>= 9,500 B`) | Post-Session Settled Idle (`>= 30,000 B`) | Stack HWM (`live` / `dl`) |
|---|---:|---:|---:|---|---|---:|---|---|
| **`sid=1` (`lease=1`)** | `7,937,772 B` | `7,936,792 B` | `3` | `0 / 0` | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`11,940 B`** | `35,667 -> 35,667 B` | `8,100 B / 6,024 B` |
| **`sid=2` (`lease=2`)** | `7,932,664 B` | `7,935,796 B` | `9` | **`1 / 105`** | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`11,940 B`** | `35,683 -> 35,619 B` | `8,100 B / 5,848 B` |
| **`sid=3` (`lease=3`)** | `7,933,176 B` | `7,936,792 B` | `5` | `0 / 0` | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`11,940 B`** | `35,415 -> 35,407 -> 35,619 B` | `8,180 B / 6,024 B` |

- **Combined Run Totals:** `3` consecutive leases, **`17` completed turns**, **`barge=1` (`cnd=105`) on reused `lease=2`** (`Gemini server interrupted playback (gen=2)` at `123.017 s`), **`0 B` net PSRAM leak** (`session_end` `7,936,792 B` on both `sid=1` and `sid=3`), `0` alignment/OOM errors, `0` pipeline errors, `0` panics/reboots/AES/SHA errors, `0` resampler-open/fail lines, `0` `Ota: Current version` lines, positive `External AI service selected; skipping XiaoZhi activation`.
- **Post-Combined Read-Only `ota_1` Integrity Check (`--after no-reset`):** `final-ota1-b2-readback-post-combined.bin` == `3,817,536 B`, SHA-256 **`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`** (**MATCH**).

---

## 4. Like-for-Like Gemini-Mode Internal SRAM Comparison (`362a394` vs. `9ccda24`)

*(Restricted strictly to like-for-like Gemini Live mode under current NVS; no cross-mode comparison against XiaoZhi-only Frozen B2 is claimed, and XiaoZhi G1 on `9ccda24` remains unmeasured.)*

| Metric (Gemini Live Mode, Current NVS) | PR #8 (`362a394`) | PR #9 (`9ccda24`) | Measured Delta (`9ccda24` vs. `362a394`) |
|---|---:|---:|---:|
| `heap_init` dynamic internal RAM | `245,004 B` | `245,004 B` | `0 B` |
| `After board/audio init` (`~2.83 s`, free SRAM) | `74,327 B` *(4/4 boots)* | **`75,035 B`** *(4/4 boots)* | **`+708 B`** |
| Pre-session settled Gemini `idle` (free SRAM) | `31,115 B` (`min=29,864 B`) | **`31,759–31,903 B`** (`min=30,108–30,800 B`) | **`+644` to `+788 B`** |
| Active Gemini Live `minimal sram` | `10,108–11,320 B` (`run3`/`run4`) | **`11,572–12,744 B`** (`bargein`/`combined`/`g3`) | **`+1,464` to `+1,424 B`** |

---

## 5. Observed Non-Fatal Log Lines & `362a394` `run3` I2S Provenance

- **`E MODEL_LOADER: Can not find model in partition table`:** Logged once on first AFE initialization; expected because CoreS3 has no `model` partition (documented since PR #6).
- **`E i2s_common: i2s_channel_disable(1516): the channel has not been enabled yet`:** Logged twice at `setupComplete` on `lease=2` and `lease=3` in both `g3.log` and `combined.log` (each after `19–31 s` idle gaps), with **zero** observed impact on capture, playback, or pipeline counters (`sinkf=0`, `ovf=0`, `drop=0`, `loss=0`, `17` turns, `barge=1` on `lease=2`).
  - **Read-only `362a394` `run3` grep (`307f14d8...60aa`):** Returned **`0`** occurrences of `i2s_channel_disable` (only boot-time `W (2807) i2s_common: the rx channel on I2S0 is switched from master to slave for full-duplex mode`).
  - **Source diff audit (`git diff 362a394..9ccda24`):** PR #9 modified only four files (`external_audio_route_buffers.h`, `hal_bridge.cc`, `xiaozhi-esp32-qubito-audio-route.patch`, `external_audio_route_test.cpp`) with **zero** changes to I2S, `CoreS3AudioCodec`, or `EnableInput`/`EnableOutput`. This log line is therefore recorded transparently as a benign ESP-IDF I2S re-enable warning not introduced by PR #9 code changes, without claiming `362a394` `run3` exhibited it.

---

## 6. Phase C1 Closure Statement

Phase C1 closes under an **owner-chosen Gemini-only qualification on PR #9 (`9ccda24`, artifact `18277533603`, `ota_0`)**:
- **Qualified:** Gemini Live voice provider on CoreS3 (4/4 identical `+708 B` cold boots, single-run 3-lease PSRAM reuse + 17 turns + reused-lease barge-in + zero pipeline/stability errors + intact Frozen B2 in `ota_1`).
- **Explicitly Unqualified / Bounded:**
  - The 16 kHz external-PCM lazy-resampler path is validated by host unit tests (`PR9-01`–`PR9-06`), sanitizers, and source review only — not by CoreS3 hardware.
  - XiaoZhi mode on `9ccda24` (`G1` XiaoZhi, `G4`, `G5` post-XiaoZhi) was **not executed** and remains **held**; Frozen B2 (`bce6eb1`, `ota_1`) remains the protected recovery baseline and XiaoZhi fallback.
- **No Automatic Follow-On C1 PRs:** No PR #10 or PR #11 is opened by this closure. Any future XiaoZhi validation, TLS timeout hardening, or `EspUdp` stack-placement work is a separate, separately authorized post-C1 effort.

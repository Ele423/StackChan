# C1 PR #9 — Stage B1 / Stage B2 / Revised Stage B3 (Gemini Live Only) Hardware Validation Report

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Executed Procedure:** [`C1-PR9-StageB2-B3-Final-Procedure.md`](C1-PR9-StageB2-B3-Final-Procedure.md) Revision 3 (`01de5476be5837994a4b7e63677e7db10b0769bb`), consistency-reviewed by Claude ([`963f3af`](reviews/review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-3.md)) and ChatGPT ([`b2e543c`](reviews/review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-3.md))  
**Owner Authorizations:** Separate explicit authorizations for Stage B1 ONLY (`2026-12-30`), Stage B2 ONLY (`2026-12-31`), and Revised Stage B3 — Gemini Live only (`2026-12-31`).

---

## 1. Executive Disposition & Evidence Boundaries

| Scope | Disposition | Notes |
|---|---|---|
| **Stage B1** *(inactive `ota_0` write & dual-slot readback, `--after no-reset`)* | **PASS** | `ota_0` verified exact `9ccda24` (`dfdc17ba...c865`); `ota_1` B2 untouched (`10aa7140...6df`); `otadata` unchanged (`41848809...aca`, `ota_1` active); zero reboot. |
| **Stage B2** *(off-device copies, NVS guard, host-built `otadata` switch `--after no-reset`, logged first cold boot)* | **PASS** | Exact 5-byte Sector 1 write (`bb76a1f8...148`), `Staying in bootloader.` (zero unlogged boot); first cold boot confirmed PR #9 `ota_0`, positive OTA bypass, `0` errors, G1 **`75,035 B`** (`+708 B` vs. `362a394`). |
| **Revised Stage B3 — Gemini Live only** *(G1 Gemini, G2, G3, Final Read-Only `ota_1` B2 check)* | **PASS** | 3/3 cold boots identical at **`75,035 B`** (`> 74,327 B`); `3` consecutive route leases with **`0 B` net PSRAM reallocation** (`lease=2, 3`); **`19` completed turns** (`13` in 3-lease run + `6` in barge-in run); **`barge=2` (`cnd=70`)**; all pipeline counters **`0`**; internal SRAM **`min = 12,744 B`** (3-lease) / **`11,572 B`** (barge-in) (`>= 9,500 B`); settled idle **`35,503–35,635 B`** (`>= 30,000 B`); final read-only `ota_1` B2 hash verified twice (`10aa7140...6df`). |
| **G2 — 16 kHz External-PCM Lazy-Resampler Path** | **HOST-ONLY (EXPLICIT BOUNDARY)** | Hardware does **NOT** exercise the 16 kHz external-PCM path (Gemini Live plays native `24 kHz`). Zero hardware open/fail lines confirm non-allocation on `24 kHz` Gemini Live only; 16 kHz lazy open, single-open reuse, fail-closed recovery, and `CancelExternalPlayback()` reset remain validated by host tests `PR9-01`–`PR9-06` + sanitizers + source review only. |
| **XiaoZhi Mode (`G1` XiaoZhi, `G4`, `G5` post-XiaoZhi)** | **NOT EXECUTED / HELD** | NVS remained preserved in Gemini Live mode throughout. No XiaoZhi firmware-download-host block was deployed, no XiaoZhi boot was executed, and **no XiaoZhi hardware qualification is claimed** for `9ccda24`. |
| **Overall C1 Status** | **GEMINI LIVE QUALIFIED ON PR #9; AWAITING REVIEW & CLOSURE DECISION** | Pending independent review by Claude & ChatGPT and owner decision between **Outcome 3 (Gemini-only C1 closure, Frozen B2 in `ota_1` preserved as protected recovery / XiaoZhi fallback; no automatic PR #10/#11)** vs. separate optional XiaoZhi (`G4`/`G5`) testing after Layer 2 block proof. |

> **Transparency Note on G3 Runs:** Three consecutive route leases (`lease=1, 2, 3`, `13` turns, `0 B` PSRAM reuse, `min=12,744 B`) were captured in `stageB3-pr9-gemini-g3.log` (`6ecf8772...d2a4`), which recorded `barge=0` (`cnd=0`) and was therefore classified **INCOMPLETE** on barge-in. A focused second cold-boot run on the exact same `9ccda24` `ota_0` image (`stageB3-pr9-gemini-bargein.log`, `c58778b6...a0b9`) recorded **`6` completed turns + `barge=2` (`cnd=70`)** with `min=11,572 B` and `0` pipeline errors. Both runs are reported separately without conflation or averaging.

---

## 2. Firmware, Recovery & Preserved Log Provenance

### 2.1 Deployed Candidate & Protected Recovery Images
- **Candidate Firmware (`ota_0`, `0x20000`, active after Stage B2):**
  - Branch / Commit: `qubito-c1-provider-framework` @ `9ccda2461f960e65ca3f5300d6962a010603c300`
  - Post-Merge CI Run: [`#52840740417`](https://github.com/Ele423/StackChan/actions/runs/52840740417) (`push`, `PASS`)
  - Locked Artifact: `18277533603` (`qubito-c1-cores3-firmware`, ZIP `2,334,459 B`, SHA-256 `70fd0090061433db6f470e65b59cba1c62a01c9c9fe9db91b004de4a44276b43`)
  - `stack-chan.bin`: `3,879,216 B` (`0x3b3130`), SHA-256 `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`
  - Runtime Boot Identity: `App version: 1.6.2`, `Compile time: Dec 30 2026 21:14:15`, `ELF file SHA256: 0f5964088...`
- **Protected Recovery Baseline (`ota_1`, `0x510000`, untouched & verified):**
  - Frozen B2 (`bce6eb161620ccdc50f017654a5f42bd7c05551c`): `3,817,536 B` (`0x3a4040`), SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`, Compile time `Dec 25 2026 20:56:19`, ELF SHA-256 `757eec46e...`
  - Pre-switch `otadata` (`0xd000..0xefff`, `8,192 B`): SHA-256 `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` (`ota_1`, `seq=12`, `VALID`)
  - Post-Stage-B2 `otadata` (`0xd000..0xefff`, `8,192 B`): SHA-256 `bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148` (`ota_0`, `seq=13`, `UNDEFINED`)
  - Protected off-device recovery copies (`protected-b2-ota1.bin`, `protected-preB2-otadata.bin`) verified in **two** separate off-device directories (`chmod 444` read-only precaution; not treated as an immutability guarantee).

### 2.2 Preserved Private Local Logs (Host-Stored, Sanitized Before Publication)

| Stage / Run | Private Log Filename | UTC Window / Run Type | Exact Log SHA-256 |
|---|---|---|---|
| **Stage B1** | `stageB1-write-readback.log` | `2026-12-30T22:53:00Z–22:54:08Z` (`ota_0` write + dual readback, `--after no-reset`) | `7424da20f5e42ca7cf5ed50b4c8df8a43424831865a6b5b32ba83707c8ca09fb` |
| **Stage B2 Step 3** | `stageB2-step3-write-readback.log` | `2026-12-31T03:43:02Z–03:43:06Z` (host-built `otadata` write + readback, `--after no-reset`) | `65e799c0751cf2916123044c8112f0959acd1bc21ac95fd3ab02e32f64e68eb9` |
| **Stage B2 Step 4** | `stageB2-pr9-gemini-boot.log` | Deliberate logged **first** cold boot of PR #9 (`ota_0`, Gemini Live idle only) | `80d6cdcb0549eb87a8ace416d66cdc55f85059a566e3a150a059130d9af4c2f0` |
| **Stage B3 Run 1** | `stageB3-pr9-gemini-g3.log` | Cold boot + `3` consecutive leases (`13` turns, `barge=0`) + post-run `ota_1` readback | `6ecf8772d5f67fdd559d7bb5744d4389503f610fa3f2cda20fd14e098183d2a4` |
| **Stage B3 Run 2** | `stageB3-pr9-gemini-bargein.log` | Cold boot + `1` lease (`6` turns, `barge=2`, `cnd=70`) + post-run `ota_1` readback | `c58778b602310bd72c33ebdb9c25f72bfa841c51d1780c2924800596f718a0b9` |

---

## 3. Stage B2 Execution Evidence (Slot Switch & First Cold Boot)

1. **Step 1 — Off-Device Recovery Copies:** Verified exact sizes (`3,817,536 B` and `8,192 B`) and SHA-256 hashes (`10aa7140...6df` and `41848809...aca`) in both the Stage B2 directory and a separate off-device recovery directory outside the active working tree.
2. **Step 2 — Pre-Switch `otadata` & NVS Bypass Guard (`--after no-reset`):**
   - Live `otadata` readback matched `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` (`ota_1`, `seq=12`, `VALID`).
   - Live read-only NVS dump (`0x9000`, `0x4000`, kept strictly private offline) verified `qubito_ai/config_v2` header without printing any secrets/URLs/credentials: `size=916`, `magic=0x51414932`, `schema_version=2`, `active_service=1 (DirectCloudAI)`, `provider=1 (GoogleGemini)`, `chunkStart=0x80`. *(Note: the first script attempt checked only `chunk_index == 0x00` and stopped fail-closed before any write; parsing `BLOB_IDX` (`0x48`) resolved `chunkStart=0x80` cleanly.)*
3. **Step 3 — Host-Built `otadata` Write & Readback (`--after no-reset`, ZERO Reset/Boot):**
   - Built `post-stageB2-otadata.bin` on host by patching strictly `0x1000..0x1003` (`0d 00 00 00`) and `0x101c..0x101f` (`22 27 95 0d`); pre-write verification passed (`8,192 B`, SHA-256 `bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`, exact 5-byte diff `['0x1000', '0x101c', '0x101d', '0x101e', '0x101f']`).
   - `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0xd000 post-stageB2-otadata.bin` completed with `Hash of data verified.` and `Staying in bootloader.` (zero hard reset).
   - Separate readback `post-stageB2-otadata-readback.bin` (`--after no-reset`) passed all four assertions:
     - SHA-256 == `bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`
     - Exact 5-byte diff vs. `pre-stageB2-otadata.bin`: `['0x1000', '0x101c', '0x101d', '0x101e', '0x101f']`
     - Sector 0 (`0xd000`): `seq=12 (ota_1) VALID crc=0xb5294047 ok=True`
     - Sector 1 (`0xe000`): `seq=13 (ota_0) UNDEFINED crc=0x0d952722 ok=True`; `max(seq) == 13` selects `ota_0`.
4. **Step 4 — Deliberate Logged First Cold Boot (`stageB2-pr9-gemini-boot.log`, `80d6cdcb...c2f0`):**
   - `Loaded app from partition at offset 0x20000`, `App version: 1.6.2`, `Compile time: Dec 30 2026 21:14:15`, `ELF file SHA256: 0f5964088...`.
   - `heap_init`: `3FCBB190 len 0002E580` (`185 KiB`) + `3FCE9710 len 00005724` (`21 KiB`) + `3FCF0000 len 00008000` (`32 KiB`) = **`245,004 B`** dynamic internal RAM.
   - `After board/audio init` (`2.837 s`): **`free sram: 75,035 B`, `minimal sram: 40,052 B`** (`+708 B` > `74,327 B` Gemini G1 gate).
   - Positive OTA bypass: `Application: External AI service selected; skipping XiaoZhi activation`, `GeminiLive: Initialized Gemini Live provider`, `GeminiLive: Wi-Fi connected; Gemini Live ready for voice session`; **`0`** `Ota: Current version` lines.
   - Settled Gemini `idle`: `31,819 -> 31,783 -> 31,759 B`, `minimal sram: 30,800 B`.
   - **`0`** errors, panics, AES/SHA errors, or resampler-open/fail lines. Stopped cleanly at the Stage B2 boundary.

---

## 4. Revised Stage B3 — Gemini Live Only Evidence

### 4.1 Per-Boot G1 Cold-Boot SRAM Check *(Evaluated Independently, Never Averaged)*

| Cold Boot | Log SHA-256 | `heap_init` Dynamic RAM | `After board/audio init` (`2.837 s`) | Gemini G1 Gate (`> 74,327 B`) |
|---|---|---:|---|---|
| **Boot 1 (Stage B2)** | `80d6cdcb...c2f0` | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B`) |
| **Boot 2 (Stage B3 Run 1)** | `6ecf8772...d2a4` | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B`) |
| **Boot 3 (Stage B3 Run 2)** | `c58778b6...a0b9` | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **PASS** (`+708 B`) |

### 4.2 Per-Session G3 Telemetry & Resource Table

| Run / Session | Route Lease | `post_tls` PSRAM | `session_end` PSRAM | Turns | Barge / `cnd` | Pipeline (`ovf/drop/stall/loss/sinkf/badfmt/up_fail`) | `minimal sram` (`>= 9,500 B`) | Post-Session Settled Idle (`>= 30,000 B`) | Stack HWM (`live` / `dl`) |
|---|---|---:|---:|---:|---|---|---:|---|---|
| **Run 1 / `sid=1`** | `lease=1` | `7,937,772 B` | `7,936,792 B` | `4` | `0 / 0` | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`13,364 B`** | `35,635 -> 35,635 B` | `8,164 B / 6,024 B` |
| **Run 1 / `sid=2`** | `lease=2` | `7,932,664 B` | `7,933,776 B` | `4` | `0 / 0` | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`12,744 B`** | `35,395 -> 35,607 -> 35,607 B` | `8,164 B / 6,024 B` |
| **Run 1 / `sid=3`** | `lease=3` | `7,932,664 B` | `7,936,792 B` | `5` | `0 / 0` | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`12,744 B`** | `35,407 -> 35,635 B` | `8,068 B / 6,024 B` |
| **Run 2 / `sid=1`** | `lease=1` | `7,937,772 B` | `7,936,792 B` | `6` | **`2 / 70`** | `0 / 0 / 0 / 0 / 0 / 0 / 0` | **`11,572 B`** | `35,431 -> 35,503 B` | `8,132 B / 6,024 B` |

- **PSRAM reuse proof (`lease=2, 3`):** `post_tls` free PSRAM on `sid=2` (`7,932,664 B`) and `sid=3` (`7,932,664 B`) matched with **`0 B` difference**; `session_end` free PSRAM returned to **`7,936,792 B`** on `Run 1 / sid=1`, `Run 1 / sid=3`, and `Run 2 / sid=1` (**`0 B` net leak**). `0` alignment/OOM errors.
- **Barge-in proof (`Run 2`):** Two server-side interruptions logged cleanly (`Gemini server interrupted playback (gen=4)` at `79.707 s` and `gen=5` at `81.627 s`), `barge=2`, `cnd=70` canceled queued frames, followed by clean spoken recovery (`turns=6`) and clean teardown.
- **G2 Instrumentation:** Live `I (...)` logs confirmed active across all 3 boots and 4 sessions; **`0`** `"Lazily opened external PCM output resampler"` lines and **`0`** `"Failed to lazily open external PCM output resampler"` lines.
- **Observed Non-Fatal Log Lines (Recorded for Full Transparency):**
  - `E MODEL_LOADER: Can not find model in partition table` on first AFE init (expected; CoreS3 has no `model` partition, documented since PR #6).
  - `E i2s_common: i2s_channel_disable(1516): the channel has not been enabled yet` during `lease=2` and `lease=3` audio setup in Run 1 (benign ESP-IDF I2S disable call before channel re-enable; zero audio or pipeline impact: `sinkf=0`, `ovf=0`, `drop=0`, `loss=0`).
  - **`0`** panics, **`0`** unexpected reboots, **`0`** `esp-aes`/`esp-sha` errors, **`0`** `Ota: Current version` lines.

### 4.3 Final Read-Only `ota_1` Frozen B2 Integrity Checks (`--after no-reset`)
- **Post-Run 1 (`final-ota1-b2-readback.bin`):** `3,817,536 B`, SHA-256 **`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`** — **MATCH**.
- **Post-Run 2 (`final-ota1-b2-readback-post-bargein.bin`):** `3,817,536 B`, SHA-256 **`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`** — **MATCH**.

---

## 5. Cross-Build Internal SRAM Comparison (Measured Hardware Values)

| Build | `heap_init` Dynamic RAM | `After board/audio init` (`~2.83 s`, current NVS) | Pre-Session Settled Gemini `idle` | Active Gemini Live `minimal sram` |
|---|---:|---|---|---|
| **Frozen B2 (`bce6eb1`, 3/3 boots)** | `244,924 B` | `75,067 B` (`min=40,084 B`) | *(XiaoZhi-only firmware)* | *(XiaoZhi-only firmware)* |
| **PR #8 (`362a394`, 4/4 boots)** | `245,004 B` | `74,327 B` (`min=40,324 B`) | `31,115 B` (`min=29,864 B`) | `10,108–11,320 B` (`run3`/`run4`) |
| **PR #9 (`9ccda24`, 3/3 boots)** | `245,004 B` | **`75,035 B`** (`min=40,052 B`) | **`31,759–31,903 B`** (`min=30,108–30,800 B`) | **`11,572–12,744 B`** (`g3`/`bargein`) |
| **Measured PR #9 vs. PR #8 (`362a394`)** | `0 B` | **`+708 B` free** | **`+644` to `+788 B` free** | **`+1,464` to `+1,424 B` min** |
| **Measured PR #9 vs. Frozen B2 (`bce6eb1`)** | `+80 B` | **`-32 B` free** *(net pre-init delta reduced from `+808 B` to `+112 B`)* | — | — |

---

## 6. Current Device State & Closure Options

- **Active `ota_0` (`0x20000`):** PR #9 (`9ccda24` / `18277533603`, `dfdc17ba...c865`), `otadata` `seq=13` (`bb76a1f8...148`), NVS preserved in Gemini Live mode.
- **Protected `ota_1` (`0x510000`):** Frozen B2 (`bce6eb1`, `10aa7140...6df`), verified untouched after every run, with two verified off-device recovery copies preserved alongside pre-switch `otadata` (`41848809...aca`).
- **Remaining Owner Decision (after independent review by Claude & ChatGPT):**
  - **Option 1 — Close Phase C1 under Outcome 3 (Gemini-only closure):** Qualify Gemini Live on PR #9 (`9ccda24`), keep Frozen B2 (`ota_1`) as protected recovery / XiaoZhi fallback, record XiaoZhi on `9ccda24` as untested/held, and enforce the scope freeze (**no automatic PR #10 or PR #11**).
  - **Option 2 — Optional XiaoZhi (`G4`/`G5`) validation:** Only if separately authorized after inspecting `api.tenclass.net/xiaozhi/ota/` (`firmware.url`) and proving both parts of the mandatory Layer 2 firmware-download-host block (router/firewall + host evidence AND `Ota::Upgrade()` source proof; never via a device update attempt).

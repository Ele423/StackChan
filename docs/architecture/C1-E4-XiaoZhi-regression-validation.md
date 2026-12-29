# Qubito C1 Post-E4 XiaoZhi Regression Validation (Work Item 3)

**Status:** **FAIL** (Published to `main` for independent review; C1 branch `b055f40` untouched; zero firmware code or device changes made)  
**Date:** 2026-12-29  
**Firmware Tested:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (`ota_0`, `0x20000`, `Dec 29 2026 04:52:47`, `ELF 3f722a979...`, SHA-256 `f1b3aecf48053e4d3cbfc28a55939bf227de0e38ee34d89c680195d92f736ff3`)  
**Reference Comparison Logs:**
- Current Work Item 3 run: `xiaozhi-10turn.log` — SHA-256 `0121142bf6033b6eac6d45608e882fc4adc3f06dd9c657b40b5a92476d5358d6`
- Earlier E4 Part B run (`b055f40`): `c1-xiaozhi-e4-regression.log` — SHA-256 `92bd11b6b4d97918cd1213c8be72483641ee4095a77ddf66384bf09dc957576b`
- Frozen B2 boot log (`ota_1`, `Dec 25 2026 20:56:19`, `ELF 757eec46e...`): `phase1-b2-boot.log` — SHA-256 `95a61240f09e48bc162a3e54e3dbf1a2dac680441775b9b2492f37c80270a3bc`

---

## 1. Executive Summary & Disposition

**Disposition: FAIL**

On unmodified `b055f40`, the controlled XiaoZhi regression **failed on the first voice session (`0` turns completed)**:
- No `esp-aes` errors, no `esp-sha` errors, and no panics or unexpected reboots occurred.
- However, internal SRAM dropped to **`5,399 B`** (`minimal sram: 160 B`) immediately upon entering `listening` (MQTT + UDP audio channel open).
- Every outgoing UDP audio packet failed continuously with **`EspUdp: Send failed: ret=-1, errno=12` (`ENOMEM`)** from `83.307 s` to `100.527 s` (`17.22 s`, >200 consecutive failed sends), completely blocking voice uplink until XiaoZhi timed out and closed the audio channel (`listening -> idle`).
- Re-inspecting the earlier E4 Part B run (`c1-xiaozhi-e4-regression.log`) confirmed this was **not** a one-off: that run also experienced **`142` total `EspUdp: Send failed: ret=-1, errno=12`** errors, starting immediately upon entering `listening` (`free sram: 4,899 B`, `minimal sram: 316 B`), and only recovered because free SRAM later climbed back to `8,387–10,499 B`.

Under Section 4.4 acceptance criteria (*"No conversation is broken by allocation failures"*), **Work Item 3 FAILS**.

---

## 2. Measured Evidence: Side-by-Side Internal SRAM Comparison (Frozen B2 vs. C1 `b055f40`)

All values below are direct serial-log measurements on the same physical CoreS3 device:

| Boot / Lifecycle Checkpoint | Frozen B2 (`phase1-b2-boot.log`, `ota_1`) | C1 `b055f40` Earlier Run (`c1-xiaozhi-e4-regression.log`, 2nd boot) | C1 `b055f40` WI3 Run (`xiaozhi-10turn.log`) | Delta (`b055f40` WI3 vs. Frozen B2) |
|---|---|---|---|---|
| **Boot dynamic RAM pool (`heap_init`)** | `0x0002E530` (`185 KiB`) + `21 KiB` + `32 KiB` | *(2nd boot after setup UI)* | `0x0002DC90` (`183 KiB`) + `21 KiB` + `32 KiB` | **`-2,208 B`** (`-0x8A0` static DRAM/BSS) |
| **After board & audio init (`~2.8 s`)** | `free=75,167 B`, `min=39,828 B` | `free=70,523 B`, `min=40,620 B` *(1st boot: `72,151 B`)* | `free=72,151 B`, `min=42,248 B` | **`-3,016 B`** |
| **MQTT connected (`activating -> idle`)** | `free=27,151 B`, `min=14,808 B` | `free=16,335 B`, `min=14,480 B` | `free=15,455 B`, `min=13,588 B` | **`-11,696 B`** *(transient post-TLS delta)* |
| **Before `AfeAudioEngine` create (`WakeNet`)** | `free=22,867 B`, `min=14,808 B`, `largest=8,704 B` | `free=20,895 B`, `min=14,480 B`, `largest=8,704 B` | `free=19,763 B`, `min=13,168 B`, `largest=8,704 B` | **`-3,104 B`** |
| **After `AfeAudioEngine` create (`WakeNet`)** | `free=10,787 B`, **`min=2,796 B`**, `largest=2,944 B` | `free=8,503 B`, **`min=316 B`**, `largest=3,840 B` | `free=7,679 B`, **`min=160 B`**, `largest=3,328 B` | **`-3,108 B`** (`min` down **`-2,636 B`**) |
| **Settled pre-conversation `idle`** | `free=16,355 B`, `min=2,796 B` (`22.8 s`) | *(session started at `59.2 s`)* | `free=13,491 -> 13,483 B`, `min=160 B` (`27.8–77.8 s`) | **`-2,864 B` to `-2,872 B`** |
| **Active `listening` (MQTT + UDP open)** | *(not run in Phase 1B boot check)* | `free=4,899 B` (`68.2 s`), later `8,387–10,499 B`; **`142` `EspUdp errno=12` errors** | `free=5,399 B` (`91.8 s`); **continuous `EspUdp errno=12` (`83.3–100.5 s`), session aborted** | Conversation broken on WI3 run |
| **Settled post-conversation `idle`** | *(not run in Phase 1B)* | `free=14,371 B`, `min=316 B` (`291–361 s`) | *(monitor stopped after failed session close)* | — |

---

## 3. Detailed Event Timeline (`xiaozhi-10turn.log`)

- `0.661 s`: Booted `b055f40` from `ota_0` (`0x20000`, `Dec 29 2026 04:52:47`, `ELF 3f722a979...`).
- `2.837 s`: Board + audio init complete (`free sram: 72,151 B`, `minimal sram: 42,248 B`).
- `5.197 s`: `MODEL_LOADER: Successfully load srmodels`.
- `13.367 s`: `Ota: Running partition: ota_0`; MQTT connecting to XiaoZhi endpoint.
- `18.067 s`: MQTT connected (`free sram: 15,455 B`, `minimal sram: 13,588 B`), state `activating -> idle`.
- `18.247–18.417 s`: `AfeAudioEngine` initialized with `WakeNet(wn9l_histackchan_tts3)`:
  - Before: `free=19,763 B`, `min=13,168 B`, `largest=8,704 B`
  - After: `free=7,679 B`, **`min=160 B`**, `largest=3,328 B`
- `27.847–77.847 s`: Settled `idle` for 50 s (`free sram: 13,491 -> 13,483 B`, `minimal sram: 160 B`).
- `82.177–82.477 s`: User woke Qubito (`idle -> connecting -> listening`, `MQTT: Session ID: 62df4296`).
- `83.307–100.527 s`: Continuous `E (...) EspUdp: Send failed: ret=-1, errno=12` (`ENOMEM`) on every audio packet (~60 ms cadence) for `17.22 s`. At `91.847 s`, `SystemInfo: free sram: 5,399 B`, `minimal sram: 160 B`.
- `100.557 s`: `MQTT: Closing audio channel, send_goodbye: 1`, `listening -> idle` (0 turns completed).

---

## 4. Facts vs. Code-Grounded Hypotheses

### Verified Facts
1. **Zero AES/SHA errors and zero panics:** `esp-aes`, `esp-sha`, `Abort`, `Guru`, `panic`, and `assert` were all absent in both `c1-xiaozhi-e4-regression.log` and `xiaozhi-10turn.log`.
2. **Reproducible ~3.0 KB internal SRAM regression vs. Frozen B2 in XiaoZhi mode:** Across boot (`-2,208 B`), post-audio init (`-3,016 B`), pre-AFE (`-3,104 B`), post-AFE (`-3,108 B`), and settled idle (`-2,864 B`), `b055f40` consistently has ~2.9–3.1 KB less internal SRAM than Frozen B2 (`ota_1`).
3. **Functional breakage:** Because Frozen B2 already ran tight on internal SRAM after WakeNet (`10,787 B` free / `2,796 B` min), losing ~3.0 KB pushed `b055f40` to `min=160 B` after WakeNet and `5,399 B` during active XiaoZhi `listening`, starving LwIP/Wi-Fi UDP TX allocation (`errno=12 = ENOMEM`) and breaking the voice session.

### Hypotheses (Not Yet Proven by Map/Symbol Measurement — No Code Changes Made)
1. **Static internal-DRAM growth in `AudioService` (`-2,208 B` at `heap_init`):** `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` adds `FixedQueue<ExternalAudioFrame, 20> external_capture_queue_`, `FixedQueue<AudioTask, 16> external_playback_queue_`, `external_route_control_mutex_`, and state fields directly inside `AudioService` (embedded in the static `Application` singleton in internal DRAM). These buffers consume internal DRAM on **every boot**, even when XiaoZhi is selected and the external PCM route is unused.
2. **Additional C1 runtime/TLS internal SRAM overhead (~800–900 B steady-state, plus transient MQTT TLS delta):** `AIService` runtime/provider wrapper objects (`XiaoZhiProvider`, settings) and/or software AES context layout under `CONFIG_MBEDTLS_HARDWARE_AES=n` may contribute the remaining ~800–900 B steady-state delta and the post-MQTT transient delta (`15,455 B` vs `27,151 B`).

*(Note: Verifying exact per-symbol DRAM/BSS deltas requires inspecting the linker `.map` / `idf.py size-components` in a build, which is out of scope for this read-only phase.)*

---

## 5. Telemetry Limitations in XiaoZhi Mode (Documented per Refinement #3)

- `SystemInfo::PrintHeapStats()` logs only `free sram` and `minimal sram` every 10 s; it does **not** report `largest_internal` contiguous block size or PSRAM availability during XiaoZhi sessions (except at `AfeAudioEngine` create, which logged `largest=3,328 B`).
- No live multi-turn Frozen B2 XiaoZhi serial log exists in the archive (only the Phase 1B boot-to-idle log `phase1-b2-boot.log`), because switching slots to B2 is outside this read-only authorization boundary.

---

## 6. Acceptance Criteria Check (§4.4)

| Criterion | Result |
|---|---|
| Voice, captions, avatar, motion remain functional | **FAIL** (0 turns completed; uplink blocked by `errno=12` until timeout) |
| No conversation is broken by allocation failures | **FAIL** (17.2 s continuous `EspUdp errno=12` broke the session) |
| No panic or unexpected reboot | **PASS** |
| No AES/SHA errors | **PASS** |
| Memory behavior understood, no progressive deterioration | **FAIL** (~3.0 KB internal SRAM regression vs. Frozen B2 leaves insufficient headroom for XiaoZhi + WakeNet + UDP) |

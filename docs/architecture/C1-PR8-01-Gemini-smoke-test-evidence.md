# Qubito C1 PR8-01 — Gemini Live Smoke Test Evidence & Failure Report (`362a394`)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Firmware Tested:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (`qubito-c1-provider-framework`, `ota_0`, post-merge CI [`#52670874657`](https://github.com/Ele423/StackChan/actions/runs/52670874657), artifact `18207682279`)  
**Related Records:**
- [`C1-PR8-XiaoZhi-three-build-comparison.md`](C1-PR8-XiaoZhi-three-build-comparison.md) (`7799613`)
- [`review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md`](reviews/review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md) (`3dce223`) / [`review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md`](reviews/review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md) (`c73acc0`)

**Result:** **FAIL / INCOMPLETE — STOPPED ON FAILURE & PRESERVED LOGS.**  
**PR8-01 (`heap_caps_aligned_alloc`) Route-Open Observation:** **SUCCEEDED ONCE (`sid=2`, `lease=1`, zero alignment/OOM errors), BUT FULL GEMINI LIVE SMOKE TEST FAILED / NOT VERIFIED** (`ws->Connect()` blocked `64+ s` in `connecting`, never reaching `setupComplete`, `listening`, audio exchange, or teardown).  
**PR #9 Status:** **HELD** pending independent Claude and ChatGPT review of this failure evidence.  
**Overall C1 Device Readiness:** **WAIT.**

---

## 1. Pre-Switch Safeguards & Exact OTA Verification

Before switching boot selection from `ota_1` (Frozen B2) to `ota_0` (`362a394`), the following read-only verification and write-scope inspection steps were executed:

| Safeguard Check | Verified Result |
|---|---|
| **`ota_0` (`0x20000`, `3,878,864 B`) full readback SHA-256** | `7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065` — **EXACT MATCH** to post-merge CI `#52670874657` / artifact `18207682279` (`362a394`) |
| **`ota_1` (`0x510000`, `3,817,536 B`) full readback SHA-256** | `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df` — **EXACT MATCH** to Frozen B2 (`bce6eb1`) |
| **`otatool.py switch_ota_partition` source inspection** | Inspected `$IDF_PATH/components/app_update/otatool.py` (`OtatoolTarget.switch_ota_partition`): writes **only** the 8 KiB `otadata` partition (`0xd000..0xefff`), updating the inactive sector's 4-byte `ota_seq` and 4-byte CRC32. Zero firmware writes, zero NVS writes, zero other partition operations. |
| **Pre-switch `otadata` (`0xd000..0xefff`)** | Sector 0 (`0xd000`): `seq=10 (ota_1) VALID crc=0x90421f9b`<br>Sector 1 (`0xe000`): `seq=9 (ota_0) UNDEFINED crc=0x82f7b075` |
| **Post-switch `otadata` (`0xd000..0xefff`)** | Sector 0 (`0xd000`): `seq=10 (ota_1) VALID crc=0x90421f9b` *(unchanged)*<br>Sector 1 (`0xe000`): `seq=11 (ota_0) UNDEFINED crc=0x28fe78fe` |
| **Exact `otadata` binary diff (`pre` vs. `post`)** | Exactly **5 bytes** changed inside `0xd000..0xefff`: offsets `0x1000` (`seq 9 -> 11`) and `0x101c..0x101f` (Sector 1 CRC32). |
| **Provider switch in Setup UI** | Because Qubito's NVS `config_v2` was left in XiaoZhi mode from the prior XiaoZhi regression test, the owner switched the active provider to Direct Cloud AI / Google Gemini via Qubito's normal Setup UI between `run1` and `run2`. |

---

## 2. Preserved Evidence Inventory

All logs are preserved unmodified in the owner's controlled local archive (raw logs not committed to protect network/device privacy):

| Artifact / Log | SHA-256 / Status | Purpose & Summary |
|---|---|---|
| `c1-pr8-01-362a394-gemini-smoke.log` (`run1`) | `c053ac373bd43ecd6342ae9cd6b994d2dbdd7998992928326e456952345037c6` | Initial cold boot of `362a394` (`0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`) while still in XiaoZhi mode. Experienced transient WAN TLS/timeout errors reaching XiaoZhi cloud before succeeding on attempt 3 and reaching `idle`. |
| `c1-pr8-01-362a394-gemini-smoke-run2.log` (`run2`) | `cb37c485ec1bc8c0c083a65a6016cf2fa917d984dd990dbee5a6241af6385713` | Cold boot of `362a394` (`0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`) in Gemini Live mode. `sid=1` timed out contacting LAN token issuer; `sid=2` minted token, **acquired external audio route (`PR8-01` succeeded)**, started `gemini_downlink`, then **stalled `64+ s` inside `ws->Connect()`**. Test stopped immediately per safeguard. |
| LAN token issuer stdout (`server.py`) | Startup direct Google `auth_tokens` probe `HTTP 200 OK`; `sid=2` `POST /v1/gemini/ephemeral-token` -> `status=200 outcome=issued latency_ms=279` | Confirms token issuer was healthy and minted a valid constrained ephemeral token for `sid=2` (`model=models/gemini-live-1`). |

---

## 3. Chronological Event Timeline (`run1` & `run2`)

### 3.1 `run1` — Pre-Switch Boot in XiaoZhi Mode (`c053ac37...37c6`)

- **L36–47 (`0.661–0.696 s`):** Loaded `362a394` from `ota_0` (`0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`).
- **L148 (`2.837 s`):** `SystemInfo: free sram: 74,327 B minimal sram: 40,324 B` (112 B below the earlier XiaoZhi boot `74,439 B`; exact reason unprofiled).
- **L211–214 (`6.057 s`):** Wi-Fi connected (channel 1, RSSI `-42 dBm`), `starting -> activating`.
- **L235–241 (`49.447 s`):** `mbedtls_ssl_handshake returned -0x0050` / `Failed to connect to api.tenclass.net:443: TLS handshake failed`.
- **L256–261 (`69.637 s`):** `esp-tls: [sock=54] select() timeout` / `Connection timed out`.
- **L284–294 (`110.107–120.207 s`):** OTA check succeeded on attempt 3 (`Ota: Current is the latest version`, `Ota: Running partition: ota_0`), MQTT connect timed out (`120.207 s`), transitioned to `idle` (`free sram: 15,543 B`, `min: 4,464 B` at `129.8 s`). Zero panics, zero `esp-aes`/`esp-sha` errors.

### 3.2 `run2` — Gemini Live Smoke Test Attempt (`cb37c485...5713`)

- **L36–56 (`0.661–0.737 s`):** Booted `362a394` from `ota_0` (`0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`). Primary `heap_init` pool: `At 3FCBB190 len 0002E580 (185 KiB)` (`189,824 B`).
- **L147–148 (`2.837 s`):** `Application: After board/audio init`, `SystemInfo: free sram: 74,327 B minimal sram: 40,324 B`.
- **L195–197 (`3.097–3.117 s`):** `GeminiLive: Initialized Gemini Live provider (model=models/gemini-live-1)`; `[mem:init] sid=0 heap_int=39483(min=38976,largest=30720) psram=8161840(largest=8126464)`.
- **L209–226 (`3.827–6.497 s`):** Wi-Fi connected (channel 1, RSSI `-45 dBm`), `starting -> activating -> idle`, `GeminiLive: Wi-Fi connected; Gemini Live ready for voice session`.
- **L235–240 (`12.517–12.547 s`):** User initiated `sid=1`:
  - `[mem:pre_session_task] sid=1 heap_int=30663(min=29932,largest=21504) psram=8161132(largest=8126464)`
  - `gemini_live started (sid=1, stack=0x3c3cad94, psram_stack=1, req=12288B, heap_int=30331, largest_int=21504, psram=8148840, largest_psram=8126464)`
  - `W (12547) wifi:[ADDBA]RX addba response, tid:0, txa_attempts:1, state wrong txa_flags:0x9`
- **L244–258 (`12.567–22.687 s`):** **`sid=1` LAN token-issuer TCP connect timed out (`10 s`, `native=116`):**
  - `EspTcp: Failed to connect to <LAN_ISSUER>:8080: Connection timed out (timeout, native=116)`
  - Clean pre-setup abort: `[session_end] sid=1 heap_int=27351(min=23456,largest=16384) psram=8148840(largest=8126464) stack_live=9076B stack_dl=0B`, `connecting -> idle`.
- **L262–274 (`29.357–34.217 s`):** User initiated `sid=2`:
  - `[mem:pre_session_task] sid=2 heap_int=31091(min=23456,largest=16384) psram=8161132(largest=8126464)`
  - `gemini_live started (sid=2, stack=0x3c3cad94, psram_stack=1, req=12288B, heap_int=30763, largest_int=16384, psram=8148840, largest_psram=8126464)`
  - LAN TCP connect to token issuer succeeded **slowly** (`cost=3400` ms, vs. typical `200–700 ms`), and ephemeral token minted at `34.217 s` (`model=models/gemini-live-1, api=v1beta, in=16000Hz, out=24000Hz`; token issuer logged `status=200 latency_ms=279`).
- **L277–288 (`34.237–34.357 s`):** **External audio route acquired & `gemini_downlink` started (`PR8-01` exercised on CoreS3):**
  - `AfeAudioEngine: Before AFE create: free=26179 min=18936 largest=10752`
  - `AfeAudioEngine: After AFE create: free=25119 min=18936 largest=10752`
  - **`GeminiLive: AudioService route acquired (lease=1, cap=16000Hz/60ms/aec=1, out_native=24000Hz, half_duplex=0)`**
  - **Zero** `"Rejected misaligned"` and **zero** `"Failed to allocate PSRAM external audio route buffers"` log lines.
  - `[mem:pre_downlink_task] sid=2 heap_int=25119(min=18936,largest=10752) psram=7951068(largest=7864320)`
  - `gemini_downlink started (sid=2, stack=0x3c3fcf9c, psram_stack=1, req=8192B, heap_int=24763, largest_int=10752, psram=7942872, largest_psram=7864320)`
- **L289–296 (`34.367–98.847 s`):** **FAILURE POINT — `ws->Connect()` hung for `64+ s`:**
  - `I (34367) GeminiLive: Connecting WSS to wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained`
  - No `WebSocket`, `EspSsl`, `esp-tls`, `Alert`, or `StateMachine` log lines appeared for the next `64.5 s`.
  - `SystemInfo` continued ticking every `10.000 s` (`38.8 s` -> `98.8 s`), confirming the main loop was alive:
    - `38.847 s`: `free sram: 22,955 B minimal sram: 18,936 B`
    - `48.847 s`: `free sram: 23,167 B minimal sram: 18,936 B`
    - `58.847 s`: `free sram: 23,691 B minimal sram: 18,936 B`
    - `68.847 s` – `98.847 s`: `free sram: 23,839 B minimal sram: 18,936 B`
  - User stopped monitor at `~99 s` per safeguard because Qubito stayed stuck in `connecting` with no green light.

---

## 4. Smoke-Test Acceptance Matrix (What Passed vs. What Failed / Is Unverified)

| Smoke-Test Gate | Status on `362a394` (`run2`) | Supporting Evidence |
|---|---|---|
| **Cold boot & `After board/audio init` recorded** | **PASS (recorded)** | `0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`; `free sram: 74,327 B` (`min=40,324 B`) |
| **External audio route acquired & `PR8-01` PSRAM aligned allocation succeeds** | **PASS (observed once on `sid=2`)** | `AudioService route acquired (lease=1, ...)` with **0** `"Rejected misaligned"` and **0** `"Failed to allocate PSRAM external audio route buffers"` errors |
| **Internal/PSRAM/stack telemetry recorded through pre-WSS** | **PASS (partial — through `gemini_downlink` start)** | `heap_int=24,763 B` (`min=18,936 B`, `largest=10,752 B`), `psram=7,942,872 B` (`largest=7,864,320 B`), `stack_live=9,076 B` (`sid=1`), `psram_stack=1` for both tasks |
| **Zero panics, aborts, `esp-aes`/`esp-sha` errors** | **PASS (during captured window)** | None observed in `run1` or `run2` |
| **Gemini Live `setupComplete` -> `listening` (green light)** | **FAIL** | Stuck inside `ws->Connect()` for `64+ s` (`34.367 s -> 98.847 s`) |
| **Live microphone -> Gemini -> speaker exchange + barge-in** | **NOT VERIFIED** | Never reached `listening` |
| **Clean session teardown & route release after active route open** | **NOT VERIFIED** | Monitor ended while `sid=2` was still blocked in `ws->Connect()` |
| **Session 2 route reacquisition (one-time PSRAM buffer reuse)** | **NOT VERIFIED** | Blocked by `sid=2` hang |

---

## 5. Failure Analysis — Measured Facts vs. Hypotheses

### Measured Facts
1. **Network/Wi-Fi instability preceded `AcquireExternalAudioRoute()`:**
   - `run1` (XiaoZhi mode, 4 minutes earlier) hit two WAN timeouts (`-0x0050` TLS handshake failure and `select()` timeout) plus an MQTT connect timeout.
   - `run2` `sid=1` (before `AcquireExternalAudioRoute()` was ever called) hit a `10 s` **local LAN** TCP connect timeout (`native=116`) immediately after `W (12547) wifi:[ADDBA]RX addba response, tid:0, txa_attempts:1, state wrong txa_flags:0x9`.
   - `run2` `sid=2` needed `3,400 ms` just to establish a **local LAN** TCP connection to the Mac token issuer (`cost=3400`).
2. **Heap & CPU were healthy during the `64+ s` hang:**
   - `free sram` stayed `22,955–23,839 B` (`min=18,936 B`), `largest_int` prior to WSS was `10,752 B`, and `SystemInfo` ticked cleanly every `10.000 s` through `98.847 s`.
3. **Code diff scope:** PR #8 (`b055f40..362a394`) made zero changes to `gemini_live_provider.cpp`, `WebSocket`, `EspSsl`, `esp-tls`, `sdkconfig.defaults`, or Wi-Fi configuration.

### Hypotheses & Open Operational Question (Unproven Until Investigated)
- **Hypothesis 1 (Primary):** A transient local Wi-Fi AP / AMPDU BlockAck stall (`[ADDBA] state wrong`, matching the `run1` WAN timeouts, `run2` `sid=1` LAN timeout, and `3,400 ms` LAN TCP connect) caused the outbound TCP/TLS/WSS connect in `ws->Connect()` to stall.
- **Hypothesis 2 (Firmware connect-timeout gap — pre-existing, not introduced by PR #8):** Regardless of what stalled the network, `ws->Connect(kPinnedGeminiLiveWsUrl)` (`gemini_live_provider.cpp:1530`) blocked for **`64+ seconds` without returning a timeout error**, leaving Qubito stuck in `connecting` with `lease=1` held and no recovery path short of reboot. Whether `CreateWebSocket(1)` / `EspSsl` lacks a bounded connect timeout or hit a blocking DNS/TLS wait has not yet been inspected.
- **Unresolved check:** Because the run stopped before `setupComplete`, `run2` does **not** prove whether the `PR8-01` PSRAM buffers behave cleanly under real audio capture/playback, barge-in, route release, and multi-session reuse on CoreS3.

---

## 6. Current State & Next-Step Questions for Claude and ChatGPT

- **Device state (untouched after stopping `run2`):** Active slot is `ota_0` (`362a394`, `seq=11`), NVS active provider is Google Gemini (via Setup UI); Frozen B2 (`bce6eb1`, `10aa7140...`) remains verified and untouched in `ota_1` (`seq=10`). Zero automatic retries, slot switches, flashes, or code edits were performed.
- **Overall C1 device readiness:** **WAIT.**
- **PR #9:** **HELD.**
- **Questions for independent review:**
  1. Should we authorize **one clean retry (`run3`)** of the `PR8-01` Gemini Live smoke test on `362a394` (after verifying clean Wi-Fi/AP connectivity and power-cycling Qubito) to close the `setupComplete` / audio exchange / teardown / Session 2 reuse gates?
  2. Should the observed `64+ s` blocking `ws->Connect()` behavior in `gemini_live_provider.cpp` / `WebSocket` be logged as a separate tracked item (outside PR #9) or inspected before retrying?

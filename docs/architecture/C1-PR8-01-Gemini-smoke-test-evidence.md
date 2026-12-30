# Qubito C1 PR8-01 — Gemini Live Smoke Test Evidence Report (`362a394`, Revision 2)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Firmware Tested:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (`qubito-c1-provider-framework`, `ota_0`, post-merge CI [`#52670874657`](https://github.com/Ele423/StackChan/actions/runs/52670874657), artifact `18207682279`, `stack-chan.bin` SHA-256 `7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065`)  
**Related Records:**
- [`C1-PR8-XiaoZhi-three-build-comparison.md`](C1-PR8-XiaoZhi-three-build-comparison.md) (`7799613`)
- [`review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md`](reviews/review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md) (`3dce223`) / [`review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md`](reviews/review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md) (`c73acc0`)
- Revision 1 (`e7d5a69`) and Claude Review 1 (`81093ee`)

**Revision 2 Status Summary:**
- **PR8-01 Gemini Live Hardware Smoke Test on `362a394`:** **PASS (VERIFIED across `run3` + `run4`; `run1` and `run2` preserved untouched)**
  - `run3` (`307f14d8...60aa`): 3 sessions (`lease=1`, `lease=2`, `lease=3`), **`0 B` PSRAM reallocation on `lease=2` and `lease=3`**, **12 completed voice turns** (`ovf=0, drop=0, retry=0, stall=0, loss=0, sinkf=0`), clean teardowns + `34,651 B` post-idle recovery, **`minimal sram: 11,320 B`** (`+3,512 B` above `b055f40`'s `7,808 B`), zero alignment/OOM/AES/SHA/panic errors.
  - `run4` (`77699445...a76c`): **6 completed voice turns + 2 verified server-side barge-in interruptions (`gen=2` and `gen=5`, `cnd=110`, `barge=2`)**, clean teardown + `34,855 B` post-idle recovery, **`minimal sram: 10,108 B`** (`+2,300 B` above `b055f40`), zero alignment/OOM/AES/SHA/panic errors.
- **Read-Only Connection-Path Audit (`run2` 64 s stall root cause):** Completed (§7). Confirmed pre-existing `78/esp-ml307@v3.7.6` `EspSsl::Connect()` (`cfg.timeout_ms == 0`) disables `esp_tls_conn_new_sync()`'s outer deadline check (`esp_tls.c:598`), tracked separately outside PR #9.
- **PR #9 Readiness:** PR8-01 hardware gate on `362a394` is now **CLOSED**; ready for Claude and ChatGPT sign-off to proceed to the **PR #9 plan** (lazy `external_output_resampler_` + shorter `QubitoAIConfig` scope; zero `sdkconfig` changes).
- **Overall C1 Device Readiness:** **WAIT** (XiaoZhi SRAM parity via PR #9 and post-PR #9 validation remain open; Frozen B2 remains verified and untouched in `ota_1`).

---

## 1. Pre-Switch Safeguards & Exact OTA Verification

Before switching boot selection from `ota_1` (Frozen B2) to `ota_0` (`362a394`), the following read-only verification and write-scope inspection steps were executed (zero flashing, zero NVS writes by `otatool.py`):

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

## 2. Preserved Evidence Inventory (`run1` through `run4`)

All logs are preserved unmodified in the owner's controlled local archive (raw logs not committed to protect network/device privacy):

| Artifact / Log | SHA-256 | Outcome & Summary |
|---|---|---|
| `c1-pr8-01-362a394-gemini-smoke.log` (`run1`) | `c053ac373bd43ecd6342ae9cd6b994d2dbdd7998992928326e456952345037c6` | Pre-switch boot of `362a394` still in XiaoZhi mode (`After board/audio init: 74,327 B`). Encountered transient WAN TLS/timeout errors reaching XiaoZhi cloud before succeeding on attempt 3 and reaching `idle`. |
| `c1-pr8-01-362a394-gemini-smoke-run2.log` (`run2`) | `cb37c485ec1bc8c0c083a65a6016cf2fa917d984dd990dbee5a6241af6385713` | **INCOMPLETE / FAIL (network stall).** `sid=1` LAN timeout after `[ADDBA] state wrong`; `sid=2` minted token after `3,400 ms` LAN TCP connect, **acquired `lease=1` (`PR8-01` succeeded)**, started `gemini_downlink`, then stalled `64+ s` inside `ws->Connect()`. Stopped per safeguard. |
| `c1-pr8-01-362a394-gemini-smoke-run3.log` (`run3`) | `307f14d8718dfdf479319f1cea95edad84d7e04a25c205be99b15001750360aa` | **PASS (all allocation, reuse, audio, teardown, and memory gates; `barge=0`).** 3 sessions (`lease=1, 2, 3`), `0 B` new PSRAM on `lease=2, 3`, 12 turns (`sid=2`: 8, `sid=3`: 4), `ovf=0/retry=0/stall=0/loss=0/sinkf=0`, `min=11,320 B`, post-idle `34,651 B`. |
| `c1-pr8-01-362a394-gemini-smoke-run4-bargein.log` (`run4`) | `7769944567533198008fac6c7147e6f456bea841129c09a2cc8bd0d7c831a76c` | **PASS (focused barge-in verification).** 1 session (`lease=1`), 6 turns, **`barge=2`** (`gen=2` and `gen=5` server interruptions cleanly dropping `110` stale frames), `ovf=0/stall=0/loss=0/sinkf=0`, `min=10,108 B`, post-idle `34,855 B`. |

---

## 3. Earlier Preserved Evidence (`run1` & `run2` — Unchanged from Revision 1)

### 3.1 `run1` — Pre-Switch Boot in XiaoZhi Mode (`c053ac37...37c6`)
- Booted `362a394` (`0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`); `After board/audio init: free sram: 74,327 B minimal sram: 40,324 B`.
- Experienced two transient WAN errors (`mbedtls_ssl_handshake returned -0x0050` at `49.4 s`, `esp-tls: [sock=54] select() timeout` at `69.6 s`), succeeded on attempt 3 (`110.1 s`, `Ota: Running partition: ota_0`), MQTT connect timed out (`120.2 s`), reached `idle` (`free sram: 15,543 B`, `min: 4,464 B`). Zero panics, zero `esp-aes`/`esp-sha` errors.

### 3.2 `run2` — Initial Gemini Smoke Attempt (`cb37c485...5713`)
- Booted `362a394` (`0x20000`, `heap_init: 0x3FCBB190 len 0x2E580`, `After board/audio init: 74,327 B`).
- `sid=1` timed out contacting LAN token issuer (`10 s`, `native=116`) right after `W (12547) wifi:[ADDBA]RX addba response, tid:0, txa_attempts:1, state wrong txa_flags:0x9`, then cleanly returned to `idle` (`stack_live=9,076 B`).
- `sid=2` connected slowly to LAN token issuer (`cost=3400 ms`), minted ephemeral token (`status=200`, `latency_ms=279`), acquired `AudioService route acquired (lease=1, ...)` with **0** alignment/OOM errors, started `gemini_downlink` (`heap_int=24,763 B`, `min=18,936 B`, `largest=10,752 B`), then blocked `64+ s` inside `ws->Connect()` (`34.367 s -> 98.847 s`) while `SystemInfo` ticked cleanly every `10 s` at `22.9–23.8 KB`. Monitor stopped at `~99 s` per safeguard.

---

## 4. Read-Only Connection-Path Inspection & Preflight Evidence (Before `run3`)

Per ChatGPT's independent review of Revision 1, a **read-only** inspection of the exact `WebSocket`, `EspSsl`, `EspTcp`, DNS, and `GeminiLiveProvider` code used by `362a394` (`78/esp-ml307@v3.7.6` + `espressif/esp-idf@v6.1.1` + `firmware/main/ai_service/providers/gemini_live_provider.cpp`) and a Mac LAN/WAN/issuer preflight were completed before authorizing `run3` (zero source edits made).

### 4.1 Exact Timeouts Across Every Stage of `ws->Connect()`

| Stage | Exact Code Location | Configured Timeout | Verified Behavior |
|---|---|---|---|
| **DNS** | `espressif/esp-idf@v6.1.1` `components/esp-tls/esp_tls.c:250` (`getaddrinfo()`); `78/esp-ml307@v3.7.6` `src/esp/esp_tcp.cc:47` (`gethostbyname()`) | **None** | Blocking lwIP DNS retry loop across configured DNS servers; `esp_tls_cfg_t::timeout_ms` does not govern DNS. |
| **TCP connect (WSS)** | `src/esp/esp_ssl.cc:35-38` -> `esp_tls.c:121,430,444` | `cfg.timeout_ms = 0` -> defaults to **`10 s`** (`ESP_TLS_DEFAULT_CONN_TIMEOUT`) | Non-blocking `connect()` + `select()` with `10 s` timeout. |
| **TCP connect (LAN HTTP)** | `src/esp/esp_tcp.cc:55-61` | **None** | Blocking `connect()` without `select()` or `SO_SNDTIMEO`; relies solely on lwIP SYN retry timeout (`~10 s`, `native=116` in `run2` `sid=1`). |
| **TLS handshake** | `src/esp/esp_ssl.cc:35-38` -> `esp_tls.c:308-321,591-605` -> `esp_tls_mbedtls.c:283-317` | Per-op `SO_RCVTIMEO`/`SO_SNDTIMEO` = `10 s`; **outer loop deadline DISABLED (`cfg.timeout_ms == 0`)** | **Root cause of silent `64+ s` hang:** `EspSsl::Connect()` leaves `esp_tls_cfg_t cfg = {}` (`cfg.timeout_ms == 0`). When `SO_RCVTIMEO` fires during `mbedtls_ssl_handshake()`, `EAGAIN` maps to `ESP_TLS_ERR_SSL_WANT_READ`, `esp_mbedtls_handshake()` returns `0` (`esp_tls_mbedtls.c:316`), and `esp_tls_conn_new_sync()` checks `else if (ret == 0 && cfg->timeout_ms > 0)` (`esp_tls.c:598`) — **always false when `cfg.timeout_ms == 0`**. Under dropped handshake packets (no FIN/RST), `esp_tls_conn_new_sync()` spins in `while (1)` indefinitely. |
| **WebSocket upgrade** | `src/web_socket.cc:169-201` | `tcp_->Send()`: per-write `10 s` (`WANT_WRITE` retries); upgrade wait: **`10 s`** (`xEventGroupWaitBits`) | Returns `NetworkError::Timeout()` after `10 s` if HTTP 101 does not arrive. |
| **Gemini `setupComplete`** | `gemini_live_provider.cpp:59,1568-1572` | **`10 s`** (`kSetupWaitTimeoutMs`) | Starts **only after** `ws->Connect()` returns and setup JSON is sent. |

### 4.2 Direct Answers to ChatGPT's 5 Connection-Path Questions
1. **End-to-end deadline enforced across complete sequence?** **No.** DNS is uncovered, and `EspSsl`'s `cfg.timeout_ms == 0` disables `esp_tls_conn_new_sync()`'s outer handshake loop timeout (`esp_tls.c:598`).
2. **Can a stop request interrupt an in-progress `ws->Connect()`?** **No.** `ws` is a stack-local `std::unique_ptr<WebSocket>` (`gemini_live_provider.cpp:1489`) until assigned to `websocket_` after `Connect()` returns (`line 1553`), and `requestSessionStop()` (`lines 1702–1714`) only sets atomics/event bits that do not wake a thread blocked inside `getaddrinfo()`/`select()`/`esp_tls_conn_new_sync()`/`WebSocket::Connect()`.
3. **Does a stalled `ws->Connect()` block cleanup and route release?** **Yes, for the full duration of the stall.** `AcquireExternalAudioRoute` (`lease=1`) and `gemini_downlink` start before `ws->Connect()` (`line 1530`), while `cleanup()` (`lines 1205–1333`) runs only after `ws->Connect()` returns (`line 1537`).
4. **When `ws->Connect()` returns an error, does it log usefully and restore `Idle`?** **Yes.** Lines `1531–1539` wipe `grant` secrets, log `Gemini WebSocket Connect() failed: <err.ToString()>`, emit `"Gemini Live connection failed"`, alert `"TLS/WSS connect failed"`, and execute `cleanup()` (reaping `gemini_downlink`, releasing `lease_id`, restoring `LOW_POWER`, returning `StateMachine` to `Idle`, and clearing `session_running_`).
5. **Tracking:** Pre-existing third-party `EspSsl` + provider gap unrelated to PR #8; tracked separately outside PR #9.

### 4.3 Read-Only Mac Network Preflight (Prior to `run3`)
- **Router gateway:** `0.0%` loss, `8.9 / 10.4 / 12.5 ms` RTT (healthy).
- **WAN + Google TLS (`generativelanguage.googleapis.com:443`):** `dns=32 ms`, `connect=56 ms`, `tls=86 ms`, `total=109 ms` (healthy).
- **Local token issuer (`/healthz`):** Initially timed out because the terminal process was paused (`STAT=T`); after resuming (`kill -CONT`), responded `HTTP 200` in **`2.88 ms`**.
- **Qubito prior to power-cycle:** `20%` loss, `488–3,490 ms` RTT while still sitting in its `run2` state -> resolved by power-cycling Qubito before `run3` (fresh boot associated at `RSSI -37 dBm`, zero `[ADDBA]` warnings, SNTP synced in `3 s`).

---

## 5. `run3` & `run4` Hardware Verification Results (`362a394`)

### 5.1 `run3` — Multi-Session Allocation, Reuse, Voice Exchange & Teardown (`307f14d8...60aa`)
- **Boot & Cold Checkpoint:** `0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`, `heap_init: 0x3FCBB190 len 0x2E580`, `After board/audio init: free sram: 74,327 B minimal sram: 40,324 B` (identical to `run1` and `run2`). Settled idle: `free sram: 31,119–31,151 B`.
- **Session 1 (`sid=1`, `63.6 s -> 71.1 s`, `lease=1`):**
  - Token issuer LAN TCP connect: `430 ms`.
  - **`AudioService route acquired (lease=1, cap=16000Hz/60ms/aec=1, out_native=24000Hz, half_duplex=0)`** — **0** misalignment or OOM errors; one-time PSRAM buffer + AFE allocation (`psram: 8,148,840 -> 7,951,068 B`).
  - WSS handshake: `cost=1720 ms (tcp=1600 handshake=120)`; `setupComplete` received (`66.8 s`) -> `listening`.
  - Received first raw 24 kHz Gemini PCM chunk (`samples=1200`), then remote peer closed TLS (`-0x7200` `MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY`); provider handled `remote_ws_disconnect` cleanly (`speaking -> idle`, `heap_int=31,411 B`, `min=11,508 B`).
- **Session 2 (`sid=2`, `75.1 s -> 194.3 s`, `lease=2`, `8` completed turns):**
  - Token issuer LAN TCP connect: `160 ms`.
  - **`AudioService route acquired (lease=2, ...)`** with **`0 B` new PSRAM allocated** (`psram` before/after acquire: `7,945,960 B -> 7,945,960 B` — direct hardware proof of PR #8's one-time PSRAM buffer retention!).
  - WSS handshake: `cost=1860 ms (tcp=1740 handshake=120)`; `setupComplete` -> `listening` (`78.6 s`).
  - **8 real voice turns over ~2 min** (`up=1,837`, `fail=0`; `dn_rx=186 / sub=753`; `ovf=0, drop=0, retry=0, stall=0, loss=0, sinkf=0, prebuf=8/1to`).
  - Clean user stop (`local_stop=1`, `cause=user_stop`, `listening -> idle`): `heap_int=29,803 B`, **`min=11,320 B`**, `largest=11,776 B`, `stack_live=8,052 B`, `stack_dl=6,024 B`.
- **Session 3 (`sid=3`, `201.1 s -> 266.6 s`, `lease=3`, `4` completed turns):**
  - Token issuer LAN TCP connect: `350 ms`.
  - **`AudioService route acquired (lease=3, ...)`** with **`0 B` new PSRAM allocated** (`psram: 7,945,960 B -> 7,945,960 B`).
  - WSS handshake: `cost=4910 ms (tcp=4840 handshake=70)`; `setupComplete` -> `listening` (`209.6 s`).
  - **4 real voice turns** (`up=906`, `fail=0`; `dn_rx=122 / sub=489`; `ovf=0, drop=0, retry=0, stall=0, loss=0, sinkf=0, prebuf=4/0to`).
  - Clean user stop (`local_stop=1`, `cause=user_stop`, `listening -> idle`): `heap_int=30,411 B`, **`min=11,320 B`**, `largest=11,776 B`, `stack_live=8,084 B`, `stack_dl=6,024 B`.
  - Settled post-idle (`275.857 s`, 9.2 s after `idle`): **`SystemInfo: free sram: 34,651 B minimal sram: 11,320 B`**.
- **Note on `run3` barge-in:** `barge=0` in `run3` telemetry (user's verbal "stop" arrived near end-of-turn and was treated by Gemini as a new turn rather than mid-turn interruption), prompting the focused `run4` barge-in verification below.

### 5.2 `run4` — Focused Mid-Sentence Barge-In Verification (`77699445...a76c`)
- **Boot & Cold Checkpoint:** `0x20000`, `Dec 30 2026 03:29:20`, `ELF e6386b7c2...`, `After board/audio init: free sram: 74,327 B minimal sram: 40,324 B`.
- **Session 1 (`sid=1`, `19.7 s -> 108.3 s`, `lease=1`, `6` turns + `2` barge-ins):**
  - **`AudioService route acquired (lease=1, ...)`** — **0** alignment/OOM errors.
  - `setupComplete` -> `listening` (`23.7 s`).
  - **Barge-in #1 (`61.667 s`):** `State: speaking -> listening`, **`GeminiLive: Gemini server interrupted playback (gen=2)`**, `cnd=44` stale frames cancelled, `barge=1`.
  - **Barge-in #2 (`95.917 s`):** `State: speaking -> listening`, **`GeminiLive: Gemini server interrupted playback (gen=5)`**, `cnd=110` stale frames cancelled, **`barge=2`**.
  - Clean user stop (`108.2 s`, `listening -> idle`): `turns=6`, `barge=2`, `up=1,275 (fail=0, tx_max=439 ms)`, `dn_rx=201 (sub=773, cnd=110, badfmt=0)`, `ovf=0, drop=0, stall=0, loss=0, sinkf=0, prebuf=6/0to`, `heap_int=30,867 B`, **`min=10,108 B`**, `largest=14,848 B`, `psram=7,937,688 B`, `stack_live=8,116 B`, `stack_dl=6,024 B`.
  - Settled post-idle (`117.847 s`, 9.6 s after `idle`): **`SystemInfo: free sram: 34,855 B minimal sram: 10,108 B`**.

---

## 6. Complete `PR8-01` Smoke-Test Acceptance Matrix (`362a394`)

| Acceptance Criterion (Claude & ChatGPT Reviews) | Status | Verified Evidence (`run3` + `run4`) |
|---|---|---|
| **Exact `362a394` binary verified in `ota_0` (B2 intact in `ota_1`)** | **PASS** | Pre-switch dual-slot SHA-256 readbacks (`ota_0=7cef0e5e...`, `ota_1=10aa7140...`) + boot banners (`Dec 30 2026 03:29:20`, `ELF e6386b7c2...`) |
| **Cold `After board/audio init` recorded** | **PASS** | `74,327 B` (`min=40,324 B`) across all 4 boots (`run1`–`run4`) |
| **`PR8-01` aligned PSRAM route acquire (`lease=1`, zero alignment/OOM errors)** | **PASS** | `0` `"Rejected misaligned"` and `0` `"Failed to allocate PSRAM"` across `run2`, `run3`, `run4` |
| **Multi-session route reacquisition (`lease=2`, `lease=3`) with `0 B` new PSRAM allocation** | **PASS** | `run3`: `psram` `7,945,960 B -> 7,945,960 B` (`0 B` delta) on both `lease=2` and `lease=3` |
| **`setupComplete` -> `listening` (green light) & real voice exchange (`>= 2–3` turns)** | **PASS** | `18` completed turns total (`run3`: `8` + `4`; `run4`: `6`), `ovf=0/drop=0/stall=0/loss=0/sinkf=0` |
| **Live barge-in (`barge >= 1`)** | **PASS** | `run4`: **`barge=2`** (`gen=2` and `gen=5`, `cnd=110` cancelled cleanly) |
| **Clean session teardown, route release & idle recovery** | **PASS** | All 4 active sessions (`run3` `sid=1,2,3` + `run4` `sid=1`) returned cleanly to `idle`; post-idle `free sram`: `34,651 B` (`run3`), `34,855 B` (`run4`) |
| **Internal heap `min >= 7.8 KB` (`b055f40` baseline)** | **PASS** | **`11,320 B`** (`run3`, `+3,512 B` vs. `b055f40`) and **`10,108 B`** (`run4`, `+2,300 B` vs. `b055f40`) |
| **PSRAM & task stack high-water marks recorded** | **PASS** | PSRAM `7.63–7.96 MB` free (`largest 7.47–7.86 MB`); `stack_live` `8,020–8,116 B` / `12,288 B`; `stack_dl` `6,024–6,200 B` / `8,192 B` |
| **Zero panics, aborts, `esp-aes` / `esp-sha` errors** | **PASS** | `0` across all 4 runs |

---

## 7. Readiness & Next Step

- **`PR8-01` (`heap_caps_aligned_alloc`) Gemini Live Hardware Gate on `362a394`:** **CLOSED / PASS.**
- **Separate Tracked Item (Outside PR #9):** `EspSsl::Connect()` `cfg.timeout_ms == 0` disabling `esp_tls_conn_new_sync()`'s outer handshake loop deadline (`esp_tls.c:598`) + cancellable connect with DNS coverage.
- **Next Authorized Step Pending Independent Review:** Draft and review the narrowly scoped **PR #9 plan** (`PR9-01` lazy `external_output_resampler_` + `PR9-02` shorter `QubitoAIConfig` scope in `start_xiaozhi_app()`; zero `sdkconfig` changes).
- **Overall C1 Device Readiness:** **WAIT** (Frozen B2 remains preserved untouched in `ota_1`; no firmware edits, PRs, flashes, or slot switches made by this report).

# C1 PR8-01 Gemini smoke test (run1/run2 on `362a394`) — Claude Review 1

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed evidence:** [`C1-PR8-01-Gemini-smoke-test-evidence.md`](../C1-PR8-01-Gemini-smoke-test-evidence.md) (commit `e7d5a69`)  
**Firmware:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (`ota_0`)  
**Review type:** Read-only review of the evidence document, checked against:
- `gemini_live_provider.cpp` at `362a394`;
- the pinned `78/esp-ml307` component (`39638f2a`: `WebSocket::Connect`, `EspSsl::Connect`);
- ESP-IDF's `esp-tls` sources. I read v6.0; the build uses v6.1.1, which I expect to match on these defaults.

I did not see the raw logs.  
**Disposition:** **Accept the evidence and the FAIL / INCOMPLETE result.**
- **Run one clean retry (run3) on `362a394`** after the network checks in §4. Let a stalled connect run to about 120 s rather than stopping at 64 s.
- **Track the connect-timeout behavior as a separate item**, not inside PR #9. It does not need to be fixed before run3.
- **PR #9 stays held** until run3 passes.
- **C1 device readiness: WAIT.**

---

## 1. Verdict

The report is careful and stops at the right point. The pre-switch checks are thorough: both slot hashes were verified, and the `otadata` change was exactly 5 bytes. The facts separate cleanly:
- **PR8-01's own risk did not appear.** The external route was acquired on `sid=2` with no "Rejected misaligned" or out-of-memory lines. The PSRAM buffers are allocated once per boot, so this one acquisition exercised the allocation path that PR8-01 changed, and it returned a usable block. That is real, if single, evidence that the alignment fix works on hardware.
- **The failure came after the route, at the network step.** The stall happened in `ws->Connect()`, which PR #8 did not touch.
- **The network was degraded throughout:**
  - run1: WAN TLS and `select()` timeouts, then an MQTT timeout;
  - run2: a 10 s LAN timeout on `sid=1`, right after a Wi-Fi `[ADDBA] state wrong` warning, then a 3.4 s LAN connect on `sid=2`.

  This happened at good signal strength (−42 / −45 dBm), which points to the access point or the LAN rather than the radio link.

So the smoke test is incomplete, not failed on PR8-01's account. The gates it never reached (`setupComplete`, audio exchange, barge-in, teardown, reuse in a second session) are still open.

## 2. What the code says about the 64 s `ws->Connect()` stall

My reading of the pinned code:
- **`WebSocket::Connect` runs four steps in order:**
  1. DNS lookup;
  2. TCP connect;
  3. TLS handshake, via `EspSsl::Connect` → `esp_tls_conn_new_sync` with a default `esp_tls_cfg_t`;
  4. the WebSocket upgrade, which waits up to 10 s.
- **Each step has its own limit, but there is no overall deadline.**
  - With `timeout_ms` left at 0, `esp-tls` applies a 10 s default (`ESP_TLS_DEFAULT_CONN_TIMEOUT`) to the TCP connect, and as `SO_RCVTIMEO`/`SO_SNDTIMEO` on each socket read and write during the handshake.
  - The DNS lookup (`getaddrinfo`) is not covered by those limits. It follows lwIP's own retry timers across the configured DNS servers.
  - So the steps can add up to roughly a minute or more before an error comes back, without any single call blocking forever. For example: slow DNS, plus a slow TCP connect, plus a handshake whose reads each arrive just inside 10 s.
- **Nothing logs while these steps are in progress.** `esp-tls` and `EspSsl` log only on failure, and the WebSocket logs only on success or failure. So 64 s of silence does not prove the call would never return. run1 shows these timeouts do fire and log: `select() timeout`, `TLS handshake failed`.
- **The session cannot be cancelled during `Connect()`.** The `gemini_live` task is inside a blocking call, so a touch or stop request cannot take effect until it returns. That is my inference, worth confirming on run3 if it stalls again: a stop during a long stall may hit the lifecycle wait limit and end in the existing fail-closed "Audio stuck — please restart Qubito" path.

**Conclusion:** most likely, the 64 s stall is several bounded network steps adding up on a degraded network, not an unbounded hang. Either way, it is a real robustness gap: there is no overall connect deadline and no way to cancel. It predates PR #8. It is worth fixing, but it does not block a retry on a healthy network.

## 3. Connect timeout: track separately

**Recommendation: log it as its own item, a later PR outside PR #9.** Reasons:
- PR #9 is about XiaoZhi internal memory. Mixing in network code would make both results harder to read.
- A real fix touches the pinned third-party `esp-ml307` transport, or replaces the blocking connect with a non-blocking one that has an overall deadline and a stop flag. That is more than a one-line change and needs its own review and hardware test.
- run3 doesn't need it. On a healthy network, `Connect()` normally finishes in about 1–2 s, and the library logs `WebSocket handshake done, cost=… tcp=… handshake=…`.

**Scope for that later item:**
- An overall deadline for `ws->Connect()` (about 15–20 s) that also covers DNS.
- Letting a user stop cancel a pending connect.
- One log line per connect attempt with the phase it ended in: DNS, TCP, TLS or WebSocket.
- A clear user alert ("Network slow — try again") instead of staying in `connecting`.

## 4. run3: yes, one clean retry, with entry checks

**Before booting Qubito:**
1. Confirm the LAN is healthy. Restart the access point if other devices also saw slowness. Check the Mac token issuer answers quickly from another device. Keep Qubito where it was.
2. Power-cycle Qubito, and leave `ota_0` and the Gemini provider setting as they are. That needs no flash and no slot change.

**Stop rules during run3:**
- **If `sid=1` shows a LAN timeout, or the token-issuer connect takes more than ~2 s:** stop. The network still isn't healthy, so fix that first rather than spend the retry.
- **If `ws->Connect()` stalls again:** leave it for about 120 s before stopping. Waiting carries no device risk, and it shows whether the call returns with an error, and which one. That is useful evidence for the connect-timeout item.

**run3 pass criteria (unchanged from the PR #8 reviews, plus the gates run2 didn't reach):**
- the route is acquired, with no "Rejected misaligned" or "Failed to allocate PSRAM external audio route buffers" lines;
- `setupComplete`, then the green light, then 2–3 turns plus one barge-in;
- a clean teardown with the route released;
- **a second session in the same boot** reacquires the route as lease 2, with no new allocation;
- internal `min` no lower than 7.8 KB;
- zero panics and zero `esp-aes`/`esp-sha` errors;
- the log captured through the return to idle.

**If run3 passes:** PR8-01 is verified on hardware, and PR #9 can proceed. **If run3 fails again at the network step on a confirmed-healthy LAN:** move the connect-timeout item ahead of PR #9, and investigate DNS and TLS timing with that item's phase logging.

## 5. Small notes on the report

- run1 and run2 both show `After board/audio init` = 74,327 B, against 74,439 B on the earlier XiaoZhi cold boot. These boots had a different NVS provider state, Gemini or after a switch, so a 112 B difference doesn't contradict the "deterministic checkpoint" point in my three-build review. It does mean PR #9 measurements should compare boots with the same provider setting.
- The evidence shows Gemini mode at `heap_int` 24,763 B with `min` 18,936 B before the WSS step. That is comfortable, so memory is not a factor in this stall.

## 6. Status

- **Evidence:** accepted. The run is FAIL / INCOMPLETE, and the cause is upstream of PR8-01.
- **PR8-01:** route acquisition observed once with no alignment error. The full Gemini smoke test is NOT VERIFIED.
- **run3:** recommended, once, after the network checks.
- **Connect timeout:** tracked separately.
- **PR #9:** held until run3 passes.
- **C1 device readiness:** WAIT. Frozen B2 stays untouched in `ota_1`.

**Evidence boundary:** This is a read-only review of a published evidence document and of source code. It does not establish CoreS3 runtime behavior or authorize any device operation, slot change, flash or NVS change. run3 and its timing are Ele's decision.

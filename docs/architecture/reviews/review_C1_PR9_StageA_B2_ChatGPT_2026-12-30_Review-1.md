# ChatGPT Review 1 — C1 PR #9 Stage A Frozen B2 Fallback Diagnostics

**Date:** 2026-12-30  
**Reviewed report:** [C1 PR #9 Stage A — Frozen B2 Fallback Diagnostics](../C1-PR9-StageA-B2-Fallback-Diagnostics.md) at commit `d424ff3` (report blob SHA `27e7f9ce97f2b938853a14b49f0ec1759808d176`)  
**Reviewed target:** PR #9 merge `9ccda2461f960e65ca3f5300d6962a010603c300`; post-merge CI `#52840740417`; artifact `18277533603`  
**Fallback under test:** Frozen B2 `bce6eb1`, `ota_1` at `0x510000`, image SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`

## 1. Executive disposition

**ACCEPT THE DIAGNOSTIC REPORT WITH TWO TECHNICAL QUALIFICATIONS.**

The report provides a coherent, source-linked explanation for both Stage A4 failures and correctly separates the two failure mechanisms:

1. `Ota::CheckVersion()` activation can stall in the TLS connection path because the `esp_tls_cfg_t::timeout_ms` passed by `EspSsl::Connect()` is zero, disabling the ESP-IDF v6.1.1 outer handshake-loop deadline. The 30-second HTTP response-header wait is a distinct timeout.
2. `EspUdp::Connect()` cannot create its receive task when the internal heap cannot satisfy the contiguous 3,072-byte stack allocation requested by plain `xTaskCreate()`. The plain API's internal-memory allocation behavior is not changed merely by enabling the C1 external-memory task-creation configuration.

The report's provenance, device-operation boundaries, and separation of facts from hypotheses are appropriate. It also correctly keeps PR #9 Stage B unauthorized and overall C1 device readiness at WAIT.

The two qualifications are:

- The `EspUdp` evidence establishes the requested stack size and internal-memory allocation path, and strongly supports the contiguous-block explanation. It does not capture the allocator's exact largest-free-block value at the instant of each failed task creation. Phrase the 3,072-byte threshold as the stack request requirement, not a complete admission threshold that excludes allocator metadata, TCB allocation, or concurrent allocations.
- The TLS finding establishes the missing outer handshake deadline in the identified code path. It does not, by itself, prove that every DNS, TCP, HTTP, or cancellation phase is unbounded in the same way. PR #10 must analyze and bound those phases separately.

These qualifications do not change the report's core conclusions.

## 2. Issue 1 — `Ota::CheckVersion()` / `EspSsl::Connect()`

I agree with the report's separation of the 30-second HTTP header timeout from the later TLS handshake stall.

The source path described in §3 is internally consistent: `Ota::SetupHttp()` does not override the HTTP client's 30-second default; `HttpClient::GetStatusCode()` times out waiting for response headers; the activation retry then starts another connection; and `EspSsl::Connect()` passes a zero-initialized TLS configuration with `timeout_ms == 0`.

The ESP-IDF v6.1.1 loop condition cited in the report means that a zero timeout disables that particular outer handshake deadline. A socket read timeout returning WANT_READ does not necessarily terminate the outer synchronous handshake loop. This is consistent with the observed long stall, although the captured log alone cannot prove what the remote peer or network did during every unobserved interval.

### PR #10 requirements

Keep PR #10 separate from PR #9 and require it to cover the complete connection lifecycle, not just assign a nonzero `cfg.timeout_ms`:

1. Define an explicit end-to-end deadline for the connection attempt and ensure the TLS handshake cannot retry indefinitely.
2. Audit DNS resolution separately. A TLS handshake deadline applied after hostname resolution does not bound a blocking resolver call that occurs before it.
3. Audit TCP connect and socket read/write waits, including how their local timeouts interact with the overall deadline.
4. Keep the HTTP response-header timeout distinct from DNS, TCP, and TLS deadlines. The existing 30-second header timeout should remain intentional and documented or be changed through a separately justified policy.
5. Define cancellation and teardown behavior. A synchronous connect must not leave a stopped provider or activation task waiting indefinitely; document how the underlying socket/TLS operation is interrupted or bounded.
6. Add deterministic tests for a silent TLS peer, a peer that accepts TCP but stalls the handshake, delayed/failing DNS where the resolver can be controlled, TCP refusal/timeout, delayed HTTP headers, and cancellation during connect.
7. Verify both actual consumers named in the project plan: OTA HTTP activation and Gemini Live WebSocket connection. A fix in a shared implementation is not sufficient evidence unless both paths are shown to use it and their timeout behavior is tested.

Do not describe PR #10 as fixing DNS or cancellation unless those paths are independently addressed and validated.

## 3. Issue 2 — `EspUdp` receive-task allocation

I agree with the report's key distinction: `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y` does not automatically make a plain `xTaskCreate()` allocate its stack from PSRAM. The reported ESP-IDF v6.1.1 `portFREERTOS_HEAP_CAPS` path uses internal, 8-bit-capable memory, while explicit capability-based task APIs are a different allocation path.

The comparison is persuasive:

- Frozen B2 post-AFE largest-block observations include 2,944 B and 2,816 B, below the requested 3,072-byte task stack.
- Another identical B2 run observed 3,456 B and subsequently established the XiaoZhi UDP channel.
- Stage A4 Run 1's five attempts all failed with `native=12`.
- Retry 1 never reached the UDP task creation point, so it neither confirms nor refutes the UDP finding.

This is strong evidence of a pre-existing internal-SRAM fragmentation/headroom cliff shared by B2 and C1, not evidence of a PR #9 regression.

### Qualification on the allocation threshold

The requested 3,072-byte stack is a contiguous allocation requirement, but task creation also requires a TCB and allocator overhead. A largest-free-block reading of exactly 3,072 bytes should not be treated as a safe pass threshold. Moreover, the report's largest-block measurements are at the post-AFE checkpoint, not at the exact failed `xTaskCreate()` call. Future instrumentation should record:

- largest free internal 8-bit-capable block immediately before task creation;
- total free internal 8-bit-capable heap;
- task stack request and allocation capabilities;
- task-creation return code;
- whether TCB allocation or stack allocation failed, if the platform can distinguish them;
- stack high-water mark after successful task creation.

### Separate XiaoZhi headroom PR

Keep this work independent from PR #9 and PR #10. Evaluate alternatives rather than presupposing that PSRAM is automatically safe:

- Reduce the 3,072-byte stack only if representative worst-case stack high-water measurements, margin, and stress testing justify it.
- Evaluate an explicit PSRAM-backed task stack using the ESP-IDF capability-based task-creation/deletion APIs, with correct TCB placement, alignment, task ownership, and teardown/reaping semantics.
- Preserve sufficient internal-memory headroom for Wi-Fi, LwIP, TLS, MQTT, and other latency-sensitive system tasks.
- Add targeted telemetry at the actual task-creation boundary.
- Treat `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` as a separate, broader experiment. Do not bundle it into the first targeted fix without evidence that it is necessary.

The PR must include CoreS3 runtime validation; host mocks alone cannot establish ESP-IDF task-stack placement or real internal-heap behavior.

## 4. Frozen B2 fallback gate before PR #9 Stage B

The report demonstrates **image integrity and bootability**, but not a fully operational XiaoZhi voice fallback. These must remain separate claims.

| Gate | Evidence | Disposition |
|---|---|---|
| Frozen B2 image integrity | Readback SHA matches archived B2 image | PASS |
| OTA metadata selects `ota_1` | CRC-valid metadata, `max(seq)=12` | PASS |
| Actual Frozen B2 boot | Booted from `0x510000`, expected B2 identity | PASS |
| Preserved settings / Wi-Fi | Wi-Fi connected; saved configuration retained | PASS |
| XiaoZhi voice fallback | One run failed 5/5; retry blocked before voice test | NOT ESTABLISHED |
| Full operational rollback | Not demonstrated | NOT VERIFIED |

### Recommendation

**I do not require another B2 voice retry as a prerequisite to considering the PR #9 inactive-slot write.** The existing tests have already exposed the relevant limitations, and the report provides strong source-level explanations. A further B2 retry is optional diagnostic work, not a necessary condition for measuring the already-merged PR #9 image.

However, Stage B must be described accurately: it is a controlled engineering deployment with a **verified bootable B2 image**, not a fully proven operational XiaoZhi rollback. The owner must explicitly accept that distinction before authorizing the write.

Before any Stage B write:

1. Reconfirm artifact `18277533603` belongs to the exact merged commit `9ccda246...` and verify the ZIP and extracted binary hashes.
2. Confirm the device is currently running from `ota_1`, and re-read/hash the B2 image if the state or elapsed time makes the earlier evidence stale.
3. Confirm the manual USB recovery procedure and the exact `ota_1` selection/verification steps remain available.
4. Write only the inactive `ota_0` image at the verified offset and exact image length. No NVS, bootloader, partition-table, assets, or `ota_1` writes.
5. Treat writing `ota_0` and selecting/booting `ota_0` as separate authorization gates. This review authorizes neither operation.
6. If the PR #9 image is later activated and fails, rollback is not complete until the device is rebooted and the B2 boot identity from `ota_1` is confirmed. Record the known XiaoZhi limitation in the rollback outcome.

The Stage B write should not be conflated with approval of C1 device readiness. C1 remains WAIT until the PR #9-specific hardware acceptance matrix is completed.

## 5. Recommended sequencing

Keep the three scopes isolated:

### First — PR #9 hardware measurement

After the owner separately authorizes the inactive-slot write and, later, activation, measure the merged PR #9 image without adding timeout or UDP memory changes. Record the firmware hash and active partition in every log.

The report's central purpose is to preserve a clean comparison. Do not modify the baseline while measuring PR #9's runtime heap and resampler behavior.

### Second — PR #10 connection-timeout hardening

After the PR #9 measurement is complete, implement and validate the shared `EspSsl` / HTTP / WebSocket connection-lifecycle fix. It should address the TLS deadline and separately specified DNS, TCP, HTTP-header, and cancellation behavior. This is a shared networking reliability change, not a PR #9 memory fix.

### Third — dedicated XiaoZhi internal-SRAM headroom PR

After the PR #9 memory measurement, implement the targeted `EspUdp` receive-task memory fix as a separate change. Prefer the narrowest solution supported by stack telemetry and target testing. If PSRAM task stacks are selected, use explicit capability APIs and prove correct task deletion/reaping and internal TCB placement on CoreS3.

Only after these independent changes are validated should a broader Wi-Fi/LwIP PSRAM allocation policy be considered.

## 6. Evidence and governance

- The two defects are pre-existing upstream limitations shared by Frozen B2 and C1; they are not established PR #9 regressions.
- The Stage A4 failures mean the B2 fallback is **bootable but not proven fully operational for XiaoZhi voice**.
- The report correctly marks Stage B unauthorized and C1 readiness WAIT.
- No source, firmware, OTA, NVS, or device changes are authorized by this review.

## 7. Final disposition

**Diagnostic report: ACCEPTED WITH THE TWO QUALIFICATIONS IN §§1–3.**

**Frozen B2 fallback:** Image integrity and bootability PASS; XiaoZhi voice operation NOT ESTABLISHED. This is a known recovery limitation that must be disclosed, not hidden or misclassified.

**PR #9 Stage B:** May be considered for a separate, explicit owner authorization as a controlled inactive-slot engineering deployment after the pre-write checks above. This review does not authorize the write, OTA selection change, reboot, or hardware testing.

**PR #10:** Separate connection-timeout hardening after PR #9 measurement, with DNS, TCP, TLS, HTTP-header, and cancellation behavior treated as distinct concerns.

**XiaoZhi memory PR:** Separate targeted internal-SRAM headroom work after PR #9 measurement; no assumption that PSRAM placement or a global Wi-Fi/LwIP allocation setting is automatically safe.

**Overall C1 device readiness: WAIT.**

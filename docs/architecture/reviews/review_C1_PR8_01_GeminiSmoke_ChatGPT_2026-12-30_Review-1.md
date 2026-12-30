# ChatGPT Independent Review — C1 PR8-01 Gemini Live Smoke-Test Evidence (Revision 2)

**Review date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed report:** [C1-PR8-01-Gemini-smoke-test-evidence.md](../C1-PR8-01-Gemini-smoke-test-evidence.md), Revision 2  
**Reviewed report commit:** `3b8a44ebaae43233ccde81a4a718552f2a5ec273`  
**Reviewed report blob:** `de0df5abf7db20dbdb3d003b17eb47ad88bc1c26`  
**Firmware under test:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`  
**Review scope:** Evidence quality, acceptance-gate closure, interpretation of the connection-path audit, and authorization boundary for the next planning step. This is a read-only review; it does not modify firmware, trigger CI, change OTA state, or authorize device operations.

## 1. Executive disposition

- **PR8-01 Gemini Live hardware smoke-test gate: APPROVED CLOSED / PASS.**
- **PR #9 planning: APPROVED TO DRAFT**, limited to PR9-01 (lazy `external_output_resampler_`) and PR9-02 (shorter `QubitoAIConfig` lifetime), with zero `sdkconfig` changes.
- **Overall C1 device readiness: WAIT.** Closing this focused PR8-01 gate is not a declaration that the full C1 exit criteria are met.
- **Connection-path timeout/cancellation defect: separate tracked work item**, not a PR #9 scope expansion.

Revision 2 supplies the missing positive hardware evidence. The exact post-merge PR #8 firmware was exercised on CoreS3 through multiple Gemini sessions, real voice turns, route reuse, two verified server-side interruptions, teardown, and idle recovery. The report also preserves the earlier stalled attempt and gives a source-level explanation for it. The remaining qualifications below concern scope and wording, not a blocker to closing PR8-01.

## 2. Evidence identity and preservation

The report identifies the tested firmware as merge commit `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`, installed in `ota_0`, with post-merge CI run `#52670874657` and artifact `18207682279`. It records the firmware binary SHA-256 as `7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065`.

The report also records full readback hashes for both OTA slots:
- `ota_0`: exact match to the reported PR #8 artifact binary.
- `ota_1`: exact match to the archived Frozen B2 binary.

The before/after `otadata` comparison and inspection of `switch_ota_partition` support the report's narrow claim that the slot-selection operation touched only the intended `otadata` fields, not firmware or NVS. The four run logs are retained locally with individual SHA-256 digests; retaining raw device/network logs outside the public repository is a sensible privacy boundary.

**Qualification:** this review accepts the report's recorded hashes and provenance as its evidence inputs; I have not independently recomputed the binary or local-log hashes from the owner's archive. The report is appropriately explicit about the evidence identifiers, and no broader claim of independent artifact reproduction should be inferred.

## 3. Hardware acceptance findings

### 3.1 Aligned PSRAM route allocation and reuse — PASS

The report records successful external audio route acquisition with no alignment or PSRAM OOM errors. The strongest evidence is not merely that the first lease succeeded: on `run3`, leases 2 and 3 each show no additional PSRAM allocation, with the reported free-PSRAM value unchanged across acquisition.

This directly exercises the intended one-time allocation and retained-buffer reuse behavior on the target. It closes the specific PR8-01 aligned-allocation hardware question for the tested firmware and device conditions.

### 3.2 Gemini Live setup and real voice exchange — PASS

Across `run3` and `run4`, the report records 18 completed voice turns:
- `run3`: 8 turns in session 2 and 4 turns in session 3.
- `run4`: 6 turns in one focused session.

The sessions reached `setupComplete` and `listening`, and the reported audio pipeline counters show zero overflow, drop, retry, stall, loss, or sink-failure events in the successful runs. This is sufficient to close the focused smoke-test criterion; it is not a long-duration endurance or broad environmental reliability qualification.

### 3.3 Server-side interruption / stale-frame cancellation — PASS

The focused `run4` evidence records two server interruptions, for generations 2 and 5, with 110 stale frames cancelled in aggregate and the state returning from `speaking` to `listening`. This is meaningful target evidence for the barge-in path and is stronger than relying on the `run3` verbal-stop observation, which the report correctly does not count as a barge-in.

The evidence supports the narrow conclusion that the two observed server-side interruptions were handled cleanly. It does not establish every possible interruption race or stress condition.

### 3.4 Teardown, route reuse, and idle recovery — PASS

The report records clean returns to `idle` for the successful sessions and post-idle free internal SRAM of 34,651 B and 34,855 B. Together with the lease reuse observations, this is adequate evidence for the smoke-test teardown/reacquisition gate.

### 3.5 Internal SRAM and task-stack telemetry — PASS for this gate

The reported minimum internal SRAM values are 11,320 B in `run3` and 10,108 B in `run4`, both above the report's 7,808 B comparison baseline / 7.8 KB acceptance threshold. The report also records live and downlink task stack high-water values, plus PSRAM availability.

These observations support passing the stated PR8-01 smoke-test memory gate. They do not establish a general memory margin under all network, audio, or long-running workloads, nor do they close the separate XiaoZhi parity objective.

### 3.6 Panic, AES/SHA, and allocation-error checks — PASS

The report records zero panics/aborts, zero AES/SHA errors, and zero alignment/OOM errors in the relevant successful runs. This is a valid bounded observation for the preserved test logs, not a claim that these failures are impossible.

## 4. The stalled run2 and connection-path audit

The report does the right thing by preserving `run2` as an incomplete failed attempt rather than omitting it. The later successful runs demonstrate that the PR8-01 route allocation itself can work; the stall occurred after route acquisition, inside `ws->Connect()`.

The read-only source audit identifies a concrete weakness: `EspSsl::Connect()` leaves `esp_tls_cfg_t::timeout_ms` at zero, while the ESP-IDF v6.1.1 outer handshake-loop deadline is only checked when `timeout_ms > 0`. The report further notes that DNS is not covered by the TLS timeout, and that the provider cannot publish the stack-local WebSocket object or complete normal cleanup while the synchronous connect call remains blocked.

This is a credible source-level explanation consistent with the observed long stall. It is appropriate to track separately from PR #9. In particular:
- Do not treat the 10-second per-operation socket timeouts as an end-to-end connection deadline.
- Do not claim that the current stop request can cancel a connect that has not returned.
- Keep DNS resolution, TCP connect, TLS handshake, WebSocket upgrade, and Gemini setup as distinct stages in any future remediation and test plan.
- A future fix should have an explicit overall deadline and a bounded cancellation/cleanup design; simply changing one timeout value should not be assumed to solve DNS or every blocking stage.

This issue does **not** invalidate the successful PR8-01 allocation, voice, barge-in, and teardown evidence in `run3`/`run4`. It remains a separate robustness defect and must not silently disappear from the project risk register.

## 5. PR #9 plan sign-off

I approve drafting PR #9 with the following narrow scope.

### PR9-01 — Lazy `external_output_resampler_`

The resampler should be initialized/allocated only when the external output route actually needs sample-rate conversion, rather than imposing its memory cost on the XiaoZhi path when unused.

The plan should explicitly preserve:
- the required CoreS3 external-output sample-rate conversion behavior;
- route lease ownership and release ordering;
- generation identity, cancellation, and stale-frame handling;
- serialization of initialization, use, and destruction against route release;
- safe behavior on allocation or initialization failure.

The test plan should cover no allocation when conversion is unused, first-use initialization, repeated reuse, allocation failure, and concurrency/teardown interactions. The plan should also state how the actual internal-heap savings will be measured; lexical scope or a source-level claim alone is not proof of runtime savings.

### PR9-02 — Shorter `QubitoAIConfig` lifetime

The plan may extract the provider-selection/configuration values needed by the long-lived application and end the temporary `QubitoAIConfig` object's lifetime before the subsequent long-lived initialization path.

The plan must preserve provider selection, the existing NVS `config_v2` schema and semantics, error handling, and fallback behavior. Avoid broadening this into an unrelated configuration-loader refactor. Measure the actual heap effect at a clearly defined checkpoint rather than assuming that a shorter lexical scope necessarily releases the relevant allocations.

### Explicit non-goals

For this PR, keep **zero `sdkconfig` changes** and do not fold in:
- Wi-Fi/LwIP allocation policy changes;
- TLS or DNS timeout/cancellation changes;
- task-stack or task-priority changes;
- broad audio-pipeline redesign;
- unrelated provider or configuration refactors.

The connection-path issue from §4 should be tracked independently. Any proposed change to these boundaries requires a separately reviewed plan.

## 6. Required PR #9 evidence and follow-up gates

The plan should require evidence sufficient to distinguish static reasoning from measured runtime behavior:

1. Exact base commit, changed-file list, and confirmation that the PR stays within the approved scope.
2. Host tests and exact-head ESP-IDF/CoreS3 CI, with artifact identity recorded.
3. Before/after internal heap and largest-free-block measurements at the same named checkpoints, including the pre-init checkpoint used in the three-build comparison.
4. Evidence that the resampler is not allocated on the path where it is unused, and that first use/reuse/failure/teardown behave as designed.
5. Evidence of the configuration object's lifetime change and its measured effect, without changing provider selection or NVS behavior.
6. Post-PR #9 CoreS3 XiaoZhi regression validation, including actual voice exchange and comparison against Frozen B2 and the `362a394` baseline under documented conditions.
7. Gemini Live regression validation on the same post-PR #9 firmware, including multiple sessions, route reuse, interruption, teardown, and memory/stack telemetry.

Passing CI alone is not a hardware pass. Passing the focused Gemini test on `362a394` does not pre-approve the post-PR #9 firmware. C1 readiness must remain WAIT until the required post-PR #9 device gates and any other C1 exit criteria are satisfied.

## 7. Final disposition

**PR8-01 hardware smoke-test gate: APPROVED CLOSED / PASS** for firmware `362a394` on the tested CoreS3 device, based on the preserved `run3` and `run4` evidence.

**PR #9: APPROVED TO DRAFT** with only:
- PR9-01: lazy `external_output_resampler_`;
- PR9-02: shorter `QubitoAIConfig` lifetime;
- zero `sdkconfig` changes.

**Overall C1 device readiness: WAIT.** This review does not authorize implementation, merge, firmware flashing, OTA slot changes, or any further device operation. Those require their own explicit approval after the PR #9 plan has been independently reviewed.

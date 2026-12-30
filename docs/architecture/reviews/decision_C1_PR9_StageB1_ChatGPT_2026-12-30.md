# C1 PR #9 — Stage B1 Authorization Recommendation

**Date:** 2026-12-30  
**Scope:** Decision recommendation only; no device operation is performed or authorized by publishing this document.

## Recommendation

**Recommend Option 1: authorize Stage B1 only**, as a bounded preparation step for the post-merge PR #9 firmware.

Do not run the optional 60-second Frozen B2 voice baseline first (Option 2), and do not draft PR #10 as a C1 prerequisite (Option 3).

This recommendation follows the C1 scope-freeze principle: finish the provider-integration objective using the merged PR #9 candidate and bounded acceptance evidence. Do not expand C1 into a general repair program for upstream XiaoZhi networking and memory behavior.

## Basis

The post-merge PR #9 artifact is recorded as:

- GitHub Actions artifact: `18277533603`
- Firmware SHA-256: `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`
- Firmware size: `0x3b3130` bytes
- Merged source commit: `9ccda2461f960e65ca3f5300d6962a010603c300`
- Post-merge CI run: `#52840740417` (PASS)

The existing Frozen B2 recovery image in `ota_1` has the recorded SHA-256:

`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`

Stage A established that Frozen B2 boots from `ota_1` and its image integrity is verified. However, XiaoZhi voice recovery was **not established**: the initial Stage A4 run had five voice-attempt failures with `native=12`, and the one controlled retry stopped during the cloud OTA check. The separate diagnostics attribute the observed UDP allocation and TLS timeout behavior to upstream paths shared with B2, subject to the qualifications in the Stage A review.

A further B2 voice attempt is not required before the inactive-slot preparation step. A host `curl` check cannot establish that the device's ESP-IDF TLS path will succeed, so Option 2 adds little decision value and would reopen a device test that is not necessary to write and verify the inactive slot.

The TLS and UDP findings should remain documented as platform-maintenance issues. They do not automatically become new C1 PRs or prerequisites. Revisit them only if bounded C1 acceptance evidence demonstrates that one blocks the C1 objective or represents a C1 regression.

## Proposed Stage B1 boundary

If the owner separately authorizes Stage B1, the authorized operation should be limited to:

1. Complete all pre-write checks against the current device identity, partition table, active slot, target slot, artifact size, and artifact SHA-256.
2. Write exactly `0x3b3130` bytes from artifact `18277533603` to inactive `ota_0`, beginning at `0x20000`.
3. Perform exact-length readback of both OTA slots.
4. Verify:
   - `ota_0` readback equals `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`.
   - `ota_1` readback still equals `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`.
   - `ota_1` remains the active boot slot; boot-selection metadata is unchanged.
5. Preserve the complete operation log and readback evidence, with secrets redacted from any public report.

### Mandatory stop conditions

Stop without attempting a workaround if any pre-write check is inconsistent, the active slot is not confirmed as `ota_1`, the target partition or artifact length differs from the values above, a write/readback operation fails, either image hash does not match, or boot-selection metadata changes unexpectedly.

## Explicitly outside Stage B1

Stage B1 does **not** authorize:

- modifying `otadata`, changing the active slot, or selecting `ota_0`;
- rebooting or booting the PR #9 candidate;
- running PR #9 Gemini Live, XiaoZhi, or other hardware tests;
- modifying NVS, settings, assets, or any other partition;
- source changes, new PRs, merges, or workflow changes;
- PR #10 networking work or an upstream UDP/memory repair.

Stage B2/B3 (slot switch, reboot/boot, and PR #9 hardware acceptance tests) require a separate explicit owner decision after Stage B1 readback has been reviewed. This document is a recommendation and decision record; it is not itself that authorization.

## Why not Option 3 / PR #10 first?

The Stage A TLS diagnosis is a legitimate platform robustness issue, but it is broader than the PR #9 provider-integration change. Drafting PR #10 now would restart the expanding-PR cycle that the C1 scope freeze is intended to stop.

Track end-to-end connection lifecycle hardening (DNS, TCP, TLS, HTTP response/header wait, cancellation and teardown) in a separate platform-maintenance backlog. Do not make it a C1 prerequisite unless a specific C1 acceptance test proves it is blocking the C1 deliverable.

Likewise, track the XiaoZhi UDP internal-SRAM allocation issue separately. Do not infer that the whole platform must be repaired before C1 can be closed.

## After Stage B1

If and only if Stage B1 completes with both exact readbacks and unchanged B2 boot selection:

1. Review the logs, hashes, partition addresses, lengths, and boot-selection evidence.
2. Make a separate decision on Stage B2/B3.
3. If separately authorized, perform only the bounded PR #9 hardware acceptance tests.
4. Publish one C1 closure report recording the exact firmware identity, acceptance results, known limitations, and remaining platform-maintenance items.

The C1 stopping rule remains:

- A demonstrated C1-specific regression may justify one narrowly scoped corrective change, supported by evidence and separately approved.
- An unrelated upstream defect is documented and moved to platform maintenance.
- No additional C1 PR is opened merely because another platform improvement is possible.

**Disposition:** Option 1 recommended — Stage B1 only, with all Stage B2/B3 actions held for separate authorization. Overall C1 device readiness remains **WAIT** until the bounded device acceptance criteria are met.

# ChatGPT Review — PR #9 Stage B1 / Stage B2 / Revised Stage B3 Gemini Live Validation

**Date:** 2026-12-31  
**Reviewed report commit:** `e0b8e441790699007546a938c8d6679dac2cc4c4`  
**Report:** [`docs/architecture/C1-PR9-StageB2-B3-Gemini-Validation-Report.md`](../C1-PR9-StageB2-B3-Gemini-Validation-Report.md)  
**Candidate:** PR #9 merged commit `9ccda2461f960e65ca3f5300d6962a010603c300`  
**Review type:** Independent evidence and acceptance-boundary review. This review does not execute or authorize device operations.

---

## 1. Executive disposition

**Stage B1: ACCEPTED. Stage B2: ACCEPTED. Gemini G1 and G2: ACCEPTED WITH THE DOCUMENTED EVIDENCE BOUNDARY. G3: NOT YET ACCEPTED AS A COMPLETE PASS UNDER THE FROZEN REVISION 3 CRITERION.**

The report is unusually transparent and provides strong evidence that PR #9 boots and operates in Gemini Live mode while Frozen B2 remains intact in `ota_1`. The recorded results demonstrate the three-lease/PSRAM-reuse behavior in one run and successful barge-in in a second run. However, the report combines those two runs to declare G3 PASS, while the frozen Revision 3 acceptance row states the three consecutive leases and the minimum turn/barge-in requirements together as one G3 criterion. The report itself acknowledges that the three-lease run had `barge=0` and the separate barge-in run had only one lease.

I therefore recommend publishing this review and retaining the report as valid evidence, but **not yet declaring final Gemini-only C1 closure** until the G3 aggregation question is explicitly resolved.

No firmware, repository source, device, partition, `otadata`, or NVS changes are made or authorized by this review.

## 2. Findings accepted

### 2.1 Stage B1 — PASS

The report records:
- Exact PR #9 image written to inactive `ota_0` and verified by readback.
- Frozen B2 image in `ota_1` unchanged and hash-verified.
- `otadata` unchanged during Stage B1.
- No reset or boot during the inactive-slot write/readback operation.

The evidence is consistent with the Stage B1 scope and its preservation requirements.

### 2.2 Stage B2 — PASS

The report records:
- Two separate off-device recovery locations with hash-verified Frozen B2 and pre-switch `otadata` copies.
- NVS `config_v2` verified in Direct Cloud AI / Google Gemini mode without publishing credentials or secret values.
- Host-built `otadata` image with the specified sequence/CRC patch, expected SHA-256, and exact five-byte difference.
- Direct `esptool --after no-reset` write/readback, ending with `Staying in bootloader.`; the first PR #9 boot was then deliberately monitored and logged.
- The expected PR #9 boot identity from `ota_0`, positive Gemini-mode OTA-bypass messages, and no `Ota: Current version` line.

This satisfies the Stage B2 evidence described in the report. The report also preserves the important limitation that automatic bootloader rollback is not active for the `UNDEFINED` otadata state; recovery remains a separately verified USB procedure.

### 2.3 G1 — Gemini cold-boot SRAM PASS

The report records three independent Gemini cold boots at `75,035 B` after board/audio initialization, each above the frozen Gemini threshold of `74,327 B`. The measurements are presented per boot rather than averaged. This supports the Gemini G1 result.

### 2.4 G2 — ACCEPTED WITH THE EXPLICIT 16 kHz HARDWARE LIMITATION

The report records active runtime logging and zero unexpected lazy-resampler open/failure lines during the tested native 24 kHz Gemini sessions.

It correctly does **not** claim that CoreS3 hardware exercised the 16 kHz external-PCM path. The 16 kHz lazy-open, reuse, fail-closed recovery, and cancellation-reset claims remain supported by host tests, sanitizers, and source review only. This boundary must remain in any closure statement.

### 2.5 B2 recovery image integrity — PASS

The report records read-only `ota_1` readbacks after both Gemini runs, each matching the Frozen B2 SHA-256:

`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`

This is strong evidence that the protected XiaoZhi fallback/recovery image survived the reported Gemini campaign. It is an integrity check, not proof that XiaoZhi voice operation on PR #9 is qualified.

## 3. G3 acceptance question — substantive qualification

Revision 3 §4.2 defines G3 with these combined requirements:
- Three consecutive route leases (`lease=1, 2, 3`).
- Zero net PSRAM reallocation on leases 2 and 3.
- At least six completed voice turns.
- At least one successful barge-in.
- The specified pipeline, SRAM, idle, and teardown checks.

The validation report provides two distinct runs:

| Run | Consecutive leases | Completed turns | Successful barge-in | What it demonstrates |
|---|---:|---:|---:|---|
| Run 1 | 3 | 13 | 0 | Three-lease reuse and resource behavior; barge-in criterion not met |
| Run 2 | 1 | 6 | 2 | Turn and barge-in behavior; three-lease criterion not exercised |

Both runs have useful positive evidence, and the report correctly discloses the split rather than hiding it. But neither run, considered independently, satisfies the complete G3 row. Adding the turns across runs gives 19, but that does not establish that the barge-in behavior and the three-lease reuse behavior coexist in the same qualifying run.

**Disposition:** G3 has demonstrated its component behaviors, but the complete frozen acceptance criterion is **not conclusively demonstrated** by the reported run structure.

This is an acceptance interpretation issue, not evidence of a firmware defect. Do not reopen implementation or create another PR on this basis.

### Recommended resolution

Choose one of these two bounded resolutions before declaring G3 PASS:

1. **Independent interpretation:** Ask Claude and the owner to explicitly agree that Revision 3 permits the lease/reuse criterion and the turn/barge-in criterion to be satisfied across separate cold-boot runs of the same exact firmware, with all other per-run resource and stability gates passing. Record that interpretation in the closure decision; or
2. **Direct combined demonstration:** If the frozen criterion is interpreted as requiring one run to meet all G3 requirements together, authorize one narrowly scoped Gemini-only run on the unchanged `9ccda24` image: three consecutive leases, at least six completed turns, at least one successful barge-in, and all existing G3 resource/pipeline/teardown thresholds. No source or firmware changes.

I prefer the second option if the owner wants the least ambiguous evidence. It should be one bounded attempt, not an open-ended test campaign. If the owner and Claude agree that cross-run aggregation was intended, no additional device run is necessary.

## 4. XiaoZhi scope remains held

The report correctly states that:
- NVS remained in Gemini Live mode.
- No XiaoZhi-mode boot was performed.
- No Layer 2 firmware-download-host block was deployed or proven.
- G4/G5 XiaoZhi validation was not executed.

Therefore, no XiaoZhi hardware qualification is claimed for PR #9. Frozen B2 remains the protected recovery image and XiaoZhi fallback. A future XiaoZhi campaign requires a separate decision and the complete mandatory Layer 2 protection evidence; this Gemini review does not authorize it.

## 5. C1 closure recommendation

The evidence supports the following current disposition:

| Area | Review disposition |
|---|---|
| Stage B1 | PASS |
| Stage B2 | PASS |
| Gemini G1 | PASS |
| Gemini G2 | PASS, with 16 kHz path explicitly host-only |
| Gemini G3 | Component behaviors demonstrated; complete gate pending acceptance interpretation or one combined run |
| Final Frozen B2 `ota_1` integrity | PASS |
| XiaoZhi G1 / G4 / G5 | NOT EXECUTED / HELD |
| Final Gemini-only C1 closure | HOLD pending G3 disposition |

Once G3 is resolved, the owner may close C1 with a **Gemini-only qualification on PR #9 (`9ccda24`)**, explicitly retaining XiaoZhi as untested/held and Frozen B2 as the protected fallback. No automatic PR #10 or PR #11 should follow from this result; upstream TLS and XiaoZhi memory-headroom work remain separate platform-maintenance decisions.

---

**Final recommendation:** Accept the report as a faithful and valuable hardware evidence record. Do not yet promote its G3 summary to an unconditional PASS or publish final C1 Gemini-only closure until the cross-run acceptance interpretation is explicitly agreed or one combined G3 run is completed.
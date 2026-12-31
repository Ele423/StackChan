# C1 PR #9 — Final Consistency Review of Stage B2 / B3 Procedure

**Review date:** 2026-12-30  
**Reviewed revision:** 2592efa  
**Reviewed document:** docs/architecture/C1-PR9-StageB2-B3-Final-Procedure.md  
**Scope:** Documentation consistency review only. No source, firmware, workflow, device, NVS, partition, or OTA operation was performed or authorized.

## 1. Overall disposition

**Disposition: ACCEPT WITH THREE DOCUMENTATION CORRECTIONS REQUIRED BEFORE STAGE B3.**

The consolidated procedure is materially improved and provides a sufficiently specific basis for Ele to consider a **separate Stage B2-only authorization**. Its Stage B2 Gemini Live preconditions, NVS guard, otadata record and readback assertions, boot identity checks, and stop boundary are internally coherent as written.

This review does **not** authorize Stage B2 or Stage B3. Stage B2 still requires Ele's explicit authorization. Stage B3 remains unauthorized and should not begin until the three corrections in §2 are incorporated and reviewed.

No firmware change, new PR, or C1 development cycle is recommended to address these findings. They are procedure/documentation corrections.

## 2. Required corrections before Stage B3

### Finding 1 — XiaoZhi OTA download protection must be mandatory, not optional

**Location:** §2.3, Layer 2.

The procedure currently describes the router/DNS block of the firmware-download host as optional. That is inconsistent with the stated safety objective of protecting Frozen B2 in ota_1 while PR #9 runs from ota_0.

The host-side OTA API preflight is only a point-in-time observation. It cannot guarantee that the response will remain unchanged between preflight and the device's subsequent OTA request. The immutable B2 backup and G5 readback are recovery/detection controls; neither prevents the device from starting an update.

**Required wording/behavior before any XiaoZhi-mode test:**
- Make the firmware-download-host block mandatory.
- Demonstrate that the block prevents the firmware download from reaching esp_ota_begin(), while preserving any required access to the OTA API endpoint.
- Verify the actual firmware URL/host used by the response and prove the blocked path fails before flash erase/write begins.
- Do not treat the host preflight, G5 readback, or a power interruption as substitutes. Power-pulling remains prohibited.

This finding does **not** block the proposed Stage B2 Gemini Live boot, provided the pre-switch NVS check passes and the boot log confirms the expected Gemini Live OTA-check bypass. It does block XiaoZhi testing until corrected and proven.

### Finding 2 — G3 Gemini Live turn target must be restored to six

**Location:** §4.2, G3.

The current procedure requires at least three completed voice turns and one successful barge-in. The agreed final-campaign target was **at least six completed voice turns and at least one successful barge-in**.

Restore the six-turn minimum. Retain the existing three consecutive route leases, zero net PSRAM reallocation on leases 2 and 3, pipeline counter requirements, teardown/idle heap requirements, minimum internal SRAM threshold, and panic/AES/SHA error checks.

Update the exit matrix only if needed to ensure G3 PASS unambiguously means the six-turn criterion was met.

### Finding 3 — G4 must explicitly bound network-blocked boots separately from voice attempts

**Location:** §4.2, G4 and §4.3, exit outcome 3.

The current text classifies an OTA-check stall over 60 seconds as an upstream issue and says to stop immediately. That is safe, but it does not fully preserve the previously agreed finite retry/classification rule.

Make the following distinction explicit:
- A network-blocked boot (including the upstream cloud OTA-check/TLS stall) is **not a voice attempt** and is neither a voice pass nor a voice failure.
- Permit at most **three network-blocked boots per XiaoZhi G4 run**. If that cap is reached without completing the required settled voice testing, classify G4 as **INCOMPLETE** and stop; do not continue retrying.
- Separately retain the voice target: two successful settled runs, each with at least two completed turns, within no more than three voice attempts and no more than one memory-blocked attempt.
- A memory-blocked attempt (EspUdp receive-task failure, native=12) counts as a voice attempt. Network-blocked boots do not.

Align the exit matrix so that a G4 network-INCOMPLETE outcome leads to the already stated Gemini-only closure decision, not to an unbounded retry campaign.

## 3. Additional clarifications recommended

These are wording/operational-clarity improvements, not reasons to reopen firmware work.

### 3.1 Clarify chmod 444 is not true immutability

**Location:** §§2.3 and 3.1 / §5.

The read-only permission is a useful precaution, but chmod 444 alone does not make a file immutable. Describe the recovery image and pre-switch otadata as protected, independently hash-verified off-device copies. Retain chmod 444 as an additional guard, not as proof of immutability. Keep at least one separately stored recovery copy and verify its exact size and SHA-256 immediately before use.

### 3.2 State G1 is evaluated independently for each required mode

**Location:** §4.2, G1 and §4.3.

The procedure asks for both Gemini and XiaoZhi cold-boot readings. State explicitly that each required mode's measurement is evaluated against the thresholds independently; do not average the two readings or use one mode's result to mask the other's result. Preserve the predetermined middle band of 74,328–74,439 B and the no-memory-improvement disclosure.

### 3.3 Preserve the G2 hardware evidence boundary

The current G2 explanation correctly distinguishes hardware evidence from host-only tests: no compiled CoreS3 provider supplies the 16 kHz external PCM stimulus, so the hardware run cannot prove lazy 16 kHz open/reuse/reset behavior. Keep the explicit disclosure. Zero hardware open lines only establishes non-allocation on the tested XiaoZhi and native-24-kHz Gemini paths; it is not proof of the 16 kHz lazy-open feature.

## 4. Consistency checks that passed

The following portions are internally consistent with the agreed campaign constraints, based on the reviewed revision:

- **NVS guard:** read-only inspection of qubito_ai/config_v2, requiring active_service=1 (DirectCloudAI) and provider=1 (Google Gemini) before changing otadata. A mismatch stops Stage B2 before the write.
- **otadata selection:** proposed Sector 1 seq=13, ESP_OTA_IMG_UNDEFINED, CRC 0x0d952722, with the stated raw 32-byte record, predicted 8,192-byte hash, and exact five-byte difference. The live readback assertions correctly make the predicted hash and record fields acceptance conditions rather than assumptions.
- **Rollback honesty:** the procedure correctly states that the deployed rollback configuration does not provide automatic crash-triggered rollback for the proposed UNDEFINED record. Recovery is manual and is not complete until the exact otadata and B2 image readbacks plus a cold boot from ota_1 are verified.
- **Stage B2 boundary:** the procedure explicitly stops after PR #9 Gemini Live boot verification. Stage B3 requires separate authorization.
- **G1 thresholds:** the full-pass threshold, predetermined middle band, and fail threshold are mutually exclusive and correctly ordered. Keep the middle band as acceptable qualification without claiming XiaoZhi memory improvement.
- **G2 instrumentation:** the host-only 16 kHz evidence boundary is explicit. The hardware expectation of no external-PCM lazy-resampler open on the tested 24 kHz Gemini/XiaoZhi paths is distinct from proving the 16 kHz feature.
- **G3 resource criteria:** the minimal sram >= 9,500 B threshold and the remaining resource/pipeline checks are measurable. Restore the agreed six-turn count as noted above.
- **G5 protection:** mandatory readback of ota_1 after every XiaoZhi boot is correct and essential. A mismatch correctly stops testing and requires verified recovery before any later result can be relied upon.
- **Fallback hierarchy:** PR #9 (9ccda24) remains the final candidate; Frozen B2 (bce6eb1) remains the protected XiaoZhi recovery/fallback image; PR #8 (362a394) remains Gemini-only comparison/fallback reference, not the XiaoZhi fallback.
- **Exit policy:** no automatic PR #10/#11 and no open-ended C1 campaign. Platform TLS and UDP/internal-SRAM defects remain separate maintenance items unless bounded evidence demonstrates a C1-specific regression.

## 5. Stage B2-only decision boundary

The reviewed procedure is sufficiently specific for Ele to consider authorizing **Stage B2 ONLY**, subject to the following scope:

1. Perform the prescribed read-only NVS precheck and stop before any otadata write if the exact Gemini Live configuration is not confirmed.
2. Verify the protected B2 and pre-switch otadata recovery artifacts and their hashes.
3. Perform only the specified otadata switch to ota_0, then verify the complete readback against the predicted hash, exact five-byte diff, both sector records/CRCs, and selected sequence.
4. Cold-boot and verify the exact PR #9 image identity, partition offset, Gemini Live initialization, active runtime logs, and OTA-check bypass.
5. **Stop immediately after Stage B2 verification.**

Stage B2 authorization must not be interpreted as authorization to run Gemini voice acceptance tests, switch NVS to XiaoZhi, conduct G3/G4/G5 testing, modify firmware, or perform any further OTA/partition operation. Stage B3 requires a separate explicit owner authorization after the corrections above are published and reviewed.

## 6. Final recommendation

**Stage B2: eligible for separate, explicit owner authorization only.**  
**Stage B3: HOLD pending the three required documentation corrections and final review.**

This review records no device action and grants no device authorization. No firmware or PR changes are requested.

# ChatGPT Review — C1 PR #9 Stage B2/B3 Final Procedure Revision 2

**Review date:** 2026-12-31  
**Reviewed commit:** `c88e9fc97d63f39d05a4976e89e43edaddba9b4a` (`main`)  
**Base for revision:** `e430855`  
**Procedure:** [C1-PR9-StageB2-B3-Final-Procedure.md](../C1-PR9-StageB2-B3-Final-Procedure.md)  
**Review scope:** Documentation consistency and operational safety. No firmware, scripts, workflows, builds, tests, or device operations were performed.

## Disposition

**ACCEPT WITH TWO FINAL CLARIFICATIONS; Stage B2/B3 remain separately unauthorized.**

Revision 2 resolves the previously identified documentation gaps. The Stage B2 no-reset argument is now explicit, the XiaoZhi firmware-download-host protection is mandatory, G3 and G4 retry/acceptance criteria are corrected, G1 is evaluated independently per mode, recovery copies are protected off-device, and G4 stability failures map to Stop and investigate.

Two details should be tightened before treating the procedure as fully frozen.

## What Revision 2 gets right

1. **Stage B2 no-reset slot switch:** The exact command includes `--esptool-args after=no-reset`; the document requires confirmation that `--after no-reset` reaches esptool and that the switch operation leaves the device in the bootloader. The monitored PR #9 cold boot is a separate deliberate operation.
2. **OTA protection:** XiaoZhi boots are gated on a mandatory firmware-download-host block. The document expressly prohibits proving the block by allowing the device to attempt an update, correctly protecting Frozen B2 in `ota_1`.
3. **G3 Gemini acceptance:** At least six completed turns and one successful barge-in are required, alongside the existing pipeline, memory, and teardown criteria.
4. **G4 bounded retries:** The three-network-blocked-boot cap is separate from the three voice-attempt budget and the one permitted memory-blocked attempt. Reaching the network cap produces `network-INCOMPLETE` and stops.
5. **Recovery artifacts:** Frozen B2 and pre-switch `otadata` copies must be independently stored off-device and hash-verified. The document correctly says `chmod 444` is not an immutability guarantee.
6. **G1:** Gemini and XiaoZhi measurements are evaluated independently, with no cross-mode averaging or compensation.
7. **G4 stability exit:** Panic/reboot, AES/SHA errors, low SRAM, and failed idle-memory recovery map explicitly to Outcome 4, Stop and investigate.
8. **Preserved boundaries:** G2 retains the host-only 16 kHz evidence limitation; G5 retains read-only B2 `ota_1` hash verification after every XiaoZhi boot and at campaign end; the `seq=13`/UNDEFINED/CRC/hash/diff assertions, rollback disclosure, Stage B2 stop boundary, fallback hierarchy, and separate authorization requirements remain present.

## Required clarification 1 — G4 low-SRAM trigger must cover every attempt

In §4.2 G4, the stability failure currently reads:

> Internal SRAM minimum below `1,000 B` (`minimal sram < 1,000 B`) during a successful run.

This leaves an avoidable ambiguity for an unsuccessful, interrupted, or memory-blocked attempt that nevertheless records a minimum below 1,000 B. Such a reading should not escape the stability stop merely because the run did not complete successfully.

**Recommended replacement:**

> Internal SRAM minimum below `1,000 B` during any XiaoZhi test attempt, regardless of whether the attempt completes successfully.

Keep the existing idle-memory recovery condition and immediate Stop and investigate disposition. This clarification does not change the numeric threshold; it makes its scope unambiguous.

## Required clarification 2 — demonstrate both enforcement and the pre-erase control-flow boundary

Section 2.3 currently permits the OTA download-host block proof through source/control-flow analysis **and/or** host-side response/network evidence.

Those evidence types establish different parts of the safety argument:

- Source/control-flow analysis establishes that failure to open the firmware GET request exits before `esp_ota_begin()`.
- Host/network evidence establishes that the intended download host is actually blocked while the OTA API remains reachable as intended.

Source analysis alone does not prove that the router/firewall rule is active on the CoreS3's actual network path. A host-only DNS or connectivity test may also fail to establish that the device's traffic is covered.

**Recommended requirement:** require both parts, without involving the device in an update attempt:

1. Verify the router/firewall rule applies to the CoreS3's actual network path and blocks the inspected firmware-download host, while preserving access to `api.tenclass.net` as intended. Use router/firewall configuration and host-side network evidence; do not initiate a device update request.
2. Independently inspect the deployed `Ota::Upgrade()` control flow and establish that failure to resolve/connect/open the firmware GET request exits before `esp_ota_begin()` and before any OTA partition erase/write.

Do not use a CoreS3 update attempt as a proof method. G5 remains a separate read-only integrity check after each XiaoZhi boot; it cannot substitute for preventive OTA protection.

## Authorization and evidence boundary

This is a documentation review only. It does not authorize:
- Stage B2 `otadata` modification or slot switching;
- any reboot or monitored PR #9 boot;
- Stage B3 Gemini or XiaoZhi hardware tests;
- firmware writes, OTA activity, NVS edits, or changes to source, scripts, or workflows.

Stage B2 requires separate explicit owner authorization. Stage B3 requires its own separate explicit owner authorization. **Overall C1 device readiness remains WAIT** until the applicable gates are deliberately authorized and completed.

## Final recommendation

Make only the two wording clarifications above, without reopening the procedure or changing its technical scope. Then freeze the document for owner decision. No further broad documentation cycle is warranted unless a concrete contradiction or safety defect is found.

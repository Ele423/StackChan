# ChatGPT Review — C1 PR #9 Stage B2/B3 Final Procedure Revision 3

**Review date:** 2026-12-31  
**Reviewed commit:** `01de5476be5837994a4b7e63677e7db10b0769bb` (`main`)  
**Base:** `dccf411b49fdb6e8cc0315add859814e64768694`  
**Procedure:** [C1-PR9-StageB2-B3-Final-Procedure.md](../C1-PR9-StageB2-B3-Final-Procedure.md)  
**Review scope:** Read-only documentation and safety consistency review. No source, firmware, scripts, workflows, builds, tests, or device operations were performed.

## Disposition

**ACCEPT WITH ONE NON-BLOCKING EDITORIAL CLARIFICATION.** Revision 3 resolves the two outstanding Revision 2 review findings and preserves the major safety boundaries. The procedure is coherent enough to present for a separate owner decision, but publication is not authorization to execute it.

## Revision 3 changes verified

The GitHub comparison from `dccf411` to `01de547` contains one commit and exactly the two expected documentation files:
- `docs/architecture/C1-PR9-StageB2-B3-Final-Procedure.md`: 23 additions, 19 deletions.
- `docs/architecture/reviews/README.md`: 2 additions, 2 deletions.

The revised procedure includes:

1. **Stage B2 no-reset safety:** It no longer relies on the ineffective `otatool.py --esptool-args after=no-reset` invocation. Instead, it specifies a host-built `otadata` image, exact expected SHA-256 and five-byte diff, a direct `esptool --after no-reset write-flash` operation, readback checks, and a separate monitored first boot.
2. **G4 SRAM trigger:** The `1,000 B` minimum-SRAM stop condition now applies to any XiaoZhi test attempt, whether or not it completes successfully.
3. **OTA protection:** Both proof components are required before any XiaoZhi boot: router/firewall configuration plus host-side network evidence covering the CoreS3's actual network path, and source/control-flow analysis showing the firmware GET failure exits before `esp_ota_begin()`. The procedure prohibits using a device update attempt as proof.
4. **Additional OTA path:** The `self.upgrade_firmware` MCP route is identified, and console/device MCP calls are prohibited during G4.
5. **Unblockable download-host case:** Missing `firmware.url` or a download host identical to `api.tenclass.net` is an explicit stop condition.
6. **Prior gates retained:** G1 remains independently evaluated by operating mode; G2 retains its host-only 16 kHz evidence boundary and lazy-resampler semantics; G3 requires at least six completed turns and one successful barge-in; G4 has separate network-blocked-boot and voice-attempt limits; G5 requires read-only B2 `ota_1` hash verification after every XiaoZhi boot and at campaign end.
7. **Recovery and authorization:** Off-device hash-verified recovery copies, rollback disclosure, exact `otadata` assertions, Stage B2's stop boundary, fallback hierarchy, and separate owner authorization for Stage B2 and Stage B3 remain explicit.

## One non-blocking editorial clarification

In §3, Step 3, the explanation for skipping `otatool.py` says ESP-IDF v6.1.1 does not pass the argument through, followed by two alternatives in parentheses:

> (either argparse rejects `switch_ota_partition` or `OtatoolTarget.__init__` silently passes `esptool_args` into `recovery_bootloader_offset`)

These are different failure mechanisms. The procedure has correctly removed the unsafe command, so this uncertainty does not undermine the replacement procedure. For a durable engineering record, however, identify the exact behavior established by the source audit, or describe the conclusion without listing unverified alternatives. The review index already states the specific silent-drop behavior; align the procedure's explanation with the verified finding.

This is an editorial precision request, not a request to revisit the command design or perform another investigation.

## Safety and authorization boundary

The document correctly states that it authorizes zero device operations. In particular:
- No Stage B2 `otadata` write, slot switch, reset, or PR #9 boot is authorized by this review.
- No Stage B3 Gemini or XiaoZhi hardware testing is authorized.
- The mandatory XiaoZhi OTA block must be proven through network/configuration and source evidence, never through an attempted device update.
- G5 is a read-only integrity check and does not replace preventive OTA protection.
- Recovery writes and boot confirmation remain controlled recovery operations, not implied permissions.

**Stage B2 and Stage B3 each still require separate explicit owner authorization. Overall C1 device readiness remains WAIT pending the authorized hardware gates.**

## Recommendation

Accept Revision 3 as the consolidated procedure for owner decision. If desired, make only the small explanatory wording adjustment above; do not reopen the technical scope or start another documentation cycle absent a concrete defect. No device operation is recommended or authorized by this review.

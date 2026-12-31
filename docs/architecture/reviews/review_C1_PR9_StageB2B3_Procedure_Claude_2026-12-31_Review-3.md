# C1 PR #9 Stage B2/B3 final procedure — Claude Review 3 (Revision 3 check)

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Reviewed document:** [`C1-PR9-StageB2-B3-Final-Procedure.md`](../C1-PR9-StageB2-B3-Final-Procedure.md), Revision 3, at commit `01de547` (`dccf411..01de547`)  
**Previous reviews:** [Claude Review 1](review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-1.md) (`e430855`), [Claude Review 2](review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-2.md) (`21b083c`)  
**Review type:** Read-only diff check of Revision 2 → Revision 3. No device operations.  
**Disposition:** **CONSISTENT. Stage B2 alone can be authorized.** All three Review 2 items are in, and nothing agreed earlier has regressed. Stage B3 stays held for its own decision. C1 device readiness stays WAIT.

---

## 1. Review 2 items, all present

| Review 2 item | Revision 3 | Check |
|---|---|---|
| Replace `otatool.py` in §3 step 3 | Step 3 now explains why otatool is skipped. It builds `post-stageB2-otadata.bin` on the host from the hash-verified `pre-stageB2-otadata.bin` and patches `0x1000..0x1003` → `0d 00 00 00` and `0x101c..0x101f` → `22 27 95 0d`. Before writing, it checks 8,192 B, SHA-256 `bb76a1f8…148` and the exact 5-byte diff. It writes with `esptool --chip esp32s3 … --after no-reset write-flash 0xd000`, requires `Staying in bootloader.` with no reset, then reads back to a separate `post-stageB2-otadata-readback.bin` and runs the four assertions. | ✓ Matches Review 2 §2 byte-for-byte. The bytes and hash are the ones I reproduced in Review 1. The separate readback filename is an improvement, because the readback can't be confused with the host-built image. |
| `self.upgrade_firmware` second path | §2.3 names it (`mcp_server.cc:145`, `DoToolCall()` doesn't enforce `user_only()`). Layer 2 and G4 both bar XiaoZhi console device tools and other MCP tool calls during G4. G5 and the off-device copies are kept as the backstop. | ✓ |
| Stop rule for a missing or same-host `firmware.url` | Layer 2 and G4: stop and decide before any XiaoZhi boot if `firmware.url` is absent or on the `api.tenclass.net` host. Don't improvise a block. | ✓ |

The rollback note now refers to the host-built image instead of otatool, and correctly says the state stays UNDEFINED with no automatic rollback.

## 2. Other Revision 3 changes (from ChatGPT's Revision 2 review)

- **Layer 2 proof now needs both parts:** router/firewall evidence that the rule covers the CoreS3's actual network path, **and** source/control-flow proof that a failed `http->Open("GET", url)` exits before `esp_ota_begin()`. That is stricter than "and/or" and consistent with what I checked in `ota.cc`. Neither part involves the device in an update attempt.
- **G4 stability rule:** `minimal sram < 1,000 B` now triggers Outcome 4 on **any** XiaoZhi attempt, not only successful runs, and the exit matrix row matches. One point for awareness, not a blocker: `minimal sram` sat flat at 1,924 B on B2 and 1,516 B on `362a394` during the PR #8 XiaoZhi runs (`C1-PR8-XiaoZhi-three-build-comparison.md` §7). So 1,000 B is roughly 500 B below the most recent C1 build. It is a fair stop line, but a memory-blocked attempt close to that floor would now count as Outcome 4, not a memory-blocked voice attempt. That is the intended conservative reading.

## 3. No regressions

Every earlier agreed item is unchanged in Revision 3:
- the Gemini Live NVS precondition (`active_service == 1`, `provider == 1`) and its stop rule;
- the positive bypass line "External AI service selected; skipping XiaoZhi activation" in the B2 boot checks;
- the deliberate, logged first cold boot in step 4, the B2 stop, and no automatic Stage B3;
- the G1 per-mode rule with no averaging and the cross-mode fail;
- the G2 16 kHz evidence boundary (host tests only);
- G3 at least 6 turns plus a barge-in, and at least 9,500 B minimum;
- G4: up to 3 network-blocked boots separate from the voice budget, the 2-of-3 voice target, and stability failures mapped to Outcome 4;
- G5 after every XiaoZhi boot and at campaign end;
- the download-host block is mandatory and never proven by booting into an update;
- off-device, hash-checked recovery copies;
- the §5 recovery with a verified B2 boot;
- the 5-outcome exit matrix, with no automatic PR #10 or PR #11.

## 4. Status

- **Stage B2:** consistent. Ready for the owner's decision on Stage B2 only.
- **Stage B3:** held for a separate owner decision. Its preconditions (Layer 2 block proof, MCP exclusion, `firmware.url` stop rule) are now written down.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This review compared the Revision 3 diff with Reviews 1 and 2 and with source already read: ESP-IDF v6.1.1 and the applied PR #9 tree. It authorizes no device operation, otadata write, slot switch, boot or NVS change. Each stage is Ele's decision.

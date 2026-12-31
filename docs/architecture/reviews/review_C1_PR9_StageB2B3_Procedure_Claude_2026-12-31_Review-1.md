# C1 PR #9 Stage B2/B3 final procedure — Claude Review 1 (consistency check)

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Reviewed document:** [`C1-PR9-StageB2-B3-Final-Procedure.md`](../C1-PR9-StageB2-B3-Final-Procedure.md) at commit `2592efa`  
**Review type:** Read-only consistency check. No device operations.  
**Disposition:** **CONSISTENT on every recomputed value.** There is **one fix to make before Stage B2** (§2) and **four text gaps to close before Stage B3** (§3). With fix 1 in place, Stage B2 alone (slot switch plus verified boot) can be authorized. Stage B3 stays held, and C1 device readiness stays WAIT.

---

## 1. Checked and correct

**otadata values.** I rebuilt both 8,192 B otadata images independently:
- Sector 0: `seq=12`, `VALID`, CRC `0xb5294047`.
- Sector 1: `seq=11`, or `seq=13` after the switch, with state `UNDEFINED`.
- The rest is padded with `0xff`.
- The CRC is `binascii.crc32(le32(seq), 0xFFFFFFFF)`, which reproduces the live CRCs for seq 10, 11 and 12.

| Item | Procedure | Recomputed |
|---|---|---|
| Pre-switch SHA-256 | `41848809…aca` | `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` ✓ |
| Post-switch SHA-256 | `bb76a1f8…148` | `bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148` ✓ |
| Diff | 5 bytes at `0x1000`, `0x101c..0x101f` | identical ✓ |
| Sector 1 record | `0d000000 ff×20 ffffffff 2227950d` | identical ✓ |
| `seq=13` CRC | `0x0d952722` | `0x0d952722` ✓ |

**otatool behaviour** (ESP-IDF v6.1.1, `components/app_update/otatool.py:150-210`). `switch_ota_partition --slot 0` behaves as follows:
- It takes Sector 0 (`seq=12`) as its base.
- It computes `seq=13` for `ota_0`.
- It writes only `ota_seq` at offset 0 and the CRC at offset 28 of Sector 1.
- It leaves `ota_state` unchanged. Sector 1's state is `0xffffffff` (UNDEFINED) today, so the result is what the procedure expects. The procedure's phrase "writes `ota_state = ESP_OTA_IMG_UNDEFINED`" is slightly inaccurate, but the outcome is the same, and so is the rollback conclusion in §2.2. Automatic rollback is not armed, and recovery is the USB procedure in §5.

**Gemini-mode bypass.** `Application::HandleNetworkConnectedEvent()` returns early when `external_service_mode_` is true (`application.cc:294` in the applied PR #9 tree) and logs "External AI service selected; skipping XiaoZhi activation". So `Ota::CheckVersion()` and the auto-upgrade path can't run in Gemini mode. Layer 1 of §2.3 holds, as long as the §2.1 NVS check passes.

**Earlier agreed points that are present:**
- the G1 middle band qualifies without claiming any XiaoZhi memory gain (outcome 2);
- the G2 violation maps to outcome 4, and a G5 mismatch to outcome 5;
- Frozen B2 is the XiaoZhi fallback, and `362a394` is a Gemini-only reference;
- G5 readback after every XiaoZhi boot;
- a network-blocked G4 leads to outcome 3, with no automatic PR #10 or PR #11;
- the recovery procedure restores the exact pre-switch otadata and checks the booted B2 banner.

## 2. Fix before Stage B2

1. **otatool resets the chip.** `otatool.py` calls esptool several times: it reads the partition table, reads otadata, then writes otadata. Each call uses esptool's default hard reset. The reset after the write boots PR #9 from `ota_0` before `esp_idf_monitor` is attached. In Gemini mode that is safe, but the logged "verified cold boot" in §3 step 4 then becomes PR #9's second boot, and its first boot goes unlogged. Add `--esptool-args after=no-reset` to the §3 step 3 command, which `parttool` passes on as `--after no-reset`. The readback in step 3 and the logged cold boot in step 4 are then PR #9's first activity.

## 3. Gaps to close before Stage B3

2. **G3 turn count.** G3 asks for "≥ 3 completed voice turns + `barge >= 1`". The refinement agreed in this thread was **at least 6 turns plus one barge-in**.
3. **G4 network-blocked boots.** G4 says a cloud `CheckVersion` stall over 60 s should "stop immediately". The agreed refinement was **up to 3 network-blocked boots** (power-cycle and retry) before G4 is recorded as network-INCOMPLETE. G4 should also say that network-blocked boots **don't count** toward "≤ 3 total attempts", which is the budget for settled attempts.
4. **Exit matrix gap.** A G4 stability failure has no row. That covers a panic, an unexpected reboot, an `esp-aes`/`esp-sha` error, `minimal sram < 1,000 B`, or idle memory not recovering within 512 B. Outcome 3 covers only memory-blocked or network-INCOMPLETE results, and outcome 4 lists only G1, G2 and G3. Such a failure should map to **outcome 4, Stop and investigate**, because it could be a C1-specific regression.
5. **Which boot G1 judges.** G1 records a Gemini and a XiaoZhi cold boot, but the bands use the XiaoZhi reference (74,439 B), and the value at this checkpoint depends on the provider setting. Judge each boot against its own mode:
   - the **Gemini boot** fails at **≤ 74,327 B**;
   - the **XiaoZhi boot** uses the full pass (> 74,439 B), the middle band (74,328–74,439 B) and the fail band (≤ 74,327 B).
   
   Otherwise a Gemini boot would be judged against the XiaoZhi baseline.

## 4. Optional

- Add "External AI service selected; skipping XiaoZhi activation" to the §3 step 4 boot checks. It positively shows the bypass ran, whereas "zero `Ota: Current version` lines" only shows that a line was absent.
- §2.3 Layer 2: a host query to the OTA endpoint doesn't send the device's own request headers, so it may not get the same answer the device would. Keep it as a guard only. G5 plus the immutable B2 copy is the real protection, and the procedure already makes G5 mandatory.

## 5. Status

- **Stage B2:** consistent and ready for the owner's decision once fix 1 is made.
- **Stage B3:** close gaps 2–5 before authorizing it.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This review recomputed hashes and CRCs offline and read ESP-IDF v6.1.1 and PR #9 source. It authorizes no device operation, otadata write, slot switch, boot or NVS change. Each stage is Ele's decision.

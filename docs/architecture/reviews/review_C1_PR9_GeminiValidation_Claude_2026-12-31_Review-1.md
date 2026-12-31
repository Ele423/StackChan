# C1 PR #9 Stage B1 / B2 / revised B3 (Gemini Live only) validation report — Claude Review 1

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Reviewed report:** [`C1-PR9-StageB2-B3-Gemini-Validation-Report.md`](../C1-PR9-StageB2-B3-Gemini-Validation-Report.md) at commit `e0b8e44`  
**Executed procedure:** [`C1-PR9-StageB2-B3-Final-Procedure.md`](../C1-PR9-StageB2-B3-Final-Procedure.md), Revision 3 (`01de547`)  
**Review type:** Read-only review of a hardware evidence report. Logs are private and were not seen; values are taken as reported. No device operations.  
**Disposition:** **The evidence supports closing C1's Gemini Live qualification on PR #9 (`9ccda24`).** XiaoZhi on `9ccda24` stays untested and held, and Frozen B2 in `ota_1` remains the protected recovery image and the XiaoZhi fallback. I recommend Option 1, publishing the Gemini-only closure report, with the three wording points in §3 and the safety note in §4. Option 2's host-side inspection of `firmware.url` doesn't touch the device and can follow at any time.

---

## 1. Gate-by-gate check against the revised Stage B3 boundary

| Gate | Required | Reported | Check |
|---|---|---|---|
| **G1 (Gemini)** | Every Gemini cold boot `> 74,327 B`, judged per boot with no averaging | 3/3 boots identical at **75,035 B** (`min=40,052 B`), each `+708 B`. Identical `heap_init` (245,004 B) | ✓ |
| **G2** | Live Gemini logs; 0 resampler open lines; 0 resampler fail lines; 16 kHz boundary stated | Live `I (…)` logs on all 3 boots and 4 sessions; 0 open lines; 0 fail lines; 16 kHz limited to host tests, stated explicitly | ✓ |
| **G3 leases** | 3 consecutive leases, 0 B net PSRAM reallocation on lease 2 and 3, 0 alignment/OOM errors | Run 1, `lease=1,2,3`: `post_tls` PSRAM 7,932,664 B on both `sid=2` and `sid=3`; `session_end` back to 7,936,792 B; 0 alignment/OOM | ✓ |
| **G3 turns / barge-in** | ≥ 6 turns and ≥ 1 barge-in | 13 turns in Run 1 (`barge=0`) plus 6 turns with `barge=2` (`cnd=70`) in Run 2, both on the same `ota_0` image | ✓ (see §2) |
| **G3 pipeline** | `ovf/drop/stall/loss/sinkf/badfmt = 0` | All 0 in all 4 sessions, `up_fail=0` too | ✓ |
| **G3 memory** | `minimal sram ≥ 9,500 B`; settled idle after a session `≥ 30,000 B` | Minimum 12,744 B (Run 1) and 11,572 B (Run 2); idle after sessions 35,395–35,635 B | ✓ |
| **G3 stability** | 0 panics, 0 unexpected reboots, 0 AES/SHA errors | 0 / 0 / 0 | ✓ |
| **B2 integrity** | Read-only `ota_1` SHA-256 `10aa7140…6df` | Matched after Run 1 and again after Run 2 (3,817,536 B) | ✓ |
| **Boundary** | No XiaoZhi boot, no OTA path, no otadata or NVS change beyond the authorized B2 switch | NVS stayed in Gemini mode; 0 `Ota: Current version` lines; positive bypass line on every boot; otadata changed only by the Stage B2 write (`bb76a1f8…148`) | ✓ |

**Stage B2 evidence is also consistent with Revision 3:**
- the host-built image passed its pre-write hash and 5-byte check;
- `esptool --after no-reset` printed `Staying in bootloader.`;
- the separate readback passed all four assertions;
- the first logged cold boot shows `0x20000`, the expected compile time and ELF prefix, and the positive bypass line.

The NVS parser's first fail-closed stop on the chunk index happened **before** any write, which is the stop rule working as intended.

## 2. The split G3 runs

G3 was met across two runs on the same image: a three-lease run with no barge-in, and a focused barge-in run on one lease. That is acceptable:
- It matches how the PR8-01 gate was closed, with `run3` covering the leases and `run4` covering barge-in.
- The report keeps both runs and their log hashes separate, with no averaging.
- Neither run failed any criterion.

One evidence limit belongs in the closure report: on hardware, **barge-in was exercised on `lease=1` only**. Barge-in on a reused lease (lease 2 or 3) is covered by host tests and source review, not by CoreS3 hardware.

## 3. Three points for the closure report

1. **Outcome wording.** In the frozen exit matrix, Outcome 3 triggers on G4 being memory-blocked or network-INCOMPLETE, not on G4 not being run. The closure should record an **owner-chosen Gemini-only closure**, with G1-XiaoZhi, G4 and G5-post-XiaoZhi **not executed** and XiaoZhi on `9ccda24` **untested and held**. It should not say that Outcome 3's trigger was met.
2. **Keep mode comparisons within one mode.** The checkpoint at `After board/audio init` depends on the provider setting (`362a394`: 74,439 B XiaoZhi vs 74,327 B Gemini). The §5 line "net pre-init delta reduced from +808 B to +112 B" compares a **Gemini-mode** PR #9 boot with a **XiaoZhi-mode** baseline, since Frozen B2 has only XiaoZhi. Quote only the like-for-like result, **+708 B over `362a394` in Gemini mode**, and state that the XiaoZhi G1 value is unmeasured.
3. **The I2S error line.** `E i2s_common: i2s_channel_disable(1516): the channel has not been enabled yet` appears during setup of lease 2 and lease 3. Earlier C1 reports don't record it. PR #9 changes only the external output resampler and boot-config scope, with no codec or I2S changes, so the line almost certainly predates PR #9. A host-side text search of the private `362a394` `run3` log (`307f14d8…60aa`) would confirm that. If confirmed, the closure can list it as a known, benign upstream log line.

## 4. Safety note: keep the device out of XiaoZhi mode

The device now boots PR #9 from `ota_0`, and NVS is in Gemini mode. The mandatory Layer 2 download-host block **is not in place**. If the provider is switched to XiaoZhi from the device's own settings before that block exists and is proven, `Ota::CheckVersion()` and the `self.upgrade_firmware` MCP tool become reachable again, and both can write the inactive slot, `ota_1`, where Frozen B2 lives. The closure report should state that the device stays in Gemini mode until either:
- Layer 2 is in place and proven as Revision 3 requires; or
- XiaoZhi use returns to Frozen B2 through the §5 recovery procedure.

## 5. Status

- **C1 Gemini Live on PR #9 (`9ccda24`):** supported for closure.
- **XiaoZhi on `9ccda24`:** untested and held. Frozen B2 (`ota_1`) is the XiaoZhi fallback.
- **Scope freeze:** no automatic PR #10 or PR #11.

**Evidence boundary:** This review checked the published values against the Revision 3 gates and source already read. The private logs were not seen. It authorizes no device operation. The closure decision is Ele's.

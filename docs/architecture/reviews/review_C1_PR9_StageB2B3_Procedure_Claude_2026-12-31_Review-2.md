# C1 PR #9 Stage B2/B3 final procedure — Claude Review 2 (Revision 2 check)

**Date:** 2026-12-31  
**Repository:** `Ele423/StackChan`  
**Reviewed document:** [`C1-PR9-StageB2-B3-Final-Procedure.md`](../C1-PR9-StageB2-B3-Final-Procedure.md), Revision 2, at commit `c88e9fc` (`e430855..c88e9fc`)  
**Previous review:** [Claude Review 1](review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-1.md) (`e430855`)  
**Review type:** Read-only consistency check, plus an offline test of the mandated `otatool.py` command against a dummy port. No device operations.  
**Disposition:** **HOLD Stage B2 until §3 step 3 is replaced.** Revision 2 contains every agreed correction. However, the Stage B2 fix I recommended in Review 1 (`--esptool-args after=no-reset` on `otatool.py`) **does not work in ESP-IDF v6.1.1**, so the mandated step 3 would still reset the chip and boot PR #9 unlogged. With the replacement in §2, Stage B2 alone is consistent and ready for the owner's decision. Stage B3 also needs the two download-host additions in §4. C1 device readiness stays WAIT.

---

## 1. Correction to Claude Review 1

Review 1 §2 fix 1 recommended adding `--esptool-args after=no-reset` to the `otatool.py switch_ota_partition` command. **That advice was wrong.** I made it from reading `parttool.py`'s argument parsing without running `otatool.py`. Revision 2 adopted it as written, so the error is mine, not the procedure author's.

**What I tested** (ESP-IDF tag `v6.1.1`, commit `051e4c4`, `components/app_update/otatool.py`, run against `/dev/null` with no device):

| Command form | Result |
|---|---|
| `otatool.py --port … --baud 460800 --esptool-args after=no-reset switch_ota_partition --slot 0` (as in Revision 2) | **Parse error.** `--esptool-args` takes `nargs='+'`, so it consumes `switch_ota_partition`, and argparse then rejects `0` as the operation. Nothing is written. |
| `otatool.py --esptool-args after=no-reset --port … --baud 460800 switch_ota_partition --slot 0` | Parses, but the esptool command it runs is `esptool --port … --baud 460800 read-flash …`, with **no `--after`**. |

**Root cause.** `OtatoolTarget.__init__` (`otatool.py:57-66`) passes its arguments to `ParttoolTarget` **by position**: `(port, baud, partition_table_offset, partition_table_file, esptool_args, …)`. Since parttool added `primary_bootloader_offset` and `recovery_bootloader_offset`, its signature is `(port, baud, partition_table_offset, primary_bootloader_offset, recovery_bootloader_offset, partition_table_file, esptool_args, …)`. A constructor spy shows `['after=no-reset']` arriving in the **`recovery_bootloader_offset`** slot, while `esptool_args` stays `[]`. The option is silently dropped.

**Consequence.** Every esptool call made by `otatool.py` still uses esptool's default hard reset. The reset after the otadata write would boot PR #9 from `ota_0` before `esp_idf_monitor` is attached. Revision 2's execution check ("output shows `--after no-reset` and `Staying in bootloader`") would only catch this **after** the write and the unlogged boot.

## 2. Replacement for §3 step 3 (required before Stage B2)

Skip `otatool.py`. Write a host-built, hash-verified otadata image with the same `esptool write-flash 0xd000` path that the §5 recovery already uses:

1. **Build on the host.** Copy `pre-stageB2-otadata.bin`, after its SHA-256 is confirmed as `41848809…aca`, to `post-stageB2-otadata.bin`, then patch exactly:
   - `0x1000..0x1003` → `0d 00 00 00` (`ota_seq = 13`, little-endian);
   - `0x101c..0x101f` → `22 27 95 0d` (CRC `0x0d952722`, little-endian).
2. **Verify before writing.** Check that the image is 8,192 B with SHA-256 `bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`, and that exactly 5 bytes differ from the pre-switch image (`0x1000`, `0x101c..0x101f`). Stop on any mismatch.
3. **Write without reset:**  
   `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0xd000 post-stageB2-otadata.bin`  
   Confirm the output ends with `Staying in bootloader` and no hard reset.
4. **Read back** `0xd000` (`0x2000`, `--after no-reset`) and assert the same SHA-256 and the four existing step 3 conditions.
5. Then do step 4, the deliberate logged first cold boot, exactly as Revision 2 already says.

The image equals what `otatool.py` would compute. I reproduced both hashes and the 5-byte diff in Review 1, and otatool writes only `ota_seq` at offset 0 and the CRC at offset 28 of Sector 1. Esptool writes the whole 8 KB partition, as in §5.

## 3. Corrections confirmed in Revision 2

**Ele's five corrections:**
1. **Download-host block** is mandatory before any XiaoZhi boot. It is proven only by source/control-flow or host-side evidence, and **never** by letting the device reach an update attempt (§2.3 Layer 2, G4).
2. **G3** requires at least 6 completed turns plus at least one barge-in.
3. **G4** allows at most 3 network-blocked boots per run, which don't count toward the 3-voice-attempt budget, then records network-INCOMPLETE.
4. **Recovery copies** are kept in at least two places, including one off the device and outside the working directory, and are hash-checked before the campaign and before use. `chmod 444` is stated as no immutability guarantee.
5. **G1** is judged per mode with no averaging: Gemini against 74,327 B, XiaoZhi against 74,439 B with the middle band, and ≤ 74,327 B in either mode means Outcome 4.

**Review 1 gaps closed:**
- a G4 stability failure (panic or unexpected reboot, AES/SHA error, `minimal sram < 1,000 B`, idle not recovering within 512 B) maps to **Outcome 4** and can't be hidden in the retry budget;
- the positive bypass line "External AI service selected; skipping XiaoZhi activation" is added to the B2 boot checks;
- the otatool wording is corrected to "updates only `ota_seq` and `crc`, state unchanged".

**Kept:**
- the Gemini Live NVS precondition and its stop rule;
- the G2 16 kHz evidence boundary, which is host tests only;
- the rollback note: UNDEFINED state, no automatic rollback, recovery over USB;
- G5 `ota_1` readback after every XiaoZhi boot and now also at campaign end;
- the §5 recovery with a verified B2 boot;
- the Stage B2 stop and no automatic Stage B3.

## 4. Two additions to the download-host block (before Stage B3)

1. **The control-flow proof holds for the version-check path.** In `Ota::Upgrade()`, a failed `http->Open("GET", firmware_url)` returns `false` before `esp_ota_begin()`. Blocking DNS/TCP to the download host therefore stops that path before any erase.
2. **There is a second path to `esp_ota_begin()`.** `McpServer::AddUserOnlyTools()` registers `self.upgrade_firmware` (`mcp_server.cc:145`), which calls `Application::UpgradeFirmware(url)` with a URL supplied by the caller. `DoToolCall()` doesn't check `user_only()`; the flag only hides the tool from a plain `tools/list`. The proof should name this path, and G4 should state that no XiaoZhi console device tools, or other MCP tool calls, are issued during G4. G5 plus the off-device B2 copy remain the backstop.
3. **A stop rule is missing.** If the OTA API response has no `firmware.url`, or if `firmware.url` is on the same host as the OTA API endpoint, a host-level block that keeps the API reachable isn't possible. Stop and decide before any XiaoZhi boot, rather than improvising a block.

## 5. Status

- **Stage B2:** consistent once §3 step 3 is replaced as in §2. That is then the owner's decision.
- **Stage B3:** add the two download-host items in §4 before authorizing it.
- **C1 device readiness:** WAIT.

**Evidence boundary:** The otatool behaviour was tested offline against a dummy port with ESP-IDF v6.1.1 source, and no device was touched. Code paths were read in the applied PR #9 tree (`9ccda24` patches on xiaozhi-esp32 v2.5.2). This review authorizes no device operation, otadata write, slot switch, boot or NVS change. Each stage is Ele's decision.

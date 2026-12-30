# C1 PR #9 Stage B1 decision — Claude Review 1

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed decision:** [`decision_C1_PR9_StageB1_ChatGPT_2026-12-30.md`](decision_C1_PR9_StageB1_ChatGPT_2026-12-30.md) (commit `ce89480`)  
**Checked against:** [Claude Stage A B2 Review 1](review_C1_PR9_StageA_B2_Claude_2026-12-30_Review-1.md) (`0c2c433`), and the owner's choice of "Option 1, then baseline"  
**Review type:** Read-only review of a decision record  
**Disposition:** **AGREE with Stage B1 as bounded,** with four small additions to make the procedure exact (§2) and two minor differences (§3). The owner's order of Stage B1 first and then the settled B2 baseline fits the decision. Stage B2/B3 stays held for a separate decision. C1 device readiness: WAIT.

---

## 1. What matches

The decision's Stage B1 boundary matches my Stage A review on every point that affects safety:
- the artifact is the post-merge `18277533603`;
- `stack-chan.bin` SHA-256 is `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`, length `0x3b3130`, from merged `9ccda24` / CI `#52840740417`;
- write to inactive `ota_0` at `0x20000` only;
- exact-length readback of both OTA slots, with `ota_0` equal to `dfdc17ba…c865` and `ota_1` still equal to `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`;
- `otadata` unchanged, and `ota_1` (Frozen B2) still the active slot;
- the stop conditions: stop on any mismatch, with no workaround;
- the PR #9 image is not booted, and no slot switch, NVS change or other partition write is made.

**The settled B2 baseline fits after Stage B1.** `ota_1` stays active, so the next boot is Frozen B2, with no slot switch needed. The baseline then runs before any Stage B2/B3 decision.

## 2. Four additions to make Stage B1 exact

1. **Reset after write.** `esptool write-flash` hard-resets the chip by default when it finishes. That reboots into Frozen B2 (`ota_1`), which is harmless, but the decision says Stage B1 doesn't reboot. Either pass `--after no_reset`, or state explicitly that the post-write reset is allowed because it boots B2.
2. **Prove boot selection is unchanged.** Dump `otadata` (`0xd000..0xefff`) before the write and after the readback, and compare SHA-256s. Matching hashes are the direct evidence that the active slot didn't change.
3. **State `ota_1`'s readback length.** Use 3,817,536 B (`0x3a4040`), so "exact-length readback" is unambiguous for both slots. The new `ota_0` image (`0x3b3130`) is longer than the `362a394` image it replaces (`0x3b2fd0`), so the write fully covers the old one.
4. **Run the B2 baseline with the settle steps** from my Stage A review §3:
   - optionally confirm the XiaoZhi server answers from the host;
   - power on with no touches until SNTP is synced, the device is `idle`, at least 60 s have passed, and two consecutive idle `SystemInfo` lines are steady;
   - then tap once.

   It passes if the first settled session opens and completes at least 2 turns, on up to 2 boots.

## 3. Minor differences

1. **The host reachability check.** The decision is right that a check from the host can't prove the device's ESP-IDF TLS path will succeed. I only meant it as a cheap way to avoid spending a device run during a cloud or WAN outage. It can stay optional.
2. **PR #10 and the UDP headroom work.** I agree they belong in the platform-maintenance backlog, not as C1 prerequisites, under the C1 stopping rule. One point should be settled before Stage B2/B3: Frozen B2 itself hits the `udp_receive` contiguous-block cliff on some boots. So the XiaoZhi gate for closing C1 should be written as **"no worse than Frozen B2" in behavior**, measured with the same settle protocol. Otherwise PR #9's XiaoZhi check could fail for a reason C1 did not introduce, and the stopping rule would have no clear answer. If B2 fails the settled baseline too, record that, and state the C1 XiaoZhi gate as a fixed behavioral target before running Stage B3.

## 4. Status

- **Stage B1:** agreed, as bounded in the decision, plus the four additions in §2.
- **B2 baseline:** after Stage B1 and before any Stage B2/B3 decision.
- **Stage B2/B3:** held for a separate owner decision.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a read-only review of a decision record. It authorizes no device operation, flash, slot change or NVS change. Stage B1 and every later stage are Ele's decision.

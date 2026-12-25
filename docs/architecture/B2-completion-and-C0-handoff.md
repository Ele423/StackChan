# Qubito B2 Completion Record and C0 Handoff

**Record date:** 2026-12-25  
**Status:** B2 complete; frozen as the known-good baseline  
**Repository:** `Ele423/StackChan`  
**Documentation branch:** `qubito-b2-completion-record`  
**B2 release commit:** `bce6eb161620ccdc50f017654a5f42bd7c05551c`  
**B2 source branch:** `qubito-b2-foundation`

> This is a separate, documentation-only record. It does not amend, rewrite, or add files to the B2 firmware release commit. The documentation branch is based directly on that release commit.

## 1. Completion decision

B2 is technically complete and is frozen. The firmware was built by CI, selectively installed to Qubito's inactive OTA slot, independently read back and verified, booted successfully, and confirmed VALID by the device's OTA rollback mechanism.

No further B2 firmware changes, rebuilds, or flashing are required. Future development belongs in C0 or a later development stage. Do not modify Pilot.

## 2. Source, CI, and artifact provenance

| Item | Verified value |
|---|---|
| B2 release commit | `bce6eb161620ccdc50f017654a5f42bd7c05551c` |
| B2 source branch | `qubito-b2-foundation` |
| B1 base commit | `2daadc241eef62ffa3d7175c39ca3a99e1ef2dbe` |
| GitHub Actions run | [51846444199](https://github.com/Ele423/StackChan/actions/runs/51846444199) |
| Artifact ID | `17872566227` |
| Artifact name | `qubito-b2-esp32s3-firmware` |
| Artifact size | 3,395,229 bytes |
| Artifact SHA-256 | `1615629edbd375f91ab24a81e731ee533ce92367568a0e98241158db947eff83` |
| Artifact expiration | 2027-01-08 21:02:30 UTC |

CI completed successfully. The workflow passed host-side NVS settings tests, pinned dependency retrieval, clean firmware build/inspection, and artifact publication.

The published artifact contains:
- `stack-chan.bin` — 3,817,536 bytes
- `bootloader/bootloader.bin` — 23,712 bytes
- `partition_table/partition-table.bin` — 3,072 bytes
- `ota_data_initial.bin` — 8,192 bytes
- `generated_assets.bin` — 2,371,294 bytes
- `flasher_args.json` — 1,196 bytes

The artifact expires on the date above. Preserve the downloaded ZIP and its checksum in durable storage before expiration; the separate full-flash backup on the SMB share is not evidence that this ZIP is also archived there.

## 3. Device installation and integrity verification

**Target:** Qubito StackChan (ESP32-S3 / CoreS3)  
**Serial port used:** `/dev/cu.usbmodem2101`  
**Tool:** esptool v5.7.0

The B2 application was selectively written to the inactive `ota_1` application partition at `0x510000`. The original firmware in `ota_0` at `0x20000` was preserved.

The following were not written during the B2 installation:
- Bootloader
- Partition table
- NVS
- Shared assets partition
- Initial OTA data image
- eFuses

The B2 application read back from the device matched the artifact application binary byte-for-byte (`cmp` reported no differences).

**Application SHA-256 (artifact and device read-back):**

```
10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df
```

The full-flash backup created before B2 remains at:

```
/Users/elego/Qubito/stackchan/qubito-dev/backup-before-b2-fullflash.bin
```

Its SHA-256 is:

```
02808c60960935e0ce249073097a4299a24bcaeeba2e6efdb3e11989fd18ef1c
```

The intended independent backup location is:

```
smb://CosmosCannon._smb._tcp.local/superpilot/superPi/Qubito_Backup/
```

Keep this full-flash backup and Backup A0 unchanged. Backup A0 remains the primary official known-good baseline; the December 3 Gemini Live experimental Backup A also remains unchanged. Future experimental backups follow the Backup B, C0, etc. naming progression as applicable.

## 4. OTA state and rollback verification

The partition table was unchanged between B1 and B2:

```text
nvs,data,nvs,0x9000,16K,
otadata,data,ota,0xd000,8K,
phy_init,data,phy,0xf000,4K,
ota_0,app,ota_0,0x20000,5056K,
ota_1,app,ota_1,0x510000,5056K,
assets,data,spiffs,0xa00000,4M,
coredump,data,coredump,0xe00000,64K,
```

After successful boot and version confirmation, the OTA metadata read from `0xD000` showed:

| OTA metadata sector | Sequence | State | CRC |
|---|---:|---|---|
| Sector 0 (`0xD000`) | 1 | VALID | `0x4743989a` |
| Sector 1 (`0xE000`) | 2 | VALID | `0x55f63774` |

This confirms that the B2 image progressed through the rollback-protection validation flow and was marked VALID. The original `ota_0` entry remains VALID as well.

**Security qualification:** OTA rollback protection is enabled and was verified in this installation. This must not be described as Secure Boot or flash encryption: the device's eFuse inspection showed Secure Boot disabled and flash encryption disabled. No eFuse changes were made.

## 5. Hardware acceptance

Observed on the actual Qubito device after B2 boot:

- Firmware booted successfully.
- Device connected to the configured Wi-Fi network.
- Original StackChan face/display remained present.
- Face motion/animation continued.
- Voice interaction continued to work.
- Device remained in this working state for more than ten minutes.
- OTA metadata subsequently showed both OTA slots VALID.

The B2 settings UI was also exercised on-device:
- AI Service selection exposes XiaoZhi, Direct Cloud AI, and Local AI Gateway.
- Direct Cloud AI provider cycling exposes OpenAI, Google Gemini, Anthropic Claude, and Other / Custom.
- Direct Cloud AI model ID, custom model ID, API endpoint, and voice ID are text-entry fields.
- No API-key entry is implemented in B2; the UI explicitly defers secure credential setup.
- Local AI Gateway address and model-selection mode controls are present.
- Device Selects Model displays the sample model selector and refresh control.
- Gateway Manages Model hides the device-side model selector.
- The displayed Gateway model list and refresh behavior are sample/mock data; no live Gateway connection or discovery is implemented in B2.

**Acceptance limitation:** physical Save → exit → reopen → reboot persistence was not separately recorded as a hardware test. Host-side NVS settings tests passed. This does not block the B2 completion decision, but should be included in future integration testing where relevant.

## 6. B2 configuration behavior and scope

B2 establishes the Qubito AI Service configuration foundation:

1. **XiaoZhi** — existing XiaoZhi service path remains the original service.
2. **Direct Cloud AI** — configuration surface for direct cloud-provider connections.
3. **Local AI Gateway** — configuration surface for the future Qubito Gateway.

Terminology:
- **AI Service** means the connection architecture.
- **AI Provider** means a provider such as OpenAI, Gemini, or Claude.
- **AI Model** means a specific model offered by a provider.
- **Model Discovery** is an internal protocol/capability, not a separate user-facing service.

The NVS settings implementation uses namespace `qubito_ai`, legacy key `direct_model`, and versioned key `config_v2` (schema version 2). Loading prefers a valid `config_v2`; otherwise it reads the legacy value as metadata, defaults the active service to XiaoZhi, and does not infer or activate Direct Cloud AI from a legacy model ID. Loading does not write a migration. Saving writes `config_v2` and does not delete the legacy key.

API secrets are not part of the configuration blob. Secure credential storage and actual provider authentication are not implemented in B2.

## 7. Frozen baseline and change-control rules

Treat B2 as immutable and known-good:
- Do not amend or rewrite the B2 release commit.
- Do not make C0 experiments on the B2 release branch.
- Do not overwrite Backup A, Backup A0, or the full-flash backup.
- Do not change Pilot.
- Do not change OTA code, partition layout, bootloader, eFuses, or security configuration as incidental C0 work.
- Any future flash operation requires a reviewed, exact command and explicit approval before writing.
- Preserve the existing XiaoZhi interaction, face/motion, display, servo, audio, Wi-Fi, and hardware-abstraction behavior.

## 8. C0 handoff

C0 is the next development stage. Its scope is deliberately narrow:

**Implement and validate one real Direct Cloud AI connection to one selected provider and one selected model.**

C0 should:
1. Start from the B2 baseline and reuse the version-2 configuration schema and provider/configuration abstractions.
2. Select one provider/model before implementation; the provider has not yet been formally selected in this record.
3. Confirm the provider's supported ESP32-S3-compatible request, response, authentication, and audio interaction path before choosing the implementation.
4. Implement secure credential handling separately from ordinary configuration fields; do not put API secrets in `config_v2` or logs.
5. Make the real connection status and errors explicit; do not present mock model data as live discovery.
6. Preserve XiaoZhi as an independent, working service path and keep Local AI Gateway as a future integration boundary.
7. Keep the implementation incremental and independently testable, with a C0-specific build artifact and backup. Do not alter the frozen B2 artifact.

C0 is not a multi-provider rollout, a full Local AI Gateway implementation, or a redesign of the StackChan interaction experience. Native real-time audio versus a speech-to-text / text / text-to-speech pipeline remains an engineering decision to make after the selected provider and its supported APIs are confirmed.

## 9. Final status

**B2: COMPLETE — FROZEN — KNOWN-GOOD**

**C0: READY FOR SCOPING — provider/model selection still open**

This record is documentation only. It does not change the B2 firmware, B2 artifact, release commit, partition layout, device state, or backups.

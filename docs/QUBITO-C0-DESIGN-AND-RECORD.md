# Qubito C0 — AI Service runtime selection

## Purpose

C0 is the first step after the frozen B2 baseline. B2 exposes and saves the AI Service choice in the UI; C0 makes the saved choice control the runtime startup path. This is an architectural integration milestone, not a working cloud AI provider release.

## Design

- Read the saved AI Service selection before initializing XiaoZhi.
- When XiaoZhi is selected, start the existing XiaoZhi path and preserve the original StackChan UI, audio, motion and interaction lifecycle.
- Reserve distinct startup paths for Direct Cloud AI and Local AI Gateway.
- Both new paths are intentionally unsupported in C0: block AI startup rather than silently starting XiaoZhi or a mock service.
- Do not introduce a second audio owner or competing hardware lifecycle.
- Gemini Live, OpenAI Realtime and the Qubito Gateway are not implemented in C0.

The goal is to add future services incrementally while preserving XiaoZhi. Keep B2 unchanged as the known-good baseline and do not modify Pilot.

## Release record

- Branch: `qubito-c0-direct-cloud`
- Firmware source commit: `c7c0d0ce99d2cc031d60f79ea7519b91e7530835`
- [Successful GitHub Actions build #6](https://github.com/Ele423/StackChan/actions/runs/51893555639)
- Artifact: `qubito-c0-esp32s3-firmware.zip`
- Artifact SHA-256: `415a378da2da2cb4201d6ceb4bc694c80860d2aa84396383199ccf7c201ee66e`
- Application: 3,818,096 bytes; assets: 2,371,294 bytes. Both fit the existing partition layout.
- Target: Qubito, CoreS3 / ESP32-S3, 16 MB flash.
- Artifact archived separately on the NAS under `C0/`.

This documentation is separate from the firmware source commit.

## Pre-flash backup and flash

The initial B0 full-flash backup did not match a subsequent read. A retry was made in bootloader mode and its digest verified twice.

- Verified backup: `backup-B0-retry-qubito-before-C0-fullflash.bin`
- Size: 16,777,216 bytes
- SHA-256: `9c9813be20580ad9c43d1afd669d0e9479d9e0e288575a5e72af9a4f9812fe36`

Both B0 images and the existing A, A0 and B2 backups were retained. The five C0 components were flashed successfully, with esptool verification. No full-chip erase was performed; the NVS region was not written by the flash operation. Pilot was not modified.

## Hardware validation record

Observed on Qubito after flashing:

| Check | Result |
| --- | --- |
| Boot and normal operation | Pass |
| XiaoZhi audible response | Pass |
| Robot movement and interaction | Pass |
| AI Service UI appearance | Matches B2 |
| Direct Cloud AI execution | Not tested; not implemented |
| Local AI Gateway execution | Not tested; not implemented |

The display showed “Checking for new version…” during the initial observation, but Qubito moved and responded audibly as expected. No serial log was captured; the observation does not establish the cause of that screen.

The XiaoZhi smoke test passed. The unsupported service paths have not been validated on hardware. Leave XiaoZhi selected until a recovery plan is established for testing unsupported selections.

## Handoff

Preserve the C0 source and release artifact. The next implementation phase is the first real Direct Cloud AI provider, starting with Gemini Live, while retaining XiaoZhi behavior. Local AI Gateway remains a later phase. Keep B2 frozen and Pilot untouched.

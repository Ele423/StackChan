# Qubito B1 Completion Record and C0 Handoff

**Branch:** `qubito-b1-local-settings`  
**Baseline:** `qubito-ai-service` at `064d1dcdb5f15947e5a2e843cad7dc091d978e10`  
**Scope:** local-settings and architecture-preparation milestone only

## B1 purpose

B1 is a deliberately small preparation step. It validates that the existing XiaoZhi-first firmware can host a Qubito-owned local settings entry point without changing the running conversation path or the robot's established behavior.

B1 is not a provider integration, provider selector, gateway, conversation-manager replacement, or robot-behavior editor.

## What is included

- A setup-menu entry under `AI.Agent → AI Service`.
- A local text field for a future Direct AI model identifier.
- Persistence in NVS namespace `qubito_ai`, key `direct_model`, with a 96-byte maximum identifier.
- A clear UI statement that the Direct AI model ID is stored only and is not active.
- XiaoZhi remains the existing/default runtime path. Its model selection remains managed by StackChan World.
- LVGL keyboard support is enabled for the model-ID text field.
- A clean ESP-IDF 6.1.1 ESP32-S3 build workflow validates the application, bootloader, partition table, and app image.

## Explicitly out of scope

- No Gemini, OpenAI, Claude, Muse, local-model, or Gateway connection.
- No provider switching at runtime.
- No consumption of `direct_model` by the runtime or provider factory.
- No changes to XiaoZhi conversation, microphone, speaker, wake-word, avatar, eye, mouth, servo, motion, status-bar, or recovery behavior.
- No robot-behavior profiles or behavior editor.
- No changes to Pilot, Backup A0, Backup A, or B0.

## Configuration contract and migration guidance

The B1 `LocalAIServiceSettings` structure and NVS key are a prototype storage boundary, not the final C0 configuration schema.

C0 must introduce a versioned, Qubito-owned configuration model that separates at least:

1. **Provider selection and provider-specific settings** (XiaoZhi, direct provider, or future Gateway).
2. **Model identity** (scoped to a provider; a model name alone must not imply a provider).
3. **Credentials and secrets** (not stored in this B1 field; define a separate secure-storage/credential strategy).
4. **Robot behavior preferences** (independent from provider and model settings).
5. **Hardware capabilities** (reported by the device layer, not user preferences).

C0 may read and migrate the B1 `qubito_ai/direct_model` value when useful, but must not treat it as an active model selection or silently reinterpret it as a provider choice. Preserve the value during migration where practical; otherwise document the migration behavior. Add a schema version before introducing additional persistent fields.

## Reuse / redesign decision for C0

| B1 element | C0 disposition |
|---|---|
| Setup-menu placement and local settings interaction pattern | Reuse selectively |
| NVS access pattern | Reuse as an implementation reference; add versioning and tests |
| `LocalAIServiceSettings` / `direct_model` schema | Redesign; do not adopt as final schema |
| LVGL keyboard enablement | Reuse if the C0 UI still needs on-device text entry |
| XiaoZhi-first runtime path | Preserve behavior as a compatibility requirement, but redesign its architectural role as a provider adapter |
| Current AI Service interface/runtime | Reassess against the approved Qubito-centric architecture; do not assume B1's interface is the final contract |

## Verification record

- B1 is based on B0 and is 10 commits ahead, 0 commits behind at the time of review.
- GitHub Actions clean build run: [51520146150](https://github.com/Ele423/StackChan/actions/runs/51520146150).
- The run completed successfully on the B1 head using `espressif/idf:v6.1.1`.
- The workflow checks that the app image, bootloader, and partition-table binaries exist and runs ESP32-S3 image inspection.
- This verifies compilation and image generation. It does **not** verify touchscreen/keyboard usability, NVS persistence across reboot, actual firmware flashing, or unchanged physical robot behavior. Those require a Qubito hardware acceptance test.

## B1 exit criteria

- [x] Isolated B1 branch; B0 remains the baseline.
- [x] Local-only settings screen and NVS persistence implementation.
- [x] XiaoZhi remains the unchanged default path; no provider connection is introduced.
- [x] Clean ESP-IDF 6.1.1 CI build passes.
- [x] C0 migration boundary and reuse/redesign decisions documented.
- [ ] Hardware smoke test on Qubito: open/exit settings, enter/save/reopen model ID, reboot and confirm persistence, and verify XiaoZhi voice interaction and familiar robot behavior remain unchanged.

**Milestone status:** B1 software/architecture preparation is complete. Hardware acceptance remains pending and must be performed before treating the B1 firmware as device-validated. C0 is a separate implementation stage and is not started by this record.

# Qubito StackChan B2 Configuration and Screen-State Design

**Implementation branch:** `qubito-b2-foundation`  
**Schema version:** 2  
**Baseline:** B1 branch head `2daadc241eef62ffa3d7175c39ca3a99e1ef2dbe`

## Goals

- Preserve XiaoZhi as the default service and leave its existing conversation/audio lifecycle untouched.
- Add device-selectable XiaoZhi, Direct Cloud AI, and Local AI Gateway service modes.
- Keep provider credentials separate from ordinary preferences.
- Support Gateway-managed model routing by default, with an optional per-device model override.
- Define model capability metadata and a deterministic B2 sample catalog. Real Gateway discovery is a later integration.

## Configuration schema v2

The persisted record is a fixed-layout POD blob in NVS namespace `qubito_ai`, key `config_v2`. It contains a magic value and schema version for validation.

| Field | Meaning | Default |
|---|---|---|
| active_service | XiaoZhi / DirectCloudAI / LocalAIGateway | XiaoZhi |
| direct_cloud.provider | OpenAI / GoogleGemini / AnthropicClaude / Custom | OpenAI |
| direct_cloud.model_id | Selected provider model ID | Empty |
| direct_cloud.custom_model_id | Optional custom model ID | Empty |
| direct_cloud.endpoint | Optional provider endpoint override | Empty |
| direct_cloud.voice_id | Provider/model voice preference | Empty |
| direct_cloud.credential_configured | Credential presence flag only; never secret material | false |
| gateway.gateway_url | Qubito Gateway base URL | `http://qubito.local:PORT` |
| gateway.selection_mode | GatewayManaged / DeviceSelected | GatewayManaged |
| gateway.selected_model_id | Optional device-selected Gateway model | Empty |
| gateway.voice_id | Optional Gateway voice preference | Empty |
| legacy_b1_direct_model_id | Preserved B1 text value; metadata only | Empty |

No API key or other secret is written into this configuration blob. A secure credential-store implementation is a separate boundary; the B2 UI must not imply a credential is saved until that facility exists.

### B1 migration

- If `config_v2` exists, validate its magic, version, enum ranges, string termination, and field lengths.
- If it does not exist, read the legacy `qubito_ai/direct_model` string.
- Preserve that string as `legacy_b1_direct_model_id`.
- Keep `active_service = XiaoZhi`; do not infer that Direct Cloud AI is enabled.
- Keep the migrated value out of `direct_cloud.model_id`.
- Saving schema v2 does not delete or overwrite the legacy B1 key.

## Screen-state model

The worker owns these states:

1. **Main** — three service choices and Save/Back.
2. **DirectCloud** — provider, model ID, optional custom model ID, endpoint, and voice preference.
3. **LocalGateway** — Gateway URL, connection placeholder, model-selection mode, optional model selector/refresh action, and voice preference.

Transitions:

- Main → DirectCloud when Direct Cloud AI is selected.
- Main → LocalGateway when Local AI Gateway is selected.
- Main selection of XiaoZhi updates the active service and remains on Main.
- Back from a service page returns to Main.
- Back from Main exits the worker.
- Save persists the current configuration.

Gateway behavior:

- GatewayManaged is the default.
- DeviceSelected reveals AI Model and Refresh Models.
- GatewayManaged hides both controls.
- B2 model refresh uses sample data only and is labeled accordingly.
- The UI displays Not connected because no live Gateway transport is implemented in B2.

## Model discovery contract

Each model descriptor contains:

- `id`
- `display_name`
- `provider`
- `execution_location` (`local` or `cloud`)
- capabilities: text/audio input/output, streaming, speech input/output, real-time audio, interruption

The B2 sample catalog includes illustrative local and cloud models. It is not a live or authoritative catalog. C0 will replace the fixture provider with Gateway discovery without changing the device-facing descriptor shape.

## Credential boundary

The schema stores only whether a credential is configured. It does not store API key material. Before adding credential entry/persistence, implement and test a dedicated secure-storage interface. Do not place secrets in the general configuration blob or ordinary logs.

## Regression requirements

- Existing XiaoZhi startup and runtime remain the default and are not refactored by this UI milestone.
- No changes to microphone, speaker, wake-word, avatar, eye/mouth, servo, motion, status bar, or OTA behavior.
- No changes to Pilot.
- Host tests cover default config, B1 migration, schema round-trip, validation, model catalog, and capability metadata.
- ESP32-S3 CI build validates firmware compilation and image generation. Physical Qubito regression remains a separate acceptance test; B2 CI must not flash a device.

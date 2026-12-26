# C0 Voice Architecture — Dual-Mode Design

**Status:** Accepted architectural direction; implementation not started  
**Milestone:** Qubito C0  
**Baseline:** B2 release commit `bce6eb161620ccdc50f017654a5f42bd7c05551c`  
**Documentation branch:** `qubito-c0-architecture`  
**Decision:** C0-ADR-001

## 1. Context

Qubito must support cloud AI providers and models with different voice capabilities. Some models expose native real-time audio input and output; others expose text inference only, or support only part of the audio path. The firmware must not assume that every provider/model supports a single voice protocol.

The architecture must also preserve the existing StackChan hardware and interaction behavior: microphone and speaker handling, face and motion, display, servo, Wi-Fi, and the existing XiaoZhi service path.

## 2. Decision

Qubito adopts two first-class, provider-independent voice execution modes:

1. **Native Real-Time Voice** — audio is exchanged with a provider/model voice session, with the provider handling the integrated speech/conversation path.
2. **Pipeline Voice** — audio is transcribed by a Speech-to-Text (STT) component, the resulting text is processed by a Conversation/LLM component, and the response is rendered by a Text-to-Speech (TTS) component.

Both modes use a common conversation/session contract and the existing device audio input/output layer. Provider-specific protocol details remain behind adapters.

This is an architectural requirement, not a claim that both modes are already implemented or validated.

## 3. Logical architecture

```text
StackChan Hardware / Existing Interaction
  Microphone, Speaker, Display, Face, Servo, Wi-Fi
                    |
          Existing Audio I/O Layer
                    |
          Voice Session Interface
                    |
             Voice Mode Router
               /          \
              /            \
 Native Real-Time Voice   Pipeline Voice
       Adapter              Orchestrator
          |               /      |      \
          |             STT     LLM      TTS
          |              \       |       /
          |               Provider adapters
          |                      |
          +---------- Cloud Provider Services
```

The diagram is logical. It does not prescribe a particular task/thread layout or require every component to run on the ESP32-S3. Network services may be remote.

## 4. Core responsibilities and interfaces

| Component | Responsibility |
|---|---|
| `VoiceSession` | Owns conversation lifecycle, turn state, cancellation, and common events |
| `VoiceModeRouter` | Selects a supported mode using configured preference and verified capabilities |
| `RealtimeVoiceAdapter` | Implements a provider's native real-time audio/session protocol |
| `PipelineVoiceOrchestrator` | Coordinates STT, conversation inference, and TTS |
| `SpeechToTextAdapter` | Converts captured speech to text, including partial/final results where supported |
| `ConversationAdapter` | Sends text and conversation context to an AI model and receives text responses |
| `TextToSpeechAdapter` | Converts response text to playable audio, including streaming where supported |
| Existing Audio I/O | Owns device microphone capture, speaker playback, and hardware-specific audio behavior |

The common session contract should expose, at minimum, lifecycle operations and events for connecting, listening/capturing, processing, speaking/playback, completion, cancellation, and error. Exact C++ types and ownership boundaries are to be defined after inspecting the B2 source.

## 5. Capability model

Capabilities must be represented independently rather than as a single provider-level “voice supported” flag.

The capability model should distinguish at least:

- Native real-time session support.
- Audio input support.
- Audio output support.
- Text input/output support.
- STT availability.
- TTS availability.
- Streaming input/output support.
- Session continuity and interruption/cancellation support.
- Required audio encodings, sample rates, channel counts, and framing.
- Authentication and transport requirements.

Capabilities must be based on documented provider/model behavior and verified integration tests, not UI labels or assumptions.

A model that supports audio input but not audio output must not be treated as a complete native two-way voice model. It may still be usable through an appropriate hybrid/pipeline composition if the required components are configured.

## 6. Voice mode selection

The user-facing configuration should support three preferences:

- **Auto** — select the best fully configured mode supported by the selected model and available services.
- **Native Real-Time Voice** — require a compatible native voice capability; report a clear error if unavailable.
- **Pipeline Voice** — use the configured STT, conversation, and TTS components.

Auto mode may fall back from native real-time voice to pipeline voice only when every required pipeline component is configured and compatible. It must never silently select an incomplete path. The active mode and fallback reason should be observable in diagnostics.

The selected AI provider/model and the voice execution mode are separate configuration dimensions.

## 7. Provider independence and composition

The architecture must permit:

- One provider to implement the complete native real-time path.
- One provider/model to perform text inference with separate STT and TTS services.
- STT, LLM, and TTS to come from different providers.
- Future local STT, LLM, or TTS components behind the same interfaces.

C0 will validate only a deliberately narrow initial provider/model configuration. Multi-provider orchestration and a full provider marketplace are not C0 acceptance requirements.

## 8. Device and firmware constraints

- Preserve the existing StackChan audio hardware abstraction and interaction behavior wherever possible.
- Do not rewrite the XiaoZhi service path to implement Direct Cloud AI.
- Keep provider-specific transport, payload, and session logic inside adapters.
- Validate memory use, audio buffering, task priorities, watchdog behavior, reconnect handling, and latency on the actual ESP32-S3/CoreS3 device.
- Do not assume that a desktop/API prototype proves feasibility on the device.
- Keep secrets out of source code, logs, and ordinary configuration exports. Credential provisioning and storage require a separate security design and review.
- Do not enable or change eFuses, Secure Boot, flash encryption, or OTA behavior as incidental work in this architecture decision.

## 9. C0 implementation sequence

1. **C0.0 — Baseline inspection:** create an isolated C0 branch from the B2 baseline; inspect existing audio, application, worker, service, and configuration boundaries before editing firmware.
2. **C0.1 — Interface and capability design:** define the common session contract, capability representation, mode selection, and error model.
3. **C0.2 — Initial provider connection:** select one provider/model and implement authenticated transport and credential handling.
4. **C0.3 — Native real-time adapter:** implement and validate the native path if the selected provider/model supports it.
5. **C0.4 — Pipeline path:** implement STT → conversation inference → TTS using available compatible services.
6. **C0.5 — Hardware integration:** integrate both paths with the existing audio I/O and StackChan interaction states.
7. **C0.6 — Validation:** test mode selection, unsupported capabilities, fallback, cancellation, reconnect, repeated turns, resource use, and regression of XiaoZhi behavior.
8. **C0.7 — Release preparation:** produce reproducible CI artifacts, checksums, hardware acceptance results, and recovery instructions.

The implementation order may be adjusted after source inspection and provider API feasibility checks. The architecture must retain both modes even if one mode is delivered after the other.

## 10. C0 acceptance principles

C0 is not complete merely because interfaces compile or settings screens display both modes. Acceptance requires real end-to-end provider inference and real audio on Qubito.

The validation record must identify which native and pipeline configurations were actually tested. Any unsupported or unimplemented mode must be explicitly marked as such.

At minimum, tests must cover:

- Real authenticated provider/model inference.
- Real microphone capture and speaker playback.
- Multiple consecutive conversation turns.
- Correct mode selection for supported and unsupported capabilities.
- No silent fallback to an incomplete pipeline.
- Clear behavior for provider disconnect, timeout, and authentication failure.
- Memory/audio stability and reconnect behavior.
- Preservation of original face, motion, display, servo, Wi-Fi, and XiaoZhi behavior.

## 11. Scope boundaries

**In scope:** dual-mode architecture, common session abstraction, capability-driven selection, provider adapters, one initial provider/model integration, and incremental validation of both voice modes.

**Deferred:** multi-provider product experience, dynamic model discovery, general agent orchestration, full Local AI Gateway implementation, advanced voice/personality marketplace, and broad provider-specific optimization.

## 12. Decisions still open

- Initial provider and model for C0.
- Whether the first validated end-to-end path is native real-time or pipeline.
- Exact STT and TTS services for the pipeline path.
- Credential provisioning and secure storage design.
- Final C++ interface signatures and task ownership after B2 source inspection.
- Whether Auto mode should prefer native voice or another policy when both paths are available (initial recommendation: prefer native real-time when all required capabilities are verified, otherwise use a fully configured pipeline).

## 13. Baseline protection

B2 remains the frozen, known-good firmware baseline. This document is committed on a separate C0 architecture branch. No B2 firmware source, release artifact, tag, or firmware release commit is modified by this decision. Pilot is out of scope and must not be modified.

---

**Decision summary:** Qubito supports Native Real-Time Voice and Pipeline Voice as independent, provider-agnostic execution modes, selected using verified capabilities and sharing a common session and audio hardware interface.

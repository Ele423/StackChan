# C0 Direct Cloud AI integration plan

Base: frozen B2 release bce6eb161620ccdc50f017654a5f42bd7c05551c. Work only on qubito-c0-direct-cloud. Preserve XiaoZhi and Pilot; no device flashing without separate approval.

## Source review
- ai_service_settings.cpp loads the versioned qubito_ai/config_v2 record, defaults to XiaoZhi, and retains legacy B1 metadata. Direct Cloud configuration is not a credential store.
- ai_service_runtime.cpp currently initializes a provider selected by ai_service_factory.cpp. Its provider selection is build-time (MockA, MockB, XiaoZhi), not the persisted AIServiceType.
- main.cpp calls GetHAL().startXiaozhi(); hal.cpp starts the StackChan update task and calls hal_bridge::start_xiaozhi_app(). Do not assume the mock runtime is the live audio path.
- XiaoZhi owns its audio and connection lifecycle; its adapter does not expose raw audio frames. Inspect the bridge and codec ownership before changing capture/playback.
- The B2 settings UI selects a service and provider but does not establish a cloud session.

## First provider proposal
Google Gemini Live 1 (gemini-live-1), subject to account availability and physical validation. Google's Live API documentation describes BidiGenerateContent over WebSocket and 16 kHz PCM16 little-endian input / 24 kHz PCM16 little-endian output. Confirm the model and protocol at implementation time. See https://ai.google.dev/gemini-api/docs/live-api and https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket . No API key in source, logs, CI artifacts or ordinary settings; design provisioning separately. Device storage protection must be assessed before using real credentials.

## Incremental work
1. Resolve persisted service selection to runtime implementation; fail explicitly for unsupported or unconfigured services. Preserve default XiaoZhi behavior and do not start two audio owners.
2. Define provider configuration and secure credential provisioning; validate model and endpoint.
3. Implement Gemini adapter: TLS WebSocket, setup acknowledgement, paced PCM input, output resampling, interruption and session/error handling. Do not assume XiaoZhi Opus frames can be sent directly.
4. Connect existing avatar and motion events without replacing the UI or XiaoZhi path.
5. CI build and host tests, then separately approved device tests for voice, switching, persistence and failure recovery. CI alone does not validate physical behavior.

Local AI Gateway and other providers remain out of scope. B2 is not to be modified.

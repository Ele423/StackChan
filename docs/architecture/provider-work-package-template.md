# Provider Work Package — Template

> Copy this document for each provider. Replace bracketed fields. Keep historical test IDs unchanged and record the PIVF version used.

## 1. Package identity

- **Provider:** [name]
- **Model:** [exact model identifier]
- **API surface/version:** [exact API]
- **SDK/protocol version:** [version]
- **Endpoint/region:** [endpoint/region]
- **PIVF version:** [e.g. 1.0]
- **Provider package revision:** [revision]
- **Target device:** [CoreS3/StackChan hardware revision]
- **Target firmware branch/commit:** [branch and commit]
- **Owner/reviewer:** [names or roles]
- **Status:** [qualification / design / desktop proof / device integration / validation / released]

## 2. Intended scope and product experience

- **User-visible service label:** Direct Cloud AI
- **Intended voice mode:** [Native Real-Time Voice / Pipeline Voice / other explicitly scoped mode]
- **Required modalities:** [audio input/output, text input/output]
- **Required behaviors:** [multi-turn, VAD, interruption, reconnect, etc.]
- **Out of scope:** [explicit exclusions]
- **Known product constraints:** [latency, language, privacy, cost, service availability]

## 3. Provider qualification

| Topic | Finding | Evidence/source | State (Unknown/Documented/Configured/Verified) | Risk/action |
|---|---|---|---|---|
| API/model availability | | | | |
| API surface/version | | | | |
| SDK/protocol | | | | |
| Authentication/token | | | | |
| Credential lifecycle | | | | |
| Privacy/security | | | | |
| Rate limits/quotas | | | | |
| Cost/session limits | | | | |
| Endpoint/region/TLS | | | | |
| Device feasibility | | | | |

## 4. Capability matrix

For every row, state Supported / Unsupported / Unknown, verification state, evidence level, exact configuration and limitations.

| Capability | Support | Verification state | Evidence level | Evidence reference | Limitation/notes |
|---|---|---|---|---|---|
| Native real-time session | | | | | |
| Audio input | | | | | |
| Audio output | | | | | |
| Text input/output | | | | | |
| STT | | | | | |
| Conversation inference | | | | | |
| TTS | | | | | |
| Streaming input | | | | | |
| Streaming output | | | | | |
| VAD/turn detection | | | | | |
| Session continuity | | | | | |
| Interruption/cancellation | | | | | |
| Reconnect/resumption | | | | | |
| Audio formats/framing | | | | | |
| Authentication/transport | | | | | |
| Resource/operational limits | | | | | |

### 4.1 Mode readiness decision

- **Selected mode:** [Native / Pipeline]
- **Readiness:** [Ready / Not Ready / Conditional]
- **Required verified capabilities:** [list]
- **Unsupported capabilities accepted by product scope:** [list and rationale]
- **Unknowns/blockers:** [list]
- **Decision and reviewer:** [record]

## 5. Architecture and adapter design

- Common session lifecycle/event mapping: [reference]
- Provider transport/protocol boundary: [reference]
- Authentication and token lifecycle: [reference]
- Audio format conversion: [reference]
- AudioService route lease and ownership: [reference]
- Queue/backpressure strategy: [reference]
- Turn identity, event ordering and cancellation: [reference]
- Error mapping/retry behavior: [reference]
- Shutdown and cleanup ordering: [reference]
- UI/application-context updates: [reference]
- Security/logging controls: [reference]
- Deviations from C0/C0.1: [none, or separate decision record]

## 6. Test applicability plan

Use the PIVF catalogue. Add provider-specific tests with IDs `P-<PROVIDER>-nn`.

| Test ID | Classification (U/C/P) | Applicable? | Required evidence level | Existing evidence reference | Planned action |
|---|---|---|---|---|---|
| [ID] | | | | | |

### 6.1 Historical evidence mapping

| Historical test ID | Original result | PIVF test ID(s) | Evidence reference | Reuse / targeted retest / invalidated | Rationale |
|---|---|---|---|---|---|
| | | | | | |

## 7. Test results

| Test ID | Procedure version | Environment/configuration | Outcome | Evidence level | Evidence reference | Limitations / follow-up |
|---|---|---|---|---|---|---|
| | | | | | | |

Use only these outcomes: Pass, Fail, Partial, Blocked, Not Applicable, Not Yet Tested.

For every Partial result, state what passed, what remains unproven, whether it blocks release, and the smallest targeted follow-up.

## 8. Known issues and risk disposition

| ID | Issue/risk | Severity/impact | Evidence | Mitigation | Release disposition | Owner |
|---|---|---|---|---|---|---|
| | | | | | | |

## 9. Device and regression record

- Firmware build commit/configuration: [reference]
- Toolchain/build environment: [reference]
- CoreS3 device/hardware revision: [reference]
- AudioService capture/playback evidence: [reference]
- Heap/PSRAM/task stack/CPU/queue/watchdog measurements: [reference]
- Multi-turn and silence behavior: [reference]
- Cancellation/interruption: [reference]
- Reconnect/failure recovery: [reference]
- Extended/repeatability test: [reference]
- XiaoZhi selectable and regression results: [reference]
- Display/face/servo/Wi-Fi/wake-word regression: [reference]

## 10. Release record

- Firmware artifact: [path/reference]
- SHA-256: [checksum]
- Source commit: [commit]
- Build command and configuration: [reference]
- Build provenance: [reference]
- Credential provisioning instructions: [reference; no secrets]
- Setup/configuration instructions: [reference]
- Recovery/rollback instructions: [reference]
- Known limitations: [list]
- Release acceptance exceptions and approvals: [list]

## 11. Completion decision

- **PIVF gates completed:** [0–7]
- **Universal tests:** [summary]
- **Required capability tests:** [summary]
- **Provider-specific tests:** [summary]
- **Release readiness:** [Ready / Not Ready / Conditional]
- **Open blockers:** [list]
- **Accepted limitations:** [list]
- **Reviewer decision:** [decision/date]

## 12. Architecture status review

- What did this provider validate about the common architecture?
- Which assumptions were disproved or narrowed?
- Which provider-specific behaviors should remain inside this adapter?
- Which findings should change the common framework?
- Impact on the next provider and roadmap:
- Decision: proceed / revise PIVF / resolve blocker / change roadmap

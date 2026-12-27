# Qubito — Overall Architecture Status and Phase Roadmap

**Status:** Living architecture and roadmap control record  
**Current planning phase:** C1  
**Current branch:** `qubito-c1-provider-framework`  
**Last reviewed:** 2026-12-27

---

## 1. Purpose

This is the cross-phase architecture status record for Qubito. It is reviewed and updated at the beginning, during major decision points, and at the completion of every phase.

It is intentionally a living plan. The roadmap may change as implementation evidence, provider capabilities, hardware constraints, or product priorities become clearer. A change is acceptable when its rationale, evidence, impact, and decision are recorded.

This record is not a substitute for detailed phase plans, provider test reports, or release records. It provides the overall view and points to the authoritative documents for detail.

## 2. Architecture principles that remain in force

1. **B2 is frozen.** It remains the known-good configuration/UI baseline and is not modified by subsequent work.
2. **Pilot is protected.** Pilot is not a development target.
3. **XiaoZhi remains a first-class service.** Its existing service path and StackChan behavior are preserved; new providers are added alongside it, not by replacing it.
4. **Direct Cloud AI is a distinct service choice.** It connects StackChan to a selected cloud provider through provider-specific adapters.
5. **Local AI Gateway is a separate future service path.** It is not synonymous with a direct provider adapter.
6. **Provider-independent voice architecture is retained.** Native Real-Time Voice and Pipeline Voice are separate modes, selected according to verified capabilities and configuration.
7. **One active StackChan AI Service/session at a time.** The endpoint does not become a multi-agent orchestrator. Future multi-provider/agent orchestration belongs in Qubito Gateway.
8. **Hardware audio ownership is preserved.** Provider adapters use the defined AudioService handoff and do not create competing microphone or speaker owners.
9. **Evidence drives status.** Desktop proof, firmware build proof, and actual device validation are distinct evidence levels.
10. **Roadmap is adaptable but traceable.** Changes are recorded rather than silently overwriting prior decisions.

## 3. Overall roadmap

| Phase | Focus | Intended outcome | Status |
|---|---|---|---|
| B2 | Configuration/UI foundation | Frozen known-good service-selection foundation | Complete / protected |
| C0.x | Voice architecture and Gemini exploration | Architecture, common contracts, feasibility work, experiments, and evidence | Prior work; evidence is being consolidated for C1 |
| **C1** | PIVF development + Gemini Live | PIVF v1.0 and working Gemini Live as Direct Cloud AI on Qubito | Current planned phase |
| C2 | Apply PIVF to OpenAI Realtime | Working second provider and evidence-based framework validation/improvement | Planned; subject to C1 exit review |
| C3 | Apply PIVF to a third provider | Working third provider and broader proof of framework reuse | Planned; provider to be selected later |
| Phase D | Qubito Local AI Gateway | Gateway connection, provider routing, and later multi-provider/agent orchestration | Deferred |

C2 and C3 are both provider-delivery phases and framework-validation phases. Phase D is a separate architecture workstream.

## 4. Current architecture status snapshot — C1 entry

This is an initial planning snapshot based on the existing C0 architecture/design and provider-feasibility records. It is not a claim that the Gemini device implementation is complete.

| Area | Current status | Notes / next action |
|---|---|---|
| B2 configuration/UI baseline | Complete; frozen | Preserve source, release artifacts, and known-good behavior |
| XiaoZhi service path | Existing path preserved in C0 integration | Continue regression checks when adding Direct Cloud AI |
| Direct Cloud AI service selection/runtime boundary | C0 foundation exists | C1 must deliver a working provider behind this path |
| Local AI Gateway selection boundary | Reserved, not implemented | Keep deferred to Phase D |
| Provider-independent voice architecture | Designed in C0 / C0.1 | Preserve accepted session, capability, mode, and audio ownership contracts |
| Gemini desktop/API feasibility | T01–T13 passed at desktop scope; T14 and T15.1 partial; T15.2 direct multi-turn voice demonstrated and user-accepted; T16 accepted by reuse of T15.2 evidence | Preserve evidence and limitations; see C1 entry evidence review |
| Gemini CoreS3 transport/security | Not tested in reviewed C0.2 ledger (T26–T28, T33–T34); device enrollment remains open | Resolve WSS/TLS, device authentication, token lifecycle, and resource measurements |
| Gemini Direct Cloud AI firmware integration | Not yet demonstrated on Qubito hardware; AudioService/device tests T29–T32 remain untested | C1 delivery requirement |
| Gemini device voice acceptance | Not established; T35–T39 integration/regression tests not tested in C0.2; T17 interruption remains in progress | C1 must close applicable desktop and device acceptance gaps |
| PIVF | v1.0 workflow and test catalogue drafted; provider work-package template created | Review against C0/C0.1 and execute through Gemini package; multi-provider reusability is not yet proven |
| OpenAI provider | Not started | C2 |
| Third provider | Not selected | Select through C3 qualification |
| Qubito Gateway | Deferred | Phase D |

### Evidence reconciliation note

C0.x work spans multiple documents, branches, scripts, and later experiments. Before using any test result as a C1 acceptance result, reconcile it against the original test output, environment, code version, and the relevant acceptance criterion. Preserve the original result and date. Do not downgrade or upgrade a result based on memory or a related test alone.


### C1 entry evidence review

The detailed reconciliation is recorded in [C1-entry-C0x-evidence-review.md](C1-entry-C0x-evidence-review.md). Key distinctions for the current snapshot:
- T01–T13 are passed at desktop/API scope.
- T14 and T15.1 are partial; their demonstrated portions and remaining gaps are preserved.
- T15.2 demonstrated direct real-time multi-turn conversation in the later user-accepted run; T16 is accepted by reuse of that evidence, not a separate run. Echo/false-turn behavior and unsolicited post-turn output during silence remain known issues.
- T17 is in progress; syntax checks and harness changes do not establish successful barge-in.
- T18–T20 are not tested; T21 is partial; T22–T24 are not tested; T25 remains an open API/model decision.
- T26–T39 remain not tested in the reviewed C0.2 hardware/integration ledger.

C1 entry review is complete and PIVF v1.0 is now drafted. See [PIVF-v1.0.md](PIVF-v1.0.md) and [provider-work-package-template.md](provider-work-package-template.md). The framework remains a C1 working baseline pending review and execution against the Gemini provider package; reuse across providers will be demonstrated only in C2/C3. The working Gemini Direct Cloud AI device outcome remains unproven until the CoreS3, security, AudioService, hardware, and regression gates pass.

## 5. Architecture status review cadence

Update this record at four points in every phase:

### A. Phase entry
- Confirm the protected baseline and inherited architecture decisions.
- Record current phase scope and intended outcomes.
- Snapshot status of all major architecture areas.
- Identify assumptions, dependencies, risks, and unresolved decisions.
- Confirm whether the previous phase's exit criteria were met or explicitly waived.

### B. During the phase
Update when any of the following occurs:
- A major technical assumption is confirmed or disproved.
- A provider capability or device constraint changes the design.
- A test reveals an architectural gap.
- A security, privacy, resource, or reliability concern changes the approach.
- Scope, sequencing, or provider selection changes.
- A decision affects another phase or a protected baseline.

### C. Phase exit
- Record deliverables and acceptance status.
- Record what is complete, partial, blocked, deferred, or dropped.
- Update architecture diagrams/contracts if decisions changed.
- Reassess the next phase and its assumptions.
- Recommend Proceed, Proceed with conditions, Replan, or Hold.

### D. Before the next phase begins
- Carry forward only the latest accepted decisions.
- Create the next phase's entry snapshot.
- Preserve previous snapshots as historical records.

## 6. Standard phase status template

Copy this section for each new phase review.

### Phase [ID] — [Name]

**Review date:**  
**Review point:** Entry / Mid-phase / Exit  
**Overall status:** Not started / In progress / At risk / Blocked / Complete  
**Recommendation:** Proceed / Proceed with conditions / Replan / Hold

**1. Intended outcomes**
- 

**2. Deliverables and acceptance**
| Deliverable | Status | Evidence | Gap / action |
|---|---|---|---|
| | | | |

**3. Architecture area status**
| Area | Status | Change since previous review | Impact |
|---|---|---|---|
| Protected baseline / XiaoZhi | | | |
| Direct Cloud AI / providers | | | |
| Voice modes / common interfaces | | | |
| Audio ownership / hardware | | | |
| Security / credentials / privacy | | | |
| Local AI Gateway | | | |
| UI / device interaction | | | |
| Build / release / recovery | | | |

**4. Decisions made or changed**
| Decision | Previous position | New position | Rationale / evidence | Affected phases |
|---|---|---|---|---|
| | | | | |

**5. Risks, assumptions, and unresolved questions**
- 

**6. Scope changes**
- Added:
- Removed:
- Deferred:
- Re-sequenced:

**7. Next-phase recommendation**
- 

## 7. C1-specific architecture review checkpoints

C1 must review the overall architecture at these points:

1. **C1 entry:** confirm C0.x evidence inventory, protected baselines, and inherited architecture contracts.
2. **After PIVF v1.0 draft:** verify the framework generalizes beyond Gemini and does not encode Gemini-specific behavior as universal.
3. **After Gemini CoreS3 feasibility/security decision:** confirm device transport, authentication, audio, memory, and resource constraints support the intended implementation.
4. **Before device integration/release:** review any architecture deviations, hardware risks, regression status, and recovery readiness.
5. **C1 exit:** record PIVF maturity, Gemini provider acceptance, outstanding limitations, and whether OpenAI remains the appropriate C2 validation provider.

## 8. Change-control rules

For each material roadmap or architecture change, record:

- Change ID and date.
- Triggering evidence or reason.
- Previous decision/plan.
- Proposed and accepted new decision.
- Rationale and alternatives considered.
- Impact on architecture contracts, firmware, tests, security, and release.
- Impact on C1/C2/C3/Phase D sequencing and deliverables.
- Required document, code, test, and release updates.

Do not silently rewrite historical phase plans or test results. Mark superseded decisions as superseded and link to the newer decision.

## 9. Current C1 recommendation

Proceed with C1 as defined in `C1-provider-framework-and-gemini-plan.md`:

- Extract PIVF from C0.x experience.
- Reconcile existing Gemini evidence instead of restarting tests.
- Use PIVF to complete Gemini Live as the first working Direct Cloud AI provider on Qubito.
- Review the overall architecture at the defined C1 checkpoints.
- At C1 exit, reassess whether C2 should proceed with OpenAI Realtime or whether evidence justifies adjusting the provider sequence or scope.

**Planning principle:** The architecture is governed by stable decisions and explicit change records—not by an inflexible phase sequence. Each phase must leave behind an updated, evidence-based view of the whole Qubito system.

---

## 10. Phase C1 — Mid-Phase Review (Checkpoint #3: AudioService Hardening & T25/T28 Lock)

- **Review date:** 2026-12-27
- **Review point:** Mid-phase (C1 Checkpoint #3)
- **Overall status:** In progress
- **Recommendation:** Proceed to PR #4 (CoreS3 Gemini Live firmware transport & voice adapter)

### 1. Intended outcomes verified in this checkpoint
- Close all three C1 `AudioService` lifecycle findings and add CoreS3 AEC capture + native 24 kHz playback + `Application` external-mode arbitration without altering XiaoZhi or original StackChan personalities/motions.
- Lock the Gemini Live API/model contract (T25) and device authentication/ephemeral-token architecture (T28) for both local LAN (Mac/`superPi`) and Cloud Run deployment.

### 2. Deliverables and acceptance
| Deliverable | Status | Evidence | Gap / action |
|---|---|---|---|
| PR #2: Hardened `AudioService` & `Application` patches + C0.1 `VoiceModeRouter` + CTest | Complete (E3) | Merged to `qubito-c1-provider-framework` @ `9761cc3`; CI `#52057954928` passed (`3,824,224` bytes, 26% app partition free, `4/4` host tests) | E4 physical CoreS3 runtime validation pending (T29–T32, T35–T39) |
| PR #3: T25 API/model lock & T28 minimal auth-only token issuer (`services/token-issuer/`) | Complete (E1/Unit) | Python stdlib server, `Dockerfile` (Cloud Run ready), `12/12` unit/HTTP tests, optional desktop smoke test, CI workflow | CoreS3 NVS device-credential boundary & live E4 token fetch pending in PR #4 |
| PR #4: CoreS3 Gemini Live WSS/TLS client & `GeminiLiveAdapter` | Next | Not yet implemented | Implement over `esp-ml307` HTTP/WS + `cJSON` + hardened `AudioService` route |

### 3. Architecture area status
| Area | Status | Change since C1 entry | Impact |
|---|---|---|---|
| Protected baseline / XiaoZhi | Protected & intact | B2 (`bce6eb16`), Pilot, Backup A0/A untouched; StackChan face/emotions/motions preserved in `external_service_mode_` | Zero regression risk to frozen baselines |
| Direct Cloud AI / providers | Ready for adapter implementation | T25 locked to `models/gemini-live-1` (`v1beta` `BidiGenerateContentConstrained`); T28 token issuer built | Unblocks PR #4 firmware client |
| Voice modes / common interfaces | Advancing | `VoiceModeRouter` implemented & unit-tested; explicit AudioService route lease & turn IDs hardened | C0.1 contracts enforced at compile & test time |
| Audio ownership / hardware | Hardened (E3) | Shared `AfeAudioEngine` AEC tap + native 24 kHz CoreS3 playback + 16-slot bounded external playback queue | Eliminates resampling overhead & mitigates acoustic echo (G-06) |
| Security / credentials / privacy | Designed & issuer implemented | Long-lived `GEMINI_API_KEY` strictly server-side in `services/token-issuer/`; constant-time per-device bearer tokens + rate limiting; ephemeral tokens RAM-only on CoreS3 | Satisfies C0.2 security invariant; never proxies audio |
| Local AI Gateway | Deferred (Phase D) | Explicitly separated from minimal auth-only token issuer; planned for follow-on Phase D work | Prevents conflating token minting with media/agent gateway |
| UI / device interaction | Preserved | Non-intrusive `app.Alert` on unsupported service; existing avatar/servos/display untouched | Preserves original StackChan UX |
| Build / release / recovery | Green CI (E3), no flash | Clean ESP-IDF 6.1.1 CoreS3 build + host tests + token-issuer tests in CI; no flashing performed | Safe to continue to PR #4 |

### 4. Decisions made or changed (Change Control)
| Change ID / Decision | Previous position | New position | Rationale / evidence | Affected phases |
|---|---|---|---|---|
| **C1-CHG-01 (T25, 2026-12-27):** Gemini Live API & Model Lock | Open between desktop-tested `gemini-3.8-live` (`v1alpha`) and `gemini-live-1` (`v1beta`) | **Locked:** `models/gemini-live-1` on `v1beta` (`POST /v1beta/auth_tokens`, `BidiGenerateContentConstrained`, `Authorization: Token <token>`, 16 kHz in / 24 kHz out) | GA status (Free & Paid tiers), stable `v1beta` constrained ephemeral-token endpoint, 24 kHz output matches CoreS3 AW88298 codec natively without resampling | C1 (firmware & issuer) |
| **C1-CHG-02 (T28, 2026-12-27):** Token Issuer Hosting & Device Auth | Open design | **Locked:** Single stdlib Python auth-only issuer (`services/token-issuer/`) supporting **both** local LAN (Mac/`superPi`) and Google Cloud Run (`Dockerfile`), authenticated via per-device bearer tokens (`hmac.compare_digest` + rate limit), zero media proxying | Supports immediate local development while staying cloud-portable when moving work off LAN; cleanly distinct from Phase D Local AI Gateway | C1 (direct cloud); Phase D remains separate |

### 5. Risks and next focus
- Raw `gemini-live-1` audio output MIME verification (`G-09`) can be checked via `services/token-issuer/smoke_test_gemini_live.py` and will be validated directly in PR #4 CoreS3 parsing.
- Physical CoreS3 TLS/SNTP, heap/PSRAM/stack/watchdog (`T26–T34`), barge-in (`T37`), and XiaoZhi/StackChan regression (`T35`, `T39`) remain **E4 gates** before any release claim.

# Qubito C1 — Provider Integration Framework and Gemini Live Delivery Plan

**Status:** C1 planning baseline  
**Branch:** `qubito-c1-provider-framework`  
**Predecessor:** C0.x Gemini architecture, feasibility, implementation experiments, and validation evidence  
**Protected baseline:** B2 remains frozen; Pilot remains untouched  
**Primary outcome:** A working Gemini Live implementation selectable as the StackChan **Direct Cloud AI** provider, delivered using a reusable Provider Integration & Validation Framework (PIVF).

---

## 1. Purpose and milestone definition

C0.x established the initial provider-independent voice architecture and accumulated real engineering experience through Gemini Live investigation, desktop experiments, interface design, and validation.

C1 uses that experience to create a repeatable provider integration methodology and applies the methodology to deliver the first complete Direct Cloud AI provider.

C1 is therefore both:
1. **Framework development:** derive and document PIVF from C0.x evidence and lessons.
2. **Provider delivery:** use PIVF to complete, integrate, and validate Gemini Live on Qubito StackChan.

C1 is not a restart of C0.x, and it is not documentation-only. Existing valid implementation and test evidence must be reused. Tests are repeated only when evidence is missing, stale, invalidated by a relevant change, or insufficient for the agreed acceptance criteria.


## 1A. C1 entry evidence baseline

The authoritative pre-PIVF reconciliation is `C1-entry-C0x-evidence-review.md`. It distinguishes desktop/API results, partial desktop streaming/VAD results, direct multi-turn voice evidence, unresolved behavior anomalies, open API/security decisions, and untested CoreS3/device integration. Do not repeat completed tests merely to populate the framework; map existing evidence to PIVF and test only identified gaps or invalidated results.

The PIVF v1.0 framework is now drafted in [`PIVF-v1.0.md`](PIVF-v1.0.md), with the reusable provider package in [`provider-work-package-template.md`](provider-work-package-template.md). These documents define the workflow, capability model, evidence levels, test catalogue, result vocabulary, retest policy, and C0.x evidence mapping. The framework is a C1 working baseline; its reusability remains to be demonstrated by later provider applications in C2/C3.

## 2. Relationship to the overall roadmap

| Phase | Purpose | Expected outcome |
|---|---|---|
| C0.x | Establish the provider-independent voice architecture and investigate/experiment with Gemini | Architecture, interfaces, feasibility findings, implementation experiments, and evidence |
| **C1** | Build PIVF from C0.x and use it for Gemini Live | **PIVF v1.0 plus working Gemini Live Direct Cloud AI provider on Qubito** |
| C2 | Apply PIVF to OpenAI Realtime and evaluate framework reusability | Working OpenAI provider plus evidence-based PIVF improvements |
| C3 | Apply the improved PIVF to a third provider | Working third provider and demonstrated framework generality |
| Phase D | Integrate the Qubito Local AI Gateway | Gateway connectivity, provider routing, and later multi-provider/agent orchestration |

C2 and C3 validate the framework using different providers. They are not simply feature additions to Gemini. The third provider will be selected during its qualification work rather than assumed now.

Phase D is intentionally separate from C1–C3. The Qubito Gateway is not treated as another direct cloud provider.

## 3. C1 workstreams

### Workstream A — Establish PIVF v1.0

Use C0.x source documents, implementation history, test scripts, logs, measurements, decisions, and known issues as the evidence base.

PIVF v1.0 must define:

1. **Provider qualification**
   - Provider, API surface/version, model, endpoint, SDK/protocol, service availability, and feasibility.
   - Authentication, credential lifecycle, privacy, rate limits, cost considerations, and operational constraints.
   - Desktop versus device feasibility and explicit unknowns.

2. **Capability mapping**
   - Native Real-Time Voice and Pipeline Voice as distinct execution modes.
   - Text/audio input and output, streaming, transcription, VAD/turn handling, interruption, continuity, reconnect, and supported audio formats.
   - Capability status: Unknown, Documented, Configured, or Verified.
   - Distinguish universal requirements, capability-dependent requirements, and provider-specific requirements.

3. **Adapter and integration design**
   - Conformance to the existing provider-independent session and audio contracts.
   - Provider-specific transport, authentication, payload conversion, event mapping, errors, cancellation, and session lifecycle remain behind the adapter boundary.
   - No provider may bypass AudioService hardware ownership or create a competing microphone/speaker path.
   - Provider selection and voice-mode selection remain separate dimensions.

4. **Standard implementation workflow**
   - Qualification → capability mapping → adapter design → desktop proof → device integration → validation → release.
   - Define entry/exit criteria and required evidence for each stage.

5. **Reusable test catalogue**
   - Common tests applicable to every provider.
   - Capability tests selected according to verified provider capabilities.
   - Provider-specific tests for unique API, authentication, transport, or model behavior.
   - Preserve existing C0 test IDs and evidence where practical; do not renumber or relabel historical results merely to fit the framework.

6. **Acceptance and release criteria**
   - Define Pass, Fail, Partial, Blocked, Not Applicable, and Not Yet Tested.
   - Define what constitutes desktop proof, device proof, regression acceptance, and release readiness.
   - A provider capability is not considered device-verified based solely on API documentation or desktop tests.

7. **Standard provider work package**
   - Assessment, capability matrix, integration design, test plan, test results/evidence, known limitations, and completion record.
   - Provide a template that can be copied for C2 and C3.

### Workstream B — Apply PIVF to Gemini Live

Gemini is Provider 1 and the reference application of PIVF.

1. Build a C0.x evidence inventory:
   - Existing architecture decisions and interface contracts.
   - Existing source branches, code, test scripts, logs, measurements, and artifacts.
   - Tests already passed, partially passed, failed, blocked, or not yet executed.
   - Known anomalies, unresolved questions, and changes since each test was run.

2. Create the Gemini provider work package using the PIVF template.

3. Map existing C0.x tests to the PIVF catalogue:
   - Retain valid evidence and its original date/environment.
   - Identify gaps against the C1 acceptance criteria.
   - Run only the missing or invalidated tests.
   - Do not infer a pass from a related test or from a successful desktop demonstration.

4. Complete remaining Gemini provider feasibility and security decisions:
   - Confirm the selected Gemini API surface, model, and protocol.
   - Complete the credential/token provisioning design.
   - Validate transport, TLS, resource use, and error/recovery behavior on CoreS3.
   - Keep long-lived provider secrets out of firmware.

5. Complete the Gemini Live adapter and audio integration:
   - Follow the C0.1 common session, capability, and AudioService ownership contracts.
   - Preserve the existing XiaoZhi path as a first-class service.
   - Preserve StackChan display, face, motion, servo, Wi-Fi, wake-word, and interaction behavior.
   - Keep the service label **Direct Cloud AI**.

6. Validate Gemini Live on Qubito hardware using the applicable common and native real-time voice tests:
   - Connection and authentication.
   - Live microphone capture and streaming.
   - Provider audio response and local playback.
   - Multiple conversational turns.
   - Silence/end-of-turn behavior.
   - Interruption/barge-in and cancellation.
   - Disconnect, reconnect, timeout, expired credentials, and error handling.
   - Extended/repeated sessions and resource stability.
   - XiaoZhi selection and regression behavior.
   - Record all limitations and any capability not verified.

7. Produce the C1 firmware/release record, reproducible build artifact, checksum, test evidence, configuration/recovery instructions, and known-issues list.

## 4. PIVF classification rules

Every framework requirement and test must be classified as one of:

- **Universal:** required for every provider integration.
- **Capability-dependent:** required only when the provider claims/supports the relevant capability or when that capability is part of the target product acceptance.
- **Provider-specific:** required because of a particular provider's API, protocol, model, authentication, or operational behavior.

A provider is not failed for a capability it does not offer unless that capability is explicitly part of the intended product requirement. Unsupported capabilities must be disclosed and must not be silently simulated or substituted.

PIVF must not encode Gemini-specific behavior as a universal rule. Gemini is the first reference implementation, not the definition of all providers.

## 5. C1 deliverables

### D1 — PIVF v1.0
- Provider integration standard and lifecycle.
- Capability model and capability matrix template.
- Reusable test catalogue and test-result schema.
- Acceptance and release criteria.
- Provider work-package template.
- Framework usage instructions.

### D2 — Gemini Live provider package
- Gemini provider assessment and capability matrix.
- Gemini adapter/integration design.
- Test plan and traceable test results.
- Known issues and limitations.
- Credential/configuration and recovery instructions.
- Completion and release record.

### D3 — Working C1 firmware
- Gemini Live selectable as **Direct Cloud AI** on Qubito.
- End-to-end voice conversation works on the actual device for the accepted configuration.
- XiaoZhi remains selectable and its existing behavior is preserved.
- Release artifact, checksum, build provenance, and hardware acceptance evidence are recorded.

### D4 — C1 architecture status review
- Updated overall architecture status snapshot.
- Decisions made or changed during C1.
- Impact on C2, C3, and Phase D.
- Explicit next-phase recommendation.

## 6. C1 completion criteria

C1 is complete only when all of the following are satisfied:

1. PIVF v1.0 is documented, internally consistent with the accepted C0 architecture, and usable as the starting procedure for another provider.
2. The Gemini provider work package has been executed using PIVF, with traceable evidence.
3. Gemini Live works end-to-end on Qubito StackChan as a selectable Direct Cloud AI provider for the agreed configuration.
4. Applicable device acceptance tests pass; partial, blocked, failed, and not-applicable tests are explicitly recorded and justified.
5. XiaoZhi and the protected B2 baseline remain intact; regression evidence is recorded.
6. Firmware release artifact, checksum, build provenance, setup/recovery instructions, and known limitations are documented.
7. The C1 overall architecture status review is completed and recommends whether to proceed to C2, adjust the roadmap, or resolve a blocker first.

## 7. Protection and change control

- B2 remains the frozen known-good baseline. Do not amend its release commit or artifacts.
- Pilot remains untouched.
- Preserve existing C0.x records and historical evidence. C1 may reference and summarize them but must not rewrite history.
- Do not flash experimental work outside an explicitly approved device-validation step with a verified recovery path.
- Any change to the accepted C0.1 architecture contracts must be documented with rationale, impact, and approval before implementation.
- Roadmap changes are allowed. Record the previous plan, new decision, reason/evidence, affected phases, and resulting actions in the overall architecture status record.
- A phase plan is a controlled baseline, not an immutable promise. Changes must be explicit and traceable.

## 8. C1 working sequence

1. Inventory and reconcile C0.x artifacts and evidence.
2. Draft PIVF v1.0 from the actual C0.x experience.
3. Review PIVF against the accepted C0 architecture and C0.1 contracts.
4. Create the Gemini provider work package and map all existing tests.
5. Identify and close Gemini implementation, security, and validation gaps.
6. Complete Qubito device integration and acceptance.
7. Produce the C1 firmware release and completion record.
8. Update the overall architecture status and decide whether C2 should proceed as planned.

**C1 principle:** Build the framework from what we learned in C0.x, then use it to deliver the first working Direct Cloud AI provider—Gemini Live. Do not restart C0.x or repeat valid tests without a reason.

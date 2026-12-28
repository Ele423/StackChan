#pragma once

#include <cstdint>
#include <string>

namespace qubito::ai {

// C0.1 voice-mode and orthogonal capability-evidence contracts (R3-03 / R4-03).
// Provider/model selection and voice-mode selection remain separate dimensions.
// Implementation readiness and validation evidence (host tests, target build,
// physical CoreS3 device verification) are independent orthogonal flags—never a
// single linear ordinal enum. Validation provenance (commit SHA, CI run, device,
// test date) lives in docs/architecture/providers/<provider>-work-package.md.
enum class VoiceModePreference : std::uint8_t {
    Auto = 0,
    NativeRealtime = 1,
    Pipeline = 2,
};

enum class ResolvedVoiceMode : std::uint8_t {
    None = 0,
    NativeRealtime = 1,
    Pipeline = 2,
};

enum class CapabilityReadinessGate : std::uint8_t {
    DeviceVerifiedOnly = 0,
    ImplementedForValidation = 1,
};

enum class VoiceError : std::uint8_t {
    None = 0,
    InvalidConfiguration,
    UnsupportedCapability,
    AuthenticationFailed,
    ConnectionFailed,
    Timeout,
    TransportLost,
    AudioFormatMismatch,
    AudioBackpressure,
    ResourceExhausted,
    Busy,
    Cancelled,
};

enum class VoiceSessionState : std::uint8_t {
    Idle = 0,
    Configuring,
    Connecting,
    Ready,
    Listening,
    Processing,
    Speaking,
    Cancelling,
    Disconnected,
    Error,
};

struct CapabilityEvidence {
    bool documented = false;
    bool implemented = false;
    bool host_tested = false;
    bool build_verified = false;
    bool device_verified = false;

    // R4-03 invariant: a capability cannot claim device verification (or
    // host/build verification of an implementation) unless implemented is true.
    // host_tested and build_verified remain independent dimensions.
    bool IsConsistent() const {
        if (device_verified && !implemented) {
            return false;
        }
        if ((host_tested || build_verified) && !implemented) {
            return false;
        }
        return true;
    }

    bool IsImplemented() const { return IsConsistent() && implemented; }
    bool IsHostTested() const { return IsConsistent() && implemented && host_tested; }
    bool IsBuildVerified() const { return IsConsistent() && implemented && build_verified; }
    bool IsDeviceVerified() const { return IsConsistent() && implemented && device_verified; }

    static CapabilityEvidence Unknown() { return CapabilityEvidence{}; }
    static CapabilityEvidence DocumentedOnly() {
        CapabilityEvidence e;
        e.documented = true;
        return e;
    }
    static CapabilityEvidence ImplementedOnly() {
        CapabilityEvidence e;
        e.documented = true;
        e.implemented = true;
        return e;
    }
    static CapabilityEvidence DeviceVerifiedAll() {
        CapabilityEvidence e;
        e.documented = true;
        e.implemented = true;
        e.host_tested = true;
        e.build_verified = true;
        e.device_verified = true;
        return e;
    }
};

struct VoiceCapabilityMatrix {
    CapabilityEvidence native_session;
    CapabilityEvidence audio_input;
    CapabilityEvidence audio_output;
    CapabilityEvidence audio_formats;
    CapabilityEvidence transport_auth;
    CapabilityEvidence stt;
    CapabilityEvidence conversation;
    CapabilityEvidence tts;
    CapabilityEvidence streaming_input;
    CapabilityEvidence streaming_output;
    CapabilityEvidence interruption;
    CapabilityEvidence continuity;

    bool IsConsistent() const {
        return native_session.IsConsistent() && audio_input.IsConsistent() &&
               audio_output.IsConsistent() && audio_formats.IsConsistent() &&
               transport_auth.IsConsistent() && stt.IsConsistent() &&
               conversation.IsConsistent() && tts.IsConsistent() &&
               streaming_input.IsConsistent() && streaming_output.IsConsistent() &&
               interruption.IsConsistent() && continuity.IsConsistent();
    }
};

struct VoiceModeResolution {
    ResolvedVoiceMode mode = ResolvedVoiceMode::None;
    VoiceError error = VoiceError::None;
    std::string reason;

    bool ok() const { return error == VoiceError::None && mode != ResolvedVoiceMode::None; }
};

inline bool SatisfiesGate(const CapabilityEvidence& ev, CapabilityReadinessGate gate) {
    if (!ev.IsConsistent()) {
        return false;
    }
    switch (gate) {
        case CapabilityReadinessGate::DeviceVerifiedOnly:
            return ev.IsDeviceVerified();
        case CapabilityReadinessGate::ImplementedForValidation:
            return ev.IsImplemented();
    }
    return false;
}

inline bool HasNativePath(const VoiceCapabilityMatrix& caps,
                          CapabilityReadinessGate gate = CapabilityReadinessGate::DeviceVerifiedOnly) {
    return SatisfiesGate(caps.native_session, gate) && SatisfiesGate(caps.audio_input, gate) &&
           SatisfiesGate(caps.audio_output, gate) && SatisfiesGate(caps.audio_formats, gate) &&
           SatisfiesGate(caps.transport_auth, gate);
}

inline bool HasPipelinePath(const VoiceCapabilityMatrix& caps,
                            CapabilityReadinessGate gate = CapabilityReadinessGate::DeviceVerifiedOnly) {
    return SatisfiesGate(caps.stt, gate) && SatisfiesGate(caps.conversation, gate) &&
           SatisfiesGate(caps.tts, gate) && SatisfiesGate(caps.audio_input, gate) &&
           SatisfiesGate(caps.audio_output, gate) && SatisfiesGate(caps.audio_formats, gate) &&
           SatisfiesGate(caps.transport_auth, gate);
}

// Resolves voice execution mode strictly from explicit evidence predicates (C0.1 §7, R3-03, R4-03).
// Contradictory capability evidence is rejected immediately as InvalidConfiguration.
// Explicit mode requests never silently fall back to another mode.
inline VoiceModeResolution ResolveVoiceMode(
    VoiceModePreference preference, const VoiceCapabilityMatrix& caps,
    CapabilityReadinessGate gate = CapabilityReadinessGate::DeviceVerifiedOnly) {
    if (!caps.IsConsistent()) {
        return {ResolvedVoiceMode::None, VoiceError::InvalidConfiguration,
                "Capability evidence matrix contains contradictory flags"};
    }

    const bool native_ready = HasNativePath(caps, gate);
    const bool pipeline_ready = HasPipelinePath(caps, gate);

    switch (preference) {
        case VoiceModePreference::Auto:
            if (native_ready) {
                return {ResolvedVoiceMode::NativeRealtime, VoiceError::None,
                        gate == CapabilityReadinessGate::DeviceVerifiedOnly
                            ? "Auto selected device-verified Native Real-Time Voice"
                            : "Auto selected implemented Native Real-Time Voice (pre-E4 validation)"};
            }
            if (pipeline_ready) {
                return {ResolvedVoiceMode::Pipeline, VoiceError::None,
                        gate == CapabilityReadinessGate::DeviceVerifiedOnly
                            ? "Auto selected device-verified Pipeline Voice"
                            : "Auto selected implemented Pipeline Voice (pre-E4 validation)"};
            }
            return {ResolvedVoiceMode::None, VoiceError::UnsupportedCapability,
                    "Neither Native Real-Time nor Pipeline voice path meets required readiness gate"};

        case VoiceModePreference::NativeRealtime:
            if (native_ready) {
                return {ResolvedVoiceMode::NativeRealtime, VoiceError::None,
                        gate == CapabilityReadinessGate::DeviceVerifiedOnly
                            ? "Explicit Native Real-Time Voice device-verified"
                            : "Explicit Native Real-Time Voice implemented for pre-E4 validation"};
            }
            return {ResolvedVoiceMode::None, VoiceError::UnsupportedCapability,
                    "Explicit Native Real-Time Voice does not meet required readiness gate"};

        case VoiceModePreference::Pipeline:
            if (pipeline_ready) {
                return {ResolvedVoiceMode::Pipeline, VoiceError::None,
                        gate == CapabilityReadinessGate::DeviceVerifiedOnly
                            ? "Explicit Pipeline Voice device-verified"
                            : "Explicit Pipeline Voice implemented for pre-E4 validation"};
            }
            return {ResolvedVoiceMode::None, VoiceError::UnsupportedCapability,
                    "Explicit Pipeline Voice does not meet required readiness gate"};
    }

    return {ResolvedVoiceMode::None, VoiceError::InvalidConfiguration,
            "Invalid voice mode preference"};
}

}  // namespace qubito::ai

#pragma once

#include <cstdint>
#include <string>

namespace qubito::ai {

// C0.1 voice-mode and capability verification contracts.
// Provider/model selection and voice-mode selection remain separate dimensions.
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

enum class CapabilityStatus : std::uint8_t {
    Unknown = 0,
    Documented = 1,
    Configured = 2,
    Verified = 3,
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

struct VoiceCapabilityMatrix {
    CapabilityStatus native_session = CapabilityStatus::Unknown;
    CapabilityStatus audio_input = CapabilityStatus::Unknown;
    CapabilityStatus audio_output = CapabilityStatus::Unknown;
    CapabilityStatus audio_formats = CapabilityStatus::Unknown;
    CapabilityStatus transport_auth = CapabilityStatus::Unknown;
    CapabilityStatus stt = CapabilityStatus::Unknown;
    CapabilityStatus conversation = CapabilityStatus::Unknown;
    CapabilityStatus tts = CapabilityStatus::Unknown;
    CapabilityStatus streaming_input = CapabilityStatus::Unknown;
    CapabilityStatus streaming_output = CapabilityStatus::Unknown;
    CapabilityStatus interruption = CapabilityStatus::Unknown;
    CapabilityStatus continuity = CapabilityStatus::Unknown;
};

struct VoiceModeResolution {
    ResolvedVoiceMode mode = ResolvedVoiceMode::None;
    VoiceError error = VoiceError::None;
    std::string reason;

    bool ok() const { return error == VoiceError::None && mode != ResolvedVoiceMode::None; }
};

inline bool IsVerified(CapabilityStatus status) {
    return status == CapabilityStatus::Verified;
}

inline bool HasVerifiedNativePath(const VoiceCapabilityMatrix& caps) {
    return IsVerified(caps.native_session) && IsVerified(caps.audio_input) &&
           IsVerified(caps.audio_output) && IsVerified(caps.audio_formats) &&
           IsVerified(caps.transport_auth);
}

inline bool HasVerifiedPipelinePath(const VoiceCapabilityMatrix& caps) {
    return IsVerified(caps.stt) && IsVerified(caps.conversation) && IsVerified(caps.tts) &&
           IsVerified(caps.audio_input) && IsVerified(caps.audio_output) &&
           IsVerified(caps.audio_formats) && IsVerified(caps.transport_auth);
}

// Resolves the voice execution mode strictly from Verified capabilities (C0.1 §7).
// Explicit mode requests never silently fall back to another mode.
inline VoiceModeResolution ResolveVoiceMode(VoiceModePreference preference,
                                            const VoiceCapabilityMatrix& caps) {
    const bool native_ready = HasVerifiedNativePath(caps);
    const bool pipeline_ready = HasVerifiedPipelinePath(caps);

    switch (preference) {
        case VoiceModePreference::Auto:
            if (native_ready) {
                return {ResolvedVoiceMode::NativeRealtime, VoiceError::None,
                        "Auto selected verified Native Real-Time Voice"};
            }
            if (pipeline_ready) {
                return {ResolvedVoiceMode::Pipeline, VoiceError::None,
                        "Auto selected verified Pipeline Voice"};
            }
            return {ResolvedVoiceMode::None, VoiceError::UnsupportedCapability,
                    "Neither Native Real-Time nor Pipeline voice path is fully verified"};

        case VoiceModePreference::NativeRealtime:
            if (native_ready) {
                return {ResolvedVoiceMode::NativeRealtime, VoiceError::None,
                        "Explicit Native Real-Time Voice verified"};
            }
            return {ResolvedVoiceMode::None, VoiceError::UnsupportedCapability,
                    "Explicit Native Real-Time Voice requested but required capabilities are not verified"};

        case VoiceModePreference::Pipeline:
            if (pipeline_ready) {
                return {ResolvedVoiceMode::Pipeline, VoiceError::None,
                        "Explicit Pipeline Voice verified"};
            }
            return {ResolvedVoiceMode::None, VoiceError::UnsupportedCapability,
                    "Explicit Pipeline Voice requested but STT/LLM/TTS path is not fully verified"};
    }

    return {ResolvedVoiceMode::None, VoiceError::InvalidConfiguration,
            "Invalid voice mode preference"};
}

}  // namespace qubito::ai

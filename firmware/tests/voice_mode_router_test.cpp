#include "ai_service/voice_session_types.h"

#include <cassert>
#include <iostream>

using namespace qubito::ai;

namespace {

VoiceCapabilityMatrix MakeVerifiedNative() {
    VoiceCapabilityMatrix caps;
    caps.native_session = CapabilityStatus::Verified;
    caps.audio_input = CapabilityStatus::Verified;
    caps.audio_output = CapabilityStatus::Verified;
    caps.audio_formats = CapabilityStatus::Verified;
    caps.transport_auth = CapabilityStatus::Verified;
    return caps;
}

VoiceCapabilityMatrix MakeVerifiedPipeline() {
    VoiceCapabilityMatrix caps;
    caps.stt = CapabilityStatus::Verified;
    caps.conversation = CapabilityStatus::Verified;
    caps.tts = CapabilityStatus::Verified;
    caps.audio_input = CapabilityStatus::Verified;
    caps.audio_output = CapabilityStatus::Verified;
    caps.audio_formats = CapabilityStatus::Verified;
    caps.transport_auth = CapabilityStatus::Verified;
    return caps;
}

}  // namespace

int main() {
    // Documented or Configured capabilities must never satisfy runtime mode routing.
    {
        VoiceCapabilityMatrix documented_only = MakeVerifiedNative();
        documented_only.native_session = CapabilityStatus::Documented;
        const auto res = ResolveVoiceMode(VoiceModePreference::Auto, documented_only);
        assert(!res.ok());
        assert(res.error == VoiceError::UnsupportedCapability);
    }

    // Auto prefers verified Native Real-Time Voice when both paths are verified.
    {
        VoiceCapabilityMatrix both = MakeVerifiedNative();
        both.stt = CapabilityStatus::Verified;
        both.conversation = CapabilityStatus::Verified;
        both.tts = CapabilityStatus::Verified;
        const auto res = ResolveVoiceMode(VoiceModePreference::Auto, both);
        assert(res.ok());
        assert(res.mode == ResolvedVoiceMode::NativeRealtime);
    }

    // Auto selects Pipeline only when all pipeline stages and audio/auth are verified.
    {
        const auto pipeline = MakeVerifiedPipeline();
        const auto res = ResolveVoiceMode(VoiceModePreference::Auto, pipeline);
        assert(res.ok());
        assert(res.mode == ResolvedVoiceMode::Pipeline);
    }

    // Incomplete pipeline (missing TTS) must fail cleanly.
    {
        auto incomplete_pipeline = MakeVerifiedPipeline();
        incomplete_pipeline.tts = CapabilityStatus::Configured;
        const auto res = ResolveVoiceMode(VoiceModePreference::Auto, incomplete_pipeline);
        assert(!res.ok());
        assert(res.error == VoiceError::UnsupportedCapability);
    }

    // Explicit Native must NOT silently fall back to Pipeline.
    {
        const auto pipeline_only = MakeVerifiedPipeline();
        const auto res = ResolveVoiceMode(VoiceModePreference::NativeRealtime, pipeline_only);
        assert(!res.ok());
        assert(res.mode == ResolvedVoiceMode::None);
        assert(res.error == VoiceError::UnsupportedCapability);
    }

    // Explicit Pipeline must NOT silently fall back to Native.
    {
        const auto native_only = MakeVerifiedNative();
        const auto res = ResolveVoiceMode(VoiceModePreference::Pipeline, native_only);
        assert(!res.ok());
        assert(res.mode == ResolvedVoiceMode::None);
        assert(res.error == VoiceError::UnsupportedCapability);
    }

    std::cout << "All C0.1 voice mode router tests passed.\n";
    return 0;
}

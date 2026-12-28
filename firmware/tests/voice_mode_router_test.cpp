#include "ai_service/voice_session_types.h"

#include <cstdlib>
#include <iostream>

namespace {
int failures = 0;

void check(bool condition, const char* name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    } else {
        std::cout << "PASS: " << name << '\n';
    }
}

using namespace qubito::ai;

VoiceCapabilityMatrix make_native_matrix(const CapabilityEvidence& ev) {
    VoiceCapabilityMatrix m;
    m.native_session = ev;
    m.audio_input = ev;
    m.audio_output = ev;
    m.audio_formats = ev;
    m.transport_auth = ev;
    return m;
}

VoiceCapabilityMatrix make_pipeline_matrix(const CapabilityEvidence& ev) {
    VoiceCapabilityMatrix m;
    m.stt = ev;
    m.conversation = ev;
    m.tts = ev;
    m.audio_input = ev;
    m.audio_output = ev;
    m.audio_formats = ev;
    m.transport_auth = ev;
    return m;
}
}  // namespace

int main() {
    // 1. Orthogonal evidence combinations (R3-03 / R4-03):
    //    implemented-not-built, host-tested-not-build, build-verified-not-host,
    //    host-tested-not-device, and fully device-verified.
    {
        CapabilityEvidence impl_only = CapabilityEvidence::ImplementedOnly();
        check(impl_only.IsConsistent() && impl_only.IsImplemented() &&
                  !impl_only.IsHostTested() && !impl_only.IsBuildVerified() &&
                  !impl_only.IsDeviceVerified(),
              "implemented-only is consistent and NOT device-verified");

        CapabilityEvidence host_only = CapabilityEvidence::ImplementedOnly();
        host_only.host_tested = true;
        check(host_only.IsConsistent() && host_only.IsHostTested() &&
                  !host_only.IsBuildVerified() && !host_only.IsDeviceVerified(),
              "host-tested does not imply build-verified or device-verified");

        CapabilityEvidence build_only = CapabilityEvidence::ImplementedOnly();
        build_only.build_verified = true;
        check(build_only.IsConsistent() && build_only.IsBuildVerified() &&
                  !build_only.IsHostTested() && !build_only.IsDeviceVerified(),
              "build-verified does not imply host-tested or device-verified");

        CapabilityEvidence full_device = CapabilityEvidence::DeviceVerifiedAll();
        check(full_device.IsConsistent() && full_device.IsDeviceVerified(),
              "fully device-verified satisfies all orthogonal predicates");
    }

    // 2. Contradictory evidence combinations must fail consistency checks (R4-03).
    {
        CapabilityEvidence bad_device;
        bad_device.device_verified = true;  // implemented == false!
        check(!bad_device.IsConsistent() && !bad_device.IsDeviceVerified(),
              "device_verified without implemented is rejected as inconsistent");

        CapabilityEvidence bad_host;
        bad_host.host_tested = true;  // implemented == false!
        check(!bad_host.IsConsistent(),
              "host_tested without implemented is rejected as inconsistent");

        CapabilityEvidence bad_build;
        bad_build.build_verified = true;  // implemented == false!
        check(!bad_build.IsConsistent(),
              "build_verified without implemented is rejected as inconsistent");

        auto bad_matrix = make_native_matrix(bad_device);
        const auto res = ResolveVoiceMode(VoiceModePreference::NativeRealtime, bad_matrix,
                                          CapabilityReadinessGate::DeviceVerifiedOnly);
        check(!res.ok() && res.error == VoiceError::InvalidConfiguration,
              "ResolveVoiceMode rejects inconsistent capability matrix");
    }

    // 3. Host-tested / build-verified (pre-E4) must NEVER pass DeviceVerifiedOnly gate,
    //    but passes ImplementedForValidation explicitly.
    {
        CapabilityEvidence pre_e4 = CapabilityEvidence::ImplementedOnly();
        pre_e4.host_tested = true;
        pre_e4.build_verified = true;
        pre_e4.device_verified = false;
        const auto caps = make_native_matrix(pre_e4);

        const auto dev_res = ResolveVoiceMode(VoiceModePreference::NativeRealtime, caps,
                                              CapabilityReadinessGate::DeviceVerifiedOnly);
        check(!dev_res.ok() && dev_res.error == VoiceError::UnsupportedCapability,
              "host+build verified without CoreS3 E4 fails DeviceVerifiedOnly gate");

        const auto val_res = ResolveVoiceMode(VoiceModePreference::NativeRealtime, caps,
                                              CapabilityReadinessGate::ImplementedForValidation);
        check(val_res.ok() && val_res.mode == ResolvedVoiceMode::NativeRealtime,
              "implemented path passes explicit ImplementedForValidation gate");
    }

    // 4. Device-verified Native Real-Time & Pipeline routing without silent fallback.
    {
        const auto native_caps = make_native_matrix(CapabilityEvidence::DeviceVerifiedAll());
        const auto auto_res = ResolveVoiceMode(VoiceModePreference::Auto, native_caps);
        check(auto_res.ok() && auto_res.mode == ResolvedVoiceMode::NativeRealtime,
              "Auto picks device-verified NativeRealtime");

        const auto explicit_pipe = ResolveVoiceMode(VoiceModePreference::Pipeline, native_caps);
        check(!explicit_pipe.ok() && explicit_pipe.error == VoiceError::UnsupportedCapability,
              "Explicit Pipeline does not silently fall back to NativeRealtime");

        const auto pipe_caps = make_pipeline_matrix(CapabilityEvidence::DeviceVerifiedAll());
        const auto auto_pipe = ResolveVoiceMode(VoiceModePreference::Auto, pipe_caps);
        check(auto_pipe.ok() && auto_pipe.mode == ResolvedVoiceMode::Pipeline,
              "Auto picks device-verified Pipeline when NativeRealtime unavailable");

        const auto explicit_native = ResolveVoiceMode(VoiceModePreference::NativeRealtime, pipe_caps);
        check(!explicit_native.ok() && explicit_native.error == VoiceError::UnsupportedCapability,
              "Explicit NativeRealtime does not silently fall back to Pipeline");
    }

    std::cout << (failures == 0 ? "All VoiceModeRouter orthogonal evidence tests passed.\n"
                                : "VoiceModeRouter tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

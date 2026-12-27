#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace qubito::ai {

enum class AIServiceType : std::uint8_t { XiaoZhi = 0, DirectCloudAI = 1, LocalAIGateway = 2 };
enum class AIProvider : std::uint8_t { OpenAI = 0, GoogleGemini = 1, AnthropicClaude = 2, Custom = 3 };
enum class ModelSelectionMode : std::uint8_t { GatewayManaged = 0, DeviceSelected = 1 };

enum class AIServiceProvider { MockA, MockB, XiaoZhi, GeminiLive };
enum class AIServiceState { Uninitialized, Disconnected, Connecting, Connected, Listening, Speaking, Error };
enum class AIServiceResult { Ok, NotInitialized, InvalidState, InvalidArgument, Unsupported };
enum class AIServiceEventType { StateChanged, TextReceived, AudioReceived, Error };
enum class AudioEncoding { PcmS16Le, Opus, Encoded };

struct AudioFrame {
    std::vector<std::uint8_t> data;
    std::uint32_t sample_rate_hz = 16000;
    std::uint8_t channels = 1;
    std::uint32_t duration_ms = 0;
    AudioEncoding encoding = AudioEncoding::PcmS16Le;
};

struct AIServiceConfig {
    AIServiceProvider provider = AIServiceProvider::MockA;
    std::string endpoint;
    std::string model;
    std::string voice_id;
};

struct AIServiceCapabilities {
    bool audio_input = true;
    bool audio_output = true;
    bool text_input = true;
    bool text_output = true;
    bool interruption = true;
    bool streaming = false;
    bool speech_input = false;
    bool speech_output = false;
    bool realtime_audio = false;
};

struct AIModelDescriptor {
    std::string id;
    std::string display_name;
    std::string provider;
    std::string execution_location; // "local" or "cloud"
    AIServiceCapabilities capabilities;
};

struct AIServiceEvent {
    AIServiceEventType type = AIServiceEventType::StateChanged;
    AIServiceState state = AIServiceState::Uninitialized;
    std::string text;
    AudioFrame audio;
    std::string message;
};

}  // namespace qubito::ai

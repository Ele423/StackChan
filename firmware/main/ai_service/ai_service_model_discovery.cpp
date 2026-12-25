#include "ai_service_model_discovery.h"

namespace qubito::ai {
namespace {
AIServiceCapabilities text_chat() {
    AIServiceCapabilities caps;
    caps.audio_input = false;
    caps.audio_output = false;
    caps.text_input = true;
    caps.text_output = true;
    caps.streaming = true;
    return caps;
}
AIServiceCapabilities speech_chat() {
    AIServiceCapabilities caps;
    caps.audio_input = true;
    caps.audio_output = true;
    caps.text_input = true;
    caps.text_output = true;
    caps.streaming = true;
    caps.speech_input = true;
    caps.speech_output = true;
    caps.realtime_audio = true;
    return caps;
}
}  // namespace

std::vector<AIModelDescriptor> GetMockGatewayModels() {
    return {
        {"gemma-3-12b-it", "Gemma 3 12B", "Google", "local", text_chat()},
        {"qwen3-8b", "Qwen 3 8B", "Qwen", "local", text_chat()},
        {"gemini-2.5-flash", "Gemini 2.5 Flash", "Google", "cloud", speech_chat()},
        {"claude-sonnet", "Claude Sonnet", "Anthropic", "cloud", text_chat()},
        {"gpt-4.1-mini", "GPT-4.1 mini", "OpenAI", "cloud", text_chat()},
    };
}

std::vector<AIModelDescriptor> GetMockDirectCloudModels(AIProvider provider) {
    switch (provider) {
        case AIProvider::OpenAI:
            return {
                {"gpt-4.1-mini", "GPT-4.1 mini", "OpenAI", "cloud", text_chat()},
                {"gpt-4.1", "GPT-4.1", "OpenAI", "cloud", text_chat()},
            };
        case AIProvider::GoogleGemini:
            return {
                {"gemini-2.5-flash", "Gemini 2.5 Flash", "Google", "cloud", speech_chat()},
                {"gemini-2.5-pro", "Gemini 2.5 Pro", "Google", "cloud", text_chat()},
            };
        case AIProvider::AnthropicClaude:
            return {
                {"claude-sonnet", "Claude Sonnet", "Anthropic", "cloud", text_chat()},
                {"claude-haiku", "Claude Haiku", "Anthropic", "cloud", text_chat()},
            };
        case AIProvider::Custom:
            return {};
    }
    return {};
}
}  // namespace qubito::ai

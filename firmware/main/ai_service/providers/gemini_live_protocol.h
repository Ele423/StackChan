#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace qubito::ai {

constexpr const char* kDefaultGeminiLiveModel = "models/gemini-live-1";
constexpr const char* kPinnedGeminiLiveWsUrl =
    "wss://generativelanguage.googleapis.com/ws/"
    "google.ai.generativelanguage.v1beta.GenerativeService."
    "BidiGenerateContentConstrained";
constexpr const char* kPinnedGeminiAuthHeaderName = "Authorization";
constexpr const char* kPinnedGeminiAuthHeaderPrefix = "Token ";
constexpr std::size_t kMaxIssuerResponseBytes = 4096;
constexpr std::size_t kMinEphemeralTokenLen = 16;
constexpr std::size_t kMaxEphemeralTokenLen = 1024;
constexpr std::size_t kMaxGeminiModelNameLen = 128;

// Ephemeral token grant returned by services/token-issuer POST /v1/gemini/ephemeral-token.
// Held strictly in RAM for the active session and wiped on teardown.
struct EphemeralTokenGrant {
    std::string token;
    std::string ws_url = kPinnedGeminiLiveWsUrl;
    std::string auth_header_name = kPinnedGeminiAuthHeaderName;
    std::string auth_header_prefix = kPinnedGeminiAuthHeaderPrefix;
    std::string model = kDefaultGeminiLiveModel;
    std::string api_version = "v1beta";
    std::string expire_time;
    std::string new_session_expire_time;
    std::uint32_t uses = 1;
    std::uint32_t input_sample_rate_hz = 16000;
    std::uint32_t output_sample_rate_hz = 24000;

    void WipeSecrets() {
        for (char& ch : token) {
            ch = '\0';
        }
        token.clear();
    }
};

struct GeminiAudioChunk {
    std::string mime_type;
    std::uint32_t sample_rate_hz = 24000;
    std::vector<std::int16_t> pcm;
};

struct GeminiServerEvent {
    bool has_setup_complete = false;
    bool has_server_content = false;
    bool has_model_turn = false;
    bool interrupted = false;
    bool turn_complete = false;
    bool generation_complete = false;
    bool has_go_away = false;
    bool has_error = false;
    std::string go_away_time_left;
    std::string input_transcript;
    std::string output_transcript;
    std::string model_text;
    std::string error_message;
    std::vector<GeminiAudioChunk> audio_chunks;
};

// Base64 helpers (RFC 4648 standard alphabet).
void Base64Encode(const std::uint8_t* data, std::size_t len, std::string& out);
bool Base64Decode(std::string_view encoded, std::vector<std::uint8_t>& out);
bool Base64DecodePcm16(std::string_view encoded, std::vector<std::int16_t>& out_pcm);

// Validates "audio/pcm" MIME prefix and parses ";rate=<Hz>".
bool ParsePcmMimeSampleRate(std::string_view mime_type, std::uint32_t& out_sample_rate_hz);

// Strips query strings and fragments before logging URLs.
std::string RedactUrlForLog(std::string_view url);

// Token issuer HTTP JSON helpers.
std::string BuildTokenIssuerRequestJson(std::string_view voice_name = {});
bool ParseTokenIssuerResponse(std::string_view json, EphemeralTokenGrant& out);

// Gemini Live v1beta BidiGenerateContentConstrained message builders.
std::string BuildGeminiSetupJson(std::string_view model);
void BuildGeminiRealtimeAudioJson(const std::int16_t* pcm, std::size_t sample_count,
                                  std::uint32_t sample_rate_hz, std::string& out);
std::string BuildGeminiAudioStreamEndJson();
std::string BuildGeminiClientTextTurnJson(std::string_view text);

// Streaming, low-allocation Gemini Live server message parser.
bool ParseGeminiServerMessage(std::string_view json, GeminiServerEvent& out);

}  // namespace qubito::ai

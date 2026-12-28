#include "ai_service/providers/gemini_live_protocol.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
int failures = 0;

void check(bool ok, const char* name) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    } else {
        std::cout << "PASS: " << name << '\n';
    }
}
}  // namespace

int main() {
    using namespace qubito::ai;

    // 1. Base64 encode/decode & PCM16 little-endian round-trip.
    {
        const std::vector<std::int16_t> samples = {0, 1, -1, 1234, -1234, 32767, -32768};
        std::string b64;
        Base64Encode(reinterpret_cast<const std::uint8_t*>(samples.data()),
                     samples.size() * sizeof(std::int16_t), b64);
        std::vector<std::int16_t> decoded;
        check(Base64DecodePcm16(b64, decoded), "Base64DecodePcm16 succeeds on valid PCM");
        check(decoded == samples, "Base64 PCM16 round-trip preserves exact signed samples");

        std::vector<std::int16_t> odd_bytes_pcm;
        check(!Base64DecodePcm16("AA==", odd_bytes_pcm), "Base64DecodePcm16 rejects odd byte count");
        check(!Base64DecodePcm16("!!!invalid!!!", odd_bytes_pcm),
              "Base64DecodePcm16 rejects invalid base64 characters");
    }

    // 2. PCM MIME sample-rate parsing (G-09 metadata check).
    {
        std::uint32_t rate = 0;
        check(ParsePcmMimeSampleRate("audio/pcm;rate=24000", rate) && rate == 24000,
              "ParsePcmMimeSampleRate extracts 24000 Hz");
        check(ParsePcmMimeSampleRate("AUDIO/PCM; channels=1; rate=16000", rate) && rate == 16000,
              "ParsePcmMimeSampleRate handles case-insensitive params");
        check(!ParsePcmMimeSampleRate("audio/mpeg;rate=24000", rate),
              "ParsePcmMimeSampleRate rejects non-PCM audio");
        check(!ParsePcmMimeSampleRate("audio/pcm", rate),
              "ParsePcmMimeSampleRate requires explicit rate parameter");
    }

    // 3. Token issuer request & response parsing.
    {
        check(BuildTokenIssuerRequestJson("") == "{}", "Empty voice builds minimal JSON object");
        check(BuildTokenIssuerRequestJson("Aoede") == "{\"voiceName\":\"Aoede\"}",
              "Voice request JSON encodes voiceName");

        const std::string issuer_resp = R"({
            "token": "auth_tokens/ephemeral-xyz-123",
            "wsUrl": "wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained",
            "authHeaderName": "Authorization",
            "authHeaderPrefix": "Token ",
            "model": "models/gemini-live-1",
            "apiVersion": "v1beta",
            "uses": 1,
            "expireTime": "2026-12-27T05:30:00Z",
            "newSessionExpireTime": "2026-12-27T05:01:00Z",
            "inputAudio": {"encoding": "pcm_s16le", "mimeType": "audio/pcm;rate=16000", "sampleRateHz": 16000, "channels": 1},
            "outputAudio": {"encoding": "pcm_s16le", "mimeType": "audio/pcm;rate=24000", "sampleRateHz": 24000, "channels": 1}
        })";

        EphemeralTokenGrant grant;
        check(ParseTokenIssuerResponse(issuer_resp, grant), "ParseTokenIssuerResponse succeeds");
        check(grant.token == "auth_tokens/ephemeral-xyz-123", "Token parsed accurately");
        check(grant.auth_header_name == "Authorization" && grant.auth_header_prefix == "Token ",
              "Auth header metadata parsed");
        check(grant.model == "models/gemini-live-1", "Locked T25 model parsed");
        check(grant.input_sample_rate_hz == 16000 && grant.output_sample_rate_hz == 24000,
              "Audio sample rates parsed");
        grant.WipeSecrets();
        check(grant.token.empty(), "WipeSecrets clears RAM token");

        EphemeralTokenGrant bad_grant;
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"ws://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects non-WSS scheme");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://evil.example.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects unapproved WSS host (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://generativelanguage.googleapis.com:8443/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects non-default port on Gemini host (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://generativelanguage.googleapis.com/ws/wrong.path","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects unapproved path on Gemini host (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained?access_token=bad","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects query string appended to pinned URL (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://user@generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects userinfo in WSS URL (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","authHeaderName":"X-Evil","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects mismatched authHeaderName (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"auth_tokens/ephemeral-xyz-123","wsUrl":"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","authHeaderPrefix":"Bearer ","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects mismatched authHeaderPrefix (R2-02)");
        check(!ParseTokenIssuerResponse(
                  R"({"token":"short","wsUrl":"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained","model":"models/gemini-live-1"})",
                  bad_grant),
              "Rejects too-short ephemeral token (R2-02)");
        std::string oversized(kMaxIssuerResponseBytes + 10, ' ');
        check(!ParseTokenIssuerResponse(oversized, bad_grant),
              "Rejects oversized issuer response JSON (R2-02)");
    }

    // 4. Outgoing Gemini Live JSON builders.
    {
        check(BuildGeminiSetupJson("gemini-live-1") ==
                  "{\"setup\":{\"model\":\"models/gemini-live-1\"}}",
              "Setup JSON normalizes models/ prefix");
        check(BuildGeminiAudioStreamEndJson() ==
                  "{\"realtimeInput\":{\"audioStreamEnd\":true}}",
              "audioStreamEnd JSON matches v1beta schema");

        const std::vector<std::int16_t> frame = {0x0102, -0x0304};
        std::string uplink_json;
        BuildGeminiRealtimeAudioJson(frame.data(), frame.size(), 16000, uplink_json);
        check(uplink_json.find("\"mimeType\":\"audio/pcm;rate=16000\"") != std::string::npos,
              "Uplink JSON carries 16 kHz PCM MIME type");
        check(uplink_json.rfind("{\"realtimeInput\":{\"audio\":{\"data\":\"", 0) == 0,
              "Uplink JSON starts with realtimeInput.audio.data");
    }

    // 5. Server message parsing: setupComplete, serverContent audio (data before mimeType & vice versa),
    //    escaped slashes, interrupted, turnComplete, transcriptions, and goAway.
    {
        GeminiServerEvent setup_evt;
        check(ParseGeminiServerMessage("{\"setupComplete\":{}}", setup_evt) &&
                  setup_evt.has_setup_complete,
              "Parses setupComplete");

        const std::vector<std::int16_t> expected_pcm = {100, -200, 300, -400};
        std::string pcm_b64;
        Base64Encode(reinterpret_cast<const std::uint8_t*>(expected_pcm.data()),
                     expected_pcm.size() * sizeof(std::int16_t), pcm_b64);

        const std::string audio_msg =
            "{\"serverContent\":{\"modelTurn\":{\"parts\":["
            "{\"inlineData\":{\"data\":\"" +
            pcm_b64 +
            "\",\"mimeType\":\"audio\\/pcm;rate=24000\"}},"
            "{\"text\":\"Hello \\\"Qubito\\\"\"}"
            "]},\"outputTranscription\":{\"text\":\"Hello Qubito\"},"
            "\"inputTranscription\":{\"text\":\"Hi\"},"
            "\"generationComplete\":true,\"turnComplete\":true}}";

        GeminiServerEvent audio_evt;
        check(ParseGeminiServerMessage(audio_msg, audio_evt),
              "Parses serverContent with inlineData audio + transcriptions + turnComplete");
        check(audio_evt.has_server_content && audio_evt.turn_complete &&
                  audio_evt.generation_complete && !audio_evt.interrupted,
              "Turn completion flags parsed");
        check(audio_evt.audio_chunks.size() == 1, "Exactly one PCM audio chunk extracted");
        check(audio_evt.audio_chunks[0].sample_rate_hz == 24000,
              "Extracted 24 kHz sample rate from escaped MIME type");
        check(audio_evt.audio_chunks[0].pcm == expected_pcm,
              "Decoded 24 kHz PCM16 audio matches expected samples");
        check(audio_evt.model_text == "Hello \"Qubito\"", "Unescaped model text correctly");
        check(audio_evt.output_transcript == "Hello Qubito" && audio_evt.input_transcript == "Hi",
              "Input and output transcriptions extracted");

        GeminiServerEvent interrupt_evt;
        check(ParseGeminiServerMessage(
                  "{\"serverContent\":{\"interrupted\":true}}", interrupt_evt) &&
                  interrupt_evt.interrupted,
              "Parses serverContent.interrupted for barge-in");

        GeminiServerEvent go_away_evt;
        check(ParseGeminiServerMessage(
                  "{\"goAway\":{\"timeLeft\":\"180s\"}}", go_away_evt) &&
                  go_away_evt.has_go_away && go_away_evt.go_away_time_left == "180s",
              "Parses goAway.timeLeft");

        GeminiServerEvent err_evt;
        check(ParseGeminiServerMessage(
                  "{\"error\":{\"code\":403,\"message\":\"token expired\"}}", err_evt) &&
                  err_evt.has_error && err_evt.error_message == "token expired",
              "Parses server JSON error");

        GeminiServerEvent bad_evt;
        check(!ParseGeminiServerMessage("{truncated", bad_evt),
              "Rejects malformed truncated JSON");
    }

    // 6. URL redaction helper.
    {
        check(RedactUrlForLog("wss://example.com/ws?access_token=secret123") ==
                  "wss://example.com/ws?<redacted>",
              "RedactUrlForLog strips query secrets");
        check(RedactUrlForLog("https://issuer.local:8080/v1/gemini/ephemeral-token") ==
                  "https://issuer.local:8080/v1/gemini/ephemeral-token",
              "RedactUrlForLog preserves clean URL");
    }

    std::cout << (failures == 0 ? "All Gemini Live protocol tests passed.\n"
                                : "Gemini Live protocol tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

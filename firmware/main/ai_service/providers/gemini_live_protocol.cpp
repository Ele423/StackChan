#include "gemini_live_protocol.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstring>

namespace qubito::ai {
namespace {

constexpr char kBase64Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::array<std::int8_t, 256> MakeBase64DecodeTable() {
    std::array<std::int8_t, 256> table{};
    for (auto& v : table) {
        v = -1;
    }
    for (int i = 0; i < 64; ++i) {
        table[static_cast<unsigned char>(kBase64Alphabet[i])] = static_cast<std::int8_t>(i);
    }
    return table;
}

constexpr std::array<std::int8_t, 256> kBase64DecodeTable = MakeBase64DecodeTable();

void AppendJsonEscapedString(std::string_view value, std::string& out) {
    out.push_back('"');
    for (unsigned char ch : value) {
        switch (ch) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (ch < 0x20) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out.append("\\u00");
                    out.push_back(kHex[(ch >> 4) & 0x0f]);
                    out.push_back(kHex[ch & 0x0f]);
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    out.push_back('"');
}

char AsciiLower(char ch) {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool StartsWithCaseInsensitive(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (AsciiLower(text[i]) != AsciiLower(prefix[i])) {
            return false;
        }
    }
    return true;
}

void AppendUtf8CodePoint(std::uint32_t cp, std::string& out) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// Lightweight, zero-AST-allocation RFC 8259 JSON scanner.
// Designed for ESP32-S3 memory discipline: base64 audio payloads are returned
// as raw string_view slices into the input buffer and decoded straight into PCM.
class JsonScanner {
public:
    explicit JsonScanner(std::string_view input) : input_(input) {}

    void SkipWs() {
        while (pos_ < input_.size()) {
            const char ch = input_[pos_];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool AtEnd() const { return pos_ >= input_.size(); }
    char Peek() const { return pos_ < input_.size() ? input_[pos_] : '\0'; }

    bool Consume(char expected) {
        SkipWs();
        if (pos_ < input_.size() && input_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    // Parses a JSON string and returns the raw slice between quotes (no escapes decoded).
    // Ideal for base64 fields because valid base64 contains no escape sequences except
    // optional escaped slashes '\/' which are handled if detected.
    bool ReadRawStringSlice(std::string_view& raw_slice, bool& has_escapes) {
        SkipWs();
        if (pos_ >= input_.size() || input_[pos_] != '"') {
            return false;
        }
        ++pos_;
        const std::size_t start = pos_;
        has_escapes = false;
        while (pos_ < input_.size()) {
            const unsigned char ch = static_cast<unsigned char>(input_[pos_]);
            if (ch == '"') {
                raw_slice = input_.substr(start, pos_ - start);
                ++pos_;
                return true;
            }
            if (ch == '\\') {
                has_escapes = true;
                ++pos_;
                if (pos_ >= input_.size()) {
                    return false;
                }
                ++pos_;
                continue;
            }
            if (ch < 0x20) {
                return false;
            }
            ++pos_;
        }
        return false;
    }

    bool ReadString(std::string& out) {
        std::string_view raw;
        bool has_escapes = false;
        if (!ReadRawStringSlice(raw, has_escapes)) {
            return false;
        }
        if (!has_escapes) {
            out.assign(raw.data(), raw.size());
            return true;
        }
        return UnescapeJsonString(raw, out);
    }

    bool ReadBool(bool& out) {
        SkipWs();
        if (input_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = true;
            return true;
        }
        if (input_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool ReadUint32(std::uint32_t& out) {
        SkipWs();
        const std::size_t start = pos_;
        while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
            ++pos_;
        }
        if (pos_ == start) {
            return false;
        }
        // Reject fractional or negative numbers for uint32 fields.
        if (pos_ < input_.size() &&
            (input_[pos_] == '.' || input_[pos_] == 'e' || input_[pos_] == 'E')) {
            return false;
        }
        std::uint32_t val = 0;
        const auto res = std::from_chars(input_.data() + start, input_.data() + pos_, val);
        if (res.ec != std::errc{} || res.ptr != input_.data() + pos_) {
            return false;
        }
        out = val;
        return true;
    }

    bool SkipValue(int depth = 0) {
        if (depth > 32) {
            return false;
        }
        SkipWs();
        if (pos_ >= input_.size()) {
            return false;
        }
        const char ch = input_[pos_];
        if (ch == '"') {
            std::string_view raw;
            bool esc = false;
            return ReadRawStringSlice(raw, esc);
        }
        if (ch == '{') {
            ++pos_;
            SkipWs();
            if (Consume('}')) {
                return true;
            }
            while (true) {
                std::string_view key;
                bool esc = false;
                if (!ReadRawStringSlice(key, esc) || !Consume(':') || !SkipValue(depth + 1)) {
                    return false;
                }
                SkipWs();
                if (Consume('}')) {
                    return true;
                }
                if (!Consume(',')) {
                    return false;
                }
            }
        }
        if (ch == '[') {
            ++pos_;
            SkipWs();
            if (Consume(']')) {
                return true;
            }
            while (true) {
                if (!SkipValue(depth + 1)) {
                    return false;
                }
                SkipWs();
                if (Consume(']')) {
                    return true;
                }
                if (!Consume(',')) {
                    return false;
                }
            }
        }
        if (ch == 't') {
            if (input_.substr(pos_, 4) == "true") {
                pos_ += 4;
                return true;
            }
            return false;
        }
        if (ch == 'f') {
            if (input_.substr(pos_, 5) == "false") {
                pos_ += 5;
                return true;
            }
            return false;
        }
        if (ch == 'n') {
            if (input_.substr(pos_, 4) == "null") {
                pos_ += 4;
                return true;
            }
            return false;
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            return SkipNumber();
        }
        return false;
    }

    template <typename FieldFn>
    bool ParseObject(FieldFn&& on_field) {
        if (!Consume('{')) {
            return false;
        }
        SkipWs();
        if (Consume('}')) {
            return true;
        }
        std::string key;
        while (true) {
            if (!ReadString(key) || !Consume(':')) {
                return false;
            }
            if (!on_field(key)) {
                return false;
            }
            SkipWs();
            if (Consume('}')) {
                return true;
            }
            if (!Consume(',')) {
                return false;
            }
        }
    }

    template <typename ElemFn>
    bool ParseArray(ElemFn&& on_elem) {
        if (!Consume('[')) {
            return false;
        }
        SkipWs();
        if (Consume(']')) {
            return true;
        }
        while (true) {
            if (!on_elem()) {
                return false;
            }
            SkipWs();
            if (Consume(']')) {
                return true;
            }
            if (!Consume(',')) {
                return false;
            }
        }
    }

    static bool UnescapeJsonString(std::string_view raw, std::string& out) {
        out.clear();
        out.reserve(raw.size());
        for (std::size_t i = 0; i < raw.size(); ++i) {
            const char ch = raw[i];
            if (ch != '\\') {
                out.push_back(ch);
                continue;
            }
            if (i + 1 >= raw.size()) {
                return false;
            }
            const char esc = raw[++i];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (i + 4 >= raw.size()) {
                        return false;
                    }
                    std::uint32_t cp = 0;
                    if (!ParseHex4(raw.substr(i + 1, 4), cp)) {
                        return false;
                    }
                    i += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 < raw.size() &&
                        raw[i + 1] == '\\' && raw[i + 2] == 'u') {
                        std::uint32_t low = 0;
                        if (ParseHex4(raw.substr(i + 3, 4), low) &&
                            low >= 0xDC00 && low <= 0xDFFF) {
                            i += 6;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    AppendUtf8CodePoint(cp, out);
                    break;
                }
                default:
                    return false;
            }
        }
        return true;
    }

private:
    static bool ParseHex4(std::string_view hex, std::uint32_t& out) {
        if (hex.size() != 4) {
            return false;
        }
        std::uint32_t val = 0;
        for (char c : hex) {
            val <<= 4;
            if (c >= '0' && c <= '9') {
                val |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val |= static_cast<std::uint32_t>(10 + c - 'a');
            } else if (c >= 'A' && c <= 'F') {
                val |= static_cast<std::uint32_t>(10 + c - 'A');
            } else {
                return false;
            }
        }
        out = val;
        return true;
    }

    bool SkipNumber() {
        if (pos_ < input_.size() && input_[pos_] == '-') {
            ++pos_;
        }
        const std::size_t digits_start = pos_;
        while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
            ++pos_;
        }
        if (pos_ == digits_start) {
            return false;
        }
        if (pos_ < input_.size() && input_[pos_] == '.') {
            ++pos_;
            const std::size_t frac_start = pos_;
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
            if (pos_ == frac_start) {
                return false;
            }
        }
        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                ++pos_;
            }
            const std::size_t exp_start = pos_;
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
            if (pos_ == exp_start) {
                return false;
            }
        }
        return true;
    }

    std::string_view input_;
    std::size_t pos_ = 0;
};

}  // namespace

void Base64Encode(const std::uint8_t* data, std::size_t len, std::string& out) {
    const std::size_t encoded_len = ((len + 2) / 3) * 4;
    out.reserve(out.size() + encoded_len);

    std::size_t i = 0;
    while (i + 3 <= len) {
        const std::uint32_t triple = (static_cast<std::uint32_t>(data[i]) << 16) |
                                     (static_cast<std::uint32_t>(data[i + 1]) << 8) |
                                     static_cast<std::uint32_t>(data[i + 2]);
        out.push_back(kBase64Alphabet[(triple >> 18) & 0x3F]);
        out.push_back(kBase64Alphabet[(triple >> 12) & 0x3F]);
        out.push_back(kBase64Alphabet[(triple >> 6) & 0x3F]);
        out.push_back(kBase64Alphabet[triple & 0x3F]);
        i += 3;
    }

    const std::size_t rem = len - i;
    if (rem == 1) {
        const std::uint32_t val = static_cast<std::uint32_t>(data[i]) << 16;
        out.push_back(kBase64Alphabet[(val >> 18) & 0x3F]);
        out.push_back(kBase64Alphabet[(val >> 12) & 0x3F]);
        out.push_back('=');
        out.push_back('=');
    } else if (rem == 2) {
        const std::uint32_t val = (static_cast<std::uint32_t>(data[i]) << 16) |
                                  (static_cast<std::uint32_t>(data[i + 1]) << 8);
        out.push_back(kBase64Alphabet[(val >> 18) & 0x3F]);
        out.push_back(kBase64Alphabet[(val >> 12) & 0x3F]);
        out.push_back(kBase64Alphabet[(val >> 6) & 0x3F]);
        out.push_back('=');
    }
}

bool Base64Decode(std::string_view encoded, std::vector<std::uint8_t>& out) {
    out.clear();
    if (encoded.empty()) {
        return true;
    }
    out.reserve((encoded.size() / 4) * 3);

    std::uint32_t buf = 0;
    int count = 0;
    int padding = 0;
    for (char ch : encoded) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            continue;
        }
        if (ch == '=') {
            ++padding;
            if (padding > 2) {
                out.clear();
                return false;
            }
            buf <<= 6;
            ++count;
            if (count == 4) {
                if (padding == 1) {
                    out.push_back(static_cast<std::uint8_t>((buf >> 16) & 0xFF));
                    out.push_back(static_cast<std::uint8_t>((buf >> 8) & 0xFF));
                } else {
                    out.push_back(static_cast<std::uint8_t>((buf >> 16) & 0xFF));
                }
                buf = 0;
                count = 0;
            }
            continue;
        }
        if (padding > 0) {
            out.clear();
            return false;
        }
        const std::int8_t val = kBase64DecodeTable[static_cast<unsigned char>(ch)];
        if (val < 0) {
            out.clear();
            return false;
        }
        buf = (buf << 6) | static_cast<std::uint32_t>(val);
        ++count;
        if (count == 4) {
            out.push_back(static_cast<std::uint8_t>((buf >> 16) & 0xFF));
            out.push_back(static_cast<std::uint8_t>((buf >> 8) & 0xFF));
            out.push_back(static_cast<std::uint8_t>(buf & 0xFF));
            buf = 0;
            count = 0;
        }
    }

    if (count != 0) {
        out.clear();
        return false;
    }
    return true;
}

bool Base64DecodePcm16(std::string_view encoded, std::vector<std::int16_t>& out_pcm) {
    out_pcm.clear();
    if (encoded.empty()) {
        return true;
    }

    // Stream-decode directly into int16_t samples without allocating an intermediate byte vector.
    out_pcm.reserve(((encoded.size() / 4) * 3) / 2);

    std::uint32_t buf = 0;
    int count = 0;
    int padding = 0;
    bool have_low_byte = false;
    std::uint8_t low_byte = 0;

    auto emit_byte = [&](std::uint8_t b) {
        if (!have_low_byte) {
            low_byte = b;
            have_low_byte = true;
        } else {
            const std::uint16_t sample_u16 =
                static_cast<std::uint16_t>(low_byte) | (static_cast<std::uint16_t>(b) << 8);
            out_pcm.push_back(static_cast<std::int16_t>(sample_u16));
            have_low_byte = false;
        }
    };

    for (char ch : encoded) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            continue;
        }
        if (ch == '=') {
            ++padding;
            if (padding > 2) {
                out_pcm.clear();
                return false;
            }
            buf <<= 6;
            ++count;
            if (count == 4) {
                if (padding == 1) {
                    emit_byte(static_cast<std::uint8_t>((buf >> 16) & 0xFF));
                    emit_byte(static_cast<std::uint8_t>((buf >> 8) & 0xFF));
                } else {
                    emit_byte(static_cast<std::uint8_t>((buf >> 16) & 0xFF));
                }
                buf = 0;
                count = 0;
            }
            continue;
        }
        if (padding > 0) {
            out_pcm.clear();
            return false;
        }
        const std::int8_t val = kBase64DecodeTable[static_cast<unsigned char>(ch)];
        if (val < 0) {
            out_pcm.clear();
            return false;
        }
        buf = (buf << 6) | static_cast<std::uint32_t>(val);
        ++count;
        if (count == 4) {
            emit_byte(static_cast<std::uint8_t>((buf >> 16) & 0xFF));
            emit_byte(static_cast<std::uint8_t>((buf >> 8) & 0xFF));
            emit_byte(static_cast<std::uint8_t>(buf & 0xFF));
            buf = 0;
            count = 0;
        }
    }

    if (count != 0 || have_low_byte) {
        out_pcm.clear();
        return false;
    }
    return true;
}

bool ParsePcmMimeSampleRate(std::string_view mime_type, std::uint32_t& out_sample_rate_hz) {
    out_sample_rate_hz = 0;
    while (!mime_type.empty() && mime_type.front() == ' ') {
        mime_type.remove_prefix(1);
    }
    if (!StartsWithCaseInsensitive(mime_type, "audio/pcm")) {
        return false;
    }
    // Ensure "audio/pcm" is followed by end-of-string or ';'.
    if (mime_type.size() > 9 && mime_type[9] != ';' && mime_type[9] != ' ') {
        return false;
    }

    // Walk semicolon-separated parameters looking for rate=<Hz>.
    std::size_t pos = mime_type.find(';');
    while (pos != std::string_view::npos) {
        ++pos;
        const std::size_t next = mime_type.find(';', pos);
        std::string_view param =
            next == std::string_view::npos ? mime_type.substr(pos) : mime_type.substr(pos, next - pos);
        while (!param.empty() && (param.front() == ' ' || param.front() == '\t')) {
            param.remove_prefix(1);
        }
        while (!param.empty() && (param.back() == ' ' || param.back() == '\t')) {
            param.remove_suffix(1);
        }
        if (StartsWithCaseInsensitive(param, "rate=")) {
            std::string_view rate_str = param.substr(5);
            std::uint32_t rate = 0;
            const auto res = std::from_chars(rate_str.data(), rate_str.data() + rate_str.size(), rate);
            if (res.ec == std::errc{} && res.ptr == rate_str.data() + rate_str.size() &&
                rate >= 8000 && rate <= 48000) {
                out_sample_rate_hz = rate;
                return true;
            }
            return false;
        }
        pos = next;
    }
    return false;
}

std::string RedactUrlForLog(std::string_view url) {
    const std::size_t cut = url.find_first_of("?#");
    if (cut == std::string_view::npos) {
        return std::string(url);
    }
    std::string safe(url.substr(0, cut));
    safe.append("?<redacted>");
    return safe;
}

std::string BuildTokenIssuerRequestJson(std::string_view voice_name) {
    if (voice_name.empty()) {
        return "{}";
    }
    std::string out;
    out.reserve(voice_name.size() + 24);
    out.append("{\"voiceName\":");
    AppendJsonEscapedString(voice_name, out);
    out.push_back('}');
    return out;
}

bool ParseTokenIssuerResponse(std::string_view json, EphemeralTokenGrant& out) {
    out = EphemeralTokenGrant{};
    if (json.empty() || json.size() > kMaxIssuerResponseBytes) {
        return false;
    }

    std::string parsed_ws_url;
    std::string parsed_auth_header_name;
    std::string parsed_auth_header_prefix;
    bool has_auth_header_name = false;
    bool has_auth_header_prefix = false;

    JsonScanner scanner(json);
    const bool ok = scanner.ParseObject([&](const std::string& key) -> bool {
        if (key == "token") return scanner.ReadString(out.token);
        if (key == "wsUrl") return scanner.ReadString(parsed_ws_url);
        if (key == "authHeaderName") {
            has_auth_header_name = true;
            return scanner.ReadString(parsed_auth_header_name);
        }
        if (key == "authHeaderPrefix") {
            has_auth_header_prefix = true;
            return scanner.ReadString(parsed_auth_header_prefix);
        }
        if (key == "model") return scanner.ReadString(out.model);
        if (key == "apiVersion") return scanner.ReadString(out.api_version);
        if (key == "expireTime") return scanner.ReadString(out.expire_time);
        if (key == "newSessionExpireTime") return scanner.ReadString(out.new_session_expire_time);
        if (key == "uses") return scanner.ReadUint32(out.uses);
        if (key == "inputAudio") {
            return scanner.ParseObject([&](const std::string& sub) -> bool {
                if (sub == "sampleRateHz") return scanner.ReadUint32(out.input_sample_rate_hz);
                return scanner.SkipValue();
            });
        }
        if (key == "outputAudio") {
            return scanner.ParseObject([&](const std::string& sub) -> bool {
                if (sub == "sampleRateHz") return scanner.ReadUint32(out.output_sample_rate_hz);
                return scanner.SkipValue();
            });
        }
        return scanner.SkipValue();
    });
    if (!ok) {
        out.WipeSecrets();
        return false;
    }
    scanner.SkipWs();
    if (!scanner.AtEnd()) {
        out.WipeSecrets();
        return false;
    }

    // R2-02 / F4: Validate token length and printable non-whitespace ASCII.
    const bool token_chars_ok = std::all_of(out.token.begin(), out.token.end(), [](unsigned char ch) {
        return ch > 0x20 && ch <= 0x7e;
    });
    if (out.token.size() < kMinEphemeralTokenLen || out.token.size() > kMaxEphemeralTokenLen ||
        !token_chars_ok) {
        out.WipeSecrets();
        return false;
    }

    // R2-02 / F4: Exact endpoint allowlist (scheme, host, default port, path;
    // no userinfo, alternate host, query string, or fragment).
    if (parsed_ws_url != kPinnedGeminiLiveWsUrl) {
        out.WipeSecrets();
        return false;
    }

    // R2-02 / F4: Auth header contract is fixed in firmware; reject mismatched
    // issuer header directives and always enforce pinned values.
    if (has_auth_header_name && parsed_auth_header_name != kPinnedGeminiAuthHeaderName) {
        out.WipeSecrets();
        return false;
    }
    if (has_auth_header_prefix && parsed_auth_header_prefix != kPinnedGeminiAuthHeaderPrefix) {
        out.WipeSecrets();
        return false;
    }

    if (out.model.empty() || out.model.size() > kMaxGeminiModelNameLen ||
        out.api_version.size() > 32 || out.expire_time.size() > 64 ||
        out.new_session_expire_time.size() > 64) {
        out.WipeSecrets();
        return false;
    }

    out.ws_url = kPinnedGeminiLiveWsUrl;
    out.auth_header_name = kPinnedGeminiAuthHeaderName;
    out.auth_header_prefix = kPinnedGeminiAuthHeaderPrefix;
    return true;
}

std::string BuildGeminiSetupJson(std::string_view model) {
    std::string normalized(model.empty() ? kDefaultGeminiLiveModel : model);
    if (normalized.rfind("models/", 0) != 0) {
        normalized.insert(0, "models/");
    }
    std::string out;
    out.reserve(normalized.size() + 32);
    out.append("{\"setup\":{\"model\":");
    AppendJsonEscapedString(normalized, out);
    out.append("}}");
    return out;
}

void BuildGeminiRealtimeAudioJson(const std::int16_t* pcm, std::size_t sample_count,
                                  std::uint32_t sample_rate_hz, std::string& out) {
    out.clear();
    const std::size_t byte_len = sample_count * sizeof(std::int16_t);
    out.reserve(((byte_len + 2) / 3) * 4 + 96);
    out.append("{\"realtimeInput\":{\"audio\":{\"data\":\"");
    if (pcm != nullptr && byte_len > 0) {
        Base64Encode(reinterpret_cast<const std::uint8_t*>(pcm), byte_len, out);
    }
    out.append("\",\"mimeType\":\"audio/pcm;rate=");
    out.append(std::to_string(sample_rate_hz));
    out.append("\"}}}");
}

std::string BuildGeminiAudioStreamEndJson() {
    return "{\"realtimeInput\":{\"audioStreamEnd\":true}}";
}

std::string BuildGeminiClientTextTurnJson(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 96);
    out.append("{\"clientContent\":{\"turns\":[{\"role\":\"user\",\"parts\":[{\"text\":");
    AppendJsonEscapedString(text, out);
    out.append("}]}],\"turnComplete\":true}}");
    return out;
}

bool ParseGeminiServerMessage(std::string_view json, GeminiServerEvent& out) {
    out = GeminiServerEvent{};
    JsonScanner scanner(json);

    auto parse_inline_data = [&]() -> bool {
        std::string mime_type;
        std::string_view raw_b64;
        bool b64_has_escapes = false;
        bool has_data = false;

        const bool ok = scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "mimeType") return scanner.ReadString(mime_type);
            if (k == "data") {
                has_data = scanner.ReadRawStringSlice(raw_b64, b64_has_escapes);
                return has_data;
            }
            return scanner.SkipValue();
        });
        if (!ok) {
            return false;
        }
        if (!has_data || raw_b64.empty()) {
            return true;
        }

        std::uint32_t rate_hz = 0;
        if (!ParsePcmMimeSampleRate(mime_type, rate_hz)) {
            // Ignore non-PCM inlineData (e.g., future image/metadata parts) safely.
            return true;
        }

        GeminiAudioChunk chunk;
        chunk.mime_type = std::move(mime_type);
        chunk.sample_rate_hz = rate_hz;

        bool decoded = false;
        if (!b64_has_escapes) {
            decoded = Base64DecodePcm16(raw_b64, chunk.pcm);
        } else {
            std::string unescaped;
            if (JsonScanner::UnescapeJsonString(raw_b64, unescaped)) {
                decoded = Base64DecodePcm16(unescaped, chunk.pcm);
            }
        }
        if (!decoded) {
            return false;
        }
        if (!chunk.pcm.empty()) {
            out.audio_chunks.push_back(std::move(chunk));
        }
        return true;
    };

    auto parse_part = [&]() -> bool {
        return scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "inlineData") {
                return parse_inline_data();
            }
            if (k == "text") {
                std::string text;
                if (!scanner.ReadString(text)) return false;
                out.model_text.append(text);
                return true;
            }
            return scanner.SkipValue();
        });
    };

    auto parse_model_turn = [&]() -> bool {
        out.has_model_turn = true;
        return scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "parts") {
                return scanner.ParseArray(parse_part);
            }
            return scanner.SkipValue();
        });
    };

    auto parse_transcription = [&](std::string& dst) -> bool {
        return scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "text") {
                std::string text;
                if (!scanner.ReadString(text)) return false;
                dst.append(text);
                return true;
            }
            return scanner.SkipValue();
        });
    };

    auto parse_server_content = [&]() -> bool {
        out.has_server_content = true;
        return scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "modelTurn") return parse_model_turn();
            if (k == "interrupted") return scanner.ReadBool(out.interrupted);
            if (k == "turnComplete") return scanner.ReadBool(out.turn_complete);
            if (k == "generationComplete") return scanner.ReadBool(out.generation_complete);
            if (k == "inputTranscription") return parse_transcription(out.input_transcript);
            if (k == "outputTranscription") return parse_transcription(out.output_transcript);
            return scanner.SkipValue();
        });
    };

    auto parse_go_away = [&]() -> bool {
        out.has_go_away = true;
        return scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "timeLeft") return scanner.ReadString(out.go_away_time_left);
            return scanner.SkipValue();
        });
    };

    auto parse_error = [&]() -> bool {
        out.has_error = true;
        return scanner.ParseObject([&](const std::string& k) -> bool {
            if (k == "message") return scanner.ReadString(out.error_message);
            return scanner.SkipValue();
        });
    };

    const bool ok = scanner.ParseObject([&](const std::string& key) -> bool {
        if (key == "setupComplete") {
            out.has_setup_complete = true;
            return scanner.SkipValue();
        }
        if (key == "serverContent") {
            return parse_server_content();
        }
        if (key == "goAway") {
            return parse_go_away();
        }
        if (key == "error") {
            return parse_error();
        }
        return scanner.SkipValue();
    });
    if (!ok) {
        return false;
    }
    scanner.SkipWs();
    return scanner.AtEnd();
}

}  // namespace qubito::ai

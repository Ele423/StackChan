#include "ai_service_credentials.h"

#include <esp_log.h>
#include <nvs.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>

namespace qubito::ai {
namespace {
constexpr const char* TAG = "AICredentials";
constexpr const char* kIssuerUrlKey = "issuer_url";
constexpr const char* kDeviceTokenKey = "dev_token";
constexpr std::size_t kIssuerUrlMax = 192;
constexpr std::size_t kDeviceTokenMin = 8;
constexpr std::size_t kDeviceTokenMax = 256;

bool log_nvs_error(esp_err_t err) {
    if (err == ESP_OK) {
        return true;
    }
    ESP_LOGW(TAG, "Credential NVS error: %s", esp_err_to_name(err));
    return false;
}

bool is_printable_no_space_ascii(const std::string& value) {
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch > 0x20 && ch <= 0x7e;
    });
}

bool extract_host_from_normalized_url(const std::string& normalized, std::size_t scheme_len,
                                      std::string& host_out) {
    host_out.clear();
    if (scheme_len >= normalized.size()) {
        return false;
    }
    const std::size_t authority_end = normalized.find('/', scheme_len);
    const std::string authority =
        authority_end == std::string::npos
            ? normalized.substr(scheme_len)
            : normalized.substr(scheme_len, authority_end - scheme_len);
    if (authority.empty()) {
        return false;
    }
    // Reject IPv6 brackets for plain HTTP or malformed empty host/port.
    const std::size_t colon = authority.find(':');
    if (colon == std::string::npos) {
        host_out = authority;
        return !host_out.empty();
    }
    if (authority.find(':', colon + 1) != std::string::npos) {
        return false;
    }
    host_out = authority.substr(0, colon);
    const std::string port_str = authority.substr(colon + 1);
    if (host_out.empty() || port_str.empty()) {
        return false;
    }
    unsigned port = 0;
    const auto res = std::from_chars(port_str.data(), port_str.data() + port_str.size(), port);
    return res.ec == std::errc{} && res.ptr == port_str.data() + port_str.size() && port >= 1 &&
           port <= 65535;
}

bool read_nvs_string(nvs_handle_t handle, const char* key, std::size_t max_len, std::string& out) {
    out.clear();
    size_t size = 0;
    auto err = nvs_get_str(handle, key, nullptr, &size);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return true;
    }
    if (err != ESP_OK || size == 0 || size > max_len + 1) {
        return false;
    }
    std::string buf(size, '\0');
    err = nvs_get_str(handle, key, buf.data(), &size);
    if (err != ESP_OK || size == 0 || size > buf.size() || buf[size - 1] != '\0') {
        return false;
    }
    out.assign(buf.data(), size - 1);
    return true;
}
}  // namespace

std::string NormalizeIssuerUrl(const std::string& url) {
    std::size_t start = 0;
    while (start < url.size() && (url[start] == ' ' || url[start] == '\t')) {
        ++start;
    }
    std::size_t end = url.size();
    while (end > start && (url[end - 1] == ' ' || url[end - 1] == '\t' || url[end - 1] == '/')) {
        --end;
    }
    return url.substr(start, end - start);
}

bool IsPrivateRfc1918Ipv4Host(const std::string& host) {
    // Strictly parse dotted-quad IPv4 (no leading zeros like 010.x, no spaces).
    std::array<unsigned, 4> octets{};
    std::size_t pos = 0;
    for (int part = 0; part < 4; ++part) {
        const std::size_t dot = host.find('.', pos);
        if (part < 3 && dot == std::string::npos) {
            return false;
        }
        if (part == 3 && dot != std::string::npos) {
            return false;
        }
        const std::size_t end = part < 3 ? dot : host.size();
        const std::size_t len = end - pos;
        if (len == 0 || len > 3) {
            return false;
        }
        if (len > 1 && host[pos] == '0') {
            return false;
        }
        unsigned val = 0;
        const auto res = std::from_chars(host.data() + pos, host.data() + end, val);
        if (res.ec != std::errc{} || res.ptr != host.data() + end || val > 255) {
            return false;
        }
        octets[static_cast<std::size_t>(part)] = val;
        pos = end + 1;
    }

    // RFC 1918 ranges only: 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16.
    // Loopback (127.0.0.0/8), link-local (169.254.0.0/16), and public IPs are rejected.
    if (octets[0] == 10) {
        return true;
    }
    if (octets[0] == 172 && octets[1] >= 16 && octets[1] <= 31) {
        return true;
    }
    if (octets[0] == 192 && octets[1] == 168) {
        return true;
    }
    return false;
}

bool IsInsecureHttpIssuerUrl(const std::string& url) {
    const std::string normalized = NormalizeIssuerUrl(url);
    return normalized.rfind("http://", 0) == 0;
}

bool IsValidIssuerUrl(const std::string& url) {
    const std::string normalized = NormalizeIssuerUrl(url);
    if (normalized.empty() || normalized.size() > kIssuerUrlMax) {
        return false;
    }
    if (!is_printable_no_space_ascii(normalized)) {
        return false;
    }
    // Reject query strings, fragments, or userinfo credentials embedded in URLs.
    if (normalized.find('?') != std::string::npos ||
        normalized.find('#') != std::string::npos ||
        normalized.find('@') != std::string::npos) {
        return false;
    }

    const bool is_https = normalized.rfind("https://", 0) == 0;
    const bool is_http = normalized.rfind("http://", 0) == 0;
    if (!is_https && !is_http) {
        return false;
    }

    std::string host;
    if (!extract_host_from_normalized_url(normalized, is_https ? 8 : 7, host)) {
        return false;
    }

    if (is_http) {
        // C3-04 / R2-04: plain HTTP is allowed ONLY for RFC 1918 private LAN IPs.
        // Public domains/IPs, .local (no mDNS on CoreS3), and loopback are rejected.
        return IsPrivateRfc1918Ipv4Host(host);
    }

    // HTTPS host must contain valid hostname characters and not end with ".local".
    if (host.size() >= 6 && host.compare(host.size() - 6, 6, ".local") == 0) {
        return false;
    }
    return std::all_of(host.begin(), host.end(), [](unsigned char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
               (ch >= '0' && ch <= '9') || ch == '.' || ch == '-';
    });
}

bool IsValidDeviceBearerToken(const std::string& token) {
    if (token.size() < kDeviceTokenMin || token.size() > kDeviceTokenMax) {
        return false;
    }
    if (!is_printable_no_space_ascii(token)) {
        return false;
    }
    // Defense-in-depth: reject Google long-lived API keys (AIza...) so they
    // cannot be stored on the robot instead of a revocable per-device token.
    if (token.rfind("AIza", 0) == 0) {
        ESP_LOGE(TAG, "Refusing to store long-lived Google API key on device");
        return false;
    }
    return true;
}

bool LoadDeviceIssuerCredentials(DeviceIssuerCredentials& credentials) {
    credentials = DeviceIssuerCredentials{};
    nvs_handle_t handle{};
    auto err = nvs_open(kDeviceCredentialsNvsNamespace, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return true;
    }
    if (!log_nvs_error(err)) {
        return false;
    }

    std::string url;
    std::string token;
    const bool ok_url = read_nvs_string(handle, kIssuerUrlKey, kIssuerUrlMax, url);
    const bool ok_tok = read_nvs_string(handle, kDeviceTokenKey, kDeviceTokenMax, token);
    nvs_close(handle);

    if (!ok_url || !ok_tok) {
        ESP_LOGW(TAG, "Stored device credentials failed size/format validation");
        return false;
    }
    if (!url.empty() && !IsValidIssuerUrl(url)) {
        return false;
    }
    if (!token.empty() && !IsValidDeviceBearerToken(token)) {
        return false;
    }

    credentials.issuer_url = url.empty() ? std::string() : NormalizeIssuerUrl(url);
    credentials.device_token = std::move(token);
    return true;
}

bool SaveDeviceIssuerCredentials(const DeviceIssuerCredentials& credentials) {
    const std::string normalized_url = NormalizeIssuerUrl(credentials.issuer_url);
    if (!IsValidIssuerUrl(normalized_url) || !IsValidDeviceBearerToken(credentials.device_token)) {
        return false;
    }

    nvs_handle_t handle{};
    auto err = nvs_open(kDeviceCredentialsNvsNamespace, NVS_READWRITE, &handle);
    if (!log_nvs_error(err)) {
        return false;
    }

    err = nvs_set_str(handle, kIssuerUrlKey, normalized_url.c_str());
    if (err == ESP_OK) {
        err = nvs_set_str(handle, kDeviceTokenKey, credentials.device_token.c_str());
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return log_nvs_error(err);
}

bool ClearDeviceIssuerCredentials() {
    nvs_handle_t handle{};
    auto err = nvs_open(kDeviceCredentialsNvsNamespace, NVS_READWRITE, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return true;
    }
    if (!log_nvs_error(err)) {
        return false;
    }

    esp_err_t err_url = nvs_erase_key(handle, kIssuerUrlKey);
    if (err_url == ESP_ERR_NVS_NOT_FOUND) {
        err_url = ESP_OK;
    }
    esp_err_t err_tok = nvs_erase_key(handle, kDeviceTokenKey);
    if (err_tok == ESP_ERR_NVS_NOT_FOUND) {
        err_tok = ESP_OK;
    }
    esp_err_t commit_err = (err_url == ESP_OK && err_tok == ESP_OK) ? nvs_commit(handle) : ESP_FAIL;
    nvs_close(handle);
    return log_nvs_error(err_url) && log_nvs_error(err_tok) && log_nvs_error(commit_err);
}

bool HasDeviceIssuerCredentials() {
    DeviceIssuerCredentials creds;
    if (!LoadDeviceIssuerCredentials(creds)) {
        return false;
    }
    return !creds.issuer_url.empty() && !creds.device_token.empty();
}

}  // namespace qubito::ai

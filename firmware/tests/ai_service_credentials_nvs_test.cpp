#include "ai_service/ai_service_credentials.h"
#include "ai_service/ai_service_settings.h"
#include "nvs.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
struct NamespaceDb {
    bool exists = false;
    std::unordered_map<std::string, std::vector<std::uint8_t>> values;
};

struct MultiNamespaceFakeNvs {
    std::map<std::string, NamespaceDb> namespaces;
    std::map<nvs_handle_t, std::string> open_handles;
    nvs_handle_t next_handle = 1;
} db;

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

const char* esp_err_to_name(esp_err_t e) {
    switch (e) {
        case ESP_OK: return "ESP_OK";
        case ESP_ERR_NVS_NOT_FOUND: return "ESP_ERR_NVS_NOT_FOUND";
        case ESP_ERR_INVALID_SIZE: return "ESP_ERR_INVALID_SIZE";
        case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
        default: return "ESP_FAIL";
    }
}

esp_err_t nvs_open(const char* name, int mode, nvs_handle_t* out) {
    auto& ns = db.namespaces[name];
    if (mode == NVS_READONLY && !ns.exists) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    ns.exists = true;
    const nvs_handle_t handle = db.next_handle++;
    db.open_handles[handle] = name;
    *out = handle;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle) {
    db.open_handles.erase(handle);
}

esp_err_t nvs_get_str(nvs_handle_t handle, const char* key, char* out, std::size_t* size) {
    auto h = db.open_handles.find(handle);
    if (h == db.open_handles.end()) return ESP_ERR_INVALID_ARG;
    auto& vals = db.namespaces[h->second].values;
    auto it = vals.find(key);
    if (it == vals.end()) return ESP_ERR_NVS_NOT_FOUND;
    if (!out) {
        *size = it->second.size();
        return ESP_OK;
    }
    if (*size < it->second.size()) return ESP_ERR_INVALID_SIZE;
    std::memcpy(out, it->second.data(), it->second.size());
    *size = it->second.size();
    return ESP_OK;
}

esp_err_t nvs_set_str(nvs_handle_t handle, const char* key, const char* value) {
    auto h = db.open_handles.find(handle);
    if (h == db.open_handles.end()) return ESP_ERR_INVALID_ARG;
    const auto n = std::strlen(value) + 1;
    auto& vec = db.namespaces[h->second].values[key];
    vec.resize(n);
    std::memcpy(vec.data(), value, n);
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* out, std::size_t* size) {
    auto h = db.open_handles.find(handle);
    if (h == db.open_handles.end()) return ESP_ERR_INVALID_ARG;
    auto& vals = db.namespaces[h->second].values;
    auto it = vals.find(key);
    if (it == vals.end()) return ESP_ERR_NVS_NOT_FOUND;
    if (!out) {
        *size = it->second.size();
        return ESP_OK;
    }
    if (*size < it->second.size()) return ESP_ERR_INVALID_SIZE;
    std::memcpy(out, it->second.data(), it->second.size());
    *size = it->second.size();
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, std::size_t n) {
    auto h = db.open_handles.find(handle);
    if (h == db.open_handles.end()) return ESP_ERR_INVALID_ARG;
    const auto* p = static_cast<const std::uint8_t*>(value);
    db.namespaces[h->second].values[key] = std::vector<std::uint8_t>(p, p + n);
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char* key) {
    auto h = db.open_handles.find(handle);
    if (h == db.open_handles.end()) return ESP_ERR_INVALID_ARG;
    auto& vals = db.namespaces[h->second].values;
    auto it = vals.find(key);
    if (it == vals.end()) return ESP_ERR_NVS_NOT_FOUND;
    vals.erase(it);
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t) {
    return ESP_OK;
}

int main() {
    using namespace qubito::ai;

    // 1. Missing namespace defaults cleanly to unconfigured.
    DeviceIssuerCredentials loaded;
    check(LoadDeviceIssuerCredentials(loaded), "missing credential namespace loads cleanly");
    check(loaded.issuer_url.empty() && loaded.device_token.empty(), "defaults are empty");
    check(!HasDeviceIssuerCredentials(), "HasDeviceIssuerCredentials is false initially");
    check(db.open_handles.empty(), "no leaked handles after initial load");

    // 2. Reject invalid URLs, public HTTP, .local, loopback (C3-04), and Google API keys (AIza...).
    check(!SaveDeviceIssuerCredentials({"ftp://bad.local", "valid-device-token-1234"}),
          "reject non-http(s) issuer URL");
    check(!SaveDeviceIssuerCredentials({"https://issuer.example.com?token=leak", "valid-device-token-1234"}),
          "reject issuer URL with query string");
    check(!SaveDeviceIssuerCredentials({"http://issuer.example.com:8080", "valid-device-token-1234"}),
          "reject plain HTTP to public domain");
    check(!SaveDeviceIssuerCredentials({"http://8.8.8.8:8080", "valid-device-token-1234"}),
          "reject plain HTTP to public IPv4");
    check(!SaveDeviceIssuerCredentials({"http://172.32.0.1:8080", "valid-device-token-1234"}),
          "reject plain HTTP outside RFC 1918 172.16/12 range");
    check(!SaveDeviceIssuerCredentials({"http://macbook.local:8080", "valid-device-token-1234"}),
          "reject .local HTTP host (no mDNS on CoreS3, C3-04)");
    check(!SaveDeviceIssuerCredentials({"https://macbook.local:8443", "valid-device-token-1234"}),
          "reject .local HTTPS host (no mDNS on CoreS3, C3-04)");
    check(!SaveDeviceIssuerCredentials({"http://127.0.0.1:8080", "valid-device-token-1234"}),
          "reject loopback IPv4 HTTP host on device (C3-04)");
    check(!SaveDeviceIssuerCredentials({"http://localhost:8080", "valid-device-token-1234"}),
          "reject localhost HTTP host on device (C3-04)");
    check(IsValidIssuerUrl("http://192.168.1.50:8080") && IsInsecureHttpIssuerUrl("http://192.168.1.50:8080"),
          "allow RFC 1918 192.168.x.x LAN HTTP and flag as insecure");
    check(IsValidIssuerUrl("http://10.0.0.5:8080"), "allow RFC 1918 10.x.x.x LAN HTTP");
    check(IsValidIssuerUrl("http://172.16.4.2:8080"), "allow RFC 1918 172.16-31.x.x LAN HTTP");
    check(IsValidIssuerUrl("https://issuer.example.run.app") && !IsInsecureHttpIssuerUrl("https://issuer.example.run.app"),
          "allow HTTPS to public host and mark secure");
    check(!SaveDeviceIssuerCredentials({"https://issuer.example.com", "short"}),
          "reject too-short device token");
    check(!SaveDeviceIssuerCredentials({"https://issuer.example.com", "AIzaSyFakeLongLivedGoogleApiKey12345"}),
          "reject long-lived Google API key prefix AIza");
    check(!HasDeviceIssuerCredentials(), "failed saves leave credentials unconfigured");

    // 3. Save valid credentials and verify namespace isolation from B2 qubito_ai/config_v2.
    QubitoAIConfig ai_cfg;
    ai_cfg.active_service = AIServiceType::DirectCloudAI;
    ai_cfg.direct_cloud.provider = AIProvider::GoogleGemini;
    check(SaveQubitoAIConfig(ai_cfg), "save B2 config_v2 in qubito_ai namespace");

    DeviceIssuerCredentials creds;
    creds.issuer_url = "https://qubito-token-issuer.example.run.app///";
    creds.device_token = "qubito_dev_tok_0123456789abcdef";
    check(SaveDeviceIssuerCredentials(creds), "save valid issuer credentials");
    check(HasDeviceIssuerCredentials(), "HasDeviceIssuerCredentials returns true");

    check(LoadDeviceIssuerCredentials(loaded), "load saved credentials");
    check(loaded.issuer_url == "https://qubito-token-issuer.example.run.app",
          "issuer URL trailing slashes normalized");
    check(loaded.device_token == creds.device_token, "device bearer token round-trips");

    // Confirm strict NVS namespace isolation.
    check(db.namespaces["qubito_ai"].values.find("dev_token") == db.namespaces["qubito_ai"].values.end(),
          "device token is NOT stored in B2 qubito_ai namespace");
    check(db.namespaces["qubito_cred"].values.find("dev_token") != db.namespaces["qubito_cred"].values.end(),
          "device token IS stored in dedicated qubito_cred namespace");
    check(db.namespaces["qubito_cred"].values.find("config_v2") == db.namespaces["qubito_cred"].values.end(),
          "config_v2 is NOT stored in qubito_cred namespace");

    // 4. Clear credentials without disturbing B2 config_v2.
    check(ClearDeviceIssuerCredentials(), "clear device credentials succeeds");
    check(!HasDeviceIssuerCredentials(), "HasDeviceIssuerCredentials false after clear");
    QubitoAIConfig ai_reloaded;
    check(LoadQubitoAIConfig(ai_reloaded) &&
              ai_reloaded.active_service == AIServiceType::DirectCloudAI,
          "clearing credentials preserves B2 config_v2");
    check(db.open_handles.empty(), "all NVS handles closed");

    std::cout << (failures == 0 ? "All credential NVS tests passed.\n"
                                : "Credential NVS tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

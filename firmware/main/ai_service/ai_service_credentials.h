#pragma once

#include <string>

namespace qubito::ai {

// Dedicated credential boundary for Direct Cloud AI (T28).
// Persisted in its own NVS namespace ("qubito_cred"), strictly separated from
// B2's "qubito_ai"/"config_v2" settings record.
//
// Security invariant:
//   - Stores ONLY the device-to-token-issuer URL and per-device bearer secret.
//   - Never stores a long-lived Gemini API key (keys starting with "AIza" are
//     rejected on save) and never stores ephemeral session tokens (RAM only).
//   - Allows https:// to any valid host. Plain http:// is structurally restricted
//     to RFC 1918 private IPv4 addresses only (10/8, 172.16/12, 192.168/16) for
//     trusted home-LAN development; public HTTP, .local (no mDNS on CoreS3), and
//     loopback are rejected.
//   - Never logs device_token values.
struct DeviceIssuerCredentials {
    std::string issuer_url;
    std::string device_token;
};

constexpr const char* kDeviceCredentialsNvsNamespace = "qubito_cred";

bool IsPrivateRfc1918Ipv4Host(const std::string& host);
bool IsInsecureHttpIssuerUrl(const std::string& url);
bool IsValidIssuerUrl(const std::string& url);
bool IsValidDeviceBearerToken(const std::string& token);
std::string NormalizeIssuerUrl(const std::string& url);

bool LoadDeviceIssuerCredentials(DeviceIssuerCredentials& credentials);
bool SaveDeviceIssuerCredentials(const DeviceIssuerCredentials& credentials);
bool ClearDeviceIssuerCredentials();
bool HasDeviceIssuerCredentials();

}  // namespace qubito::ai

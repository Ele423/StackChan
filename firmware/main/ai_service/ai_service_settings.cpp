#include "ai_service_settings.h"

#include <esp_log.h>
#include <nvs.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>

namespace qubito::ai {
namespace {
constexpr const char* TAG = "AIServiceSettings";
constexpr const char* NS = "qubito_ai";
constexpr const char* CONFIG_KEY = "config_v2";
constexpr const char* LEGACY_KEY = "direct_model";
constexpr std::uint32_t kMagic = 0x51414932; // "QAI2"
constexpr std::size_t kModelMax = 96;
constexpr std::size_t kUrlMax = 192;
constexpr std::size_t kVoiceMax = 64;

struct PersistedConfig {
    std::uint32_t magic;
    std::uint32_t schema_version;
    std::uint8_t active_service;
    std::uint8_t provider;
    std::uint8_t selection_mode;
    std::uint8_t credential_configured;
    char model_id[kModelMax + 1];
    char custom_model_id[kModelMax + 1];
    char endpoint[kUrlMax + 1];
    char voice_id[kVoiceMax + 1];
    char gateway_url[kUrlMax + 1];
    char gateway_model_id[kModelMax + 1];
    char gateway_voice_id[kVoiceMax + 1];
    char legacy_b1_direct_model_id[kModelMax + 1];
};
static_assert(std::is_trivially_copyable<PersistedConfig>::value, "NVS record must be POD");

bool log_error(esp_err_t err) {
    if (err == ESP_OK) return true;
    ESP_LOGW(TAG, "NVS: %s", esp_err_to_name(err));
    return false;
}

bool valid_text(const std::string& value, std::size_t max_len) {
    if (value.size() > max_len) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch >= 0x20 && ch <= 0x7e;
    });
}

template <std::size_t N>
bool copy_in(char (&out)[N], const std::string& value) {
    if (!valid_text(value, N - 1)) return false;
    std::memset(out, 0, N);
    std::memcpy(out, value.data(), value.size());
    return true;
}

template <std::size_t N>
bool copy_out(const char (&in)[N], std::string& value) {
    const auto end = std::find(in, in + N, '\0');
    if (end == in + N) return false;
    value.assign(in, end);
    return valid_text(value, N - 1);
}

bool read_legacy(nvs_handle_t handle, std::string& value) {
    size_t size = 0;
    auto err = nvs_get_str(handle, LEGACY_KEY, nullptr, &size);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK || size == 0 || size > kModelMax + 1) return false;
    std::array<char, kModelMax + 1> buffer{};
    err = nvs_get_str(handle, LEGACY_KEY, buffer.data(), &size);
    if (err != ESP_OK || size == 0 || size > buffer.size() || buffer[size - 1] != '\0') return false;
    value.assign(buffer.data(), size - 1);
    return valid_text(value, kModelMax);
}

bool encode(const QubitoAIConfig& config, PersistedConfig& out) {
    if (config.schema_version != kQubitoAIConfigSchemaVersion) return false;
    if (static_cast<unsigned>(config.active_service) > static_cast<unsigned>(AIServiceType::LocalAIGateway) ||
        static_cast<unsigned>(config.direct_cloud.provider) > static_cast<unsigned>(AIProvider::Custom) ||
        static_cast<unsigned>(config.gateway.selection_mode) > static_cast<unsigned>(ModelSelectionMode::DeviceSelected)) return false;
    out = {};
    out.magic = kMagic;
    out.schema_version = kQubitoAIConfigSchemaVersion;
    out.active_service = static_cast<std::uint8_t>(config.active_service);
    out.provider = static_cast<std::uint8_t>(config.direct_cloud.provider);
    out.selection_mode = static_cast<std::uint8_t>(config.gateway.selection_mode);
    out.credential_configured = config.direct_cloud.credential_configured ? 1 : 0;
    return copy_in(out.model_id, config.direct_cloud.model_id) &&
           copy_in(out.custom_model_id, config.direct_cloud.custom_model_id) &&
           copy_in(out.endpoint, config.direct_cloud.endpoint) &&
           copy_in(out.voice_id, config.direct_cloud.voice_id) &&
           copy_in(out.gateway_url, config.gateway.gateway_url) &&
           copy_in(out.gateway_model_id, config.gateway.selected_model_id) &&
           copy_in(out.gateway_voice_id, config.gateway.voice_id) &&
           copy_in(out.legacy_b1_direct_model_id, config.legacy_b1_direct_model_id);
}

bool decode(const PersistedConfig& in, QubitoAIConfig& out) {
    if (in.magic != kMagic || in.schema_version != kQubitoAIConfigSchemaVersion ||
        in.active_service > static_cast<std::uint8_t>(AIServiceType::LocalAIGateway) ||
        in.provider > static_cast<std::uint8_t>(AIProvider::Custom) ||
        in.selection_mode > static_cast<std::uint8_t>(ModelSelectionMode::DeviceSelected) ||
        in.credential_configured > 1) return false;
    QubitoAIConfig value;
    value.schema_version = in.schema_version;
    value.active_service = static_cast<AIServiceType>(in.active_service);
    value.direct_cloud.provider = static_cast<AIProvider>(in.provider);
    value.gateway.selection_mode = static_cast<ModelSelectionMode>(in.selection_mode);
    value.direct_cloud.credential_configured = in.credential_configured != 0;
    if (!copy_out(in.model_id, value.direct_cloud.model_id) ||
        !copy_out(in.custom_model_id, value.direct_cloud.custom_model_id) ||
        !copy_out(in.endpoint, value.direct_cloud.endpoint) ||
        !copy_out(in.voice_id, value.direct_cloud.voice_id) ||
        !copy_out(in.gateway_url, value.gateway.gateway_url) ||
        !copy_out(in.gateway_model_id, value.gateway.selected_model_id) ||
        !copy_out(in.gateway_voice_id, value.gateway.voice_id) ||
        !copy_out(in.legacy_b1_direct_model_id, value.legacy_b1_direct_model_id)) return false;
    out = value;
    return true;
}
}  // namespace

bool LoadQubitoAIConfig(QubitoAIConfig& config) {
    config = QubitoAIConfig{};
    nvs_handle_t handle{};
    auto err = nvs_open(NS, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (!log_error(err)) return false;

    PersistedConfig stored{};
    size_t size = sizeof(stored);
    err = nvs_get_blob(handle, CONFIG_KEY, &stored, &size);
    if (err == ESP_OK) {
        nvs_close(handle);
        if (size != sizeof(stored)) return log_error(ESP_ERR_INVALID_SIZE);
        return decode(stored, config);
    }
    if (err != ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(handle);
        return log_error(err);
    }

    // B1 migration: preserve the old text value as legacy metadata only.
    const bool migrated = read_legacy(handle, config.legacy_b1_direct_model_id);
    nvs_close(handle);
    if (!migrated) return log_error(ESP_ERR_INVALID_SIZE);
    config.schema_version = kQubitoAIConfigSchemaVersion;
    config.active_service = AIServiceType::XiaoZhi;
    config.gateway.selection_mode = ModelSelectionMode::GatewayManaged;
    return true;
}

bool SaveQubitoAIConfig(const QubitoAIConfig& config) {
    PersistedConfig stored{};
    if (!encode(config, stored)) return false;
    nvs_handle_t handle{};
    auto err = nvs_open(NS, NVS_READWRITE, &handle);
    if (!log_error(err)) return false;
    err = nvs_set_blob(handle, CONFIG_KEY, &stored, sizeof(stored));
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return log_error(err);
}

bool LoadLocalAIServiceSettings(LocalAIServiceSettings& settings) {
    QubitoAIConfig config;
    if (!LoadQubitoAIConfig(config)) return false;
    settings.direct_model = config.legacy_b1_direct_model_id;
    return true;
}

bool SaveLocalAIServiceSettings(const LocalAIServiceSettings& settings) {
    if (!valid_text(settings.direct_model, kModelMax)) return false;
    nvs_handle_t handle{};
    auto err = nvs_open(NS, NVS_READWRITE, &handle);
    if (!log_error(err)) return false;
    err = nvs_set_str(handle, LEGACY_KEY, settings.direct_model.c_str());
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return log_error(err);
}
}  // namespace qubito::ai

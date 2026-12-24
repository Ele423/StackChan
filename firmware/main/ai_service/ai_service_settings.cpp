#include "ai_service_settings.h"

#include <esp_log.h>
#include <nvs.h>

#include <algorithm>
#include <utility>

namespace qubito::ai {
namespace {
constexpr const char* TAG = "AIServiceSettings";
constexpr const char* NS = "qubito_ai";
constexpr const char* KEY = "direct_model";
constexpr size_t MAX_LEN = 96;

bool ok(esp_err_t err) {
    if (err == ESP_OK) return true;
    ESP_LOGW(TAG, "NVS: %s", esp_err_to_name(err));
    return false;
}

bool valid_model_id(const std::string& value) {
    if (value.size() > MAX_LEN) return false;
    // Model identifiers are deliberately restricted to printable ASCII. This
    // keeps the UI character limit and the persisted byte limit identical.
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch >= 0x20 && ch <= 0x7e;
    });
}
}  // namespace

bool LoadLocalAIServiceSettings(LocalAIServiceSettings& settings) {
    settings = {};

    nvs_handle_t handle{};
    auto err = nvs_open(NS, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (!ok(err)) return false;

    size_t size = 0;
    err = nvs_get_str(handle, KEY, nullptr, &size);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(handle);
        return true;
    }
    if (err != ESP_OK || size == 0 || size > MAX_LEN + 1) {
        nvs_close(handle);
        return ok(err == ESP_OK ? ESP_ERR_INVALID_SIZE : err);
    }

    std::string model(size, '\\0');
    err = nvs_get_str(handle, KEY, model.data(), &size);
    nvs_close(handle);
    if (!ok(err)) return false;

    // Defend against inconsistent/corrupt NVS data and unexpected size changes.
    if (size == 0 || size > model.size() || model[size - 1] != '\\0' ||
        size > MAX_LEN + 1) {
        return ok(ESP_ERR_INVALID_SIZE);
    }

    model.resize(size - 1);
    if (!valid_model_id(model)) return ok(ESP_ERR_INVALID_ARG);

    settings.direct_model = std::move(model);
    return true;
}

bool SaveLocalAIServiceSettings(const LocalAIServiceSettings& settings) {
    if (!valid_model_id(settings.direct_model)) return false;

    nvs_handle_t handle{};
    auto err = nvs_open(NS, NVS_READWRITE, &handle);
    if (!ok(err)) return false;

    err = nvs_set_str(handle, KEY, settings.direct_model.c_str());
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return ok(err);
}
}  // namespace qubito::ai

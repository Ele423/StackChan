#pragma once
#include <cstddef>
#include <cstdint>
using esp_err_t = int;
using nvs_handle_t = std::uint32_t;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
constexpr esp_err_t ESP_ERR_NVS_NOT_FOUND = 0x1102;
constexpr esp_err_t ESP_ERR_INVALID_SIZE = 0x109;
constexpr esp_err_t ESP_ERR_INVALID_ARG = 0x102;
constexpr int NVS_READONLY = 0;
constexpr int NVS_READWRITE = 1;
const char* esp_err_to_name(esp_err_t err);
esp_err_t nvs_open(const char* name, int mode, nvs_handle_t* out_handle);
void nvs_close(nvs_handle_t handle);
esp_err_t nvs_get_str(nvs_handle_t handle, const char* key, char* out_value, std::size_t* length);
esp_err_t nvs_set_str(nvs_handle_t handle, const char* key, const char* value);
esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* out_value, std::size_t* length);
esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, std::size_t length);
esp_err_t nvs_erase_key(nvs_handle_t handle, const char* key);
esp_err_t nvs_commit(nvs_handle_t handle);
namespace nvs_mock {
void reset();
void set_raw_string(const char* key, const char* value, std::size_t size);
bool has_key(const char* key);
int open_handles();
}

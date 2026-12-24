#include "ai_service/ai_service_settings.h"
#include "nvs.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
struct FakeNvs {
    bool namespace_exists = false;
    bool has_committed = false;
    std::string committed;
    std::string pending;
    bool has_pending = false;
    int open_handles = 0;
    int get_calls = 0;
    int fail_get_call = 0;
    esp_err_t get_error = ESP_FAIL;
    esp_err_t open_error = ESP_OK;
    esp_err_t set_error = ESP_OK;
    esp_err_t commit_error = ESP_OK;
} db;

int failures = 0;

void check(bool condition, const char* name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    } else {
        std::cout << "PASS: " << name << '\n';
    }
}

void expect_load(bool expected, const char* name) {
    qubito::ai::LocalAIServiceSettings settings;
    settings.direct_model = "stale";
    const bool actual = qubito::ai::LoadLocalAIServiceSettings(settings);
    check(actual == expected, name);
}

void expect_value(const std::string& expected, const char* name) {
    qubito::ai::LocalAIServiceSettings settings;
    const bool loaded = qubito::ai::LoadLocalAIServiceSettings(settings);
    check(loaded && settings.direct_model == expected, name);
}
}  // namespace

const char* esp_err_to_name(esp_err_t err) {
    switch (err) {
        case ESP_OK: return "ESP_OK";
        case ESP_ERR_NVS_NOT_FOUND: return "ESP_ERR_NVS_NOT_FOUND";
        case ESP_ERR_INVALID_SIZE: return "ESP_ERR_INVALID_SIZE";
        case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
        default: return "ESP_FAIL";
    }
}

esp_err_t nvs_open(const char*, int mode, nvs_handle_t* out_handle) {
    if (db.open_error != ESP_OK) {
        const auto error = db.open_error;
        db.open_error = ESP_OK;
        return error;
    }
    if (mode == NVS_READONLY && !db.namespace_exists) return ESP_ERR_NVS_NOT_FOUND;
    db.namespace_exists = true;
    *out_handle = 1;
    ++db.open_handles;
    return ESP_OK;
}

void nvs_close(nvs_handle_t) {
    --db.open_handles;
}

esp_err_t nvs_get_str(nvs_handle_t, const char*, char* out_value, std::size_t* length) {
    ++db.get_calls;
    if (db.fail_get_call == db.get_calls) {
        db.fail_get_call = 0;
        return db.get_error;
    }
    if (!db.has_committed) return ESP_ERR_NVS_NOT_FOUND;
    const auto required = db.committed.size();
    if (!out_value) {
        *length = required;
        return ESP_OK;
    }
    if (*length < required) return ESP_ERR_INVALID_SIZE;
    std::memcpy(out_value, db.committed.data(), required);
    *length = required;
    return ESP_OK;
}

esp_err_t nvs_set_str(nvs_handle_t, const char*, const char* value) {
    if (db.set_error != ESP_OK) {
        const auto error = db.set_error;
        db.set_error = ESP_OK;
        return error;
    }
    db.pending = value;
    db.pending.push_back('\\0');
    db.has_pending = true;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t) {
    if (db.commit_error != ESP_OK) {
        const auto error = db.commit_error;
        db.commit_error = ESP_OK;
        db.has_pending = false;
        return error;
    }
    if (db.has_pending) {
        db.committed = db.pending;
        db.has_committed = true;
        db.has_pending = false;
    }
    return ESP_OK;
}

namespace nvs_mock {
void reset() { db = {}; }
void fail_next_open(esp_err_t error) { db.open_error = error; }
void fail_get_on_call(int call_number, esp_err_t error) {
    db.get_calls = 0;
    db.fail_get_call = call_number;
    db.get_error = error;
}
void fail_next_set(esp_err_t error) { db.set_error = error; }
void fail_next_commit(esp_err_t error) { db.commit_error = error; }
void set_raw_value(const char* value, std::size_t size) {
    db.namespace_exists = true;
    db.has_committed = true;
    db.committed.assign(value, size);
}
bool has_value() { return db.has_committed; }
const char* committed_value() { return db.committed.c_str(); }
int open_handles() { return db.open_handles; }
}  // namespace nvs_mock

int main() {
    using qubito::ai::LocalAIServiceSettings;
    using qubito::ai::LoadLocalAIServiceSettings;
    using qubito::ai::SaveLocalAIServiceSettings;

    nvs_mock::reset();
    expect_load(true, "missing namespace loads as empty defaults");
    check(nvs_mock::open_handles() == 0, "missing namespace leaves no open handle");

    nvs_mock::reset();
    nvs_handle_t empty_namespace{};
    check(nvs_open("qubito_ai", NVS_READWRITE, &empty_namespace) == ESP_OK,
          "create empty namespace for missing-key test");
    nvs_close(empty_namespace);
    expect_load(true, "missing key in existing namespace loads as empty defaults");

    nvs_mock::reset();
    LocalAIServiceSettings value{"gemini-2.5-flash"};
    check(SaveLocalAIServiceSettings(value), "save ordinary model ID");
    expect_value("gemini-2.5-flash", "load saved model ID");
    check(nvs_mock::open_handles() == 0, "round-trip closes all handles");

    value.direct_model.clear();
    check(SaveLocalAIServiceSettings(value), "save empty model ID");
    expect_value("", "empty model ID round-trips");

    value.direct_model.assign(96, 'm');
    check(SaveLocalAIServiceSettings(value), "save maximum 96-byte model ID");
    expect_value(std::string(96, 'm'), "load maximum 96-byte model ID");

    const std::string previous = nvs_mock::committed_value();
    value.direct_model.assign(97, 'x');
    check(!SaveLocalAIServiceSettings(value), "reject 97-byte model ID");
    expect_value(previous, "oversized save preserves previous committed value");

    value.direct_model = std::string("bad") + static_cast<char>(0xC3) + static_cast<char>(0xA9);
    check(!SaveLocalAIServiceSettings(value), "reject non-ASCII model ID");
    value.direct_model = std::string("bad") + '\0' + "id";
    check(!SaveLocalAIServiceSettings(value), "reject embedded NUL");

    nvs_mock::reset();
    const std::string too_long(98, 'z');
    nvs_mock::set_raw_value(too_long.c_str(), too_long.size() + 1);
    LocalAIServiceSettings corrupt;
    check(!LoadLocalAIServiceSettings(corrupt), "reject oversized stored value");
    check(corrupt.direct_model.empty(), "failed load leaves safe empty settings");

    nvs_mock::reset();
    const char unterminated[] = {'n','o','-','n','u','l'};
    nvs_mock::set_raw_value(unterminated, sizeof(unterminated));
    check(!LoadLocalAIServiceSettings(corrupt), "reject unterminated stored value");

    nvs_mock::reset();
    nvs_mock::fail_next_open(ESP_FAIL);
    expect_load(false, "report NVS open failure on load");
    check(nvs_mock::open_handles() == 0, "open failure leaks no handle");

    nvs_mock::reset();
    nvs_mock::set_raw_value("persisted", sizeof("persisted"));
    nvs_mock::fail_get_on_call(1, ESP_FAIL);
    expect_load(false, "report NVS size-query failure");
    check(nvs_mock::open_handles() == 0, "size-query failure closes handle");

    nvs_mock::reset();
    nvs_mock::set_raw_value("persisted", sizeof("persisted"));
    nvs_mock::fail_get_on_call(2, ESP_FAIL);
    expect_load(false, "report NVS value-read failure");
    check(nvs_mock::open_handles() == 0, "value-read failure closes handle");

    nvs_mock::reset();
    value.direct_model = "original";
    check(SaveLocalAIServiceSettings(value), "seed value before write-failure tests");
    const std::string original = nvs_mock::committed_value();

    nvs_mock::fail_next_open(ESP_FAIL);
    check(!SaveLocalAIServiceSettings(LocalAIServiceSettings{"new"}), "report NVS open failure on save");
    expect_value(original, "open failure preserves previous value");

    nvs_mock::fail_next_set(ESP_FAIL);
    check(!SaveLocalAIServiceSettings(LocalAIServiceSettings{"new"}), "report NVS set failure");
    expect_value(original, "set failure preserves previous value");
    check(nvs_mock::open_handles() == 0, "set failure closes handle");

    nvs_mock::fail_next_commit(ESP_FAIL);
    check(!SaveLocalAIServiceSettings(LocalAIServiceSettings{"new"}), "report NVS commit failure");
    expect_value(original, "commit failure preserves previous value");
    check(nvs_mock::open_handles() == 0, "commit failure closes handle");

    std::cout << (failures == 0 ? "All NVS settings tests passed.\n" : "NVS settings tests failed.\n");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

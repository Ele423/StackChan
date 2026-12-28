#include "workers.h"
#include "ai_service/ai_service_credentials.h"
#include "ai_service/ai_service_settings.h"
#include "ai_service/ai_service_model_discovery.h"

#include <algorithm>
#include <string>

using namespace setup_workers;

namespace {
lv_obj_t* make_label(lv_obj_t* parent, const char* text, int x, int y) {
    auto* obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_text_color(obj, lv_color_hex(0x26206A), 0);
    return obj;
}
lv_obj_t* make_button(lv_obj_t* parent, const char* text, int x, int y, AIServiceSettingsWorker* worker) {
    auto* obj = lv_button_create(parent);
    lv_obj_set_size(obj, 292, 30);
    lv_obj_set_pos(obj, x, y);
    auto* caption = lv_label_create(obj);
    lv_label_set_text(caption, text);
    lv_obj_center(caption);
    lv_obj_add_event_cb(obj, AIServiceSettingsWorker::onEvent, LV_EVENT_CLICKED, worker);
    return obj;
}
lv_obj_t* make_textarea(lv_obj_t* parent, const char* text, const char* placeholder, int x, int y,
                        int max_length, AIServiceSettingsWorker* worker, bool password = false) {
    auto* obj = lv_textarea_create(parent);
    lv_obj_set_size(obj, 292, 34);
    lv_obj_set_pos(obj, x, y);
    lv_textarea_set_one_line(obj, true);
    lv_textarea_set_max_length(obj, max_length);
    lv_textarea_set_placeholder_text(obj, placeholder);
    lv_textarea_set_text(obj, text);
    if (password) lv_textarea_set_password_mode(obj, true);
    lv_obj_add_event_cb(obj, AIServiceSettingsWorker::onEvent, LV_EVENT_FOCUSED, worker);
    lv_obj_add_event_cb(obj, AIServiceSettingsWorker::onEvent, LV_EVENT_CLICKED, worker);
    return obj;
}
const char* provider_name(qubito::ai::AIProvider provider) {
    using qubito::ai::AIProvider;
    switch (provider) {
        case AIProvider::OpenAI: return "OpenAI";
        case AIProvider::GoogleGemini: return "Google Gemini";
        case AIProvider::AnthropicClaude: return "Anthropic Claude";
        case AIProvider::Custom: return "Other / Custom";
    }
    return "OpenAI";
}
const char* mode_name(qubito::ai::ModelSelectionMode mode) {
    return mode == qubito::ai::ModelSelectionMode::DeviceSelected
        ? "Device Selects Model" : "Gateway Manages Model";
}
}

AIServiceSettingsWorker::AIServiceSettingsWorker() {
    _panel = lv_obj_create(lv_screen_active());
    lv_obj_set_size(_panel, 320, 240);
    lv_obj_center(_panel);
    lv_obj_set_style_radius(_panel, 0, 0);
    lv_obj_set_style_border_width(_panel, 0, 0);
    lv_obj_set_style_pad_all(_panel, 8, 0);
    lv_obj_set_style_bg_color(_panel, lv_color_hex(0xEDF4FF), 0);
    lv_obj_add_flag(_panel, LV_OBJ_FLAG_SCROLLABLE);
    load();
    render();
}

AIServiceSettingsWorker::~AIServiceSettingsWorker() {
    if (_panel) lv_obj_delete(_panel);
}

void AIServiceSettingsWorker::load() {
    _loaded = qubito::ai::LoadQubitoAIConfig(_config);
    if (!_loaded) _config = qubito::ai::QubitoAIConfig{};
    _has_device_credentials = qubito::ai::HasDeviceIssuerCredentials();
    _config.direct_cloud.credential_configured = _has_device_credentials;
    refreshMockModels();
}

void AIServiceSettingsWorker::refreshMockModels() {
    _models = qubito::ai::GetMockGatewayModels();
    _mock_models_loaded = true;
}

void AIServiceSettingsWorker::render() {
    lv_obj_clean(_panel);
    _keyboard = nullptr;
    _active_textarea = nullptr;
    _status = nullptr;
    _service_xiaozhi = _service_direct = _service_gateway = nullptr;
    _provider_button = _mode_button = _model_button = _refresh_button = nullptr;
    _direct_model = _custom_model = _endpoint = _device_token = _gateway_url = nullptr;
    _direct_voice = _gateway_voice = nullptr;
    _save = _back = nullptr;

    int y = 4;
    make_label(_panel, "AI Service", 4, y);
    y += 30;
    if (_page == Page::Main) {
        _service_xiaozhi = make_button(_panel, "XiaoZhi  (existing service)", 4, y, this); y += 38;
        _service_direct = make_button(_panel, "Direct Cloud AI", 4, y, this); y += 38;
        _service_gateway = make_button(_panel, "Local AI Gateway", 4, y, this); y += 38;
        make_label(_panel, "Choose how this device connects to AI.", 4, y);
    } else if (_page == Page::DirectCloud) {
        make_label(_panel, "Direct Cloud AI", 4, y); y += 24;
        _provider_button = make_button(_panel, provider_name(_config.direct_cloud.provider), 4, y, this); y += 36;
        make_label(_panel, "AI Model ID", 4, y); y += 18;
        const char* model_hint =
            _config.direct_cloud.provider == qubito::ai::AIProvider::GoogleGemini
                ? "Managed by issuer (gemini-live-1)"
                : "Provider model ID";
        _direct_model = make_textarea(_panel, _config.direct_cloud.model_id.c_str(), model_hint, 4, y, 96, this); y += 40;
        make_label(_panel, "Custom Model ID (optional)", 4, y); y += 18;
        _custom_model = make_textarea(_panel, _config.direct_cloud.custom_model_id.c_str(), "Custom model ID", 4, y, 96, this); y += 40;
        make_label(_panel, "Token Issuer URL (HTTPS preferred)", 4, y); y += 18;
        _endpoint = make_textarea(_panel, _config.direct_cloud.endpoint.c_str(), "https://issuer-host", 4, y, 192, this); y += 40;
        if (qubito::ai::IsInsecureHttpIssuerUrl(_config.direct_cloud.endpoint)) {
            make_label(_panel, "Warning: insecure LAN HTTP issuer", 4, y); y += 20;
        }
        make_label(_panel, "Device Auth Token (not API key)", 4, y); y += 18;
        const char* tok_hint = _has_device_credentials ? "Saved (leave blank to keep)" : "Enter device bearer token";
        _device_token = make_textarea(_panel, "", tok_hint, 4, y, 256, this, true); y += 40;
        make_label(_panel, "Voice ID", 4, y); y += 18;
        _direct_voice = make_textarea(_panel, _config.direct_cloud.voice_id.c_str(), "Optional voice ID", 4, y, 64, this);
    } else {
        make_label(_panel, "Local AI Gateway", 4, y); y += 24;
        make_label(_panel, "Gateway Address", 4, y); y += 18;
        _gateway_url = make_textarea(_panel, _config.gateway.gateway_url.c_str(), "http://qubito.local:PORT", 4, y, 192, this); y += 40;
        make_label(_panel, "Connection Status: Not connected (B2 UI only)", 4, y); y += 26;
        make_label(_panel, "Model Selection Mode", 4, y); y += 18;
        _mode_button = make_button(_panel, mode_name(_config.gateway.selection_mode), 4, y, this); y += 36;
        if (_config.gateway.selection_mode == qubito::ai::ModelSelectionMode::DeviceSelected) {
            std::string model_label = "AI Model: ";
            auto selected = std::find_if(_models.begin(), _models.end(), [&](const auto& item) {
                return item.id == _config.gateway.selected_model_id;
            });
            if (selected == _models.end()) {
                if (_models.empty()) model_label += "No sample models";
                else model_label += _models.front().display_name + " (" + _models.front().execution_location + ")";
            } else {
                model_label += selected->display_name + " (" + selected->execution_location + ")";
            }
            _model_button = make_button(_panel, model_label.c_str(), 4, y, this); y += 36;
            _refresh_button = make_button(_panel, "Refresh Models (sample data)", 4, y, this); y += 36;
        }
        make_label(_panel, "Voice ID (if Gateway supports it)", 4, y); y += 18;
        _gateway_voice = make_textarea(_panel, _config.gateway.voice_id.c_str(), "Optional voice ID", 4, y, 64, this);
    }

    y += 44;
    _status = make_label(_panel, _loaded ? "Settings loaded" : "Storage unavailable", 4, y);
    y += 24;
    _save = make_button(_panel, "Save", 4, y, this);
    _back = make_button(_panel, "Back", 4, y + 34, this);

    _keyboard = lv_keyboard_create(_panel);
    lv_obj_set_size(_keyboard, 320, 112);
    lv_obj_align(_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_keyboard, onEvent, LV_EVENT_READY, this);
    lv_obj_add_event_cb(_keyboard, onEvent, LV_EVENT_CANCEL, this);
}

void AIServiceSettingsWorker::save() {
    if (!_loaded) {
        lv_label_set_text(_status, "Storage unavailable; settings not saved");
        return;
    }
    if (_direct_model) _config.direct_cloud.model_id = lv_textarea_get_text(_direct_model);
    if (_custom_model) _config.direct_cloud.custom_model_id = lv_textarea_get_text(_custom_model);
    if (_endpoint) _config.direct_cloud.endpoint = lv_textarea_get_text(_endpoint);
    if (_gateway_url) _config.gateway.gateway_url = lv_textarea_get_text(_gateway_url);
    if (_direct_voice) _config.direct_cloud.voice_id = lv_textarea_get_text(_direct_voice);
    if (_gateway_voice) _config.gateway.voice_id = lv_textarea_get_text(_gateway_voice);

    if (_device_token) {
        const std::string entered_token = lv_textarea_get_text(_device_token);
        if (!entered_token.empty()) {
            qubito::ai::DeviceIssuerCredentials creds;
            creds.issuer_url = _config.direct_cloud.endpoint;
            creds.device_token = entered_token;
            if (!qubito::ai::SaveDeviceIssuerCredentials(creds)) {
                lv_label_set_text(_status, "Invalid URL (HTTPS or LAN IP) or token");
                return;
            }
            lv_textarea_set_text(_device_token, "");
        } else if (_has_device_credentials && !_config.direct_cloud.endpoint.empty()) {
            qubito::ai::DeviceIssuerCredentials existing;
            if (qubito::ai::LoadDeviceIssuerCredentials(existing) && !existing.device_token.empty() &&
                existing.issuer_url != qubito::ai::NormalizeIssuerUrl(_config.direct_cloud.endpoint)) {
                existing.issuer_url = _config.direct_cloud.endpoint;
                if (!qubito::ai::SaveDeviceIssuerCredentials(existing)) {
                    lv_label_set_text(_status, "Invalid URL (use HTTPS or private LAN IP)");
                    return;
                }
            }
        }
        _has_device_credentials = qubito::ai::HasDeviceIssuerCredentials();
        _config.direct_cloud.credential_configured = _has_device_credentials;
    }

    if (qubito::ai::SaveQubitoAIConfig(_config)) {
        if (_page == Page::DirectCloud &&
            qubito::ai::IsInsecureHttpIssuerUrl(_config.direct_cloud.endpoint)) {
            lv_label_set_text(_status, "Saved (Warning: insecure LAN HTTP issuer)");
        } else {
            lv_label_set_text(_status, "Saved locally");
        }
    } else {
        lv_label_set_text(_status, "Save failed; check field lengths and retry");
    }
}

void AIServiceSettingsWorker::showKeyboard(lv_obj_t* textarea) {
    _active_textarea = textarea;
    lv_keyboard_set_textarea(_keyboard, textarea);
    lv_obj_remove_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_keyboard);
}

void AIServiceSettingsWorker::hideKeyboard() {
    if (_keyboard) lv_obj_add_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
    _active_textarea = nullptr;
}

void AIServiceSettingsWorker::cycleProvider() {
    using qubito::ai::AIProvider;
    auto value = static_cast<unsigned>(_config.direct_cloud.provider);
    _config.direct_cloud.provider = static_cast<AIProvider>((value + 1) % 4);
}

void AIServiceSettingsWorker::cycleSelectionMode() {
    using qubito::ai::ModelSelectionMode;
    _config.gateway.selection_mode =
        _config.gateway.selection_mode == ModelSelectionMode::GatewayManaged
            ? ModelSelectionMode::DeviceSelected : ModelSelectionMode::GatewayManaged;
}

void AIServiceSettingsWorker::cycleModel() {
    if (_models.empty()) return;
    auto it = std::find_if(_models.begin(), _models.end(), [&](const auto& m) {
        return m.id == _config.gateway.selected_model_id;
    });
    if (it == _models.end() || ++it == _models.end()) it = _models.begin();
    _config.gateway.selected_model_id = it->id;
}

void AIServiceSettingsWorker::onEvent(lv_event_t* event) {
    auto* self = static_cast<AIServiceSettingsWorker*>(lv_event_get_user_data(event));
    auto* target = static_cast<lv_obj_t*>(lv_event_get_target(event));
    const auto code = lv_event_get_code(event);

    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        self->hideKeyboard();
        return;
    }
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED) {
        if (target == self->_direct_model || target == self->_custom_model ||
            target == self->_endpoint || target == self->_device_token ||
            target == self->_gateway_url || target == self->_direct_voice ||
            target == self->_gateway_voice) {
            self->showKeyboard(target);
            return;
        }
    }
    if (code != LV_EVENT_CLICKED) return;

    if (target == self->_service_xiaozhi) {
        self->_config.active_service = qubito::ai::AIServiceType::XiaoZhi;
        self->_page = Page::Main;
    } else if (target == self->_service_direct) {
        self->_config.active_service = qubito::ai::AIServiceType::DirectCloudAI;
        self->_page = Page::DirectCloud;
    } else if (target == self->_service_gateway) {
        self->_config.active_service = qubito::ai::AIServiceType::LocalAIGateway;
        self->_page = Page::LocalGateway;
    } else if (target == self->_provider_button) {
        self->cycleProvider();
    } else if (target == self->_mode_button) {
        self->cycleSelectionMode();
    } else if (target == self->_model_button) {
        self->cycleModel();
    } else if (target == self->_refresh_button) {
        self->refreshMockModels();
    } else if (target == self->_save) {
        self->save();
        return;
    } else if (target == self->_back) {
        if (self->_page == Page::Main) self->_is_done = true;
        else self->_page = Page::Main;
    } else {
        return;
    }
    self->hideKeyboard();
    self->render();
}

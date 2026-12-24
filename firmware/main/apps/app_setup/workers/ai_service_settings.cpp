#include "workers.h"
#include "ai_service/ai_service_settings.h"
#include <esp_ota_ops.h>

using namespace setup_workers;

namespace {
lv_obj_t* label(lv_obj_t* parent, const char* text) {
    auto* obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_style_text_color(obj, lv_color_hex(0x26206A), 0);
    return obj;
}
lv_obj_t* button(lv_obj_t* parent, const char* text) {
    auto* obj = lv_button_create(parent);
    lv_obj_set_size(obj, 100, 36);
    auto* caption = lv_label_create(obj);
    lv_label_set_text(caption, text);
    lv_obj_center(caption);
    return obj;
}
}

AIServiceSettingsWorker::AIServiceSettingsWorker() {
    _panel = lv_obj_create(lv_screen_active());
    lv_obj_set_size(_panel, 320, 240);
    lv_obj_center(_panel);
    lv_obj_set_style_radius(_panel, 0, 0);
    lv_obj_set_style_border_width(_panel, 0, 0);
    lv_obj_set_style_pad_all(_panel, 0, 0);
    lv_obj_set_style_bg_color(_panel, lv_color_hex(0xEDF4FF), 0);
    lv_obj_remove_flag(_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(label(_panel, "AI Service settings"), 12, 8);
    lv_obj_set_pos(label(_panel, "XiaoZhi: unchanged (StackChan World)"), 12, 34);
    lv_obj_set_pos(label(_panel, "Direct AI model ID (stored only)"), 12, 62);
    _model = lv_textarea_create(_panel);
    lv_obj_set_size(_model, 292, 40);
    lv_obj_set_pos(_model, 12, 86);
    lv_textarea_set_one_line(_model, true);
    lv_textarea_set_max_length(_model, 96);
    lv_textarea_set_placeholder_text(_model, "Model ID");
    _status = label(_panel, "");
    lv_obj_set_pos(_status, 12, 132);
    _save = button(_panel, "Save");
    lv_obj_set_pos(_save, 48, 190);
    lv_obj_add_event_cb(_save, onEvent, LV_EVENT_CLICKED, this);
    _back = button(_panel, "Back");
    lv_obj_set_pos(_back, 170, 190);
    lv_obj_add_event_cb(_back, onEvent, LV_EVENT_CLICKED, this);
    _keyboard = lv_keyboard_create(_panel);
    lv_obj_set_size(_keyboard, 320, 112);
    lv_obj_align(_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(_keyboard, _model);
    lv_obj_add_event_cb(_keyboard, onEvent, LV_EVENT_READY, this);
    lv_obj_add_event_cb(_keyboard, onEvent, LV_EVENT_CANCEL, this);
    lv_obj_add_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_model, onEvent, LV_EVENT_FOCUSED, this);
    lv_obj_add_event_cb(_model, onEvent, LV_EVENT_CLICKED, this);
    load();
}
AIServiceSettingsWorker::~AIServiceSettingsWorker() {
    if (_panel) lv_obj_delete(_panel);
}
void AIServiceSettingsWorker::load() {
    qubito::ai::LocalAIServiceSettings settings;
    _loaded = qubito::ai::LoadLocalAIServiceSettings(settings);
    lv_textarea_set_text(_model, _loaded ? settings.direct_model.c_str() : "");
    if (_loaded) {
        lv_label_set_text(_status, "XiaoZhi remains unchanged");
    } else {
        lv_obj_add_state(_model, LV_STATE_DISABLED);
        lv_obj_add_state(_save, LV_STATE_DISABLED);
        lv_label_set_text(_status, "Storage error. Reopen to retry.");
    }
}
void AIServiceSettingsWorker::save() {
    if (!_loaded) return;
    qubito::ai::LocalAIServiceSettings settings;
    settings.direct_model = lv_textarea_get_text(_model);
    if (qubito::ai::SaveLocalAIServiceSettings(settings)) {
        lv_label_set_text(_status, "Saved locally");
    } else {
        // Keep the entered value editable so a transient storage failure can
        // be retried without leaving the page or losing the user's input.
        lv_label_set_text(_status, "Not saved. Check ASCII/96 chars; retry.");
    }
}
void AIServiceSettingsWorker::showKeyboard(bool show) {
    if (show) {
        lv_obj_remove_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(_keyboard);
    } else {
        lv_obj_add_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_state(_model, LV_STATE_FOCUSED);
    }
}
void AIServiceSettingsWorker::onEvent(lv_event_t* event) {
    auto* self = static_cast<AIServiceSettingsWorker*>(lv_event_get_user_data(event));
    auto* target = static_cast<lv_obj_t*>(lv_event_get_target(event));
    auto code = lv_event_get_code(event);
    if (target == self->_model && (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED))
        self->showKeyboard(true);
    else if (target == self->_keyboard && (code == LV_EVENT_READY || code == LV_EVENT_CANCEL))
        self->showKeyboard(false);
    else if (target == self->_save && code == LV_EVENT_CLICKED) self->save();
    else if (target == self->_back && code == LV_EVENT_CLICKED) self->_is_done = true;
}


OtaAcceptWorker::OtaAcceptWorker() {
    _panel = lv_obj_create(lv_screen_active());
    lv_obj_set_size(_panel, 320, 240);
    lv_obj_center(_panel);
    lv_obj_set_style_radius(_panel, 0, 0);
    lv_obj_set_style_border_width(_panel, 0, 0);
    lv_obj_set_style_pad_all(_panel, 0, 0);
    lv_obj_set_style_bg_color(_panel, lv_color_hex(0xEDF4FF), 0);
    lv_obj_remove_flag(_panel, LV_OBJ_FLAG_SCROLLABLE);

    auto* title = lv_label_create(_panel);
    lv_label_set_text(title, "Firmware validation");
    lv_obj_set_style_text_color(title, lv_color_hex(0x26206A), 0);
    lv_obj_set_pos(title, 12, 12);

    _status = lv_label_create(_panel);
    lv_obj_set_width(_status, 296);
    lv_obj_set_style_text_color(_status, lv_color_hex(0x26206A), 0);
    lv_obj_set_pos(_status, 12, 52);

    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (running == nullptr ||
        esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) {
        lv_label_set_text(_status, "No firmware is awaiting validation.");
    } else {
        lv_label_set_text(_status,
            "Test the device first. Accept only after all checks pass. "
            "Otherwise reboot to let rollback restore the previous image.");
    }

    _accept = lv_button_create(_panel);
    lv_obj_set_size(_accept, 136, 44);
    lv_obj_set_pos(_accept, 164, 176);
    auto* accept_text = lv_label_create(_accept);
    lv_label_set_text(accept_text, "Accept build");
    lv_obj_center(accept_text);
    lv_obj_add_event_cb(_accept, onEvent, LV_EVENT_CLICKED, this);

    _cancel = lv_button_create(_panel);
    lv_obj_set_size(_cancel, 112, 44);
    lv_obj_set_pos(_cancel, 28, 176);
    auto* cancel_text = lv_label_create(_cancel);
    lv_label_set_text(cancel_text, "Back");
    lv_obj_center(cancel_text);
    lv_obj_add_event_cb(_cancel, onEvent, LV_EVENT_CLICKED, this);

    if (running == nullptr || state != ESP_OTA_IMG_PENDING_VERIFY) {
        lv_obj_add_state(_accept, LV_STATE_DISABLED);
    }
}

OtaAcceptWorker::~OtaAcceptWorker() {
    if (_panel) lv_obj_delete(_panel);
}

void OtaAcceptWorker::onEvent(lv_event_t* event) {
    auto* self = static_cast<OtaAcceptWorker*>(lv_event_get_user_data(event));
    auto* target = static_cast<lv_obj_t*>(lv_event_get_target(event));
    if (target == self->_accept) self->_accept_clicked = true;
    else if (target == self->_cancel) self->_cancel_clicked = true;
}

void OtaAcceptWorker::update() {
    if (_cancel_clicked) {
        _is_done = true;
        return;
    }
    if (!_accept_clicked) return;
    _accept_clicked = false;

    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (running == nullptr ||
        esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) {
        lv_label_set_text(_status, "No pending test image. Nothing changed.");
        lv_obj_add_state(_accept, LV_STATE_DISABLED);
        return;
    }

    esp_err_t result = esp_ota_mark_app_valid_cancel_rollback();
    if (result == ESP_OK) {
        lv_label_set_text(_status, "Firmware accepted. Rollback protection cleared.");
        _is_done = true;
    } else {
        lv_label_set_text(_status, "Acceptance failed. Image remains unconfirmed; retry or reboot.");
    }
}

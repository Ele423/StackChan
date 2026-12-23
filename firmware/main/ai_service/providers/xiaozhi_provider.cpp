#include "xiaozhi_provider.h"

#include <application.h>
#include <protocols/protocol.h>

#include <utility>

namespace qubito::ai {

XiaoZhiProvider::~XiaoZhiProvider() {
    if (app_ != nullptr && listener_id_ >= 0) {
        app_->RemoveDeviceStateChangeListener(listener_id_);
    }
}

AIServiceResult XiaoZhiProvider::initialize(
    const AIServiceConfig& config,
    EventCallback callback) {
    if (initialized_) {
        return AIServiceResult::InvalidState;
    }
    if (config.provider != AIServiceProvider::XiaoZhi) {
        return AIServiceResult::InvalidArgument;
    }

    app_ = &Application::GetInstance();
    callback_ = std::move(callback);

    listener_id_ = app_->AddDeviceStateChangeListener(
        [this](DeviceState, DeviceState new_state) {
            if (!callback_) {
                return;
            }

            // DeviceStateMachine invokes listeners in the transition caller's
            // context. Defer user callbacks to XiaoZhi's main event loop.
            auto callback = callback_;
            const auto mapped_state = mapState(static_cast<int>(new_state));
            app_->Schedule([callback = std::move(callback), mapped_state]() {
                AIServiceEvent event;
                event.type = AIServiceEventType::StateChanged;
                event.state = mapped_state;
                callback(event);
            });
        });

    initialized_ = true;
    emitCurrentState();
    return AIServiceResult::Ok;
}

AIServiceResult XiaoZhiProvider::connect() {
    if (!initialized_) {
        return AIServiceResult::NotInitialized;
    }

    // XiaoZhi owns Wi-Fi, protocol, and audio-channel connection lifecycle.
    // This adapter attaches to that lifecycle; it must not start a second one.
    return AIServiceResult::Ok;
}

AIServiceResult XiaoZhiProvider::disconnect() {
    return initialized_ ? AIServiceResult::Unsupported
                        : AIServiceResult::NotInitialized;
}

AIServiceResult XiaoZhiProvider::startListening() {
    if (!initialized_) {
        return AIServiceResult::NotInitialized;
    }

    // StartListening is event-based and intentionally accepts the Idle state.
    app_->StartListening();
    return AIServiceResult::Ok;
}

AIServiceResult XiaoZhiProvider::stopListening() {
    if (!initialized_) {
        return AIServiceResult::NotInitialized;
    }

    app_->StopListening();
    return AIServiceResult::Ok;
}

AIServiceResult XiaoZhiProvider::sendAudio(const AudioFrame&) {
    return initialized_ ? AIServiceResult::Unsupported
                        : AIServiceResult::NotInitialized;
}

AIServiceResult XiaoZhiProvider::sendText(const std::string&) {
    return initialized_ ? AIServiceResult::Unsupported
                        : AIServiceResult::NotInitialized;
}

AIServiceResult XiaoZhiProvider::abortConversation() {
    if (!initialized_) {
        return AIServiceResult::NotInitialized;
    }

    const auto current_state = state();
    if (current_state != AIServiceState::Speaking) {
        return AIServiceResult::InvalidState;
    }

    app_->AbortSpeaking(kAbortReasonNone);
    return AIServiceResult::Ok;
}

AIServiceState XiaoZhiProvider::state() const {
    return initialized_
               ? mapState(static_cast<int>(app_->GetDeviceState()))
               : AIServiceState::Uninitialized;
}

AIServiceCapabilities XiaoZhiProvider::capabilities() const {
    // These flags describe capabilities exposed through the AIService API.
    // XiaoZhi internally owns microphone capture and speaker playback, but
    // this adapter does not expose raw AudioFrame input or output events.
    return AIServiceCapabilities{false, false, false, false, true};
}

AIServiceState XiaoZhiProvider::mapState(int device_state) {
    switch (device_state) {
        case kDeviceStateUnknown:
            return AIServiceState::Uninitialized;
        case kDeviceStateWifiConfiguring:
            return AIServiceState::Disconnected;
        case kDeviceStateStarting:
        case kDeviceStateConnecting:
        case kDeviceStateActivating:
            return AIServiceState::Connecting;
        case kDeviceStateIdle:
        case kDeviceStateNotifying:
        case kDeviceStateUpgrading:
        case kDeviceStateAudioTesting:
            return AIServiceState::Connected;
        case kDeviceStateListening:
            return AIServiceState::Listening;
        case kDeviceStateSpeaking:
            return AIServiceState::Speaking;
        case kDeviceStateFatalError:
            return AIServiceState::Error;
        default:
            return AIServiceState::Error;
    }
}

void XiaoZhiProvider::emitCurrentState() {
    if (!callback_) {
        return;
    }

    AIServiceEvent event;
    event.type = AIServiceEventType::StateChanged;
    event.state = state();
    callback_(event);
}

}  // namespace qubito::ai

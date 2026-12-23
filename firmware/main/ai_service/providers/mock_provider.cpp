#include "mock_provider.h"

#include <utility>

namespace qubito::ai {

MockAIServiceBase::MockAIServiceBase(
    AIServiceProvider provider,
    AIServiceCapabilities capabilities)
    : provider_(provider), capabilities_(capabilities) {}

AIServiceResult MockAIServiceBase::initialize(
    const AIServiceConfig& config,
    EventCallback callback) {
    if (config.provider != provider_) {
        return AIServiceResult::InvalidArgument;
    }

    callback_ = std::move(callback);
    setState(AIServiceState::Disconnected);
    return AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::connect() {
    if (state_ == AIServiceState::Uninitialized) {
        return AIServiceResult::NotInitialized;
    }
    if (state_ != AIServiceState::Disconnected) {
        return AIServiceResult::InvalidState;
    }

    setState(AIServiceState::Connecting);
    setState(AIServiceState::Connected);
    return AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::disconnect() {
    if (state_ == AIServiceState::Uninitialized) {
        return AIServiceResult::NotInitialized;
    }
    if (state_ == AIServiceState::Disconnected) {
        return AIServiceResult::Ok;
    }

    setState(AIServiceState::Disconnected);
    return AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::startListening() {
    if (state_ == AIServiceState::Uninitialized) {
        return AIServiceResult::NotInitialized;
    }
    if (state_ != AIServiceState::Connected) {
        return AIServiceResult::InvalidState;
    }

    setState(AIServiceState::Listening);
    return AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::stopListening() {
    if (state_ != AIServiceState::Listening) {
        return state_ == AIServiceState::Uninitialized
                   ? AIServiceResult::NotInitialized
                   : AIServiceResult::InvalidState;
    }

    setState(AIServiceState::Connected);
    return AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::sendAudio(const AudioFrame& frame) {
    if (state_ != AIServiceState::Listening) {
        return state_ == AIServiceState::Uninitialized
                   ? AIServiceResult::NotInitialized
                   : AIServiceResult::InvalidState;
    }
    if (!capabilities_.audio_input) {
        return AIServiceResult::Unsupported;
    }
    if (frame.data.empty() || frame.sample_rate_hz == 0 || frame.channels == 0) {
        return AIServiceResult::InvalidArgument;
    }

    // Real provider adapters own codec, sample-rate, and channel conversion.
    return AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::sendText(const std::string& text) {
    if (state_ != AIServiceState::Connected &&
        state_ != AIServiceState::Listening) {
        return state_ == AIServiceState::Uninitialized
                   ? AIServiceResult::NotInitialized
                   : AIServiceResult::InvalidState;
    }
    if (!capabilities_.text_input) {
        return AIServiceResult::Unsupported;
    }
    return text.empty() ? AIServiceResult::InvalidArgument : AIServiceResult::Ok;
}

AIServiceResult MockAIServiceBase::abortConversation() {
    if (state_ != AIServiceState::Connected &&
        state_ != AIServiceState::Listening &&
        state_ != AIServiceState::Speaking) {
        return state_ == AIServiceState::Uninitialized
                   ? AIServiceResult::NotInitialized
                   : AIServiceResult::InvalidState;
    }
    if (!capabilities_.interruption) {
        return AIServiceResult::Unsupported;
    }

    setState(AIServiceState::Connected);
    return AIServiceResult::Ok;
}

AIServiceState MockAIServiceBase::state() const {
    return state_;
}

AIServiceCapabilities MockAIServiceBase::capabilities() const {
    return capabilities_;
}

void MockAIServiceBase::setState(AIServiceState next_state) {
    state_ = next_state;
    AIServiceEvent event;
    event.type = AIServiceEventType::StateChanged;
    event.state = state_;
    emit(std::move(event));
}

void MockAIServiceBase::emit(AIServiceEvent event) {
    if (callback_) {
        callback_(event);
    }
}

MockProviderA::MockProviderA()
    : MockAIServiceBase(AIServiceProvider::MockA,
                        AIServiceCapabilities{true, true, true, true, true}) {}

MockProviderB::MockProviderB()
    : MockAIServiceBase(AIServiceProvider::MockB,
                        AIServiceCapabilities{true, true, true, true, false}) {}

}  // namespace qubito::ai

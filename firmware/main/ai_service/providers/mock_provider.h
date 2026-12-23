#pragma once

#include "../ai_service.h"

namespace qubito::ai {

class MockAIServiceBase : public AIService {
public:
    MockAIServiceBase(AIServiceProvider provider,
                      AIServiceCapabilities capabilities);

    AIServiceResult initialize(const AIServiceConfig& config,
                               EventCallback callback) override;
    AIServiceResult connect() override;
    AIServiceResult disconnect() override;
    AIServiceResult startListening() override;
    AIServiceResult stopListening() override;
    AIServiceResult sendAudio(const AudioFrame& frame) override;
    AIServiceResult sendText(const std::string& text) override;
    AIServiceResult abortConversation() override;

    AIServiceState state() const override;
    AIServiceCapabilities capabilities() const override;

private:
    void setState(AIServiceState next_state);
    void emit(AIServiceEvent event);

    AIServiceProvider provider_;
    AIServiceCapabilities capabilities_;
    AIServiceState state_ = AIServiceState::Uninitialized;
    EventCallback callback_;
};

class MockProviderA final : public MockAIServiceBase {
public:
    MockProviderA();
};

class MockProviderB final : public MockAIServiceBase {
public:
    MockProviderB();
};

}  // namespace qubito::ai

#pragma once

#include "../ai_service.h"

class Application;

namespace qubito::ai {

class XiaoZhiProvider final : public AIService {
public:
    ~XiaoZhiProvider() override;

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
    static AIServiceState mapState(int device_state);
    void emitCurrentState();

    Application* app_ = nullptr;
    int listener_id_ = -1;
    EventCallback callback_;
    bool initialized_ = false;
};

}  // namespace qubito::ai

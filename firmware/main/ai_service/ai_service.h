#pragma once

#include "ai_service_types.h"

#include <functional>

namespace qubito::ai {

class AIService {
public:
    using EventCallback = std::function<void(const AIServiceEvent&)>;

    virtual ~AIService() = default;

    virtual AIServiceResult initialize(const AIServiceConfig& config,
                                       EventCallback callback) = 0;
    virtual AIServiceResult connect() = 0;
    virtual AIServiceResult disconnect() = 0;
    virtual AIServiceResult startListening() = 0;
    virtual AIServiceResult stopListening() = 0;
    virtual AIServiceResult sendAudio(const AudioFrame& frame) = 0;
    virtual AIServiceResult sendText(const std::string& text) = 0;
    virtual AIServiceResult abortConversation() = 0;

    virtual AIServiceState state() const = 0;
    virtual AIServiceCapabilities capabilities() const = 0;
};

}  // namespace qubito::ai

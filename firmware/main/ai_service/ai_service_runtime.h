#pragma once

#include "ai_service.h"
#include "ai_service_settings.h"

namespace qubito::ai {

// Resolve the saved service before starting any audio-owning application.
AIServiceResult CheckConfiguredAIService(const QubitoAIConfig& config);
AIServiceResult StartConfiguredAIService(const QubitoAIConfig& config,
                                        AIService::EventCallback callback = {});
AIService* GetActiveAIService();

}  // namespace qubito::ai

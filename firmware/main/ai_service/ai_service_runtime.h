#pragma once

#include "ai_service.h"

namespace qubito::ai {

AIServiceResult StartConfiguredAIService(AIService::EventCallback callback = {});
AIService* GetActiveAIService();

}  // namespace qubito::ai

#pragma once

#include "ai_service.h"

#include <memory>

namespace qubito::ai {

std::unique_ptr<AIService> CreateAIService(AIServiceProvider provider);
AIServiceProvider GetConfiguredAIServiceProvider();
std::unique_ptr<AIService> CreateConfiguredAIService();

}  // namespace qubito::ai

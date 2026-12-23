#include "ai_service_factory.h"

#include "providers/mock_provider.h"

namespace qubito::ai {

std::unique_ptr<AIService> CreateAIService(AIServiceProvider provider) {
    switch (provider) {
        case AIServiceProvider::MockA:
            return std::make_unique<MockProviderA>();
        case AIServiceProvider::MockB:
            return std::make_unique<MockProviderB>();
    }
    return nullptr;
}

AIServiceProvider GetConfiguredAIServiceProvider() {
#if defined(CONFIG_QUBITO_AI_SERVICE_PROVIDER_MOCK_B) && CONFIG_QUBITO_AI_SERVICE_PROVIDER_MOCK_B
    return AIServiceProvider::MockB;
#else
    return AIServiceProvider::MockA;
#endif
}

std::unique_ptr<AIService> CreateConfiguredAIService() {
    return CreateAIService(GetConfiguredAIServiceProvider());
}

}  // namespace qubito::ai

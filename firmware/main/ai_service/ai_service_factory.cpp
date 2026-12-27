#include "ai_service_factory.h"

#include "providers/mock_provider.h"

#ifdef ESP_PLATFORM
#include "providers/gemini_live_provider.h"
#include "providers/xiaozhi_provider.h"
#endif

namespace qubito::ai {

std::unique_ptr<AIService> CreateAIService(AIServiceProvider provider) {
    switch (provider) {
        case AIServiceProvider::MockA:
            return std::make_unique<MockProviderA>();
        case AIServiceProvider::MockB:
            return std::make_unique<MockProviderB>();
        case AIServiceProvider::XiaoZhi:
#ifdef ESP_PLATFORM
            return std::make_unique<XiaoZhiProvider>();
#else
            return nullptr;
#endif
        case AIServiceProvider::GeminiLive:
#ifdef ESP_PLATFORM
            return std::make_unique<GeminiLiveProvider>();
#else
            return nullptr;
#endif
    }
    return nullptr;
}

AIServiceProvider GetConfiguredAIServiceProvider() {
#if defined(ESP_PLATFORM) && defined(CONFIG_QUBITO_AI_SERVICE_PROVIDER_XIAOZHI) && CONFIG_QUBITO_AI_SERVICE_PROVIDER_XIAOZHI
    return AIServiceProvider::XiaoZhi;
#elif defined(CONFIG_QUBITO_AI_SERVICE_PROVIDER_MOCK_B) && CONFIG_QUBITO_AI_SERVICE_PROVIDER_MOCK_B
    return AIServiceProvider::MockB;
#else
    return AIServiceProvider::MockA;
#endif
}

std::unique_ptr<AIService> CreateConfiguredAIService() {
    return CreateAIService(GetConfiguredAIServiceProvider());
}

}  // namespace qubito::ai

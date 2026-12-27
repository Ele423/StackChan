#include "ai_service_runtime.h"

#include "ai_service_factory.h"
#include "ai_service_settings.h"

#include <memory>
#include <utility>

namespace qubito::ai {
namespace {
std::unique_ptr<AIService>* active_service_slot = nullptr;

std::unique_ptr<AIService>& active_service() {
    // First called after Application::GetInstance() during startup, so this
    // service is destroyed before the Application singleton at shutdown.
    static std::unique_ptr<AIService> service;
    active_service_slot = &service;
    return service;
}
}

AIServiceResult StartConfiguredAIService(AIService::EventCallback callback) {
    auto& service = active_service();
    if (service) {
        return AIServiceResult::InvalidState;
    }

    QubitoAIConfig selected;
    if (!LoadQubitoAIConfig(selected)) {
        return AIServiceResult::InvalidState;
    }

    AIServiceConfig config;
    if (selected.active_service == AIServiceType::XiaoZhi) {
        config.provider = AIServiceProvider::XiaoZhi;
    } else if (selected.active_service == AIServiceType::DirectCloudAI &&
               selected.direct_cloud.provider == AIProvider::GoogleGemini) {
        config.provider = AIServiceProvider::GeminiLive;
        config.endpoint = selected.direct_cloud.endpoint;
        config.model = !selected.direct_cloud.custom_model_id.empty()
                           ? selected.direct_cloud.custom_model_id
                           : selected.direct_cloud.model_id;
        config.voice_id = selected.direct_cloud.voice_id;
    } else {
        // Other Direct Cloud AI providers (C2/C3) and Local AI Gateway (Phase D)
        // remain intentionally fail-closed until their adapters are integrated.
        return AIServiceResult::Unsupported;
    }

    service = CreateAIService(config.provider);
    if (!service) {
        return AIServiceResult::Unsupported;
    }

    const auto initialized = service->initialize(config, std::move(callback));
    if (initialized != AIServiceResult::Ok) {
        service.reset();
        return initialized;
    }

    const auto connected = service->connect();
    if (connected != AIServiceResult::Ok) {
        service.reset();
        return connected;
    }

    return AIServiceResult::Ok;
}

AIService* GetActiveAIService() {
    return active_service_slot != nullptr ? active_service_slot->get() : nullptr;
}

}  // namespace qubito::ai

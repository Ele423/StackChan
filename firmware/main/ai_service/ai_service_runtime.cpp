#include "ai_service_runtime.h"

#include "ai_service_factory.h"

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

    service = CreateConfiguredAIService();
    if (!service) {
        return AIServiceResult::InvalidArgument;
    }

    AIServiceConfig config;
    config.provider = GetConfiguredAIServiceProvider();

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

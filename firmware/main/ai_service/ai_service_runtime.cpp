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

    // Runtime selection is driven by the persisted user choice, not build-time
    // provider macros. Direct Cloud AI and Local AI Gateway are intentionally
    // fail-closed until their provider/gateway implementations are integrated.
    if (selected.active_service != AIServiceType::XiaoZhi) {
        return AIServiceResult::Unsupported;
    }

    service = CreateAIService(AIServiceProvider::XiaoZhi);
    if (!service) {
        return AIServiceResult::Unsupported;
    }

    AIServiceConfig config;
    config.provider = AIServiceProvider::XiaoZhi;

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

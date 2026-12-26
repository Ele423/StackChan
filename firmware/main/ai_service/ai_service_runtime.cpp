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

AIServiceResult CheckConfiguredAIService(const QubitoAIConfig& config) {
    if (config.schema_version != kQubitoAIConfigSchemaVersion) {
        return AIServiceResult::InvalidArgument;
    }
    switch (config.active_service) {
        case AIServiceType::XiaoZhi:
            return AIServiceResult::Ok;
        case AIServiceType::DirectCloudAI:
        case AIServiceType::LocalAIGateway:
            return AIServiceResult::Unsupported;
    }
    return AIServiceResult::InvalidArgument;
}

AIServiceResult StartConfiguredAIService(const QubitoAIConfig& selection,
                                        AIService::EventCallback callback) {
    const auto checked = CheckConfiguredAIService(selection);
    if (checked != AIServiceResult::Ok) {
        return checked;
    }
    auto& service = active_service();
    if (service) {
        return AIServiceResult::InvalidState;
    }

    // Runtime selection must never use the compile-time mock factory.
    service = CreateAIService(AIServiceProvider::XiaoZhi);
    if (!service) {
        return AIServiceResult::InvalidArgument;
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

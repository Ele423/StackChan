#pragma once

#include "ai_service_types.h"

#include <cstdint>
#include <string>

namespace qubito::ai {

constexpr std::uint32_t kQubitoAIConfigSchemaVersion = 2;

struct DirectCloudAIConfig {
    AIProvider provider = AIProvider::OpenAI;
    std::string model_id;
    std::string custom_model_id;
    std::string endpoint;
    std::string voice_id;
    bool credential_configured = false; // Secret material is deliberately not stored here.
};

struct LocalGatewayConfig {
    std::string gateway_url = "http://qubito.local:PORT";
    ModelSelectionMode selection_mode = ModelSelectionMode::GatewayManaged;
    std::string selected_model_id;
    std::string voice_id;
};

struct QubitoAIConfig {
    std::uint32_t schema_version = kQubitoAIConfigSchemaVersion;
    AIServiceType active_service = AIServiceType::XiaoZhi;
    DirectCloudAIConfig direct_cloud;
    LocalGatewayConfig gateway;
    std::string legacy_b1_direct_model_id; // Preserved for reference; never activated implicitly.
};

// Loads current schema, or migrates B1's qubito_ai/direct_model value without
// treating it as an active provider/model selection.
bool LoadQubitoAIConfig(QubitoAIConfig& config);
bool SaveQubitoAIConfig(const QubitoAIConfig& config);

// B1 compatibility wrappers retained for existing callers/tests during migration.
struct LocalAIServiceSettings { std::string direct_model; };
bool LoadLocalAIServiceSettings(LocalAIServiceSettings& settings);
bool SaveLocalAIServiceSettings(const LocalAIServiceSettings& settings);

}  // namespace qubito::ai

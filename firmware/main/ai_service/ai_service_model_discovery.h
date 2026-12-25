#pragma once

#include "ai_service_types.h"

#include <vector>

namespace qubito::ai {

// B2 uses deterministic sample entries. C0 will replace this implementation
// with the Qubito Gateway model-discovery transport.
std::vector<AIModelDescriptor> GetMockGatewayModels();
std::vector<AIModelDescriptor> GetMockDirectCloudModels(AIProvider provider);

}  // namespace qubito::ai

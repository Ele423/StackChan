#pragma once
#include <string>

namespace qubito::ai {
// Direct AI preferences only; XiaoZhi's model is managed in the cloud.
struct LocalAIServiceSettings {
    std::string direct_model;
};
bool LoadLocalAIServiceSettings(LocalAIServiceSettings& settings);
bool SaveLocalAIServiceSettings(const LocalAIServiceSettings& settings);
}

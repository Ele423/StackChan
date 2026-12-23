#include "../main/ai_service/ai_service_factory.h"

#include <cassert>
#include <cstdint>
#include <memory>

using namespace qubito::ai;

namespace {

void exercise_provider(AIServiceProvider provider) {
    auto service = CreateAIService(provider);
    assert(service != nullptr);
    assert(service->state() == AIServiceState::Uninitialized);

    unsigned state_events = 0;
    const auto result = service->initialize(
        AIServiceConfig{provider, "", ""},
        [&state_events](const AIServiceEvent& event) {
            if (event.type == AIServiceEventType::StateChanged) {
                ++state_events;
            }
        });
    assert(result == AIServiceResult::Ok);
    assert(service->state() == AIServiceState::Disconnected);
    assert(state_events == 1);

    assert(service->connect() == AIServiceResult::Ok);
    assert(service->state() == AIServiceState::Connected);
    assert(service->startListening() == AIServiceResult::Ok);
    assert(service->state() == AIServiceState::Listening);

    AudioFrame frame;
    frame.data = {0x01, 0x02, 0x03, 0x04};
    frame.sample_rate_hz = 16000;
    frame.channels = 1;
    frame.duration_ms = 20;
    frame.encoding = AudioEncoding::PcmS16Le;
    assert(service->sendAudio(frame) == AIServiceResult::Ok);
    assert(service->sendText("hello") == AIServiceResult::Ok);

    assert(service->stopListening() == AIServiceResult::Ok);
    assert(service->abortConversation() ==
           (provider == AIServiceProvider::MockA
                ? AIServiceResult::Ok
                : AIServiceResult::Unsupported));
    assert(service->disconnect() == AIServiceResult::Ok);
    assert(service->state() == AIServiceState::Disconnected);
    assert(state_events >= 5);
}

}  // namespace

int main() {
    exercise_provider(AIServiceProvider::MockA);
    exercise_provider(AIServiceProvider::MockB);

    auto uninitialized = CreateAIService(AIServiceProvider::MockA);
    assert(uninitialized->connect() == AIServiceResult::NotInitialized);
    assert(uninitialized->startListening() == AIServiceResult::NotInitialized);
    return 0;
}

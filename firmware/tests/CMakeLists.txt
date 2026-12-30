cmake_minimum_required(VERSION 3.16)

project(stackchan_firmware_tests LANGUAGES CXX)

enable_testing()

add_executable(motion_math_test
    motion_math_test.cpp
    ../main/stackchan/motion/motion_math.cpp
)

target_include_directories(motion_math_test PRIVATE
    ../main
)

target_compile_features(motion_math_test PRIVATE cxx_std_17)

add_test(NAME motion_math_test COMMAND $<TARGET_FILE:motion_math_test>)

add_executable(ai_service_test
    ai_service_test.cpp
    ../main/ai_service/ai_service_factory.cpp
    ../main/ai_service/providers/mock_provider.cpp
)

target_compile_features(ai_service_test PRIVATE cxx_std_17)

add_test(NAME ai_service_test COMMAND $<TARGET_FILE:ai_service_test>)

add_executable(ai_service_settings_nvs_test
    ai_service_settings_nvs_test.cpp
    ../main/ai_service/ai_service_settings.cpp
    ../main/ai_service/ai_service_model_discovery.cpp
)

target_include_directories(ai_service_settings_nvs_test PRIVATE
    nvs_settings_stubs
    ../main
)

target_compile_features(ai_service_settings_nvs_test PRIVATE cxx_std_17)

add_test(NAME ai_service_settings_nvs_test COMMAND $<TARGET_FILE:ai_service_settings_nvs_test>)

add_executable(voice_mode_router_test
    voice_mode_router_test.cpp
)

target_include_directories(voice_mode_router_test PRIVATE
    ../main
)

target_compile_features(voice_mode_router_test PRIVATE cxx_std_17)

add_test(NAME voice_mode_router_test COMMAND $<TARGET_FILE:voice_mode_router_test>)

add_executable(ai_service_credentials_nvs_test
    ai_service_credentials_nvs_test.cpp
    ../main/ai_service/ai_service_credentials.cpp
    ../main/ai_service/ai_service_settings.cpp
)

target_include_directories(ai_service_credentials_nvs_test PRIVATE
    nvs_settings_stubs
    ../main
)

target_compile_features(ai_service_credentials_nvs_test PRIVATE cxx_std_17)

add_test(NAME ai_service_credentials_nvs_test COMMAND $<TARGET_FILE:ai_service_credentials_nvs_test>)

add_executable(gemini_live_protocol_test
    gemini_live_protocol_test.cpp
    ../main/ai_service/providers/gemini_live_protocol.cpp
)

target_include_directories(gemini_live_protocol_test PRIVATE
    ../main
)

target_compile_features(gemini_live_protocol_test PRIVATE cxx_std_17)

add_test(NAME gemini_live_protocol_test COMMAND $<TARGET_FILE:gemini_live_protocol_test>)

find_package(Threads REQUIRED)

add_executable(gemini_downlink_pipeline_test
    gemini_downlink_pipeline_test.cpp
    ../main/ai_service/providers/gemini_downlink_pipeline.cpp
    ../main/ai_service/providers/gemini_live_protocol.cpp
)

target_include_directories(gemini_downlink_pipeline_test PRIVATE
    ../main
)

target_link_libraries(gemini_downlink_pipeline_test PRIVATE Threads::Threads)

target_compile_features(gemini_downlink_pipeline_test PRIVATE cxx_std_17)

add_test(NAME gemini_downlink_pipeline_test COMMAND $<TARGET_FILE:gemini_downlink_pipeline_test>)

add_executable(external_audio_route_test
    external_audio_route_test.cpp
)

target_include_directories(external_audio_route_test PRIVATE
    ../main
)

target_link_libraries(external_audio_route_test PRIVATE Threads::Threads)

target_compile_features(external_audio_route_test PRIVATE cxx_std_17)

add_test(NAME external_audio_route_test COMMAND $<TARGET_FILE:external_audio_route_test>)


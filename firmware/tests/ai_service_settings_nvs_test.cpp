#include "ai_service/ai_service_settings.h"
#include "nvs.h"
#include "ai_service/ai_service_model_discovery.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>
namespace {
struct FakeNvs { bool namespace_exists=false; int open_handles=0; std::unordered_map<std::string,std::vector<std::uint8_t>> values; } db;
int failures=0;
void check(bool ok,const char* name){if(!ok){++failures;std::cerr<<"FAIL: "<<name<<'\\n';}else std::cout<<"PASS: "<<name<<'\\n';}
}
const char* esp_err_to_name(esp_err_t e){switch(e){case ESP_OK:return "ESP_OK";case ESP_ERR_NVS_NOT_FOUND:return "ESP_ERR_NVS_NOT_FOUND";case ESP_ERR_INVALID_SIZE:return "ESP_ERR_INVALID_SIZE";case ESP_ERR_INVALID_ARG:return "ESP_ERR_INVALID_ARG";default:return "ESP_FAIL";}}
esp_err_t nvs_open(const char*,int mode,nvs_handle_t* out){if(mode==NVS_READONLY&&!db.namespace_exists)return ESP_ERR_NVS_NOT_FOUND;db.namespace_exists=true;*out=1;++db.open_handles;return ESP_OK;}
void nvs_close(nvs_handle_t){--db.open_handles;}
esp_err_t nvs_get_str(nvs_handle_t,const char* key,char* out,std::size_t* size){auto i=db.values.find(key);if(i==db.values.end())return ESP_ERR_NVS_NOT_FOUND;if(!out){*size=i->second.size();return ESP_OK;}if(*size<i->second.size())return ESP_ERR_INVALID_SIZE;std::memcpy(out,i->second.data(),i->second.size());*size=i->second.size();return ESP_OK;}
esp_err_t nvs_set_str(nvs_handle_t,const char* key,const char* value){auto n=std::strlen(value)+1;db.values[key]=std::vector<std::uint8_t>(n);std::memcpy(db.values[key].data(),value,n);return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t,const char* key,void* out,std::size_t* size){auto i=db.values.find(key);if(i==db.values.end())return ESP_ERR_NVS_NOT_FOUND;if(!out){*size=i->second.size();return ESP_OK;}if(*size<i->second.size())return ESP_ERR_INVALID_SIZE;std::memcpy(out,i->second.data(),i->second.size());*size=i->second.size();return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t,const char* key,const void* value,std::size_t n){auto* p=static_cast<const std::uint8_t*>(value);db.values[key]=std::vector<std::uint8_t>(p,p+n);return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t){return ESP_OK;}
namespace nvs_mock {
void reset(){db={};}
void set_raw_string(const char* key,const char* value,std::size_t n){db.namespace_exists=true;db.values[key]=std::vector<std::uint8_t>(n);std::memcpy(db.values[key].data(),value,n);}
bool has_key(const char* key){return db.values.find(key)!=db.values.end();}
int open_handles(){return db.open_handles;}
}
int main(){
 using namespace qubito::ai;
 QubitoAIConfig c;
 const auto gateway_models = GetMockGatewayModels();
 check(gateway_models.size() >= 5, "mock Gateway catalog contains multiple local and cloud models");
 check(std::any_of(gateway_models.begin(), gateway_models.end(), [](const auto& m){return m.execution_location == "local";}), "mock catalog includes local execution models");
 check(std::any_of(gateway_models.begin(), gateway_models.end(), [](const auto& m){return m.execution_location == "cloud";}), "mock catalog includes cloud execution models");
 check(std::any_of(gateway_models.begin(), gateway_models.end(), [](const auto& m){return m.capabilities.realtime_audio; }), "mock catalog exposes model capability metadata");
 check(GetMockDirectCloudModels(AIProvider::GoogleGemini).size() >= 2, "provider-specific mock catalog is available");
 check(LoadQubitoAIConfig(c),"missing namespace loads defaults");
 check(c.active_service==AIServiceType::XiaoZhi,"default service remains XiaoZhi");
 check(c.gateway.selection_mode==ModelSelectionMode::GatewayManaged,"Gateway defaults to Gateway-managed model selection");
 check(c.schema_version==kQubitoAIConfigSchemaVersion,"default config carries current schema version");
 check(nvs_mock::open_handles()==0,"default load leaves no open NVS handle");
 nvs_mock::reset();const char legacy[]="gemini-2.5-flash";nvs_mock::set_raw_string("direct_model",legacy,sizeof(legacy));
 check(LoadQubitoAIConfig(c),"B1 configuration migrates");
 check(c.active_service==AIServiceType::XiaoZhi,"B1 migration does not activate Direct Cloud AI");
 check(c.legacy_b1_direct_model_id==legacy,"B1 model ID is preserved as legacy metadata");
 check(c.direct_cloud.model_id.empty(),"B1 model ID is not reinterpreted as active model");
 c.active_service=AIServiceType::LocalAIGateway;c.gateway.gateway_url="http://qubito.local:8080";c.gateway.selection_mode=ModelSelectionMode::DeviceSelected;c.gateway.selected_model_id="gemma-3-12b-it";c.direct_cloud.provider=AIProvider::GoogleGemini;c.direct_cloud.model_id="gemini-2.5-flash";c.direct_cloud.endpoint="https://example.invalid/v1";
 check(SaveQubitoAIConfig(c),"save complete versioned configuration");
 QubitoAIConfig loaded;check(LoadQubitoAIConfig(loaded),"load saved versioned configuration");
 check(loaded.active_service==AIServiceType::LocalAIGateway,"active service round-trips");
 check(loaded.gateway.selection_mode==ModelSelectionMode::DeviceSelected,"model selection mode round-trips");
 check(loaded.gateway.selected_model_id=="gemma-3-12b-it","Gateway model ID round-trips");
 check(loaded.direct_cloud.provider==AIProvider::GoogleGemini,"cloud provider round-trips");
 check(loaded.direct_cloud.model_id=="gemini-2.5-flash","cloud model ID round-trips");
 check(loaded.legacy_b1_direct_model_id==legacy,"legacy B1 value survives new-schema save");
 check(!loaded.direct_cloud.credential_configured,"credentials default to not configured");
 check(nvs_mock::open_handles()==0,"round-trip closes all NVS handles");
 c.gateway.gateway_url.assign(193,'x');check(!SaveQubitoAIConfig(c),"reject overlong Gateway URL");
 check(LoadQubitoAIConfig(loaded)&&loaded.gateway.gateway_url=="http://qubito.local:8080","invalid save preserves prior configuration");
 c.gateway.gateway_url="http://qubito.local:8080";c.direct_cloud.model_id=std::string("bad")+static_cast<char>(0xC3)+static_cast<char>(0xA9);
 check(!SaveQubitoAIConfig(c),"reject non-ASCII persisted model identifier");
 std::cout<<(failures==0?"All B2 configuration tests passed.\\n":"B2 configuration tests failed.\\n");
 return failures==0?EXIT_SUCCESS:EXIT_FAILURE;
}

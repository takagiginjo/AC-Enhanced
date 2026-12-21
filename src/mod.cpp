#include <windows.h>
#include <d3d11.h>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <imgui.h>
#include <include/reshade.hpp>
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <cstdint>
#include <cwchar>
#include "blur_default.inc"

namespace {
using namespace reshade::api;
using Event=reshade::addon_event;
constexpr char section[]="AC4Native";
std::mutex mutex;
int intensity=150, blur_length=100;
int rejection=50;
int thin_repair=35;

bool enabled=true, active=false;


std::unordered_set<uint64_t> targets;
std::unordered_map<device*,ID3D11Buffer*> buffers;
std::unordered_map<command_list*,bool> bound;
unsigned live_draws=0;
thread_local bool inside_draw=false;

unsigned applied=0;
const void* code=nullptr; size_t code_size=0;
void log(const char* s){reshade::log::message(reshade::log::level::info,s);}
uint32_t crc32(const void* data,size_t n){
 uint32_t c=~0u;auto p=static_cast<const unsigned char*>(data);
 for(size_t i=0;i<n;i++){c^=p[i];for(int j=0;j<8;j++)c=(c>>1)^(0xEDB88320u&(0u-(c&1u)));}return ~c;
}
void InitPipeline(device* dev,pipeline_layout,uint32_t count,const pipeline_subobject* objects,pipeline p){
 if(dev->get_api()!=device_api::d3d11)return;
 std::scoped_lock lock(mutex);
 for(uint32_t i=0;i<count;i++){
  if(objects[i].type!=pipeline_subobject_type::pixel_shader||objects[i].count!=1||!objects[i].data)continue;
  const auto& s=*static_cast<const shader_desc*>(objects[i].data);
  if(!s.code)continue;
  if(s.code_size==sizeof(kBlurDefault)&&std::memcmp(s.code,kBlurDefault,sizeof(kBlurDefault))==0){
   targets.insert(p.handle);break;
  }
 }
}
void DestroyPipeline(device*,pipeline p){std::scoped_lock lock(mutex);targets.erase(p.handle);}
void BindPipeline(command_list* cmd,pipeline_stage stages,pipeline p){
 if(cmd->get_device()->get_api()!=device_api::d3d11)return;
 if((static_cast<uint32_t>(stages)&static_cast<uint32_t>(pipeline_stage::pixel_shader))==0)return;
 std::scoped_lock lock(mutex);bound[cmd]=targets.count(p.handle)!=0;
}
void DestroyCommandList(command_list* cmd){std::scoped_lock lock(mutex);bound.erase(cmd);}
void DestroyDevice(device* dev){
 std::scoped_lock lock(mutex);auto it=buffers.find(dev);
 if(it!=buffers.end()){it->second->Release();buffers.erase(it);}
}
template<class F> bool LiveDraw(command_list* cmd,F issue){
 if(inside_draw||cmd->get_device()->get_api()!=device_api::d3d11)return false;
 auto* ctx=reinterpret_cast<ID3D11DeviceContext*>(cmd->get_native());
 if(!ctx)return false;
 float values[8]{}; ID3D11Buffer* buffer=nullptr;
 {
  std::scoped_lock lock(mutex);
  auto it=bound.find(cmd);if(it==bound.end()||!it->second)return false;
  ID3D11PixelShader* ps=nullptr;ctx->PSGetShader(&ps,nullptr,nullptr);
  bool match=ps&&targets.count(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ps)))!=0;
  if(ps)ps->Release();if(!match)return false;
  auto* dev=cmd->get_device();
  auto found=buffers.find(dev);
  if(found==buffers.end())return false;
  buffer=found->second;buffer->AddRef();
  values[0]=float(intensity);values[1]=float(blur_length);
  values[2]=32.0f;values[3]=float(rejection);values[4]=float(thin_repair);
  if(++live_draws==1)log("[AC4Blur] Live controls bound to first motion blur draw.");
 }
 ID3D11Buffer* previous=nullptr;
 ctx->PSGetConstantBuffers(13,1,&previous);
 inside_draw=true;
 ctx->UpdateSubresource(buffer,0,nullptr,values,0,0);
 ctx->PSSetConstantBuffers(13,1,&buffer);
 issue(ctx);
 ctx->PSSetConstantBuffers(13,1,&previous);
 inside_draw=false;
 if(previous)previous->Release();buffer->Release();
 return true;
}
bool Draw(command_list* cmd,uint32_t vertices,uint32_t instances,uint32_t first,uint32_t first_instance){
 if(vertices==0xffffffffu)return false;
 return LiveDraw(cmd,[&](ID3D11DeviceContext* ctx){ctx->DrawInstanced(vertices,instances,first,first_instance);});
}
bool DrawIndexed(command_list* cmd,uint32_t indices,uint32_t instances,uint32_t first,int32_t base,uint32_t first_instance){
 return LiveDraw(cmd,[&](ID3D11DeviceContext* ctx){ctx->DrawIndexedInstanced(indices,instances,first,base,first_instance);});
}
bool CreatePipeline(device* dev,pipeline_layout,uint32_t count,const pipeline_subobject* objects){
 if(dev->get_api()!=device_api::d3d11||!active)return false;
 std::scoped_lock lock(mutex);bool changed=false;
 if(!buffers.count(dev)){
  auto* native=reinterpret_cast<ID3D11Device*>(dev->get_native());
  D3D11_BUFFER_DESC desc{};desc.ByteWidth=32;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
  ID3D11Buffer* buffer=nullptr;
  if(!native||FAILED(native->CreateBuffer(&desc,nullptr,&buffer))||!buffer){log("[AC4Blur] Live buffer creation failed; stock retained.");return false;}
  buffers.emplace(dev,buffer);
 }
 for(uint32_t i=0;i<count;i++){
  if(objects[i].type!=pipeline_subobject_type::pixel_shader||objects[i].count!=1||!objects[i].data)continue;
  auto& s=*const_cast<shader_desc*>(static_cast<const shader_desc*>(objects[i].data));
  if(!s.code)continue;
  if(active && s.code_size==2296 && crc32(s.code,s.code_size)==0x9424858F){
   s.code=code;s.code_size=code_size;changed=true;
   if(++applied<=5)log("[AC4Blur] Native PS 9424858F substituted.");
  }
 }
 return changed;
}
void Overlay(effect_runtime*){
 std::scoped_lock lock(mutex);
 ImGui::TextUnformatted("AC4 Black Flag Motion Blur v0.2 - centered shutter");
 if(ImGui::Checkbox("Use replacement blur (restart)",&enabled))reshade::set_config_value(nullptr,section,"Enabled",enabled);
 if(ImGui::SliderInt("Motion blur intensity",&intensity,0,400,"%d%%"))reshade::set_config_value(nullptr,section,"Intensity",intensity);
 if(ImGui::SliderInt("Maximum blur length (multiplier)",&blur_length,25,400,"%d%%"))reshade::set_config_value(nullptr,section,"Length",blur_length);
 if(ImGui::SliderInt("Motion rejection",&rejection,0,100,"%d%%"))reshade::set_config_value(nullptr,section,"Rejection",rejection);
 if(ImGui::SliderInt("Thin geometry recovery (live)",&thin_repair,0,100,"%d%%"))reshade::set_config_value(nullptr,section,"ThinRepair",thin_repair);
 ImGui::TextUnformatted("Centered native velocity, bilinear taps, motion rejection.");
 ImGui::Text("Primary: %s | Patched: %u",active?"ready":"stock",applied);
 ImGui::Text("Live draws: %u",live_draws);
 ImGui::TextUnformatted("Restart only for replacement enable.");
}
}
extern "C" __declspec(dllexport) const char* NAME="AC4 Black Flag Motion Blur";
extern "C" __declspec(dllexport) const char* DESCRIPTION="Native HLSL motion blur replacement.";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon,HMODULE reshade_module){
 if(!reshade::register_addon(addon,reshade_module))return false;
 wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);
 const wchar_t* base=wcsrchr(exe,L'\\');base=base?base+1:exe;
 if(_wcsicmp(base,L"AC4BFSP.exe")!=0){reshade::unregister_addon(addon,reshade_module);return false;}
 reshade::get_config_value(nullptr,section,"Enabled",enabled);
 reshade::get_config_value(nullptr,section,"Intensity",intensity);
 reshade::get_config_value(nullptr,section,"Length",blur_length);blur_length=std::clamp(blur_length,25,400);
 intensity=std::clamp(intensity,0,400);
 reshade::get_config_value(nullptr,section,"Rejection",rejection);
 rejection=std::clamp(rejection,0,100);
 reshade::get_config_value(nullptr,section,"ThinRepair",thin_repair);thin_repair=std::clamp(thin_repair,0,100);
 active=enabled;
 code=kBlurDefault;code_size=sizeof(kBlurDefault);
 reshade::register_event<Event::init_pipeline>(InitPipeline);
 reshade::register_event<Event::destroy_pipeline>(DestroyPipeline);
 reshade::register_event<Event::bind_pipeline>(BindPipeline);
 reshade::register_event<Event::destroy_command_list>(DestroyCommandList);
 reshade::register_event<Event::destroy_device>(DestroyDevice);
 reshade::register_event<Event::draw>(Draw);
 reshade::register_event<Event::draw_indexed>(DrawIndexed);
 reshade::register_event<Event::create_pipeline>(CreatePipeline);
 reshade::register_overlay("Vector Motion Blur",Overlay);
 log("[AC4Blur] v0.2 live controls initialized; no NGX or 3DMigoto.");
 return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon,HMODULE reshade_module){
 reshade::unregister_overlay("Vector Motion Blur",Overlay);
 reshade::unregister_event<Event::create_pipeline>(CreatePipeline);
 reshade::unregister_event<Event::draw_indexed>(DrawIndexed);
 reshade::unregister_event<Event::draw>(Draw);
 reshade::unregister_event<Event::bind_pipeline>(BindPipeline);
 reshade::unregister_event<Event::init_pipeline>(InitPipeline);
 reshade::unregister_event<Event::destroy_pipeline>(DestroyPipeline);
 reshade::unregister_event<Event::destroy_command_list>(DestroyCommandList);
 reshade::unregister_event<Event::destroy_device>(DestroyDevice);
 for(auto& entry:buffers)entry.second->Release();
 buffers.clear();targets.clear();bound.clear();code=nullptr;active=false;
 reshade::unregister_addon(addon,reshade_module);
}

#include "GpuModRuntime.hpp"
#include "GpuNativeMods.hpp"
#include "GpuModCompiler.hpp"
#include "../../scripts/ScriptRuntime.h"
#include "../ComputeAPI.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>
namespace iso {
namespace {
struct StorageGuard {
 GLint program=0,generic=0;std::array<GLint,8> names{};std::array<GLint64,8> starts{},sizes{};
 StorageGuard(){glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&generic);for(GLuint i=0;i<8;++i){glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,i,&names[i]);glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START,i,&starts[i]);glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE,i,&sizes[i]);}}
 ~StorageGuard(){for(GLuint i=0;i<8;++i){if(names[i]&&sizes[i]>0)glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]),GLintptr(starts[i]),GLsizeiptr(sizes[i]));else glBindBufferBase(GL_SHADER_STORAGE_BUFFER,i,GLuint(names[i]));}glBindBuffer(GL_SHADER_STORAGE_BUFFER,GLuint(generic));glUseProgram(GLuint(program));}
};
const char* mixSource=R"GLSL(#version 430 core
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer Dry {ivec4 dry[];};
layout(std430,binding=1) readonly buffer Wet {ivec4 wet[];};
layout(std430,binding=2) writeonly buffer Destination {ivec4 result[];};
layout(std430,binding=7) readonly buffer Schedule {uint schedule[];};
uniform int slots,mode,scheduleOffset;uniform double fraction;
int rounded(double x){int n=int(x);double f=x-double(n);return n+int(f>=double(.5))-int(f<=double(-.5));}
void main(){
 int i=int(gl_GlobalInvocationID.x);if(i>=slots)return;ivec4 a=dry[i];
 if(mode!=0&&(i&3)==0){
  double f=scheduleOffset>=0&&(schedule[scheduleOffset]==0u||schedule[scheduleOffset+2]==0u)?0.0LF:fraction;
  bool nullPair=a.x==(-2147483647-1)||a.y==(-2147483647-1);
  if(scheduleOffset>=0&&f>0.0LF&&nullPair)a.xy=ivec2(-2147483647-1);
  else if(scheduleOffset<0&&f==1.0LF)a.xy=wet[i].xy;
  else if(a.z!=0&&a.w==1&&!nullPair){ivec2 b=wet[i].xy;precise dvec2 delta=dvec2(b)-dvec2(a.xy);precise dvec2 scaled=delta*f;precise dvec2 mixed=dvec2(a.xy)+scaled;a.xy=ivec2(rounded(mixed.x),rounded(mixed.y));}
 }
 result[i]=a;
}
)GLSL";
GLuint buildMix(){return buildGpuModProgram(gpuModProgramRequest(GpuModMixKey));}
const char* gateSource=
#include "../../../shaders/mods/runtime_gate.glsl.inc"
;
GLuint buildGate(){return buildGpuModProgram(gpuModProgramRequest(GpuModGateKey));}
struct MixUniforms {
 GLint slots=-1;
 GLint mode=-1;
 GLint fraction=-1;
 GLint scheduleOffset=-1;
 void cache(GLuint program){
  slots=glGetUniformLocation(program,"slots");
  mode=glGetUniformLocation(program,"mode");
  fraction=glGetUniformLocation(program,"fraction");
  scheduleOffset=glGetUniformLocation(program,"scheduleOffset");
 }
};
struct GateUniforms {
 GLint phase=-1;
 GLint macroblocks=-1;
 GLint knownForward=-1;
 GLint inferForward=-1;
 GLint base=-1;
 GLint id=-1;
 GLint isNative=-1;
 GLint history=-1;
 GLint resetKind=-1;
 GLint resetBurst=-1;
 GLint customize=-1;
 GLint deactivated=-1;
 GLint held=-1;
 GLint burstFrames=-1;
 GLint seed=-1;
 GLint press=-1;
 GLint automaticEpoch=-1;
 GLint gestureEpoch=-1;
 GLint threshold=-1;
 void cache(GLuint program){
  phase=glGetUniformLocation(program,"phase");
  macroblocks=glGetUniformLocation(program,"macroblocks");
  knownForward=glGetUniformLocation(program,"knownForward");
  inferForward=glGetUniformLocation(program,"inferForward");
  base=glGetUniformLocation(program,"base");
  id=glGetUniformLocation(program,"id");
  isNative=glGetUniformLocation(program,"isNative");
  history=glGetUniformLocation(program,"history");
  resetKind=glGetUniformLocation(program,"resetKind");
  resetBurst=glGetUniformLocation(program,"resetBurst");
  customize=glGetUniformLocation(program,"customize");
  deactivated=glGetUniformLocation(program,"deactivated");
  held=glGetUniformLocation(program,"held");
  burstFrames=glGetUniformLocation(program,"burstFrames");
  seed=glGetUniformLocation(program,"seed");
  press=glGetUniformLocation(program,"press");
  automaticEpoch=glGetUniformLocation(program,"automaticEpoch");
  gestureEpoch=glGetUniformLocation(program,"gestureEpoch");
  threshold=glGetUniformLocation(program,"threshold");
 }
};
double bounded(double v,double fallback,double lo,double hi){return std::isfinite(v)?std::clamp(v,lo,hi):fallback;}
IsoScriptControls sanitized(IsoScriptControls c){c.customize=!!c.customize;c.modMix=bounded(c.modMix,1,0,1);c.lengthFrames=std::clamp(c.lengthFrames,1,240);c.burstFrames=std::clamp(c.burstFrames,1,120);c.amount=bounded(c.amount,20,-500,500);c.threshold=bounded(c.threshold,95,0,1024);c.triggerThreshold=bounded(c.triggerThreshold,0,0,100);c.percent=bounded(c.percent,10,0,100);c.feedback=bounded(c.feedback,.5,0,2);c.nativeValueCount=std::clamp(c.nativeValueCount,0,12);return c;}
}
std::string gpuModMixSource(){return mixSource;}
std::string gpuModGateSource(){return gateSource;}
struct GpuModRuntime::Impl {
 struct Bay {
  int id=0;IsoScriptControls controls=iso_script_controls_default();bool have=false;
  uint32_t random=1,automaticEpoch=0,gestureEpoch=0;
  GpuModProvider* provider=nullptr;int gpuReset=2;bool gpuResetBurst=false;
 };
 std::array<Bay,3> bays{};std::unique_ptr<GpuModProvider> native=createGpuNativeModProvider();GpuModProvider* legacy=nullptr;
 std::array<GLuint,4> fields{};GLuint mixProgram=0,gateProgram=0,scheduleBuffer=0;size_t capacity=0;int width=0,height=0;bool resetPending=true,prepared=false,ownsPrograms=true,asynchronous=false;Parameters params{};
 std::array<bool,3> adopted{};std::array<GpuModProvider*,3> installed{};
 MixUniforms mixUniforms;GateUniforms gateUniforms;
 GpuModProvider* provider(int id)const{return id>=100?native.get():legacy;}
 void mix(GLuint dry,GLuint wet,GLuint target,double fraction,bool copy=false,int scheduleOffset=-1){glUseProgram(mixProgram);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,dry);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,wet);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,target);glUniform1i(mixUniforms.slots,width*height*4);glUniform1i(mixUniforms.mode,copy?0:1);glUniform1d(mixUniforms.fraction,fraction);glUniform1i(mixUniforms.scheduleOffset,scheduleOffset);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,scheduleBuffer);glDispatchCompute(GLuint((width*height*4+63)/64),1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);}
 void allocate(int w,int h){
  const size_t bytes=size_t(w)*h*4*4*sizeof(int32_t);if(capacity>=bytes)return;
  GLint64 maximum=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&maximum);
  if(bytes>size_t(maximum))throw std::runtime_error("GPU Mod field exceeds storage block limit");
  std::array<GLuint,4> candidate{};
  try{for(auto& b:candidate){glGenBuffers(1,&b);if(!b){(void)glGetError();throw std::runtime_error("Cannot create GPU Mod field");}glBindBuffer(GL_SHADER_STORAGE_BUFFER,b);glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(bytes),nullptr,GL_DYNAMIC_COPY);GLint64 actual=0;glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);if(glGetError()!=GL_NO_ERROR||actual!=GLint64(bytes))throw std::runtime_error("Cannot allocate GPU Mod fields");}}
  catch(...){for(auto b:candidate)if(b)glDeleteBuffers(1,&b);throw;}
  for(auto b:fields)if(b)glDeleteBuffers(1,&b);fields=candidate;capacity=bytes;
 }
};
GpuModRuntime::GpuModRuntime():impl_(std::make_unique<Impl>()){}
GpuModRuntime::~GpuModRuntime()=default;
void GpuModRuntime::setLegacyProvider(GpuModProvider* provider)noexcept{impl_->legacy=provider;impl_->resetPending=true;}
bool GpuModRuntime::supports(const Parameters& p,std::string* reason)const{for(unsigned bay=0;bay<3;++bay){int id=p.mod(bay).experiment;if(!id)continue;auto* provider=impl_->provider(id);if(!provider||!provider->supports(id)){if(reason)*reason="GPU Mod ID "+std::to_string(id)+" is not implemented";return false;}}if(reason)reason->clear();return true;}
bool GpuModRuntime::initialize(std::string& error){try{
 if(impl_->mixProgram&&impl_->gateProgram&&impl_->scheduleBuffer){error.clear();return true;}
#if !defined(ISO_METAL_CODECS)
 if(!GLEW_VERSION_4_3||!glUniform1dv)throw std::runtime_error("GPU Mods require OpenGL 4.3 and double arithmetic");
#endif
 StorageGuard guard;GLuint mix=impl_->mixProgram,gate=impl_->gateProgram,schedule=0;
 const bool build=!mix||!gate;
 if(build&&impl_->asynchronous)throw std::runtime_error("GPU Mod dependencies are not ready");
 try{
  if(build){mix=buildMix();gate=buildGate();}
  glGenBuffers(1,&schedule);if(!schedule){(void)glGetError();throw std::runtime_error("Cannot create GPU Mod schedule state");}
  glBindBuffer(GL_SHADER_STORAGE_BUFFER,schedule);const std::array<uint32_t,208> zero{};
  glBufferData(GL_SHADER_STORAGE_BUFFER,sizeof(zero),zero.data(),GL_DYNAMIC_COPY);
  GLint64 actual=0;glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);
  if(glGetError()!=GL_NO_ERROR||actual!=GLint64(sizeof(zero)))throw std::runtime_error("Cannot allocate GPU Mod schedule state");
 }catch(...){if(build){if(mix)glDeleteProgram(mix);if(gate)glDeleteProgram(gate);}if(schedule)glDeleteBuffers(1,&schedule);throw;}
 impl_->mixProgram=mix;impl_->gateProgram=gate;impl_->scheduleBuffer=schedule;
 // initialize() also runs when the async coordinator adopts borrowed common
 // programs. Locations belong to that executable generation, not a physical bay.
 impl_->mixUniforms.cache(mix);impl_->gateUniforms.cache(gate);error.clear();return true;
}catch(const std::exception& e){error=e.what();return false;}}

bool GpuModRuntime::activateBay(unsigned bay,const ModSettings& target,int w,int h,
                               uint32_t program,uint32_t mix,uint32_t gate,std::string& error,
                               const GpuModIntentValidator& stillWanted){
 try{
  if(bay>=3||w<1||h<1||w>512||h>512)throw std::runtime_error("Invalid GPU Mod candidate grid");
  StorageGuard guard;auto& s=*impl_;
  if(!target.experiment){
   if(stillWanted&&!stillWanted(bay,target.experiment,target.script.resetSerial)){error.clear();return false;}
   if(s.installed[bay])s.installed[bay]->resetBay(bay,{0,w,h,1},error);
   s.installed[bay]=nullptr;s.bays[bay]=Impl::Bay{};s.adopted[bay]=false;error.clear();return true;
  }
  auto* provider=s.provider(target.experiment);
  if(!provider||!program||!mix||!gate)throw std::runtime_error("GPU Mod candidate programs are not ready");
  // Common storage is allocated independently. A failed candidate never writes
  // the active scheduler words or a provider's live history.
  if(!s.mixProgram){s.mixProgram=mix;s.gateProgram=gate;s.ownsPrograms=false;}
  s.asynchronous=true;
  if(!initialize(error))return false;
  s.allocate(w,h);
  const auto controls=sanitized(target.script);
  if(!provider->stageBay(bay,{target.experiment,w,h,controls.seed},controls,program,error))return false;
  if(stillWanted&&!stillWanted(bay,target.experiment,target.script.resetSerial)){
   provider->discardBay(bay);error.clear();return false;
  }
  // From this point adoption cannot fail. OpenGL deletion defers actual free
  // until commands using the old buffers complete; Metal retains encoded data.
  if(s.installed[bay]&&s.installed[bay]!=provider){std::string ignored;s.installed[bay]->resetBay(bay,{0,w,h,1},ignored);}
  provider->commitBay(bay);s.installed[bay]=provider;s.adopted[bay]=true;
  error.clear();return true;
 }catch(const std::exception& e){error=e.what();return false;}
}

bool GpuModRuntime::prepare(const Parameters& p,int w,int h,bool resetState,std::string& error){try{
 if(!supports(p,&error))return false;if(w<1||h<1||w>512||h>512)throw std::runtime_error("Invalid GPU Mod grid");auto& s=*impl_;
 if(!p.hasActiveMod()){
  // Steady All Off performs only CPU bookkeeping. A previously installed
  // provider can touch GL during reset, so keep the full guard for that edge.
  if(std::any_of(s.installed.begin(),s.installed.end(),[](auto* provider){return provider!=nullptr;})){
   StorageGuard guard;
   for(unsigned bay=0;bay<3;++bay)if(s.installed[bay]){std::string ignored;s.installed[bay]->resetBay(bay,{0,w,h,1},ignored);}
  }
  s.installed={};s.bays={};s.adopted={};
  s.width=w;s.height=h;s.params=p;s.resetPending=false;s.prepared=true;error.clear();return true;
 }
 StorageGuard guard;
 if(!initialize(error))return false;resetState|=s.resetPending||s.width!=w||s.height!=h;s.width=w;s.height=h;s.params=p;
 for(unsigned bay=0;bay<3;++bay){auto& b=s.bays[bay];const auto& setting=p.mod(bay);const auto c=sanitized(setting.script);const int id=setting.experiment;auto* provider=id?s.provider(id):nullptr;
  if(!id){if(s.installed[bay]&&!s.installed[bay]->resetBay(bay,{0,w,h,1},error))return false;s.installed[bay]=nullptr;s.adopted[bay]=false;b=Impl::Bay{};continue;}
  const bool full=resetState||!b.have||b.id!=id||b.controls.seed!=c.seed||b.controls.resetSerial!=c.resetSerial||(b.controls.customize&&!c.customize);
  if(full){if(!s.adopted[bay]&&b.provider&&b.provider!=provider&&!b.provider->resetBay(bay,{0,w,h,1},error))return false;const uint32_t automatic=b.automaticEpoch,gesture=b.gestureEpoch;const bool newState=!b.have;b=Impl::Bay{};b.gpuReset=newState?2:1;b.id=id;b.provider=provider;b.automaticEpoch=automatic;b.gestureEpoch=gesture;b.random=(c.seed?c.seed:0x49534f31u)^(bay*0x9e3779b9u);if(!b.random)b.random=0x85ebca6bu;if(!s.adopted[bay]&&!provider->resetBay(bay,{id,w,h,c.seed},error))return false;s.installed[bay]=provider;}
  s.adopted[bay]=false;
  if(b.have){const auto& old=b.controls;bool disabled=(!old.deactivated&&c.deactivated)||old.disableSerial!=c.disableSerial;bool wasActive=!old.deactivated||old.triggerHeld,active=!c.deactivated||c.triggerHeld,sameHold=old.triggerHeld&&c.triggerHeld&&old.triggerPress==c.triggerPress;if(disabled){++b.automaticEpoch;b.gpuResetBurst=true;}if((wasActive&&!active)||(disabled&&!sameHold)||(old.deactivated&&old.triggerHeld&&c.triggerHeld&&!sameHold))++b.gestureEpoch;}
  b.controls=c;b.have=true;if(!provider->updateBay(bay,c,b.automaticEpoch,b.gestureEpoch,error))return false;
 }
 s.resetPending=false;s.prepared=true;error.clear();return true;
}catch(const std::exception& e){impl_->resetPending=true;error=e.what();return false;}}
bool GpuModRuntime::process(uint32_t fieldBuffer,bool hasForwardMotion,std::string& error,bool inferForwardFromMask){try{
 auto& s=*impl_;if(!s.prepared||!fieldBuffer)throw std::runtime_error("GPU Mod runtime was not prepared");bool any=false;for(const auto& b:s.bays)any|=b.id!=0;if(!any){error.clear();return true;}StorageGuard guard;s.allocate(s.width,s.height);s.mix(fieldBuffer,fieldBuffer,s.fields[0],0,true);GLuint current=fieldBuffer;unsigned next=1;
 auto integer=[](GLint location,int value){glUniform1i(location,value);};auto unsignedInteger=[](GLint location,uint32_t value){glUniform1ui(location,value);};
 glUseProgram(s.gateProgram);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,fieldBuffer);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,s.scheduleBuffer);integer(s.gateUniforms.phase,0);integer(s.gateUniforms.macroblocks,s.width*s.height);integer(s.gateUniforms.knownForward,hasForwardMotion);integer(s.gateUniforms.inferForward,inferForwardFromMask);glDispatchCompute(1,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
 const auto& order=BayRoutes[s.params.bayOrder<BayRoutes.size()?s.params.bayOrder:0].bays;
 for(unsigned bay:order){auto& b=s.bays[bay];if(!b.id)continue;const auto& c=b.controls;const int offset=16+int(bay)*64;
  glUseProgram(s.gateProgram);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,s.scheduleBuffer);integer(s.gateUniforms.phase,1);integer(s.gateUniforms.base,offset);integer(s.gateUniforms.id,b.id);integer(s.gateUniforms.isNative,b.id>=100);integer(s.gateUniforms.history,b.provider->collectsHistory(b.id));integer(s.gateUniforms.resetKind,b.gpuReset);integer(s.gateUniforms.resetBurst,b.gpuResetBurst);integer(s.gateUniforms.customize,c.customize);integer(s.gateUniforms.deactivated,c.deactivated);integer(s.gateUniforms.held,c.triggerHeld);integer(s.gateUniforms.burstFrames,c.burstFrames);unsignedInteger(s.gateUniforms.seed,b.random);unsignedInteger(s.gateUniforms.press,c.triggerPress);unsignedInteger(s.gateUniforms.automaticEpoch,b.automaticEpoch);unsignedInteger(s.gateUniforms.gestureEpoch,b.gestureEpoch);glUniform1d(s.gateUniforms.threshold,c.triggerThreshold);glDispatchCompute(1,1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);b.gpuReset=0;b.gpuResetBurst=false;
  GpuModInvocation call;call.bay=bay;call.scriptId=b.id;call.width=s.width;call.height=s.height;call.inputBuffer=current;call.outputBuffer=s.fields[3];call.controls=c;call.scheduleBuffer=s.scheduleBuffer;call.scheduleOffset=unsigned(offset);
  if(!b.provider->process(call,error))return false;
  s.mix(current,s.fields[3],s.fields[next],c.modMix,false,offset);current=s.fields[next];next=next==1?2:1;
 }
 s.mix(s.fields[0],current,fieldBuffer,bounded(s.params.bayMix,1,0,1));if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GPU Mod routing/mix dispatch failed");error.clear();return true;
}catch(const std::exception& e){impl_->resetPending=true;error=e.what();return false;}}
void GpuModRuntime::reset()noexcept{impl_->resetPending=true;impl_->prepared=false;}
void GpuModRuntime::releaseGL()noexcept{auto& s=*impl_;s.native->releaseGL();if(s.legacy)s.legacy->releaseGL();if(s.ownsPrograms&&s.mixProgram)glDeleteProgram(s.mixProgram);s.mixProgram=0;if(s.ownsPrograms&&s.gateProgram)glDeleteProgram(s.gateProgram);s.gateProgram=0;if(s.scheduleBuffer)glDeleteBuffers(1,&s.scheduleBuffer);s.scheduleBuffer=0;for(auto& b:s.fields){if(b)glDeleteBuffers(1,&b);b=0;}s.capacity=0;s.width=s.height=0;s.bays={};s.installed={};s.adopted={};s.ownsPrograms=true;s.asynchronous=false;s.resetPending=true;s.prepared=false;s.mixUniforms={};s.gateUniforms={};}
uint64_t GpuModRuntime::allocatedBytes()const noexcept{return uint64_t(impl_->capacity)*impl_->fields.size()+(impl_->scheduleBuffer?208*sizeof(uint32_t):0)+impl_->native->allocatedBytes()+(impl_->legacy?impl_->legacy->allocatedBytes():0);}
}

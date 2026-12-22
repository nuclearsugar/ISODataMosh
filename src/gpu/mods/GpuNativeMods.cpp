#include "GpuNativeMods.hpp"
#include "GpuModCompiler.hpp"
#include "../../scripts/NativeScripts.h"
#include "../ComputeAPI.hpp"
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
#include "../metal/MetalFlow.hpp"
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>
#include <unordered_map>
namespace iso {
namespace {
const char* source=
#if defined(_WIN32) || defined(ISO_TEST_WINDOWS_GL_SHADERS) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
#include "../../../shaders/windows/native.glsl.inc"
#else
#include "../../../shaders/mods/native.glsl.inc"
#endif
;

GLuint build(const IsoNativeDefinition& mod, unsigned bay) {
    return buildGpuModProgram(gpuModProgramRequest(mod.info.id,bay,mod.info.id,0));
}
struct NativeUniforms {
 GLint shape=-1;
 GLint idea=-1;
 GLint hostReset=-1;
 GLint hostApply=-1;
 GLint hostTriggered=-1;
 GLint useSchedule=-1;
 GLint invocationOffset=-1;
 GLint hostTick=-1;
 GLint editSeed=-1;
 GLint hostActiveIndex=-1;
 GLint controls=-1;
 GLint waveFrequency=-1;
 GLint waveDirection=-1;
 GLint constants=-1;
 GLint hostClocks=-1;
 GLint hostSchedule=-1;
 GLint phase=-1;
 GLint sortMode=-1;
 GLint sortWidth=-1;
 GLint sortRead=-1;
 void cache(GLuint program){
  shape=glGetUniformLocation(program,"shape");
  idea=glGetUniformLocation(program,"idea");
  hostReset=glGetUniformLocation(program,"hostReset");
  hostApply=glGetUniformLocation(program,"hostApply");
  hostTriggered=glGetUniformLocation(program,"hostTriggered");
  useSchedule=glGetUniformLocation(program,"useSchedule");
  invocationOffset=glGetUniformLocation(program,"invocationOffset");
  hostTick=glGetUniformLocation(program,"hostTick");
  editSeed=glGetUniformLocation(program,"editSeed");
  hostActiveIndex=glGetUniformLocation(program,"hostActiveIndex");
  controls=glGetUniformLocation(program,"controls");
  waveFrequency=glGetUniformLocation(program,"waveFrequency");
  waveDirection=glGetUniformLocation(program,"waveDirection");
  constants=glGetUniformLocation(program,"constants");
  hostClocks=glGetUniformLocation(program,"hostClocks");
  hostSchedule=glGetUniformLocation(program,"hostSchedule");
  phase=glGetUniformLocation(program,"phase");
  sortMode=glGetUniformLocation(program,"sortMode");
  sortWidth=glGetUniformLocation(program,"sortWidth");
  sortRead=glGetUniformLocation(program,"sortRead");
 }
};
class Native final:public GpuModProvider {
 struct Bay{int id=0,width=0,height=0;GLuint memory=0,scalar=0,scratch=0,metadata=0,program=0;size_t bytes=0,scalarBytes=0,scratchBytes=0;bool clear=true;uint32_t seed=1;NativeUniforms uniforms;};
 std::array<Bay,3> bays_{},candidates_{};
 struct Program {GLuint name=0;NativeUniforms uniforms;};
 std::unordered_map<int,Program> programs_; // Explicit synchronous fixture cache.
 bool asynchronous_=false;
 static void releaseBay(Bay& b) noexcept {for(GLuint name:{b.memory,b.scalar,b.scratch,b.metadata})if(name)glDeleteBuffers(1,&name);b=Bay{};}
 static void allocateState(Bay& b,int id,int width,int height){
  const auto* d=iso_native_definition(id);if(!d)throw std::runtime_error("Missing native Mod definition");
  const int idea=d->idea,count=width*height;
  const bool history=idea==81||(idea>=88&&idea<=91)||idea==94||idea==96||idea==98||idea==99;
  const bool global=idea==7||idea==16||idea==41||idea==100||idea==105||idea==106||idea==107||idea==108||idea==109||idea==125;
  const bool fields=global||history||idea==54||idea==40||idea==55||idea==110||idea==72||idea==78||idea==79||idea==80||idea==85||idea==87||idea==93||idea==111;
  const bool integral=idea==32||idea==40||idea==49||idea==54;
  const bool scalars=global||integral||idea==84||idea==80||idea==85||idea==103||idea==104;
  const size_t bytes=fields?(size_t(count)*(history?40:8)+(global?64:0))*2*sizeof(float):16;
  const size_t scalarBytes=scalars?((global||integral)?size_t(count)*4+1024:std::max(size_t(514),size_t(count)*3+64))*sizeof(double):16;
  const size_t scratchBytes=global?std::max(size_t(count)*4+256,idea==100?size_t(512):size_t(0))*sizeof(int):idea==102?size_t(count)*9*sizeof(int):16;
  auto allocate=[](GLuint& name,size_t& capacity,size_t requested){
   if(capacity>=requested&&name)return;
   GLint64 limit=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&limit);
   if(requested>size_t(limit))throw std::runtime_error("Native Mod state exceeds storage block limit");
   GLuint fresh=0;glGenBuffers(1,&fresh);if(!fresh){(void)glGetError();throw std::runtime_error("Cannot create native Mod state");}
   glBindBuffer(GL_SHADER_STORAGE_BUFFER,fresh);glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(requested),nullptr,GL_DYNAMIC_COPY);
   GLint64 actual=0;glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER,GL_BUFFER_SIZE,&actual);
   if(glGetError()!=GL_NO_ERROR||actual!=GLint64(requested)){glDeleteBuffers(1,&fresh);throw std::runtime_error("Cannot allocate native Mod state");}
   if(name)glDeleteBuffers(1,&name);name=fresh;capacity=requested;
  };
  allocate(b.memory,b.bytes,bytes);allocate(b.scalar,b.scalarBytes,scalarBytes);allocate(b.scratch,b.scratchBytes,scratchBytes);
  if(!b.metadata){size_t capacity=0;allocate(b.metadata,capacity,32*sizeof(uint32_t));glBindBuffer(GL_SHADER_STORAGE_BUFFER,b.metadata);const std::array<uint32_t,32> zero{};glBufferSubData(GL_SHADER_STORAGE_BUFFER,0,sizeof(zero),zero.data());if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Cannot initialize native Mod metadata");}
 }

public:
 bool supports(int id)const noexcept override{return gpuNativeModSupported(id); }
 bool collectsHistory(int id)const noexcept override{const auto* d=iso_native_definition(id);return d&&d->stateful;}
 bool resetBay(unsigned bay,const GpuModReset& r,std::string& error) override {
  if(bay>=3){error="Invalid native Mod bay";return false;}
  try{
   auto& b=bays_[bay];
   if(!r.scriptId){releaseBay(b);discardBay(bay);error.clear();return true;}
   if(!supports(r.scriptId)||r.width<1||r.height<1)throw std::runtime_error("Invalid native Mod reset");
   if(!b.program||b.id!=r.scriptId){
    if(asynchronous_)throw std::runtime_error("Native Mod activation requires a ready program");
    auto& program=programs_[r.scriptId];
    if(!program.name){program.name=build(*iso_native_definition(r.scriptId),bay);program.uniforms.cache(program.name);}
    b.program=program.name;b.uniforms=program.uniforms;
   }
   allocateState(b,r.scriptId,r.width,r.height);
   b.id=r.scriptId;b.width=r.width;b.height=r.height;b.seed=r.seed;b.clear=true;error.clear();return true;
  }catch(const std::exception& e){error=e.what();return false;}
 }
 bool stageBay(unsigned bay,const GpuModReset& r,const IsoScriptControls&,uint32_t program,std::string& error) override {
  if(bay>=3||!program||!supports(r.scriptId)){error="Invalid native Mod candidate";return false;}
  discardBay(bay);auto& b=candidates_[bay];
  // A staged executable may reuse a numeric GL name from an earlier lifetime.
  // Resolve locations for this adoption, then move them with the candidate Bay.
  try{b.id=r.scriptId;b.width=r.width;b.height=r.height;b.seed=r.seed;b.program=program;b.uniforms.cache(program);b.clear=true;allocateState(b,r.scriptId,r.width,r.height);error.clear();return true;}
  catch(const std::exception& e){discardBay(bay);error=e.what();return false;}
 }
 void commitBay(unsigned bay) noexcept override {releaseBay(bays_[bay]);bays_[bay]=candidates_[bay];candidates_[bay]=Bay{};asynchronous_=true;}
 void discardBay(unsigned bay) noexcept override {if(bay<3)releaseBay(candidates_[bay]);}
 bool process(const GpuModInvocation& call,std::string& error)override {try{
  if(!supports(call.scriptId)||call.bay>=3)throw std::runtime_error("Native GPU Mod is not implemented");
  auto& b=bays_[call.bay];const auto* d=iso_native_definition(call.scriptId);if(!d)throw std::runtime_error("Missing native Mod definition");if(!b.program)throw std::runtime_error("Native Mod program was not prepared");const GLuint program_=b.program;
  std::array<double,12> v{};for(int j=0;j<d->parameter_count;++j){const auto& c=d->parameters[j];double x=call.controls.customize&&j<call.controls.nativeValueCount?call.controls.nativeValues[j]:c.initial;if(!std::isfinite(x))x=c.initial;x=std::clamp(x,c.minimum,c.maximum);v[j]=c.integer||c.option_count?std::round(x):x;}

  const int idea=d->idea,count=call.width*call.height;
  const bool history=idea==81||(idea>=88&&idea<=91)||idea==94||idea==96||idea==98||idea==99;
  const bool global=idea==7||idea==16||idea==41||idea==100||idea==105||idea==106||idea==107||idea==108||idea==109||idea==125;
  const bool integral=idea==32||idea==40||idea==49||idea==54;
  if(b.width!=call.width||b.height!=call.height)throw std::runtime_error("Native Mod candidate grid mismatch");
  glUseProgram(program_);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,call.inputBuffer);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,call.outputBuffer);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,b.memory);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,b.scalar);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,b.scratch);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,b.metadata);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,call.scheduleBuffer?call.scheduleBuffer:b.metadata);
  auto integer=[](GLint location,int value){glUniform1i(location,value);};
  glUniform2i(b.uniforms.shape,call.width,call.height);integer(b.uniforms.idea,idea);integer(b.uniforms.hostReset,b.clear);integer(b.uniforms.hostApply,call.active);integer(b.uniforms.hostTriggered,call.triggered);integer(b.uniforms.useSchedule,call.scheduleBuffer!=0);integer(b.uniforms.invocationOffset,int(call.scheduleOffset));
  glUniform1d(b.uniforms.hostTick,double(call.activeFrame));glUniform1ui(b.uniforms.editSeed,b.seed);glUniform1ui(b.uniforms.hostActiveIndex,uint32_t(call.activeFrame));glUniform1dv(b.uniforms.controls,12,v.data());
  double cx=0,cy=0;std::array<double,4> clock{};std::array<int,4> schedule{};
  if(idea==2||idea==49||idea==99){const double angle=v[idea==2?0:1]*3.14159265358979323846/180.;cx=std::cos(angle);cy=std::sin(angle);}
  if(idea==43){cx=(call.width-1)*(.5+v[0]*.005);cy=(call.height-1)*(.5+v[1]*.005);}
  if(idea==63){std::array<double,8> frequencies{};std::array<float,16> directions{};for(int k=0;k<int(v[0]);++k){const double theta=v[1]*3.14159265358979323846/180.*(double(k)/std::max(1,int(v[0])-1)-.5);frequencies[k]=std::pow(v[2],k);directions[k*2]=float(std::cos(theta));directions[k*2+1]=float(std::sin(theta));}glUniform1dv(b.uniforms.waveFrequency,8,frequencies.data());glUniform2fv(b.uniforms.waveDirection,8,directions.data());}
  glUniform4d(b.uniforms.constants,cx,cy,0,0);glUniform4dv(b.uniforms.hostClocks,1,clock.data());glUniform4iv(b.uniforms.hostSchedule,1,schedule.data());
  auto dispatch=[&](int phase,int items=0){integer(b.uniforms.phase,phase);glDispatchCompute(GLuint(((items?items:count)+63)/64),1,1);glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);};
  auto sort=[&](int mode,int maximumRegion){
   integer(b.uniforms.sortMode,mode);dispatch(20);int source=0;
   for(int width=1;width<maximumRegion;width*=2){integer(b.uniforms.sortWidth,width);integer(b.uniforms.sortRead,source);dispatch(21);source=1-source;}
   integer(b.uniforms.sortRead,source);dispatch(22);
  };
  const int flowSteps[3]={8,24,64};
#if defined(ISO_METAL_CODECS) && defined(__APPLE__)
  // Keep the dispatch plan tied to the adopted pipeline. The reference
  // Metal shader, OpenGL and the forwarding harness retain the old schedule.
  if(idea==125 && metal::api::UsesTiledFlow(program_)){
   metal::flow::encode(call.width,call.height,flowSteps[std::clamp(int(v[3]),0,2)],
     [&](int phase,unsigned x,unsigned y){
      integer(b.uniforms.phase,phase);
      glDispatchCompute(x,y,1);
      glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
     });
   if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Metal Flow Decompose dispatch failed");
   b.clear=false;error.clear();return true;
  }
#endif
  dispatch(14,1);
  if(idea==54)dispatch(35);
  // Metal Coherent Motion reads the normalized cache directly. Its prefix
  // kernels immediately return, so do not submit those two empty dispatches.
  // OpenGL still uses the double-precision prefixes for the same Mod.
#ifdef ISO_METAL_CODECS
  if(integral&&idea!=54){dispatch(30,call.height);dispatch(31,call.width);}
#else
  if(integral){dispatch(30,call.height);dispatch(31,call.width);}
#endif
  if(idea==102){dispatch(32);dispatch(33,call.height*8);dispatch(34,call.width*8);}
  if(idea==7||idea==16||idea==108)dispatch(17,256);
  if(idea==7||idea==16||idea==105||idea==106||idea==108)dispatch(18);
  if(idea==16){dispatch(19,1);dispatch(23);}
  if(idea==41)sort(int(v[1]),std::min(count,int(v[0])*int(v[0])));
  if(idea==100){
   // Both component upper medians are selected together. Four byte-radix
   // rounds inspect float-converted input keys, preserving large-input ties
   // without sorting the entire fields. Phase52 also clears the next bins.
   if(count<=4)dispatch(53,1);
   else {
    dispatch(50,512);
    for(int shift=24;shift>=0;shift-=8){integer(b.uniforms.sortWidth,shift);dispatch(51);dispatch(52,1);}
   }
  }
  if(idea==109)sort(0,count);
  if(idea==108)dispatch(19,16);
  if(idea==100||idea==107||idea==125){dispatch(24);dispatch(25,1);}
  if(idea==105)dispatch(60,1);
  if(global&&idea!=41&&idea!=105&&idea!=108&&idea!=109&&idea!=125&&(idea!=106||int(v[2])==3||count<=256))dispatch(7,1);
  if(idea==106){
   if(int(v[2])!=3&&count>256){
    // Bootstrap disjoint 8x8 tiles, then merge larger tiles in parallel.
    // Tiny fields and Mean Flow retain the original ordered BFS path.
    dispatch(46,((call.width+7)/8)*((call.height+7)/8));
    for(int span=16;span/2<std::max(call.width,call.height);span*=2){
     integer(b.uniforms.sortWidth,span);
     dispatch(40,((call.width+span-1)/span)*((call.height+span-1)/span));
    }
    dispatch(41);dispatch(42);
    dispatch(44,call.height);dispatch(45,call.height);
   }
   dispatch(19);
  }
  if(idea==125){
   // Cache geometry while retaining the original fused, ordered affine scan.
   dispatch(62,1);
   dispatch(8);dispatch(9);dispatch(10,1);dispatch(27);
   // All supported iteration counts must remain even: alternating Jacobi
   // writes end in buffer 0, preserving the warm start, anchor and readout.
   const int steps=flowSteps[std::clamp(int(v[3]),0,2)];
   for(int k=0;k<steps;++k)dispatch(k+1==steps?63:(k&1)?12:11);
   // The last Jacobi pass writes its own anchor after computing cell zero.
   dispatch(28);
  }
  if(idea==111||idea==40)dispatch(16);if(idea==55)dispatch(4);if(idea==110)dispatch(5);
  if(history&&idea!=99)dispatch(0);
  if(idea==55||idea==110){for(int it=0;it<int(v[3]);++it){dispatch(1);dispatch(3);}}else dispatch(1);
  if(idea==99)dispatch(2);
  if(idea==111||idea==40)dispatch(3);
  dispatch(15,1);
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Native GPU Mod dispatch failed");b.clear=false;error.clear();return true;

 }catch(const std::exception& e){error=e.what();return false;}}
 uint64_t allocatedBytes()const noexcept override{uint64_t total=0;for(const auto* list:{&bays_,&candidates_})for(const auto& b:*list)total+=b.bytes+b.scalarBytes+b.scratchBytes+(b.metadata?32*sizeof(uint32_t):0);return total;}
 void releaseGL()noexcept override{for(auto& b:bays_)releaseBay(b);for(auto& b:candidates_)releaseBay(b);for(const auto& entry:programs_)if(entry.second.name)glDeleteProgram(entry.second.name);programs_.clear();asynchronous_=false;}
};
 }
std::string gpuNativeModSource(int id) {
 const auto* mod=iso_native_definition(id);if(!mod)throw std::runtime_error("Missing native Mod definition");
 const auto idea=std::to_string(mod->idea);std::string specialized=source;
 const std::string declaration="uniform int idea,";const auto position=specialized.find(declaration);
 if(position==std::string::npos)throw std::runtime_error("Native Mod specialization marker missing");
 specialized.replace(position,declaration.size(),"const int idea="+idea+";\n"+"uniform int ");
 specialized.insert(specialized.find('\n')+1,"#define ISO_NATIVE_ID "+idea+"\n");return specialized;
}
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
// The standalone checker uses exactly the program builder used on first use.
// Requires a current compute context. No frame, bay state or cache is created.
void checkNativeModProgram(int id, unsigned bay) {
    const auto* mod = iso_native_definition(id);
    if (!mod || !gpuNativeModSupported(id) || bay >= 3)
        throw std::runtime_error("Invalid native Mod or bay for qualification");
    glDeleteProgram(build(*mod, bay));
}
#endif
bool gpuNativeModSupported(int id) noexcept {
 // Admission is explicit: a future CPU catalog addition must not silently
 // become GPU-supported before its implementation and differential gate.
 static constexpr std::array<int,91> admitted{{
  101,102,103,104,105,106,107,108,109,111,112,113,115,
  116,117,118,119,121,122,124,126,127,130,131,132,136,
  139,140,141,142,143,144,145,146,148,149,150,151,152,
  153,154,155,156,157,158,159,160,161,162,163,165,166,
  167,168,169,170,171,172,173,174,175,176,177,178,179,
  180,181,184,185,187,188,189,190,191,193,194,196,198,
  199,200,202,203,204,205,206,207,208,209,210,211,225,
 }};
 return std::binary_search(admitted.begin(),admitted.end(),id);
}
std::unique_ptr<GpuModProvider> createGpuNativeModProvider(){return std::make_unique<Native>();}
}

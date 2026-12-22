// Metal execution of the existing codec schedules, with an IOSurface bridge
// for Resolume's OpenGL FFGL textures. No picture/vector readback is performed.
#import <Foundation/Foundation.h>
#import <CommonCrypto/CommonDigest.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <OpenGL/CGLIOSurface.h>
#include <OpenGL/CGLRenderers.h>
#include "MetalDevice.hpp"
#include "../GpuFailure.hpp"
#include "../RefreshVariant.hpp"
#include "../GpuOptimizationLog.hpp"
#include "MetalComputeAPI.hpp"
#include "MetalShaderRegistry.hpp"
#include "MetalEpzs.hpp"
#include "MetalVariants.hpp"
#include "MetalProfile.hpp"
#include "MetalFlow.hpp"
#include "MetalShaderValidation.hpp"
#include "MetalProgramMetadata.hpp"
#include "../mods/GpuModCompiler.hpp"
#include "../mods/GpuModTrace.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace iso::metal {
namespace {
thread_local Device::Impl* current = nullptr;
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
thread_local DispatchObserver dispatchObserver=nullptr;
thread_local void* dispatchObserverUser=nullptr;
#endif
// Read and invalidated only by the frame owner. The compiler thread never
// dereferences this token: it retains just a Metal device and immutable Shader.
struct ModOwnerToken {
    Device::Impl* owner=nullptr;
    std::uint64_t generation=0;
    std::atomic<bool> valid{true};
    std::atomic<std::uint64_t> builds{0};
};
std::atomic<std::uint64_t> nextModOwnerGeneration{1};
std::string message(NSError* error, const char* fallback) {
    const char* text = error ? [[error localizedDescription] UTF8String] : nullptr;
    return text ? text : fallback;
}
GpuFailure commandFailure(NSError* error) {
    return error && [error.domain isEqualToString:MTLCommandBufferErrorDomain] &&
           error.code==MTLCommandBufferErrorOutOfMemory ? GpuFailure::Memory : GpuFailure::Processing;
}
// Immutable builder shared by codec qualification and the dedicated Mod worker.
// It does not enter Scope or touch adapter handles, command buffers, IOSurfaces,
// live buffer maps or the owner-side pipeline cache.
id<MTLComputePipelineState> buildPipeline(id<MTLDevice> device, const Shader& shader) {
    @autoreleasepool {
        validateShaderBindings(shader);
        MTLCompileOptions* options=[MTLCompileOptions new];
        options.fastMathEnabled=NO;
        options.languageVersion=(epzs::usesSimd(shader)||variants::simd(shader))?MTLLanguageVersion2_3:MTLLanguageVersion2_2;
        NSError* problem=nil;
        NSString* text=[[NSString alloc] initWithUTF8String:shader.msl];
        id<MTLLibrary> library=[device newLibraryWithSource:text options:options error:&problem];
        if(!library)throw GpuFault(GpuFailure::Shader,std::string(shader.name)+": "+message(problem,"Metal source compilation failed"));
        id<MTLFunction> function=[library newFunctionWithName:@"main0"];
        if(!function)throw GpuFault(GpuFailure::Shader,std::string(shader.name)+": missing Metal entry point");
        problem=nil;
        id<MTLComputePipelineState> pipeline=[device newComputePipelineStateWithFunction:function error:&problem];
        if(!pipeline)throw GpuFault(GpuFailure::Shader,std::string(shader.name)+": "+message(problem,"Metal pipeline creation failed"));
        const uint64_t local=uint64_t(shader.localSize[0])*shader.localSize[1]*shader.localSize[2];
        const auto maximum=device.maxThreadsPerThreadgroup;
        if(!local || local>pipeline.maxTotalThreadsPerThreadgroup ||
           shader.localSize[0]>maximum.width || shader.localSize[1]>maximum.height ||
           shader.localSize[2]>maximum.depth || pipeline.staticThreadgroupMemoryLength>device.maxThreadgroupMemoryLength)
            throw GpuFault(GpuFailure::Shader,std::string(shader.name)+": workgroup exceeds Metal pipeline limit");
        if(variants::simd(shader) && (pipeline.threadExecutionWidth!=32 ||
           !([device supportsFamily:MTLGPUFamilyApple7] || [device supportsFamily:MTLGPUFamilyMac2])))
            throw std::runtime_error("Metal variant needs a confirmed SIMD width of 32");
        return pipeline;
    }
}
bool isModShader(const Shader& shader) noexcept {
    return shader.name && std::strncmp(shader.name,"mods/",5)==0;
}
// Cache only registry-backed, built-in devices within a retained CGL lifetime.
// Removable GPUs and the registry-less single-device fallback are re-enumerated;
// neither has a stable device-list lifetime that this local cache can establish.
struct DeviceMatchCache {
    CGLContextObj context=nullptr;
    CGLPixelFormatObj format=nullptr;
    GLint screen=0,screenMask=0,rendererID=0;
    id<MTLDevice> device=nil;
    void clear() noexcept {context=nullptr;format=nullptr;device=nil;}
};
id<MTLDevice> matchingDevice(CGLContextObj context,DeviceMatchCache* cache=nullptr) {
    if (!context) {if(cache)cache->clear();return nil;}
    GLint screen = 0, screenMask = 0, rendererID = 0;
    const auto format=CGLGetPixelFormat(context);
    if (CGLGetVirtualScreen(context, &screen) != kCGLNoError ||
        CGLDescribePixelFormat(format, screen, kCGLPFADisplayMask, &screenMask) != kCGLNoError ||
        CGLGetParameter(context, kCGLCPCurrentRendererID, &rendererID) != kCGLNoError) {
        if(cache)cache->clear();return nil;
    }
    if(cache&&cache->device&&cache->context==context&&cache->format==format&&
       cache->screen==screen&&cache->screenMask==screenMask&&cache->rendererID==rendererID)
        return cache->device;
    if(cache)cache->clear();
    CGLRendererInfoObj info = nullptr;
    GLint count = 0;
    uint64_t registryID = 0;
    if (CGLQueryRendererInfo(static_cast<GLuint>(screenMask), &info, &count) == kCGLNoError) {
        for (GLint i = 0; i < count; ++i) {
            GLint rid = 0, low = 0, high = 0;
            if (CGLDescribeRenderer(info, i, kCGLRPRendererID, &rid) != kCGLNoError ||
                (rid & kCGLRendererIDMatchingMask) != (rendererID & kCGLRendererIDMatchingMask)) continue;
            if (CGLDescribeRenderer(info, i, kCGLRPRegistryIDLow, &low) == kCGLNoError &&
                CGLDescribeRenderer(info, i, kCGLRPRegistryIDHigh, &high) == kCGLNoError)
                registryID = (uint64_t(static_cast<uint32_t>(high)) << 32) | static_cast<uint32_t>(low);
            if (registryID) break;
        }
        CGLDestroyRendererInfo(info);
    }
    NSArray<id<MTLDevice>>* devices = MTLCopyAllDevices();
    for (id<MTLDevice> device in devices)
        if (registryID && device.registryID == registryID) {
            if(cache&&!device.removable) {
                cache->context=context;cache->format=format;cache->screen=screen;
                cache->screenMask=screenMask;cache->rendererID=rendererID;cache->device=device;
            }
            return device;
        }
    // Older/virtualized drivers sometimes do not expose a registry ID. With
    // one GPU there is no ambiguous cross-device choice; surface creation must
    // still succeed. Never silently choose a different GPU on dual-GPU Macs.
    return !registryID && devices.count == 1 ? devices[0] : nil;
}
struct BridgeState {
    GLint readFbo=0, drawFbo=0, active=0, rectangle=0, texture2d=0, unpack=0;
    GLboolean scissor=0, srgb=0, dither=0;
    BridgeState() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&readFbo);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&drawFbo);
        glGetIntegerv(GL_ACTIVE_TEXTURE,&active); glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE,&rectangle);
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture2d);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&unpack);
        scissor=glIsEnabled(GL_SCISSOR_TEST);srgb=glIsEnabled(GL_FRAMEBUFFER_SRGB);dither=glIsEnabled(GL_DITHER);
        glDisable(GL_SCISSOR_TEST);glDisable(GL_FRAMEBUFFER_SRGB);glDisable(GL_DITHER);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
    }
    ~BridgeState() {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,GLuint(readFbo));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(drawFbo));
        glBindTexture(GL_TEXTURE_RECTANGLE,GLuint(rectangle));glBindTexture(GL_TEXTURE_2D,GLuint(texture2d));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,GLuint(unpack));glActiveTexture(GLenum(active));
        if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
        if(srgb)glEnable(GL_FRAMEBUFFER_SRGB);else glDisable(GL_FRAMEBUFFER_SRGB);
        if(dither)glEnable(GL_DITHER);else glDisable(GL_DITHER);
    }
};
// The FFGL wrapper separates errors present on entry. Inside the bridge a
// pending error is a local failure, including a failed bind that left an
// unrelated but complete framebuffer current. Do not blit in either case.
void checkBridgeTargets(const char* stage, GLuint readFbo, GLuint drawFbo, int w, int h) {
    const GLenum readStatus=glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
    const GLenum drawStatus=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    const GLenum code=glGetError();
    if(code==GL_NO_ERROR && readFbo && drawFbo &&
       readStatus==GL_FRAMEBUFFER_COMPLETE && drawStatus==GL_FRAMEBUFFER_COMPLETE)return;
    char detail[256];
    std::snprintf(detail,sizeof(detail),
        "Metal GL stage=%s code=%u size=%dx%d expectedRead=%u readStatus=0x%04X expectedDraw=%u drawStatus=0x%04X",
        stage,code,w,h,readFbo,readStatus,drawFbo,drawStatus);
    throw GpuFault(code==GL_OUT_OF_MEMORY ? GpuFailure::Memory : GpuFailure::Transfer,detail);
}

void checkBridgeError(const char* stage) {
    const GLenum code=glGetError();
    if(code!=GL_NO_ERROR)
        throw GpuFault(code==GL_OUT_OF_MEMORY ? GpuFailure::Memory : GpuFailure::Transfer,std::string("Metal GL stage=")+stage+" code="+std::to_string(code));
}

struct SharedSurface {
    IOSurfaceRef surface=nullptr;
    id<MTLTexture> texture=nil;
    GLuint glTexture=0, fbo=0;
    void release(bool currentContext) noexcept {
        texture=nil;
        if(currentContext){if(fbo)glDeleteFramebuffers(1,&fbo);if(glTexture)glDeleteTextures(1,&glTexture);}
        if(surface)CFRelease(surface);
        surface=nullptr;glTexture=fbo=0;
    }
};
struct Buffer { id<MTLBuffer> object=nil; std::size_t size=0; };
struct Texture { id<MTLTexture> object=nil; int width=0,height=0; bool imported=false; };
struct ShaderObject { const Shader* descriptor=nullptr; std::string source,error; bool compiled=false; };
struct Program {
    const Shader* descriptor=nullptr;
    id<MTLComputePipelineState> pipeline=nil;
    std::vector<uint8_t> uniforms;
    std::vector<GLint> textureUnits;
    ProgramLocations locations;
    std::string error;
    bool linked=false;
};
struct Binding { GLuint name=0; std::size_t offset=0,size=0; };
struct ImageBinding { GLuint name=0; GLint level=0,layer=0; GLboolean layered=GL_FALSE; GLenum access=GL_READ_ONLY,format=GL_R8; };
struct Sampler { GLint min=GL_NEAREST,mag=GL_NEAREST,wrapS=GL_CLAMP_TO_EDGE,wrapT=GL_CLAMP_TO_EDGE; id<MTLSamplerState> object=nil; };
void copyLog(const std::string& text, GLsizei capacity, GLsizei* length, GLchar* out) {
    const auto n=capacity>0?std::min(text.size(),std::size_t(capacity-1)):0;
    if(out&&capacity>0){std::memcpy(out,text.data(),n);out[n]=0;}
    if(length)*length=GLsizei(n);
}
} // namespace

struct Device::Impl {
    CGLContextObj owner=nullptr;
    mutable DeviceMatchCache deviceMatch;
    uint64_t registryID=0;
    id<MTLDevice> device=nil;
    std::shared_ptr<ModOwnerToken> modOwner;
    bool asyncModsEnabled=false;
    id<MTLCommandQueue> queue=nil;
    id<MTLCommandBuffer> command=nil;
    id<MTLComputeCommandEncoder> compute=nil;
    Device::SubmissionStats submissions{};
    Device::RefreshSelection refreshSelection{};
    bool refreshUsesDefault=false;
    const Shader* selectedRefresh=nullptr;
    std::string renderer;
    std::unordered_map<GLuint,Buffer> buffers;
    std::unordered_map<GLuint,Texture> textures;
    std::unordered_map<GLuint,ShaderObject> shaders;
    std::unordered_map<GLuint,Program> programs;
    std::unordered_map<GLuint,Sampler> samplers;
    std::unordered_map<const Shader*,id<MTLComputePipelineState>> pipelines;
    std::array<GLuint,4> generic{};
    std::array<Binding,16> storage{};
    std::array<GLuint,16> textureUnits{},samplerUnits{};
    std::array<ImageBinding,16> images{};
    GLuint next=1,program=0,unit=0;
    GLenum error=GL_NO_ERROR;
    SharedSurface inputSurface,outputSurface,otherInput,otherOutput;
    GLsync retire=nullptr,otherRetire=nullptr;
    uint64_t bridgeGeneration=0,leaseGeneration=0,otherGeneration=0;
    GLuint otherInputID=0,otherOutputID=0;
    bool twoSlots=false;
    // Current pair is the GL writer. The other pair is reserved for Metal
    // until its retained command completes. GL reads a completed pair into
    // outputGL before enqueuing the next input blit for that same pair.
    bool deferred=false,flightActive=false,staged=false;
    GLsync inputFence=nullptr;
    id<MTLCommandBuffer> flight=nil;
    void cancelInput(bool correct) noexcept {
        if(correct && inputFence)glDeleteSync(inputFence);
        inputFence=nullptr;staged=false;
    }
    void releaseSpare(bool correct){
        otherInput.release(correct);otherOutput.release(correct);
        if(correct && retire)glDeleteSync(retire);
        if(correct && otherRetire)glDeleteSync(otherRetire);
        retire=otherRetire=nullptr;
        if(otherInputID)textures.erase(otherInputID);
        if(otherOutputID)textures.erase(otherOutputID);
        otherInputID=otherOutputID=0;twoSlots=false;
    }
    void rotateBridge(){
        if(!twoSlots)return;
        if(otherGeneration!=bridgeGeneration)throw GpuFault(GpuFailure::Transfer,"Expired Metal bridge slot");
        if(otherRetire){
            // Never present an older generation to reduce the wait. Keep
            // codec submissions serial even in the two-slot experiment.
            const GLenum ready=glClientWaitSync(otherRetire,GL_SYNC_FLUSH_COMMANDS_BIT,0);
            if(ready!=GL_ALREADY_SIGNALED && ready!=GL_CONDITION_SATISFIED)glFinish();
            glDeleteSync(otherRetire);otherRetire=nullptr;
        }
        std::swap(inputSurface,otherInput);std::swap(outputSurface,otherOutput);
        std::swap(inputHandle,otherInputID);std::swap(outputHandle,otherOutputID);
        std::swap(retire,otherRetire);
    }
    GLuint sourceFbo=0,outputFbo=0,outputGL=0,inputHandle=0,outputHandle=0;
    bool frameOpen=false;
    ShaderProfile shaderMode=ShaderProfile::Reference;
    int width=0,height=0;
#include "MetalTrace.inc"
    explicit Impl() {
        trace.setup();
        @autoreleasepool {
            owner=CGLGetCurrentContext(); device=matchingDevice(owner,&deviceMatch);
            if(!device)throw GpuFault(GpuFailure::Initialization,"No Metal device matches Resolume's OpenGL renderer");
            if(device.maxThreadsPerThreadgroup.width<256 || device.maxBufferLength<128u*1024u*1024u)
                throw GpuFault(GpuFailure::Initialization,"Metal device lacks required workgroup or buffer capacity");
            registryID=device.registryID;
            if(trace.enabled){
                std::fprintf(stderr,"ISO_CAPS sets=%lu dispatch=%d stage=%d\n",(unsigned long)device.counterSets.count,
                    int([device supportsCounterSampling:MTLCounterSamplingPointAtDispatchBoundary]),
                    int([device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]));
                for(id<MTLCounterSet> set in device.counterSets)
                    std::fprintf(stderr,"ISO_COUNTER_SET %s\n",set.name.UTF8String);
            }
            const char* idOverride=std::getenv("ISO_METAL_REFERENCE_DEVICE");
            char* end=nullptr;
            const auto match=idOverride?std::strtoull(idOverride,&end,16):0;
            const bool referenceDevice=idOverride && end!=idOverride && !*end && match==registryID;
            shaderMode=shaderProfile(std::getenv("ISO_METAL_PROFILE"),referenceDevice);
            GpuOptimizationLog::select("Shader profile",shaderMode==ShaderProfile::Reference?"reference":
                shaderMode==ShaderProfile::Candidate?"candidate":shaderMode==ShaderProfile::Release?"release":"baseline");
            std::fprintf(stderr,"ISO_PROFILE device=%016llx selected=%s\n",(unsigned long long)registryID,
                shaderMode==ShaderProfile::Reference?"reference":shaderMode==ShaderProfile::Candidate?"candidate":
                shaderMode==ShaderProfile::Release?"release":"baseline");
            modOwner=std::make_shared<ModOwnerToken>();
            modOwner->owner=this;
            modOwner->generation=nextModOwnerGeneration.fetch_add(1,std::memory_order_relaxed);
            queue=[device newCommandQueue];
            if(!queue)throw GpuFault(GpuFailure::Initialization,"Cannot create the Metal command queue");
            renderer=std::string("Metal: ")+[[device name] UTF8String];
            const char* refreshVariant=std::getenv("ISO_METAL_REFRESH_VARIANT");
            const auto request=refreshVariantRequest(refreshVariant);
            refreshUsesDefault=refreshVariant==nullptr;
            refreshSelection.requestedParallel=request==RefreshVariant::Parallel;
            if(request==RefreshVariant::Invalid)
                refreshSelection.reason="reference: unknown ISO_METAL_REFRESH_VARIANT; expected reference or parallel";
            else if(request==RefreshVariant::Reference)
                refreshSelection.reason="reference: explicit override";
            CGLRetainContext(owner);
        }
    }
    ~Impl() {
        if(modOwner){modOwner->valid.store(false,std::memory_order_release);modOwner->owner=nullptr;}
        // Async frames are explicitly committed by finishFrame. A partially
        // encoded failed frame must never be committed by cleanup.
        if(deferred){endCompute();command=nil;}
        else {try { drain(); } catch (...) {}}
        const bool correct=CGLGetCurrentContext()==owner;
        // A committed command can outlive the instance on final host removal.
        // commands() uses commandBuffer (retainedReferences=YES), so Metal
        // keeps its referenced resources alive. No callback captures the
        // owner and no IOSurface is recycled after removal. Never wait here.
        flight=nil;
        cancelInput(correct);
        // Async format retirement already polled the owning GL fence.
        // The blocking fallback belongs only to the synchronous experiment.
        if(twoSlots && correct && !deferred)glFinish();
        releaseSpare(correct);
        inputSurface.release(correct);outputSurface.release(correct);
        if(correct){if(sourceFbo)glDeleteFramebuffers(1,&sourceFbo);if(outputFbo)glDeleteFramebuffers(1,&outputFbo);if(outputGL)glDeleteTextures(1,&outputGL);}
        if(owner)CGLReleaseContext(owner);
    }
    GLuint handle(){if(next==std::numeric_limits<GLuint>::max())throw std::runtime_error("Metal resource handle limit");return next++;}
    void checkContext() const {
        if(CGLGetCurrentContext()!=owner)throw std::runtime_error("Metal instance used from a different OpenGL context");
        id<MTLDevice> activeDevice=matchingDevice(owner,&deviceMatch);
        if(!activeDevice||activeDevice.registryID!=registryID)
            throw std::runtime_error("OpenGL renderer changed; Reset Mosh to recreate the Metal device");
    }
    id<MTLCommandBuffer> commands() {
        if(!command){command=[queue commandBuffer];if(!command)throw std::runtime_error("Cannot allocate Metal commands");command.label=@"ISO DataMosh compute frame";}
        return command;
    }
    void endCompute() {
        if(compute){auto ended=compute;compute=nil;[ended endEncoding];}
    }
    id<MTLComputeCommandEncoder> computeCommands() {
        if(!compute) {
            // The ordinary factory is serial. All resources are directly bound
            // and tracked; dependent dispatches therefore retain write visibility.
            compute=[commands() computeCommandEncoder];
            if(!compute)throw std::runtime_error("Cannot encode Metal compute work");
            compute.label=@"ISO DataMosh serial compute";++submissions.computeEncoders;
        }
        return compute;
    }
    id<MTLBlitCommandEncoder> blitCommands(const char* failure) {
        endCompute();
        auto encoder=[commands() blitCommandEncoder];
        if(!encoder)throw std::runtime_error(failure);
        ++submissions.blitEncoders;return encoder;
    }
    void drain() {
        @autoreleasepool {
            endCompute();
            if(!command)return;
            id<MTLCommandBuffer> submitted=command;command=nil;
            ++submissions.commandBuffers;
            if(trace.active)trace.commit(submitted);
            else {[submitted commit];[submitted waitUntilCompleted];}
            if(submitted.status!=MTLCommandBufferStatusCompleted)
                throw GpuFault(commandFailure(submitted.error),std::string("Metal command failed: ")+message(submitted.error,"unknown GPU error"));
        }
    }
    id<MTLComputePipelineState> compile(const Shader& shader, bool qualification=false) {
        auto found=pipelines.find(&shader);if(found!=pipelines.end())return found->second;
        // A requested Mod must first be prepared by the isolated compiler. A
        // missed handoff is a rejected candidate, never an inline driver call.
        if(asyncModsEnabled&&isModShader(shader)&&!qualification)
            throw GpuFault(GpuFailure::Shader,std::string(shader.name)+": Mod pipeline is not prepared");
        if(isModShader(shader))modOwner->builds.fetch_add(1,std::memory_order_relaxed);
        auto pipeline=buildPipeline(device,shader);
        pipelines.emplace(&shader,pipeline);return pipeline;
    }
    const Shader* preferredFlow(const Shader* reference) const {
        const auto* optimized=flow::tiled(reference);
        if(!optimized)return reference;
        const char* mode=selectOption(shaderMode,std::getenv("ISO_METAL_FLOW_DECOMPOSE"),"tiled","tiled");
        return !std::strcmp(mode,"tiled") ? optimized : reference;
    }
    const Shader* selectFlow(const Shader* reference) {
        const auto* proposed=preferredFlow(reference);
        if(proposed==reference)return reference;
        try {
            compile(*proposed);
            GpuOptimizationLog::select("Flow Decompose","tiled");
            return proposed;
        }catch(const std::exception& e){
            GpuOptimizationLog::reject("Flow Decompose","tiled",e.what());
            GpuOptimizationLog::select("Flow Decompose","reference");
            return reference;
        }
    }
    std::unordered_map<const Shader*,const Shader*> epzsPrograms;
    const Shader* selectEpzs(const Shader* reference) {
        const auto* profile=epzs::lookup(reference);
        if(!profile)return reference;
        const auto found=epzsPrograms.find(reference);
        if(found!=epzsPrograms.end())return found->second;
        const char* feature=profile->mpeg4?"MPEG-4 Part 2 EPZS":"MPEG-2 EPZS";
        const char* setting=std::getenv(profile->mpeg4?"ISO_METAL_MPEG4_EPZS":"ISO_METAL_MPEG2_EPZS");
        const bool forceReference=shaderMode==ShaderProfile::Reference;
        const auto mode=forceReference?epzs::Mode::Reference:epzs::requested(setting);
        if(profile->mpeg4 && !forceReference && !std::strcmp(reference->name,"mpeg4/live_epzs_lean_32.comp")){
            const auto step=experiment("ISO_METAL_SEARCH_STEP","off");
            if(step=="reduce" || step=="pixels" || step=="half"){
                const auto& test=variants::get(("search_"+step).c_str());
                try{
                    compile(test);epzsPrograms.emplace(reference,&test);
                    GpuOptimizationLog::select(feature,test.name);
                    std::fprintf(stderr,"ISO_EPZS Metal selected=%s\n",test.name);
                    return &test;
                }catch(const std::exception& e){GpuOptimizationLog::reject(feature,test.name,e.what());std::fprintf(stderr,"ISO_EPZS step rejected=%s\n",e.what());}
            }
        }
        const bool supported=[device supportsFamily:MTLGPUFamilyApple7] || [device supportsFamily:MTLGPUFamilyMac2];
        auto choice=epzs::select(*profile,mode,supported,[this](const Shader& shader) {
            auto pipeline=compile(shader);
            return pipeline.threadExecutionWidth;
        });
        if(profile->mpeg4 && choice.program!=reference && !std::strcmp(reference->name,"mpeg4/live_epzs_lean_32.comp")){
            const auto step=experiment("ISO_METAL_SEARCH_STEP","off");
            if(step=="interior" || step=="diamond" || step=="combined"){
                const auto key="search_"+step+(choice.program==&profile->simd?"_simd":"_shared");
                const auto& test=variants::get(key.c_str());
                try{
                    compile(test);epzsPrograms.emplace(reference,&test);
                    GpuOptimizationLog::select(feature,test.name);
                    std::fprintf(stderr,"ISO_EPZS Metal selected=%s device=%s\n",test.name,renderer.c_str());
                    return &test;
                }catch(const std::exception& e){GpuOptimizationLog::reject(feature,test.name,e.what());std::fprintf(stderr,"ISO_EPZS step rejected=%s\n",e.what());}
            }
        }
        if(profile->mpeg4 && !std::strcmp(reference->name,"mpeg4/live_epzs_lean_32.comp") &&
           experiment("ISO_METAL_COUNTERS","0")=="1" && choice.program!=reference){
            const auto& counted=variants::get(choice.program==&profile->simd?"search_count_simd":"search_count_shared");
            try {
                compile(counted);
                GpuOptimizationLog::select(feature,counted.name);
                std::fprintf(stderr,"ISO_EPZS Metal selected=%s device=%s\n",counted.name,renderer.c_str());
                epzsPrograms.emplace(reference,&counted);
                return &counted;
            }catch(const std::exception& e){
                GpuOptimizationLog::reject(feature,counted.name,e.what());
                std::fprintf(stderr,"ISO_COUNTER rejected=%s error=%s\n",counted.name,e.what());
            }
        }
        if ((choice.program==reference && mode!=epzs::Mode::Reference) ||
            (choice.program==&profile->shared && mode==epzs::Mode::Automatic))
            GpuOptimizationLog::reject(feature,mode==epzs::Mode::Invalid?"override":
                mode==epzs::Mode::Shared?"shared":"SIMD",supported?choice.reason.c_str():"unsupported GPU family");
        compile(*choice.program);
        GpuOptimizationLog::select(feature,epzs::label(*profile,choice.program));
        epzsPrograms.emplace(reference,choice.program);
        std::fprintf(stderr,"ISO_EPZS Metal %s selected=%s device=%s reason=%s\n",
            reference->name,epzs::label(*profile,choice.program),renderer.c_str(),choice.reason.c_str());
        return choice.program;
    }
    const Shader* selectRefresh(const Shader* reference) {
        if(!reference||!reference->name||std::strcmp(reference->name,"common/refresh_analysis"))return reference;
        if(refreshSelection.resolved)return selectedRefresh;
        selectedRefresh=reference;
        if(refreshSelection.requestedParallel) {
            try {
                const auto* candidate=refreshAnalysisParallelShader();
                if(!candidate)throw std::runtime_error("parallel descriptor is missing");
                // buildPipeline checks compiled threadgroup memory and thread
                // limits before any dispatch. The cache is per Metal device.
                auto pipeline=compile(*candidate);
                refreshSelection.staticThreadgroupBytes=pipeline.staticThreadgroupMemoryLength;
                selectedRefresh=candidate;refreshSelection.selectedParallel=true;
                refreshSelection.reason=refreshUsesDefault?"parallel: default, pipeline limits passed":
                    "parallel: explicit override, pipeline limits passed";
            } catch(const std::exception& error) {
                refreshSelection.reason=std::string("reference fallback: ")+error.what();
            }
        }
        refreshSelection.resolved=true;
        if(!refreshSelection.selectedParallel && (refreshSelection.requestedParallel ||
            refreshSelection.reason.find("unknown")!=std::string::npos))
            GpuOptimizationLog::reject("Detect Cut","parallel",refreshSelection.reason.c_str());
        GpuOptimizationLog::select("Detect Cut",refreshSelection.selectedParallel?"parallel":"reference");
        std::fprintf(stderr,"ISO DataMosh Metal refresh selected=%s requested=%s device=%s reason=%s\n",
                     refreshSelection.selectedParallel?"parallel":"reference",
                     refreshSelection.requestedParallel?"parallel":"reference",renderer.c_str(),refreshSelection.reason.c_str());
        return selectedRefresh;
    }
    GLuint& target(GLenum name) {
        switch(name){case GL_SHADER_STORAGE_BUFFER:return generic[0];case GL_COPY_READ_BUFFER:return generic[1];case GL_COPY_WRITE_BUFFER:return generic[2];case GL_PIXEL_UNPACK_BUFFER:return generic[3];default:throw std::runtime_error("Unsupported private Metal buffer target");}
    }
    Buffer& buffer(GLenum name) {
        auto i=buffers.find(target(name));if(i==buffers.end())throw std::runtime_error("Metal buffer is not allocated");return i->second;
    }
    void range(const Buffer& b,GLintptr offset,GLsizeiptr size) {
        if(offset<0||size<0||uint64_t(offset)>b.size||uint64_t(size)>b.size-uint64_t(offset))
            throw std::runtime_error("Metal buffer range exceeds allocation");
    }
    void upload(Buffer& b,std::size_t offset,std::size_t bytes,const void* data) {
        @autoreleasepool {
            if(!bytes)return;
            if(!data)throw std::runtime_error("Null Metal buffer upload");
            id<MTLBuffer> staging=[device newBufferWithBytes:data length:bytes options:MTLResourceStorageModeShared];
            if(!staging)throw GpuFault(GpuFailure::Memory,"Cannot allocate Metal upload staging");
            if(trace.active)trace.copyBytes+=bytes;
            auto encoder=blitCommands("Cannot encode Metal buffer upload");
            @try {[encoder copyFromBuffer:staging sourceOffset:0 toBuffer:b.object destinationOffset:offset size:bytes];}
            @finally {[encoder endEncoding];}
        }
    }
    void createSurface(SharedSurface& shared,int w,int h) {
        @autoreleasepool {
            const std::size_t row=IOSurfaceAlignProperty(kIOSurfaceBytesPerRow,std::size_t(w)*4);
            NSDictionary* properties=@{(__bridge NSString*)kIOSurfaceWidth:@(w),
                (__bridge NSString*)kIOSurfaceHeight:@(h),(__bridge NSString*)kIOSurfaceBytesPerElement:@4,
                (__bridge NSString*)kIOSurfaceBytesPerRow:@(row),(__bridge NSString*)kIOSurfaceAllocSize:@(row*std::size_t(h)),
                (__bridge NSString*)kIOSurfacePixelFormat:@(0x42475241u)}; // BGRA
            shared.surface=IOSurfaceCreate((__bridge CFDictionaryRef)properties);
            if(!shared.surface)throw GpuFault(GpuFailure::Memory,"Cannot allocate shared IOSurface");
            auto* descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
            // Shared textures are supported by Apple GPUs. Intel/AMD GPUs
            // require managed IOSurface textures even when their buffers use
            // shared storage. Both APIs use the GPU view of this same surface;
            // no CPU mapping or GPU-to-CPU synchronization is requested.
            descriptor.storageMode=[device supportsFamily:MTLGPUFamilyApple1] ? MTLStorageModeShared : MTLStorageModeManaged;
            descriptor.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsageRenderTarget;
            shared.texture=[device newTextureWithDescriptor:descriptor iosurface:shared.surface plane:0];
            if(!shared.texture)throw GpuFault(GpuFailure::Transfer,"Metal cannot open the OpenGL IOSurface");
            glGenTextures(1,&shared.glTexture);glBindTexture(GL_TEXTURE_RECTANGLE,shared.glTexture);
            glTexParameteri(GL_TEXTURE_RECTANGLE,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_RECTANGLE,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_RECTANGLE,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_RECTANGLE,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            const auto result=CGLTexImageIOSurface2D(owner,GL_TEXTURE_RECTANGLE,GL_RGBA8,w,h,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,shared.surface,0);
            if(result!=kCGLNoError)throw GpuFault(GpuFailure::Transfer,std::string("OpenGL cannot bind IOSurface: ")+CGLErrorString(result));
            glGenFramebuffers(1,&shared.fbo);glBindFramebuffer(GL_FRAMEBUFFER,shared.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_RECTANGLE,shared.glTexture,0);
            glReadBuffer(GL_COLOR_ATTACHMENT0);glDrawBuffer(GL_COLOR_ATTACHMENT0);
            checkBridgeTargets("surface-allocation",shared.fbo,shared.fbo,w,h);
        }
    }
    void bridgeSize(int w,int h) {
        if(w==width&&h==height&&inputSurface.texture&&outputSurface.texture&&outputGL&&inputHandle&&outputHandle)return;
        if(w<16||h<16||w>8192||h>8192||(w&1)||(h&1)||uint64_t(w)*h>16u*1024u*1024u)
            throw std::runtime_error("Invalid Metal codec dimensions");
        if(flight || inputFence)throw std::runtime_error("Metal resize before retirement");
        drain();
        // Async resize is entered only after the owner's GL retirement fence.
        if(!deferred)glFinish();
        releaseSpare(true);++bridgeGeneration;
        inputSurface.release(true);outputSurface.release(true);
        if(inputHandle)textures.erase(inputHandle);inputHandle=0;
        if(outputHandle)textures.erase(outputHandle);outputHandle=0;
        frameOpen=false;
        if(outputGL)glDeleteTextures(1,&outputGL);outputGL=0;
        if(!sourceFbo)glGenFramebuffers(1,&sourceFbo);if(!outputFbo)glGenFramebuffers(1,&outputFbo);
        createSurface(inputSurface,w,h);createSurface(outputSurface,w,h);
        glGenTextures(1,&outputGL);glBindTexture(GL_TEXTURE_2D,outputGL);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER,outputFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,outputGL,0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);glDrawBuffer(GL_COLOR_ATTACHMENT0);
        checkBridgeTargets("presentation-allocation",outputFbo,outputFbo,w,h);
        inputHandle=handle();textures.emplace(inputHandle,Texture{inputSurface.texture,w,h,true});
        outputHandle=handle();textures.emplace(outputHandle,Texture{outputSurface.texture,w,h,true});
        width=w;height=h;
        if(deferred || experiment("ISO_METAL_SLOTS","1")=="2"){
            try {
                createSurface(otherInput,w,h);createSurface(otherOutput,w,h);
                otherInputID=handle();textures.emplace(otherInputID,Texture{otherInput.texture,w,h,true});
                otherOutputID=handle();textures.emplace(otherOutputID,Texture{otherOutput.texture,w,h,true});
                otherGeneration=bridgeGeneration;twoSlots=true;
                std::fprintf(stderr,"ISO_BRIDGE_SLOTS count=2 generation=%llu\n",(unsigned long long)bridgeGeneration);
            }catch(const std::exception& e){
                releaseSpare(true);
                checkBridgeError("spare-surface-cleanup");
                if(deferred)throw;
                GpuOptimizationLog::reject("Bridge slots","two slots",e.what());
                std::fprintf(stderr,"ISO_BRIDGE_SLOTS fallback=1 reason=%s\n",e.what());
            }
        }
        GpuOptimizationLog::select("Bridge slots",twoSlots?"two":"one");
    }
};
std::string experiment(const char* key,const char* candidateValue,const char* releaseValue){
    if(!current)return "reference";
    if(current->deferred && !std::strcmp(key,"ISO_METAL_COUNTERS"))return "0";
    return selectOption(current->shaderMode,std::getenv(key),candidateValue,releaseValue);
}
const char* variantSource(const char* name){return variants::get(name).glsl;}
namespace {
// One compiler per Device generation. The producer owns no adapter handles;
// published pipelines move into the existing Device cache on the frame owner.
class MetalModCompiler final : public GpuModCompiler {
    using Clock=std::chrono::steady_clock;
    struct Work {
        GpuModProgramRequest request;
        const Shader* descriptor=nullptr;
        GpuModProgramState state=GpuModProgramState::Missing;
        id<MTLComputePipelineState> pipeline=nil;
        std::string error,attemptIdentity;
        std::uint64_t attemptedRetry=0,attemptedTraceSession=0,attemptedSerial=0;
        unsigned attemptedBay=0;
        int attemptedModId=0;
        bool demanded=false,taken=false,warned=false;
        Clock::time_point started{};
    };
    struct Publication {
        int key=0;
        const Shader* descriptor=nullptr;
        id<MTLComputePipelineState> pipeline=nil;
        std::uint64_t traceSession=0,requestSerial=0;
        unsigned bay=0;
        int modId=0;
    };
    std::shared_ptr<ModOwnerToken> owner_;
    const std::uint64_t generation_;
    const std::uint64_t registryID_;
    id<MTLDevice> device_=nil;
    std::map<int,Work> work_;
    std::map<int,GpuModProgramView> views_; // frame owner only
    std::map<int,std::uint64_t> invalidRetry_; // frame owner only
    std::vector<std::uint32_t> programs_; // frame owner only
    std::deque<std::string> diagnostics_;
    std::deque<std::string> ownerDiagnostics_; // bounded, owner-only publication events
    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;
    bool stopping_=false;
    std::string workerFailure_;
    std::atomic<bool> suspended_{true};
    unsigned nextBay_=0;

    void diagnostic(std::string text) {
        // Called with mutex held; never from inside a Metal driver call.
        if(diagnostics_.size()==64)diagnostics_.pop_front();
        diagnostics_.push_back(std::move(text));
    }
    void trace(const char* stage,const GpuModProgramRequest& request) noexcept {
        if(!gpuModTraceEnabled())return;
        try {diagnostic(gpuModTraceLine(stage,request.traceSession,
            request.bay,request.modId,request.requestSerial,0,request.key));}
        catch(...) {} // Optional telemetry cannot fail a requested pipeline.
    }
    static std::string identity(const GpuModProgramRequest& r) {
        return "B"+std::to_string(r.bay+1)+" "+r.label+" id="+std::to_string(r.modId)+
            " key="+std::to_string(r.key)+" request="+std::to_string(r.requestSerial);
    }
    bool queued() const noexcept {
        if(suspended_.load(std::memory_order_acquire)||!owner_->valid.load(std::memory_order_acquire))return false;
        for(const auto& item:work_)if(item.second.demanded&&item.second.state==GpuModProgramState::Queued)return true;
        return false;
    }
    auto nextWork() {
        // Shared gate/mix dependencies precede selected kernels. Rotate the
        // physical bay after each selected build to avoid rapid-input starvation.
        auto choice=work_.end();
        for(auto it=work_.begin();it!=work_.end();++it) {
            auto& w=it->second;
            if(!w.demanded||w.state!=GpuModProgramState::Queued)continue;
            if(it->first==GpuModMixKey||it->first==GpuModGateKey)return it;
            if(choice==work_.end()||((w.request.bay+3-nextBay_)%3)<((choice->second.request.bay+3-nextBay_)%3))choice=it;
        }
        if(choice!=work_.end())nextBay_=(choice->second.request.bay+1)%3;
        return choice;
    }
    void run() {
        for(;;) {
            GpuModProgramRequest request;
            const Shader* descriptor=nullptr;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock,[&]{return stopping_||queued();});
                if(stopping_)return;
                auto it=nextWork();
                if(it==work_.end())continue;
                auto& job=it->second;
                request=job.request;descriptor=job.descriptor;
                job.attemptedRetry=request.retryToken;
                job.attemptedTraceSession=request.traceSession;job.attemptedSerial=request.requestSerial;
                job.attemptedBay=request.bay;job.attemptedModId=request.modId;
                job.state=GpuModProgramState::Building;
                job.started=Clock::now();job.warned=false;job.attemptIdentity=identity(request);
                diagnostic("Metal Mod build started: "+job.attemptIdentity);
                trace("build-start",request);
            }
            id<MTLComputePipelineState> pipeline=nil;
            std::string error,flowRejection;
            const auto started=Clock::now();
            @autoreleasepool {
                // Deliberately no Scope, Device::Impl, CGL or command-buffer
                // access on this thread. All Objective-C temporaries are local.
                @try {
                    try {
                        if(current)throw std::runtime_error("Metal Mod compiler entered a live frame Scope");
                        owner_->builds.fetch_add(1,std::memory_order_relaxed);
                        try {
                            pipeline=buildPipeline(device_,*descriptor);
                        }catch(const std::exception& rejected) {
                            // Retry only the same Mod and source, still on the
                            // compiler worker. Publish descriptor and PSO together.
                            if(!flow::isTiled(*descriptor))throw;
                            const auto* original=findShader(request.source.data(),request.source.size());
                            if(flow::tiled(original)!=descriptor)throw;
                            flowRejection=rejected.what();
                            descriptor=original;
                            owner_->builds.fetch_add(1,std::memory_order_relaxed);
                            pipeline=buildPipeline(device_,*descriptor);
                        }
                    }
                    catch(const std::exception& problem){error=problem.what();}
                    catch(...){error="Unknown Metal Mod pipeline preparation failure";}
                } @catch(NSException* problem) {
                    const char* reason=[[problem reason] UTF8String];
                    error=reason?reason:"Metal pipeline preparation raised an exception";
                }
            }
            const auto milliseconds=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it=work_.find(request.key);
                if(it==work_.end())continue;
                auto& job=it->second;
                if(stopping_){job.pipeline=nil;return;}
                if(!flowRejection.empty())
                    diagnostic("Metal Flow Decompose tiled pipeline rejected, retrying reference: "+flowRejection);
                if(pipeline)job.descriptor=descriptor;
                job.pipeline=pipeline;
                job.error=std::move(error);job.taken=false;
                job.state=pipeline?GpuModProgramState::Waiting:GpuModProgramState::Failed;
                trace("build-end",request);
                diagnostic(std::string(pipeline?"Metal Mod build ready: ":"Metal Mod build failed: ")+
                    identity(request)+" elapsed_ms="+std::to_string(milliseconds)+
                    (job.error.empty()?"":" error="+job.error));
            }
        }
    }
    void workerFailed(const char* reason) noexcept {
        try {
            std::lock_guard<std::mutex> lock(mutex_);
            workerFailure_=std::string("Metal Mod compiler stopped: ")+(reason?reason:"unknown worker failure");
            for(auto& item:work_)if(item.second.state==GpuModProgramState::Building||item.second.state==GpuModProgramState::Queued) {
                item.second.state=GpuModProgramState::Failed;item.second.error=workerFailure_;
                item.second.attemptedRetry=item.second.request.retryToken;
            }
            diagnostic(workerFailure_);
        }catch(...) {} // Never allow an allocation failure to unwind a thread.
    }
    void reject(int key,const std::string& error) {
        auto& view=views_[key];view={GpuModProgramState::Failed,0,error};
    }
public:
    explicit MetalModCompiler(Device::Impl& owner)
        :owner_(owner.modOwner),generation_(owner.modOwner->generation),
         registryID_(owner.registryID),device_(owner.device) {
        programs_.reserve(94);
    }
    ~MetalModCompiler() override {
        // The engine retains this object across normal releaseGL/route changes.
        // Only final teardown joins an unavoidable driver operation.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_=true;
            for(auto& item:work_)item.second.demanded=false;
        }
        wake_.notify_one();
        if(thread_.joinable())thread_.join();
        if(owner_&&owner_->owner&&current==owner_->owner&&owner_->generation==generation_) {
            auto& owner=*owner_->owner;
            for(auto program:programs_){owner.programs.erase(program);if(owner.program==program)owner.program=0;}
        }
    }
    void setDemand(const std::vector<GpuModProgramRequest>& requests) override {
        if(!owner_||!owner_->owner||owner_->generation!=generation_)return;
        // An unbounded caller is a candidate error, not permission to queue a
        // catalog scan. The live maximum is three targets plus gate and mix.
        if(requests.size()>5){for(const auto& r:requests)reject(r.key,"Metal Mod demand exceeds five program keys");return;}
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock.owns_lock()||stopping_)return;
        for(auto& item:work_)item.second.demanded=false;
        bool wake=false;
        for(const auto& r:requests) {
            const auto ready=views_.find(r.key);
            if(ready!=views_.end()&&ready->second.state==GpuModProgramState::Ready)continue;
            if(!workerFailure_.empty()){reject(r.key,workerFailure_);continue;}
            auto found=work_.find(r.key);
            if(found==work_.end()) {
                const auto invalid=invalidRetry_.find(r.key);
                if(invalid!=invalidRetry_.end()&&invalid->second==r.retryToken)continue;
                const auto* shader=findShader(r.source.data(),r.source.size());
                const bool keyMatches=shader&&isModShader(*shader)&&
                    ((r.key==GpuModMixKey&&!std::strcmp(shader->name,"mods/mix"))||
                     (r.key==GpuModGateKey&&!std::strcmp(shader->name,"mods/gate"))||
                     (r.key==GpuModLegacyKey&&!std::strcmp(shader->name,"mods/legacy"))||
                     (r.key>100&&!std::strncmp(shader->name,"mods/native_",12)));
                if(!keyMatches){
                    reject(r.key,"No generated Metal Mod kernel matches the exact source and program key");
                    invalidRetry_[r.key]=r.retryToken;
                    diagnostic("Metal Mod registry lookup failed: "+identity(r));continue;
                }
                if(work_.size()==94){reject(r.key,"Metal Mod cache exceeds its 94-program source revision");continue;}
                shader=owner_->owner->preferredFlow(shader);
                Work work;work.request=r;work.descriptor=shader;
                work.attemptedTraceSession=r.traceSession;work.attemptedSerial=r.requestSerial;
                work.attemptedBay=r.bay;work.attemptedModId=r.modId;
                // Reuse an existing qualified/device-cached pipeline as well as
                // programs previously prepared through this compiler session.
                if(current==owner_->owner) {
                    const auto cached=owner_->owner->pipelines.find(shader);
                    if(cached!=owner_->owner->pipelines.end()) {
                        work.pipeline=cached->second;work.state=GpuModProgramState::Waiting;
                    }
                }
                found=work_.emplace(r.key,std::move(work)).first;
            }
            auto& work=found->second;
            if(work.request.source!=r.source) {reject(r.key,"Metal Mod program key changed source within a graphics lifetime");continue;}
            // Reconcile an owner adoption whose tiny bookkeeping lock was
            // busy last frame before exposing another view of this slot.
            auto known=views_.find(r.key);
            if(work.taken&&known!=views_.end()&&
               (known->second.state==GpuModProgramState::Ready||known->second.state==GpuModProgramState::Failed)) {
                work.state=known->second.state;work.error=known->second.error;work.pipeline=nil;
            }
            work.demanded=true;
            work.request.retryToken=r.retryToken;work.request.bay=r.bay;
            work.request.modId=r.modId;work.request.requestSerial=r.requestSerial;
            work.request.traceSession=r.traceSession;
            if(work.request.label!=r.label)work.request.label=r.label;
            if(work.state==GpuModProgramState::Missing||
               (work.state==GpuModProgramState::Failed&&work.attemptedRetry!=r.retryToken)) {
                work.state=GpuModProgramState::Queued;work.error.clear();work.taken=false;wake=true;
                trace("queue-admission",work.request);
            }
            if(work.state!=GpuModProgramState::Ready)views_[r.key]={work.state,0,work.error};
        }
        // Obsolete queued work is immediately replaceable; an in-flight call
        // still publishes a valid cache artifact without authorizing activation.
        for(auto& item:work_)if(!item.second.demanded&&item.second.state==GpuModProgramState::Queued) {
            item.second.state=GpuModProgramState::Missing;
            views_[item.first]={};
        }
        suspended_.store(requests.empty(),std::memory_order_release);
        if(wake&&!thread_.joinable()) {
            try{thread_=std::thread([this]{
                try{run();}catch(const std::exception& error){workerFailed(error.what());}
                catch(...){workerFailed("unknown worker failure");}
            });}
            catch(const std::exception& error) {
                for(auto& item:work_)if(item.second.state==GpuModProgramState::Queued) {
                    item.second.state=GpuModProgramState::Failed;
                    item.second.attemptedRetry=item.second.request.retryToken;
                    item.second.error=std::string("Cannot start Metal Mod compiler: ")+error.what();
                    reject(item.first,item.second.error);
                }
            }
        }
        lock.unlock();
        if(wake)wake_.notify_one();
    }
    void poll() override {
        if(!owner_||!owner_->owner||owner_->generation!=generation_)return;
        auto& owner=*owner_->owner;
        if(current!=&owner||owner.registryID!=registryID_)return;
        std::array<Publication,5> completed{};
        std::size_t completedCount=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock())return;
            const auto now=Clock::now();
            for(auto& item:work_) {
                auto& work=item.second;
                if(work.state==GpuModProgramState::Building&&!work.warned&&now-work.started>std::chrono::seconds(2)) {
                    work.warned=true;
                    diagnostic("Metal Mod build still running: "+work.attemptIdentity+" elapsed_ms="+
                        std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now-work.started).count()));
                }
                auto view=views_.find(item.first);
                if(work.taken&&view!=views_.end()&&
                   (view->second.state==GpuModProgramState::Ready||view->second.state==GpuModProgramState::Failed)) {
                    work.state=view->second.state;work.error=view->second.error;work.pipeline=nil;
                }
                if(view==views_.end()||view->second.state!=GpuModProgramState::Ready)
                    views_[item.first]={work.state,0,work.error};
                if(work.state==GpuModProgramState::Waiting&&!work.taken&&completedCount<completed.size()) {
                    completed[completedCount++]={item.first,work.descriptor,work.pipeline,
                        work.attemptedTraceSession,work.attemptedSerial,work.attemptedBay,work.attemptedModId};
                    work.taken=true;
                }
            }
        }
        for(std::size_t index=0;index<completedCount;++index) {
            const auto& result=completed[index];
            try {
                if(!result.pipeline||result.pipeline.device.registryID!=registryID_)
                    throw std::runtime_error("Prepared Metal Mod pipeline belongs to a different device");
                // Assemble every fallible owner-side part before publishing the
                // handle. The compiler never mutates these maps or uniforms.
                Program program;program.descriptor=result.descriptor;program.pipeline=result.pipeline;
                program.uniforms.assign(result.descriptor->uniformBytes,0);
                program.textureUnits.assign(result.descriptor->resourceCount,0);
                for(std::size_t i=0;i<result.descriptor->resourceCount;++i)
                    program.textureUnits[i]=GLint(result.descriptor->resources[i].binding);
                program.locations.initialize(*result.descriptor);
                program.linked=true;
                owner.pipelines.emplace(result.descriptor,result.pipeline);
                if(flow::isTiled(*result.descriptor))
                    GpuOptimizationLog::select("Flow Decompose","tiled");
                else if(flow::tiled(result.descriptor))
                    GpuOptimizationLog::select("Flow Decompose","reference");
                const auto handle=owner.handle();
                owner.programs.emplace(handle,std::move(program));
                programs_.push_back(handle);
                views_[result.key]={GpuModProgramState::Ready,handle,{}};
                if(gpuModTraceEnabled())try {
                    if(ownerDiagnostics_.size()==64)ownerDiagnostics_.pop_front();
                    ownerDiagnostics_.push_back(gpuModTraceLine("consumer-ready",result.traceSession,
                        result.bay,result.modId,result.requestSerial,0,result.key));
                }catch(...) {} // A trace allocation cannot reject an adopted handle.
            }catch(const std::exception& error){reject(result.key,error.what());}
            // This lock cannot be held by compilation; publication only. Use a
            // nonblocking attempt even for bookkeeping, retrying next boundary.
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(lock.owns_lock()) {
                auto& work=work_.at(result.key);
                const auto& view=views_.at(result.key);
                work.state=view.state;work.error=view.error;work.pipeline=nil;
                if(view.state==GpuModProgramState::Failed)diagnostic("Metal Mod adoption failed: "+identity(work.request)+" error="+view.error);
            }
        }
    }
    GpuModProgramView lookup(int key) const override {
        if(!owner_||!owner_->owner||owner_->generation!=generation_)
            return {GpuModProgramState::Failed,0,"Metal Mod compiler graphics lifetime ended"};
        const auto found=views_.find(key);
        return found==views_.end()?GpuModProgramView{}:found->second;
    }
    void suspend() noexcept override {
        // Admission stops even if the publication mutex is briefly busy.
        suspended_.store(true,std::memory_order_release);
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock.owns_lock())return;
        for(auto& item:work_) {
            item.second.demanded=false;
            if(item.second.state==GpuModProgramState::Queued)item.second.state=GpuModProgramState::Missing;
        }
    }
    std::vector<std::string> takeDiagnostics() override {
        std::vector<std::string> result;
        result.reserve(ownerDiagnostics_.size());
        while(!ownerDiagnostics_.empty()){result.push_back(std::move(ownerDiagnostics_.front()));ownerDiagnostics_.pop_front();}
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock.owns_lock())return result;
        result.reserve(result.size()+diagnostics_.size());
        while(!diagnostics_.empty()){result.push_back(std::move(diagnostics_.front()));diagnostics_.pop_front();}
        return result;
    }
};
} // namespace

std::shared_ptr<GpuModCompiler> createMetalModCompiler(Device& device) {
    auto result=std::make_shared<MetalModCompiler>(*device.impl_);
    device.impl_->asyncModsEnabled=true;
    return result;
}

namespace { Device::Impl& ctx(){if(!current)throw std::runtime_error("No active ISO Metal compute scope");return *current;} }
Device::Device():impl_(std::make_unique<Impl>()){}
Device::~Device()=default;
Scope::Scope(Device& device) noexcept:previous_(current){current=device.impl_.get();}
Scope::~Scope(){current=previous_;}
bool Device::contextSupported() noexcept {
    @autoreleasepool { try {
        // A live instance cannot silently migrate its resources to another CGL
        // context even when that other context independently supports Metal.
        if(current){current->checkContext();return true;}
        return matchingDevice(CGLGetCurrentContext())!=nil;
    } catch(...){return false;} }
}
void Device::deliveryInfo(ISOMetalDelivery& r) const noexcept {
    const auto& s=*impl_; const auto& t=s.trace;
    r.device_id=s.registryID;
    if(!t.enabled)return;
    r.tracked_bytes=allocatedBytes();r.device_bytes=s.device.currentAllocatedSize;
    r.buffers=s.buffers.size();r.textures=s.textures.size();
    if(!t.buffered)return;
    r.input_blit=t.inputBlit;r.gl_wait=t.finishGL;r.encode=t.encoding;
    r.output_copy=t.outputCopy;r.rebind=t.rebind;r.output_blit=t.outputBlit;
    r.dispatches=s.submissions.computeDispatches-t.before.computeDispatches;
    r.command_count=t.count;
    for(unsigned i=0;i<t.count && i<ISO_METAL_MAX_COMMANDS;++i)r.commands[i]=t.records[i];
}
void Device::traceFrame(uint64_t frame){impl_->trace.begin(frame,impl_->submissions);}
bool Device::parityReplay() const noexcept{return impl_->trace.state;}
void Device::traceCounters(uint32_t name,uint64_t offset,bool mpeg4){
    auto& s=*impl_;
    if(!s.trace.counters || !name || !mpeg4)return;
    auto& b=s.buffers.at(name);
    constexpr size_t length=9*sizeof(int);
    if(offset>b.size || length>b.size-offset)throw std::runtime_error("Invalid search telemetry range");
    auto copy=[s.device newBufferWithLength:length options:MTLResourceStorageModeShared];
    if(!copy)throw std::runtime_error("Cannot stage search counters");
    auto encoder=s.blitCommands("Cannot read search telemetry");
    [encoder copyFromBuffer:b.object sourceOffset:offset toBuffer:copy destinationOffset:0 size:length];
    [encoder endEncoding];s.drain();
    const int* a=static_cast<const int*>(copy.contents);
    std::fprintf(stderr,"ISO_COUNTER frame=%llu guard=%d full_trials=%d diamond_iterations=%d early_exits=%d half_trials=%d reused_blocks=%d duplicate_hits=%d intra_blocks=%d\n",
        (unsigned long long)s.trace.frame,a[0],a[2],a[3],a[4],a[5],a[6],a[7],a[8]);
}
static void bindInput(Device::Impl& s,GLuint input) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,s.sourceFbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,input,0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s.inputSurface.fbo);glDrawBuffer(GL_COLOR_ATTACHMENT0);
}

static void blitOutput(Device::Impl& s,const SharedSurface& surface) {
    const double rebindStart=s.trace.now();
    BridgeState state;
    // Rebind after Metal completion to reestablish OpenGL texture use.
    glBindTexture(GL_TEXTURE_RECTANGLE,surface.glTexture);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,surface.fbo);glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s.outputFbo);glDrawBuffer(GL_COLOR_ATTACHMENT0);
    checkBridgeTargets("output-bind",surface.fbo,s.outputFbo,s.width,s.height);
    const double rebound=s.trace.now();
    s.trace.rebind=rebound-rebindStart;
    glBlitFramebuffer(0,0,s.width,s.height,0,0,s.width,s.height,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    s.trace.outputBlit=s.trace.now()-rebound;
    checkBridgeError("output-blit");
}

void Device::stageInput(std::uint32_t input,int w,int h) {
    @autoreleasepool {
        auto& s=*impl_;s.checkContext();BridgeState state;
        if(s.frameOpen || s.staged || s.inputFence || !input)
            throw GpuFault(GpuFailure::Transfer,"Metal staging slot is busy");
        // Legacy traces block in commit and may replace the temporal clock.
        // Disable them per device before shader choice or the first traceFrame.
        if(!s.deferred){
            s.trace = {};
            s.deferred = true;
        }
        s.bridgeSize(w,h);
        bindInput(s,input);
        checkBridgeTargets("input-bind",s.sourceFbo,s.inputSurface.fbo,w,h);
        glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        checkBridgeError("input-blit");
        // This fence also covers any preceding output blit from this pair.
        s.inputFence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        glFlush();
        const GLenum code=glGetError();
        if(!s.inputFence || code!=GL_NO_ERROR){
            s.cancelInput(true);
            throw GpuFault(code==GL_OUT_OF_MEMORY ? GpuFailure::Memory : GpuFailure::Transfer,"Metal GL stage=input-fence code="+std::to_string(code));
        }
        s.staged=true;
    }
}
bool Device::inputReady() {
    auto& s=*impl_;s.checkContext();
    if(!s.staged || !s.inputFence || s.flight)
        throw GpuFault(GpuFailure::Transfer,"Invalid Metal staging lease");
    const GLenum ready=glClientWaitSync(s.inputFence,0,0);
    if(ready==GL_TIMEOUT_EXPIRED)return false;
    if(ready!=GL_ALREADY_SIGNALED && ready!=GL_CONDITION_SATISFIED){
        checkBridgeError("input-fence-poll");
        throw GpuFault(GpuFailure::Transfer,"Metal input fence failed, status="+std::to_string(ready));
    }
    glDeleteSync(s.inputFence);s.inputFence=nullptr;
    return true;
}
void Device::cancelInput() noexcept {
    impl_->cancelInput(CGLGetCurrentContext()==impl_->owner);
}
bool Device::inFlight() const noexcept {return impl_->flight!=nil;}
bool Device::outputReady() {
    auto& s=*impl_;
    if(!s.flight)throw std::runtime_error("Missing Metal command buffer");
    const auto status=s.flight.status;
    if(status==MTLCommandBufferStatusError){
        auto failed=s.flight;s.flight=nil;
        throw GpuFault(commandFailure(failed.error),"Metal asynchronous frame failed: "+message(failed.error,"unknown GPU error"));
    }
    return status==MTLCommandBufferStatusCompleted;
}
bool Device::receive(bool publish,std::uint32_t& output) {
    @autoreleasepool {
        auto& s=*impl_;output=0;
        if(!outputReady())return false;
        s.flight=nil;
        if(!publish)return true;
        s.checkContext();
        if(s.otherGeneration!=s.bridgeGeneration)throw GpuFault(GpuFailure::Transfer,"Expired Metal delivery");
        // Inactive On Trigger output must use its own captured RGBA input.
        // captureTexture_ may already contain a newer host frame.
        const auto& surface=s.flightActive?s.otherOutput:s.otherInput;
        blitOutput(s,surface);
        output=s.outputGL;
        return true;
    }
}
std::uint32_t Device::beginFrame(std::uint32_t input,int w,int h) {
    @autoreleasepool {
        auto& s=*impl_;s.frameOpen=false;s.checkContext();BridgeState state;s.bridgeSize(w,h);
        if(s.deferred){
            if(input || s.inputFence || s.flight || !s.twoSlots || !s.staged)
                throw std::runtime_error("Metal input was not ready for submission");
            s.staged=false;s.leaseGeneration=s.bridgeGeneration;s.frameOpen=true;
            return s.inputHandle;
        }
        s.rotateBridge();s.leaseGeneration=s.bridgeGeneration;
        bindInput(s,input);
        if(s.trace.active){
            GLsync fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if(fence){
                const auto pending=glClientWaitSync(fence,0,0);
                s.trace.pending=pending==GL_WAIT_FAILED?-1:int(pending==GL_TIMEOUT_EXPIRED);
                glDeleteSync(fence);
            }
        }
        checkBridgeTargets("input-bind",s.sourceFbo,s.inputSurface.fbo,w,h);
        const double blitStart=s.trace.now();
        glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        const double blitEnd=s.trace.now();
        s.trace.inputBlit=blitEnd-blitStart;
        // The APIs have separate queues. Submission alone is insufficient.
        // This also finishes the preceding frame's GL use of outputSurface.
        glFinish();
        s.trace.encoding=s.trace.now();
        s.trace.finishGL=s.trace.encoding-blitEnd;
        checkBridgeError("input-blit-finish");
        s.frameOpen=true;return s.inputHandle;
    }
}
std::uint32_t Device::outputTarget() const noexcept {return impl_->frameOpen?impl_->outputHandle:0;}
Device::SubmissionStats Device::submissionStats() const noexcept {return impl_->submissions;}
Device::RefreshSelection Device::refreshSelection() const {return impl_->refreshSelection;}
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
void setDispatchObserver(DispatchObserver observer,void* user) noexcept {
    dispatchObserver=observer;dispatchObserverUser=observer?user:nullptr;
}
void Device::snapshotBuffer(std::uint32_t name,std::vector<std::uint8_t>& bytes) {
    @autoreleasepool {
        auto& s=*impl_;s.checkContext();auto found=s.buffers.find(name);
        if(found==s.buffers.end()||!found->second.object)throw std::runtime_error("Unknown diagnostic Metal buffer");
        auto& buffer=found->second;bytes.resize(buffer.size);if(bytes.empty())return;
        auto staging=[s.device newBufferWithLength:buffer.size options:MTLResourceStorageModeShared];
        if(!staging)throw std::runtime_error("Cannot allocate test-only Metal snapshot");
        auto encoder=s.blitCommands("Cannot encode test-only Metal snapshot");
        @try {[encoder copyFromBuffer:buffer.object sourceOffset:0 toBuffer:staging destinationOffset:0 size:buffer.size];}
        @finally {[encoder endEncoding];}
        s.drain();std::memcpy(bytes.data(),staging.contents,bytes.size());
    }
}
#endif
std::uint32_t Device::finishFrame(std::uint32_t texture,bool present) {
    @autoreleasepool {
        auto& s=*impl_;s.checkContext();
        if(!s.frameOpen || s.leaseGeneration!=s.bridgeGeneration)throw GpuFault(GpuFailure::Transfer,"Metal frame has no valid bridge lease");
        s.frameOpen=false;
        s.trace.finishStart=s.trace.now();
        s.trace.encoding=s.trace.finishStart-s.trace.encoding;
        if(present){
            auto i=s.textures.find(texture);
            if(i==s.textures.end()||!i->second.object||i->second.width!=s.width||i->second.height!=s.height)
                throw std::runtime_error("Invalid Metal output texture");
            // The adapter owns this handle. A final conversion can borrow it
            // for this frame, eliminating only the private-to-IOSurface copy.
            if(texture!=s.outputHandle) {
                if(i->second.imported)throw GpuFault(GpuFailure::Transfer,"Stale or input IOSurface used as output");
                auto encoder=s.blitCommands("Cannot encode Metal output transfer");
                @try {[encoder copyFromTexture:i->second.object sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                    sourceSize:MTLSizeMake(s.width,s.height,1) toTexture:s.outputSurface.texture destinationSlice:0
                    destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];}
                @finally {[encoder endEncoding];}
                ++s.submissions.outputCopies;
                s.trace.outputCopy=s.trace.now()-s.trace.finishStart;
                s.trace.copyBytes+=uint64_t(s.width)*s.height*4;
            }else if(i->second.object!=s.outputSurface.texture) {
                throw GpuFault(GpuFailure::Transfer,"Metal borrowed output belongs to a different bridge generation");
            }
        }
        if(s.deferred){
            s.endCompute();
            if(!s.command || s.flight || !s.twoSlots || s.trace.active)
                throw std::runtime_error("Invalid Metal asynchronous submission");
            s.flight=s.command;s.command=nil;++s.submissions.commandBuffers;
            s.flightActive=present;
            [s.flight commit];
            // No GL retire sync is used on this route. The next GL input
            // fence protects both sides of the recycled pair.
            s.rotateBridge();
            return 0; // Never expose a submitted texture as a completed one.
        }
        s.drain();
        if(!present){if(s.trace.active)s.endTrace(false,allocatedBytes());return 0;}
        blitOutput(s,s.outputSurface);
        if(s.twoSlots){
            s.retire=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if(!s.retire)glFinish();
        }
        if(s.trace.active)s.endTrace(texture==s.outputHandle,allocatedBytes());
        return s.outputGL;
    }
}
void Device::drain(){impl_->drain();}
std::string Device::name()const{return impl_->renderer;}
std::uint64_t Device::modCompilationCount()const noexcept{return impl_->modOwner->builds.load(std::memory_order_relaxed);}
std::uint64_t Device::allocatedBytes()const noexcept{
    uint64_t bytes=uint64_t(impl_->width)*impl_->height*(impl_->twoSlots?20:12);
    for(const auto& b:impl_->buffers)bytes+=b.second.size;
    for(const auto& t:impl_->textures)if(!t.second.imported)bytes+=uint64_t(t.second.width)*t.second.height*4;
    return bytes;
}
bool Device::validateAllShaders(std::string& error){try{std::size_t count=0;const auto* shaders=shaderRegistry(count);for(std::size_t i=0;i<count;++i){
        impl_->compile(shaders[i],true);
        if(const auto* tiled=flow::tiled(shaders+i))impl_->compile(*tiled,true);
    }
    impl_->compile(*refreshAnalysisParallelShader(),true);
    for(const auto& row:variants::all)
        if(!variants::simd(row) || ([impl_->device supportsFamily:MTLGPUFamilyApple7] || [impl_->device supportsFamily:MTLGPUFamilyMac2]))
            impl_->compile(row,true);
    for(const auto& row:epzs::options()){
        impl_->compile(row.shared,true);
        if(row.simd.msl && ([impl_->device supportsFamily:MTLGPUFamilyApple7] || [impl_->device supportsFamily:MTLGPUFamilyMac2]))
            impl_->compile(row.simd,true);
    }
    error.clear();return true;}catch(const std::exception& e){error=e.what();return false;}}

namespace api {
const GLubyte* GetString(GLenum name){auto& s=ctx();return reinterpret_cast<const GLubyte*>(name==GL_RENDERER?s.renderer.c_str():name==GL_VERSION?"Metal 2.2 private compute backend":"ISO DataMosh");}
const GLubyte* GetStringi(GLenum,GLuint){return nullptr;}
void GetIntegerv(GLenum name,GLint* value){
    auto& s=ctx();*value=0;
    switch(name){
    case GL_CURRENT_PROGRAM:*value=GLint(s.program);break;
    case GL_ACTIVE_TEXTURE:*value=GL_TEXTURE0+GLint(s.unit);break;
    case GL_TEXTURE_BINDING_2D:*value=GLint(s.textureUnits[s.unit]);break;
    case GL_SAMPLER_BINDING:*value=GLint(s.samplerUnits[s.unit]);break;
    case GL_SHADER_STORAGE_BUFFER_BINDING:*value=GLint(s.generic[0]);break;
    case GL_COPY_READ_BUFFER_BINDING:*value=GLint(s.generic[1]);break;
    case GL_COPY_WRITE_BUFFER_BINDING:*value=GLint(s.generic[2]);break;
    case GL_PIXEL_UNPACK_BUFFER_BINDING:*value=GLint(s.generic[3]);break;
    case GL_MAX_TEXTURE_SIZE:*value=8192;break;
    case GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS:case GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS:*value=8;break;
    case GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS:*value=GLint(std::min<NSUInteger>(1024,s.device.maxThreadsPerThreadgroup.width));break;
    case GL_POLYGON_MODE:value[0]=value[1]=GL_FILL;break;
    case GL_MAX_DRAW_BUFFERS:*value=1;break;
    case GL_DRAW_BUFFER0:*value=GL_COLOR_ATTACHMENT0;break;
    default:break;
    }
}
void GetInteger64v(GLenum name,GLint64* value){if(name==GL_MAX_SHADER_STORAGE_BLOCK_SIZE)*value=GLint64(ctx().device.maxBufferLength);else{GLint n=0;GetIntegerv(name,&n);*value=n;}}
void GetIntegeri_v(GLenum name,GLuint index,GLint* value){
    auto& s=ctx();*value=0;if(index>=16){s.error=GL_INVALID_VALUE;return;}
    switch(name){
    case GL_SHADER_STORAGE_BUFFER_BINDING:*value=GLint(s.storage[index].name);break;
    case GL_SHADER_STORAGE_BUFFER_START:*value=GLint(s.storage[index].offset);break;
    case GL_SHADER_STORAGE_BUFFER_SIZE:*value=GLint(s.storage[index].size);break;
    case GL_SAMPLER_BINDING:*value=GLint(s.samplerUnits[index]);break;
    case GL_IMAGE_BINDING_NAME:*value=GLint(s.images[index].name);break;
    case GL_IMAGE_BINDING_LEVEL:*value=s.images[index].level;break;
    case GL_IMAGE_BINDING_LAYERED:*value=s.images[index].layered;break;
    case GL_IMAGE_BINDING_LAYER:*value=s.images[index].layer;break;
    case GL_IMAGE_BINDING_ACCESS:*value=GLint(s.images[index].access);break;
    case GL_IMAGE_BINDING_FORMAT:*value=GLint(s.images[index].format);break;
    case GL_MAX_COMPUTE_WORK_GROUP_COUNT:*value=65535;break;
    case GL_MAX_COMPUTE_WORK_GROUP_SIZE:*value=index<3?GLint(index==0?s.device.maxThreadsPerThreadgroup.width:index==1?s.device.maxThreadsPerThreadgroup.height:s.device.maxThreadsPerThreadgroup.depth):0;break;
    default:break;
    }
}
void GetInteger64i_v(GLenum name,GLuint index,GLint64* value){auto& s=ctx();if(index<16&&name==GL_SHADER_STORAGE_BUFFER_START)*value=s.storage[index].offset;else if(index<16&&name==GL_SHADER_STORAGE_BUFFER_SIZE)*value=s.storage[index].size;else{GLint n=0;GetIntegeri_v(name,index,&n);*value=n;}}
void GetFloati_v(GLenum,GLuint,GLfloat* out){std::fill(out,out+4,0.f);}
void GetBooleani_v(GLenum,GLuint,GLboolean* out){std::fill(out,out+4,GL_TRUE);}
GLboolean IsEnabled(GLenum){return GL_FALSE;} GLboolean IsEnabledi(GLenum,GLuint){return GL_FALSE;}
void Enable(GLenum){} void Disable(GLenum){} void Enablei(GLenum,GLuint){} void Disablei(GLenum,GLuint){}
GLenum GetError(){auto& s=ctx();const auto e=s.error;s.error=GL_NO_ERROR;return e;}
void ActiveTexture(GLenum unit){auto& s=ctx();if(unit<GL_TEXTURE0||unit>=GL_TEXTURE0+16){s.error=GL_INVALID_ENUM;return;}s.unit=unit-GL_TEXTURE0;}
void BindTexture(GLenum target,GLuint texture){auto& s=ctx();if(target!=GL_TEXTURE_2D||(texture&&!s.textures.count(texture))){s.error=GL_INVALID_VALUE;return;}s.textureUnits[s.unit]=texture;}
void GenTextures(GLsizei count,GLuint* out){auto& s=ctx();for(GLsizei i=0;i<count;++i){out[i]=s.handle();s.textures.emplace(out[i],Texture{});}}
void DeleteTextures(GLsizei count,const GLuint* textures){auto& s=ctx();for(GLsizei i=0;i<count;++i){auto found=s.textures.find(textures[i]);if(found!=s.textures.end()&&found->second.imported)throw std::runtime_error("Cannot delete an adapter-owned Metal texture");s.textures.erase(textures[i]);for(auto& t:s.textureUnits)if(t==textures[i])t=0;for(auto& image:s.images)if(image.name==textures[i])image={};}}
GLboolean IsTexture(GLuint texture){return ctx().textures.count(texture)?GL_TRUE:GL_FALSE;}
void TexStorage2D(GLenum target,GLsizei levels,GLenum format,GLsizei width,GLsizei height){
    @autoreleasepool{
        auto& s=ctx();if(target!=GL_TEXTURE_2D||levels!=1||format!=GL_RGBA8||width<1||height<1||width>8192||height>8192)
            throw std::runtime_error("Unsupported Metal compute texture allocation");
        auto i=s.textures.find(s.textureUnits[s.unit]);if(i==s.textures.end())throw std::runtime_error("No Metal texture bound");
        if(i->second.imported)throw std::runtime_error("Cannot reallocate an adapter-owned Metal texture");
        auto* descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:width height:height mipmapped:NO];
        descriptor.storageMode=MTLStorageModePrivate;descriptor.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
        auto object=[s.device newTextureWithDescriptor:descriptor];if(!object)throw GpuFault(GpuFailure::Memory,"Metal texture allocation failed");
        i->second={object,width,height,false};
    }
}
void TexImage2D(GLenum target,GLint level,GLint format,GLsizei w,GLsizei h,GLint border,GLenum,GLenum,const void* data){if(level||border||data)throw std::runtime_error("Unsupported Metal image upload");TexStorage2D(target,1,GLenum(format),w,h);}
void GetTexLevelParameteriv(GLenum,GLint,GLenum name,GLint* out){auto& s=ctx();auto i=s.textures.find(s.textureUnits[s.unit]);*out=0;if(i==s.textures.end())return;switch(name){case GL_TEXTURE_WIDTH:*out=i->second.width;break;case GL_TEXTURE_HEIGHT:*out=i->second.height;break;case GL_TEXTURE_INTERNAL_FORMAT:*out=GL_RGBA8;break;case GL_TEXTURE_RED_TYPE:*out=GL_UNSIGNED_NORMALIZED;break;default:break;}}
void GetTexParameteriv(GLenum,GLenum name,GLint* out){
    if(name>=GL_TEXTURE_SWIZZLE_R&&name<=GL_TEXTURE_SWIZZLE_A){const GLint identity[]={GL_RED,GL_GREEN,GL_BLUE,GL_ALPHA};*out=identity[name-GL_TEXTURE_SWIZZLE_R];}
    else *out=name==GL_TEXTURE_BASE_LEVEL||name==GL_TEXTURE_MAX_LEVEL?0:GL_NEAREST;
}
void TexParameteri(GLenum,GLenum,GLint){}
void GenSamplers(GLsizei count,GLuint* out){auto& s=ctx();for(GLsizei i=0;i<count;++i){out[i]=s.handle();s.samplers.emplace(out[i],Sampler{});}}
void DeleteSamplers(GLsizei count,const GLuint* samplers){auto& s=ctx();for(GLsizei i=0;i<count;++i){s.samplers.erase(samplers[i]);for(auto& id:s.samplerUnits)if(id==samplers[i])id=0;}}
void BindSampler(GLuint unit,GLuint sampler){auto& s=ctx();if(unit>=16||(sampler&&!s.samplers.count(sampler))){s.error=GL_INVALID_VALUE;return;}s.samplerUnits[unit]=sampler;}
void SamplerParameteri(GLuint id,GLenum name,GLint value){auto& s=ctx();auto i=s.samplers.find(id);if(i==s.samplers.end())throw std::runtime_error("Invalid Metal sampler");auto& p=i->second;switch(name){case GL_TEXTURE_MIN_FILTER:p.min=value;break;case GL_TEXTURE_MAG_FILTER:p.mag=value;break;case GL_TEXTURE_WRAP_S:p.wrapS=value;break;case GL_TEXTURE_WRAP_T:p.wrapT=value;break;default:throw std::runtime_error("Unsupported Metal sampler parameter");}p.object=nil;}
void BindBuffer(GLenum target,GLuint name){auto& s=ctx();if(name&&!s.buffers.count(name)){s.error=GL_INVALID_VALUE;return;}s.target(target)=name;}
void GenBuffers(GLsizei count,GLuint* out){auto& s=ctx();for(GLsizei i=0;i<count;++i){out[i]=s.handle();s.buffers.emplace(out[i],Buffer{});}}
void DeleteBuffers(GLsizei count,const GLuint* names){auto& s=ctx();for(GLsizei i=0;i<count;++i){s.buffers.erase(names[i]);for(auto& b:s.generic)if(b==names[i])b=0;for(auto& b:s.storage)if(b.name==names[i])b={};}}
GLboolean IsBuffer(GLuint name){return ctx().buffers.count(name)?GL_TRUE:GL_FALSE;}
void BufferData(GLenum target,GLsizeiptr size,const void* data,GLenum){
    @autoreleasepool{auto& s=ctx();auto& b=s.buffer(target);if(size<=0||uint64_t(size)>s.device.maxBufferLength)throw std::runtime_error("Invalid Metal buffer allocation size");
        auto object=[s.device newBufferWithLength:NSUInteger(size) options:MTLResourceStorageModePrivate];if(!object)throw GpuFault(GpuFailure::Memory,"Metal buffer allocation failed");b={object,std::size_t(size)};
        for(auto& bind:s.storage)if(bind.name==s.target(target)){bind.offset=0;bind.size=std::size_t(size);}
        if(data)s.upload(b,0,b.size,data);
        else{auto encoder=s.blitCommands("Cannot encode Metal buffer clear");
            @try {[encoder fillBuffer:b.object range:NSMakeRange(0,b.size) value:0];}
            @finally {[encoder endEncoding];}}
    }
}
void BufferSubData(GLenum target,GLintptr offset,GLsizeiptr size,const void* data){auto& s=ctx();auto& b=s.buffer(target);s.range(b,offset,size);s.upload(b,std::size_t(offset),std::size_t(size),data);}
void GetBufferSubData(GLenum target,GLintptr offset,GLsizeiptr size,void* data){
    @autoreleasepool{auto& s=ctx();auto& b=s.buffer(target);s.range(b,offset,size);if(!size)return;if(!data)throw std::runtime_error("Null Metal scalar readback");
        // Four-byte control reads only: the existing looper Play event and
        // explicit scheduler telemetry requested by untimed diagnostic tools.
        if(size!=4)throw std::runtime_error("Metal backend forbids picture/vector CPU readback");
        auto staging=[s.device newBufferWithLength:NSUInteger(size) options:MTLResourceStorageModeShared];if(!staging)throw GpuFault(GpuFailure::Memory,"Cannot allocate Metal control readback");
        auto encoder=s.blitCommands("Cannot encode Metal control readback");
        @try {[encoder copyFromBuffer:b.object sourceOffset:NSUInteger(offset) toBuffer:staging destinationOffset:0 size:NSUInteger(size)];}
        @finally {[encoder endEncoding];}
        s.drain();std::memcpy(data,staging.contents,std::size_t(size));
    }
}
void GetBufferParameteri64v(GLenum target,GLenum name,GLint64* out){auto& s=ctx();auto i=s.buffers.find(s.target(target));*out=name==GL_BUFFER_SIZE&&i!=s.buffers.end()?GLint64(i->second.size):0;}
void ClearBufferData(GLenum target,GLenum internal,GLenum format,GLenum type,const void* data){
    @autoreleasepool{auto& s=ctx();auto& b=s.buffer(target);if(internal!=GL_R32I||format!=GL_RED_INTEGER||type!=GL_INT)throw std::runtime_error("Unsupported Metal buffer clear format");
        int32_t value=0;if(data)std::memcpy(&value,data,4);if(value){std::vector<int32_t> values((b.size+3)/4,value);s.upload(b,0,b.size,values.data());return;}
        auto encoder=s.blitCommands("Cannot encode Metal buffer clear");
        @try {[encoder fillBuffer:b.object range:NSMakeRange(0,b.size) value:0];}
        @finally {[encoder endEncoding];}
    }
}
void CopyBufferSubData(GLenum readTarget,GLenum writeTarget,GLintptr from,GLintptr to,GLsizeiptr size){
    @autoreleasepool{auto& s=ctx();auto& a=s.buffer(readTarget);auto& b=s.buffer(writeTarget);s.range(a,from,size);s.range(b,to,size);if(!size)return;
        auto encoder=s.blitCommands("Cannot encode Metal buffer copy");
        if(s.trace.active)s.trace.copyBytes+=uint64_t(size);
        @try {[encoder copyFromBuffer:a.object sourceOffset:NSUInteger(from) toBuffer:b.object destinationOffset:NSUInteger(to) size:NSUInteger(size)];}
        @finally {[encoder endEncoding];}
    }
}
void BindBufferBase(GLenum target,GLuint index,GLuint name){auto& s=ctx();if(target!=GL_SHADER_STORAGE_BUFFER||index>=16||(name&&!s.buffers.count(name))){s.error=GL_INVALID_VALUE;return;}s.storage[index]={name,0,name?s.buffers.at(name).size:0};s.generic[0]=name;}
void BindBufferRange(GLenum target,GLuint index,GLuint name,GLintptr offset,GLsizeiptr size){auto& s=ctx();if(target!=GL_SHADER_STORAGE_BUFFER||index>=16||(name&&!s.buffers.count(name))){s.error=GL_INVALID_VALUE;return;}if(name)s.range(s.buffers.at(name),offset,size);s.storage[index]={name,std::size_t(offset),std::size_t(size)};s.generic[0]=name;}
void BindImageTexture(GLuint unit,GLuint name,GLint level,GLboolean layered,GLint layer,GLenum access,GLenum format){auto& s=ctx();if(unit>=16||(name&&!s.textures.count(name))){s.error=GL_INVALID_VALUE;return;}s.images[unit]={name,level,layer,layered,access,format};}
GLuint CreateShader(GLenum type){auto& s=ctx();if(type!=GL_COMPUTE_SHADER)throw std::runtime_error("Graphics shaders must stay in the FFGL OpenGL bridge");const auto id=s.handle();s.shaders.emplace(id,ShaderObject{});return id;}
void ShaderSource(GLuint shader,GLsizei count,const GLchar* const* strings,const GLint* lengths){auto& o=ctx().shaders.at(shader);o.source.clear();for(GLsizei i=0;i<count;++i){if(!strings[i])throw std::runtime_error("Null Metal source lookup");o.source.append(strings[i],lengths&&lengths[i]>=0?std::size_t(lengths[i]):std::strlen(strings[i]));}}
void CompileShader(GLuint shader){auto& s=ctx();auto& o=s.shaders.at(shader);o.compiled=false;o.error.clear();o.descriptor=findShader(o.source.data(),o.source.size());
    if(!o.descriptor)o.descriptor=variants::lookup(o.source.data(),o.source.size());
    if(!o.descriptor){o.error="No generated Metal kernel matches this exact GLSL source; regenerate the Metal registry";return;}try{o.descriptor=s.selectFlow(s.selectEpzs(s.selectRefresh(o.descriptor)));s.compile(*o.descriptor);o.compiled=true;}catch(const std::exception& e){o.error=e.what();}}
void GetShaderiv(GLuint id,GLenum name,GLint* out){auto& o=ctx().shaders.at(id);*out=name==GL_COMPILE_STATUS?o.compiled:name==GL_INFO_LOG_LENGTH?GLint(o.error.size()+1):0;}
void GetShaderInfoLog(GLuint id,GLsizei size,GLsizei* length,GLchar* log){copyLog(ctx().shaders.at(id).error,size,length,log);}
void DeleteShader(GLuint id){ctx().shaders.erase(id);}
GLuint CreateProgram(){auto& s=ctx();const auto id=s.handle();s.programs.emplace(id,Program{});return id;}
void AttachShader(GLuint program,GLuint shader){auto& s=ctx();auto& p=s.programs.at(program);const auto& o=s.shaders.at(shader);p.descriptor=o.compiled?o.descriptor:nullptr;p.error=o.error;}
void LinkProgram(GLuint program){auto& s=ctx();auto& p=s.programs.at(program);p.linked=false;p.locations.clear();if(!p.descriptor){if(p.error.empty())p.error="Missing Metal compute kernel";return;}try{p.pipeline=s.compile(*p.descriptor);p.uniforms.assign(p.descriptor->uniformBytes,0);p.textureUnits.assign(p.descriptor->resourceCount,0);for(std::size_t i=0;i<p.descriptor->resourceCount;++i)p.textureUnits[i]=GLint(p.descriptor->resources[i].binding);p.locations.initialize(*p.descriptor);p.linked=true;}catch(const std::exception& e){p.error=e.what();}}
void GetProgramiv(GLuint id,GLenum name,GLint* out){auto& s=ctx();auto i=s.programs.find(id);if(i==s.programs.end()){*out=0;return;}auto& p=i->second;*out=name==GL_LINK_STATUS?p.linked:name==GL_INFO_LOG_LENGTH?GLint(p.error.size()+1):0;}
void GetProgramInfoLog(GLuint id,GLsizei size,GLsizei* length,GLchar* log){copyLog(ctx().programs.at(id).error,size,length,log);}
void DeleteProgram(GLuint id){auto& s=ctx();s.programs.erase(id);if(s.program==id)s.program=0;}
void UseProgram(GLuint id){auto& s=ctx();if(id&&!s.programs.count(id)){s.error=GL_INVALID_VALUE;return;}s.program=id;}
GLint GetUniformLocation(GLuint id,const GLchar* name){auto& s=ctx();auto p=s.programs.find(id);if(p==s.programs.end()||!p->second.linked)return -1;return p->second.locations.find(name);}

namespace {
template<class T> void uniforms(GLint location,GLsizei count,unsigned components,const T* values){
    if(location<0)return;auto& s=ctx();auto& p=s.programs.at(s.program);const auto& shader=*p.descriptor;
    if(std::size_t(location)>=shader.uniformCount){const std::size_t i=std::size_t(location)-shader.uniformCount;if(i>=shader.resourceCount||components!=1||count!=1)throw std::runtime_error("Invalid Metal texture uniform");p.textureUnits[i]=GLint(values[0]);return;}
    const auto& u=shader.uniforms[std::size_t(location)];if(count<0||unsigned(count)>u.arrayCount||components!=u.components)throw std::runtime_error("Metal uniform shape mismatch");
    for(GLsizei row=0;row<count;++row)for(unsigned c=0;c<components;++c){const auto offset=std::size_t(u.offset)+std::size_t(row)*u.arrayStride+c*4;if(offset+4>p.uniforms.size())throw std::runtime_error("Metal uniform offset outside generated ABI");const auto v=values[std::size_t(row)*components+c];if(u.kind==ScalarKind::Float){const float f=float(v);std::memcpy(p.uniforms.data()+offset,&f,4);}else if(u.kind==ScalarKind::UInt){const uint32_t n=uint32_t(v);std::memcpy(p.uniforms.data()+offset,&n,4);}else{const int32_t n=int32_t(v);std::memcpy(p.uniforms.data()+offset,&n,4);}}
}
}
void Uniform1i(GLint l,GLint x){uniforms(l,1,1,&x);}void Uniform2i(GLint l,GLint x,GLint y){const GLint v[]={x,y};uniforms(l,1,2,v);}void Uniform4i(GLint l,GLint x,GLint y,GLint z,GLint w){const GLint v[]={x,y,z,w};uniforms(l,1,4,v);}void Uniform4iv(GLint l,GLsizei n,const GLint* v){uniforms(l,n,4,v);}
void Uniform1ui(GLint l,GLuint x){uniforms(l,1,1,&x);}void Uniform2ui(GLint l,GLuint x,GLuint y){const GLuint v[]={x,y};uniforms(l,1,2,v);}
void Uniform1f(GLint l,GLfloat x){uniforms(l,1,1,&x);}void Uniform2f(GLint l,GLfloat x,GLfloat y){const GLfloat v[]={x,y};uniforms(l,1,2,v);}void Uniform2fv(GLint l,GLsizei n,const GLfloat* v){uniforms(l,n,2,v);}
void Uniform1d(GLint l,GLdouble x){uniforms(l,1,1,&x);}void Uniform2d(GLint l,GLdouble x,GLdouble y){const GLdouble v[]={x,y};uniforms(l,1,2,v);}void Uniform4d(GLint l,GLdouble x,GLdouble y,GLdouble z,GLdouble w){const GLdouble v[]={x,y,z,w};uniforms(l,1,4,v);}void Uniform1dv(GLint l,GLsizei n,const GLdouble* v){uniforms(l,n,1,v);}void Uniform4dv(GLint l,GLsizei n,const GLdouble* v){uniforms(l,n,4,v);}
bool UsesTiledFlow(GLuint program) {
    const auto& p=ctx().programs.at(program);
    return p.linked && p.descriptor && flow::isTiled(*p.descriptor);
}
void DispatchCompute(GLuint x,GLuint y,GLuint z){
    @autoreleasepool{
        auto& s=ctx();bool completed=false;
        @try {
        auto p=s.programs.find(s.program);if(p==s.programs.end()||!p->second.linked)throw std::runtime_error("No Metal compute pipeline bound");
        if(!x||!y||!z)return;if(x>65535||y>65535||z>65535)throw std::runtime_error("Metal dispatch exceeds scheduler group limit");
        auto& program=p->second;const auto& shader=*program.descriptor;
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
        const auto observer=dispatchObserver;
        void* observerUser=dispatchObserverUser;
        const bool segmented=observer || (s.trace.active && s.trace.stages);
#else
        const bool segmented=s.trace.active && s.trace.stages;
#endif
        int observedPhase=-1;
        if(segmented) {
            const bool refresh=!std::strcmp(shader.name,"common/refresh_analysis")||
                               !std::strcmp(shader.name,"common/refresh_analysis_parallel");
            const char* phaseName=refresh?"phase":"schedule_phase";
            for(std::size_t i=0;i<shader.uniformCount;++i) {
                const auto& uniform=shader.uniforms[i];
                if(std::strcmp(uniform.name,phaseName))continue;
                if(uniform.kind==ScalarKind::Int&&uniform.components==1&&uniform.arrayCount==1&&
                   uniform.offset<=program.uniforms.size()&&program.uniforms.size()-uniform.offset>=4) {
                    std::int32_t value=-1;std::memcpy(&value,program.uniforms.data()+uniform.offset,4);
                    if(value>=0&&value<=(refresh?1:4))observedPhase=value;
                }
                break;
            }
            // Intrusive replay is opt-in and isolated from normal timings.
            // Finish uploads/earlier work before starting this stage segment.
            s.drain();
        }
        // Validate before changing bindings. The finally path closes any prior
        // serial encoder too if validation or encoding fails.
        for(std::size_t i=0;i<shader.resourceCount;++i){const auto& r=shader.resources[i];if(r.kind==ResourceKind::BufferSizes)continue;if(r.binding>=16)throw std::runtime_error("Metal resource binding out of range");
            if(r.kind==ResourceKind::StorageBuffer){const auto& bind=s.storage[r.binding];auto b=s.buffers.find(bind.name);if(b==s.buffers.end()||!b->second.object||bind.offset>b->second.size||bind.size>b->second.size-bind.offset||bind.size<r.minimumBytes)throw std::runtime_error(std::string(shader.name)+": missing or short Metal storage buffer "+r.name);}
            else{const GLint unit=r.kind==ResourceKind::SampledTexture?program.textureUnits[i]:GLint(r.binding);if(unit<0||unit>=16)throw std::runtime_error("Metal texture unit out of range");const GLuint id=r.kind==ResourceKind::SampledTexture?s.textureUnits[unit]:s.images[unit].name;auto t=s.textures.find(id);if(t==s.textures.end()||!t->second.object)throw std::runtime_error(std::string(shader.name)+": missing Metal texture "+r.name);}
        }
        if(program.uniforms.size()>4096)throw std::runtime_error("Metal scalar uniform block exceeds setBytes limit");
        auto encoder=s.computeCommands();
        {
            [encoder setComputePipelineState:program.pipeline];
            for(std::size_t i=0;i<shader.resourceCount;++i){const auto& r=shader.resources[i];
                if(r.kind==ResourceKind::BufferSizes){
                    std::array<uint32_t,31> sizes{};for(std::size_t slot=0;slot<s.storage.size();++slot)sizes[slot]=uint32_t(s.storage[slot].size);
                    [encoder setBytes:sizes.data() length:sizeof(sizes) atIndex:BufferSizesIndex];
                }
                else if(r.kind==ResourceKind::StorageBuffer){const auto& bind=s.storage[r.binding];[encoder setBuffer:s.buffers.at(bind.name).object offset:bind.offset atIndex:r.metalIndex];}
                else if(r.kind==ResourceKind::StorageImage){[encoder setTexture:s.textures.at(s.images[r.binding].name).object atIndex:r.metalIndex];}
                else{const auto unit=GLuint(program.textureUnits[i]);[encoder setTexture:s.textures.at(s.textureUnits[unit]).object atIndex:r.metalIndex];
                    auto sampler=s.samplers.find(s.samplerUnits[unit]);
                    if(sampler!=s.samplers.end()){
                        auto& sm=sampler->second;
                        if(!sm.object){auto* d=[MTLSamplerDescriptor new];d.minFilter=sm.min==GL_LINEAR?MTLSamplerMinMagFilterLinear:MTLSamplerMinMagFilterNearest;d.magFilter=sm.mag==GL_LINEAR?MTLSamplerMinMagFilterLinear:MTLSamplerMinMagFilterNearest;d.sAddressMode=MTLSamplerAddressModeClampToEdge;d.tAddressMode=MTLSamplerAddressModeClampToEdge;sm.object=[s.device newSamplerStateWithDescriptor:d];}
                        [encoder setSamplerState:sm.object atIndex:r.samplerIndex];
                    }else{
                        // A retained encoder must not inherit a sampler from a
                        // previous program when this dispatch binds none.
                        [encoder setSamplerState:nil atIndex:r.samplerIndex];
                    }
                }
            }
            if(!program.uniforms.empty())[encoder setBytes:program.uniforms.data() length:program.uniforms.size() atIndex:UniformBufferIndex];
            [encoder dispatchThreadgroups:MTLSizeMake(x,y,z) threadsPerThreadgroup:MTLSizeMake(shader.localSize[0],shader.localSize[1],shader.localSize[2])];
            ++s.submissions.computeDispatches;
        }
        if(segmented) {
            auto measured=s.command;s.drain();
            const double begin=measured.GPUStartTime,end=measured.GPUEndTime;
            const double elapsed=std::isfinite(begin)&&std::isfinite(end)&&begin>0&&end>=begin?
                                 (end-begin)*1000.0:-1.0;
#ifdef ISO_GPU_OPTIMIZATION_DIAGNOSTICS
            if(observer)observer(shader.name,observedPhase,x,y,z,elapsed,observerUser);
#endif
            if(s.trace.stages)std::fprintf(stderr,"ISO_STAGE frame=%llu shader=%s phase=%d grid=%ux%ux%u gpu_ms=%.6f\n",
                (unsigned long long)s.trace.frame,shader.name,observedPhase,x,y,z,elapsed);
        }
        if(s.trace.active && s.trace.state)s.stateDigest(shader);
        completed=true;
        } @finally {if(!completed)s.endCompute();}
        // Ordinary serial dispatches with directly bound tracked resources
        // preserve the SSBO/image dependencies. Scalar bytes are snapshotted
        // anew on EVERY dispatch, including A -> B -> A program switches.
    }
}
void MemoryBarrier(GLbitfield){} // Serial compute or completed blit encoder boundary.
// Legacy codec guards also save graphics state. That state is never touched
// by this private backend; FFGL presentation is handled by the actual GL API.
void GenVertexArrays(GLsizei n,GLuint* out){for(GLsizei i=0;i<n;++i)out[i]=ctx().handle();}
void DeleteVertexArrays(GLsizei,const GLuint*){}void BindVertexArray(GLuint){}void BindFramebuffer(GLenum,GLuint){}
GLboolean IsFramebuffer(GLuint){return GL_FALSE;}GLenum CheckFramebufferStatus(GLenum){return GL_FRAMEBUFFER_UNDEFINED;}
void GetFramebufferAttachmentParameteriv(GLenum,GLenum,GLenum,GLint* out){*out=0;}
void ViewportIndexedf(GLuint,GLfloat,GLfloat,GLfloat,GLfloat){}void ColorMaski(GLuint,GLboolean,GLboolean,GLboolean,GLboolean){}void PolygonMode(GLenum,GLenum){}
void DrawArrays(GLenum,GLint,GLsizei){throw std::runtime_error("Metal codec presentation must use the FFGL IOSurface bridge");}
void PauseTransformFeedback(){}void ResumeTransformFeedback(){}
} // namespace api
void* resolve(const char* name,void*) noexcept {
#define ISO_METAL_FUNCTION(fn) if(!std::strcmp(name,"gl" #fn))return reinterpret_cast<void*>(&api::fn);
#include "MetalFunctionList.inc"
#undef ISO_METAL_FUNCTION
    return nullptr;
}
} // namespace iso::metal

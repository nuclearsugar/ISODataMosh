#include "GpuModCompiler.hpp"
#include "GpuNativeMods.hpp"
#include "legacy/GpuLegacyMods.hpp"
#include "../../scripts/NativeScripts.h"
#include "../ComputeAPI.hpp"
#include <algorithm>
#include <stdexcept>

namespace iso {
std::string gpuNativeModSource(int id);
std::string gpuLegacyModSource();
std::string gpuModMixSource();
std::string gpuModGateSource();

int gpuModProgramKey(int id) noexcept {
    if(!id)return 0;
    if(id<100)return gpuLegacyModSupported(id)?GpuModLegacyKey:0;
    return gpuNativeModSupported(id)?id:0;
}

GpuModProgramRequest gpuModProgramRequest(int key,unsigned bay,int modId,std::uint64_t serial) {
    GpuModProgramRequest request;
    request.key=key;request.bay=bay;request.modId=modId;request.requestSerial=serial;
    if(key==GpuModMixKey){request.source=gpuModMixSource();request.label="GPU Mod mix";}
    else if(key==GpuModGateKey){request.source=gpuModGateSource();request.label="GPU Mod gate";}
    else if(key==GpuModLegacyKey){request.source=gpuLegacyModSource();request.label="GPU legacy Mods";}
    else {
        const auto* mod=iso_native_definition(key);
        if(!mod||!gpuNativeModSupported(key))throw std::runtime_error("Invalid native Mod program key");
        request.source=gpuNativeModSource(key);
        request.label="Native Mod "+std::string(mod->info.name)+" [bay="+std::to_string(bay+1)+
            " id="+std::to_string(mod->info.id)+" idea="+std::to_string(mod->idea)+"]";
    }
    return request;
}

namespace {
std::string driverLog(GLuint object,bool program) {
    GLint size=0;
    if(program)glGetProgramiv(object,GL_INFO_LOG_LENGTH,&size);
    else glGetShaderiv(object,GL_INFO_LOG_LENGTH,&size);
    if(size<=1)return "(driver supplied no info log)";
    std::vector<char> log(size,0);
    if(program)glGetProgramInfoLog(object,size,nullptr,log.data());
    else glGetShaderInfoLog(object,size,nullptr,log.data());
    return log.data();
}
}

std::uint32_t buildGpuModProgram(const GpuModProgramRequest& request) {
    const char* source=request.source.c_str();
    const GLuint shader=glCreateShader(GL_COMPUTE_SHADER);
    if(!shader)throw std::runtime_error(request.label+" shader creation failed");
    GLuint program=0;
    try {
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
        if(GLEW_VERSION_4_3&&glObjectLabel)glObjectLabel(GL_SHADER,shader,-1,request.label.c_str());
#endif
        glShaderSource(shader,1,&source,nullptr);glCompileShader(shader);
        GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok)throw std::runtime_error(request.label+" compile failed: "+driverLog(shader,false));
        program=glCreateProgram();
        if(!program)throw std::runtime_error(request.label+" program creation failed");
#if defined(_WIN32) || defined(ISO_WINDOWS_WORKER_EGL_TEST)
        if(GLEW_VERSION_4_3&&glObjectLabel)glObjectLabel(GL_PROGRAM,program,-1,request.label.c_str());
#endif
        glAttachShader(program,shader);glLinkProgram(program);
        glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok)throw std::runtime_error(request.label+" link failed: "+driverLog(program,true));
    }catch(...){if(program)glDeleteProgram(program);glDeleteShader(shader);throw;}
    glDeleteShader(shader);return program;
}
} // namespace iso

// SPDX-License-Identifier: LGPL-2.1-or-later
#include "LiveMpeg2Pipeline.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define FFG_GL_CALL __stdcall
#else
#define FFG_GL_CALL
#endif

namespace ffglitch_shader {
namespace {
using Enum=std::uint32_t;
using UInt=std::uint32_t;
using Int=std::int32_t;
using Int64=std::int64_t;
using Size=std::intptr_t;
using Bool=std::uint8_t;
constexpr Enum SSBO=0x90D2, TEXTURE_2D=0x0DE1, TEXTURE0=0x84C0, RGBA8=0x8058;
constexpr Enum ALL_BARRIERS=0xFFFFFFFFu;

#define FFG_GL_FUNCTIONS(X) \
 X(Enum,GetError,()) \
 X(const unsigned char*,GetString,(Enum)) \
 X(void,GetIntegerv,(Enum,Int*)) \
 X(void,GetIntegeri_v,(Enum,UInt,Int*)) \
 X(void,GetInteger64v,(Enum,Int64*)) \
 X(void,GetInteger64i_v,(Enum,UInt,Int64*)) \
 X(void,GetTexLevelParameteriv,(Enum,Int,Enum,Int*)) \
 X(void,GetTexParameteriv,(Enum,Enum,Int*)) \
 X(Bool,IsTexture,(UInt)) \
 X(Bool,IsBuffer,(UInt)) \
 X(void,GetBufferParameteri64v,(Enum,Enum,Int64*)) \
 X(void,UseProgram,(UInt)) \
 X(void,ActiveTexture,(Enum)) \
 X(void,BindTexture,(Enum,UInt)) \
 X(void,BindSampler,(UInt,UInt)) \
 X(void,BindBufferRange,(Enum,UInt,UInt,Size,Size)) \
 X(void,BindBufferBase,(Enum,UInt,UInt)) \
 X(void,BindBuffer,(Enum,UInt)) \
 X(void,BindImageTexture,(UInt,UInt,Int,Bool,Int,Enum,Enum)) \
 X(void,GenBuffers,(Int,UInt*)) \
 X(void,BufferData,(Enum,Size,const void*,Enum)) \
 X(void,ClearBufferData,(Enum,Enum,Enum,Enum,const void*)) \
 X(void,DeleteBuffers,(Int,const UInt*)) \
 X(void,GenSamplers,(Int,UInt*)) \
 X(void,SamplerParameteri,(UInt,Enum,Int)) \
 X(void,DeleteSamplers,(Int,const UInt*)) \
 X(UInt,CreateShader,(Enum)) \
 X(void,ShaderSource,(UInt,Int,const char* const*,const Int*)) \
 X(void,CompileShader,(UInt)) \
 X(void,GetShaderiv,(UInt,Enum,Int*)) \
 X(void,GetShaderInfoLog,(UInt,Int,Int*,char*)) \
 X(void,DeleteShader,(UInt)) \
 X(UInt,CreateProgram,()) \
 X(void,AttachShader,(UInt,UInt)) \
 X(void,LinkProgram,(UInt)) \
 X(void,GetProgramiv,(UInt,Enum,Int*)) \
 X(void,GetProgramInfoLog,(UInt,Int,Int*,char*)) \
 X(void,DeleteProgram,(UInt)) \
 X(Int,GetUniformLocation,(UInt,const char*)) \
 X(void,Uniform1i,(Int,Int)) \
 X(void,Uniform2i,(Int,Int,Int)) \
 X(void,Uniform4i,(Int,Int,Int,Int,Int)) \
 X(void,DispatchCompute,(UInt,UInt,UInt)) \
 X(void,MemoryBarrier,(Enum))

struct GL {
#define DECLARE(ret,name,args) using name##Function=ret (FFG_GL_CALL*) args; name##Function name=nullptr;
    FFG_GL_FUNCTIONS(DECLARE)
#undef DECLARE
    GL(ProcAddress loader,void* user) {
        if(!loader)throw std::invalid_argument("OpenGL procedure loader is null.");
#define LOAD(ret,name,args) name=reinterpret_cast<name##Function>(loader("gl" #name,user)); \
        if(!name)throw std::runtime_error("Missing OpenGL function gl" #name ".");
        FFG_GL_FUNCTIONS(LOAD)
#undef LOAD
    }
    void check(const char* operation) const {
        const auto error=GetError();
        if(error) {
            std::ostringstream text;text<<operation<<": OpenGL error 0x"<<std::hex<<error;
            throw std::runtime_error(text.str());
        }
    }
    Int integer(Enum token) const {Int v=0;GetIntegerv(token,&v);return v;}
    Int indexed(Enum token,UInt i) const {Int v=0;GetIntegeri_v(token,i,&v);return v;}
    Int64 indexed64(Enum token,UInt i) const {Int64 v=0;GetInteger64i_v(token,i,&v);return v;}
};

struct ComputeState {
    struct Binding {UInt name;Int64 start,size;};
    GL& g;
    UInt program,activeTexture,texture,sampler,genericBuffer;
    std::array<Binding,8> buffers{};
    std::array<Int,6> image{};
    bool active=false;
    explicit ComputeState(GL& gl):g(gl) {
        program=UInt(g.integer(0x8B8D));activeTexture=UInt(g.integer(0x84E0));
        g.ActiveTexture(TEXTURE0);texture=UInt(g.integer(0x8069));sampler=UInt(g.indexed(0x8919,0));
        g.ActiveTexture(activeTexture);genericBuffer=UInt(g.integer(0x90D3));
        for(UInt i=0;i<buffers.size();i++)
            buffers[i]={UInt(g.indexed(0x90D3,i)),g.indexed64(0x90D4,i),g.indexed64(0x90D5,i)};
        constexpr Enum tokens[]={0x8F3A,0x8F3B,0x8F3C,0x8F3D,0x8F3E,0x906E};
        for(unsigned i=0;i<image.size();i++)image[i]=g.indexed(tokens[i],0);
        g.check("capture compute host state");active=true;
    }
    void restoreUnchecked() noexcept {
        if(!active)return;
        active=false;
        g.UseProgram(program);g.ActiveTexture(TEXTURE0);g.BindTexture(TEXTURE_2D,texture);
        g.BindSampler(0,sampler);g.ActiveTexture(activeTexture);
        for(UInt i=0;i<buffers.size();i++) {
            const auto& b=buffers[i];
            if(b.name&&b.size)g.BindBufferRange(SSBO,i,b.name,Size(b.start),Size(b.size));
            else g.BindBufferBase(SSBO,i,b.name);
        }
        g.BindBuffer(SSBO,genericBuffer);
        g.BindImageTexture(0,UInt(image[0]),image[1],Bool(image[2]),image[3],Enum(image[4]),Enum(image[5]));
    }
    void restore() {restoreUnchecked();g.check("restore compute host state");}
    ~ComputeState() {restoreUnchecked();}
};

struct Buffer {UInt name=0;std::uint64_t bytes=0;};
struct Program {UInt name=0;std::unordered_map<std::string,Int> uniforms;};

void checkDimensions(int width,int height) {
    if(width<2||height<2||width>8192||height>8192||width%2||height%2)
        throw std::invalid_argument("Live YUV420 requires even visible dimensions in 2..8192.");
}
void checkConfig(const Config& c) {
    if(c.qscale<1||c.qscale>31)throw std::invalid_argument("qscale must be in 1..31.");
    if(c.searchRadius<0||c.searchRadius>32)throw std::invalid_argument("search radius must be in 0..32.");
    if(c.motionEstimation!=MotionEstimation::EPZS&&c.motionEstimation!=MotionEstimation::SAD)
        throw std::invalid_argument("Unknown motion estimation mode.");
    if(c.motionRange<0||c.motionRange>4096)throw std::invalid_argument("motion range must be in 0..4096 half-pixels.");
}
void checkParameters(const Parameters& p) {
    if(p.mv_den<1||p.mv_den>65536||p.ac_den<1||p.ac_den>65536)
        throw std::invalid_argument("Scaling denominators must be in 1..65536.");
    if(p.mv_num < -1024||p.mv_num>1024||p.ac_num < -1024||p.ac_num>1024)
        throw std::invalid_argument("Scaling numerators must be in -1024..1024.");
    if(p.mv_x < -65536||p.mv_x>65536||p.mv_y < -65536||p.mv_y>65536||p.dc_offset < -65536||p.dc_offset>65536)
        throw std::invalid_argument("Offsets must be in -65536..65536.");
    if(p.qscale_offset < -31||p.qscale_offset>31)
        throw std::invalid_argument("qscale_offset must be in -31..31.");
}

constexpr std::array<Int,64> intraMatrix={
    8,16,19,22,26,27,29,34,16,16,22,24,27,29,34,37,
    19,22,26,27,29,34,34,38,22,22,26,27,29,34,37,40,
    22,26,27,29,32,35,40,48,26,27,29,32,35,40,48,58,
    26,27,29,34,38,46,56,69,27,29,35,38,46,56,69,83};

} // namespace

struct LiveMpeg2Pipeline::Impl {
    GL gl;
    Config config;
    std::unordered_map<std::string,Program> programs;
    std::unordered_map<std::string,Buffer> buffers;
    std::array<Buffer,2> encoder{},decoder{};
    UInt sampler=0;
    int w=0,h=0,cw=0,ch=0,mbCount=0,blockCount=0,pixelCount=0,latest=-1;
    std::array<Int,3> maxGroups{};
    Int64 maxStorage=0;
    std::uint64_t frames=0,allocated=0;
    std::string renderer;

    Impl(ProcAddress loader,void* user,const std::string& directory,int width,int height,const Config& c):gl(loader,user),config(c) {
        checkDimensions(width,height);checkConfig(c);
        const auto major=gl.integer(0x821B),minor=gl.integer(0x821C);
        if(major<4||(major==4&&minor<3))throw std::runtime_error("OpenGL 4.3 or later is required.");
        const auto* r=gl.GetString(0x1F01);
        if(!r)throw std::runtime_error("A current OpenGL context is required.");
        renderer=reinterpret_cast<const char*>(r);
        ComputeState state(gl);
        try {
            for(UInt i=0;i<3;i++)gl.GetIntegeri_v(0x91BE,i,&maxGroups[i]);
            gl.GetInteger64v(0x90DE,&maxStorage);
            if(*std::min_element(maxGroups.begin(),maxGroups.end())<=0||maxStorage<=0)
                throw std::runtime_error("OpenGL returned invalid compute/storage limits.");
            for(const char* name:{"rgba_to_yuv","motion_search","prepare_motion","epzs_motion","residual","encoder_skip","forward_dct","quantize",
                                  "encoder_dequant","edit_dequant","simple_idct","edit_motion","reconstruct","yuv_to_rgba"})
                createProgram(directory,name);
            gl.GenSamplers(1,&sampler);
            for(const auto& entry:std::array<std::pair<Enum,Int>,4>{{{0x2801,0x2600},{0x2800,0x2600},{0x2802,0x812F},{0x2803,0x812F}}})
                gl.SamplerParameteri(sampler,entry.first,entry.second);
            gl.check("initialize native live sampler/programs");
            allocate(width,height);
            state.restore();
        } catch(...) {destroyOwned();throw;}
    }
    ~Impl() {destroyOwned();}

    void destroyBuffer(Buffer& b) noexcept {if(b.name)gl.DeleteBuffers(1,&b.name);b={};}
    void releaseBuffers() noexcept {
        for(auto& item:buffers)destroyBuffer(item.second);
        buffers.clear();for(auto& b:encoder)destroyBuffer(b);for(auto& b:decoder)destroyBuffer(b);
    }
    void destroyOwned() noexcept {
        releaseBuffers();
        for(auto& item:programs)if(item.second.name)gl.DeleteProgram(item.second.name);
        programs.clear();if(sampler)gl.DeleteSamplers(1,&sampler);sampler=0;
    }
    std::string log(UInt object,bool program) const {
        Int size=0;
        if(program)gl.GetProgramiv(object,0x8B84,&size);else gl.GetShaderiv(object,0x8B84,&size);
        std::vector<char> text(std::size_t(std::max(1,size)),0);
        if(program)gl.GetProgramInfoLog(object,Int(text.size()),nullptr,text.data());
        else gl.GetShaderInfoLog(object,Int(text.size()),nullptr,text.data());
        return std::string(text.data());
    }
    void createProgram(const std::string& directory,const char* label) {
        const auto path=directory+"/"+label+".comp";
        std::ifstream file(path,std::ios::binary);
        if(!file)throw std::runtime_error("Cannot read shader "+path);
        const std::string source((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        const char* ptr=source.c_str();UInt shader=gl.CreateShader(0x91B9),program=0;
        try {
            gl.ShaderSource(shader,1,&ptr,nullptr);gl.CompileShader(shader);
            Int ok=0;gl.GetShaderiv(shader,0x8B81,&ok);
            if(!ok)throw std::runtime_error(std::string(label)+" shader compile failed: "+log(shader,false));
            program=gl.CreateProgram();gl.AttachShader(program,shader);gl.LinkProgram(program);
            gl.GetProgramiv(program,0x8B82,&ok);
            if(!ok)throw std::runtime_error(std::string(label)+" shader link failed: "+log(program,true));
            gl.check("create native live program");
            programs.emplace(label,Program{program,{}});
        } catch(...) {if(program)gl.DeleteProgram(program);gl.DeleteShader(shader);throw;}
        gl.DeleteShader(shader);
    }

    Buffer makeBuffer(std::uint64_t bytes,const void* data=nullptr) {
        Buffer b{0,bytes};gl.GenBuffers(1,&b.name);
        try {
            gl.BindBuffer(SSBO,b.name);gl.BufferData(SSBO,Size(bytes),data,0x88E8);
            gl.check("allocate native live SSBO");
        } catch(...) {destroyBuffer(b);throw;}
        return b;
    }
    std::pair<UInt,UInt> dispatchShape(int count) const {
        const auto groups=(std::uint64_t(count)+63)/64;
        const auto x=std::min(groups,std::uint64_t(maxGroups[0]));
        const auto y=(groups+x-1)/x;
        if(y>std::uint64_t(maxGroups[1]))throw std::invalid_argument("Pixel dispatch exceeds OpenGL workgroup limits.");
        return {UInt(x),UInt(y)};
    }
    void allocate(int width,int height) {
        checkDimensions(width,height);
        const int newCw=(width+15)/16*16,newCh=(height+15)/16*16;
        const int mbs=newCw*newCh/256,blocks=mbs*6,pixels=newCw*newCh*3/2;
        const std::uint64_t transform=std::uint64_t(blocks)*64*4,frame=std::uint64_t(pixels)*4;
        const std::vector<std::pair<std::string,std::uint64_t>> sizes={
            {"current_yuv",frame},{"alpha",std::uint64_t(newCw)*newCh*4},
            {"vectors",std::uint64_t(mbs)*16},{"mb_meta",std::uint64_t(mbs)*16},
            {"block_meta",std::uint64_t(blocks)*16},{"vector_owners",std::uint64_t(mbs)*8},
            {"dc_reset_owner",std::uint64_t(blocks)*4},{"refresh_mask",std::uint64_t(mbs)*4},
            {"motion_statistics",std::uint64_t(mbs)*4},
            {"epzs_state",(130+std::uint64_t(mbs)*2)*4},{"epzs_trace",std::uint64_t(mbs)*16*4},
            {"encoding_residual",transform},{"fdct",transform},{"qcoeff",transform},{"matrices",1024},
            {"encoder_dequant",transform},{"encoder_residual",transform},{"dequant",transform},
            {"edited_coeff",transform},{"reconstruction_residual",transform},{"edited_vectors",std::uint64_t(mbs)*16}};
        std::uint64_t total=frame*4;
        for(const auto& item:sizes) {
            if(item.second>std::uint64_t(maxStorage)||item.second>std::uint64_t(std::numeric_limits<Size>::max()))
                throw std::invalid_argument(item.first+" exceeds GL_MAX_SHADER_STORAGE_BLOCK_SIZE.");
            total+=item.second;
        }
        if(frame>std::uint64_t(maxStorage))throw std::invalid_argument("Reference frame exceeds storage limit.");
        dispatchShape(pixels);
        if((blocks+63)/64>maxGroups[0])throw std::invalid_argument("Transform dispatch exceeds X workgroup limit.");
        std::unordered_map<std::string,Buffer> pending;
        std::array<Buffer,2> nextEncoder{},nextDecoder{};
        try {
            std::array<Int,256> matrices{};
            for(std::size_t i=0;i<64;i++) {
                matrices[i]=matrices[i+128]=intraMatrix[i];matrices[i+64]=matrices[i+192]=16;
            }
            for(const auto& item:sizes) {
                auto buffer=makeBuffer(item.second,item.first=="matrices"?matrices.data():nullptr);
                try {pending.emplace(item.first,buffer);}
                catch(...) {destroyBuffer(buffer);throw;}
            }
            for(unsigned i=0;i<2;i++){nextEncoder[i]=makeBuffer(frame);nextDecoder[i]=makeBuffer(frame);}
            for(const auto& initial:std::array<std::pair<const char*,Int>,4>{{
                    {"refresh_mask",0},{"dc_reset_owner",-1},{"epzs_state",0},{"epzs_trace",0}}}) {
                gl.BindBuffer(SSBO,pending.at(initial.first).name);
                gl.ClearBufferData(SSBO,0x8235,0x8D94,0x1404,&initial.second);
            }
            gl.MemoryBarrier(ALL_BARRIERS);
            gl.check("initialize native live resource tables");
        } catch(...) {
            for(auto& item:pending)destroyBuffer(item.second);
            for(auto& b:nextEncoder)destroyBuffer(b);
            for(auto& b:nextDecoder)destroyBuffer(b);
            throw;
        }
        releaseBuffers();buffers=std::move(pending);encoder=nextEncoder;decoder=nextDecoder;
        w=width;h=height;cw=newCw;ch=newCh;mbCount=mbs;blockCount=blocks;pixelCount=pixels;
        allocated=total;latest=-1;frames=0;
    }

    Program& use(const char* name) {auto& p=programs.at(name);gl.UseProgram(p.name);return p;}
    Int location(Program& p,const char* name) {
        auto found=p.uniforms.find(name);
        if(found!=p.uniforms.end())return found->second;
        const auto loc=gl.GetUniformLocation(p.name,name);
        if(loc<0)throw std::runtime_error(std::string("Missing active shader uniform ")+name);
        p.uniforms.emplace(name,loc);return loc;
    }
    void u(Program& p,const char* name,Int x) {gl.Uniform1i(location(p,name),x);}
    void u(Program& p,const char* name,Int x,Int y) {gl.Uniform2i(location(p,name),x,y);}
    void u(Program& p,const char* name,Int x,Int y,Int z,Int wv) {gl.Uniform4i(location(p,name),x,y,z,wv);}
    void bind(UInt index,const Buffer& b) {gl.BindBufferBase(SSBO,index,b.name);}
    void bind(UInt index,const char* name) {bind(index,buffers.at(name));}
    void bindNames(std::initializer_list<const char*> names) {UInt index=0;for(auto name:names)bind(index++,name);}
    void dispatch(UInt x,UInt y=1) {
        gl.DispatchCompute(x,y,1);gl.MemoryBarrier(ALL_BARRIERS);gl.check("native live compute dispatch");
    }
    void dispatchPixels(int count) {const auto shape=dispatchShape(count);dispatch(shape.first,shape.second);}

    void validateTexture(UInt name) {
        if(!name||!gl.IsTexture(name))throw std::invalid_argument("Borrowed texture name is not an existing GL texture.");
        gl.ActiveTexture(TEXTURE0);gl.BindTexture(TEXTURE_2D,name);
        Int tw=0,th=0,format=0,base=0;
        gl.GetTexLevelParameteriv(TEXTURE_2D,0,0x1000,&tw);gl.GetTexLevelParameteriv(TEXTURE_2D,0,0x1001,&th);
        gl.GetTexLevelParameteriv(TEXTURE_2D,0,0x1003,&format);gl.GetTexParameteriv(TEXTURE_2D,0x813C,&base);
        std::array<Int,4> swizzle{};for(unsigned i=0;i<4;i++)gl.GetTexParameteriv(TEXTURE_2D,0x8E42+i,&swizzle[i]);
        gl.check("native borrowed texture metadata");
        if(tw<w||th<h||format!=Int(RGBA8))throw std::invalid_argument("Borrowed textures require RGBA8 level zero at least the visible dimensions.");
        if(base!=0||swizzle!=std::array<Int,4>{0x1903,0x1904,0x1905,0x1906})
            throw std::invalid_argument("Borrowed textures require base level zero and identity RGBA swizzle.");
    }
    Buffer validateMask(UInt name) {
        if(!name)return buffers.at("refresh_mask");
        if(!gl.IsBuffer(name))throw std::invalid_argument("Borrowed refresh mask is not an existing GL buffer.");
        gl.BindBuffer(SSBO,name);Int64 size=0;gl.GetBufferParameteri64v(SSBO,0x8764,&size);
        gl.check("native borrowed refresh mask metadata");
        if(size<Int64(mbCount)*4)throw std::invalid_argument("Borrowed refresh mask needs one int32 per macroblock.");
        return {name,std::uint64_t(size)};
    }
    void inverse(bool clean,const Buffer& previous,const Buffer& output,const Parameters& params) {
        const char* dequant=nullptr;const char* residual=nullptr;const char* vectors=nullptr;
        if(clean) {
            auto& p=use("encoder_dequant");bindNames({"qcoeff","block_meta","matrices","encoder_dequant"});
            u(p,"block_count",blockCount);dispatch(UInt((blockCount+63)/64));
            dequant="encoder_dequant";residual="encoder_residual";vectors="vectors";
        } else {
            auto& p=use("edit_dequant");bindNames({"qcoeff","block_meta","matrices","dequant","edited_coeff","dc_reset_owner"});
            u(p,"block_count",blockCount);u(p,"intra_dc_precision",0);u(p,"q_scale_type",0);
            u(p,"ac_num",params.ac_num);u(p,"ac_den",params.ac_den);u(p,"dc_offset",params.dc_offset);
            u(p,"qscale_offset",params.qscale_offset);u(p,"dc_export_correction",0);u(p,"direct_import",1);
            dispatch(UInt((blockCount+63)/64));
            dequant="dequant";residual="reconstruction_residual";vectors="edited_vectors";
        }
        auto& idct=use("simple_idct");bind(0,dequant);bind(1,residual);
        u(idct,"block_count",blockCount);dispatch(UInt((blockCount+63)/64));
        if(!clean) {
            auto& p=use("edit_motion");bindNames({"vectors","mb_meta","edited_vectors","vector_owners"});
            u(p,"mb_count",mbCount);u(p,"mb_shape",cw/16,ch/16);u(p,"frame_shape",cw,ch);
            const int fcode=config.motionEstimation==MotionEstimation::EPZS?5:6;
            u(p,"f_code",fcode,fcode,fcode,fcode);u(p,"mv_num",params.mv_num);u(p,"mv_den",params.mv_den);
            u(p,"mv_offset",params.mv_x,params.mv_y);dispatch(UInt((mbCount+63)/64));
        }
        auto& reconstruct=use("reconstruct");bindNames({residual,"block_meta","mb_meta",vectors});
        bind(4,previous);bind(5,previous);bind(6,output);
        u(reconstruct,"frame_shape",cw,ch);u(reconstruct,"mb_width",cw/16);u(reconstruct,"pixel_count",pixelCount);
        dispatchPixels(pixelCount);
    }

    Diagnostics process(UInt input,UInt output,const Parameters& params,const FrameOptions& options) {
        checkParameters(params);
        const auto start=std::chrono::steady_clock::now();
        const int next=latest<0?0:1-latest,previous=1-next;
        const bool intra=latest<0||options.forceIntra;
        ComputeState state(gl);
        validateTexture(input);validateTexture(output);const Buffer mask=validateMask(options.refreshMask);
        gl.ActiveTexture(TEXTURE0);gl.BindTexture(TEXTURE_2D,input);gl.BindSampler(0,sampler);
        auto& inputProgram=use("rgba_to_yuv");bindNames({"current_yuv","alpha"});
        u(inputProgram,"visible_shape",w,h);u(inputProgram,"coded_shape",cw,ch);u(inputProgram,"flip_y",options.flipY?1:0);
        dispatch(UInt((cw+7)/8),UInt((ch+7)/8));

        if(config.motionEstimation==MotionEstimation::EPZS) {
            auto& prepare=use("prepare_motion");bindNames({"mb_meta","block_meta","vector_owners"});bind(3,mask);
            u(prepare,"mb_count",mbCount);u(prepare,"qscale_code",config.qscale);u(prepare,"force_intra",intra?1:0);
            dispatchPixels(mbCount);
            auto& motion=use("epzs_motion");bind(0,"current_yuv");bind(1,encoder[previous]);
            bind(2,"vectors");bind(3,"motion_statistics");bind(4,"epzs_state");bind(5,mask);bind(6,"epzs_trace");
            u(motion,"coded_shape",cw,ch);u(motion,"qscale_code",config.qscale);u(motion,"force_intra",intra?1:0);
            u(motion,"halfpel",config.halfpel?1:0);u(motion,"reset_history",latest<0?1:0);
            u(motion,"me_range",config.motionRange);u(motion,"f_code",6);u(motion,"trace_enabled",1);dispatch(1);
        } else {
            auto& motion=use("motion_search");bind(0,"current_yuv");bind(1,encoder[previous]);
            bind(2,"vectors");bind(3,"mb_meta");bind(4,"block_meta");bind(5,"vector_owners");bind(6,"motion_statistics");bind(7,mask);
            u(motion,"coded_shape",cw,ch);u(motion,"qscale_code",config.qscale);u(motion,"force_intra",intra?1:0);
            u(motion,"search_radius",config.searchRadius);u(motion,"halfpel",config.halfpel?1:0);dispatchPixels(mbCount);
        }

        auto& residual=use("residual");bind(0,"current_yuv");bind(1,encoder[previous]);
        bind(2,"vectors");bind(3,"mb_meta");bind(4,"encoding_residual");
        u(residual,"coded_shape",cw,ch);dispatchPixels(pixelCount);

        auto& skip=use("encoder_skip");bindNames({"encoding_residual","block_meta","motion_statistics"});
        u(skip,"block_count",blockCount);dispatch(UInt((blockCount+63)/64));

        auto& fdct=use("forward_dct");bindNames({"encoding_residual","fdct"});
        u(fdct,"block_count",blockCount);dispatch(UInt((blockCount+63)/64));
        auto& quant=use("quantize");bindNames({"fdct","block_meta","matrices","qcoeff"});
        u(quant,"block_count",blockCount);u(quant,"intra_dc_precision",0);u(quant,"q_scale_type",0);
        dispatch(UInt((blockCount+63)/64));

        inverse(true,encoder[previous],encoder[next],params);
        inverse(false,decoder[previous],decoder[next],params);

        auto& outputProgram=use("yuv_to_rgba");bind(0,decoder[next]);bind(1,"alpha");
        gl.BindImageTexture(0,output,0,0,0,0x88B9,RGBA8);
        u(outputProgram,"visible_shape",w,h);u(outputProgram,"coded_shape",cw,ch);u(outputProgram,"flip_y",options.flipY?1:0);
        dispatch(UInt((w+7)/8),UInt((h+7)/8));
        state.restore();latest=next;++frames;
        const auto shape=dispatchShape(pixelCount);
        Diagnostics d;d.frameCount=frames;d.allocatedBytes=allocated;d.width=w;d.height=h;d.codedWidth=cw;d.codedHeight=ch;
        d.qscaleCode=config.qscale;d.searchRadius=config.searchRadius;
        d.dispatches=config.motionEstimation==MotionEstimation::EPZS?15:14;
        d.pixelDispatchX=Int(shape.first);d.pixelDispatchY=Int(shape.second);d.intra=intra;d.halfpel=config.halfpel;
        d.externalRefreshMask=options.refreshMask!=0;
        d.submissionSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        return d;
    }
};

LiveMpeg2Pipeline::LiveMpeg2Pipeline(ProcAddress loader,void* user,const std::string& directory,
                                   int width,int height,const Config& config):
    impl_(std::make_unique<Impl>(loader,user,directory,width,height,config)) {}
LiveMpeg2Pipeline::~LiveMpeg2Pipeline()=default;
LiveMpeg2Pipeline::LiveMpeg2Pipeline(LiveMpeg2Pipeline&&) noexcept=default;
LiveMpeg2Pipeline& LiveMpeg2Pipeline::operator=(LiveMpeg2Pipeline&&) noexcept=default;
Diagnostics LiveMpeg2Pipeline::processTexture(UInt input,UInt output,const Parameters& parameters,const FrameOptions& options) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    return impl_->process(input,output,parameters,options);
}
void LiveMpeg2Pipeline::configure(const Config& config) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    checkConfig(config);
    if(config.motionEstimation!=impl_->config.motionEstimation) {impl_->latest=-1;impl_->frames=0;}
    impl_->config=config;
}
void LiveMpeg2Pipeline::resize(int width,int height) {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    checkDimensions(width,height);if(width==impl_->w&&height==impl_->h)return;
    ComputeState state(impl_->gl);impl_->allocate(width,height);state.restore();
}
void LiveMpeg2Pipeline::reset() {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    impl_->latest=-1;impl_->frames=0;
}
int LiveMpeg2Pipeline::width() const {return impl_?impl_->w:0;}
int LiveMpeg2Pipeline::height() const {return impl_?impl_->h:0;}
int LiveMpeg2Pipeline::codedWidth() const {return impl_?impl_->cw:0;}
int LiveMpeg2Pipeline::codedHeight() const {return impl_?impl_->ch:0;}
std::uint64_t LiveMpeg2Pipeline::frameCount() const {return impl_?impl_->frames:0;}
std::uint64_t LiveMpeg2Pipeline::allocatedBytes() const {return impl_?impl_->allocated:0;}
const std::string& LiveMpeg2Pipeline::renderer() const {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    return impl_->renderer;
}
BufferView LiveMpeg2Pipeline::diagnosticBuffer(const std::string& name) const {
    if(!impl_)throw std::logic_error("Pipeline was moved from.");
    if(name=="encoder_yuv"||name=="decoder_yuv") {
        if(impl_->latest<0)throw std::logic_error("No submitted live frame to inspect.");
        const auto b=name=="encoder_yuv"?impl_->encoder[impl_->latest]:impl_->decoder[impl_->latest];
        return {b.name,b.bytes};
    }
    const auto found=impl_->buffers.find(name);
    if(found==impl_->buffers.end())throw std::invalid_argument("Unknown diagnostic buffer "+name);
    return {found->second.name,found->second.bytes};
}

} // namespace ffglitch_shader

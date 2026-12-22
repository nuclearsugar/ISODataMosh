#include "NativeScripts.h"
#include "NativeScriptInternal.hpp"
#include <cstdio>
#include <exception>
#include <new>
#include <limits>
#include <cstring>
#include <iterator>
#include "NativeScriptFrame.h"

using namespace iso::scripts;
#include "NativeScriptCatalog.inc"

struct IsoNativeScripts {
    const IsoNativeDefinition *definition=nullptr;
    State state;
    Field input, output;
    std::vector<int32_t> encoded;
};

extern "C" const IsoNativeDefinition *iso_native_definition(int id) {
    if(id<=100 || id>243) return nullptr;
    for(const auto& d:native_definitions) if(d.info.id==id) return &d;
    return nullptr;
}
extern "C" const IsoNativeDefinition *iso_native_definition_at(int index) {
    return index>=0 && index<ISO_NATIVE_SCRIPT_COUNT?&native_definitions[index]:nullptr;
}
extern "C" const IsoNativeControl *iso_native_control(int index,const IsoNativeDefinition **owner) {
    for(const auto& d:native_definitions) if(index>=d.first_parameter && index<d.first_parameter+d.parameter_count) {
        if(owner) *owner=&d;
        return &d.parameters[index-d.first_parameter];
    }
    if(owner) *owner=nullptr;
    return nullptr;
}
extern "C" IsoNativeScripts *iso_native_create(int id,uint32_t seed) {
    const auto* d=iso_native_definition(id);if(!d) return nullptr;
    try {
        auto* r=new IsoNativeScripts;
        r->definition=d;r->state.idea=d->idea;r->state.seed=seed;
        return r;
    } catch(...) {return nullptr;} // STL member construction can throw too.
}
extern "C" void iso_native_destroy(IsoNativeScripts *r) {delete r;}

namespace {
int errorMessage(char* error,size_t n,const char* message) {
    if(error && n) std::snprintf(error,n,"%s",message);
    return -1;
}
bool valid(const IsoNativeMotionView& f,size_t i) {
    return f.max_blocks==1 && f.pairs && f.blocks && f.blocks[i]==1 &&
        uint32_t(f.pairs[i*2])!=0x80000000u && uint32_t(f.pairs[i*2+1])!=0x80000000u;
}
size_t ownedBytes(const IsoNativeScripts& r) {
    size_t n=(r.input.capacity()+r.output.capacity())*sizeof(Vec);
    for(const auto& f:r.state.field) n+=f.capacity()*sizeof(Vec);
    for(const auto& f:r.state.scalar) n+=f.capacity()*sizeof(double);
    for(const auto& f:r.state.history) n+=f.capacity()*sizeof(Vec);
    return n+r.encoded.capacity()*sizeof(int32_t)+r.state.labels.capacity()*sizeof(int);
}
int32_t encode(float v) {
    if(!std::isfinite(v)) return 0;
    // Finite bounded values protect the codec's signed motion arithmetic.
    return int32_t(std::round(std::clamp(double(v),-32767.0,32767.0)));
}
}
extern "C" int iso_native_edit(IsoNativeScripts* r,AVFrame* frame,
    const IsoScriptControls* controls,int apply,int triggered,uint64_t* changed,char* error,size_t n) {
    if(changed) *changed=0;
    if(!r || !frame || !controls) return errorMessage(error,n,"Missing native script state/frame");
    try {
        IsoNativeMotionView view{};
        const int status=iso_native_motion_view(frame,&view);
        if(status==0) {if(error&&n)*error=0;return 0;}
        if(status<0) return errorMessage(error,n,"Native script motion grid exceeds its supported MPEG-4 layout");
        if(r->state.width!=view.width || r->state.height!=view.height) {
            const auto seed=r->state.seed;
            r->state=State{};r->state.idea=r->definition->idea;r->state.seed=seed;
            r->state.width=view.width;r->state.height=view.height;
        }
        const size_t cells=size_t(view.width)*view.height;
        r->input.resize(cells);
        for(size_t i=0;i<cells;++i) r->input[i]=valid(view,i)?Vec{float(view.pairs[i*2]),float(view.pairs[i*2+1])}:Vec{};
        r->output=r->input;
        Params p;p.active=apply!=0;p.triggered=triggered!=0;
        for(int j=0;j<r->definition->parameter_count;++j) {
            const auto& spec=r->definition->parameters[j];
            double v=controls->customize && j<controls->nativeValueCount?controls->nativeValues[j]:spec.initial;
            if(!std::isfinite(v)) v=spec.initial;
            p.v[j]=std::clamp(v,spec.minimum,spec.maximum);
            if(spec.integer || spec.option_count) p.v[j]=std::round(p.v[j]);
        }
        const bool handled=r->state.idea<=77?processA(r->state,r->input,p,r->output):processB(r->state,r->input,p,r->output);
        if(!handled) return errorMessage(error,n,"Native script implementation is missing");
        if(r->output.size()!=cells) return errorMessage(error,n,"Native script changed the motion grid dimensions");
        if(ownedBytes(*r)>128u*1024u*1024u) return errorMessage(error,n,"Native script exceeds its 128 MiB state budget");
        ++r->state.frame;if(apply) ++r->state.activeFrame;
        if(!apply || controls->modMix == 0) {if(error&&n)*error=0;return 0;}
        r->encoded.resize(cells*2);
        for(size_t i=0;i<cells;++i) {
            r->encoded[i*2]=encode(r->output[i].x);r->encoded[i*2+1]=encode(r->output[i].y);
        }
        if (controls->modMix < 1 && view.pairs) {
            for (size_t i = 0; i < cells; ++i) {
                if (!valid(view, i)) continue;
                for (size_t axis = 0; axis < 2; ++axis) {
                    const size_t j = i * 2 + axis;
                    r->encoded[j] = iso_mod_mix_component(view.pairs[j], r->encoded[j], controls->modMix);
                }
            }
        }
        iso_native_motion_store(frame,r->encoded.data(),changed);
        if(error&&n)*error=0;return 0;
    } catch(const std::bad_alloc&) {errorMessage(error,n,"Native script memory allocation failed"); return ISO_SCRIPT_OUT_OF_MEMORY;}
      catch(const std::exception& e) {errorMessage(error,n,e.what()); return ISO_SCRIPT_EXCEPTION;}
      catch(...) {errorMessage(error,n,"Unexpected native script failure"); return ISO_SCRIPT_EXCEPTION;}
}

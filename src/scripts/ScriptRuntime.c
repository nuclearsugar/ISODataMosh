/* ISO Datamosh bounded, per-instance runner for the pinned FFglitch scripts. */
#include "ScriptRuntime.h"
#include "NativeScripts.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/ffedit.h"
#include "libavutil/json.h"
#include "libavutil/mem.h"
#include "libavutil/script_quickjs.h"
#include "libavutil/time.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct EmbeddedSource { const char *path, *source; size_t length; } EmbeddedSource;
#include "ScriptCatalog.inc"

#define ISO_SCRIPT_MEMORY_LIMIT (128u * 1024u * 1024u)
#define ISO_SCRIPT_TIME_US 200000
#define ISO_AVERAGE_MAX_HISTORY 240

typedef struct IsoNativeAverage {
    /* Allocated through QuickJS so native history shares the existing 128 MiB
     * per-instance budget. Slots grow during warmup and are then recycled. */
    int32_t *frames[ISO_AVERAGE_MAX_HISTORY];
    int64_t *sums;
    size_t words;
    unsigned width, height, head, count;
    int reference_only;
} IsoNativeAverage;

struct IsoScriptRuntime {
    FFQuickJSContext js;
    const IsoScriptInfo *info;
    JSValue entry, update;
    IsoScriptControls controls;
    int have_controls, failed;
    uint32_t automaticEpoch, gestureEpoch;
    uint32_t random_state, triggerRandom, burstStream;
    int burstRemaining, burstFrame, burstSize;
    int probabilityBypass, appliedLastFrame;
    int64_t deadline;
    char last_error[768];
    int detailed_diagnostics, reuse_feature_arenas;
    json_ctx_t *spare_arena;
    int native_average_requested, native_average_enabled;
    IsoNativeAverage average;
    IsoNativeScripts *native;
    uint32_t nativeLastPress;
    int nativeWasActive, nativeWasHeld;
};

int iso_script_count(void) { return ISO_ACTIVE_SCRIPT_COUNT+ISO_NATIVE_SCRIPT_COUNT; }
const IsoScriptInfo *iso_script_info(int id) {
    if(id>=100) {const IsoNativeDefinition *d=iso_native_definition(id);return d?&d->info:NULL;}
    return id>0 && (size_t)id<sizeof(iso_profiles)/sizeof(iso_profiles[0]) && iso_profiles[id].id ? &iso_profiles[id] : NULL;
}
static void copy_error(char *out, size_t n, const char *message) {
    if (out && n) snprintf(out,n,"%s",message ? message : "Script error");
}
static int fail(IsoScriptRuntime *r, char *out, size_t n, const char *message) {
    if (r) { r->failed=-1; snprintf(r->last_error,sizeof(r->last_error),"%s",message); }
    copy_error(out,n,message); return -1;
}
int iso_script_failure(const IsoScriptRuntime *r) { return r ? r->failed : 0; }
static int memory_failure(IsoScriptRuntime *r, char *out, size_t n, const char *message) {
    fail(r,out,n,message);
    if (r) r->failed=ISO_SCRIPT_OUT_OF_MEMORY;
    return ISO_SCRIPT_OUT_OF_MEMORY;
}
static int exception(IsoScriptRuntime *r, char *out, size_t n, const char *stage) {
    JSValue value=JS_GetException(r->js.ctx);
    const char *str=JS_ToCString(r->js.ctx,value);
    char message[768];
    snprintf(message,sizeof(message),"%s: %s",stage,str ? str : "JavaScript exception");
    if(str) JS_FreeCString(r->js.ctx,str);
    JS_FreeValue(r->js.ctx,value);
    return fail(r,out,n,message);
}
static int script_interrupt(JSRuntime *rt, void *opaque) {
    (void)rt; IsoScriptRuntime *r=opaque;
    return r->deadline && av_gettime_relative()>r->deadline;
}
static void arm(IsoScriptRuntime *r) { r->deadline=av_gettime_relative()+ISO_SCRIPT_TIME_US; }
static void disarm(IsoScriptRuntime *r) { r->deadline=0; }
static IsoScriptRuntime *self(JSContext *ctx) { return JS_GetContextOpaque(ctx); }
static JSValue host_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    /* Tutorial logs are intentionally bounded to no per-frame console output. */
    return JS_UNDEFINED;
}
static JSValue host_random(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv; IsoScriptRuntime *r=self(ctx);
    uint32_t v=r->random_state; v^=v<<13; v^=v>>17; v^=v<<5; r->random_state=v;
    return JS_NewFloat64(ctx,(double)v/4294967296.0);
}
static JSModuleDef *module_loader(JSContext *ctx, const char *name, void *opaque) {
    (void)opaque; const char *source=NULL; size_t length=0;
    for(size_t i=0;!source && i<sizeof(iso_sources)/sizeof(iso_sources[0]);++i)
        if(strcmp(iso_sources[i].path,name)==0) { source=iso_sources[i].source; length=iso_sources[i].length; }
    if(!source) { JS_ThrowReferenceError(ctx,"Only embedded script modules are available: %s",name); return NULL; }
    JSValue value=JS_Eval(ctx,source,length,name,JS_EVAL_TYPE_MODULE|JS_EVAL_FLAG_COMPILE_ONLY);
    if(JS_IsException(value)) return NULL;
    JSModuleDef *module=JS_VALUE_GET_PTR(value); JS_FreeValue(ctx,value); return module;
}
static void clear_average(IsoScriptRuntime *r) {
    for(unsigned i=0;i<ISO_AVERAGE_MAX_HISTORY;++i)
        if(r->average.frames[i]) js_free(r->js.ctx,r->average.frames[i]);
    if(r->average.sums) js_free(r->js.ctx,r->average.sums);
    memset(&r->average,0,sizeof(r->average));
}
static void close_context(IsoScriptRuntime *r) {
    iso_native_destroy(r->native);r->native=NULL;
    clear_average(r);
    if(r->js.ctx) {
        JS_FreeValue(r->js.ctx,r->entry); JS_FreeValue(r->js.ctx,r->update);
        JS_FreeValue(r->js.ctx,r->js.global_object);
        JS_FreeContext(r->js.ctx);
    }
    if(r->js.rt) JS_FreeRuntime(r->js.rt);
    memset(&r->js,0,sizeof(r->js)); r->entry=r->update=JS_UNDEFINED;
}
IsoScriptRuntime *iso_script_create(void) {
    IsoScriptRuntime *r=calloc(1,sizeof(*r));
    if(!r) return NULL;
    r->entry=r->update=JS_UNDEFINED;
    r->controls=iso_script_controls_default();
    r->detailed_diagnostics=1; r->reuse_feature_arenas=1;
    r->native_average_requested=1;
    return r;
}
void iso_script_destroy(IsoScriptRuntime *r) {
    if(!r) return;
    close_context(r);
    if(r->spare_arena) { json_ctx_free(r->spare_arena); av_free(r->spare_arena); }
    free(r);
}
void iso_script_set_burst_stream(IsoScriptRuntime *r,unsigned index) {
    if (r) r->burstStream=index;
}
void iso_script_set_options(IsoScriptRuntime *r,int diagnostics,int reuse) {
    if(!r) return;
    r->detailed_diagnostics=!!diagnostics; r->reuse_feature_arenas=!!reuse;
    if(!reuse && r->spare_arena) {
        json_ctx_free(r->spare_arena); av_freep(&r->spare_arena);
    }
}
void iso_script_set_native_average(IsoScriptRuntime *r,int enabled) {
    if(r) r->native_average_requested=!!enabled;
}
static int load_module(IsoScriptRuntime *r,char *error,size_t error_size) {
    r->js.rt=JS_NewRuntime(); if(!r->js.rt) return memory_failure(r,error,error_size,"Cannot allocate JavaScript runtime");
    JS_SetMemoryLimit(r->js.rt,ISO_SCRIPT_MEMORY_LIMIT);
    JS_SetMaxStackSize(r->js.rt,1024*1024);
    JS_SetInterruptHandler(r->js.rt,script_interrupt,r);
    JS_SetModuleLoaderFunc(r->js.rt,NULL,module_loader,r);
    r->js.ctx=JS_NewContext(r->js.rt); if(!r->js.ctx) return memory_failure(r,error,error_size,"Cannot allocate JavaScript context");
    r->js.script_fname=r->info->path; r->js.script_is_js=1;
    JS_SetContextOpaque(r->js.ctx,r);
    r->js.global_object=JS_GetGlobalObject(r->js.ctx);
    JSContext *ctx=r->js.ctx; JSValue global=r->js.global_object;
    JS_SetPropertyStr(ctx,global,"print",JS_NewCFunction(ctx,host_log,"print",1));
    JS_SetPropertyStr(ctx,global,"printf",JS_NewCFunction(ctx,host_log,"printf",1));
    JSValue console=JS_NewObject(ctx);
    const char *logs[]={"log","info","warn","error"};
    for(int i=0;i<4;++i) JS_SetPropertyStr(ctx,console,logs[i],JS_NewCFunction(ctx,host_log,logs[i],1));
    JS_SetPropertyStr(ctx,global,"console",console);
    JSValue math=JS_GetPropertyStr(ctx,global,"Math");
    JS_SetPropertyStr(ctx,math,"random",JS_NewCFunction(ctx,host_random,"random",0)); JS_FreeValue(ctx,math);
    arm(r);
    JSValue result;
    const EmbeddedSource *source=NULL;
    for(size_t i=0;i<sizeof(iso_sources)/sizeof(iso_sources[0]);++i)
        if(strcmp(iso_sources[i].path,r->info->path)==0) { source=&iso_sources[i]; break; }
    if(!source) { disarm(r); return fail(r,error,error_size,"Embedded script is missing"); }
    result=JS_EvalModule(ctx,source->source,source->length,source->path,&r->js.module);
    if(JS_IsException(result)) { disarm(r); return exception(r,error,error_size,"Load embedded script"); }
    JS_FreeValue(ctx,result);
    r->entry=JS_GetModuleExport(ctx,r->js.module,"glitch_frame");
    r->update=JS_GetModuleExport(ctx,r->js.module,"__iso_update");
    if(!JS_IsFunction(ctx,r->entry)) { disarm(r); return fail(r,error,error_size,"Script entry point is missing"); }
    JSValue setup=JS_GetModuleExport(ctx,r->js.module,"setup");
    if(JS_IsFunction(ctx,setup)) {
        JSValue args=JS_NewObject(ctx);
        JS_SetPropertyStr(ctx,args,"features",JS_NewArray(ctx));
        result=JS_Call(ctx,setup,JS_UNDEFINED,1,&args);
        JS_FreeValue(ctx,args);
        if(JS_IsException(result)) { JS_FreeValue(ctx,setup); disarm(r); return exception(r,error,error_size,"Script setup"); }
        JS_FreeValue(ctx,result);
    }
    JS_FreeValue(ctx,setup); disarm(r); copy_error(error,error_size,""); return 0;
}

int iso_script_reset(IsoScriptRuntime *r,int id,uint32_t seed,char *error,size_t error_size) {
    if(!r) return fail(NULL,error,error_size,"Missing script runtime");
    close_context(r); r->info=iso_script_info(id); r->failed=0; r->last_error[0]=0;
    r->native_average_enabled=r->native_average_requested && id==1;
    r->have_controls=0; r->controls=iso_script_controls_default();
    r->controls.seed=seed; r->random_state=seed ? seed : 0x49534f31u;
    /* Independent automatic timing; keep the original script seed and Bay 1 sequence. */
    r->triggerRandom = r->random_state ^ (r->burstStream * UINT32_C(0x9e3779b9));
    if (!r->triggerRandom) r->triggerRandom = UINT32_C(0x85ebca6b);
    r->burstFrame = r->burstSize = 0;
    r->burstRemaining = r->probabilityBypass = r->appliedLastFrame = 0;
    r->nativeLastPress=0;r->nativeWasActive=r->nativeWasHeld=0;
    if(!id) { copy_error(error,error_size,""); return 0; }
    if(!r->info) return fail(r,error,error_size,"Unknown script ID");
    if(id>=100) {
        r->native=iso_native_create(id,seed);
        if(!r->native) return memory_failure(r,error,error_size,"Cannot allocate native script state");
        copy_error(error,error_size,"");return 0;
    }
    return load_module(r,error,error_size);
}

static int bounded_int(int value,int lo,int hi) { return value<lo ? lo : value>hi ? hi : value; }
static double bounded(double value,double fallback,double lo,double hi) {
    return !isfinite(value) ? fallback : value<lo ? lo : value>hi ? hi : value;
}
int iso_script_update(IsoScriptRuntime *r,const IsoScriptControls *controls,char *error,size_t error_size) {
    if(!r || !controls) return fail(r,error,error_size,"Missing script controls");
    if(r->failed) { copy_error(error,error_size,r->last_error); return -1; }
    IsoScriptControls c=*controls;
    c.modMix=bounded(c.modMix,1,0,1);
    c.customize=!!c.customize;
    c.lengthFrames=bounded_int(c.lengthFrames,1,240);
    c.burstFrames=bounded_int(c.burstFrames,1,120);
    c.amount=bounded(c.amount,20,-500,500); c.threshold=bounded(c.threshold,95,0,1024);
    c.triggerThreshold=bounded(c.triggerThreshold,0,0,100);
    c.percent=bounded(c.percent,10,0,100); c.feedback=bounded(c.feedback,.5,0,2);
    c.nativeValueCount=bounded_int(c.nativeValueCount,0,12);
    if(r->have_controls && r->info) {
        if(r->controls.customize && !c.customize) {
            if(iso_script_reset(r,r->info->id,c.seed,error,error_size)<0) return -1;
        } else if(c.customize && (r->info->controls&ISO_CTL_LENGTH) && r->controls.lengthFrames!=c.lengthFrames) {
            /* Resize history or restart the effect phase independently of the shared burst. */
            close_context(r);
            if(load_module(r,error,error_size)<0) return -1;
        }
    }
    if(!r->have_controls || c.seed!=r->controls.seed) r->random_state=c.seed ? c.seed : 0x49534f31u;
    if(r->have_controls) {
        const IsoScriptControls *old=&r->controls;
        const int disabled=(!old->deactivated && c.deactivated) || old->disableSerial!=c.disableSerial;
        const int was_active=!old->deactivated || old->triggerHeld;
        const int active=!c.deactivated || c.triggerHeld;
        const int same_hold=old->triggerHeld && c.triggerHeld && old->triggerPress==c.triggerPress;
        if(disabled) {
            ++r->automaticEpoch;
            r->burstRemaining=0;
        }
        if((was_active && !active) || (disabled && !same_hold) ||
           (old->deactivated && old->triggerHeld && c.triggerHeld && !same_hold))
            ++r->gestureEpoch;
    }
    r->controls=c; r->have_controls=1; copy_error(error,error_size,""); return 0;
}

static JSValue controls_object(IsoScriptRuntime *r) {
    JSContext *ctx=r->js.ctx; const IsoScriptControls *c=&r->controls;
    JSValue p=JS_NewObject(ctx);
#define INT_FIELD(name) JS_SetPropertyStr(ctx,p,#name,JS_NewInt32(ctx,c->name))
#define NUM_FIELD(name) JS_SetPropertyStr(ctx,p,#name,JS_NewFloat64(ctx,c->name))
    INT_FIELD(customize); INT_FIELD(lengthFrames);
    JS_SetPropertyStr(ctx,p,"burstFrame",JS_NewInt32(ctx,r->burstFrame));
    JS_SetPropertyStr(ctx,p,"burstSize",JS_NewInt32(ctx,r->burstSize));
    INT_FIELD(triggerHeld); INT_FIELD(reverseDisplacement);
    JS_SetPropertyStr(ctx,p,"deactivated",JS_NewInt32(ctx,c->deactivated || r->probabilityBypass));
    JS_SetPropertyStr(ctx,p,"triggerPress",JS_NewUint32(ctx,c->triggerPress));
    JS_SetPropertyStr(ctx,p,"automaticEpoch",JS_NewUint32(ctx,r->automaticEpoch));
    JS_SetPropertyStr(ctx,p,"gestureEpoch",JS_NewUint32(ctx,r->gestureEpoch));
    NUM_FIELD(amount); NUM_FIELD(threshold); NUM_FIELD(percent); NUM_FIELD(feedback);
#undef INT_FIELD
#undef NUM_FIELD
    return p;
}
static int prepare(IsoScriptRuntime *r,char *error,size_t error_size) {
    if(!r || !r->info || !r->js.ctx) return fail(r,error,error_size,"No selected script");
    if(r->failed) { copy_error(error,error_size,r->last_error); return -1; }
    JS_UpdateStackTop(r->js.rt); arm(r);
    JSContext *ctx=r->js.ctx;
    if(JS_IsFunction(ctx,r->update)) {
        JSValue p=controls_object(r);
        JSValue result=JS_Call(ctx,r->update,JS_UNDEFINED,1,&p); JS_FreeValue(ctx,p);
        if(JS_IsException(result)) { disarm(r); return exception(r,error,error_size,"Update script controls"); }
        JS_FreeValue(ctx,result);
    }
    return 0;
}
static int finish(IsoScriptRuntime *r,JSValue result,char *error,size_t error_size) {
    disarm(r);
    if(JS_IsException(result)) return exception(r,error,error_size,"Execute script");
    JS_FreeValue(r->js.ctx,result); copy_error(error,error_size,""); return 0;
}

static uint64_t json_changed(const json_t *a,const json_t *b,int depth) {
    if(a==b) return 0;
    if(!a || !b || depth>24) return 1;
    unsigned ta=JSON_TYPE(a->flags),tb=JSON_TYPE(b->flags);
    size_t na=JSON_LEN(a->flags),nb=JSON_LEN(b->flags),n=na<nb ? na : nb;
    uint64_t changed=na>nb ? na-nb : nb-na;
    /* FFglitch exports some integer rows as generic arrays; QuickJS returns
     * them as packed Int32 arrays. Count changed coefficients, not a change
     * of storage representation. This includes an unmodified JPEG DC row. */
    if((ta==JSON_TYPE_ARRAY || ta==JSON_TYPE_ARRAY_OF_INTS) &&
       (tb==JSON_TYPE_ARRAY || tb==JSON_TYPE_ARRAY_OF_INTS)) {
        for(size_t i=0;i<n;++i) {
            json_t packed_a,packed_b;
            const json_t *va,*vb;
            if(ta==JSON_TYPE_ARRAY) va=a->arr->data[i];
            else { packed_a.flags=JSON_TYPE_NUMBER;packed_a.val=a->array_of_ints[i];va=&packed_a; }
            if(tb==JSON_TYPE_ARRAY) vb=b->arr->data[i];
            else { packed_b.flags=JSON_TYPE_NUMBER;packed_b.val=b->array_of_ints[i];vb=&packed_b; }
            changed+=json_changed(va,vb,depth+1);
        }
        return changed;
    }
    if(ta!=tb) return 1;
    switch(ta) {
    case JSON_TYPE_NUMBER: case JSON_TYPE_BOOL: return a->val!=b->val;
    case JSON_TYPE_STRING: return 0; /* overflow labels are not numeric edits */
    case JSON_TYPE_ARRAY_OF_INTS:
        for(size_t i=0;i<n;++i) changed+=a->array_of_ints[i]!=b->array_of_ints[i];
        return changed;
    case JSON_TYPE_ARRAY:
        for(size_t i=0;i<n;++i) changed+=json_changed(a->arr->data[i],b->arr->data[i],depth+1);
        return changed;
    case JSON_TYPE_OBJECT:
        changed=0;
        for(size_t i=0;i<na;++i) changed+=json_changed(a->obj->kvps[i].value,json_object_get((json_t*)b,a->obj->kvps[i].key),depth+1);
        return changed;
    case JSON_TYPE_MV_2DARRAY: {
        json_mv2darray_t *x=a->mv2darray,*y=b->mv2darray;
        if(x->width!=y->width || x->height!=y->height) return 1;
        size_t len=(size_t)x->width*x->height*2; changed=0;
        int blocks=x->max_nb_blocks>y->max_nb_blocks ? x->max_nb_blocks : y->max_nb_blocks;
        if(blocks>4) return 1;
        for(int k=0;k<blocks;++k) {
            if(!x->mvs[k] || !y->mvs[k]) { if(x->mvs[k]!=y->mvs[k]) ++changed; continue; }
            for(size_t i=0;i<len;++i) changed+=x->mvs[k][i]!=y->mvs[k][i];
        }
        return changed;
    }
    default: return 0;
    }
}

static const char *motion_directions[] = {"forward", "backward", "direct"};
static int motion_valid(const json_mv2darray_t *mv,size_t b) {
    return mv->max_nb_blocks==1 && mv->mvs[0] && mv->nb_blocks_array[b]==1 &&
        (uint32_t)mv->mvs[0][b*2]!=MV_NULL && (uint32_t)mv->mvs[0][b*2+1]!=MV_NULL;
}
static json_t *object_replacing(json_ctx_t *arena,json_t *source,const char *key,json_t *value) {
    json_t *copy=json_object_new(arena);
    for(size_t i=0;i<json_object_length(source);++i) {
        const json_kvp_t *entry=&source->obj->kvps[i];
        json_object_add(copy,entry->key,strcmp(entry->key,key)==0 ? value : entry->value);
    }
    json_object_done(arena,copy); return copy;
}

/* The MPEG-4 encoder uses one vector per predictive block. Intra-refresh
 * holes are NOT zero vectors in the bitstream, but many upstream DD scripts
 * assume a dense grid, including in JSON/dup() history copies. Give scripts
 * neutral samples for those holes, then restore their uncoded status below.
 * Frames with no holes retain the original conversion path exactly. */
static json_t *motion_script_view(json_ctx_t *arena,json_t *args,const json_t **protected_fields) {
    json_t *mv=json_object_get(args,"mv");
    if(!mv || JSON_TYPE(mv->flags)!=JSON_TYPE_OBJECT) return args;
    json_t *view=mv;
    for(int d=0;d<3;++d) {
        json_t *field=json_object_get(mv,motion_directions[d]);
        if(!field || JSON_TYPE(field->flags)!=JSON_TYPE_MV_2DARRAY) continue;
        const json_mv2darray_t *src=field->mv2darray;
        /* Preserve the representation of unsupported multi-partition codecs;
         * do not flatten or invent their vector layout. */
        if(src->max_nb_blocks>1 || !src->width || !src->height) continue;
        size_t n=(size_t)src->width*src->height,b=0;
        while(b<n && motion_valid(src,b)) ++b;
        if(b==n) continue;
        protected_fields[d]=field;
        json_t *dense=json_mv2darray_new(arena,src->width,src->height,1,1);
        json_mv2darray_t *dst=dense->mv2darray;
        memset(dst->nb_blocks_array,1,n);
        for(b=0;b<n;++b) if(motion_valid(src,b)) {
            dst->mvs[0][b*2]=src->mvs[0][b*2]; dst->mvs[0][b*2+1]=src->mvs[0][b*2+1];
        }
        view=object_replacing(arena,view,motion_directions[d],dense);
    }
    return view==mv ? args : object_replacing(arena,args,"mv",view);
}

static int read_motion_pair(json_t *field,size_t x,size_t y,size_t width,size_t height,
                            unsigned block, unsigned partitions, int32_t *pair) {
    if(!field) return 0;
    if(JSON_TYPE(field->flags)==JSON_TYPE_MV_2DARRAY) {
        const json_mv2darray_t *mv=field->mv2darray;
        if(mv->width!=width || mv->height!=height || block>=(unsigned)mv->max_nb_blocks || !mv->mvs[block]) return 0;
        pair[0]=mv->mvs[block][(y*width+x)*2]; pair[1]=mv->mvs[block][(y*width+x)*2+1];
        return 1;
    }
    if(JSON_TYPE(field->flags)!=JSON_TYPE_ARRAY || json_array_length(field)!=height) return 0;
    json_t *row=json_array_get(field,y);
    if(!row || JSON_TYPE(row->flags)!=JSON_TYPE_ARRAY || json_array_length(row)!=width) return 0;
    json_t *mv=json_array_get(row,x);
    if (partitions > 1) {
        if (!mv || JSON_TYPE(mv->flags) != JSON_TYPE_ARRAY || block >= json_array_length(mv)) return 0;
        mv = json_array_get(mv, block);
    }
    if(!mv || json_array_length(mv)!=2) return 0;
    if(JSON_TYPE(mv->flags)==JSON_TYPE_ARRAY_OF_INTS) {
        pair[0]=mv->array_of_ints[0];pair[1]=mv->array_of_ints[1];return 1;
    }
    if(JSON_TYPE(mv->flags)!=JSON_TYPE_ARRAY) return 0;
    for(int k=0;k<2;++k) {
        json_t *v=json_array_get(mv,k);
        if(!v || JSON_TYPE(v->flags)!=JSON_TYPE_NUMBER || v->val<INT32_MIN || v->val>INT32_MAX) return 0;
        pair[k]=(int32_t)v->val;
    }
    return 1;
}

int iso_script_mix_chain(AVFrame *dry, const AVFrame *wet, double fraction) {
    json_t *input = dry->ffedit_sd[FFEDIT_FEAT_MV];
    json_t *output = wet->ffedit_sd[FFEDIT_FEAT_MV];
    if (!input || input == output) return 1;
    if (!output) return 0;
    for (int d = 0; d < 3; ++d) {
        json_t *original = json_object_get(input, motion_directions[d]);
        if (!original || is_json_null(original)) continue;
        json_t *edited = json_object_get(output, motion_directions[d]);
        if (original == edited) continue;
        if (JSON_TYPE(original->flags) != JSON_TYPE_MV_2DARRAY) return 0;
        json_mv2darray_t *grid = original->mv2darray;
        for (size_t y = 0; y < grid->height; ++y) {
            for (size_t x = 0; x < grid->width; ++x) {
                size_t cell = y * grid->width + x;
                unsigned partitions = grid->nb_blocks_array[cell];
                for (unsigned b = 0; b < partitions; ++b) {
                    int32_t *pair = &grid->mvs[b][2 * cell];
                    if ((uint32_t)pair[0] == MV_NULL || (uint32_t)pair[1] == MV_NULL) continue;
                    int32_t result[2];
                    if (!read_motion_pair(edited, x, y, grid->width, grid->height, b, partitions, result)) return 0;
                    for (unsigned axis = 0; axis < 2; ++axis)
                        pair[axis] = iso_mod_mix_component(pair[axis], result[axis], fraction);
                }
            }
        }
    }
    return 1;
}

static int restore_motion_holes(json_ctx_t *arena,json_t *edited,const json_t **protected_fields,double fraction) {
    json_t *mv=json_object_get(edited,"mv");
    for(int d=0;d<3;++d) if(protected_fields[d]) {
        if(!mv || JSON_TYPE(mv->flags)!=JSON_TYPE_OBJECT) return 0;
        const json_mv2darray_t *original=protected_fields[d]->mv2darray;
        json_t *field=json_object_get(mv,motion_directions[d]);
        if(!field) return 0;
        json_t *restored=json_mv2darray_new(arena,original->width,original->height,1,-1);
        json_mv2darray_t *dst=restored->mv2darray;
        for(size_t y=0;y<original->height;++y) for(size_t x=0;x<original->width;++x) {
            const size_t b=y*original->width+x;
            if(!motion_valid(original,b)) continue;
            if(!read_motion_pair(field,x,y,original->width,original->height,0,1,&dst->mvs[0][b*2])) return 0;
            if (fraction < 1) {
                for (size_t axis = 0; axis < 2; ++axis) {
                    size_t j = 2*b + axis;
                    dst->mvs[0][j] = iso_mod_mix_component(original->mvs[0][j], dst->mvs[0][j], fraction);
                }
            }
            dst->nb_blocks_array[b]=1;
        }
        dst->max_nb_blocks=original->max_nb_blocks;
        for(size_t i=0;i<json_object_length(mv);++i)
            if(strcmp(mv->obj->kvps[i].key,motion_directions[d])==0) mv->obj->kvps[i].value=restored;
    }
    return 1;
}

static int average_length(const IsoScriptRuntime *r) {
    /* The original module starts at ten; host customization is applied by its
     * unchanged __iso_update adapter. iso_script_update owns normal resets. */
    return r->controls.customize ? r->controls.lengthFrames : 10;
}

static int average_reference_length(IsoScriptRuntime *r,int length,char *error,size_t n) {
    JSContext *ctx=r->js.ctx;
    JSValue p=controls_object(r);
    JS_SetPropertyStr(ctx,p,"customize",JS_NewInt32(ctx,1));
    JS_SetPropertyStr(ctx,p,"lengthFrames",JS_NewInt32(ctx,length));
    JS_UpdateStackTop(r->js.rt); arm(r);
    JSValue result=JS_Call(ctx,r->update,JS_UNDEFINED,1,&p);
    JS_FreeValue(ctx,p);
    return finish(r,result,error,n);
}

/* Non-MPEG layouts retain the original interpreter. If one appears after a
 * native run, rebuild the original script's history from the retained INPUT
 * vectors before processing it. The handoff then stays on the reference path
 * until reset. No module source or script behavior is replaced for that path. */
static int average_use_reference(IsoScriptRuntime *r,char *error,size_t n) {
    IsoNativeAverage *a=&r->average;
    const unsigned count=a->count,width=a->width,height=a->height,head=a->head;
    const size_t words=a->words;
    const int length=average_length(r);
    if(count) {
        /* A legacy customize-off -> on change can shrink Length without the
         * wrapper resetting. Upstream drops only ONE history frame and leaves
         * an oversized history permanently warming up. Replay at its retained
         * count first, then restore the actual Length to preserve that quirk. */
        if(average_reference_length(r,(int)count,error,n)<0) return -1;
        js_free(r->js.ctx,a->sums); a->sums=NULL;
        json_ctx_t arena;
        json_ctx_start(&arena,0);
        for(unsigned i=0;i<count;++i) {
            const unsigned slot=(head+i)%ISO_AVERAGE_MAX_HISTORY;
            json_t *forward=json_mv2darray_new(&arena,(int16_t)width,(int16_t)height,1,0);
            memcpy(forward->mv2darray->mvs[0],a->frames[slot],words*sizeof(int32_t));
            memset(forward->mv2darray->nb_blocks_array,1,words/2);
            json_t *mv=json_object_new(&arena);
            json_object_add(mv,"forward",forward);
            json_object_add(mv,"overflow",json_string_new(&arena,"truncate"));
            json_object_done(&arena,mv);
            json_t *args=json_object_new(&arena);
            json_object_add(args,"mv",mv); json_object_done(&arena,args);
            JS_UpdateStackTop(r->js.rt); arm(r);
            FFQuickJSObject *object=ff_quickjs_from_json(&r->js,args);
            if(!object || JS_IsException(object->jval)) {
                if(object) ff_quickjs_free_obj(&r->js,object);
                json_ctx_free(&arena); disarm(r);
                return exception(r,error,n,"Restore Average reference history");
            }
            /* The JS grid now owns its copy. Release each native slot before
             * the original script copies it into history, sharing one budget. */
            js_free(r->js.ctx,a->frames[slot]); a->frames[slot]=NULL;
            JSValue result=JS_Call(r->js.ctx,r->entry,JS_UNDEFINED,1,&object->jval);
            const int status=finish(r,result,error,n);
            ff_quickjs_free_obj(&r->js,object);
            if(status<0) { json_ctx_free(&arena); return -1; }
            json_ctx_rewind(&arena);
        }
        json_ctx_free(&arena);
        if(average_reference_length(r,length,error,n)<0) return -1;
    }
    clear_average(r); r->average.reference_only=1;
    /* Restore the adapter's original customize state and arm the real frame. */
    return prepare(r,error,n);
}

static int32_t average_component(int64_t sum,unsigned length) {
    /* Integer input sums are exact in JavaScript's double range, even at the
     * 240-frame internal limit. Match Math.round: negative ties go toward +Inf,
     * unlike lround. Signed zero becomes the same stored int32 zero. */
    int64_t value=sum/(int64_t)length;
    const int64_t remainder=sum%(int64_t)length;
    if(remainder*2>=(int64_t)length) ++value;
    else if(remainder*2<-(int64_t)length) --value;
    return (int32_t)(value<-64 ? -64 : value>63 ? 63 : value);
}

/* Returns one when handled, zero for the reference runner, or a latched error.
 * Only the forward single-vector grid emitted by our MPEG-4 path is accelerated.
 * This runs after native core edits, at the exact previous script boundary. */
static int native_average_frame(IsoScriptRuntime *r,AVFrame *frame,int require_block_mask,uint64_t *changed,
                                char *error,size_t n) {
    IsoNativeAverage *a=&r->average;
    if(!r->native_average_enabled || a->reference_only) return 0;
    json_t *mv=frame->ffedit_sd[FFEDIT_FEAT_MV];
    if(!mv) { disarm(r); copy_error(error,n,""); return 1; }
    if(JSON_TYPE(mv->flags)!=JSON_TYPE_OBJECT) goto reference;
    json_t *forward=json_object_get(mv,"forward");
    if(!forward) { disarm(r); copy_error(error,n,""); return 1; }
    /* The generic bridge has its own null canonicalization/diagnostics. Keep
     * explicit null fields there; an absent forward field above is common. */
    if(is_json_null(forward)) goto reference;
    if(JSON_TYPE(forward->flags)!=JSON_TYPE_MV_2DARRAY ||
       json_object_get(mv,"backward") || json_object_get(mv,"direct")) goto reference;
    const json_mv2darray_t *source=forward->mv2darray;
    /* 512 macroblocks corresponds to the codec's existing 8192-pixel limit.
     * Oversized/nonrectangular/partitioned inputs stay on the bounded reference. */
    if(!source->width || !source->height || source->width>512 || source->height>512 ||
       source->max_nb_blocks>1 || !source->nb_blocks_array ||
       (a->count && (a->width!=source->width || a->height!=source->height))) goto reference;
    const size_t words=(size_t)source->width*source->height*2;
    const unsigned length=(unsigned)average_length(r);
    if(!a->sums) {
        a->sums=js_mallocz(r->js.ctx,words*sizeof(*a->sums));
        if(!a->sums) return memory_failure(r,error,n,"Average history exceeds the script memory budget");
        a->words=words; a->width=source->width; a->height=source->height;
    }
    int32_t *slot;
    const int replace=a->count>=length;
    if(replace) {
        slot=a->frames[a->head]; a->frames[a->head]=NULL;
        a->head=(a->head+1)%ISO_AVERAGE_MAX_HISTORY;
        a->frames[(a->head+a->count-1)%ISO_AVERAGE_MAX_HISTORY]=slot;
    } else {
        slot=js_malloc(r->js.ctx,words*sizeof(*slot));
        if(!slot) return memory_failure(r,error,n,"Average history exceeds the script memory budget");
        a->frames[(a->head+a->count)%ISO_AVERAGE_MAX_HISTORY]=slot;
        ++a->count;
    }
    if(r->controls.modMix == 0 || ((r->controls.deactivated || r->probabilityBypass) && !r->controls.triggerHeld)) {
        // Maintain the clean sliding window without exporting a replacement field.
        for(size_t b=0;b<words/2;++b) {
            const int valid=motion_valid(source,b);
            for(unsigned k=0;k<2;++k) {
                const size_t i=b*2+k;
                const int32_t incoming=valid ? source->mvs[0][i] : 0;
                a->sums[i]+=(int64_t)incoming-(replace ? slot[i] : 0);
                slot[i]=incoming;
            }
        }
        disarm(r); copy_error(error,n,""); return 1;
    }
    json_t *output=json_mv2darray_new(frame->jctx,(int16_t)source->width,(int16_t)source->height,1,-1);
    json_mv2darray_t *destination=output->mv2darray;
    destination->max_nb_blocks=source->max_nb_blocks;
    /* A full-wet final Average uses the reference bridge's implicit mask on
     * dense grids. Intermediate, partially mixed and sparse grids need an
     * explicit count for each coded block, including valid zero vectors. */
    int write_block_mask=require_block_mask;
    for(size_t b=0;!write_block_mask && b<words/2;++b)
        write_block_mask=!motion_valid(source,b);
    for(size_t b=0;b<words/2;++b) {
        const int valid=motion_valid(source,b);
        for(unsigned k=0;k<2;++k) {
            const size_t index=b*2+k;
            const int32_t incoming=valid ? source->mvs[0][index] : 0;
            a->sums[index]+=(int64_t)incoming-(replace ? slot[index] : 0);
            slot[index]=incoming;
            if(valid) destination->mvs[0][index]=a->count==length ?
                average_component(a->sums[index],length) : incoming;
            if(valid && r->controls.modMix < 1)
                destination->mvs[0][index]=iso_mod_mix_component(incoming,destination->mvs[0][index],r->controls.modMix);
        }
        destination->nb_blocks_array[b]=write_block_mask && valid;
    }
    json_t *edited=json_object_new(frame->jctx);
    int have_overflow=0;
    for(size_t i=0;i<json_object_length(mv);++i) {
        const json_kvp_t *entry=&mv->obj->kvps[i];
        json_t *value=entry->value;
        if(strcmp(entry->key,"forward")==0) value=output;
        else if(strcmp(entry->key,"overflow")==0) {
            value=json_string_new(frame->jctx,"truncate"); have_overflow=1;
        }
        json_object_add(edited,entry->key,value);
    }
    if(!have_overflow) json_object_add(edited,"overflow",json_string_new(frame->jctx,"truncate"));
    json_object_done(frame->jctx,edited);
    if(changed && r->detailed_diagnostics) *changed=json_changed(mv,edited,0);
    frame->ffedit_sd[FFEDIT_FEAT_MV]=edited;
    disarm(r); copy_error(error,n,""); return 1;

reference:
    return average_use_reference(r,error,n)<0 ? -1 : 0;
}

static int collects_history(const IsoScriptRuntime *r) {
    if(r->native) {const IsoNativeDefinition *d=iso_native_definition(r->info->id);return d && d->stateful;}
    switch(r->info->id) {
    case 1: case 3: case 4: case 9: case 23: case 71: case 72:
        return 1; /* Average, Shake 1/2, Delay, Ring Buffer and both temporal blurs. */
    default: return 0;
    }
}

int iso_script_needs_frame(const IsoScriptRuntime *r) {
    return r && r->info && (!r->controls.deactivated || r->controls.triggerHeld || collects_history(r));
}

/* Roll once per eligible frame outside a burst. Keep timing random draws
 * independent of random edits to the vectors and of manual button presses. */
static int next_burst_frame(IsoScriptRuntime *r) {
    const IsoScriptControls *c=&r->controls;
    if(c->deactivated) return 0;
    if(r->burstRemaining==0) {
        if(c->triggerThreshold>=100) return 0;
        if(c->triggerThreshold>0) {
            uint32_t draw=r->triggerRandom;
            draw^=draw<<13; draw^=draw>>17; draw^=draw<<5;
            r->triggerRandom=draw;
            if((double)draw*(100.0/4294967296.0)<c->triggerThreshold) return 0;
        }
        r->burstSize = c->burstFrames;
        r->burstRemaining = r->burstSize;
    }
    --r->burstRemaining;
    return r->burstSize - r->burstRemaining;
}

int iso_script_edit_frame(IsoScriptRuntime *r,AVFrame *frame,const char *codec,uint64_t *changed_values,char *error,size_t error_size) {
    return iso_script_edit_bay_frame(r,frame,codec,0,changed_values,error,error_size);
}

int iso_script_edit_bay_frame(IsoScriptRuntime *r,AVFrame *frame,const char *codec,int has_next,
                              uint64_t *changed_values,char *error,size_t error_size) {
    if(changed_values) *changed_values=0;
    if(!frame || !frame->jctx) return fail(r,error,error_size,"Missing exported FFglitch frame");
    if(r && r->info && !r->failed && !iso_script_needs_frame(r)) {
        copy_error(error,error_size,""); return 0;
    }
    if(r && r->info && !r->failed && r->controls.customize) {
        json_t *motion=frame->ffedit_sd[FFEDIT_FEAT_MV];
        json_t *forward=motion && JSON_TYPE(motion->flags)==JSON_TYPE_OBJECT ? json_object_get(motion,"forward") : NULL;
        if(!forward || is_json_null(forward)) { copy_error(error,error_size,""); return 0; }
        r->burstFrame=next_burst_frame(r);
        r->probabilityBypass=!r->burstFrame && !r->controls.triggerHeld;
        if(r->probabilityBypass && r->appliedLastFrame &&
           r->info->id==23) ++r->gestureEpoch;
        r->appliedLastFrame=!r->probabilityBypass;
        // Split Phase advances its phase clock on eligible automatic frames.
        if(r->probabilityBypass && !collects_history(r) && r->info->id!=27) {
            copy_error(error,error_size,""); return 0;
        }
    } else if(r) {
        r->probabilityBypass=0;
    }
    if(r && r->failed) {copy_error(error,error_size,r->last_error);return -1;}
    if(r && r->native) {
        const int active=(!r->controls.deactivated && !r->probabilityBypass) || r->controls.triggerHeld;
        const int triggered=active && ((!r->nativeWasActive) ||
            (r->controls.triggerHeld && (!r->nativeWasHeld || r->nativeLastPress!=r->controls.triggerPress)) ||
            (!r->controls.triggerHeld && r->burstFrame==1));
        r->nativeLastPress=r->controls.triggerPress;r->nativeWasHeld=r->controls.triggerHeld;r->nativeWasActive=active;
        const int status=iso_native_edit(r->native,frame,&r->controls,active,triggered,
                                         r->detailed_diagnostics?changed_values:NULL,error,error_size);
        if(status<0) {r->failed=status;copy_error(r->last_error,sizeof(r->last_error),error);}
        return status;
    }
    if(prepare(r,error,error_size)<0) return -1;
    const int require_block_mask=has_next || r->controls.modMix < 1;
    const int native=native_average_frame(r,frame,require_block_mask,changed_values,error,error_size);
    if(native) return native<0 ? -1 : 0;
    JSContext *ctx=r->js.ctx;
    json_t *args=json_object_new(frame->jctx);
    for(int i=0;i<FFEDIT_FEAT_LAST;++i) if(frame->ffedit_sd[i]) json_object_add(args,ffe_feat_to_str(i),frame->ffedit_sd[i]);
    json_object_done(frame->jctx,args);
    const json_t *protected_fields[3]={NULL,NULL,NULL};
    json_t *script_args=motion_script_view(frame->jctx,args,protected_fields);
    FFQuickJSObject *object=ff_quickjs_from_json(&r->js,script_args);
    if(!object || JS_IsException(object->jval)) { if(object) ff_quickjs_free_obj(&r->js,object); disarm(r); return exception(r,error,error_size,"Convert FFglitch frame to script"); }
    JSValue stream=JS_NewObject(ctx);
    JS_SetPropertyStr(ctx,stream,"codec",JS_NewString(ctx,codec ? codec : "mpeg4"));
    JS_SetPropertyStr(ctx,stream,"stream_index",JS_NewInt32(ctx,0));
    JSValue values[]={object->jval,stream};
    JSValue result=JS_Call(ctx,r->entry,JS_UNDEFINED,2,values); JS_FreeValue(ctx,stream);
    if(finish(r,result,error,error_size)<0) { ff_quickjs_free_obj(&r->js,object); return -1; }
    if(r->controls.modMix == 0 || ((r->controls.deactivated || r->probabilityBypass) && !r->controls.triggerHeld)) {
        ff_quickjs_free_obj(&r->js,object);
        return 0;
    }
    json_ctx_t *new_context=r->spare_arena; r->spare_arena=NULL;
    if(!new_context) {
        new_context=av_mallocz(sizeof(*new_context));
        if(new_context) json_ctx_start(new_context,0);
    }
    if(!new_context) { ff_quickjs_free_obj(&r->js,object); return memory_failure(r,error,error_size,"Cannot allocate edited feature arena"); }
    json_t *edited=ff_quickjs_to_json(new_context,&r->js,object);
    ff_quickjs_free_obj(&r->js,object);
    if(!edited || JSON_TYPE(edited->flags)!=JSON_TYPE_OBJECT) {
        json_ctx_free(new_context); av_free(new_context); return fail(r,error,error_size,"Script returned invalid feature data");
    }
    // Legacy JS can return ordinary nested arrays. A following native Mod reads
    // the codec's typed grid and needs the incoming block validity mask.
    if (require_block_mask) {
        json_t *mv = frame->ffedit_sd[FFEDIT_FEAT_MV];
        for (int d = 0; mv && d < 3; ++d) {
            json_t *field = json_object_get(mv, motion_directions[d]);
            if (field && JSON_TYPE(field->flags) == JSON_TYPE_MV_2DARRAY)
                protected_fields[d] = field;
        }
    }
    if(!restore_motion_holes(new_context,edited,protected_fields,r->controls.modMix)) {
        json_ctx_free(new_context); av_free(new_context);
        return fail(r,error,error_size,"Script returned invalid motion-vector layout");
    }
    uint64_t changed=r->detailed_diagnostics ? json_changed(args,edited,0) : 0;
    json_ctx_t *old_context=frame->jctx;
    if(r->reuse_feature_arenas && json_ctx_allocated_bytes(old_context)<=8u*1024u*1024u &&
       json_ctx_rewind(old_context)) r->spare_arena=old_context;
    else { json_ctx_free(old_context); av_free(old_context); }
    frame->jctx=new_context;
    memset(frame->ffedit_sd,0,sizeof(frame->ffedit_sd));
    for(int i=0;i<FFEDIT_FEAT_LAST;++i) frame->ffedit_sd[i]=json_object_get(edited,ffe_feat_to_str(i));
    if(changed_values) *changed_values=changed;
    return 0;
}

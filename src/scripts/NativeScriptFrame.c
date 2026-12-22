#include "NativeScriptFrame.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/ffedit.h"
#include "libavutil/json.h"
#include <string.h>

static int valid(const json_mv2darray_t *f,size_t i) {
    return f->max_nb_blocks==1 && f->mvs[0] && f->nb_blocks_array && f->nb_blocks_array[i]==1 &&
        (uint32_t)f->mvs[0][i*2]!=MV_NULL && (uint32_t)f->mvs[0][i*2+1]!=MV_NULL;
}
int iso_native_motion_view(AVFrame *frame,IsoNativeMotionView *view) {
    if(!frame || !frame->jctx || !view) return -1;
    memset(view,0,sizeof(*view));
    json_t *mv=frame->ffedit_sd[FFEDIT_FEAT_MV];
    json_t *forward=mv && JSON_TYPE(mv->flags)==JSON_TYPE_OBJECT?json_object_get(mv,"forward"):NULL;
    if(!forward || is_json_null(forward)) return 0;
    if(JSON_TYPE(forward->flags)!=JSON_TYPE_MV_2DARRAY) return -1;
    const json_mv2darray_t *src=forward->mv2darray;
    if(src->width<=0 || src->height<=0 || src->width>512 || src->height>512 || src->max_nb_blocks>1) return -1;
    view->width=src->width;view->height=src->height;view->max_blocks=src->max_nb_blocks;
    view->pairs=src->mvs[0];view->blocks=src->nb_blocks_array;
    return 1;
}
int iso_native_motion_store(AVFrame *frame,const int32_t *pairs,uint64_t *changed) {
    json_t *mv=frame->ffedit_sd[FFEDIT_FEAT_MV];
    const json_mv2darray_t *src=json_object_get(mv,"forward")->mv2darray;
    json_t *replacement=json_mv2darray_new(frame->jctx,src->width,src->height,1,-1);
    json_mv2darray_t *dst=replacement->mv2darray;dst->max_nb_blocks=src->max_nb_blocks;
    uint64_t edits=0;const size_t cells=(size_t)src->width*src->height;
    for(size_t i=0;i<cells;++i) if(valid(src,i)) {
        dst->nb_blocks_array[i]=1;
        dst->mvs[0][i*2]=pairs[i*2];dst->mvs[0][i*2+1]=pairs[i*2+1];
        edits+=pairs[i*2]!=src->mvs[0][i*2];edits+=pairs[i*2+1]!=src->mvs[0][i*2+1];
    }
    json_t *edited=json_object_new(frame->jctx);int overflow=0;
    for(size_t i=0;i<json_object_length(mv);++i) {
        const json_kvp_t *entry=&mv->obj->kvps[i];json_t *value=entry->value;
        if(strcmp(entry->key,"forward")==0) value=replacement;
        else if(strcmp(entry->key,"overflow")==0) {value=json_string_new(frame->jctx,"truncate");overflow=1;}
        json_object_add(edited,entry->key,value);
    }
    if(!overflow) json_object_add(edited,"overflow",json_string_new(frame->jctx,"truncate"));
    json_object_done(frame->jctx,edited);frame->ffedit_sd[FFEDIT_FEAT_MV]=edited;
    if(changed) *changed=edits;
    return 0;
}

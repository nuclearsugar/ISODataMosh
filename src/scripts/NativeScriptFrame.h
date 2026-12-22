#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AVFrame AVFrame;
typedef struct IsoNativeMotionView {
    int width,height,max_blocks;
    const int32_t *pairs;
    const uint8_t *blocks;
} IsoNativeMotionView;
/* 1: supported motion grid; 0: no eligible grid; -1: unsupported layout. */
int iso_native_motion_view(AVFrame *frame,IsoNativeMotionView *view);
int iso_native_motion_store(AVFrame *frame,const int32_t *pairs,uint64_t *changed);
#ifdef __cplusplus
}
#endif

// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include "MetalShaderRegistry.hpp"
#include <cstring>

namespace iso::metal::flow {
// A pass consumes an immutable input plane and produces a disjoint plane.
// All supported quality settings end on an even number of four-step passes.
template<class Dispatch>
inline void encode(int width, int height, int iterations, Dispatch dispatch) {
    const unsigned groups = unsigned(width * height + 63) / 64;
    dispatch(24, groups, 1); // reset, read vectors, per-group sums
    dispatch(25, 1, 1);      // translation
    dispatch(61, groups, 1); // affine products
    dispatch(62, 1, 1);      // ordered FP32 statistics
    dispatch(8, groups, 1);  // residual
    dispatch(9, groups, 1);  // divergence and warm start
    dispatch(10, 1, 1);      // ordered divergence average
    for (int k = 0; k < iterations; k += 4)
        dispatch(k + 4 == iterations ? 72 : (k & 4) ? 71 : 70,
                 unsigned(width + 15) / 16, unsigned(height + 15) / 16);
    dispatch(1, groups, 1); // normalize into next frame's initial plane and emit
}

// The existing bay allocation has room for eight padded FP32 columns in
// buffer 2, four tightly packed planes and coefficients in 3, and one
// float4 per group in 4. No new allocations, CPU transfers or SIMD assumptions.
inline constexpr char source[] = R"ISOFLOW(
#include <metal_stdlib>
using namespace metal;

struct FlowUniforms {
    int2 shape;
    int hostReset, hostApply, phase, hostTriggered, useSchedule, invocationOffset;
    uint editSeed, hostActiveIndex;
    int4 hostSchedule;
    float4 hostClocks;
    float4 controls[12], waveFrequency[8], waveDirection[8], constants;
    float hostTick;
    int sortWidth, sortRead, sortMode;
};

// Match the explicit SPIRV-Cross multiply/add boundaries of the original
// Metal program. In particular, a multiply followed by an add is not an FMA.
inline float fm(float a, float b) { return fma(a, b, 0.0f); }
inline float fa(float a, float b) { return fma(1.0f, a, b); }
inline float fs(float a, float b) { return fma(-1.0f, b, a); }
inline float center(int i, int size) { return fs(float(i), fm(float(size-1), 0.5f)); }
inline int quantizeFlow(float x) {
    x = fast::clamp(x, -2048.0f, 2048.0f);
    int n = int(x);
    float f = x - float(n);
    return n + int(f >= 0.5f) - int(f <= -0.5f);
}

// Issue independent loads in batches. Each column has one accumulator,
// including the unpadded tail. Reassociation here changes motion vectors.
inline float orderedFlowSum(const device float* column, int n) {
    float sum = 0.0f;
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        float values[16];
        #pragma unroll
        for (int k = 0; k < 16; ++k) values[k] = column[j+k];
        #pragma unroll
        for (int k = 0; k < 16; ++k) sum = fa(sum, values[k]);
    }
    for (; j < n; ++j) sum = fa(sum, column[j]);
    return sum;
}

// Integer input sums are exact in FP32 only under the bound in phase 25.
inline void reduceFlow(threadgroup float4* sums, int lane, float4 value) {
    sums[lane] = value;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    for (int step = 32; step != 0; step >>= 1) {
        if (lane < step) {
            float4 a = sums[lane], b = sums[lane+step];
            sums[lane] = float4(a.xy+b.xy, max(a.z,b.z), 0.0f);
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
}

// A 24x24 source tile supplies a four-cell halo for a 16x16 output.
// Reapply the clamped boundary at *every* iteration, including 1xN grids.
// Invalid halo cells are never referenced. All lanes reach each barrier.
inline void flowStep(threadgroup const float* from, threadgroup float* to,
                     threadgroup const float* rhs, int2 origin, int2 shape,
                     int lane, int inset) {
    const int side = 24 - 2*inset;
    for (int j = lane; j < side*side; j += 64) {
        int tx = j % side + inset, ty = j / side + inset;
        int x = origin.x + tx, y = origin.y + ty;
        if (uint(x) >= uint(shape.x) || uint(y) >= uint(shape.y)) continue;
        int p = ty*24 + tx;
        float lr = fa(from[p-int(x>0)], from[p+int(x+1<shape.x)]);
        float lru = fa(lr, from[p-(y>0 ? 24 : 0)]);
        float allFour = fa(lru, from[p+(y+1<shape.y ? 24 : 0)]);
        to[p] = fm(0.25f, fs(allFour, rhs[p]));
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
}

kernel void main0(const device int4* inputField [[buffer(0)]],
                  device int4* outputField [[buffer(1)]],
                  device float* work [[buffer(2)]],
                  device float* planes [[buffer(3)]],
                  device float4* partial [[buffer(4)]],
                  device uint* meta [[buffer(6)]],
                  const device uint* invocation [[buffer(7)]],
                  constant FlowUniforms& u [[buffer(30)]],
                  uint laneID [[thread_index_in_threadgroup]],
                  uint3 group [[threadgroup_position_in_grid]],
                  uint3 tid [[thread_position_in_grid]]) {
    threadgroup float4 sums[64];
    threadgroup float a[576], b[576], rhs[576];
    const int lane = int(laneID), i = int(tid.x);
    const int w = u.shape.x, h = u.shape.y, n = w*h;
    const int pitch = (n+15) & ~15;
    const int phase = u.phase, q = 4*n;

    // Phase 24 has no metadata readers. An unscheduled reset stays pending
    // until the first solver invocation, as in phases 14 and 15 of native_125.
    if (phase == 24 && i == 0 && u.hostReset != 0) {
        for (int k = 1; k < 32; ++k) meta[k] = 0u;
        meta[0] = 1u;
    }
    if (u.useSchedule != 0 && invocation[u.invocationOffset] == 0u) {
        if (phase == 1 && i < n)
            for (int p = 0; p < 4; ++p) outputField[4*i+p] = inputField[4*i+p];
        return;
    }

    if (phase == 24) {
        float2 v = float2(0.0f);
        if (i < n) {
            int4 raw = inputField[4*i];
            if (raw.z != 0 && raw.w == 1 && raw.x != int(0x80000000u) && raw.y != int(0x80000000u))
                v = float2(raw.xy);
            work[i] = v.x;
            work[pitch+i] = v.y;
        }
        reduceFlow(sums, lane, float4(v, max(abs(v.x),abs(v.y)), 0.0f));
        if (lane == 0) partial[group.x] = sums[0];
        return;
    }
    if (phase == 25) {
        float4 v = float4(0.0f);
        for (int j = lane; j < (n+63)/64; j += 64) {
            float4 t = partial[j];
            v.xy += t.xy;
            v.z = max(v.z,t.z);
        }
        reduceFlow(sums, lane, v);
        if (lane < 2) {
            float total = sums[0].z <= float(16777216/n)
                        ? sums[0][lane] : orderedFlowSum(work+lane*pitch,n);
            planes[q+8+lane] = total * (1.0f/float(n));
        }
        return;
    }
    if (phase == 61) {
        if (i >= n) return;
        float dx = center(i%w,w), dy = center(i/w,h);
        float ux = fs(work[i],planes[q+8]), uy = fs(work[pitch+i],planes[q+9]);
        work[i] = ux;
        work[pitch+i] = uy;
        work[2*pitch+i] = fm(ux,dx);
        work[3*pitch+i] = fm(ux,dy);
        work[4*pitch+i] = fm(uy,dx);
        work[5*pitch+i] = fm(uy,dy);
        if (meta[0] != 0u) {
            work[6*pitch+i] = fm(dx,dx);
            work[7*pitch+i] = fm(dy,dy);
        }
        return;
    }
    if (phase == 62) {
        bool reset = meta[0] != 0u;
        if (lane < (reset ? 6 : 4))
            a[lane] = orderedFlowSum(work+(lane+2)*pitch,n);
        threadgroup_barrier(mem_flags::mem_threadgroup);
        if (lane == 0) {
            if (reset) { planes[q+10] = a[4]; planes[q+11] = a[5]; }
            float xx = planes[q+10], yy = planes[q+11];
            float axx = xx > 1.0e-8f ? a[0]/xx : 0.0f;
            float axy = yy > 1.0e-8f ? a[1]/yy : 0.0f;
            float ayx = xx > 1.0e-8f ? a[2]/xx : 0.0f;
            float ayy = yy > 1.0e-8f ? a[3]/yy : 0.0f;
            planes[q] = axx; planes[q+1] = axy; planes[q+2] = ayx; planes[q+3] = ayy;
            planes[q+4] = fm(0.5f,fa(axy,ayx));
            planes[q+5] = fm(0.5f,fs(ayx,axy));
        }
        return;
    }
    if (phase == 10) {
        if (lane == 0) planes[q+6] = orderedFlowSum(planes+2*n,n)/float(n);
        return;
    }
    if (phase >= 70 && phase <= 72) {
        int2 origin = int2(group.xy)*16 - int2(4);
        int src = phase == 70 ? 0 : n;
        int dst = phase == 70 ? n : (phase == 71 ? 0 : 3*n);
        float average = planes[q+6];
        for (int j = lane; j < 576; j += 64) {
            int x = origin.x+j%24, y = origin.y+j/24;
            if (uint(x) >= uint(w) || uint(y) >= uint(h)) continue;
            int cell = y*w+x;
            a[j] = planes[src+cell];
            rhs[j] = fs(planes[2*n+cell],average);
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
        flowStep(a,b,rhs,origin,u.shape,lane,1);
        flowStep(b,a,rhs,origin,u.shape,lane,2);
        flowStep(a,b,rhs,origin,u.shape,lane,3);
        flowStep(b,a,rhs,origin,u.shape,lane,4);
        for (int j = lane; j < 256; j += 64) {
            int x = origin.x+4+j%16, y = origin.y+4+j/16;
            if (x < w && y < h)
                planes[dst+y*w+x] = a[(4+j/16)*24+4+j%16];
        }
        return;
    }
    if (i >= n) return;
    int x = i%w, y = i/w;
    float dx = center(x,w), dy = center(y,h);
    if (phase == 8) {
        work[i] = fs(work[i],fa(fm(planes[q],dx),fm(planes[q+1],dy)));
        work[pitch+i] = fs(work[pitch+i],fa(fm(planes[q+2],dx),fm(planes[q+3],dy)));
        return;
    }
    int l = i-int(x>0), r = i+int(x+1<w);
    int top = i-(y>0 ? w : 0), bottom = i+(y+1<h ? w : 0);
    if (phase == 9) {
        float v = fs(fa(fs(work[r],work[l]),work[pitch+bottom]),work[pitch+top]);
        planes[2*n+i] = fm(0.5f,v);
        if (meta[0] != 0u) planes[i] = 0.0f;
        return;
    }
    // Phase 1 reads only the immutable final plane for the gradient. Write
    // the normalized solution to plane zero for next frame, without a race.
    float anchor = planes[3*n];
    const device float* phi = planes+3*n;
    planes[i] = fs(phi[i],anchor);
    float gx = fm(0.5f,fs(fs(phi[r],anchor),fs(phi[l],anchor)));
    float gy = fm(0.5f,fs(fs(phi[bottom],anchor),fs(phi[top],anchor)));
    float ex = fa(fa(fm(planes[q],dx),fm(planes[q+4],dy)),gx);
    float ey = fa(fa(fm(planes[q+4],dx),fm(planes[q+3],dy)),gy);
    float rx = fs(fa(fm(-planes[q+5],dy),work[i]),gx);
    float ry = fs(fa(fm(planes[q+5],dx),work[pitch+i]),gy);
    float rot = fm(u.controls[0].x,0.01f), expGain = fm(u.controls[1].x,0.01f);
    float translation = fm(u.controls[2].x,0.01f);
    int4 outVector = inputField[i*4];
    outVector.x = quantizeFlow(fa(fa(rx*rot,ex*expGain),planes[q+8]*translation));
    outVector.y = quantizeFlow(fa(fa(ry*rot,ey*expGain),planes[q+9]*translation));
    outputField[i*4] = outVector;
    for (int p = 1; p < 4; ++p) outputField[i*4+p] = inputField[i*4+p];
    if (i == 0) meta[0] = 0u;
}
)ISOFLOW";

// Keep the reference address as the source-lookup key. If the ABI changes,
// require review before selecting the hand-written replacement.
inline const Shader* tiled(const Shader* original) noexcept {
    if (!original || original->sourceHash != 0xe2025426965f4b05ULL ||
        std::strcmp(original->name,"mods/native_125") || original->uniformBytes != 560 ||
        original->localSize[0] != 64 || original->resourceCount != 7) return nullptr;
    static const Shader optimized = [original] {
        Shader result = *original;
        result.name = "mods/native_125_tiled";
        result.msl = source;
        return result;
    }();
    return &optimized;
}
inline bool isTiled(const Shader& shader) noexcept { return shader.msl == source; }
} // namespace iso::metal::flow

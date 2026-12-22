"""Fail-closed, Metal-only Detect Cut decision transformation.

The original GLSL lookup key and original MSL remain unmodified. This candidate
is outside the lookup registry. The runtime selects it by default after
checking pipeline limits. Pinning both inputs prevents an unrelated translator or
source change from silently receiving an obsolete text transformation.
"""
from __future__ import annotations
import hashlib

REFERENCE_NAME = 'common/refresh_analysis'
CANDIDATE_NAME = 'common/refresh_analysis_parallel'
SOURCE_SHA256 = '9fd13cc853b79ce35b6cc990c16f6617a5043238ace28c6fd7afaffba5dc2011'
REFERENCE_MSL_SHA256 = '17734d2b0afcd6246231d1300ecb96a4dfbe6bf37bdbb9326e8fd09b8dcd3295'
SCRATCH_BYTES = 21956  # array payload only; runtime checks compiled allocation.


def transform(name: str, source: str, msl: str) -> str:
    if name != REFERENCE_NAME:
        raise ValueError('parallel refresh requires the exact canonical shader identity')
    if hashlib.sha256(source.encode()).hexdigest() != SOURCE_SHA256:
        raise ValueError('parallel refresh canonical GLSL changed; re-audit transformation')
    if hashlib.sha256(msl.encode()).hexdigest() != REFERENCE_MSL_SHA256:
        raise ValueError('parallel refresh reference MSL changed; re-audit transformation')
    signature = 'uint3 gl_GlobalInvocationID [[thread_position_in_grid]])'
    if msl.count(signature) != 1:
        raise ValueError('parallel refresh entry point changed')
    msl = msl.replace(signature, 'uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint isoLane [[thread_index_in_threadgroup]])', 1)
    anchor = '    int id = int(gl_GlobalInvocationID.x);\n'
    scratch = '''    // Separate writers: one histogram and one count for each of 64 lanes.
    // Keep every change at its original cell index for the ordered float sum.
    threadgroup float isoChanges[2304];
    threadgroup uint isoLaneBins[64 * 48];
    threadgroup uint isoChanged[64];
    threadgroup uint isoBins[48];
    threadgroup uint isoBaseline;
'''
    if msl.count(anchor) != 1:
        raise ValueError('parallel refresh main body changed')
    msl = msl.replace(anchor, scratch + anchor, 1)
    begin = msl.index('    if (id != 0)\n')
    end = msl.index('    bool cut = false;\n', begin)
    replacement = '''    // The host uses one group for phase 1. Uniformly reject any accidental
    // additional group; no lane may leave a group containing a live barrier.
    if (gl_GlobalInvocationID.x >= 64u) return;
    if (isoLane == 0u)
    {
        isoBaseline = uint(_33.resetBaseline != 0 || ((device int*)&_269.sourceFlags)[2u] == 0);
        ((device int*)&_269.sourceFlags)[0u] = 0;
        ((device int*)&_269.sourceFlags)[1u] = 0;
        ((device float*)&_269.sourceNumbers)[2u] = _33.motionThreshold;
        ((device float*)&_269.sourceNumbers)[3u] = 1.0;
        if (_33.detectEnabled == 0)
        {
            ((device int*)&_269.sourceFlags)[2u] = 0;
            ((device int*)&_269.sourceFlags)[3u] = 0;
            ((device float*)&_269.sourceNumbers)[0u] = 0.0;
        }
    }
    // detectEnabled is a uniform. All lanes take this return together.
    if (_33.detectEnabled == 0) return;
    for (uint bin = 0u; bin < 48u; ++bin)
        isoLaneBins[isoLane * 48u + bin] = 0u;
    isoChanged[isoLane] = 0u;
    threadgroup_barrier(mem_flags::mem_threadgroup | mem_flags::mem_device);
    bool baseline = isoBaseline != 0u;
    for (int i_1 = int(isoLane); i_1 < count; i_1 += 64)
    {
        int3 current = _246.currentThumb[i_1].xyz;
        for (int p_1 = 0; p_1 < 3; p_1++)
        {
            int _353 = (p_1 * 16) + (current[p_1] / 16);
            isoLaneBins[isoLane * 48u + uint(_353)]++;
        }
        if (!baseline)
        {
            int3 old = _81.previousThumb[i_1].xyz;
            float luma = float(abs(current.x - old.x)) / 219.0;
            float chroma = float(abs(current.y - old.y) + abs(current.z - old.z)) / 448.0;
            float change = fast::max(luma, chroma);
            isoChanges[i_1] = change;
            if (change >= (_33.threshold * 0.75))
                isoChanged[isoLane]++;
        }
        _81.previousThumb[i_1] = int4(current, 0);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup | mem_flags::mem_device);
    if (isoLane < 48u)
    {
        uint total = 0u;
        for (uint lane = 0u; lane < 64u; ++lane)
            total += isoLaneBins[lane * 48u + isoLane];
        isoBins[isoLane] = total;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup | mem_flags::mem_device);
    // Only integer reductions were parallel. Float additions stay in exactly
    // the original ascending cell order, with the original spvFAdd operation.
    if (isoLane != 0u) return;
    spvUnsafeArray<int, 48> hist;
    for (int i = 0; i < 48; i++) hist[i] = int(isoBins[i]);
    int changed = 0;
    for (uint lane = 0u; lane < 64u; ++lane) changed += int(isoChanged[lane]);
    float difference = 0.0;
    if (!baseline)
        for (int i_1 = 0; i_1 < count; ++i_1)
            difference = spvFAdd(difference, isoChanges[i_1]);
'''
    result = msl[:begin] + replacement + msl[end:]
    if result.count('threadgroup_barrier(') != 3:
        raise ValueError('parallel refresh barrier contract changed')
    return result

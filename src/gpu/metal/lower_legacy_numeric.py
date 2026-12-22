"""Defined ECMAScript ToInt32 for the Metal float32 control-math profile.

This is an offline, guarded replacement of one legacy helper. The source GLSL,
CPU recurrence, parameters and storage layout are not changed. Small negative
values must never be wrapped through 2**32 in float32: that loses their low bits.
"""
from __future__ import annotations
import re


ORIGINAL_JSINT = """int jsint(double x) {
    // ECMAScript ToInt32, including nonfinite values and modulo 2^32.
    if(isnan(x)||isinf(x))return 0;
    precise double t=trunc(x);
    precise double q=floor(t/4294967296.0LF);
    precise double low=t-q*4294967296.0LF;
    return int(uint(low));
}"""

METAL_JSINT = """int jsint(float x) {
    // ToInt32 of the represented float, with no out-of-range signed/unsigned
    // float conversion. Keep the upper fast-path boundary strictly exclusive.
    uint bits=floatBitsToUint(x);
    uint exponent=(bits>>23u)&255u;
    if(exponent==255u)return 0;
    if(x>=-2147483648.0 && x<2147483648.0)return int(x);
    // Here |x| >= 2^31. A normal float is significand * 2^(exponent-150).
    // Exponents >= 182 contribute only zero low bits. No shift is >= 32.
    uint low=0u;
    if(exponent<182u){
        uint significand=(bits&0x7fffffu)|0x800000u;
        low=significand<<(exponent-150u);
    }
    if((bits&0x80000000u)!=0u)low=0u-low;
    // Explicit signed reconstruction: both casts are in [0, INT_MAX], and
    // -1 - INT_MAX is representable. This also avoids implementation-defined
    // conversion from an out-of-range uint to a signed integer in MSL.
    return low<=0x7fffffffu?int(low):(-1-int(~low));
}"""


def lower_legacy_numeric(source: str) -> str:
    """Replace exactly the audited helper; reject a changed or duplicate body."""
    # Shader variants without this legacy helper are deliberately untouched.
    if not re.search(r'\bint\s+jsint\s*\(', source):
        return source
    if len(re.findall(r'\bint\s+jsint\s*\(', source)) != 1 or source.count(ORIGINAL_JSINT) != 1:
        raise ValueError('legacy jsint changed; review the Metal ToInt32 lowering rule')
    return source.replace(ORIGINAL_JSINT, METAL_JSINT, 1)

"""Metal-only, fail-closed compatibility rules for native direction decisions.

The CPU angle helper stores atan2 as float, then classifies in binary64.
Histogram thresholds below are the first binary32 value accepted by that CPU
expression, computed with the exact binary64 evaluation order at generation.
Control-dependent decisions use compensated float pairs only in the three
affected branches; this is not a change to global trigonometry or rounding.
"""
from __future__ import annotations
from functools import lru_cache
import math
from pathlib import Path
import re
import struct

PI = 3.14159265358979323846
SOURCE_ROOT = Path(__file__).resolve().parents[3]

SHADER_CONTRACTS = (
    'const double ISO_PI=3.141592653589793238462643383279502884LF;',
    'double angle(vec2 a){precise float result=float(iso_atan2(double(a.y),double(a.x)));return double(result);}',
    'double deg(double x){return x*ISO_PI/180.0LF;}',
    'double pct(double x){return clamp(x*.01LF,double(0),double(1));}',
    'double wrapAngle(double x){double q=x/(2.0LF*ISO_PI);return x-roundEven(q)*(2.0LF*ISO_PI);}',
    'int rounded(double x){int n=int(x);double fraction=x-double(n);return n+int(fraction>=.5LF)-int(fraction<=-.5LF);}',
)


def validate_external_contracts() -> None:
    """Called by generation and by the generator's stale-source check."""
    runtime = (SOURCE_ROOT / 'src/gpu/mods/GpuNativeMods.cpp').read_text()
    allocation = 'const size_t scalarBytes=scalars?((global||integral)?size_t(count)*4+1024:std::max(size_t(514),size_t(count)*3+64))*sizeof(double):16;'
    if runtime.count(allocation) != 1:
        raise ValueError('Ratchet binary64 scalar-plane allocation contract changed')
    catalog = (SOURCE_ROOT / 'src/scripts/NativeScriptCatalog.inc').read_text()
    for entry in (
        '{"Directions","N001 Directions","",2,32,8,1,0,nullptr}',
        '{"Angle Offset","N001 Angle Offset","deg",-360,360,0,0,0,nullptr}',
        '{"Segments","N044 Segments","",2,32,8,1,0,nullptr}',
        '{"Rotation","N044 Rotation","deg",-360,360,0,0,0,nullptr}',
        '{"Step Angle","N084 Step Angle","degrees",1,180,30,0,0,nullptr}',
        '{"Release","N084 Release","%",0,100,5,0,0,nullptr}',
        '{"Heading Bins","N007 Heading Bins","",4,64,16,1,0,nullptr}',
    ):
        if catalog.count(entry) != 1:
            raise ValueError('Metal angle control-range contract changed: ' + entry)
    cpu = (SOURCE_ROOT / 'src/scripts/NativeScriptInternal.hpp').read_text()
    for entry in ('constexpr double pi = 3.14159265358979323846;',
                  'inline double angle(Vec v) { return std::atan2(v.y,v.x); }',
                  'inline double wrapAngle(double a) { return std::remainder(a,2*pi); }'):
        if cpu.count(entry) != 1:
            raise ValueError('Metal angle CPU decision contract changed: ' + entry)
    native_b = (SOURCE_ROOT / 'src/scripts/NativeScriptsB.cpp').read_text()
    for entry in ('double pct(double v) { return clamp(v*0.01,0,1); }',
                  'double deg(double v) { return v*pi/180; }',
                  'case 84: {auto& headings=s.scalar[0];bool first=headings.size()!=n;init(headings,n);double step=deg(v[0]),sign=int(v[1])?-1:1;for(size_t i=0;i<n;++i){double desired=std::round(angle(in[i])/step)*step;if(first)headings[i]=desired;double delta=wrapAngle(desired-headings[i]);if(delta*sign>=0)headings[i]+=delta;else headings[i]+=delta*pct(v[2]);headings[i]=wrapAngle(headings[i]);out[i]=polar(length(in[i]),headings[i]);}break;}'):
        if native_b.count(entry) != 1:
            raise ValueError('Metal Ratchet CPU recurrence contract changed')


def f32(value: float) -> float:
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value: float) -> int:
    return struct.unpack('<I', struct.pack('<f', value))[0]


def from_key(key: int) -> float:
    word = (~key & 0xffffffff) if key < 0x80000000 else key ^ 0x80000000
    return struct.unpack('<f', struct.pack('<I', word))[0]


def key(value: float) -> int:
    word = bits(value)
    return (~word & 0xffffffff) if word & 0x80000000 else word ^ 0x80000000


def cpu_heading_raw(value: float, bins: int) -> int:
    fraction = value / (2.0 * PI)
    return int((fraction - math.floor(fraction)) * bins)


def cpu_entropy_raw(value: float) -> int:
    return math.floor((value + PI) * 4.0 / PI)


def first_transition(function, label: int, low: float, high: float) -> float:
    """Find an exact float boundary, including CPU cancellation at signed zero."""
    left, right = key(low), key(high)
    if function(from_key(left)) >= label or function(from_key(right)) < label:
        raise ValueError('invalid CPU angle transition interval')
    while left + 1 < right:
        middle = (left + right) // 2
        if function(from_key(middle)) >= label:
            right = middle
        else:
            left = middle
    assert function(from_key(right - 1)) < label <= function(from_key(right))
    return from_key(right)


@lru_cache(maxsize=1)
def heading_tables() -> tuple[tuple[int, ...], tuple[float, ...]]:
    offsets, thresholds = [], []
    for bins in range(4, 65):
        offsets.append(len(thresholds))
        # At -float(pi), CPU fract is just below 1/2. The final negative
        # transition reproduces binary64's cancellation to fract==1.0.
        base = (bins - 1) // 2
        function = lambda value, n=bins: cpu_heading_raw(value, n)
        for label in range(base + 1, bins + 1):
            thresholds.append(first_transition(function, label, -f32(PI), -from_key(0x80000001)))
        for label in range(1, bins // 2 + 1):
            thresholds.append(first_transition(function, label, 0.0, f32(PI)))
    return tuple(offsets), tuple(thresholds)


@lru_cache(maxsize=1)
def entropy_table() -> tuple[float, ...]:
    return tuple(first_transition(cpu_entropy_raw, label, -f32(PI), f32(PI)) for label in range(9))


def cpu_round(value: float) -> int:
    integer = int(value)
    fraction = value - integer
    return integer + int(fraction >= .5) - int(fraction <= -.5)


@lru_cache(maxsize=2)
def zero_angle_tables(floor_decision: bool):
    """Exact zero-angle branch: CPU pi multiply/divide cancellation has ties.

    Classify all possible float controls, not just a list of integer offsets.
    Tables are monotone transition boundaries over the negated degree control.
    This is selected by exact zero, never by a near-boundary tolerance.
    """
    rows, thresholds = [], []
    for count in range(2, 33):
        step = 2.0 * PI / count
        def cpu(value):
            quotient = (0.0 - ((-value) * PI / 180.0)) / step
            return math.floor(quotient) if floor_decision else cpu_round(quotient)
        base, last = cpu(-360.0), cpu(360.0)
        rows.append((len(thresholds), last - base, base))
        for label in range(base + 1, last + 1):
            thresholds.append(first_transition(cpu, label, -360.0, 360.0))
    return tuple(rows), tuple(thresholds)


def _uint_array(name: str, values) -> str:
    values = list(values)
    rows = [','.join(f'0x{x:08x}u' for x in values[i:i + 8]) for i in range(0, len(values), 8)]
    return f'const uint {name}[{len(values)}]=uint[{len(values)}](\n' + ',\n'.join(rows) + ');\n'


@lru_cache(maxsize=1)
def histogram_helpers() -> str:
    offsets, thresholds = heading_tables()
    return '''
// CPU binary64 transitions over float atan2 output. No tolerance or epsilon.
#if ISO_NATIVE_ID == 7
''' + _uint_array('iso_angle_headingOffsets', offsets) + _uint_array('iso_angle_headingThresholds', (bits(v) for v in thresholds)) + r'''
int iso_angle_heading_bin(float angleValue,int bins) {
    if(bins<4 || bins>64 || angleValue==0.0)return 0;
    int base=(bins-1)/2,negativeCount=bins-base;
    int offset=int(iso_angle_headingOffsets[bins-4]);
    int count=negativeCount;
    if(angleValue>=0.0){offset+=negativeCount;count=bins/2;base=0;}
    int low=0,high=count;
    while(low<high){int middle=low+(high-low)/2;
        if(angleValue>=uintBitsToFloat(iso_angle_headingThresholds[offset+middle]))low=middle+1;
        else high=middle;}
    return (base+low)%bins;
}
#endif
#if ISO_NATIVE_ID == 102
''' + _uint_array('iso_angle_entropyThresholds', (bits(v) for v in entropy_table())) + r'''
int iso_angle_entropy_bin(float angleValue) {
    int low=0,high=9;
    while(low<high){int middle=low+(high-low)/2;
        if(angleValue>=uintBitsToFloat(iso_angle_entropyThresholds[middle]))low=middle+1;
        else high=middle;}
    return (low-1)&7;
}
#endif
'''


PAIR_HELPERS = r'''
#if ISO_NATIVE_ID == 1 || ISO_NATIVE_ID == 44 || ISO_NATIVE_ID == 84
// TwoSum / Dekker residual arithmetic. The low component is retained only
// through decisions and Ratchet history; all native vector stores stay float.
vec2 iso_angle_normalize(float hi,float lo) {
    precise float sum=hi+lo;
    precise float tail=lo-(sum-hi);
    return vec2(sum,tail);
}
vec2 iso_angle_add(vec2 a,vec2 b) {
    precise float sum=a.x+b.x;
    precise float back=sum-a.x;
    precise float error=(a.x-(sum-back))+(b.x-back);
    precise float tail=error+a.y+b.y;
    return iso_angle_normalize(sum,tail);
}
vec2 iso_angle_sub(vec2 a,vec2 b){return iso_angle_add(a,-b);}
vec2 iso_angle_mul(vec2 a,vec2 b) {
    precise float product=a.x*b.x;
    precise float splitA=4097.0*a.x,splitB=4097.0*b.x;
    precise float highA=splitA-(splitA-a.x),highB=splitB-(splitB-b.x);
    precise float lowA=a.x-highA,lowB=b.x-highB;
    precise float residual=((highA*highB-product)+highA*lowB+lowA*highB)+lowA*lowB;
    precise float tail=residual+a.x*b.y+a.y*b.x+a.y*b.y;
    return iso_angle_normalize(product,tail);
}
vec2 iso_angle_div(vec2 a,vec2 b) {
    precise float first=a.x/b.x;
    vec2 remainder=iso_angle_sub(a,iso_angle_mul(b,vec2(first,0.0)));
    precise float second=(remainder.x+remainder.y)/b.x;
    vec2 result=iso_angle_add(vec2(first,0.0),vec2(second,0.0));
    remainder=iso_angle_sub(a,iso_angle_mul(b,result));
    precise float third=(remainder.x+remainder.y)/b.x;
    return iso_angle_add(result,vec2(third,0.0));
}
vec2 iso_angle_pi(){return vec2(3.1415927410125732421875,-8.7422780003724849242620e-8);}
vec2 iso_angle_tau(){return iso_angle_mul(iso_angle_pi(),vec2(2.0,0.0));}
vec2 iso_angle_degrees(float degrees){return iso_angle_div(iso_angle_mul(vec2(degrees,0.0),iso_angle_pi()),vec2(180.0,0.0));}
int iso_angle_sign(vec2 a){return a.x<0.0?-1:a.x>0.0?1:a.y<0.0?-1:a.y>0.0?1:0;}
bool iso_angle_cpu_absorbs(float angleValue,float degrees) {
    uint angleBits=floatBitsToUint(angleValue)&0x7fffffffu;
    uint degreeBits=floatBitsToUint(degrees)&0x7fffffffu;
    if(angleBits==0u)return true;
    if(degreeBits==0u)return false;
    int angleExponent=int(angleBits>>23),degreeExponent=int(degreeBits>>23);
    angleExponent=angleExponent==0?findMSB(angleBits)-149:angleExponent-127;
    degreeExponent=degreeExponent==0?findMSB(degreeBits)-149:degreeExponent-127;
    // pi/180 is between 2^-6 and 2^-5. Below this strict exponent bound,
    // angleValue is smaller than half an ULP of the CPU binary64 offset,
    // so CPU subtraction provably returns exactly the negated offset.
    return angleExponent<=degreeExponent-60;
}
int iso_angle_floor(vec2 a){int value=int(floor(a.x));if(a.x==float(value)&&a.y<0.0)--value;return value;}
int iso_angle_round(vec2 a) {
    int value=int(a.x);vec2 remainder=iso_angle_sub(a,vec2(float(value),0.0));
    if(iso_angle_sign(iso_angle_sub(remainder,vec2(.5,0.0)))>=0)++value;
    else if(iso_angle_sign(iso_angle_add(remainder,vec2(.5,0.0)))<=0)--value;
    return value;
}
vec2 iso_angle_wrap(vec2 a) {
    vec2 tau=iso_angle_tau(),quotient=iso_angle_div(a,tau);
    int value=iso_angle_floor(quotient);
    vec2 fraction=iso_angle_sub(quotient,vec2(float(value),0.0));
    int halfComparison=iso_angle_sign(iso_angle_sub(fraction,vec2(.5,0.0)));
    if(halfComparison>0 || (halfComparison==0 && (value&1)!=0))++value;
    return iso_angle_sub(a,iso_angle_mul(tau,vec2(float(value),0.0)));
}
#endif
'''

RATCHET_BINARY64 = r'''
#if ISO_NATIVE_ID == 84
// Ratchet's remainder sign is a topology decision. A float pair is not enough
// at antipodal ties: emulate only this small scalar recurrence in IEEE binary64.
// Words are low,high. All integer operations are defined uint32 operations;
// no unsupported Metal double arithmetic, uint64 type, or float bit payloads.
bool iso_a64_zero(uvec2 a){return (a.x|(a.y&0x7fffffffu))==0u;}
bool iso_a64_lt_words(uvec2 a,uvec2 b){return a.y<b.y||(a.y==b.y&&a.x<b.x);}
uvec2 iso_a64_add_words(uvec2 a,uvec2 b){uint lo=a.x+b.x;return uvec2(lo,a.y+b.y+uint(lo<a.x));}
uvec2 iso_a64_sub_words(uvec2 a,uvec2 b){return uvec2(a.x-b.x,a.y-b.y-uint(a.x<b.x));}
uvec2 iso_a64_shl(uvec2 a,int n){if(n==0)return a;if(n<32)return uvec2(a.x<<n,(a.y<<n)|(a.x>>(32-n)));if(n<64)return uvec2(0u,a.x<<(n-32));return uvec2(0u);}
uvec2 iso_a64_shr(uvec2 a,int n){if(n==0)return a;if(n<32)return uvec2((a.x>>n)|(a.y<<(32-n)),a.y>>n);if(n<64)return uvec2(a.y>>(n-32),0u);return uvec2(0u);}
uvec2 iso_a64_jam(uvec2 a,int n){
    if(n<=0)return a;uvec2 result=iso_a64_shr(a,n);
    bool lost=n>=64?(a.x|a.y)!=0u:n>=32?(a.x!=0u||(n>32&&(a.y&((1u<<(n-32))-1u))!=0u)):(a.x&((1u<<n)-1u))!=0u;
    if(lost)result.x|=1u;return result;
}
uvec2 iso_a64_unpack(uvec2 a,out int exponent){
    exponent=int((a.y>>20)&2047u);uvec2 mantissa=uvec2(a.x,a.y&0xfffffu);
    if(exponent!=0){mantissa.y|=0x100000u;return mantissa;}
    exponent=1;if((mantissa.x|mantissa.y)==0u)return mantissa;
    while(mantissa.y<0x100000u){mantissa=iso_a64_shl(mantissa,1);--exponent;}return mantissa;
}
uvec2 iso_a64_pack(uint sign,int exponent,uvec2 extended){
    if((extended.x|extended.y)==0u)return uvec2(0u,sign);
    if(exponent<=0){extended=iso_a64_jam(extended,1-exponent);exponent=0;}
    uint tail=extended.x&7u;uvec2 mantissa=iso_a64_shr(extended,3);
    if(tail>4u||(tail==4u&&(mantissa.x&1u)!=0u))mantissa=iso_a64_add_words(mantissa,uvec2(1u,0u));
    if(mantissa.y>=0x200000u){mantissa=iso_a64_shr(mantissa,1);++exponent;}
    if(exponent==0&&mantissa.y>=0x100000u)exponent=1;
    if(exponent>=2047)return uvec2(0u,sign|0x7ff00000u);
    return uvec2(mantissa.x,sign|(uint(exponent)<<20)|(mantissa.y&0xfffffu));
}
uvec2 iso_a64_float(float value){
    uint word=floatBitsToUint(value),sign=word&0x80000000u,fraction=word&0x7fffffu;
    int exponent=int((word>>23)&255u)-127;
    if(((word>>23)&255u)==0u){if(fraction==0u)return uvec2(0u,sign);int shift=23-findMSB(fraction);fraction<<=shift;exponent=-126-shift;}
    else fraction|=0x800000u;
    return uvec2(fraction<<29,sign|(uint(exponent+1023)<<20)|((fraction>>3)&0xfffffu));
}
float iso_a64_to_float(uvec2 value){
    uint sign=value.y&0x80000000u;if(iso_a64_zero(value))return uintBitsToFloat(sign);
    int exponent;uvec2 mantissa=iso_a64_unpack(value,exponent);exponent=exponent-1023+127;
    uvec2 extended=iso_a64_jam(mantissa,26);
    if(exponent<=0){extended=iso_a64_jam(extended,1-exponent);exponent=0;}
    uint tail=extended.x&7u,bits=extended.x>>3;
    if(tail>4u||(tail==4u&&(bits&1u)!=0u))++bits;
    if(bits>=0x1000000u){bits>>=1;++exponent;}
    if(exponent==0&&bits>=0x800000u)exponent=1;
    return uintBitsToFloat(sign|(uint(exponent)<<23)|(bits&0x7fffffu));
}
uvec2 iso_a64_add(uvec2 a,uvec2 b){
    if(iso_a64_zero(a)){if(iso_a64_zero(b))return uvec2(0u,(a.y&b.y)&0x80000000u);return b;}
    if(iso_a64_zero(b))return a;
    uint sign=a.y&0x80000000u,other=b.y&0x80000000u;
    int ea,eb;uvec2 ma=iso_a64_unpack(a,ea),mb=iso_a64_unpack(b,eb);
    if(ea<eb||(ea==eb&&iso_a64_lt_words(ma,mb))){int e=ea;ea=eb;eb=e;uvec2 m=ma;ma=mb;mb=m;uint s=sign;sign=other;other=s;}
    ma=iso_a64_shl(ma,3);mb=iso_a64_jam(iso_a64_shl(mb,3),ea-eb);
    if(sign==other){ma=iso_a64_add_words(ma,mb);if(ma.y>=0x1000000u){ma=iso_a64_jam(ma,1);++ea;}}
    else {ma=iso_a64_sub_words(ma,mb);if((ma.x|ma.y)==0u)return uvec2(0u);while(ma.y<0x800000u){ma=iso_a64_shl(ma,1);--ea;}}
    return iso_a64_pack(sign,ea,ma);
}
uvec2 iso_a64_neg(uvec2 a){return uvec2(a.x,a.y^0x80000000u);}
uvec2 iso_a64_sub(uvec2 a,uvec2 b){return iso_a64_add(a,iso_a64_neg(b));}
void iso_a64_product_add(inout uvec4 product,int index,uint low,uint high){
    uint prior=product[index];product[index]=prior+low;uint carry=uint(product[index]<prior);
    prior=product[index+1];uint sum=prior+high;uint next=uint(sum<prior);uint finalValue=sum+carry;next|=uint(finalValue<sum);product[index+1]=finalValue;
    for(int k=index+2;k<4&&next!=0u;++k){prior=product[k];product[k]=prior+1u;next=uint(product[k]==0u);}
}
uvec2 iso_a64_mul(uvec2 a,uvec2 b){
    uint sign=(a.y^b.y)&0x80000000u;if(iso_a64_zero(a)||iso_a64_zero(b))return uvec2(0u,sign);
    int ea,eb;uvec2 ma=iso_a64_unpack(a,ea),mb=iso_a64_unpack(b,eb);uvec4 product=uvec4(0u);uint low,high;
    umulExtended(ma.x,mb.x,high,low);product.xy=uvec2(low,high);
    umulExtended(ma.x,mb.y,high,low);iso_a64_product_add(product,1,low,high);
    umulExtended(ma.y,mb.x,high,low);iso_a64_product_add(product,1,low,high);
    umulExtended(ma.y,mb.y,high,low);iso_a64_product_add(product,2,low,high);
    bool upper=(product.w&0x200u)!=0u;int shift=upper?18:17;
    uvec2 extended=uvec2((product.y>>shift)|(product.z<<(32-shift)),(product.z>>shift)|(product.w<<(32-shift)));
    if(product.x!=0u||(product.y&((1u<<shift)-1u))!=0u)extended.x|=1u;
    return iso_a64_pack(sign,ea+eb-1023+int(upper),extended);
}
uvec2 iso_a64_div(uvec2 a,uvec2 b){
    uint sign=(a.y^b.y)&0x80000000u;if(iso_a64_zero(a))return uvec2(0u,sign);
    int ea,eb;uvec2 remainder=iso_a64_unpack(a,ea),divisor=iso_a64_unpack(b,eb),quotient=uvec2(0u);
    int exponent=ea-eb+1023;if(iso_a64_lt_words(remainder,divisor)){remainder=iso_a64_shl(remainder,1);--exponent;}
    for(int bit=55;bit>=0;--bit){if(!iso_a64_lt_words(remainder,divisor)){remainder=iso_a64_sub_words(remainder,divisor);if(bit>=32)quotient.y|=1u<<(bit-32);else quotient.x|=1u<<bit;}if(bit!=0)remainder=iso_a64_shl(remainder,1);}
    if((remainder.x|remainder.y)!=0u)quotient.x|=1u;
    return iso_a64_pack(sign,exponent,quotient);
}
int iso_a64_sign(uvec2 a){return iso_a64_zero(a)?0:(a.y&0x80000000u)!=0u?-1:1;}
int iso_a64_round(uvec2 value){
    if(iso_a64_zero(value))return 0;int exponent;uvec2 mantissa=iso_a64_unpack(value,exponent);exponent-=1023;
    if(exponent< -1)return 0;int magnitude;
    if(exponent== -1)magnitude=1;
    else {int shift=52-exponent;uvec2 whole=iso_a64_shr(mantissa,shift);magnitude=int(whole.x);uvec2 rest=iso_a64_sub_words(mantissa,iso_a64_shl(whole,shift)),tie=iso_a64_shl(uvec2(1u,0u),shift-1);if(!iso_a64_lt_words(rest,tie))++magnitude;}
    return (value.y&0x80000000u)!=0u?-magnitude:magnitude;
}
uvec2 iso_a64_pi(){return uvec2(0x54442d18u,0x400921fbu);}
uvec2 iso_a64_tau(){return uvec2(0x54442d18u,0x401921fbu);}
uvec2 iso_a64_degrees(float degrees){return iso_a64_div(iso_a64_mul(iso_a64_float(degrees),iso_a64_pi()),iso_a64_float(180.0));}
uvec2 iso_a64_wrap(uvec2 value){
    uvec2 magnitude=uvec2(value.x,value.y&0x7fffffffu);
    // This recurrence stays inside [-2.5*pi,2.5*pi]. Nearest-even quotient
    // is 0 at either pi tie, and +/-1 outside: no quotient approximation.
    if(iso_a64_lt_words(iso_a64_pi(),magnitude))return (value.y&0x80000000u)!=0u?iso_a64_add(value,iso_a64_tau()):iso_a64_sub(value,iso_a64_tau());
    return value;
}
uvec2 iso_a64_ratchet(float angleValue,float degrees,int turn,float release,uvec2 prior,bool resetValue){
    uvec2 step=iso_a64_degrees(degrees);int detent=iso_a64_round(iso_a64_div(iso_a64_float(angleValue),step));
    uvec2 desired=iso_a64_mul(iso_a64_float(float(detent)),step),heading=resetValue?desired:prior;
    uvec2 delta=iso_a64_wrap(iso_a64_sub(desired,heading));
    if(iso_a64_sign(delta)*turn>=0)heading=iso_a64_add(heading,delta);
    else {uvec2 fraction=iso_a64_mul(iso_a64_float(release),uvec2(0x47ae147bu,0x3f847ae1u));heading=iso_a64_add(heading,iso_a64_mul(delta,fraction));}
    return iso_a64_wrap(heading);
}
#endif
'''


@lru_cache(maxsize=1)
def pair_helpers() -> str:
    output = PAIR_HELPERS
    for idea, name, floor_decision in [(1, 'compass', False), (44, 'sector', True)]:
        rows, thresholds = zero_angle_tables(floor_decision)
        output += f'\n#if ISO_NATIVE_ID == {idea}\n'
        output += _uint_array(f'iso_angle_{name}ZeroRows', (v & 0xffffffff for row in rows for v in row))
        output += _uint_array(f'iso_angle_{name}ZeroThresholds', (bits(v) for v in thresholds))
        output += f'''
int iso_angle_{name}_zero(int count,float degrees) {{
    int row=3*(clamp(count,2,32)-2),offset=int(iso_angle_{name}ZeroRows[row]);
    int low=0,high=int(iso_angle_{name}ZeroRows[row+1]);
    while(low<high){{int middle=low+(high-low)/2;
        if(-degrees>=uintBitsToFloat(iso_angle_{name}ZeroThresholds[offset+middle]))low=middle+1;
        else high=middle;}}
    // Negative bases have magnitude <= 33. Avoid out-of-range uint->int.
    uint baseBits=iso_angle_{name}ZeroRows[row+2];
    int base=(baseBits&0x80000000u)!=0u?-int(0u-baseBits):int(baseBits);
    return base+low;
}}
int iso_angle_{name}_label(float angleValue,float count,float degrees) {{
    if(iso_angle_cpu_absorbs(angleValue,degrees))return iso_angle_{name}_zero(int(count),degrees);
    vec2 step=iso_angle_div(iso_angle_tau(),vec2(count,0.0));
    vec2 offset=iso_angle_degrees(degrees);
    return iso_angle_{'floor' if floor_decision else 'round'}(iso_angle_div(iso_angle_sub(vec2(angleValue,0.0),offset),step));
}}
#endif
'''
    output += r'''
#if ISO_NATIVE_ID == 1
float iso_angle_compass(float angleValue,float directions,float offsetDegrees) {
    vec2 step=iso_angle_div(iso_angle_tau(),vec2(max(2.0,directions),0.0));
    vec2 offset=iso_angle_degrees(offsetDegrees);
    int label=iso_angle_compass_label(angleValue,directions,offsetDegrees);
    return iso_angle_add(iso_angle_mul(vec2(float(label),0.0),step),offset).x;
}
#endif
'''
    return output

COMPASS_OLD = 'case 1:{double step=2.0LF*ISO_PI/max(2.0LF,controls[0]),offset=deg(controls[1]);double t=double(rounded((angle(a)-offset)/step))*step+offset;edited=polar(lengthv(a),t);break;}'
COMPASS_NEW = 'case 1:{double t=double(iso_angle_compass(float(angle(a)),float(controls[0]),float(controls[1])));edited=polar(lengthv(a),t);break;}'
KALEIDO_OLD = 'case 44:{double cx=double(shape.x-1)*(.5LF+controls[1]*.005LF),cy=double(shape.y-1)*(.5LF+controls[2]*.005LF),rotation=deg(controls[3]),wedge=2.0LF*ISO_PI/controls[0];vec2 r=vec2(double(x)-cx,double(y)-cy);double theta=angle(r)-rotation,sector=floor(theta/wedge),local=theta-sector*wedge;bool reflect=(int(sector)&1)!=0;double mapped=reflect?wedge-local:local;vec2 q=polar(lengthv(r),mapped+rotation),donor=sampleAt(cx+double(q.x),cy+double(q.y)),localVector=rotatev(donor,-rotation);if(reflect){localVector=rotatev(localVector,-wedge*.5LF);localVector.y=-localVector.y;localVector=rotatev(localVector,wedge*.5LF);}edited=rotatev(localVector,rotation+sector*wedge);break;}'
KALEIDO_NEW = KALEIDO_OLD.replace('sector=floor(theta/wedge)', 'sector=double(iso_angle_sector_label(float(angle(r)),float(controls[0]),float(controls[3])))')
RATCHET_OLD = 'case 84:{double step=deg(controls[0]),signv=int(controls[1])!=0?-1.0LF:1.0LF,desired=double(rounded(angle(a)/step))*step,heading=resetState!=0?desired:scalars[i],delta=wrapAngle(desired-heading);heading+=delta*signv>=0.0LF?delta:delta*pct(controls[2]);heading=wrapAngle(heading);scalars[i]=heading;edited=polar(lengthv(a),heading);break;}'
RATCHET_NEW = '''case 84:{
 uvec2 previous=uvec2(0u);
 if(resetState==0){uint low=uint(scalars[i]),middle=uint(scalars[count+i]),high=uint(scalars[2*count+i]);previous=uvec2(low|((middle&255u)<<24),(middle>>8)|(high<<16));}
 uvec2 headingBits=iso_a64_ratchet(float(angle(a)),float(controls[0]),int(controls[1])!=0?-1:1,float(controls[2]),previous,resetState!=0);
 // The original Ratchet allocation is max(514,3*count+64) doubles. Three
 // existing planes store 24+24+16 exact integer bits as finite float values.
 // Reset skips every prior read; no new buffer, layout, or allocation exists.
 scalars[i]=double(headingBits.x&0xffffffu);
 scalars[count+i]=double((headingBits.x>>24)|((headingBits.y&0xffffu)<<8));
 scalars[2*count+i]=double(headingBits.y>>16);
 edited=polar(lengthv(a),double(iso_a64_to_float(headingBits)));break;}
'''


def replace_one(source: str, old: str, new: str, label: str) -> str:
    if source.count(old) != 1:
        raise ValueError('Metal angle compatibility rule no longer matches ' + label)
    return source.replace(old, new, 1)


def lower_angle_decisions(source: str) -> str:
    marker = re.search(r'^#define ISO_NATIVE_ID (\d+)\s*$', source, re.M)
    if not marker:
        return source
    idea = int(marker[1])
    if idea not in (1, 7, 44, 84, 102):
        return source
    validate_external_contracts()
    for contract in SHADER_CONTRACTS:
        if source.count(contract) != 1:
            raise ValueError('Metal angle helper contract no longer matches: ' + contract)
    helpers = ''
    if idea == 7:
        source = replace_one(source,
            'int bin=int(fractd(angle(a)/(2.0LF*ISO_PI))*double(bins))%bins;',
            'int bin=iso_angle_heading_bin(float(angle(a)),bins);', 'Dominant Heading histogram')
        helpers = histogram_helpers()
    if idea == 102:
        source = replace_one(source,
            '(int(floor((angle(value)+ISO_PI)*4.0LF/ISO_PI))&7)',
            'iso_angle_entropy_bin(float(angle(value)))', 'Motion Entropy histogram')
        helpers = histogram_helpers()
    if idea in (1, 44, 84):
        old, new = {1: (COMPASS_OLD, COMPASS_NEW), 44: (KALEIDO_OLD, KALEIDO_NEW), 84: (RATCHET_OLD, RATCHET_NEW)}[idea]
        source = replace_one(source, old, new, {1: 'Motion Compass', 44: 'Motion Kaleidoscope', 84: 'Motion Ratchet'}[idea])
        helpers = RATCHET_BINARY64 if idea == 84 else pair_helpers()
    at = marker.end()
    return source[:at] + '\n' + helpers + source[at:]

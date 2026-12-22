R"GLSL(#version 430 core
// Double-precision elementary helpers for the bounded coordinate domains of
// the GPU Mod ports. Independently authored Taylor evaluation; no vendor
// transcendental approximation is used. Admission requires native differential
// tests after the operation's actual integer conversion, not a float tolerance.
// Provenance: independently authored from the Taylor series and standard
// split-pi/2 range reduction. Coefficients below are reciprocal factorials;
// no vendor/libm source code is copied. See src/gpu/mods/legacy/README.md.
const double ISO_PI=3.141592653589793238462643383279502884LF;
double iso_sin_kernel(double x) {
    precise double z=x*x;
    precise double p=1.0LF/51090942171709440000.0LF;
    p=-1.0LF/121645100408832000.0LF+z*p;
    p=1.0LF/355687428096000.0LF+z*p;
    p=-1.0LF/1307674368000.0LF+z*p;
    p=1.0LF/6227020800.0LF+z*p;
    p=-1.0LF/39916800.0LF+z*p;
    p=1.0LF/362880.0LF+z*p;
    p=-1.0LF/5040.0LF+z*p;
    p=1.0LF/120.0LF+z*p;
    p=-1.0LF/6.0LF+z*p;
    precise double result=x+x*z*p;
    return result;
}
double iso_cos_kernel(double x) {
    precise double z=x*x;
    precise double p=1.0LF/2432902008176640000.0LF;
    p=-1.0LF/6402373705728000.0LF+z*p;
    p=1.0LF/20922789888000.0LF+z*p;
    p=-1.0LF/87178291200.0LF+z*p;
    p=1.0LF/479001600.0LF+z*p;
    p=-1.0LF/3628800.0LF+z*p;
    p=1.0LF/40320.0LF+z*p;
    p=-1.0LF/720.0LF+z*p;
    p=1.0LF/24.0LF+z*p;
    p=-.5LF+z*p;
    precise double result=1.0LF+z*p;
    return result;
}
double iso_sin(double angle) {
    precise double nd=floor(angle*.636619772367581343075535053490057448LF+.5LF);
    // Split pi/2 so nd*high is exact in the bounded coordinate range. Using
    // the full-precision pi/2 here loses the product's rounding error, which
    // can change the sign of sin(k*pi) before the script's integer narrowing.
    precise double r=(angle-nd*1.57079632673412561417LF)-nd*6.07710050650619224932e-11LF;
    int quadrant=int(nd-4.0LF*floor(nd/4.0LF));
    return quadrant==0?iso_sin_kernel(r):quadrant==1?iso_cos_kernel(r):
           quadrant==2?-iso_sin_kernel(r):-iso_cos_kernel(r);
}
double iso_cos(double angle) {
    precise double nd=floor(angle*.636619772367581343075535053490057448LF+.5LF);
    precise double r=(angle-nd*1.57079632673412561417LF)-nd*6.07710050650619224932e-11LF;
    int quadrant=int(nd-4.0LF*floor(nd/4.0LF));
    return quadrant==0?iso_cos_kernel(r):quadrant==1?-iso_sin_kernel(r):
           quadrant==2?-iso_cos_kernel(r):iso_sin_kernel(r);
}

// Bounded-domain double arithmetic for native Mods. These routines do not
// delegate to float transcendental intrinsics. Final native-vector parity is
// qualified by gpu_mod_tests against the original production algorithms.
double iso_atan_kernel(double x) {
    precise double z=x*x,p=1.0LF/65.0LF;
    for(int k=31;k>=1;--k) p=((k&1)!=0?-1.0LF:1.0LF)/double(2*k+1)+z*p;
    precise double r=x+x*z*p;return r;
}
double iso_atan(double x) {
    bool neg=x<0.0LF;x=abs(x);bool reciprocal=x>1.0LF;if(reciprocal)x=1.0LF/x;
    double answer;
    if(x>.414213562373095048801688724209698079LF)answer=ISO_PI*.25LF+iso_atan_kernel((x-1.0LF)/(x+1.0LF));
    else answer=iso_atan_kernel(x);
    if(reciprocal)answer=ISO_PI*.5LF-answer;return neg?-answer:answer;
}
double iso_atan2(double y,double x) {
    bool sy=(unpackDouble2x32(y).y&0x80000000u)!=0u,sx=(unpackDouble2x32(x).y&0x80000000u)!=0u;
    if(y==0.0LF)return sx?(sy?-ISO_PI:ISO_PI):y;
    if(x==0.0LF)return sy?-ISO_PI*.5LF:ISO_PI*.5LF;
    double a=iso_atan(abs(y/x));if(x<0.0LF)a=ISO_PI-a;return sy?-a:a;
}
double iso_log(double x) {
    int e;double m=frexp(x,e);if(m<.707106781186547524400844362104849039LF){m*=2.0LF;--e;}
    precise double z=(m-1.0LF)/(m+1.0LF),zz=z*z,p=1.0LF/39.0LF;
    for(int k=18;k>=1;--k)p=1.0LF/double(2*k+1)+zz*p;
    precise double answer=2.0LF*(z+z*zz*p)+double(e)*.693147180559945309417232121458176568LF;return answer;
}
double iso_exp(double x) {
    if(x<-745.0LF)return 0.0LF;if(x>709.0LF)return 1.7976931348623157e308LF;
    int n=int(floor(x*1.44269504088896340735992468100189214LF+.5LF));
    precise double r=(x-double(n)*.693147180559945286226763982995180413LF)-double(n)*2.319046813846299558417771099e-17LF;
    precise double p=1.0LF/2432902008176640000.0LF;
    for(int k=19;k>=1;--k){double factorial=1.0LF;for(int j=2;j<=k;++j)factorial*=double(j);p=1.0LF/factorial+r*p;}
    return ldexp(1.0LF+r*p,n);
}
double iso_pow(double x,double y){if(y==0.0LF)return 1.0LF;if(x==0.0LF)return 0.0LF;if(y==1.0LF)return x;if(y==2.0LF)return x*x;return iso_exp(y*iso_log(x));}

// Independently implemented fixed-point Payne-Hanek reduction for every
// angle reachable from an int32 vector or uint64 native active-frame clock.
// Q=floor((2/pi)*2^320), little-endian words generated from mathematical pi.
// The 53-bit input significand is multiplied exactly with uint32 limbs;
// quotient bits and 106 fractional bits precede the final double conversion.
// Reachable native angles have |x|<2^80; Q leaves over 240 guard bits there.
void native_add_product(inout uint p[12],int index,uint low,uint high){uint a=p[index];p[index]=a+low;uint carry=uint(p[index]<a);a=p[index+1];uint b=a+high;uint next=uint(b<a);uint c=b+carry;next|=uint(c<b);p[index+1]=c;for(int k=index+2;k<12&&next!=0u;++k){a=p[k];p[k]=a+1u;next=uint(p[k]==0u);}}
uint native_product_bit(uint p[12],int bit){return bit<0||bit>=384?0u:(p[bit/32]>>(bit&31))&1u;}
double native_reduce(double angle,out int quadrant){
 const uint reciprocal[10]=uint[10](0x424dd2e0u,0xb7246e3au,0xdebbc561u,0xfe5163abu,0x3c439041u,0xdb629599u,0xf534ddc0u,0xfc2757d1u,0x4e441529u,0xa2f9836eu);
 uvec2 bits=unpackDouble2x32(abs(angle));int exponent=int((bits.y>>20)&2047u)-1023;uint low=bits.x,high=(bits.y&0xfffffu)|0x100000u,p[12];for(int k=0;k<12;++k)p[k]=0u;
 for(int k=0;k<10;++k){uint hi,lo;umulExtended(reciprocal[k],low,hi,lo);native_add_product(p,k,lo,hi);umulExtended(reciprocal[k],high,hi,lo);native_add_product(p,k+1,lo,hi);}
 int point=372-exponent;uint nearest=native_product_bit(p,point-1);quadrant=int((native_product_bit(p,point)|(native_product_bit(p,point+1)<<1))+nearest)&3;
 precise double top=0.0LF,bottom=0.0LF;for(int k=1;k<=53;++k)top=top*2.0LF+double(native_product_bit(p,point-k));for(int k=54;k<=106;++k)bottom=bottom*2.0LF+double(native_product_bit(p,point-k));
 precise double fraction=ldexp(top,-53)-double(nearest),tail=ldexp(bottom,-106);
 precise double a=fraction*1.57079632679489655800LF;
 precise double b=fma(fraction,1.57079632679489655800LF,-a)+fraction*6.12323399573676603587e-17LF+tail*1.57079632679489655800LF;
 precise double reduced=a+b;if(angle<0.0LF){quadrant=(-quadrant)&3;reduced=-reduced;}return reduced;
}
dvec2 native_trig(double angle){
#if ISO_NATIVE_ID==60 || ISO_NATIVE_ID==62 || ISO_NATIVE_ID==63 || ISO_NATIVE_ID==75 || ISO_NATIVE_ID==77 || ISO_NATIVE_ID==91 || ISO_NATIVE_ID==106
 if(abs(angle)>1000000.0LF){int quadrant;double r=native_reduce(angle,quadrant),si=iso_sin_kernel(r),co=iso_cos_kernel(r);return quadrant==0?dvec2(co,si):quadrant==1?dvec2(-si,co):quadrant==2?dvec2(-co,-si):dvec2(si,-co);}
#endif
 return dvec2(iso_cos(angle),iso_sin(angle));
}
double native_sin(double angle){return native_trig(angle).y;}
double native_cos(double angle){return native_trig(angle).x;}
// x64 CVTTSD2SI returns its integer-indefinite sentinel on overflow. This
// explicitly preserves the existing Windows/native hash-cell cast behavior.
int native_int(double value){return isnan(value)||value<-2147483648.0LF||value>=2147483648.0LF?(-2147483647-1):int(value);}

// GCC/MinGW x64 convert double to uint32 through CVTTSD2SI64 then retain
// the low word. Preserve that existing behavior outside the C++ value range.
uint native_uint(double value){if(isnan(value)||value<-9223372036854775808.0LF||value>=9223372036854775808.0LF)return 0u;precise double low=value-trunc(value/4294967296.0LF)*4294967296.0LF;if(low<0.0LF)low+=4294967296.0LF;return uint(low);}

// GPU port of NativeScriptsA/B. Every vector helper preserves the native
// float storage boundary around double scalar operations. No fast math/FMA.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer InputField { ivec4 incoming[]; };
layout(std430,binding=1) writeonly buffer OutputField { ivec4 outgoing[]; };
layout(std430,binding=2) buffer Persistent { vec2 state[]; };
uniform ivec2 shape;
uniform int idea,hostReset,hostApply,phase,hostTriggered;
uniform int useSchedule,invocationOffset;
layout(std430,binding=6) buffer Metadata {uint metadata[32];};
layout(std430,binding=7) readonly buffer Invocation {uint invocation[];};
int resetState,applyEffect,historyCount,historyNewest,historyWrite,triggered;
uniform uint editSeed,hostActiveIndex;
uint activeIndex;
uniform ivec4 hostSchedule;
ivec4 schedule;
uniform dvec4 hostClocks;
dvec4 clockValues;
layout(std430,binding=3) buffer ScalarState { double scalars[]; };
layout(std430,binding=4) buffer IntegerScratch { int scratch[]; };
uniform double controls[12];
uniform double waveFrequency[8];
uniform vec2 waveDirection[8];
uniform dvec4 constants;
uniform double hostTick;
double tick;
vec2 addv(vec2 a,vec2 b){precise vec2 r=a+b;return r;}
vec2 subv(vec2 a,vec2 b){precise vec2 r=a-b;return r;}
vec2 mulv(vec2 a,double b){precise dvec2 r=dvec2(a)*b;precise vec2 result=vec2(r);return result;}
vec2 mixv(vec2 a,vec2 b,double t){return addv(mulv(a,double(1)-t),mulv(b,t));}
vec2 bounded(vec2 a){return clamp(a,vec2(-2048),vec2(2048));}
vec2 readAt(int x,int y){int n=clamp(y,0,shape.y-1)*shape.x+clamp(x,0,shape.x-1);ivec4 v=incoming[n*4];precise vec2 result=v.z!=0&&v.w==1&&v.x!=(-2147483647-1)&&v.y!=(-2147483647-1)?vec2(v.xy):vec2(0);return result;}
vec2 sampleAt(double x,double y){int ix=int(floor(x)),iy=int(floor(y));double fx=x-double(ix),fy=y-double(iy);return mixv(mixv(readAt(ix,iy),readAt(ix+1,iy),fx),mixv(readAt(ix,iy+1),readAt(ix+1,iy+1),fx),fy);}
int rounded(double x){int n=int(x);double fraction=x-double(n);return n+int(fraction>=.5LF)-int(fraction<=-.5LF);}

double lengthv(vec2 a){precise double q=double(a.x)*double(a.x)+double(a.y)*double(a.y);return sqrt(q);}
double dotv(vec2 a,vec2 b){precise double q=double(a.x)*double(b.x)+double(a.y)*double(b.y);return q;}
vec2 unitv(vec2 a){double len=lengthv(a);return len>1e-8LF?mulv(a,double(1)/len):vec2(0);}
vec2 rotv(vec2 a,double co,double si){precise double x=double(a.x)*co-double(a.y)*si;precise double y=double(a.x)*si+double(a.y)*co;precise vec2 result=vec2(x,y);return result;}
double pct(double x){return clamp(x*.01LF,double(0),double(1));}
double fractd(double x){return x-floor(x);}
double smoothd(double a,double b,double x){if(b<=a)return x>=b?double(1):double(0);double t=clamp((x-a)/(b-a),double(0),double(1));return t*t*(double(3)-double(2)*t);}
uint hash32(uint x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);}
uint key(int x,int y,uint seed){return uint(x)*0x9e3779b9u^uint(y)*0x85ebca6bu^seed;}
double random01(uint x){return double(hash32(x))*(double(1)/4294967296.0LF);}
int signedByte(uint x){x&=255u;return x>=128u?int(x)-256:int(x);}
uint bits(float a){return uint(rounded(clamp(double(a),double(-2048),double(2048))))&255u;}
int address(int x,int n,bool wrap){return wrap?(x>=0?x%n:n-1-((-1-x)%n)):clamp(x,0,n-1);}
vec2 readInput(int x,int y,bool wrap){return readAt(address(x,shape.x,wrap),address(y,shape.y,wrap));}
vec2 sampleInput(double x,double y,bool wrap){int ix=int(floor(x)),iy=int(floor(y));double fx=x-double(ix),fy=y-double(iy);return mixv(mixv(readInput(ix,iy,wrap),readInput(ix+1,iy,wrap),fx),mixv(readInput(ix,iy+1,wrap),readInput(ix+1,iy+1,wrap),fx),fy);}
vec2 oldMemory(int x,int y){return state[clamp(y,0,shape.y-1)*shape.x+clamp(x,0,shape.x-1)];}
vec2 sampleMemory(double x,double y){int ix=int(floor(x)),iy=int(floor(y));double fx=x-double(ix),fy=y-double(iy);return mixv(mixv(oldMemory(ix,iy),oldMemory(ix+1,iy),fx),mixv(oldMemory(ix,iy+1),oldMemory(ix+1,iy+1),fx),fy);}
vec2 historyAt(int age,int i){if(historyCount==0)return readAt(i%shape.x,i/shape.x);int slot=(historyNewest-min(max(0,age),historyCount-1)+32)%32;return state[(8+slot)*shape.x*shape.y+i];}
vec2 temporal(int i,double age){age=clamp(age,double(0),double(31));int n=int(age);return mixv(historyAt(n,i),historyAt(min(31,n+1),i),age-double(n));}
vec2 historyPoint(int age,int x,int y){return historyAt(age,clamp(y,0,shape.y-1)*shape.x+clamp(x,0,shape.x-1));}
vec2 sampleHistory(int age,double x,double y){int ix=int(floor(x)),iy=int(floor(y));double fx=x-double(ix),fy=y-double(iy);return mixv(mixv(historyPoint(age,ix,iy),historyPoint(age,ix+1,iy),fx),mixv(historyPoint(age,ix,iy+1),historyPoint(age,ix+1,iy+1),fx),fy);}
vec2 boxInput(int x,int y,int radius){int x0=max(0,x-radius),x1=min(shape.x,x+radius+1),y0=max(0,y-radius),y1=min(shape.y,y+radius+1);precise dvec2 sum=dvec2(0);for(int j=y0;j<y1;++j)for(int k=x0;k<x1;++k)sum+=dvec2(readAt(k,j));return vec2(sum/double((x1-x0)*(y1-y0)));}

double percent(double x){return x*.01LF;}
double deg(double x){return x*ISO_PI/180.0LF;}
double angle(vec2 a){precise float result=float(iso_atan2(double(a.y),double(a.x)));return double(result);}
double wrapAngle(double x){double q=x/(2.0LF*ISO_PI);return x-roundEven(q)*(2.0LF*ISO_PI);}
vec2 polar(double r,double a){dvec2 cs=native_trig(a);precise dvec2 value=r*cs;precise vec2 result=vec2(value);return result;}
vec2 rotatev(vec2 a,double theta){return rotv(a,native_cos(theta),native_sin(theta));}
vec2 centered(int x,int y,double cx,double cy){precise vec2 result=vec2(double(x)-double(shape.x-1)*(.5LF+cx*.005LF),double(y)-double(shape.y-1)*(.5LF+cy*.005LF));return result;}
double noise3(double x,double y,double z,uint seed){int ix=native_int(floor(x)),iy=native_int(floor(y)),iz=native_int(floor(z));double fx=fractd(x),fy=fractd(y),fz=fractd(z);fx=fx*fx*(3.0LF-2.0LF*fx);fy=fy*fy*(3.0LF-2.0LF*fy);fz=fz*fz*(3.0LF-2.0LF*fz);double a[2];for(int k=0;k<2;++k){double q[2];for(int j=0;j<2;++j){double u=random01(key(ix,iy+j,seed^uint(iz+k)*0x27d4eb2du)),v=random01(key(ix+1,iy+j,seed^uint(iz+k)*0x27d4eb2du));q[j]=u+(v-u)*fx;}a[k]=q[0]+(q[1]-q[0])*fy;}return(a[0]+(a[1]-a[0])*fz)*2.0LF-1.0LF;}
double fbm(double x,double y,double z,int oct,uint seed){double a=1.0LF,sum=0.0LF,total=0.0LF;for(int k=0;k<oct;++k){sum+=a*noise3(x,y,z,seed+uint(k)*193u);total+=a;x*=2.0LF;y*=2.0LF;z*=1.8LF;a*=.5LF;}return sum/total;}
double differential(int x,int y,int radius,bool curl){x=clamp(x,0,shape.x-1);y=clamp(y,0,shape.y-1);vec2 l=readAt(x-radius,y),r=readAt(x+radius,y),t=readAt(x,y-radius),b=readAt(x,y+radius);precise float value=curl?(r.y-l.y-b.x+t.x)/float(2*radius):(r.x-l.x+b.y-t.y)/float(2*radius);return double(value);}
vec2 rectangle(int x0,int y0,int x1,int y1){precise dvec2 sum=dvec2(0);for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)sum+=dvec2(readAt(x,y));return vec2(sum/(double(x1-x0)*double(y1-y0)));}

vec2 readIndex(int i){return readAt(i%shape.x,i/shape.x);}
double sortKey(int i,int mode){vec2 a=readIndex(i);return mode==0?dotv(a,a):mode==1?angle(a):mode==2?double(a.x):double(a.y);}
vec2 orderedGlobalMean(int n){vec2 value=vec2(0);for(int i=0;i<n;++i)value=addv(value,readIndex(i));return mulv(value,1.0LF/double(n));}
vec2 globalMean(int n){return state[8*n+2];}
// Jacobi phases alternate source buffers; readout and the anchor use buffer 0.
double phi(int x,int y){return scalars[((phase==12||phase==63)?shape.x*shape.y:0)+clamp(y,0,shape.y-1)*shape.x+clamp(x,0,shape.x-1)];}
// Stages shared by the expensive native global Mods.
// Preprocessor specialization excludes host-unreachable phases from each Mod.
// Merely branching on the runtime phase retains substantial sorting/reduction
// IR even for unrelated shaders and can overwhelm driver register allocation.  Only independent work
// is moved between invocations: ordered float sums, the histogram CDF, and
// Motion Islands' Mean Flow retains the CPU left/right/up/down BFS order.
// Its other modes use deterministic bounded tile unions and canonical labels.
// Scratch: [0,n) indices/labels; [n,2n) merge output/BFS queue;
// [2n,3n) component ordinals; [3n,4n) adjacency; [4n,4n+256) histogram.
// Scalar cache starts beyond both the per-cell state and 1024 histogram slots.
uniform int sortWidth,sortRead,sortMode;
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==7 || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==32 || ISO_NATIVE_ID==40 || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==49 || ISO_NATIVE_ID==54 || ISO_NATIVE_ID==100 || ISO_NATIVE_ID==102 || ISO_NATIVE_ID==105 || ISO_NATIVE_ID==106 || ISO_NATIVE_ID==107 || ISO_NATIVE_ID==108 || ISO_NATIVE_ID==109 || ISO_NATIVE_ID==125
shared double nativeMaximum[64];
shared vec2 nativeSum[64];
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100
// One histogram per component. Group-local accumulation avoids serializing
// an entire constant field on one device-memory atomic counter.
shared int nativeRejectHistogram[512];
uint nativeRejectKey(float value) {
    uint bits=floatBitsToUint(value);
    return (bits&0x80000000u)!=0u?~bits:(bits^0x80000000u);
}
float nativeRejectValue(uint key) {
    return uintBitsToFloat((key&0x80000000u)!=0u?(key^0x80000000u):~key);
}
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==108
shared int nativePaletteCount[16];
shared int nativePaletteX[16];
shared int nativePaletteY[16];
shared uint nativePaletteUnsafe;
#endif
int nativeCacheBase(){return max(1024,shape.x*shape.y);}

ivec3 sortRegion(int i) {
    if(idea!=41)return ivec3(0,shape.x*shape.y,i);
    int region=int(controls[0]),x=i%shape.x,y=i/shape.x;
    int x0=(x/region)*region,y0=(y/region)*region;
    int width=min(region,shape.x-x0),height=min(region,shape.y-y0);
    // Tiles are tightly packed, including the partial right and bottom tiles.
    int start=y0*shape.x+x0*height;
    return ivec3(start,width*height,start+(y-y0)*width+x-x0);
}
bool sortBefore(int a,int b) {
    double ka=scalars[nativeCacheBase()+a],kb=scalars[nativeCacheBase()+b];
    if(ka==kb)return a<b; // Native stable/explicit row-major tie order.
    return idea==109&&int(controls[1])==0?ka>kb:ka<kb;
}
double integralAt(int plane,int x,int y) {
    if(x<=0||y<=0)return 0.0LF;
    return scalars[plane*shape.x*shape.y+(y-1)*shape.x+x-1];
}
double integralSum(int plane,int x0,int y0,int x1,int y1) {
#ifdef ISO_METAL_FLOAT32
    if(idea==32){
        if(metadata[16]==0u){
            // Preserve the previous Metal rectangle order outside the exact
            // integer domain.  A large global FP32 prefix is not safe here.
            double sum=0.0LF;for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){vec2 a=readAt(x,y);sum+=plane==0?double(a.x):plane==1?double(a.y):dotv(a,a);}return sum;
        }
        int maximum=int(max(controls[0],controls[1])),ox=(x0/maximum)*maximum,oy=(y0/maximum)*maximum;
        double a=integralAt(plane,x1,y1),b=y0<=oy?0.0LF:integralAt(plane,x1,y0),c=x0<=ox?0.0LF:integralAt(plane,x0,y1),d=x0<=ox||y0<=oy?0.0LF:integralAt(plane,x0,y0);
        precise double value=a-b-c+d;return value;
    }
#endif
    // Preserve the CPU Integral::sum evaluation order, including subtraction.
    precise double value=integralAt(plane,x1,y1)-integralAt(plane,x1,y0)-integralAt(plane,x0,y1)+integralAt(plane,x0,y0);
    return value;
}
vec2 integralMean(int x0,int y0,int x1,int y1) {
    double n=double(x1-x0)*double(y1-y0);
#ifdef ISO_METAL_FLOAT32
    if(idea==54){
        // Unit vectors are fractional; preserve the old local FP32 addition
        // order, while reusing one normalization per input cell.
        precise dvec2 sum=dvec2(0);int count=shape.x*shape.y;
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)sum+=dvec2(state[4*count+y*shape.x+x]);
        return vec2(sum/n);
    }
    if((idea==40||idea==49)&&metadata[16]==0u)return rectangle(x0,y0,x1,y1);
#endif
    return vec2(integralSum(0,x0,y0,x1,y1)/n,integralSum(1,x0,y0,x1,y1)/n);
}
int histogramAt(int bin,int x,int y) {
    if(x<=0||y<=0)return 0;
    return scratch[bin*shape.x*shape.y+(y-1)*shape.x+x-1];
}
int histogramSum(int bin,int x0,int y0,int x1,int y1) {
    return histogramAt(bin,x1,y1)-histogramAt(bin,x1,y0)-histogramAt(bin,x0,y1)+histogramAt(bin,x0,y0);
}
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==106
// During hierarchical merging, one invocation owns an entire disjoint tile.
// Union-by-rank limits depth to floor(log2(512*512)) == 18. No atomics, global
// convergence loop, or whole-field serial walk is needed for discovery.
int islandRoot(int cell) {
    for(int hop=0;hop<19;++hop) {
        int parent=scratch[cell];
        if(parent==cell)return cell;
        cell=parent;
    }
    return cell; // The supported grid/rank invariant proves this is a root.
}
void islandJoin(int a,int b,int n) {
    a=islandRoot(a);b=islandRoot(b);if(a==b)return;
    int rankA=scratch[n+a],rankB=scratch[n+b];
    if(rankA<rankB||(rankA==rankB&&scratch[2*n+a]>scratch[2*n+b])) {
        int temporary=a;a=b;b=temporary;
    }
    scratch[b]=a;
    scratch[2*n+a]=min(scratch[2*n+a],scratch[2*n+b]);
    if(rankA==rankB)scratch[n+a]=rankA+1;
}
#endif

bool parallelGlobalStage(int i,int n) {
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==7 || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==108
    if(phase==17) {
        if((idea==7||idea==16)&&i<256)scratch[4*n+i]=0;
        if(idea==108&&i==0)metadata[16]=0u;
        if(idea==108&&i<clamp(int(controls[0]),2,16)&&schedule.w!=0)
            state[8*n+i]=readIndex(min(n-1,int((double(i)+.5LF)*double(n)/double(clamp(int(controls[0]),2,16)))));
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==7 || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==105 || ISO_NATIVE_ID==106 || ISO_NATIVE_ID==108
    if(phase==18) {
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==108
        if(idea==108) {
            // The CPU palette adds integer-valued float vectors in row order.
            // Within n*max(abs(component)) <= 2^24, every possible partial
            // sum is an exactly representable float integer. Integer group
            // sums then reproduce that same result, regardless of atomics'
            // arrival order. Out-of-domain values only set a fallback flag;
            // they are never converted to int or allowed to overflow a sum.
            uint lane=gl_LocalInvocationID.x;
            if(lane<16u){nativePaletteCount[lane]=0;nativePaletteX[lane]=0;nativePaletteY[lane]=0;}
            if(lane==0u)nativePaletteUnsafe=0u;
            barrier();
            int size=clamp(int(controls[0]),2,16);
            if(i<n) {
                vec2 a=readIndex(i);int selected=0;double best=1e300LF;
                for(int k=0;k<size;++k) {
                    vec2 palette=state[8*n+k],difference=subv(a,palette);
                    double distance=int(controls[2])==1?1.0LF-dotv(unitv(a),unitv(palette)):
                        int(controls[2])==2?abs(lengthv(a)-lengthv(palette)):dotv(difference,difference);
                    if(distance<best){best=distance;selected=k;}
                }
                scratch[i]=selected;
                atomicAdd(nativePaletteCount[selected],1);
                float bound=float(16777216/n);
                if(abs(a.x)<=bound&&abs(a.y)<=bound) {
                    atomicAdd(nativePaletteX[selected],int(a.x));
                    atomicAdd(nativePaletteY[selected],int(a.y));
                } else atomicOr(nativePaletteUnsafe,1u);
            }
            // Padded lanes must reach both barriers. Each group publishes
            // three fixed 16-entry planes: count, x sum and y sum.
            barrier();
            if(lane<uint(size)) {
                int base=n+int(gl_WorkGroupID.x)*48+int(lane);
                scratch[base]=nativePaletteCount[lane];
                scratch[base+16]=nativePaletteX[lane];
                scratch[base+32]=nativePaletteY[lane];
            }
            if(lane==0u&&nativePaletteUnsafe!=0u)atomicOr(metadata[16],1u);
            return true;
        }
#endif
        if(idea==16) {
            // Max is order independent.  Every lane participates, including
            // padded tail lanes, so no invocation exits before the barriers.
            double value=i<n?lengthv(readIndex(i)):0.0LF;
            if(i<n)scalars[nativeCacheBase()+i]=value;
            uint lane=gl_LocalInvocationID.x;
            nativeMaximum[lane]=value;barrier();
            for(uint stride=32u;stride!=0u;stride>>=1u) {
                if(lane<stride)nativeMaximum[lane]=max(nativeMaximum[lane],nativeMaximum[lane+stride]);
                barrier();
            }
            if(lane==0u)scalars[nativeCacheBase()+n+int(gl_WorkGroupID.x)]=nativeMaximum[0];
            return true;
        }
        if(i>=n)return true;
        vec2 a=readIndex(i);
        if(idea==7&&lengthv(a)>=controls[1]) {
            int bins=int(controls[0]);
            int bin=int(fractd(angle(a)/(2.0LF*ISO_PI))*double(bins))%bins;
            atomicAdd(scratch[4*n+bin],1);
        }
        if(idea==105) {
            double q=lengthv(a);
            // Interleaved products let three ordered accumulator lanes read
            // adjacent values without repeating square roots or coordinates.
            int base=nativeCacheBase()+3*i;
            scalars[base]=double(i%shape.x)*q;
            scalars[base+1]=double(i/shape.x)*q;
            scalars[base+2]=q;
        }
        if(idea==106) {
            int x=i%shape.x,y=i/shape.x,edges=0;
            if(x>0&&lengthv(subv(readIndex(i-1),a))<=controls[0])edges|=1;
            if(x+1<shape.x&&lengthv(subv(readIndex(i+1),a))<=controls[0])edges|=2;
            if(y>0&&lengthv(subv(readIndex(i-shape.x),a))<=controls[0])edges|=4;
            if(y+1<shape.y&&lengthv(subv(readIndex(i+shape.x),a))<=controls[0])edges|=8;
            scratch[3*n+i]=edges;
            if(int(controls[2])==3||n<=256)scratch[i]=-1;
            else {scratch[i]=i;scratch[n+i]=0;scratch[2*n+i]=i;}
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==106
    if(phase==46) {
        // Each invocation owns one disjoint 8x8 tile. Its bounded serial walk
        // joins all internal edges before the larger hierarchy merges tiles.
        const int span=8;int columns=(shape.x+span-1)/span;
        int rows=(shape.y+span-1)/span;if(i>=columns*rows)return true;
        int x0=(i%columns)*span,y0=(i/columns)*span;
        int x1=min(shape.x,x0+span),y1=min(shape.y,y0+span);
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x) {
            int cell=y*shape.x+x,edges=scratch[3*n+cell];
            if(x+1<x1&&(edges&2)!=0)islandJoin(cell,cell+1,n);
            if(y+1<y1&&(edges&8)!=0)islandJoin(cell,cell+shape.x,n);
        }
        return true;
    }
    if(phase==40) {
        // sortWidth is the current power-of-two tile span for this Mod only.
        // Each edge is considered at the unique hierarchy level whose middle
        // boundary separates its endpoints. Adjacent tiles never share state.
        int span=sortWidth,columns=(shape.x+span-1)/span;
        int rows=(shape.y+span-1)/span;if(i>=columns*rows)return true;
        int x0=(i%columns)*span,y0=(i/columns)*span;
        int x1=min(shape.x,x0+span),y1=min(shape.y,y0+span);
        int middleX=x0+span/2,middleY=y0+span/2;
        if(middleX<x1)for(int y=y0;y<y1;++y) {
            int left=y*shape.x+middleX-1;
            if((scratch[3*n+left]&2)!=0)islandJoin(left,left+1,n);
        }
        if(middleY<y1)for(int x=x0;x<x1;++x) {
            int top=(middleY-1)*shape.x+x;
            if((scratch[3*n+top]&8)!=0)islandJoin(top,top+shape.x,n);
        }
        return true;
    }
    if(phase==41) {
        // Snapshot labels before overwriting any union-find parent pointer.
        // Adjacency is now dead, so its plane becomes the component counters.
        if(i<n){scratch[n+i]=scratch[2*n+islandRoot(i)];scratch[3*n+i]=0;}
        return true;
    }
    if(phase==42) {
        if(i<n){int root=scratch[n+i];scratch[i]=root;atomicAdd(scratch[3*n+root],1);}
        return true;
    }
    if(phase==44) {
        // Independent row scans are bounded by 512 cells. Counts and ordinal
        // prefixes are integers, exactly represented even in the Metal path.
        if(i<shape.y) {
            int roots=0;
            for(int x=0;x<shape.x;++x) {
                int cell=i*shape.x+x;
                scalars[cell]=double(scratch[3*n+cell]);
                if(scratch[cell]==cell)++roots;
                scratch[n+cell]=roots;
            }
            scalars[nativeCacheBase()+i]=double(roots);
        }
        return true;
    }
    if(phase==45) {
        // Canonical roots are the minimum row-major cells, matching BFS start
        // order. Prefixing those roots therefore retains component numbering.
        if(i<shape.y) {
            int before=0;
            for(int y=0;y<i;++y)before+=int(scalars[nativeCacheBase()+y]);
            for(int x=0;x<shape.x;++x) {
                int cell=i*shape.x+x;
                if(scratch[cell]==cell)scratch[2*n+cell]=before+scratch[n+cell]-1;
            }
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==106 || ISO_NATIVE_ID==108
    if(phase==19) {
        if(idea==16&&i==0) {
            double value=1.0LF;
            for(int k=0;k<(n+63)/64;++k)value=max(value,scalars[nativeCacheBase()+n+k]);
            scalars[512]=value;
        }
        if(idea==108&&i<clamp(int(controls[0]),2,16)) {
            vec2 sum=vec2(0);int count=0;
            if(metadata[16]==0u) {
                ivec2 exactSum=ivec2(0);
                for(int group=0;group<(n+63)/64;++group) {
                    int base=n+group*48+i;
                    count+=scratch[base];exactSum+=ivec2(scratch[base+16],scratch[base+32]);
                }
                sum=vec2(exactSum);
            } else {
                // Preserve the original per-cluster row-major float sums
                // when any input could make reordered accumulation inexact.
                for(int j=0;j<n;++j)if(scratch[j]==i){sum=addv(sum,readIndex(j));++count;}
            }
            if(count!=0)state[8*n+i]=mixv(state[8*n+i],mulv(sum,1.0LF/double(count)),pct(controls[1]));
        }
        if(idea==106&&i<n&&scratch[i]==i) {
            double theta=(random01(uint(i)^editSeed)*2.0LF-1.0LF)*ISO_PI;
            if(int(controls[2])==0) {
                scalars[nativeCacheBase()+i]=native_cos(theta);
                scalars[nativeCacheBase()+n+i]=native_sin(theta);
            } else if(int(controls[2])==2) {
                precise double timePhase=tick*.15LF+theta;
                scalars[nativeCacheBase()+i]=1.0LF+native_sin(timePhase);
            }
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==109
    if(phase==20) {
        if(i>=n)return true;
        ivec3 region=sortRegion(i);
        scratch[region.z]=i;
        // Motion Sort's CPU comparator uses length, not squared length.
        // Keep that distinction even when two large keys round to one length.
        #ifdef ISO_METAL_FLOAT32
        // FP32 sqrt can create extra equal keys. Keep the existing Metal
        // squared-length comparison; GL retains the CPU double-length key.
        scalars[nativeCacheBase()+i]=sortKey(i,sortMode);
#else
        scalars[nativeCacheBase()+i]=idea==41&&sortMode==0?lengthv(readIndex(i)):sortKey(i,sortMode);
#endif
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==109
    if(phase==21) {
        if(i>=n)return true;
        ivec3 region=sortRegion(i);
        int position=region.z,relative=position-region.x;
        int pair=region.x+(relative/(2*sortWidth))*(2*sortWidth);
        int middle=min(region.x+region.y,pair+sortWidth),end=min(region.x+region.y,pair+2*sortWidth);
        bool left=position<middle;
        int runStart=left?pair:middle,lo=left?middle:pair,hi=left?end:middle,otherStart=lo;
        int source=sortRead*n,target=(1-sortRead)*n,value=scratch[source+position];
        // Binary-rank each item in the opposite sorted run.  The total order
        // includes the original index, so every output address has one writer.
        while(lo<hi){int mid=lo+(hi-lo)/2;if(sortBefore(scratch[source+mid],value))lo=mid+1;else hi=mid;}
        scratch[target+pair+(position-runStart)+(lo-otherStart)]=value;
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==109
    if(phase==22) {
        if(i>=n)return true;
        if(idea==41)state[7*n+i]=readIndex(scratch[sortRead*n+sortRegion(i).z]);
        if(idea==109) {
            int size=min(n,rounded(double(n)*pct(controls[0])));
            scalars[scratch[sortRead*n+i]]=i<size?1.0LF:0.0LF;
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100
    if(phase==53) {
        // Tiny fields need no histogram setup. At most four values per
        // component make stable rank counting bounded to 32 comparisons.
        if(i==0) {
            vec2 median=vec2(0);
            for(int axis=0;axis<2;++axis)for(int candidate=0;candidate<n;++candidate) {
                float value=readIndex(candidate)[axis];int rank=0;
                for(int other=0;other<n;++other) {
                    float compared=readIndex(other)[axis];
                    if(compared<value||(compared==value&&other<candidate))++rank;
                }
                if(rank==n/2)median[axis]=value;
            }
            state[8*n+1]=median;
        }
        return true;
    }
    if(phase==50) {
        if(i<512)scratch[i]=0;
        if(i==0){metadata[16]=0u;metadata[17]=uint(n/2);metadata[18]=0u;metadata[19]=uint(n/2);}
        return true;
    }
    if(phase==51) {
        uint lane=gl_LocalInvocationID.x;
        for(uint bin=lane;bin<512u;bin+=64u)nativeRejectHistogram[bin]=0;
        barrier();
        if(i<n) {
            // readIndex supplies exactly the values formerly passed to the
            // full sort: int32-to-float rounding is intentional, and absent
            // or invalid vectors are zero. All keys are finite, with +0.
            vec2 value=readIndex(i);
            uint xkey=nativeRejectKey(value.x),ykey=nativeRejectKey(value.y);
            uint mask=~(0xffffffffu>>uint(24-sortWidth));
            if((xkey&mask)==metadata[16])atomicAdd(nativeRejectHistogram[(xkey>>uint(sortWidth))&255u],1);
            if((ykey&mask)==metadata[18])atomicAdd(nativeRejectHistogram[256u+((ykey>>uint(sortWidth))&255u)],1);
        }
        barrier();
        for(uint bin=lane;bin<512u;bin+=64u)if(nativeRejectHistogram[bin]!=0)
            atomicAdd(scratch[bin],nativeRejectHistogram[bin]);
        return true;
    }
    if(phase==52) {
        if(i==0) {
            uint xrank=metadata[17],yrank=metadata[19],xbyte=0u,ybyte=0u;
            bool xfound=false,yfound=false;
            for(uint bin=0u;bin<256u;++bin) {
                uint nx=uint(scratch[bin]),ny=uint(scratch[256u+bin]);
                // Clearing here prepares the next radix round without a
                // separate dispatch. Only this invocation touches the bins.
                scratch[bin]=0;scratch[256u+bin]=0;
                if(!xfound){if(xrank<nx){xbyte=bin;xfound=true;}else xrank-=nx;}
                if(!yfound){if(yrank<ny){ybyte=bin;yfound=true;}else yrank-=ny;}
            }
            metadata[16]|=xbyte<<uint(sortWidth);metadata[17]=xrank;
            metadata[18]|=ybyte<<uint(sortWidth);metadata[19]=yrank;
            if(sortWidth==0)state[8*n+1]=vec2(nativeRejectValue(metadata[16]),nativeRejectValue(metadata[18]));
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==16
    if(phase==23) {
        if(i<n)atomicAdd(scratch[4*n+min(255,int(scalars[nativeCacheBase()+i]*255.0LF/scalars[512]))],1);
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100 || ISO_NATIVE_ID==107 || ISO_NATIVE_ID==125
    if(phase==24) {
        // Incoming fields are integer vectors converted to float.  If the
        // total absolute bound fits float's exact integer range, every tree
        // and ordered partial sum is identical.  Otherwise phase25 uses the
        // original ordered CPU sum; no approximate reduction is admitted.
        uint lane=gl_LocalInvocationID.x;
        vec2 value=i<n?readIndex(i):vec2(0);
        nativeSum[lane]=value;nativeMaximum[lane]=double(max(abs(value.x),abs(value.y)));barrier();
        for(uint stride=32u;stride!=0u;stride>>=1u){
            if(lane<stride){nativeSum[lane]=addv(nativeSum[lane],nativeSum[lane+stride]);nativeMaximum[lane]=max(nativeMaximum[lane],nativeMaximum[lane+stride]);}
            barrier();
        }
        if(lane==0u){int group=int(gl_WorkGroupID.x);state[5*n+group]=nativeSum[0];scalars[nativeCacheBase()+group]=nativeMaximum[0];}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100 || ISO_NATIVE_ID==107 || ISO_NATIVE_ID==125
    if(phase==25) {
        if(i==0){
            vec2 sum=vec2(0);double maximum=0.0LF;
            for(int k=0;k<(n+63)/64;++k){sum=addv(sum,state[5*n+k]);maximum=max(maximum,scalars[nativeCacheBase()+k]);}
            state[8*n+2]=maximum<=double(16777216/n)?mulv(sum,1.0LF/double(n)):orderedGlobalMean(n);
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==32 || ISO_NATIVE_ID==40 || ISO_NATIVE_ID==49 || ISO_NATIVE_ID==54
    if(phase==30) {
#ifdef ISO_METAL_FLOAT32
        if(idea==54)return true;
#endif
        if(i<shape.y){
            // One invocation per row; every row sum has the CPU's x order.
            precise double sx=0.0LF,sy=0.0LF,sp=0.0LF;double maximumValue=0.0LF;
            for(int x=0;x<shape.x;++x){
#ifdef ISO_METAL_FLOAT32
                // Tile-local prefixes keep the FP32 bound small for adaptive
                // tiles.  Every requested rectangle lies in one root tile.
                if(idea==32&&x%int(max(controls[0],controls[1]))==0){sx=0.0LF;sy=0.0LF;sp=0.0LF;}
#endif
                int j=i*shape.x+x;vec2 value=idea==54?state[4*n+j]:readIndex(j);
                sx+=double(value.x);sy+=double(value.y);sp+=dotv(value,value);
                maximumValue=max(maximumValue,idea==32?dotv(value,value):double(max(abs(value.x),abs(value.y))));
                scalars[j]=sx;scalars[n+j]=sy;if(idea==32)scalars[2*n+j]=sp;
            }
            scalars[3*n+i]=maximumValue;
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==32 || ISO_NATIVE_ID==40 || ISO_NATIVE_ID==49 || ISO_NATIVE_ID==54
    if(phase==31) {
#ifdef ISO_METAL_FLOAT32
        if(idea==54)return true;
#endif
        if(i<shape.x){
            // Independent columns then reproduce the CPU's top+row sums.
            precise double sx=0.0LF,sy=0.0LF,sp=0.0LF;
            for(int y=0;y<shape.y;++y){
#ifdef ISO_METAL_FLOAT32
                if(idea==32&&y%int(max(controls[0],controls[1]))==0){sx=0.0LF;sy=0.0LF;sp=0.0LF;}
#endif
                int j=y*shape.x+i;sx+=scalars[j];sy+=scalars[n+j];scalars[j]=sx;scalars[n+j]=sy;if(idea==32){sp+=scalars[2*n+j];scalars[2*n+j]=sp;}
            }
        }
        if(i==0){
            double maximumValue=0.0LF;for(int y=0;y<shape.y;++y)maximumValue=max(maximumValue,scalars[3*n+y]);
            int maximum=int(max(controls[0],controls[1])),area=idea==32?maximum*maximum:n;
            metadata[16]=maximumValue<=double(16777216/area)?1u:0u;
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==54
    if(phase==35) {
        if(i<n)state[4*n+i]=unitv(readIndex(i));
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==102
    if(phase==32) {
        if(i<n){vec2 value=readIndex(i);scratch[8*n+i]=lengthv(value)>1e-8LF?(int(floor((angle(value)+ISO_PI)*4.0LF/ISO_PI))&7):-1;}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==102
    if(phase==33) {
        if(i<shape.y*8){int bin=i/shape.y,y=i%shape.y,sum=0;for(int x=0;x<shape.x;++x){int j=y*shape.x+x;sum+=scratch[8*n+j]==bin?1:0;scratch[bin*n+j]=sum;}}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==102
    if(phase==34) {
        if(i<shape.x*8){int bin=i/shape.x,x=i%shape.x,sum=0;for(int y=0;y<shape.y;++y){int j=y*shape.x+x;sum+=scratch[bin*n+j];scratch[bin*n+j]=sum;}}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==125
    if(phase==27) {
        if(i<n){scalars[2*n+i]-=scalars[3*n+6];if(resetState!=0)scalars[i]=0.0LF;}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==125
    if(phase==28) {
        if(i<n)scalars[i]-=scalars[3*n+7];
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==105
    if(phase==60) {
        // One accumulator per lane, never a tree reduction: each component
        // sees the exact original row-order additions in GL double and MSL
        // float32. All lanes reach the barrier, including thin/one-cell grids.
        uint lane=gl_LocalInvocationID.x;
        if(lane<3u) {
            precise double sum=0.0LF;
            int base=nativeCacheBase()+int(lane);
            for(int j=0;j<n;++j)sum+=scalars[base+3*j];
            nativeMaximum[lane]=sum;
        }
        barrier();
        if(lane==0u) {
            double sx=nativeMaximum[0],sy=nativeMaximum[1],total=nativeMaximum[2];
            double cx=total>1e-8LF?sx/total:double(shape.x-1)*.5LF;
            double cy=total>1e-8LF?sy/total:double(shape.y-1)*.5LF;
            if(resetState!=0){scalars[0]=cx;scalars[1]=cy;}
            scalars[0]+=(cx-scalars[0])*pct(controls[0]);
            scalars[1]+=(cy-scalars[1])*pct(controls[0]);
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==125
    if(phase==62) {
        if(i==0) {
            // The final two padding slots avoid live solver/coefficients and
            // phase24's small-grid maximum at offset 1024, including n == 1.
            int geometry=4*n+1022;
            // Dimensions change only on reset. Retain the original nested
            // addition order rather than a closed form with different FP32 sums.
            if(resetState!=0) {
                precise double xx=0.0LF,yy=0.0LF;
                for(int y=0;y<shape.y;++y)for(int x=0;x<shape.x;++x) {
                    double dx=double(x)-double(shape.x-1)*.5LF;
                    double dy=double(y)-double(shape.y-1)*.5LF;
                    xx+=dx*dx;yy+=dy*dy;
                }
                scalars[geometry]=xx;scalars[geometry+1]=yy;
            }
            vec2 global=globalMean(n);
            precise double vxx=0.0LF,vxy=0.0LF,vyx=0.0LF,vyy=0.0LF;
            for(int y=0;y<shape.y;++y)for(int x=0;x<shape.x;++x) {
                double dx=double(x)-double(shape.x-1)*.5LF;
                double dy=double(y)-double(shape.y-1)*.5LF;
                vec2 u=subv(readAt(x,y),global);
                // Preserve the explicit multiply-before-add boundary in both
                // original GL double and the generated Metal FP32 profile.
                precise double px=double(u.x)*dx,py=double(u.x)*dy;
                precise double qx=double(u.y)*dx,qy=double(u.y)*dy;
                vxx+=px;vxy+=py;vyx+=qx;vyy+=qy;
            }
            double xx=scalars[geometry],yy=scalars[geometry+1];
            double axx=xx>1e-8LF?vxx/xx:0.0LF;
            double axy=yy>1e-8LF?vxy/yy:0.0LF;
            double ayx=xx>1e-8LF?vyx/xx:0.0LF;
            double ayy=yy>1e-8LF?vyy/yy:0.0LF;
            int q=3*n;
            scalars[q]=axx;scalars[q+1]=axy;scalars[q+2]=ayx;scalars[q+3]=ayy;
            scalars[q+4]=.5LF*(axy+ayx);scalars[q+5]=.5LF*(ayx-axy);
            state[8*n]=global;
        }
        return true;
    }
#endif
    return false;
}

void globalStage(int n){
 int base=8*n;
 if(idea==7){int bins=int(controls[0]),best=0;for(int k=1;k<bins;++k)if(scratch[4*n+k]>scratch[4*n+best])best=k;vec2 target=polar(1.0LF,(double(best)+.5LF)*2.0LF*ISO_PI/double(bins)),prior=resetState!=0?target:state[base];if(scratch[4*n+best]>0)prior=unitv(mixv(prior,target,1.0LF-percent(controls[2])));state[base]=prior;}
 if(idea==16){double sum=0.0LF;for(int k=0;k<256;++k){double current=double(scratch[4*n+k]);double old=resetState!=0?current:scalars[k];old=old*percent(controls[2])+current*(1.0LF-percent(controls[2]));scalars[k]=old;sum+=old;scalars[256+k]=sum;}scalars[513]=sum;}

 if(idea==100)state[base]=mixv(globalMean(n),state[base+1],pct(controls[1]));
 if(idea==106&&(int(controls[2])==3||n<=256)){
  // Tiny fields and Mean Flow retain the original BFS; Mean Flow also keeps
  // its float summation order. Larger other modes use hierarchical stages.
  int region=0;const int delta[4]=int[4](-1,1,-shape.x,shape.x);
  for(int start=0;start<n;++start){
   if(scratch[start]>=0)continue;
   int size=1;scratch[n]=start;scratch[start]=start;vec2 sum=vec2(0);
   for(int q=0;q<size;++q){int i=scratch[n+q];if(int(controls[2])==3)sum=addv(sum,readIndex(i));int edges=scratch[3*n+i];
    for(int d=0;d<4;++d)if((edges&(1<<d))!=0){int j=i+delta[d];if(scratch[j]<0){scratch[j]=start;scratch[n+size++]=j;}}}
   scalars[start]=double(size);scratch[2*n+start]=region;
   if(int(controls[2])==3)state[6*n+start]=mulv(sum,1.0LF/double(size));
   ++region;
  }
 }
 if(idea==107){vec2 mean=globalMean(n);double force=int(controls[0])==0?double(mean.x):int(controls[0])==1?double(mean.y):lengthv(mean),prior=resetState!=0?0.0LF:scalars[0];scalars[0]=prior+(force*controls[2]-prior)*pct(controls[3]);}


 // Ordered centroid and affine statistics are handled by phases 60-62.

}

uint activeModulo(uint divisor){if(useSchedule==0)return hostActiveIndex%divisor;uint low=invocation[invocationOffset+10],high=invocation[invocationOffset+11],power=((0xffffffffu%divisor)+1u)%divisor;return ((high%divisor)*power+low%divisor)%divisor;}
uvec2 activeDivide(uint divisor){if(useSchedule==0)return uvec2(hostActiveIndex/divisor,0u);uint low=invocation[invocationOffset+10],high=invocation[invocationOffset+11],remainder=high%divisor,qlow=0u;for(int bit=31;bit>=0;--bit){remainder=remainder*2u+((low>>bit)&1u);if(remainder>=divisor){remainder-=divisor;qlow|=1u<<bit;}}return uvec2(qlow,high/divisor);}
double metadataDouble(int index){return packDouble2x32(uvec2(metadata[index],metadata[index+1]));}
void storeMetadataDouble(int index,double value){uvec2 b=unpackDouble2x32(value);metadata[index]=b.x;metadata[index+1]=b.y;}
bool usesHistory(){return idea==81||(idea>=88&&idea<=91)||idea==94||idea==96||idea==98||idea==99;}
void loadInvocation(){resetState=int(metadata[0]);applyEffect=useSchedule!=0?int(invocation[invocationOffset+2]):hostApply;triggered=useSchedule!=0?int(invocation[invocationOffset+3]):hostTriggered;historyCount=int(metadata[1]);historyNewest=int(metadata[3]);historyWrite=int(metadata[6]);activeIndex=useSchedule!=0?invocation[invocationOffset+10]:hostActiveIndex;tick=useSchedule!=0?double(invocation[invocationOffset+11])*4294967296.0LF+double(activeIndex):hostTick;schedule=hostSchedule;clockValues=hostClocks;
 if(idea==36){clockValues.x=metadataDouble(8);clockValues.y=metadataDouble(10);}
 if(idea==70)schedule.x=int(activeDivide(uint(max(1.0LF,controls[2]))).x);
 if(idea==72)schedule.x=triggered!=0||activeModulo(uint(max(1.0LF,controls[2])))==0u?1:0;
 if(idea==87){const int patterns[32]=int[32](0,1,2,3,0,1,2,3,3,4,0,4,3,4,2,4,0,1,2,3,3,2,1,0,0,1,1,2,0,1,1,3);int step=int((activeDivide(uint(max(1,int(controls[1])))).x+uint(controls[2]))%8u);schedule.x=step;schedule.y=int(metadata[7])!=step?1:0;schedule.z=patterns[clamp(int(controls[0]),0,3)*8+step];}
 if(idea==91){precise double theta=tick*controls[2]*2.0LF*ISO_PI;precise double age=controls[0]+controls[1]*(.7LF*native_sin(theta)+.3LF*native_sin(theta*1.61803398875LF));clockValues.x=age;}
 if(idea==93)schedule.x=int(activeModulo(uint(max(1,int(controls[1])))));
 if(idea==96)schedule.x=int(activeDivide(uint(max(1,int(controls[2])))).x);
 if(idea==108)schedule.w=resetState!=0||metadata[5]!=uint(controls[0])?1:0;
}

void main(){
 int i=int(gl_GlobalInvocationID.x);int count=shape.x*shape.y;
 if(phase==14){if(i==0){if(hostReset!=0){
    metadata[0]=1u;
    metadata[1]=0u;
    metadata[2]=0u;
    metadata[3]=0u;
    metadata[4]=0u;
    metadata[5]=0u;
    metadata[6]=0u;
    metadata[7]=0u;
    metadata[8]=0u;
    metadata[9]=0u;
    metadata[10]=0u;
    metadata[11]=0u;
    metadata[12]=0u;
    metadata[13]=0u;
    metadata[14]=0u;
    metadata[15]=0u;
    metadata[16]=0u;
    metadata[17]=0u;
    metadata[18]=0u;
    metadata[19]=0u;
    metadata[20]=0u;
    metadata[21]=0u;
    metadata[22]=0u;
    metadata[23]=0u;
    metadata[24]=0u;
    metadata[25]=0u;
    metadata[26]=0u;
    metadata[27]=0u;
    metadata[28]=0u;
    metadata[29]=0u;
    metadata[30]=0u;
    metadata[31]=0u;
}if(useSchedule==0||invocation[invocationOffset]!=0u){if(usesHistory()){metadata[6]=metadata[2];if(idea!=99){metadata[3]=metadata[2];metadata[2]=(metadata[2]+1u)%32u;metadata[1]=min(32u,metadata[1]+1u);}}}}return;}
 loadInvocation();
 if(useSchedule!=0&&invocation[invocationOffset]==0u){if(phase==1&&i<count)for(int p=0;p<4;++p)outgoing[i*4+p]=incoming[i*4+p];return;}
 if(phase==15){if(i==0){if(idea==99){metadata[3]=metadata[2];metadata[2]=(metadata[2]+1u)%32u;metadata[1]=min(32u,metadata[1]+1u);}if(idea==36&&applyEffect!=0){double ox=metadataDouble(8)+controls[0],oy=metadataDouble(10)+controls[1],px=double(max(2,2*shape.x)),py=double(max(2,2*shape.y));storeMetadataDouble(8,ox-roundEven(ox/px)*px);storeMetadataDouble(10,oy-roundEven(oy/py)*py);}if(idea==87)metadata[7]=uint(schedule.x);if(idea==108)metadata[5]=uint(controls[0]);metadata[0]=0u;}return;}
 if(parallelGlobalStage(i,count))return;
 if(i>=count)return;
 int x=i%shape.x,y=i/shape.x;ivec4 original=incoming[i*4];
 precise vec2 a=readAt(x,y),edited=a;double shortSide=double(min(shape.x,shape.y));
 if(phase==0){state[(8+historyWrite)*count+i]=a;return;}
 if(phase==2){state[(8+historyWrite)*count+i]=state[7*count+i];return;}
 if(phase==3){state[i]=state[7*count+i];return;}
 if(phase==4){state[i]=a;return;}
 if(phase==16){if(resetState!=0)state[i]=a;return;}
 if(phase==5){state[i]=mulv(mixv(resetState!=0?a:state[i],a,pct(controls[1])),1.0LF-pct(controls[2]));return;}

 if(phase==7){if(i==0)globalStage(count);return;}
 if(phase==8){int q=3*count;double dx=double(x)-double(shape.x-1)*.5LF,dy=double(y)-double(shape.y-1)*.5LF;vec2 affine=vec2(scalars[q]*dx+scalars[q+1]*dy,scalars[q+2]*dx+scalars[q+3]*dy);state[i]=subv(subv(a,state[8*count]),affine);return;}
 if(phase==9){precise float v=oldMemory(x+1,y).x-oldMemory(x-1,y).x+oldMemory(x,y+1).y-oldMemory(x,y-1).y;scalars[2*count+i]=.5LF*double(v);return;}
 if(phase==10){if(i==0){double average=0.0LF;for(int j=0;j<count;++j)average+=scalars[2*count+j];scalars[3*count+6]=average/double(count);}return;}
 if(phase==11||phase==12||phase==63){precise double next=.25LF*(phi(x-1,y)+phi(x+1,y)+phi(x,y-1)+phi(x,y+1)-scalars[2*count+i]);scalars[(phase==11?count:0)+i]=next;if(phase==63&&i==0)scalars[3*count+7]=next;return;}
 switch(idea){
 case 7:if(lengthv(a)>=controls[1])edited=mulv(state[8*count],lengthv(a));break;
 case 16:{int bin=min(255,int(lengthv(a)*255.0LF/scalars[512]));double rank=(scalars[256+bin]-.5LF*scalars[bin])/max(scalars[513],1.0LF);edited=mulv(unitv(a),controls[0]*iso_pow(clamp(rank,0.0LF,1.0LF),controls[1]));break;}
 case 41:edited=state[7*count+i];break;
 case 106:{int root=scratch[i];if(scalars[root]>=controls[1]){int mode=int(controls[2]);edited=mode==0?rotv(a,scalars[nativeCacheBase()+root],scalars[nativeCacheBase()+count+root]):mode==1?mulv(a,(scratch[2*count+root]&1)!=0?-1.0LF:1.0LF):mode==2?mulv(a,scalars[nativeCacheBase()+root]):state[6*count+root];}break;}
 case 100:edited=mulv(subv(a,mulv(state[8*count],pct(controls[0]))),controls[2]);break;
 case 102:{int radius=int(controls[0]),hist[8],n=0,x0=max(0,x-radius),x1=min(shape.x,x+radius+1),y0=max(0,y-radius),y1=min(shape.y,y+radius+1);for(int k=0;k<8;++k){hist[k]=histogramSum(k,x0,y0,x1,y1);n+=hist[k];}double entropy=0.0LF;if(n>0)for(int k=0;k<8;++k){double p=double(hist[k])/double(n);if(p>1e-8LF)entropy-=p*iso_log(p)/iso_log(8.0LF);}double gate=clamp((entropy-pct(controls[1]))/max(.01LF,1.0LF-pct(controls[1])),0.0LF,1.0LF);edited=polar(lengthv(a)*(1.0LF+controls[2]*gate),angle(a)+(random01(uint(i)^editSeed)*2.0LF-1.0LF)*ISO_PI*gate*controls[2]);break;}
 case 105:{vec2 d=vec2(scalars[0]-double(x),scalars[1]-double(y));double radius=max(1.0LF,shortSide*controls[1]*.01LF),fade=iso_pow(clamp(1.0LF-lengthv(d)/radius,0.0LF,1.0LF),2.0LF);if(int(controls[2])==1)d=vec2(-d.y,d.x);else if(int(controls[2])==2)d=mulv(d,-1.0LF);edited=addv(a,mulv(unitv(d),controls[3]*fade));break;}
 case 107:{vec2 d=vec2((double(x)-double(shape.x-1)*.5LF)/max(1.0LF,shortSide*.5LF),(double(y)-double(shape.y-1)*.5LF)/max(1.0LF,shortSide*.5LF));if(int(controls[1])==0)d=vec2(-d.y,d.x);else if(int(controls[1])==2)d=mulv(d,-1.0LF);edited=addv(a,mulv(d,scalars[0]));break;}
 case 108:{vec2 target=state[8*count+scratch[i]];if(int(controls[2])==1)target=mulv(unitv(target),lengthv(a));else if(int(controls[2])==2)target=mulv(unitv(a),lengthv(target));edited=target;break;}
 case 109:if(scalars[i]!=0.0LF)edited=rotatev(mulv(a,controls[2]),deg(controls[3]));break;
 case 125:{int q=3*count;double dx=double(x)-double(shape.x-1)*.5LF,dy=double(y)-double(shape.y-1)*.5LF;vec2 local=vec2(.5LF*(phi(x+1,y)-phi(x-1,y)),.5LF*(phi(x,y+1)-phi(x,y-1))),expansion=addv(vec2(scalars[q]*dx+scalars[q+4]*dy,scalars[q+4]*dx+scalars[q+3]*dy),local),rotation=subv(addv(vec2(-scalars[q+5]*dy,scalars[q+5]*dx),state[i]),local);edited=addv(addv(mulv(rotation,controls[0]*.01LF),mulv(expansion,controls[1]*.01LF)),mulv(state[8*count],controls[2]*.01LF));break;}

 case 1:{double step=2.0LF*ISO_PI/max(2.0LF,controls[0]),offset=deg(controls[1]);double t=double(rounded((angle(a)-offset)/step))*step+offset;edited=polar(lengthv(a),t);break;}
 case 3:{double width=deg(controls[0]),axis=deg(controls[1]),q=fractd((angle(a)-axis+width)/(2.0LF*width)),folded=width*(1.0LF-4.0LF*abs(q-.5LF));edited=polar(lengthv(a),axis+folded);break;}
 case 4:edited=polar(lengthv(a),angle(a)*controls[0]+deg(controls[1]));break;
 case 5:{vec2 r=unitv(centered(x,y,controls[1],controls[2]));if(controls[0]>=.5LF)r=vec2(-r.y,r.x);edited=mulv(r,dotv(a,r));break;}
 case 6:edited=rotatev(a,deg(controls[0])*iso_pow(clamp(lengthv(a)/controls[1],0.0LF,1.0LF),controls[2]));break;
 case 8:{double difference=abs(wrapAngle(angle(a)-deg(controls[0]))),gate=1.0LF-smoothd(deg(controls[1])*.45LF,deg(controls[1])*.5LF,difference);edited=mulv(a,1.0LF+percent(controls[2])*gate);break;}
 case 9:{double q=clamp(lengthv(a)/controls[1],0.0LF,1.0LF);if(controls[2]==1.0LF)q=sqrt(q);else if(controls[2]==2.0LF)q*=q;q=double(rounded(q*(controls[0]-1.0LF)))/(controls[0]-1.0LF);if(controls[2]==1.0LF)q*=q;else if(controls[2]==2.0LF)q=sqrt(q);edited=mulv(unitv(a),q*controls[1]);break;}
 case 11:{double speed=lengthv(a);if(speed>=controls[2]&&speed>=1e-8LF)edited=mulv(unitv(a),controls[0]*iso_pow(1.0LF-clamp(speed/controls[0],0.0LF,1.0LF),controls[1]));break;}
 case 12:if(lengthv(a)>=controls[1])edited=mulv(unitv(a),controls[0]);break;
 case 13:{double q=fractd(lengthv(a)/controls[0]+percent(controls[2])),target=controls[1]*(1.0LF-abs(2.0LF*q-1.0LF));edited=mulv(unitv(a),target);break;}
 case 15:{double lo=min(controls[0],controls[1]),hi=max(controls[0],controls[1]),speed=lengthv(a),soft=controls[2],gate=soft>0.0LF?smoothd(lo-soft,lo,speed)*(1.0LF-smoothd(hi,hi+soft,speed)):(speed>=lo&&speed<=hi?1.0LF:0.0LF);edited=mulv(a,1.0LF+(percent(controls[3])-1.0LF)*gate);break;}
 case 17:{vec2 r=centered(x,y,controls[0],controls[1]);double radius=shortSide*percent(controls[2]),falloff=iso_pow(clamp(1.0LF-lengthv(r)/radius,0.0LF,1.0LF),controls[4]);edited=addv(a,mulv(unitv(vec2(-r.y,r.x)),controls[3]*falloff));break;}
 case 18:{vec2 r=centered(x,y,controls[0],controls[1]),u=unitv(r);double fade=clamp(1.0LF-lengthv(r)/(shortSide*percent(controls[2])),0.0LF,1.0LF);edited=addv(a,mulv(subv(mulv(vec2(-u.y,u.x),controls[4]),mulv(u,controls[3])),fade));break;}
 case 19:{int n=int(controls[0]),columns=int(ceil(sqrt(double(n)))),rows=(n+columns-1)/columns;double spacing=shortSide*percent(controls[1]),radius=shortSide*percent(controls[2]);vec2 force=vec2(0);for(int k=0;k<n;++k){int ix=k%columns,iy=k/columns;vec2 r=vec2(double(x)-double(shape.x-1)*.5LF-(double(ix)-double(columns-1)*.5LF)*spacing,double(y)-double(shape.y-1)*.5LF-(double(iy)-double(rows-1)*.5LF)*spacing);double d=lengthv(r);if(d>=radius)continue;double signv=controls[3]==0.0LF?(((ix+iy)%2)!=0?-1.0LF:1.0LF):controls[3]==1.0LF?1.0LF:-1.0LF;force=addv(force,mulv(unitv(vec2(-r.y,r.x)),16.0LF*signv*iso_pow(1.0LF-d/radius,2.0LF)));}edited=addv(a,force);break;}
 case 21:{vec2 axis=polar(shortSide*percent(controls[0])*.5LF,deg(controls[1])),r=centered(x,y,0.0LF,0.0LF),positive=subv(r,axis),negative=addv(r,axis);double scale=shortSide*.25LF;vec2 f1=mulv(unitv(positive),controls[2]/iso_pow(1.0LF+lengthv(positive)/scale,controls[3])),f2=mulv(unitv(negative),controls[2]/iso_pow(1.0LF+lengthv(negative)/scale,controls[3]));edited=subv(addv(a,f1),f2);break;}
 case 22:{vec2 r=centered(x,y,controls[0],controls[1]),u=unitv(r);double radius=shortSide*percent(controls[2]),capture=clamp((radius-lengthv(r))/max(1.0LF,radius),-1.0LF,1.0LF);edited=addv(addv(a,mulv(u,capture*controls[3])),mulv(vec2(-u.y,u.x),controls[4]));break;}
 case 24:{vec2 r=centered(x,y,controls[0],controls[1]);double theta=2.0LF*ISO_PI*lengthv(r)/max(.5LF,shortSide*percent(controls[2]))+deg(controls[4]);edited=addv(a,mulv(unitv(r),controls[3]*native_sin(theta)));break;}
 case 27:{vec2 direction=polar(1.0LF,deg(controls[1])),normal=vec2(-direction.y,direction.x);precise float numerator=float(x)*normal.x+float(y)*normal.y;int band=int(floor(double(numerator)/controls[0]));double signv=(band&1)!=0?1.0LF-2.0LF*percent(controls[3]):1.0LF;edited=addv(a,mulv(direction,controls[2]*signv));break;}
 case 31:{vec2 normal=polar(1.0LF,deg(controls[1])),tangent=vec2(-normal.y,normal.x);precise float sum=abs(normal.x)*float(shape.x)+abs(normal.y)*float(shape.y);double extent=double(sum),spacing=extent/(controls[0]+1.0LF),q=dotv(centered(x,y,0.0LF,0.0LF),normal)/max(.5LF,spacing),cell=floor(q),fraction=q-cell,signv=(int(cell)&1)!=0?-1.0LF:1.0LF,width=percent(controls[3])*shortSide/max(.5LF,spacing),transition=width>0.0LF?smoothd(0.0LF,width,min(fraction,1.0LF-fraction)):1.0LF;edited=addv(a,mulv(tangent,controls[2]*signv*transition));break;}
 case 32:{int minimum=int(min(controls[0],controls[1])),maximum=int(max(controls[0],controls[1])),x0=x/maximum*maximum,y0=y/maximum*maximum,x1=min(shape.x,x0+maximum),y1=min(shape.y,y0+maximum);for(int depth=0;depth<12;++depth){vec2 mean=integralMean(x0,y0,x1,y1);double power=integralSum(2,x0,y0,x1,y1);double variance=max(0.0LF,power/double((x1-x0)*(y1-y0))-dotv(mean,mean));if((x1-x0<=minimum&&y1-y0<=minimum)||variance<=controls[2]){edited=mean;break;}int xm=x0+(x1-x0)/2,ym=y0+(y1-y0)/2;bool splitX=xm>x0,splitY=ym>y0;if(!splitX&&!splitY){edited=mean;break;}if(splitX){if(x<xm)x1=xm;else x0=xm;}if(splitY){if(y<ym)y1=ym;else y0=ym;}}break;}
 case 40:{int cell=int(controls[0]),dx=controls[1]==0.0LF?-cell:controls[1]==1.0LF?cell:0,dy=controls[1]==2.0LF?-cell:controls[1]==3.0LF?cell:0,x0=x/cell*cell,y0=y/cell*cell;vec2 current=integralMean(x0,y0,min(shape.x,x0+cell),min(shape.y,y0+cell)),relay=mulv(oldMemory(x+dx,y+dy),percent(controls[2]));edited=lengthv(relay)>lengthv(current)?relay:current;state[7*count+i]=applyEffect!=0?bounded(edited):a;break;}
 case 44:{double cx=double(shape.x-1)*(.5LF+controls[1]*.005LF),cy=double(shape.y-1)*(.5LF+controls[2]*.005LF),rotation=deg(controls[3]),wedge=2.0LF*ISO_PI/controls[0];vec2 r=vec2(double(x)-cx,double(y)-cy);double theta=angle(r)-rotation,sector=floor(theta/wedge),local=theta-sector*wedge;bool reflect=(int(sector)&1)!=0;double mapped=reflect?wedge-local:local;vec2 q=polar(lengthv(r),mapped+rotation),donor=sampleAt(cx+double(q.x),cy+double(q.y)),localVector=rotatev(donor,-rotation);if(reflect){localVector=rotatev(localVector,-wedge*.5LF);localVector.y=-localVector.y;localVector=rotatev(localVector,wedge*.5LF);}edited=rotatev(localVector,rotation+sector*wedge);break;}
 case 46:{vec2 r=centered(x,y,controls[0],controls[1]);double sx=fractd(angle(r)/(2.0LF*ISO_PI)*controls[3])*double(shape.x),sy=fractd(lengthv(r)*controls[2]/max(1.0LF,shortSide*.5LF))*double(shape.y);vec2 donor=sampleInput(sx,sy,true),radial=unitv(r),tangent=vec2(-radial.y,radial.x);edited=addv(mulv(tangent,double(donor.x)),mulv(radial,double(donor.y)));break;}
 case 50:{int radius=int(controls[0]),n=0;vec2 neighbors[49];float xs[49],ys[49];for(int dy=-radius;dy<=radius;++dy)for(int dx=-radius;dx<=radius;++dx){vec2 b=readAt(x+dx,y+dy);neighbors[n]=b;xs[n]=b.x;ys[n]=b.y;++n;}for(int j=1;j<n;++j){float qx=xs[j],qy=ys[j];int k=j;while(k>0&&qx<xs[k-1]){xs[k]=xs[k-1];--k;}xs[k]=qx;k=j;while(k>0&&qy<ys[k-1]){ys[k]=ys[k-1];--k;}ys[k]=qy;}edited=vec2(xs[n/2],ys[n/2]);if(controls[1]==0.0LF){
#ifdef ISO_METAL_FLOAT32
  float maximumValue=0.0;for(int k=0;k<n;++k)maximumValue=max(maximumValue,max(abs(neighbors[k].x),abs(neighbors[k].y)));
  if(maximumValue>float(16777216/(4*n))){
   // Preserve the previous Metal candidate-distance accumulation outside the
   // exact integer range. Prefix costs are used only when every sum is exact.
   double best=1e300LF;for(int j=0;j<n;++j){double cost=0.0LF;for(int k=0;k<n;++k)cost+=double(abs(neighbors[j].x-neighbors[k].x))+double(abs(neighbors[j].y-neighbors[k].y));if(cost<best){best=cost;edited=neighbors[j];}}
  }else{
#endif
  double sx[50],sy[50];sx[0]=0.0LF;sy[0]=0.0LF;
  for(int k=0;k<n;++k){sx[k+1]=sx[k]+double(xs[k]);sy[k+1]=sy[k]+double(ys[k]);}
  double best=1e300LF;
  for(int j=0;j<n;++j){
   vec2 b=neighbors[j];int lo=0,hi=n;while(lo<hi){int m=lo+(hi-lo)/2;if(xs[m]<b.x)lo=m+1;else hi=m;}int ix=lo;
   lo=0;hi=n;while(lo<hi){int m=lo+(hi-lo)/2;if(ys[m]<b.y)lo=m+1;else hi=m;}int iy=lo;
   // Native Vec components are float: preserve its float*int boundaries.
   precise float leftX=b.x*float(ix),rightX=b.x*float(n-ix),leftY=b.y*float(iy),rightY=b.y*float(n-iy);
   precise double cost=double(leftX)-sx[ix]+sx[n]-sx[ix]-double(rightX)+double(leftY)-sy[iy]+sy[n]-sy[iy]-double(rightY);
   if(cost<best){best=cost;edited=b;}
  }
#ifdef ISO_METAL_FLOAT32
  }
#endif
 }break;}
 case 51:{int radius=int(controls[1]);vec2 l=readAt(x-radius,y),r=readAt(x+radius,y),t=readAt(x,y-radius),b=readAt(x,y+radius),gradient;if(controls[0]==0.0LF)gradient=vec2((lengthv(r)-lengthv(l))/double(2*radius),(lengthv(b)-lengthv(t))/double(2*radius));else if(controls[0]==1.0LF)gradient=vec2(wrapAngle(angle(r)-angle(l))/double(2*radius),wrapAngle(angle(b)-angle(t))/double(2*radius));else gradient=vec2(lengthv(subv(r,l))/double(2*radius),lengthv(subv(b,t))/double(2*radius));double edge=clamp(lengthv(gradient)/4.0LF,0.0LF,1.0LF);vec2 normal=unitv(gradient);if(controls[2]==1.0LF)normal=vec2(-normal.y,normal.x);edited=addv(a,mulv(normal,controls[3]*edge));break;}
 case 52:{int radius=int(controls[1]);vec2 g=vec2(abs(differential(x+radius,y,radius,true))-abs(differential(x-radius,y,radius,true)),abs(differential(x,y+radius,radius,true))-abs(differential(x,y-radius,radius,true)));vec2 normal=unitv(g);double c=differential(x,y,radius,true),force=max(0.0LF,abs(c)-controls[2])*(c<0.0LF?-1.0LF:1.0LF)*controls[0];edited=addv(a,mulv(vec2(normal.y,-normal.x),force));break;}
 case 53:{int radius=int(controls[2]);vec2 gradient=vec2(differential(x+radius,y,radius,false)-differential(x-radius,y,radius,false),differential(x,y+radius,radius,false)-differential(x,y-radius,radius,false));double d=differential(x,y,radius,false),gain=d<0.0LF?controls[0]:controls[1];edited=addv(a,mulv(unitv(gradient),clamp(d*gain,-controls[3],controls[3])));break;}
 case 54:{int radius=int(controls[0]),x0=max(0,x-radius),y0=max(0,y-radius),x1=min(shape.x,x+radius+1),y1=min(shape.y,y+radius+1);vec2 mean=integralMean(x0,y0,x1,y1);double gate=smoothd(percent(controls[1])-.1LF,percent(controls[1])+.1LF,lengthv(mean));if(controls[2]==1.0LF)gate=1.0LF-gate;edited=mulv(a,gate);break;}
 case 55:{int radius=int(controls[0]);vec2 base=oldMemory(x,y),best=vec2(0);double peak=-1.0LF;for(int j=max(0,y-radius);j<min(shape.y,y+radius+1);++j)for(int k=max(0,x-radius);k<min(shape.x,x+radius+1);++k){vec2 q=oldMemory(k,j);double p=dotv(q,q);if(p>=peak){peak=p;best=q;}}vec2 donor=mulv(best,1.0LF-percent(controls[2]));edited=lengthv(donor)>lengthv(base)?mixv(base,donor,percent(controls[1])):base;state[7*count+i]=edited;break;}
 case 58:{precise double nx=double(x)/controls[0],ny=double(y)/controls[0],t=tick*controls[2]*.1LF;vec2 force=vec2(fbm(nx,ny,t,int(controls[3]),editSeed),fbm(nx+17.31LF,ny-9.17LF,t,int(controls[3]),editSeed+101u));edited=addv(a,mulv(force,controls[1]));break;}
 case 59:{precise double nx=double(x)/controls[0],ny=double(y)/controls[0],t=tick*controls[2]*.1LF,eps=.05LF;double dx=(fbm(nx+eps,ny,t,int(controls[3]),editSeed)-fbm(nx-eps,ny,t,int(controls[3]),editSeed))/(2.0LF*eps),dy=(fbm(nx,ny+eps,t,int(controls[3]),editSeed)-fbm(nx,ny-eps,t,int(controls[3]),editSeed))/(2.0LF*eps);edited=addv(a,mulv(vec2(dy,-dx),controls[1]));break;}
 case 60:{precise double cell=controls[0],t=tick*controls[3]/cell,d1=1e30LF,d2=1e30LF;int cx=int(floor(double(x)/cell)),cy=int(floor(double(y)/cell));vec2 nearest=vec2(0),second=vec2(0);for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){int ix=cx+dx,iy=cy+dy;uint k=key(ix,iy,editSeed);double px=(double(ix)+.5LF+.28LF*native_sin(t+random01(k)*2.0LF*ISO_PI))*cell,py=(double(iy)+.5LF+.28LF*native_sin(t*.83LF+random01(k+1u)*2.0LF*ISO_PI))*cell;vec2 r=vec2(px-double(x),py-double(y));double distance=dotv(r,r);if(distance<d1){d2=d1;second=nearest;d1=distance;nearest=r;}else if(distance<d2){d2=distance;second=r;}}vec2 between=subv(second,nearest);double border=(d2-d1)/(2.0LF*max(1e-6LF,lengthv(between))),mask=1.0LF-smoothd(0.0LF,controls[1],border);edited=addv(a,mulv(unitv(vec2(-between.y,between.x)),controls[2]*mask));break;}
 case 61:{precise double t=tick/max(1.0LF,controls[3]),fraction=fractd(t),interpolation=smoothd(0.0LF,1.0LF,fraction)*percent(controls[4]);uint epoch=native_uint(floor(t));int band=int(double(controls[1]==0.0LF?y:x)/controls[0]);uint k=key(band,int(epoch),editSeed),j=key(band,int(epoch+1u),editSeed);vec2 f0=vec2(random01(k)*2.0LF-1.0LF,random01(k+1u)*2.0LF-1.0LF),f1=vec2(random01(j)*2.0LF-1.0LF,random01(j+1u)*2.0LF-1.0LF);edited=addv(a,mulv(mixv(f0,f1,interpolation),controls[2]));break;}
 case 62:{vec2 direction=polar(1.0LF,deg(controls[2])),r=centered(x,y,0.0LF,0.0LF);bool radial=controls[4]==1.0LF;double coordinate=radial?lengthv(r):dotv(r,direction);vec2 force=radial?unitv(r):vec2(-direction.y,direction.x);precise double phaseAngle=2.0LF*ISO_PI*(coordinate-tick*controls[1])/controls[0];edited=addv(a,mulv(force,controls[3]*native_sin(phaseAngle)));break;}
 case 63:{vec2 r=centered(x,y,0.0LF,0.0LF),force=vec2(0);int n=int(controls[0]);for(int k=0;k<n;++k){double frequency=waveFrequency[k];vec2 d=waveDirection[k];precise double theta2=2.0LF*ISO_PI*dotv(r,d)*frequency/24.0LF-tick*.12LF*frequency+double(k)*.7LF;force=addv(force,mulv(vec2(-d.y,d.x),native_sin(theta2)));}edited=addv(a,mulv(force,controls[3]/sqrt(double(n))));break;}
 case 71:{int spacing=int(controls[1]),order=int(controls[2]),pos=order==1?y:order==2&&(y&1)!=0?shape.x-1-x:x,start=pos/spacing*spacing;vec2 accumulated=vec2(0);for(int k=start;k<=pos;++k){vec2 donor=order==1?readAt(x,k):readAt(order==2&&(y&1)!=0?shape.x-1-k:k,y);accumulated=bounded(mulv(addv(donor,accumulated),controls[0]));}edited=addv(a,accumulated);break;}
 case 75:edited=vec2(double(a.x)*(1.0LF+controls[1]*native_sin(double(a.y)*controls[2])),double(a.y)*(1.0LF+controls[0]*native_sin(double(a.x)*controls[2])));break;
 case 76:{int qx=native_int(floor(double(a.x)/controls[0])),qy=native_int(floor(double(a.y)/controls[0]));uint k=key(qx,qy,editSeed^uint(controls[2])*7919u);edited=polar(controls[1]*sqrt(random01(k+1u)),random01(k)*2.0LF*ISO_PI);break;}
 case 77:{if(controls[0]==0.0LF){precise double radius=double(a.x)*controls[2],theta=double(a.y)*controls[1]*ISO_PI/32.0LF;edited=polar(radius,theta);}else if(controls[0]==1.0LF)edited=vec2(angle(a)*32.0LF/ISO_PI*controls[1],lengthv(a)*controls[2]);else{precise double radius=double(a.y)*controls[2],theta=double(a.x)*controls[1]*ISO_PI/32.0LF;edited=polar(radius,theta);}break;}
 case 84:{double step=deg(controls[0]),signv=int(controls[1])!=0?-1.0LF:1.0LF,desired=double(rounded(angle(a)/step))*step,heading=resetState!=0?desired:scalars[i],delta=wrapAngle(desired-heading);heading+=delta*signv>=0.0LF?delta:delta*pct(controls[2]);heading=wrapAngle(heading);scalars[i]=heading;edited=polar(lengthv(a),heading);break;}
 case 110:{vec2 center=oldMemory(x,y),avg=mulv(addv(addv(addv(oldMemory(x-1,y),oldMemory(x+1,y)),oldMemory(x,y-1)),oldMemory(x,y+1)),.25LF);edited=mixv(center,avg,pct(controls[0])*.5LF);state[7*count+i]=edited;break;}

 case 2:{precise double xx=double(a.x)*constants.x-double(a.y)*constants.y;precise double yy=double(a.x)*constants.y+double(a.y)*constants.x;edited=vec2(xx,yy);break;}
 case 43:{double sx=constants.x+(double(x)-constants.x)/controls[2],sy=constants.y+(double(y)-constants.y)/controls[2];double scale=controls[3]==0?double(1):controls[3]==1?controls[2]:double(1)/controls[2];edited=mulv(sampleAt(sx,sy),scale);break;}

 case 26:{int tile=max(1,int(controls[0]));int parity=int(floor((double(x)+controls[2])/double(tile))+floor((double(y)+controls[2])/double(tile)))&1;if(parity!=0)edited=controls[1]==0?mulv(a,-1):controls[1]==1?vec2(-a.x,a.y):controls[1]==2?vec2(a.x,-a.y):vec2(-a.y,a.x);break;}
 case 30:{int tile=int(controls[0]),tx=x/tile,ty=y/tile;vec2 r=vec2(double(x-tx*tile)-double(tile-1)*.5LF,double(y-ty*tile)-double(tile-1)*.5LF);double distance=double(max(abs(r.x),abs(r.y)))/(double(tile)*.5LF),fade=pct(controls[3]),f=fade>0?double(1)-smoothd(double(1)-fade,double(1),distance):double(1);double signv=controls[2]==0?(((tx+ty)%2)!=0?double(-1):double(1)):controls[2]==1?double(1):double(-1);edited=addv(a,mulv(vec2(-r.y,r.x),controls[1]*signv*f/double(max(1,tile))));break;}
 case 36:{double sx=double(x)-clockValues.x,sy=double(y)-clockValues.y;bool wrap=controls[2]==0;if(controls[2]==2){if(shape.x<=1)sx=0;else{double period=double(2*(shape.x-1));sx=sx-trunc(sx/period)*period;if(sx<0)sx+=period;if(sx>double(shape.x-1))sx=period-sx;}if(shape.y<=1)sy=0;else{double period=double(2*(shape.y-1));sy=sy-trunc(sy/period)*period;if(sy<0)sy+=period;if(sy>double(shape.y-1))sy=period-sy;}}edited=controls[3]==0?readInput(int(floor(sx+.5LF)),int(floor(sy+.5LF)),wrap):sampleInput(sx,sy,wrap);break;}
 case 39:{vec2 heading=sampleInput(double(x)+controls[0]*.01LF*double(shape.x),double(y),true),magnitude=sampleInput(double(x),double(y)+controls[1]*.01LF*double(shape.y),true);edited=mulv(unitv(heading),lengthv(magnitude));break;}
 case 42:{int tile=int(controls[0]),parity=controls[1]==0?((x/tile+y/tile)&1):controls[1]==1?((y/tile)&1):((x/tile)&1);double signv=parity!=0?double(1):double(-1);edited=sampleInput(double(x)+signv*controls[2]*.01LF*double(shape.x),double(y)-signv*controls[2]*.01LF*double(shape.y),true);break;}
 case 45:{uint mask=(1u<<int(controls[0]))-1u;int tile=int(controls[2]),tx=x/tile,ty=y/tile;uint k=key(tx,ty,editSeed);if(random01(k)<pct(controls[1])){int tw=min(tile,shape.x-tx*tile),th=min(tile,shape.y-ty*tile);uint mx=hash32(k+1u)&mask,my=hash32(k+2u)&mask;int dx=int((uint(x-tx*tile)^mx)%uint(tw)),dy=int((uint(y-ty*tile)^my)%uint(th));edited=readAt(tx*tile+dx,ty*tile+dy);}break;}
 case 48:{vec2 accum=vec2(0);double weights=0,scale=1,weight=1,decay=.05LF+.95LF*pct(controls[2]);for(int k=0;k<int(controls[0]);++k){accum=addv(accum,mulv(sampleInput(fractd((double(x)+.5LF)*scale/double(shape.x))*double(shape.x)-.5LF,fractd((double(y)+.5LF)*scale/double(shape.y))*double(shape.y)-.5LF,true),weight));weights+=weight;scale*=controls[1];weight*=decay;}edited=mulv(accum,double(1)/weights);break;}
 case 49:{int radius=int(controls[0]);vec2 mean=integralMean(max(0,x-radius),max(0,y-radius),min(shape.x,x+radius+1),min(shape.y,y+radius+1)),streak=vec2(0);int n=0;for(int k=-radius;k<=radius;++k){precise float sx=float(x)+float(constants.x)*float(k),sy=float(y)+float(constants.y)*float(k);streak=addv(streak,sampleAt(double(sx),double(sy)));++n;}edited=mixv(mean,mulv(streak,double(1)/double(n)),pct(controls[2]));break;}
 case 56:{int radius=int(controls[0]);double smallest=1e30LF;for(int j=max(0,y-radius);j<min(shape.y,y+radius+1);++j)for(int k=max(0,x-radius);k<min(shape.x,x+radius+1);++k)smallest=min(smallest,lengthv(readAt(k,j)));double gate=controls[2]>0?smoothd(controls[1]-controls[2],controls[1]+controls[2],smallest):(smallest>=controls[1]?double(1):double(0));edited=mulv(a,gate);break;}
 case 57:{vec2 mean=boxInput(x,y,int(controls[0]));edited=addv(mulv(subv(a,mean),controls[1]),mulv(mean,controls[2]*.01LF));break;}
 case 65:{uint mask=(uint(controls[1])<<int(controls[0]))&255u;edited=vec2(signedByte(bits(a.x)^mask),signedByte(bits(a.y)^mask));break;}
 case 66:{int width=int(controls[1]);uint mask=(1u<<width)-1u;for(int axis=0;axis<2;++axis){uint originalBits=bits(a[axis]),low=originalBits&mask,result=0u;if(controls[0]==0){for(int k=0;k<width;++k)result|=((low>>k)&1u)<<(width-1-k);}else if(controls[0]==1)result=((low<<1)|(low>>(width-1)))&mask;else if(controls[0]==2)result=((low>>1)|(low<<(width-1)))&mask;else{result=low;for(int k=0;k+1<width;k+=2){uint pair=(low>>k)&3u;result=(result&~(3u<<k))|(((pair>>1)|((pair&1u)<<1))<<k);}}edited[axis]=float(signedByte((originalBits&~mask)|result));}break;}
 case 67:{uint mask=1u<<int(controls[2]);int cell=int(controls[1]);uint k=key(x/cell,y/cell,editSeed);if(random01(k)<pct(controls[0])){uint ax=bits(a.x),ay=bits(a.y);ax=random01(k+1u)<.5LF?ax|mask:ax&~mask;ay=random01(k+2u)<.5LF?ay|mask:ay&~mask;edited=vec2(signedByte(ax),signedByte(ay));}break;}
 case 68:{double cx=floor(double(a.x)/controls[0])*controls[0]*controls[1],cy=floor(double(a.y)/controls[0])*controls[0]*controls[1];edited=vec2(double(a.x)+cy,double(a.y)+cx);break;}
 case 69:{for(int axis=0;axis<2;++axis)if(!(axis==0&&controls[2]==2)&&!(axis==1&&controls[2]==1))edited[axis]=float((fractd((double(a[axis])+controls[1])/controls[0]+.5LF)-.5LF)*controls[0]);break;}
 case 70:{int cell=int(controls[1]);uint k=key(x/cell,y/cell,editSeed^uint(schedule.x)*7919u);if(random01(k)<pct(controls[0])){uint axes=1u+hash32(k+1u)%3u;edited=vec2((axes&1u)!=0?-a.x:a.x,(axes&2u)!=0?-a.y:a.y);}break;}
 case 72:{vec2 prior=resetState!=0?a:state[i];uint mask=uint(controls[1]);if(schedule.x==0&&random01(uint(i)^activeIndex*977u^editSeed)<pct(controls[0]))edited=vec2(signedByte((bits(a.x)&~mask)|(bits(prior.x)&mask)),signedByte((bits(a.y)&~mask)|(bits(prior.y)&mask)));state[i]=applyEffect!=0?edited:a;break;}
 case 73:{int width=int(controls[1]);uint mask=(1u<<width)-1u;for(int axis=0;axis<2;++axis){uint originalBits=bits(a[axis]),q=originalBits&mask;if(controls[0]==0)q^=q>>1;else{uint decoded=q;for(uint shift=1u;shift<uint(width);shift<<=1)decoded^=decoded>>shift;q=decoded;}edited[axis]=float(double(signedByte((originalBits&~mask)|(q&mask)))*controls[2]);}break;}
 case 74:{int low=int(min(controls[1],controls[2])),high=int(max(controls[1],controls[2]));uint selected=((1u<<(high+1))-1u)&~((1u<<low)-1u),mask=controls[0]==0?(255u^selected):selected;edited=vec2(signedByte(bits(a.x)&mask),signedByte(bits(a.y)&mask));break;}
 case 79:{vec2 prev=resetState!=0?a:state[i],env=resetState!=0?vec2(0):state[count+i];env=bounded(addv(mulv(env,pct(controls[2])),mulv(subv(a,prev),controls[1])));edited=addv(a,mulv(env,controls[0]));state[count+i]=env;state[i]=a;break;}
 case 80:{vec2 previous=resetState!=0?a:state[i],accel=resetState!=0?vec2(0):state[count+i],burst=resetState!=0?vec2(0):state[2*count+i];double hold=resetState!=0?double(0):scalars[i];vec2 acceleration=subv(a,previous),jerk=subv(acceleration,accel);if(lengthv(jerk)>controls[0]){burst=jerk;hold=controls[1];}if(hold>0){edited=addv(a,mulv(burst,controls[2]));--hold;}state[i]=a;state[count+i]=acceleration;state[2*count+i]=burst;scalars[i]=hold;break;}
 case 81:{vec2 best=a;double peak=lengthv(best),decay=1;for(int age=1;age<int(controls[0])&&age<historyCount;++age){decay*=pct(controls[1]);vec2 q=mulv(historyAt(age,i),decay);double len=lengthv(q);if(len>peak){peak=len;best=q;}}edited=int(controls[2])!=0?mulv(unitv(a),peak):best;break;}
 case 85:{double on=resetState!=0?double(0):scalars[i];vec2 held=resetState!=0?a:state[i];double speed=lengthv(a),off=min(controls[0],controls[1]);if(speed>=controls[0])on=1;else if(speed<=off)on=0;if(on!=0){edited=mulv(a,controls[2]);held=edited;}else if(int(controls[3])==1)edited=vec2(0);else if(int(controls[3])==2)edited=held;scalars[i]=on;state[i]=held;break;}
 case 87:{vec2 held=resetState!=0||schedule.y!=0||triggered!=0?a:state[i];state[i]=held;int op=schedule.z;edited=op==1?held:op==2?mulv(a,-1):op==3?mulv(a,2):op==4?vec2(0):a;break;}
 case 88:{vec2 q=vec2(0);double gain=1,total=0;for(int t=1;t<=int(controls[1]);++t){q=addv(q,mulv(historyAt(min(31,int(controls[0])*t),i),gain));total+=gain;gain*=pct(controls[2]);}edited=mulv(q,double(1)/max(1e-8LF,total));break;}
 case 89:edited=mulv(historyAt(int(controls[0]),i),int(controls[1])!=0?double(-1):double(1));break;
 case 90:edited=vec2(historyAt(int(controls[0]),i).x,historyAt(int(controls[1]),i).y);break;
 case 91:edited=temporal(i,clockValues.x);break;
 case 93:{vec2 held=resetState!=0?a:state[i];int size=max(1,int(controls[0])),hold=max(1,int(controls[1]));uint k=uint(x/size)+uint(y/size)*65537u;int offset=int(random01(k^editSeed)*double(hold)*pct(controls[2]));if(resetState!=0||(schedule.x+offset)%hold==0)held=a;state[i]=held;edited=held;break;}
 case 94:{double age=int(controls[1])==0?double(x)/double(max(1,shape.x-1)):int(controls[1])==1?double(y)/double(max(1,shape.y-1)):.5LF*(double(x)/double(max(1,shape.x-1))+double(y)/double(max(1,shape.y-1)));edited=temporal(i,controls[0]*fractd(age+pct(controls[2])));break;}
 case 96:{int size=max(1,int(controls[0]));uint k=uint(x/size)+uint(y/size)*65537u+uint(schedule.x)*257u;edited=temporal(i,random01(k^editSeed)*controls[1]);break;}
 case 98:edited=mulv(unitv(historyAt(int(controls[0]),i)),lengthv(historyAt(int(controls[1]),i)));break;
 case 99:{double scale=max(.25LF,controls[2]),feedback=min(.98LF,pct(controls[3]));vec2 q=mulv(rotv(vec2(double(x)-double(shape.x-1)*.5LF,double(y)-double(shape.y-1)*.5LF),constants.x,-constants.y),double(1)/scale);vec2 donor=sampleHistory(max(0,int(controls[0])-1),double(q.x)+double(shape.x-1)*.5LF,double(q.y)+double(shape.y-1)*.5LF);edited=bounded(addv(a,mulv(rotv(donor,constants.x,constants.y),feedback*scale)));state[7*count+i]=applyEffect!=0?edited:a;break;}
 case 103:{double speed=resetState!=0?lengthv(a):scalars[i],hold=resetState!=0?double(0):scalars[count+i],cool=resetState!=0?double(0):scalars[2*count+i],current=lengthv(a),onset=(current-speed)*controls[0];if(cool<=0&&hold<=0&&onset>1){hold=controls[1];cool=controls[1]+controls[2];}if(hold>0){edited=mulv(a,controls[3]);--hold;}cool=max(double(0),cool-double(1));scalars[i]=current;scalars[count+i]=hold;scalars[2*count+i]=cool;break;}
 case 104:{double energy=resetState!=0?double(0):scalars[i];energy=max(energy*pct(controls[1]),clamp(lengthv(a)*controls[0]/double(16),double(0),double(1)));edited=mulv(a,double(1)+controls[2]*energy);scalars[i]=energy;break;}
 case 111:{vec2 previous=sampleMemory(double(x)-double(a.x)*controls[0]/double(16),double(y)-double(a.y)*controls[0]/double(16));edited=bounded(mixv(mulv(previous,pct(controls[1])),a,pct(controls[2])));state[7*count+i]=edited;break;}

 case 78:{vec2 pos=resetState!=0?a:state[i],velocity=resetState!=0?vec2(0):state[count+i];double k=clamp(controls[0]*.01LF,double(0),double(1))*.45LF,d=double(1)-clamp(controls[1]*.01LF,double(0),double(1));velocity=bounded(mulv(addv(velocity,mulv(subv(a,pos),k)),d));pos=bounded(addv(pos,velocity));state[i]=pos;state[count+i]=velocity;edited=pos;break;}
 }
 edited=bounded(edited);ivec4 result=original;result.xy=ivec2(rounded(double(edited.x)),rounded(double(edited.y)));outgoing[i*4]=result;
 for(int p=1;p<4;++p)outgoing[i*4+p]=incoming[i*4+p];
}
)GLSL"

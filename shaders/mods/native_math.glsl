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

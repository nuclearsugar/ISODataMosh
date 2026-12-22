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

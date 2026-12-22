#include "NativeScriptInternal.hpp"
#include <array>
#include <limits>
#include <numeric>
#include <utility>

namespace iso::scripts {
namespace {
inline double radians(double d) { return d*pi/180.0; }
inline double percent(double p) { return p*.01; }
inline double smooth(double a,double b,double x) {
    if(b<=a) return x>=b?1.0:0.0;
    double t=clamp((x-a)/(b-a),0,1);return t*t*(3-2*t);
}
inline double finite(double v) { return std::isfinite(v)?clamp(v,-2048,2048):0; }
inline Vec boundedVector(Vec v) { return {float(finite(v.x)),float(finite(v.y))}; }
inline Vec centered(int x,int y,int w,int h,double cx,double cy) {
    return {float(x-(w-1)*(.5+cx*.005)),float(y-(h-1)*(.5+cy*.005))};
}
inline double mirrored(double x,int n) {
    if(n<=1)return 0;
    double t=std::fmod(x,2.0*(n-1));if(t<0)t+=2.0*(n-1);return t>n-1?2.0*(n-1)-t:t;
}
inline int i8(int v) { unsigned u=unsigned(v)&255u;return u>=128?int(u)-256:int(u); }
inline unsigned bits(float v) { return unsigned(int(clamp(std::round(v),-2048,2048)))&255u; }
inline uint32_t key(int x,int y,uint32_t seed=1) { return uint32_t(x)*0x9e3779b9u ^ uint32_t(y)*0x85ebca6bu ^ seed; }
inline double noise3(double x,double y,double z,uint32_t seed) {
    int ix=int(std::floor(x)),iy=int(std::floor(y)),iz=int(std::floor(z));
    double fx=fract(x),fy=fract(y),fz=fract(z);
    fx=fx*fx*(3-2*fx);fy=fy*fy*(3-2*fy);fz=fz*fz*(3-2*fz);
    double a[2];for(int k=0;k<2;k++) {
        double q[2];for(int j=0;j<2;j++) {
            double u=random01(key(ix,iy+j,seed^uint32_t(iz+k)*0x27d4eb2du));
            double v=random01(key(ix+1,iy+j,seed^uint32_t(iz+k)*0x27d4eb2du));q[j]=u+(v-u)*fx;
        }a[k]=q[0]+(q[1]-q[0])*fy;
    }return (a[0]+(a[1]-a[0])*fz)*2-1;
}
inline double fbm(double x,double y,double z,int oct,uint32_t seed) {
    double a=1,sum=0,total=0;for(int k=0;k<oct;k++){sum+=a*noise3(x,y,z,seed+uint32_t(k)*193u);total+=a;x*=2;y*=2;z*=1.8;a*=.5;}return sum/total;
}
// Integral images make large neighborhood radii linear in the field size.
struct Integral {
    int w,h;std::vector<double> x,y,power;
    Integral(const Field& f,int W,int H,bool p=false):w(W),h(H),x(size_t(W+1)*(H+1)),y(x.size()),power(p?x.size():0) {
        for(int j=0;j<h;j++){double sx=0,sy=0,sp=0;for(int i=0;i<w;i++){
            Vec v=f[index(i,j,w)];sx+=v.x;sy+=v.y;sp+=dot(v,v);size_t q=size_t(j+1)*(w+1)+i+1;
            x[q]=x[q-(w+1)]+sx;y[q]=y[q-(w+1)]+sy;if(p)power[q]=power[q-(w+1)]+sp;
        }}
    }
    double sum(const std::vector<double>& a,int x0,int y0,int x1,int y1) const {
        return a[size_t(y1)*(w+1)+x1]-a[size_t(y0)*(w+1)+x1]-a[size_t(y1)*(w+1)+x0]+a[size_t(y0)*(w+1)+x0];
    }
    Vec rectangle(int x0,int y0,int x1,int y1) const {
        double n=double(x1-x0)*(y1-y0);return {float(sum(x,x0,y0,x1,y1)/n),float(sum(y,x0,y0,x1,y1)/n)};
    }
    Vec mean(int ix,int iy,int r)const{return rectangle(std::max(0,ix-r),std::max(0,iy-r),std::min(w,ix+r+1),std::min(h,iy+r+1));}
    double variance(int x0,int y0,int x1,int y1)const{
        Vec a=rectangle(x0,y0,x1,y1);return std::max(0.0,sum(power,x0,y0,x1,y1)/(double(x1-x0)*(y1-y0))-dot(a,a));
    }
};
void box(const Field& f,Field& o,int w,int h,int radius) {
    Integral a(f,w,h);o.resize(f.size());for(int y=0;y<h;y++)for(int x=0;x<w;x++)o[index(x,y,w)]=a.mean(x,y,radius);
}
// Separable sliding extrema retain the actual winning vector and run in O(N).
void magnitudeExtrema(const Field& f,Field& out,int w,int h,int r,bool maximum) {
    Field tmp(f.size());out.resize(f.size());std::vector<int> q(std::max(w,h));
    auto better=[&](Vec a,Vec b){return maximum?dot(a,a)>=dot(b,b):dot(a,a)<=dot(b,b);};
    for(int y=0;y<h;y++){
        int head=0,tail=0,next=0;for(int x=0;x<w;x++){
            while(next<std::min(w,x+r+1)){while(tail>head&&better(f[index(next,y,w)],f[index(q[tail-1],y,w)]))--tail;q[tail++]=next++;}
            while(head<tail&&q[head]<x-r)++head;
            tmp[index(x,y,w)]=f[index(q[head],y,w)];
        }
    }
    for(int x=0;x<w;x++){
        int head=0,tail=0,next=0;for(int y=0;y<h;y++){
            while(next<std::min(h,y+r+1)){while(tail>head&&better(tmp[index(x,next,w)],tmp[index(x,q[tail-1],w)]))--tail;q[tail++]=next++;}
            while(head<tail&&q[head]<y-r)++head;
            out[index(x,y,w)]=tmp[index(x,q[head],w)];
        }
    }
}
void adaptiveTile(const Integral& sums,Field& out,int x0,int y0,int x1,int y1,int minimum,double threshold) {
    if((x1-x0>minimum||y1-y0>minimum)&&sums.variance(x0,y0,x1,y1)>threshold) {
        int xm=x0+(x1-x0)/2,ym=y0+(y1-y0)/2;
        if(xm>x0&&ym>y0){adaptiveTile(sums,out,x0,y0,xm,ym,minimum,threshold);adaptiveTile(sums,out,xm,y0,x1,ym,minimum,threshold);adaptiveTile(sums,out,x0,ym,xm,y1,minimum,threshold);adaptiveTile(sums,out,xm,ym,x1,y1,minimum,threshold);return;}
        if(xm>x0){adaptiveTile(sums,out,x0,y0,xm,y1,minimum,threshold);adaptiveTile(sums,out,xm,y0,x1,y1,minimum,threshold);return;}
        if(ym>y0){adaptiveTile(sums,out,x0,y0,x1,ym,minimum,threshold);adaptiveTile(sums,out,x0,ym,x1,y1,minimum,threshold);return;}
    }
    Vec v=sums.rectangle(x0,y0,x1,y1);for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){size_t i=index(x,y,sums.w);out[i]=v;}
}
}

bool processA(State& s,const Field& in,const Params& p,Field& out) {
    if(s.idea<1||s.idea>77)return false;
    const auto& v=p.v;const int w=s.width,h=s.height;const size_t n=in.size();
    if(w<=0||h<=0||n!=size_t(w)*h)return false;
    out=in;const double shortSide=std::max(1,std::min(w,h));
    const double tick=double(s.activeFrame);
    auto each=[&](auto fn){for(int y=0;y<h;y++)for(int x=0;x<w;x++){size_t i=index(x,y,w);out[i]=boundedVector(fn(in[i],x,y,i));}};
    switch(s.idea) {
    case 1: {double step=2*pi/std::max(2.0,v[0]),offset=radians(v[1]);each([&](Vec a,int,int,size_t){double t=std::round((angle(a)-offset)/step)*step+offset;return polar(length(a),t);});break;}
    case 2: each([&](Vec a,int,int,size_t){return rotate(a,radians(v[0]));});break;
    case 3: {double width=radians(v[0]),axis=radians(v[1]);each([&](Vec a,int,int,size_t){double q=fract((angle(a)-axis+width)/(2*width));double folded=width*(1-4*std::abs(q-.5));return polar(length(a),axis+folded);});break;}
    case 4: each([&](Vec a,int,int,size_t){return polar(length(a),angle(a)*v[0]+radians(v[1]));});break;
    case 5: each([&](Vec a,int x,int y,size_t){Vec r=unit(centered(x,y,w,h,v[1],v[2]));if(v[0]>=.5)r={-r.y,r.x};return r*dot(a,r);});break;
    case 6: each([&](Vec a,int,int,size_t){double turn=radians(v[0])*std::pow(clamp(length(a)/v[1],0,1),v[2]);return rotate(a,turn);});break;
    case 7: {int bins=int(v[0]);std::array<double,64> hist{};for(Vec a:in){double speed=length(a);if(speed>=v[1])hist[size_t(int(fract(angle(a)/(2*pi))*bins))%bins]+=1;}int best=int(std::max_element(hist.begin(),hist.begin()+bins)-hist.begin());Vec target=polar(1,(best+.5)*2*pi/bins);if(s.vars[2]==0){s.vars[0]=target.x;s.vars[1]=target.y;s.vars[2]=1;}Vec prior{float(s.vars[0]),float(s.vars[1])};if(hist[best]>0)prior=unit(mix(prior,target,1-percent(v[2])));s.vars[0]=prior.x;s.vars[1]=prior.y;each([&](Vec a,int,int,size_t){return length(a)>=v[1]?prior*length(a):a;});break;}
    case 8: each([&](Vec a,int,int,size_t){double difference=std::abs(wrapAngle(angle(a)-radians(v[0])));double gate=1-smooth(radians(v[1])*.45,radians(v[1])*.5,difference);return a*(1+percent(v[2])*gate);});break;
    case 9: each([&](Vec a,int,int,size_t){double speed=length(a),q=clamp(speed/v[1],0,1);if(v[2]==1)q=std::sqrt(q);else if(v[2]==2)q*=q;q=std::round(q*(v[0]-1))/(v[0]-1);if(v[2]==1)q*=q;else if(v[2]==2)q=std::sqrt(q);return unit(a)*(q*v[1]);});break;
    case 11: each([&](Vec a,int,int,size_t){double speed=length(a);if(speed<v[2]||speed<1e-8)return a;return unit(a)*(v[0]*std::pow(1-clamp(speed/v[0],0,1),v[1]));});break;
    case 12: each([&](Vec a,int,int,size_t){return length(a)>=v[1]?unit(a)*v[0]:a;});break;
    case 13: each([&](Vec a,int,int,size_t){double q=fract(length(a)/v[0]+percent(v[2]));double target=v[1]*(1-std::abs(2*q-1));return unit(a)*target;});break;
    case 15: each([&](Vec a,int,int,size_t){double lo=std::min(v[0],v[1]),hi=std::max(v[0],v[1]),speed=length(a),soft=v[2];double gate=soft>0?smooth(lo-soft,lo,speed)*(1-smooth(hi,hi+soft,speed)):(speed>=lo&&speed<=hi?1:0);return a*(1+(percent(v[3])-1)*gate);});break;
    case 16: {constexpr int bins=256;std::array<double,bins> hist{};double mx=0;for(Vec a:in)mx=std::max(mx,length(a));mx=std::max(mx,1.0);for(Vec a:in)hist[std::min(255,int(length(a)*255/mx))]++;auto& old=s.scalar[0];if(old.size()!=bins)old.assign(hist.begin(),hist.end());double sum=0;std::array<double,bins> cdf{};for(int k=0;k<bins;k++){old[k]=old[k]*percent(v[2])+hist[k]*(1-percent(v[2]));sum+=old[k];cdf[k]=sum;}each([&](Vec a,int,int,size_t){int bin=std::min(255,int(length(a)*255/mx));double rank=(cdf[bin]-.5*old[bin])/std::max(sum,1.0);return unit(a)*(v[0]*std::pow(clamp(rank,0,1),v[1]));});break;}
    case 17: each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,v[0],v[1]);double d=length(r),radius=shortSide*percent(v[2]);double f=std::pow(clamp(1-d/radius,0,1),v[4]);Vec tangent=unit({-r.y,r.x});return a+tangent*(v[3]*f);});break;
    case 18: each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,v[0],v[1]);double f=clamp(1-length(r)/(shortSide*percent(v[2])),0,1);Vec u=unit(r);return a+(Vec{-u.y,u.x}*v[4]-u*v[3])*f;});break;
    case 19: {int count=int(v[0]),columns=int(std::ceil(std::sqrt(double(count)))),rows=(count+columns-1)/columns;double spacing=shortSide*percent(v[1]),radius=shortSide*percent(v[2]);each([&](Vec a,int x,int y,size_t){Vec f{};for(int k=0;k<count;k++){int ix=k%columns,iy=k/columns;Vec r{float(x-(w-1)*.5-(ix-(columns-1)*.5)*spacing),float(y-(h-1)*.5-(iy-(rows-1)*.5)*spacing)};double d=length(r);if(d>=radius)continue;double sign=v[3]==0?((ix+iy)%2?-1:1):v[3]==1?1:-1;f=f+unit({-r.y,r.x})*(16*sign*std::pow(1-d/radius,2));}return a+f;});break;}
    case 21: {Vec axis=polar(shortSide*percent(v[0])*.5,radians(v[1]));each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,0,0),positive=r-axis,negative=r+axis;double scale=shortSide*.25;auto force=[&](Vec d){return unit(d)*(v[2]/std::pow(1+length(d)/scale,v[3]));};return a+force(positive)-force(negative);});break;}
    case 22: each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,v[0],v[1]);double radius=shortSide*percent(v[2]),distance=length(r);Vec u=unit(r);double capture=clamp((radius-distance)/std::max(1.0,radius),-1,1);return a+u*(capture*v[3])+Vec{-u.y,u.x}*v[4];});break;
    case 24: each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,v[0],v[1]);double phase=2*pi*length(r)/std::max(.5,shortSide*percent(v[2]))+radians(v[4]);return a+unit(r)*(v[3]*std::sin(phase));});break;
    case 26: each([&](Vec a,int x,int y,size_t){int tile=std::max(1,int(v[0]));int parity=int(std::floor((x+v[2])/tile)+std::floor((y+v[2])/tile))&1;if(!parity)return a;Vec edited=v[1]==0?a*-1:v[1]==1?Vec{-a.x,a.y}:v[1]==2?Vec{a.x,-a.y}:Vec{-a.y,a.x};return edited;});break;
    case 27: {Vec direction=polar(1,radians(v[1])),normal{-direction.y,direction.x};each([&](Vec a,int x,int y,size_t){int band=int(std::floor((x*normal.x+y*normal.y)/v[0]));double sign=(band&1)?1-2*percent(v[3]):1;return a+direction*(v[2]*sign);});break;}
    case 30: each([&](Vec a,int x,int y,size_t){int tile=int(v[0]),tx=x/tile,ty=y/tile;Vec r{float(x-tx*tile-(tile-1)*.5),float(y-ty*tile-(tile-1)*.5)};double d=std::max(std::abs(r.x),std::abs(r.y))/(tile*.5),fade=percent(v[3]),f=fade>0?1-smooth(1-fade,1,d):1;double sign=v[2]==0?((tx+ty)%2?-1:1):v[2]==1?1:-1;return a+Vec{-r.y,r.x}*(v[1]*sign*f/std::max(1,tile));});break;
    case 31: {Vec normal=polar(1,radians(v[1])),tangent{-normal.y,normal.x};double extent=std::abs(normal.x)*w+std::abs(normal.y)*h,spacing=extent/(v[0]+1);each([&](Vec a,int x,int y,size_t){double q=dot(centered(x,y,w,h,0,0),normal)/std::max(.5,spacing);double cell=std::floor(q),fraction=q-cell,sign=(int(cell)&1)?-1:1;double width=percent(v[3])*shortSide/std::max(.5,spacing);double transition=width>0?smooth(0,width,std::min(fraction,1-fraction)):1;return a+tangent*(v[2]*sign*transition);});break;}
    case 32: {Integral sums(in,w,h,true);int minimum=int(std::min(v[0],v[1])),maximum=int(std::max(v[0],v[1]));for(int y=0;y<h;y+=maximum)for(int x=0;x<w;x+=maximum)adaptiveTile(sums,out,x,y,std::min(w,x+maximum),std::min(h,y+maximum),minimum,v[2]);break;}
    case 36: {double ox=s.vars[0],oy=s.vars[1];each([&](Vec a,int x,int y,size_t){double sx=x-ox,sy=y-oy;bool wrap=v[2]==0;if(v[2]==2){sx=mirrored(sx,w);sy=mirrored(sy,h);}Vec donor=v[3]==0?at(in,w,h,int(std::floor(sx+.5)),int(std::floor(sy+.5)),wrap):sample(in,w,h,sx,sy,wrap);return donor;});if(p.active){s.vars[0]=std::remainder(ox+v[0],std::max(2,2*w));s.vars[1]=std::remainder(oy+v[1],std::max(2,2*h));}break;}
    case 39: each([&](Vec a,int x,int y,size_t){Vec heading=sample(in,w,h,x+percent(v[0])*w,y,true),magnitude=sample(in,w,h,x,y+percent(v[1])*h,true);return unit(heading)*length(magnitude);});break;
    case 40: {int cell=int(v[0]);Integral sums(in,w,h);auto& previous=s.field[0];if(previous.size()!=n)previous=in;int dx=v[1]==0?-cell:v[1]==1?cell:0,dy=v[1]==2?-cell:v[1]==3?cell:0;each([&](Vec,int x,int y,size_t){int x0=(x/cell)*cell,y0=(y/cell)*cell;Vec current=sums.rectangle(x0,y0,std::min(w,x0+cell),std::min(h,y0+cell));Vec relay=at(previous,w,h,x+dx,y+dy)*percent(v[2]);return length(relay)>length(current)?relay:current;});previous=p.active?out:in;break;}
    case 41: {int region=int(v[0]);std::vector<Vec> sorted;sorted.reserve(size_t(region)*region);auto sortKey=[&](Vec a){return v[1]==0?length(a):v[1]==1?angle(a):v[1]==2?double(a.x):double(a.y);};for(int y0=0;y0<h;y0+=region)for(int x0=0;x0<w;x0+=region){sorted.clear();int x1=std::min(w,x0+region),y1=std::min(h,y0+region);for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++)sorted.push_back(in[index(x,y,w)]);std::stable_sort(sorted.begin(),sorted.end(),[&](Vec a,Vec b){return sortKey(a)<sortKey(b);});size_t k=0;for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){size_t i=index(x,y,w);out[i]=sorted[k++];}}break;}
    case 42: each([&](Vec,int x,int y,size_t){int tile=int(v[0]),parity=v[1]==0?((x/tile+y/tile)&1):v[1]==1?((y/tile)&1):((x/tile)&1);double sign=parity?1:-1;return sample(in,w,h,x+sign*percent(v[2])*w,y-sign*percent(v[2])*h,true);});break;
    case 43: {double cx=(w-1)*(.5+v[0]*.005),cy=(h-1)*(.5+v[1]*.005);each([&](Vec a,int x,int y,size_t){Vec donor=sample(in,w,h,cx+(x-cx)/v[2],cy+(y-cy)/v[2]);double scale=v[3]==0?1:v[3]==1?v[2]:1/v[2];return donor*scale;});break;}
    case 44: {double cx=(w-1)*(.5+v[1]*.005),cy=(h-1)*(.5+v[2]*.005),rotation=radians(v[3]),wedge=2*pi/v[0];each([&](Vec a,int x,int y,size_t){Vec r{float(x-cx),float(y-cy)};double theta=angle(r)-rotation,sector=std::floor(theta/wedge),local=theta-sector*wedge;bool reflect=(int(sector)&1)!=0;double mapped=reflect?wedge-local:local;Vec q=polar(length(r),mapped+rotation);Vec donor=sample(in,w,h,cx+q.x,cy+q.y);Vec localVector=rotate(donor,-rotation);if(reflect){localVector=rotate(localVector,-wedge*.5);localVector.y=-localVector.y;localVector=rotate(localVector,wedge*.5);}donor=rotate(localVector,rotation+sector*wedge);return donor;});break;}
    case 45: {unsigned mask=(1u<<int(v[0]))-1u;int tile=int(v[2]);each([&](Vec a,int x,int y,size_t){int tx=x/tile,ty=y/tile;uint32_t k=key(tx,ty,s.seed);if(random01(k)>=percent(v[1]))return a;int tw=std::min(tile,w-tx*tile),th=std::min(tile,h-ty*tile);unsigned mx=hash(k+1)&mask,my=hash(k+2)&mask;int dx=int((unsigned(x-tx*tile)^mx)%unsigned(tw)),dy=int((unsigned(y-ty*tile)^my)%unsigned(th));return in[index(tx*tile+dx,ty*tile+dy,w)];});break;}
    case 46: each([&](Vec,int x,int y,size_t){Vec r=centered(x,y,w,h,v[0],v[1]);double theta=angle(r),radius=length(r);double sx=fract(theta/(2*pi)*v[3])*w,sy=fract(radius*v[2]/std::max(1.0,shortSide*.5))*h;Vec donor=sample(in,w,h,sx,sy,true);Vec radial=unit(r),tangent{-radial.y,radial.x};return tangent*donor.x+radial*donor.y;});break;
    case 48: each([&](Vec,int x,int y,size_t){Vec accum{};double weights=0,scale=1,weight=1,decay=.05+.95*percent(v[2]);for(int k=0;k<int(v[0]);k++){accum=accum+sample(in,w,h,fract((x+.5)*scale/w)*w-.5,fract((y+.5)*scale/h)*h-.5,true)*weight;weights+=weight;scale*=v[1];weight*=decay;}return accum/weights;});break;
    case 49: {box(in,s.field[0],w,h,int(v[0]));Vec direction=polar(1,radians(v[1]));int radius=int(v[0]);each([&](Vec a,int x,int y,size_t i){Vec streak{};int count=0;for(int k=-radius;k<=radius;k++){streak=streak+sample(in,w,h,x+direction.x*k,y+direction.y*k);count++;}Vec filtered=mix(s.field[0][i],streak/double(count),percent(v[2]));return filtered;});break;}
    case 50: {int radius=int(v[0]);each([&](Vec a,int x,int y,size_t){std::array<Vec,49> neighbors{};std::array<float,49> xs{},ys{};int count=0;for(int dy=-radius;dy<=radius;dy++)for(int dx=-radius;dx<=radius;dx++){Vec b=at(in,w,h,x+dx,y+dy);neighbors[count]=b;xs[count]=b.x;ys[count]=b.y;count++;}std::sort(xs.begin(),xs.begin()+count);std::sort(ys.begin(),ys.begin()+count);Vec median{xs[count/2],ys[count/2]};if(v[1]==0){std::array<double,50> sx{},sy{};for(int k=0;k<count;k++){sx[k+1]=sx[k]+xs[k];sy[k+1]=sy[k]+ys[k];}double best=std::numeric_limits<double>::infinity();for(int k=0;k<count;k++){Vec b=neighbors[k];int ix=int(std::lower_bound(xs.begin(),xs.begin()+count,b.x)-xs.begin()),iy=int(std::lower_bound(ys.begin(),ys.begin()+count,b.y)-ys.begin());double cost=b.x*ix-sx[ix]+sx[count]-sx[ix]-b.x*(count-ix)+b.y*iy-sy[iy]+sy[count]-sy[iy]-b.y*(count-iy);if(cost<best){best=cost;median=b;}}}return median;});break;}
    case 51: {int radius=int(v[1]);each([&](Vec a,int x,int y,size_t){Vec left=at(in,w,h,x-radius,y),right=at(in,w,h,x+radius,y),top=at(in,w,h,x,y-radius),bottom=at(in,w,h,x,y+radius);Vec gradient;if(v[0]==0)gradient={float((length(right)-length(left))/(2*radius)),float((length(bottom)-length(top))/(2*radius))};else if(v[0]==1)gradient={float(wrapAngle(angle(right)-angle(left))/(2*radius)),float(wrapAngle(angle(bottom)-angle(top))/(2*radius))};else gradient={float(length(right-left)/(2*radius)),float(length(bottom-top)/(2*radius))};double edge=clamp(length(gradient)/4,0,1);Vec normal=unit(gradient);if(v[2]==1)normal={-normal.y,normal.x};return a+normal*(v[3]*edge);});break;}
    case 52: {int radius=int(v[1]);auto& curl=s.scalar[0];curl.resize(n);for(int y=0;y<h;y++)for(int x=0;x<w;x++){Vec l=at(in,w,h,x-radius,y),r=at(in,w,h,x+radius,y),t=at(in,w,h,x,y-radius),b=at(in,w,h,x,y+radius);curl[index(x,y,w)]=(r.y-l.y-b.x+t.x)/(2*radius);}each([&](Vec a,int x,int y,size_t i){auto f=[&](int xx,int yy){return std::abs(curl[index(address(xx,w,false),address(yy,h,false),w)]);};Vec g{float(f(x+radius,y)-f(x-radius,y)),float(f(x,y+radius)-f(x,y-radius))};Vec normal=unit(g);double c=curl[i];double force=std::max(0.0,std::abs(c)-v[2])*(c<0?-1:1)*v[0];Vec enhanced=a+Vec{normal.y,-normal.x}*force;return enhanced;});break;}
    case 53: {int radius=int(v[2]);auto& div=s.scalar[0];div.resize(n);for(int y=0;y<h;y++)for(int x=0;x<w;x++){Vec l=at(in,w,h,x-radius,y),r=at(in,w,h,x+radius,y),t=at(in,w,h,x,y-radius),b=at(in,w,h,x,y+radius);div[index(x,y,w)]=(r.x-l.x+b.y-t.y)/(2*radius);}each([&](Vec a,int x,int y,size_t i){auto f=[&](int xx,int yy){return div[index(address(xx,w,false),address(yy,h,false),w)];};Vec gradient{float(f(x+radius,y)-f(x-radius,y)),float(f(x,y+radius)-f(x,y-radius))};double d=div[i],gain=d<0?v[0]:v[1];Vec push=unit(gradient)*clamp(d*gain,-v[3],v[3]);return a+push;});break;}
    case 54: {Field headings(n);for(size_t i=0;i<n;i++)headings[i]=unit(in[i]);box(headings,s.field[0],w,h,int(v[0]));each([&](Vec a,int,int,size_t i){double coherence=length(s.field[0][i]);double gate=smooth(percent(v[1])-.1,percent(v[1])+.1,coherence);if(v[2]==1)gate=1-gate;return a*gate;});break;}
    case 55: {s.field[0]=in;for(int k=0;k<int(v[3]);k++){magnitudeExtrema(s.field[0],s.field[1],w,h,int(v[0]),true);for(size_t i=0;i<n;i++){Vec donor=s.field[1][i]*(1-percent(v[2]));s.field[0][i]=length(donor)>length(s.field[0][i])?mix(s.field[0][i],donor,percent(v[1])):s.field[0][i];}}out=s.field[0];break;}
    case 56: {magnitudeExtrema(in,s.field[0],w,h,int(v[0]),false);each([&](Vec a,int,int,size_t i){double smallest=length(s.field[0][i]);double gate=v[2]>0?smooth(v[1]-v[2],v[1]+v[2],smallest):(smallest>=v[1]?1:0);return a*gate;});break;}
    case 57: {box(in,s.field[0],w,h,int(v[0]));each([&](Vec a,int,int,size_t i){return (a-s.field[0][i])*v[1]+s.field[0][i]*percent(v[2]);});break;}
    case 58: each([&](Vec a,int x,int y,size_t){double nx=x/v[0],ny=y/v[0],t=tick*v[2]*.1;Vec force{float(fbm(nx,ny,t,int(v[3]),s.seed)),float(fbm(nx+17.31,ny-9.17,t,int(v[3]),s.seed+101))};return a+force*v[1];});break;
    case 59: each([&](Vec a,int x,int y,size_t){double nx=x/v[0],ny=y/v[0],t=tick*v[2]*.1,eps=.05;auto potential=[&](double xx,double yy){return fbm(xx,yy,t,int(v[3]),s.seed);};double dx=(potential(nx+eps,ny)-potential(nx-eps,ny))/(2*eps),dy=(potential(nx,ny+eps)-potential(nx,ny-eps))/(2*eps);return a+Vec{float(dy),float(-dx)}*v[1];});break;
    case 60: {double cell=v[0],t=tick*v[3]/cell;each([&](Vec a,int x,int y,size_t){int cx=int(std::floor(x/cell)),cy=int(std::floor(y/cell));double d1=1e30,d2=1e30;Vec nearest{},second{};for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){int ix=cx+dx,iy=cy+dy;uint32_t k=key(ix,iy,s.seed);double px=(ix+.5+.28*std::sin(t+random01(k)*2*pi))*cell,py=(iy+.5+.28*std::sin(t*.83+random01(k+1)*2*pi))*cell;Vec r{float(px-x),float(py-y)};double distance=dot(r,r);if(distance<d1){d2=d1;second=nearest;d1=distance;nearest=r;}else if(distance<d2){d2=distance;second=r;}}Vec between=second-nearest;double border=(d2-d1)/(2*std::max(1e-6,length(between)));double mask=1-smooth(0,v[1],border);Vec tangent=unit({-between.y,between.x});return a+tangent*(v[2]*mask);});break;}
    case 61: {double t=tick/std::max(1.0,v[3]),fraction=fract(t);uint32_t epoch=uint32_t(std::floor(t));double interpolation=smooth(0,1,fraction)*percent(v[4]);each([&](Vec a,int x,int y,size_t){int band=int((v[1]==0?y:x)/v[0]);auto vector=[&](uint32_t e){uint32_t k=key(band,int(e),s.seed);return Vec{float(random01(k)*2-1),float(random01(k+1)*2-1)};};return a+mix(vector(epoch),vector(epoch+1),interpolation)*v[2];});break;}
    case 62: {Vec direction=polar(1,radians(v[2]));each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,0,0);bool radial=v[4]==1;double coordinate=radial?length(r):dot(r,direction);Vec force=radial?unit(r):Vec{-direction.y,direction.x};return a+force*(v[3]*std::sin(2*pi*(coordinate-tick*v[1])/v[0]));});break;}
    case 63: each([&](Vec a,int x,int y,size_t){Vec r=centered(x,y,w,h,0,0),force{};int count=int(v[0]);for(int k=0;k<count;k++){double theta=radians(v[1])*(double(k)/std::max(1,count-1)-.5),frequency=std::pow(v[2],k);Vec d=polar(1,theta);double phase=2*pi*dot(r,d)*frequency/24-tick*.12*frequency+k*.7;force=force+Vec{-d.y,d.x}*std::sin(phase);}return a+force*(v[3]/std::sqrt(double(count)));});break;
    case 65: {unsigned mask=(unsigned(v[1])<<int(v[0]))&255u;each([&](Vec a,int,int,size_t){Vec edited{float(i8(int(bits(a.x)^mask))),float(i8(int(bits(a.y)^mask)))};return edited;});break;}
    case 66: {int width=int(v[1]);unsigned mask=(1u<<width)-1u;auto transform=[&](float value){unsigned original=bits(value),low=original&mask,result=0;if(v[0]==0){for(int k=0;k<width;k++)result|=((low>>k)&1u)<<(width-1-k);}else if(v[0]==1)result=((low<<1)|(low>>(width-1)))&mask;else if(v[0]==2)result=((low>>1)|(low<<(width-1)))&mask;else {result=low;for(int k=0;k+1<width;k+=2){unsigned pair=(low>>k)&3u;result=(result&~(3u<<k))|(((pair>>1)|((pair&1u)<<1))<<k);}}return float(i8(int((original&~mask)|result)));};each([&](Vec a,int,int,size_t){return Vec{transform(a.x),transform(a.y)};});break;}
    case 67: {unsigned mask=1u<<int(v[2]);int cell=int(v[1]);each([&](Vec a,int x,int y,size_t){uint32_t k=key(x/cell,y/cell,s.seed);if(random01(k)>=percent(v[0]))return a;unsigned ax=bits(a.x),ay=bits(a.y);ax=random01(k+1)<.5?ax|mask:ax&~mask;ay=random01(k+2)<.5?ay|mask:ay&~mask;return Vec{float(i8(int(ax))),float(i8(int(ay)))};});break;}
    case 68: each([&](Vec a,int,int,size_t){double cx=std::floor(a.x/v[0])*v[0]*v[1],cy=std::floor(a.y/v[0])*v[0]*v[1];return Vec{float(a.x+cy),float(a.y+cx)};});break;
    case 69: each([&](Vec a,int,int,size_t){auto wrap=[&](double q){return float((fract((q+v[1])/v[0]+.5)-.5)*v[0]);};return Vec{v[2]==2?a.x:wrap(a.x),v[2]==1?a.y:wrap(a.y)};});break;
    case 70: {int cell=int(v[1]);uint32_t epoch=uint32_t(s.activeFrame/uint64_t(std::max(1.0,v[2])));each([&](Vec a,int x,int y,size_t){uint32_t k=key(x/cell,y/cell,s.seed^epoch*7919u);if(random01(k)>=percent(v[0]))return a;unsigned axes=1u+hash(k+1)%3u;return Vec{axes&1u?-a.x:a.x,axes&2u?-a.y:a.y};});break;}
    case 71: {int spacing=int(v[1]);Vec accumulated{};size_t step=0;auto edit=[&](int x,int y){size_t i=index(x,y,w);if(step++%size_t(spacing)==0)accumulated={};Vec error=(in[i]+accumulated)*v[0];accumulated=boundedVector(error);out[i]=boundedVector(in[i]+accumulated);};if(v[2]==1){for(int x=0;x<w;x++){accumulated={};step=0;for(int y=0;y<h;y++)edit(x,y);}}else {for(int y=0;y<h;y++){accumulated={};step=0;if(v[2]==2&&(y&1)){for(int x=w-1;x>=0;x--)edit(x,y);}else for(int x=0;x<w;x++)edit(x,y);}}break;}
    case 72: {auto& prior=s.field[0];if(prior.size()!=n)prior=in;unsigned mask=unsigned(v[1]);bool refresh=p.triggered||s.activeFrame%uint64_t(std::max(1.0,v[2]))==0;each([&](Vec a,int,int,size_t i){if(refresh||random01(uint32_t(i)^uint32_t(s.activeFrame)*977u^s.seed)>=percent(v[0]))return a;unsigned x=(bits(a.x)&~mask)|(bits(prior[i].x)&mask),y=(bits(a.y)&~mask)|(bits(prior[i].y)&mask);return Vec{float(i8(int(x))),float(i8(int(y)))};});prior=p.active?out:in;break;}
    case 73: {int width=int(v[1]);unsigned mask=(1u<<width)-1u;auto transform=[&](float a){unsigned original=bits(a),q=original&mask;if(v[0]==0)q^=q>>1;else {unsigned decoded=q;for(unsigned shift=1;shift<unsigned(width);shift<<=1)decoded^=decoded>>shift;q=decoded;}return float(i8(int((original&~mask)|(q&mask))))*v[2];};each([&](Vec a,int,int,size_t){return Vec{float(transform(a.x)),float(transform(a.y))};});break;}
    case 74: {
        const int low = int(std::min(v[1], v[2]));
        const int high = int(std::max(v[1], v[2]));
        const unsigned selected = ((1u << (high + 1)) - 1u) & ~((1u << low) - 1u);
        const unsigned mask = v[0] == 0 ? (255u ^ selected) : selected;
        each([&](Vec a, int, int, size_t) {
            return Vec{float(i8(int(bits(a.x) & mask))), float(i8(int(bits(a.y) & mask)))};
        });
        break;
    }
    case 75: each([&](Vec a,int,int,size_t){Vec edited{float(a.x*(1+v[1]*std::sin(a.y*v[2]))),float(a.y*(1+v[0]*std::sin(a.x*v[2])))};return edited;});break;
    case 76: each([&](Vec a,int,int,size_t){int qx=int(std::floor(a.x/v[0])),qy=int(std::floor(a.y/v[0]));uint32_t k=key(qx,qy,s.seed^uint32_t(v[2])*7919u);Vec edited=polar(v[1]*std::sqrt(random01(k+1)),random01(k)*2*pi);return edited;});break;
    case 77: each([&](Vec a,int,int,size_t){Vec edited;if(v[0]==0)edited=polar(a.x*v[2],a.y*v[1]*pi/32);else if(v[0]==1)edited={float(angle(a)*32/pi*v[1]),float(length(a)*v[2])};else edited=polar(a.y*v[2],a.x*v[1]*pi/32);return edited;});break;
    default:return false;
    }
    for(auto& a:out)a=boundedVector(a);
    return true;
}
}

#include "NativeScriptInternal.hpp"
#include <limits>
#include <numeric>
#include <utility>

namespace iso::scripts {
namespace {
constexpr double eps=1e-8;
void init(Field& f,size_t n,Vec value={}) { if(f.size()!=n) f.assign(n,value); }
void init(std::vector<double>& f,size_t n,double value=0) { if(f.size()!=n) f.assign(n,value); }
double pct(double v) { return clamp(v*0.01,0,1); }
double deg(double v) { return v*pi/180; }
Vec finite(Vec v,double cap=2048) { return {float(std::isfinite(v.x)?clamp(v.x,-cap,cap):0),float(std::isfinite(v.y)?clamp(v.y,-cap,cap):0)}; }
Vec temporal(const State& s,const Field& f,size_t i,double a) {
    a=clamp(a,0,31);unsigned k=unsigned(a);return mix(age(s,k,f)[i],age(s,std::min(31u,k+1),f)[i],a-k);
}
Vec mean(const Field& f) { Vec v{};for(Vec a:f)v=v+a;return f.empty()?v:v/double(f.size()); }
void entropy(const Field& in,std::vector<double>& result,int w,int h,int r) {
    const size_t stride=size_t(w+1),n=in.size();std::vector<double> integral(stride*size_t(h+1)),counts(n);result.assign(n,0);std::vector<int> bins(n,-1);
    for(size_t i=0;i<n;++i)if(length(in[i])>eps)bins[i]=int(std::floor((angle(in[i])+pi)*4/pi))&7;
    auto build=[&](int bin){std::fill(integral.begin(),integral.end(),0);for(int y=0;y<h;++y){double run=0;for(int x=0;x<w;++x){int b=bins[index(x,y,w)];run+=bin<0?b>=0:b==bin;size_t q=size_t(y+1)*stride+x+1;integral[q]=integral[q-stride]+run;}}};
    auto sum=[&](int x,int y){int x0=std::max(0,x-r),x1=std::min(w,x+r+1),y0=std::max(0,y-r),y1=std::min(h,y+r+1);return integral[size_t(y1)*stride+x1]-integral[size_t(y0)*stride+x1]-integral[size_t(y1)*stride+x0]+integral[size_t(y0)*stride+x0];};
    build(-1);for(int y=0;y<h;++y)for(int x=0;x<w;++x)counts[index(x,y,w)]=sum(x,y);
    for(int b=0;b<8;++b){build(b);for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t i=index(x,y,w);if(counts[i]<eps)continue;double p=sum(x,y)/counts[i];if(p>eps)result[i]-=p*std::log(p)/std::log(8.0);}}
}

}

bool processB(State& s,const Field& in,const Params& p,Field& out){
    const int w=s.width,h=s.height;const size_t n=in.size();const auto& v=p.v;const double shortSide=std::min(w,h);if(!n)return true;
    switch(s.idea){
    case 78: {auto& pos=s.field[0];auto& vel=s.field[1];if(pos.size()!=n)pos=in;init(vel,n);double k=pct(v[0])*.45,d=1-pct(v[1]);for(size_t i=0;i<n;++i){vel[i]=finite((vel[i]+(in[i]-pos[i])*k)*d);pos[i]=finite(pos[i]+vel[i]);out[i]=pos[i];}break;}
    case 79: {auto& prev=s.field[0];auto& env=s.field[1];if(prev.size()!=n)prev=in;init(env,n);for(size_t i=0;i<n;++i){env[i]=finite(env[i]*pct(v[2])+(in[i]-prev[i])*v[1]);out[i]=in[i]+env[i]*v[0];}prev=in;break;}
    case 80: {auto& prev=s.field[0];auto& accel=s.field[1];auto& burst=s.field[2];auto& hold=s.scalar[0];if(prev.size()!=n)prev=in;init(accel,n);init(burst,n);init(hold,n);for(size_t i=0;i<n;++i){Vec a=in[i]-prev[i],j=a-accel[i];if(length(j)>v[0]){burst[i]=j;hold[i]=v[1];}if(hold[i]>0){out[i]=in[i]+burst[i]*v[2];--hold[i];}accel[i]=a;}prev=in;break;}
    case 81: {remember(s,in);int window=std::clamp(int(v[0]),1,32);for(size_t i=0;i<n;++i){Vec best=in[i];double peak=length(best),decay=1;for(int a=1;a<window&&a<int(s.history.size());++a){decay*=pct(v[1]);Vec q=age(s,unsigned(a),in)[i]*decay;double l=length(q);if(l>peak){peak=l;best=q;}}out[i]=int(v[2])?unit(in[i])*peak:best;}break;}
    case 84: {auto& headings=s.scalar[0];bool first=headings.size()!=n;init(headings,n);double step=deg(v[0]),sign=int(v[1])?-1:1;for(size_t i=0;i<n;++i){double desired=std::round(angle(in[i])/step)*step;if(first)headings[i]=desired;double delta=wrapAngle(desired-headings[i]);if(delta*sign>=0)headings[i]+=delta;else headings[i]+=delta*pct(v[2]);headings[i]=wrapAngle(headings[i]);out[i]=polar(length(in[i]),headings[i]);}break;}
    case 85: {auto& active=s.scalar[0];auto& held=s.field[0];init(active,n);if(held.size()!=n)held=in;double off=std::min(v[0],v[1]);for(size_t i=0;i<n;++i){double speed=length(in[i]);if(speed>=v[0])active[i]=1;else if(speed<=off)active[i]=0;if(active[i]){out[i]=in[i]*v[2];held[i]=out[i];}else if(int(v[3])==1)out[i]={};else if(int(v[3])==2)out[i]=held[i];}break;}
    case 87: {static const int patterns[4][8]={{0,1,2,3,0,1,2,3},{3,4,0,4,3,4,2,4},{0,1,2,3,3,2,1,0},{0,1,1,2,0,1,1,3}};int step=int((s.activeFrame/std::max(1,int(v[1]))+unsigned(v[2]))%8),op=patterns[std::clamp(int(v[0]),0,3)][step];auto& held=s.field[0];if(held.size()!=n||int(s.vars[0])!=step||p.triggered)held=in;s.vars[0]=step;for(size_t i=0;i<n;++i){Vec q=op==1?held[i]:op==2?in[i]*-1:op==3?in[i]*2:op==4?Vec{}:in[i];out[i]=q;}break;}
    case 88: {remember(s,in);int count=std::clamp(int(v[1]),1,8);for(size_t i=0;i<n;++i){Vec q{};double gain=1,total=0;for(int t=1;t<=count;++t){q=q+age(s,unsigned(std::min(31,int(v[0])*t)),in)[i]*gain;total+=gain;gain*=pct(v[2]);}out[i]=q/std::max(eps,total);}break;}
    case 89: {remember(s,in);const auto& past=age(s,unsigned(v[0]),in);for(size_t i=0;i<n;++i)out[i]=past[i]*(int(v[1])?-1:1);break;}
    case 90: {remember(s,in);const auto& x=age(s,unsigned(v[0]),in);const auto& y=age(s,unsigned(v[1]),in);for(size_t i=0;i<n;++i)out[i]=Vec{x[i].x,y[i].y};break;}
    case 91: {remember(s,in);double phase=s.activeFrame*v[2]*2*pi,a=v[0]+v[1]*(.7*std::sin(phase)+.3*std::sin(phase*1.61803398875));for(size_t i=0;i<n;++i)out[i]=temporal(s,in,i,a);break;}
    case 93: {auto& held=s.field[0];bool first=held.size()!=n;if(first)held=in;int size=std::max(1,int(v[0])),hold=std::max(1,int(v[1]));for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t i=index(x,y,w);unsigned key=unsigned(x/size)+unsigned(y/size)*65537u;int phase=int(random01(key^s.seed)*hold*pct(v[2]));if(first||((s.activeFrame+phase)%unsigned(hold))==0)held[i]=in[i];out[i]=held[i];}break;}
    case 94: {remember(s,in);for(int y=0;y<h;++y)for(int x=0;x<w;++x){double a=int(v[1])==0?double(x)/std::max(1,w-1):int(v[1])==1?double(y)/std::max(1,h-1):.5*(double(x)/std::max(1,w-1)+double(y)/std::max(1,h-1));size_t i=index(x,y,w);out[i]=temporal(s,in,i,v[0]*fract(a+pct(v[2])));}break;}
    case 96: {remember(s,in);int size=std::max(1,int(v[0]));uint32_t epoch=uint32_t(s.activeFrame/unsigned(std::max(1,int(v[2]))));for(int y=0;y<h;++y)for(int x=0;x<w;++x){uint32_t key=uint32_t(x/size)+uint32_t(y/size)*65537u+epoch*257u;size_t i=index(x,y,w);out[i]=temporal(s,in,i,random01(key^s.seed)*v[1]);}break;}
    case 98: {remember(s,in);const auto& direction=age(s,unsigned(v[0]),in);const auto& magnitude=age(s,unsigned(v[1]),in);for(size_t i=0;i<n;++i)out[i]=unit(direction[i])*length(magnitude[i]);break;}
    case 99: {const Field& past=age(s,unsigned(std::max(0,int(v[0])-1)),in);double a=deg(v[1]),scale=std::max(.25,v[2]),feedback=std::min(.98,pct(v[3]));for(int y=0;y<h;++y)for(int x=0;x<w;++x){Vec q=rotate({float(x-(w-1)*.5),float(y-(h-1)*.5)},-a)/scale;Vec donor=sample(past,w,h,q.x+(w-1)*.5,q.y+(h-1)*.5);size_t i=index(x,y,w);out[i]=finite(in[i]+rotate(donor,a)*(feedback*scale));}remember(s,p.active?out:in);break;}
    case 100: {Vec global=mean(in);std::vector<float> xs(n),ys(n);for(size_t i=0;i<n;++i){xs[i]=in[i].x;ys[i]=in[i].y;}std::nth_element(xs.begin(),xs.begin()+n/2,xs.end());std::nth_element(ys.begin(),ys.begin()+n/2,ys.end());global=mix(global,{xs[n/2],ys[n/2]},pct(v[1]));for(size_t i=0;i<n;++i)out[i]=(in[i]-global*pct(v[0]))*v[2];break;}
    case 102: {std::vector<double> ent;entropy(in,ent,w,h,int(v[0]));for(size_t i=0;i<n;++i){double gate=clamp((ent[i]-pct(v[1]))/std::max(.01,1-pct(v[1])),0,1);Vec q=polar(length(in[i])*(1+v[2]*gate),angle(in[i])+(random01(uint32_t(i)^s.seed)*2-1)*pi*gate*v[2]);out[i]=q;}break;}
    case 103: {auto& speed=s.scalar[0];auto& hold=s.scalar[1];auto& cool=s.scalar[2];bool first=speed.size()!=n;init(speed,n);init(hold,n);init(cool,n);for(size_t i=0;i<n;++i){double current=length(in[i]);if(first)speed[i]=current;double onset=(current-speed[i])*v[0];if(cool[i]<=0&&hold[i]<=0&&onset>1){hold[i]=v[1];cool[i]=v[1]+v[2];}if(hold[i]>0){out[i]=in[i]*v[3];--hold[i];}cool[i]=std::max(0.0,cool[i]-1);speed[i]=current;}break;}
    case 104: {auto& energy=s.scalar[0];init(energy,n);for(size_t i=0;i<n;++i){energy[i]=std::max(energy[i]*pct(v[1]),clamp(length(in[i])*v[0]/16,0,1));out[i]=in[i]*(1+v[2]*energy[i]);}break;}
    case 105: {double sx=0,sy=0,total=0;for(int y=0;y<h;++y)for(int x=0;x<w;++x){double q=length(in[index(x,y,w)]);sx+=x*q;sy+=y*q;total+=q;}double cx=total>eps?sx/total:(w-1)*.5,cy=total>eps?sy/total:(h-1)*.5;if(s.frame==0){s.vars[0]=cx;s.vars[1]=cy;}s.vars[0]+=(cx-s.vars[0])*pct(v[0]);s.vars[1]+=(cy-s.vars[1])*pct(v[0]);double radius=std::max(1.0,shortSide*v[1]*.01);for(int y=0;y<h;++y)for(int x=0;x<w;++x){Vec d={float(s.vars[0]-x),float(s.vars[1]-y)};double distance=length(d),fade=std::pow(clamp(1-distance/radius,0,1),2);if(int(v[2])==1)d={-d.y,d.x};else if(int(v[2])==2)d=d*-1;size_t i=index(x,y,w);out[i]=in[i]+unit(d)*(v[3]*fade);}break;}
    case 106: {s.labels.assign(n,-1);std::vector<size_t> queue;queue.reserve(n);int region=0;for(size_t start=0;start<n;++start){if(s.labels[start]>=0)continue;queue.clear();queue.push_back(start);s.labels[start]=region;Vec sum{};for(size_t q=0;q<queue.size();++q){size_t i=queue[q];sum=sum+in[i];int x=int(i%w),y=int(i/w);const int dx[4]={-1,1,0,0},dy[4]={0,0,-1,1};for(int d=0;d<4;++d){int nx=x+dx[d],ny=y+dy[d];if(nx<0||nx>=w||ny<0||ny>=h)continue;size_t j=index(nx,ny,w);if(s.labels[j]<0&&length(in[j]-in[i])<=v[0]){s.labels[j]=region;queue.push_back(j);}}}if(queue.size()>=size_t(v[1])){Vec average=sum/double(queue.size());double a=(random01(uint32_t(start)^s.seed)*2-1)*pi;for(size_t i:queue){switch(int(v[2])){case 0:out[i]=rotate(in[i],a);break;case 1:out[i]=in[i]*((region&1)?-1:1);break;case 2:out[i]=in[i]*(1+std::sin(s.activeFrame*.15+a));break;default:out[i]=average;break;}}}++region;}break;}
    case 107: {Vec global=mean(in);double force=int(v[0])==0?global.x:int(v[0])==1?global.y:length(global);s.vars[0]+=(force*v[2]-s.vars[0])*pct(v[3]);for(int y=0;y<h;++y)for(int x=0;x<w;++x){Vec d={float((x-(w-1)*.5)/std::max(1.0,shortSide*.5)),float((y-(h-1)*.5)/std::max(1.0,shortSide*.5))};if(int(v[1])==0)d={-d.y,d.x};else if(int(v[1])==2)d=d*-1;size_t i=index(x,y,w);out[i]=in[i]+d*s.vars[0];}break;}
    case 108: {auto& palette=s.field[0];int count=std::clamp(int(v[0]),2,16);if(palette.size()!=size_t(count)){palette.resize(count);for(int k=0;k<count;++k)palette[k]=in[std::min(n-1,size_t((k+.5)*n/count))];}std::array<Vec,16>sums{};std::array<unsigned,16>counts{};std::vector<int>assign(n);for(size_t i=0;i<n;++i){int selected=0;double best=std::numeric_limits<double>::infinity();for(int k=0;k<count;++k){double distance=int(v[2])==1?1-dot(unit(in[i]),unit(palette[k])):int(v[2])==2?std::abs(length(in[i])-length(palette[k])):dot(in[i]-palette[k],in[i]-palette[k]);if(distance<best){best=distance;selected=k;}}assign[i]=selected;sums[selected]=sums[selected]+in[i];++counts[selected];}for(int k=0;k<count;++k)if(counts[k])palette[k]=mix(palette[k],sums[k]/counts[k],pct(v[1]));for(size_t i=0;i<n;++i){Vec target=palette[assign[i]];if(int(v[2])==1)target=unit(target)*length(in[i]);else if(int(v[2])==2)target=unit(in[i])*length(target);out[i]=target;}break;}
    case 109: {std::vector<size_t> rank(n);std::iota(rank.begin(),rank.end(),0);bool slow=int(v[1])!=0;std::sort(rank.begin(),rank.end(),[&](size_t a,size_t b){double aa=dot(in[a],in[a]),bb=dot(in[b],in[b]);return aa==bb?a<b:slow?aa<bb:aa>bb;});size_t count=std::min(n,size_t(std::llround(n*pct(v[0]))));for(size_t k=0;k<count;++k){size_t i=rank[k];out[i]=rotate(in[i]*v[2],deg(v[3]));}break;}
    case 110: {auto& memory=s.field[0];if(memory.size()!=n)memory=in;Field next(n);double viscosity=pct(v[0]),feed=pct(v[1]),retain=1-pct(v[2]);for(size_t i=0;i<n;++i)memory[i]=mix(memory[i],in[i],feed)*retain;for(int it=0;it<std::clamp(int(v[3]),1,8);++it){for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t i=index(x,y,w);Vec avg=(at(memory,w,h,x-1,y)+at(memory,w,h,x+1,y)+at(memory,w,h,x,y-1)+at(memory,w,h,x,y+1))*.25;next[i]=mix(memory[i],avg,viscosity*.5);}memory.swap(next);}out=memory;break;}
    case 111: {auto& memory=s.field[0];if(memory.size()!=n)memory=in;Field next(n);for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t i=index(x,y,w);Vec previous=sample(memory,w,h,x-in[i].x*v[0]/16,y-in[i].y*v[0]/16);next[i]=finite(mix(previous*pct(v[1]),in[i],pct(v[2])));}memory.swap(next);out=memory;break;}
    case 125: {
        Vec global=mean(in);auto& phi=s.scalar[0];auto& next=s.scalar[1];auto& div=s.scalar[2];init(phi,n);init(next,n);init(div,n);
        // A zero-normal-gradient Poisson boundary cannot represent uniform
        // expansion. Extract the least-squares affine field first, assigning
        // its symmetric gradient to potential flow and its antisymmetric
        // gradient to rotation. Solve only the remaining local field.
        double xx=0,yy=0,vxx=0,vxy=0,vyx=0,vyy=0;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){double dx=x-(w-1)*.5,dy=y-(h-1)*.5;Vec u=in[index(x,y,w)]-global;xx+=dx*dx;yy+=dy*dy;vxx+=u.x*dx;vxy+=u.x*dy;vyx+=u.y*dx;vyy+=u.y*dy;}
        double axx=xx>eps?vxx/xx:0,axy=yy>eps?vxy/yy:0,ayx=xx>eps?vyx/xx:0,ayy=yy>eps?vyy/yy:0;
        double shear=.5*(axy+ayx),spin=.5*(ayx-axy);Field residual(n);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){double dx=x-(w-1)*.5,dy=y-(h-1)*.5;size_t i=index(x,y,w);Vec affine={float(axx*dx+axy*dy),float(ayx*dx+ayy*dy)};residual[i]=in[i]-global-affine;}
        for(int y=0;y<h;++y)for(int x=0;x<w;++x)div[index(x,y,w)]=.5*(at(residual,w,h,x+1,y).x-at(residual,w,h,x-1,y).x+at(residual,w,h,x,y+1).y-at(residual,w,h,x,y-1).y);
        double avg=std::accumulate(div.begin(),div.end(),0.0)/n;for(double& d:div)d-=avg;
        const int iterations[3]={8,24,64};auto get=[&](const std::vector<double>& f,int x,int y){return f[index(address(x,w,false),address(y,h,false),w)];};
        for(int it=0;it<iterations[std::clamp(int(v[3]),0,2)];++it){for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t i=index(x,y,w);next[i]=.25*(get(phi,x-1,y)+get(phi,x+1,y)+get(phi,x,y-1)+get(phi,x,y+1)-div[i]);}phi.swap(next);}
        double anchor=phi[0];for(double& a:phi)a-=anchor;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            size_t i=index(x,y,w);double dx=x-(w-1)*.5,dy=y-(h-1)*.5;
            Vec localPotential={float(.5*(get(phi,x+1,y)-get(phi,x-1,y))),float(.5*(get(phi,x,y+1)-get(phi,x,y-1)))};
            Vec expansion=Vec{float(axx*dx+shear*dy),float(shear*dx+ayy*dy)}+localPotential;
            Vec rotation=Vec{float(-spin*dy),float(spin*dx)}+residual[i]-localPotential;
            out[i]=rotation*(v[0]*.01)+expansion*(v[1]*.01)+global*(v[2]*.01);
        }
        break;
    }
    default:return false;
    }
    for(Vec& value:out)value=finite(value);
    return true;
}
}

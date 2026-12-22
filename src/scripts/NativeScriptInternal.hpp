#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace iso::scripts {
constexpr double pi = 3.14159265358979323846;
struct Vec { float x=0, y=0; };
inline Vec operator+(Vec a,Vec b) { return {a.x+b.x,a.y+b.y}; }
inline Vec operator-(Vec a,Vec b) { return {a.x-b.x,a.y-b.y}; }
inline Vec operator*(Vec a,double b) { return {float(a.x*b),float(a.y*b)}; }
inline Vec operator/(Vec a,double b) { return a*(1.0/b); }
inline double dot(Vec a,Vec b) { return double(a.x)*b.x+double(a.y)*b.y; }
inline double length(Vec a) { return std::sqrt(dot(a,a)); }
inline Vec unit(Vec a) { double l=length(a); return l>1e-8?a/l:Vec{}; }
inline Vec polar(double r,double a) { return {float(r*std::cos(a)),float(r*std::sin(a))}; }
inline Vec rotate(Vec v,double a) { return {float(v.x*std::cos(a)-v.y*std::sin(a)),float(v.x*std::sin(a)+v.y*std::cos(a))}; }
inline Vec mix(Vec a,Vec b,double t) { return a*(1-t)+b*t; }
inline double clamp(double v,double lo,double hi) { return std::clamp(v,lo,hi); }
inline double fract(double v) { return v-std::floor(v); }
inline double angle(Vec v) { return std::atan2(v.y,v.x); }
inline double wrapAngle(double a) { return std::remainder(a,2*pi); }
inline uint32_t hash(uint32_t v) { v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;v^=v>>16;return v; }
inline double random01(uint32_t v) { return hash(v)*(1.0/4294967296.0); }
using Field=std::vector<Vec>;
struct State {
    int idea=0,width=0,height=0;
    uint64_t frame=0,activeFrame=0;
    uint32_t seed=1;
    std::array<Field,8> field;
    std::array<std::vector<double>,8> scalar;
    std::deque<Field> history;
    std::vector<int> labels;
    std::array<double,32> vars{};
};
struct Params { std::array<double,12> v{}; bool active=true,triggered=false; };
inline size_t index(int x,int y,int w) { return size_t(y)*size_t(w)+size_t(x); }
inline int address(int x,int n,bool wrap) { return wrap?((x%n)+n)%n:std::clamp(x,0,n-1); }
inline Vec at(const Field& f,int w,int h,int x,int y,bool wrap=false) { return f[index(address(x,w,wrap),address(y,h,wrap),w)]; }
inline Vec sample(const Field& f,int w,int h,double x,double y,bool wrap=false) {
    int ix=int(std::floor(x)),iy=int(std::floor(y));double fx=x-ix,fy=y-iy;
    return mix(mix(at(f,w,h,ix,iy,wrap),at(f,w,h,ix+1,iy,wrap),fx),mix(at(f,w,h,ix,iy+1,wrap),at(f,w,h,ix+1,iy+1,wrap),fx),fy);
}
inline const Field& age(const State& s,unsigned frames,const Field& live) {
    return s.history.empty()?live:s.history[s.history.size()-1-std::min<size_t>(frames,s.history.size()-1)];
}
inline void remember(State& s,const Field& f,unsigned limit=32) {
    if(s.history.size()>=limit) { auto oldest=std::move(s.history.front());s.history.pop_front();oldest=f;s.history.push_back(std::move(oldest)); }
    else s.history.push_back(f);
}
bool processA(State& s,const Field& input,const Params& p,Field& output);
bool processB(State& s,const Field& input,const Params& p,Field& output);
}

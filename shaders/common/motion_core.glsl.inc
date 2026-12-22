R"GLSL(#version 430 core
// ISO DataMosh Core/Drift. Arithmetic follows FFEditBridge.c: float history,
// float amount product, double affine additions, then ties-to-even rounding.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer Source { int sourceWords[]; };
layout(std430,binding=1) readonly buffer Metadata { int metadataWords[]; };
layout(std430,binding=2) writeonly buffer Work { ivec4 work[]; };
layout(std430,binding=3) buffer History { vec4 history[]; };
layout(std430,binding=5) readonly buffer Analysis {ivec4 sourceFlags;dvec4 sourceNumbers;int selection[];};
layout(std430,binding=6) buffer Handoff {ivec4 handFlags;dvec4 handNumbers;ivec4 latest[];};
layout(std430,binding=7) readonly buffer HandoffAnchor {ivec4 anchors[];};
uniform int codec, macroblocks, mbWidth, clearHistory, driftFirst, freezeMotion;
uniform ivec2 imageSize;
uniform float amount, historyWeight, density;
uniform int hasAnalysis,handoffEligible;
uniform dvec2 driftPixels, scaleStep, rotation, anchor;
uint blockHash(uint v) { v^=v>>16; v*=0x7feb352du; v^=v>>15; v*=0x846ca68bu; return v^(v>>16); }
bool present(int mb,int part,out ivec2 raw,out int count) {
    if(codec==0) {
        int b=mb*416; count=sourceWords[b+8];
        raw=ivec2(sourceWords[b+24+part*2],sourceWords[b+25+part*2]);
        return sourceWords[b+6]==0 && sourceWords[b+7]==0 && part<count &&
               raw.x!=(-2147483647-1) && raw.y!=(-2147483647-1);
    }
    count=1;
    raw=part==0?ivec2(sourceWords[mb*4],sourceWords[mb*4+1]):ivec2(0);
    return part==0 && metadataWords[mb*4]==0 && metadataWords[mb*4+1]!=0 &&
           raw.x!=(-2147483647-1) && raw.y!=(-2147483647-1);
}
dvec2 addDrift(dvec2 n,int mb,int part,int count) {
    precise dvec2 result=n-double(2)*driftPixels;
    if(any(notEqual(scaleStep,dvec2(0))) || any(notEqual(rotation,dvec2(0)))) {
        int size=count==4?8:16;
        ivec2 left=ivec2(mb%mbWidth,mb/mbWidth)*16;
        if(count==4)left+=ivec2(part&1,part>>1)*8;
        dvec2 center=dvec2(min(left,imageSize)+min(left+ivec2(size),imageSize))*double(.5)-anchor;
        result.x+=double(2)*center.x*scaleStep.x;
        result.y+=double(2)*center.y*scaleStep.y;
        if(any(notEqual(rotation,dvec2(0)))) {
            result.x+=double(2)*(double(1)+scaleStep.x)*(center.x*rotation.x-center.y*rotation.y);
            result.y+=double(2)*(double(1)+scaleStep.y)*(center.x*rotation.y+center.y*rotation.x);
        }
    }
    return result;
}
ivec2 encoded(dvec2 value,ivec2 fallback) {
    if(any(isnan(value)) || any(isinf(value)))return fallback;
    return ivec2(roundEven(clamp(value,dvec2(-4095),dvec2(4095))));
}
ivec2 sourceHandoff(ivec2 raw,int mb,int part,int count) {
    if(hasAnalysis!=0 && sourceFlags.y!=0)raw=ivec2(0);
    if(handoffEligible!=0 && handFlags.x!=0 && handNumbers.z<1.0) {
        dvec2 old=dvec2(0);
        if(handFlags.z!=0) {
            if(count==1)old=dvec2(anchors[mb*4].xy+anchors[mb*4+1].xy+anchors[mb*4+2].xy+anchors[mb*4+3].xy)*.25;
            else old=dvec2(anchors[mb*4+part].xy);
        }
        precise dvec2 delta=dvec2(raw)-old;
        precise dvec2 scaled=handNumbers.z*delta;
        precise dvec2 blended=old+scaled;
        dvec2 integral=trunc(blended),fraction=blended-integral;
        raw=ivec2(integral+dvec2(greaterThanEqual(fraction,dvec2(.5)))-dvec2(lessThanEqual(fraction,dvec2(-.5))));
    }
    return raw;
}
void main() {
    uint id=gl_GlobalInvocationID.x+gl_WorkGroupID.y*gl_NumWorkGroups.x*64u;
    if(id>=uint(macroblocks*4))return;
    int mb=int(id)/4,part=int(id)%4,count;
    ivec2 raw; bool valid=present(mb,part,raw,count);
    if(handoffEligible!=0 && handFlags.x!=0) {
        ivec2 cached=raw;bool cachedValid=valid;int cacheCount=count;
        if(count==1)cachedValid=present(mb,0,cached,cacheCount);
        cached=cachedValid?clamp(sourceHandoff(cached,mb,count==1?0:part,count),ivec2(-32768),ivec2(32767)):ivec2(0);
        latest[id]=ivec4(cached,0,0);
    }
    if(valid)raw=sourceHandoff(raw,mb,part,count);
    if(clearHistory!=0)history[id]=vec4(0);
    ivec2 outputVector=raw;
    if(valid) {
        precise vec2 value=vec2(raw);
        if(history[id].z!=0) {
            if(freezeMotion!=0)value=history[id].xy;
            else {
                precise vec2 held=historyWeight*history[id].xy;
                precise vec2 current=(float(1)-historyWeight)*value;
                value=held+current;
            }
        }
        history[id]=vec4(value,1,0);
        bool selected=density>0 && (density>=1 || double(blockHash(uint(mb)^0x149fe3u))/double(4294967296.0)<double(density));
        if(selected) {
            precise vec2 scaled=value*amount;
            if(driftFirst!=0)outputVector=encoded(addDrift(dvec2(scaled),mb,part,count),raw);
            else {
                outputVector=encoded(dvec2(scaled),raw);
            }
        }
    }
    work[id]=ivec4(outputVector,valid?1:0,count);
}
)GLSL"

R"GLSL(#version 430 core
layout(local_size_x=64) in;
layout(std430,binding=5) readonly buffer Analysis {ivec4 sourceFlags;dvec4 sourceNumbers;int selection[];};
layout(std430,binding=6) buffer Handoff {ivec4 handFlags;dvec4 handNumbers;ivec4 latest[];};
layout(std430,binding=7) writeonly buffer Anchor {ivec4 anchor[];};
uniform int phase,slots,resetState,eligible,hasAnalysis;
uniform double now,seconds;
void main(){
    int i=int(gl_GlobalInvocationID.x);
    if(phase==0){
        if(i!=0)return;
        if(resetState!=0){handFlags=ivec4(0);handNumbers=dvec4(0);}
        handFlags.w=0;handNumbers.z=1.0;
        if(seconds<=0.0){handFlags=ivec4(0);handNumbers.y=0.0;return;}
        handFlags.x=1;
        if(eligible==0){handFlags.y=handFlags.z=0;handNumbers.y=0.0;return;}
        bool cut=hasAnalysis!=0&&sourceFlags.y!=0;
        if(cut){handFlags.z=handFlags.y;handFlags.w=1;handNumbers.x=now;handNumbers.y=seconds;}
        double elapsed=now-handNumbers.x;
        if(elapsed>=handNumbers.y)handNumbers.y=0.0;
        handNumbers.z=handNumbers.y>0.0?max(0.0,elapsed/handNumbers.y):1.0;
        handFlags.y=1;
    }else if(i<slots&&handFlags.w!=0)anchor[i]=latest[i];
}
)GLSL"

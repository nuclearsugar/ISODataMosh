R"GLSL(#version 430 core
// Original forward-feature presence and per-bay gates remain on the GPU.
// CPU uniforms contain only user-control snapshots and reset events.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer Field {ivec4 field[];};
layout(std430,binding=7) buffer Schedule {uint words[];};
uniform int phase,macroblocks,knownForward,inferForward,base,id,isNative,history;
uniform int resetKind,resetBurst,customize,deactivated,held,burstFrames;
uniform uint seed,press,automaticEpoch,gestureEpoch;
uniform double threshold;
shared uint presence[64];
uint advance(uint v){v^=v<<13;v^=v>>17;v^=v<<5;return v;}
void incrementCounter(int low){words[low]++;if(words[low]==0u)words[low+1]++;}
void main(){
 int lane=int(gl_LocalInvocationID.x);
 if(phase==0){uint yes=0u;if(knownForward!=0){if(inferForward==0)yes=1u;else for(int i=lane;i<macroblocks;i+=64)if(field[i*4].z!=0)yes=1u;}presence[lane]=yes;barrier();for(int n=32;n>0;n/=2){if(lane<n)presence[lane]|=presence[lane+n];barrier();}if(lane==0)words[0]=presence[0];return;}
 if(lane!=0)return;
 if(resetKind!=0){uint extra=resetKind==2?0u:words[base+23];for(int i=0;i<64;++i)words[base+i]=0u;words[base+16]=seed;words[base+23]=extra;}
 if(resetBurst!=0)words[base+17]=0u;
 words[base]=0u;words[base+1]=words[0];words[base+2]=0u;words[base+3]=0u;
 words[base+4]=0u;words[base+5]=words[base+18];words[base+6]=automaticEpoch;words[base+7]=gestureEpoch+words[base+23];
 words[base+8]=words[base+24];words[base+9]=words[base+25];words[base+10]=words[base+26];words[base+11]=words[base+27];
 if(id==0||(deactivated!=0&&held==0&&history==0))return;
 if(customize!=0&&words[0]==0u)return;
 bool bypass=false;
 if(customize!=0){uint burst=0u;if(deactivated==0){if(words[base+17]==0u){bool start=true;if(threshold>=100.0LF)start=false;else if(threshold>0.0LF){words[base+16]=advance(words[base+16]);if(double(words[base+16])*(100.0LF/4294967296.0LF)<threshold)start=false;}if(start){words[base+18]=uint(burstFrames);words[base+17]=uint(burstFrames);}}if(words[base+17]>0u){words[base+17]--;burst=words[base+18]-words[base+17];}}words[base+4]=burst;words[base+5]=words[base+18];bypass=burst==0u&&held==0;if(bypass&&words[base+22]!=0u&&id==23)words[base+23]++;words[base+22]=bypass?0u:1u;words[base+7]=gestureEpoch+words[base+23];if(bypass&&history==0&&id!=27)return;}
 bool enabled=(deactivated==0&&!bypass)||held!=0;
 bool triggered=enabled&&(words[base+19]==0u||(held!=0&&(words[base+20]==0u||words[base+21]!=press))||(held==0&&words[base+4]==1u));
 words[base+19]=enabled?1u:0u;words[base+20]=uint(held!=0);words[base+21]=press;
 words[base+2]=enabled?1u:0u;words[base+3]=triggered?1u:0u;
 if(isNative!=0&&words[0]==0u)return;
 words[base]=1u;incrementCounter(base+24);if(enabled)incrementCounter(base+26);
}
)GLSL"

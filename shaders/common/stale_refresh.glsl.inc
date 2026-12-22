R"GLSL(#version 430 core
// Visible decoded-picture stillness and linear source restoration. One 64-lane
// workgroup owns a 16x16 codec block, including both 8x8 chroma blocks. The
// current decoded image is changed in place before it becomes decoder history.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer StaleSource { int staleSource[]; };
layout(std430,binding=1) buffer StalePicture { int stalePicture[]; };
layout(std430,binding=2) readonly buffer StaleControl {
    ivec4 sourceFlags;
    dvec4 sourceNumbers;
    int selection[];
};
layout(std430,binding=3) buffer StaleHistory { float staleHistory[]; };
// Scalar doubles retain their eight-byte array stride under Metal lowering.
layout(std430,binding=4) buffer StaleClock { double staleClock[]; };
layout(std430,binding=5) readonly buffer StaleMetadata { int staleMetadata[]; };
uniform ivec2 imageSize,codedSize;
uniform int resetBaseline,cleanBaseline,metadataStride,metadataIntraOffset;
uniform double staleThreshold,staleDelay,staleFade,deltaSeconds;
shared uvec3 differences[64];
shared double blendWeight;
shared int carryFraction;

int roundedSample(float value) {
    int whole=int(value);
    return whole+(value-float(whole)>=0.5?1:0);
}

int sampleIndex(int item,ivec2 block,out bool visible,out int plane) {
    plane=item<256?0:item<320?1:2;
    int local=plane==0?item:item-256-(plane-1)*64;
    int side=plane==0?16:8,scale=plane==0?1:2;
    ivec2 pos=block*side+ivec2(local%side,local/side);
    visible=all(lessThan(pos,imageSize/scale));
    int pixels=codedSize.x*codedSize.y;
    int base=plane==0?0:pixels+(plane-1)*(pixels/4);
    return base+pos.y*(codedSize.x/scale)+pos.x;
}

void main() {
    int lane=int(gl_LocalInvocationID.x);
    ivec2 block=ivec2(gl_WorkGroupID.xy);
    int mb=block.y*(codedSize.x/16)+block.x;
    uvec3 change=uvec3(0);
    for(int item=lane;item<384;item+=64) {
        bool visible;int plane;
        int index=sampleIndex(item,block,visible,plane);
        if(resetBaseline==0 && visible) {
            int previous=roundedSample(staleHistory[index]);
            change[plane]+=uint(abs(stalePicture[index]-previous));
        }
    }
    differences[lane]=change;
    barrier();
    for(int step=32;step>0;step/=2) {
        if(lane<step)differences[lane]+=differences[lane+step];
        barrier();
    }
    if(lane==0) {
        blendWeight=0.0;carryFraction=0;
        double quiet=0.0,progress=0.0;
        precise double compensation=0.0;
        bool allowed=(selection[mb]&2)!=0;
        bool refreshed=staleMetadata[mb*metadataStride+metadataIntraOffset]!=0;
        double valid=allowed || cleanBaseline!=0?1.0:0.0;
        if(resetBaseline==0 && allowed && !refreshed && staleClock[mb*4+2]!=0.0) {
            ivec2 extent=min(ivec2(16),imageSize-block*16);
            int samples=extent.x*extent.y;
            precise double luma=double(differences[0].x)/(219.0*double(samples));
            precise double chroma=double(differences[0].y+differences[0].z)/(448.0*double(samples/4));
            if(max(luma,chroma)<=staleThreshold) {
                double oldProgress=staleClock[mb*4+1];
                double oldQuiet=staleClock[mb*4];
                precise double adjusted=max(0.0,deltaSeconds)-staleClock[mb*4+3];
                precise double next=oldQuiet+adjusted;
                compensation=(next-oldQuiet)-adjusted;
                quiet=min(staleDelay+staleFade,next);
                if(quiet>=staleDelay+staleFade)compensation=0.0;
                if(staleFade==0.0)progress=quiet+0.00001>=staleDelay?1.0:0.0;
                else {
                    progress=clamp((quiet-staleDelay)/staleFade,0.0,1.0);
                    if(quiet+0.00001>=staleDelay+staleFade)progress=1.0;
                }
                blendWeight=oldProgress>=1.0?1.0:clamp((progress-oldProgress)/(1.0-oldProgress),0.0,1.0);
                carryFraction=progress>0.0?1:0;
            }
        }
        staleClock[mb*4]=quiet;staleClock[mb*4+1]=progress;
        staleClock[mb*4+2]=valid;staleClock[mb*4+3]=compensation;
    }
    barrier();
    for(int item=lane;item<384;item+=64) {
        bool visible;int plane;
        int index=sampleIndex(item,block,visible,plane);
        float exact=float(stalePicture[index]);
        if(carryFraction!=0) {
            precise double fraction=double(staleHistory[index])-double(roundedSample(staleHistory[index]));
            precise double candidate=double(stalePicture[index])+fraction;
            precise double result=candidate+(double(staleSource[index])-candidate)*blendWeight;
            exact=float(clamp(result,0.0,255.0));
        }
        staleHistory[index]=exact;
        // Reconstructed samples (including coded padding) are integers in
        // 0..255. With no fractional carry the float round-trip is exact and
        // the picture already contains this value. History/clocks still advance.
        // blendWeight alone is insufficient: a carried fraction must survive
        // duplicate timestamps and any other zero-increment fade step.
        if(carryFraction!=0)stalePicture[index]=roundedSample(exact);
    }
}
)GLSL"

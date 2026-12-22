R"GLSL(#version 430 core
// Exact source-only cut statistics and residual handoff from RefreshAnalysis.hpp.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer Source { int sourceYuv[]; };
layout(std430,binding=2) buffer Control {
    ivec4 sourceFlags;
    dvec4 sourceNumbers;
    int selection[];
};
layout(std430,binding=4) buffer Current { ivec4 currentThumb[]; };
layout(std430,binding=5) buffer Previous { ivec4 previousThumb[]; };
uniform ivec2 imageSize,codedSize;
uniform int phase,detectEnabled,resetBaseline,handoffAllowed;
uniform double now,threshold,minimumCoverage,handoffDuration,motionThreshold;
int samplePlane(int plane,int x,int y) {
    if(plane==0)return sourceYuv[y*codedSize.x+x];
    int size=codedSize.x*codedSize.y;
    return sourceYuv[size+(plane-1)*(size/4)+(y/2)*(codedSize.x/2)+x/2];
}
int oldHistogram(int index) { return previousThumb[2304+index/4][index%4]; }
void main() {
    int id=int(gl_GlobalInvocationID.x);
    int columns=min(64,imageSize.x),rows=min(36,imageSize.y),count=columns*rows;
    if(phase==0) {
        if(id>=count || detectEnabled==0)return;
        int x=id%columns,y=id/columns;
        int x0=x*imageSize.x/columns,x1=(x+1)*imageSize.x/columns;
        int y0=y*imageSize.y/rows,y1=(y+1)*imageSize.y/rows;
        ivec3 sum=ivec3(0);
        for(int sy=1;sy<=3;sy+=2)for(int sx=1;sx<=3;sx+=2) {
            int xx=min(imageSize.x-1,x0+(x1-x0)*sx/4);
            int yy=min(imageSize.y-1,y0+(y1-y0)*sy/4);
            for(int p=0;p<3;++p)sum[p]+=samplePlane(p,xx,yy);
        }
        currentThumb[id]=ivec4((sum+2)/4,0);
        return;
    }
    if(id!=0)return;
    sourceFlags.x=0;sourceFlags.y=0;sourceNumbers.z=motionThreshold;
    sourceNumbers.w=1.0;
    if(detectEnabled==0) {
        sourceFlags.z=0;sourceFlags.w=0;sourceNumbers.x=0.0;
        return;
    }
    bool baseline=resetBaseline!=0 || sourceFlags.z==0;
    int hist[48];for(int i=0;i<48;++i)hist[i]=0;
    precise double difference=0.0;int changed=0;
    for(int i=0;i<count;++i) {
        ivec3 current=currentThumb[i].xyz;
        for(int p=0;p<3;++p)++hist[p*16+current[p]/16];
        if(!baseline) {
            ivec3 old=previousThumb[i].xyz;
            precise double luma=double(abs(current.x-old.x))/219.0;
            precise double chroma=double(abs(current.y-old.y)+abs(current.z-old.z))/448.0;
            precise double change=max(luma,chroma);
            difference+=change;
            if(change>=threshold*0.75)++changed;
        }
        previousThumb[i]=ivec4(current,0);
    }
    bool cut=false;
    if(!baseline) {
        difference/=double(count);
        double yDistance=0.0, uDistance=0.0, vDistance=0.0;
        for(int bin=0;bin<16;++bin) {
            yDistance+=double(abs(hist[bin]-oldHistogram(bin)));
            uDistance+=double(abs(hist[16+bin]-oldHistogram(16+bin)));
            vDistance+=double(abs(hist[32+bin]-oldHistogram(32+bin)));
        }
        double normalizer=2.0*double(count);
        yDistance/=normalizer; uDistance/=normalizer; vDistance/=normalizer;
        precise double histogramChange=max(yDistance,0.5*(uDistance+vDistance));
        precise double coverage=double(changed)/double(count);
        bool abrupt=difference>=1.6lf*sourceNumbers.x+0.02lf;
        bool newDistribution=histogramChange>=0.65lf;
        cut=difference>=threshold && coverage>=minimumCoverage && (abrupt || newDistribution);
    }
    for(int i=0;i<48;++i)previousThumb[2304+i/4][i%4]=hist[i];
    sourceNumbers.x=baseline?0.0:difference;sourceFlags.z=1;
    sourceFlags.x=cut?1:0;sourceFlags.y=cut && handoffAllowed!=0?1:0;
    if(handoffAllowed==0) {sourceFlags.w=0;return;}
    if(cut) {
        sourceFlags.w=handoffDuration>0.0?1:0;
        sourceNumbers.y=now;sourceNumbers.w=0.0;return;
    }
    if(sourceFlags.w!=0) {
        precise double elapsed=now-sourceNumbers.y;
        if(elapsed>=handoffDuration)sourceFlags.w=0;
        else sourceNumbers.w=double(float(elapsed/handoffDuration));
    }
}
)GLSL"

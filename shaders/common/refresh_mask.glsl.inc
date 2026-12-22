R"GLSL(#version 430 core
// Procedural scheduled refresh and source-luma eligibility. Pixels stay on GPU.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer Source { int sourceYuv[]; };
layout(std430,binding=1) readonly buffer Geometry { ivec2 geometry[]; };
layout(std430,binding=2) buffer Control {
    ivec4 sourceFlags;
    dvec4 sourceNumbers;
    int selection[];
};
layout(std430,binding=3) readonly buffer Plan { int plan[]; };
uniform ivec2 imageSize,codedSize;
uniform double lumaThreshold;
void main() {
    int mb=int(gl_GlobalInvocationID.x);
    int columns=codedSize.x/16,rows=codedSize.y/16,count=columns*rows;
    if(mb>=count)return;
    selection[mb]=0;
    if(plan[5]==0)return;
    ivec2 origin=ivec2(mb%columns,mb/columns)*16;
    ivec2 end=min(origin+16,imageSize);
    bool allowed=true;
    if(plan[6]!=0) {
        int sum=0;
        for(int y=origin.y;y<end.y;++y)for(int x=origin.x;x<end.x;++x)
            sum+=sourceYuv[y*codedSize.x+x];
        int samples=(end.x-origin.x)*(end.y-origin.y);
        precise double cutoff=lumaThreshold*double(samples);
        allowed=plan[6]==1?double(sum)>=cutoff:double(sum)<=cutoff;
    }
    if(!allowed)return;
    int band=plan[4]==2?mb%columns:plan[4]==4?geometry[mb].y:mb/columns;
    bool scheduled=plan[3]!=0;
    for(int i=0;i<plan[0] && !scheduled;++i)scheduled=band==plan[8+i];
    int delta=(geometry[mb].x-plan[1]+count)%count;
    scheduled=scheduled || delta<plan[2];
    selection[mb]=2+(scheduled?1:0);
}
)GLSL"

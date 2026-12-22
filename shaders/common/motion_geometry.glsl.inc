R"GLSL(#version 430 core
// ISO DataMosh geometry followed by FFglitch's bounded MV import semantics.
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer Source { int sourceWords[]; };
layout(std430,binding=1) readonly buffer Metadata { int metadataWords[]; };
layout(std430,binding=2) readonly buffer Work { ivec4 work[]; };
layout(std430,binding=4) writeonly buffer Destination { int destinationWords[]; };
uniform int codec, macroblocks, mbWidth, mbHeight, grid, aggregation, fcode;
uniform double deadZone, motionStep;
// C round()/lround() are ties-away; GLSL round() leaves halfway unspecified.
dvec2 roundAway(dvec2 v) {
    dvec2 integral=trunc(v), fraction=v-integral;
    return integral+dvec2(greaterThanEqual(fraction,dvec2(.5)))-dvec2(lessThanEqual(fraction,dvec2(-.5)));
}
void main() {
    uint id=gl_GlobalInvocationID.x+gl_WorkGroupID.y*gl_NumWorkGroups.x*64u;
    if(id>=uint(macroblocks*4))return;
    int mb=int(id)/4,part=int(id)%4;
    if(codec!=0 && part!=0)return;
    ivec4 cell=work[id]; ivec2 result=cell.xy;
    const int nullVector=(-2147483647-1);
    if(cell.z!=0&&cell.x==nullVector) {
        // A null edit preserves the coded vector. Clipping the sentinel would
        // instead introduce an unintended extreme motion vector on Windows.
        result=codec==0?ivec2(sourceWords[mb*416+24+part*2],sourceWords[mb*416+25+part*2]):
            ivec2(sourceWords[mb*4],sourceWords[mb*4+1]);
    } else if(cell.z!=0) {
        dvec2 value=dvec2(cell.xy);
        if(grid>1) {
            ivec2 origin=(ivec2(mb%mbWidth,mb/mbWidth)/grid)*grid;
            ivec2 end=min(origin+ivec2(grid),ivec2(mbWidth,mbHeight));
            dvec2 sum=dvec2(0); double strongest=-1; int count=0;
            for(int y=origin.y;y<end.y;++y)for(int x=origin.x;x<end.x;++x) {
                int base=(y*mbWidth+x)*4;
                ivec4 donor=work[base+part]; if(donor.z==0||donor.x==nullVector)donor=work[base];
                if(donor.z==0||donor.x==nullVector)continue;
                dvec2 vector=dvec2(donor.xy);
                if(aggregation==1) {
                    double magnitude=vector.x*vector.x+vector.y*vector.y;
                    if(magnitude>strongest){sum=vector;strongest=magnitude;}
                } else if(aggregation==2) { if(count==0)sum=vector; }
                else sum+=vector;
                ++count;
            }
            if(count!=0) {
                if(aggregation==0)sum/=double(count);
                value=roundEven(sum);
            }
        }
        bool geometry=grid>1 || deadZone>0 || motionStep>0;
        if(geometry) {
            // Squared comparison avoids GPU sqrt approximation changing a boundary.
            if(deadZone>0 && dot(value,value)<double(4)*deadZone*deadZone)value=dvec2(0);
            if(motionStep>0) {
                double step=double(2)*max(double(.5),motionStep);
                value=roundAway(value/step)*step;
            }
            result=ivec2(roundEven(clamp(value,dvec2(-4095),dvec2(4095))));
        }
        int fc=codec==0?sourceWords[mb*416+17]:fcode;
        int bound=1<<((codec==0?4:3)+clamp(fc,1,7));
        result=clamp(result,ivec2(-bound),ivec2(bound-1));
    }
    if(codec==0) {
        destinationWords[int(id)*2]=result.x;
        destinationWords[int(id)*2+1]=result.y;
    } else {
        destinationWords[mb*4]=result.x; destinationWords[mb*4+1]=result.y;
        destinationWords[mb*4+2]=sourceWords[mb*4+2]; destinationWords[mb*4+3]=sourceWords[mb*4+3];
    }
}
)GLSL"

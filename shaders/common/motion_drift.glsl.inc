R"GLSL(#version 430 core
layout(local_size_x=64) in;
layout(std430,binding=2) buffer Work {ivec4 work[];};
uniform int macroblocks,mbWidth;
uniform ivec2 imageSize;
uniform float density;
uniform dvec2 driftPixels,scaleStep,rotation,anchor;
uint blockHash(uint v){v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);}
void main(){
    int id=int(gl_GlobalInvocationID.x);if(id>=macroblocks*4)return;
    int mb=id/4,part=id%4;ivec4 cell=work[id];
    // FFglitch uses the horizontal INT_MIN component as a null/no-edit token.
    // Mods can synthesize it even though the original codec slot was valid.
    if(cell.z==0||cell.x==(-2147483647-1))return;
    if(density<=0.0||(density<1.0&&double(blockHash(uint(mb)^0x149fe3u))/4294967296.0>=double(density)))return;
    precise dvec2 result=dvec2(cell.xy)-2.0*driftPixels;
    if(any(notEqual(scaleStep,dvec2(0)))||any(notEqual(rotation,dvec2(0)))){
        int size=cell.w==4?8:16;ivec2 left=ivec2(mb%mbWidth,mb/mbWidth)*16;
        if(cell.w==4)left+=ivec2(part&1,part>>1)*8;
        dvec2 center=dvec2(min(left,imageSize)+min(left+ivec2(size),imageSize))*.5-anchor;
        result.x+=2.0*center.x*scaleStep.x;result.y+=2.0*center.y*scaleStep.y;
        if(any(notEqual(rotation,dvec2(0)))){
            result.x+=2.0*(1.0+scaleStep.x)*(center.x*rotation.x-center.y*rotation.y);
            result.y+=2.0*(1.0+scaleStep.y)*(center.x*rotation.y+center.y*rotation.x);
        }
    }
    if(!any(isnan(result))&&!any(isinf(result)))cell.xy=ivec2(roundEven(clamp(result,dvec2(-4095),dvec2(4095))));
    work[id]=cell;
}
)GLSL"

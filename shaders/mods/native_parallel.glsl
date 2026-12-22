// Stages shared by the expensive native global Mods.
// Preprocessor specialization excludes host-unreachable phases from each Mod.
// Merely branching on the runtime phase retains substantial sorting/reduction
// IR even for unrelated shaders and can overwhelm driver register allocation.  Only independent work
// is moved between invocations: ordered float sums, the histogram CDF, and
// Motion Islands' Mean Flow retains the CPU left/right/up/down BFS order.
// Its other modes use deterministic bounded tile unions and canonical labels.
// Scratch: [0,n) indices/labels; [n,2n) merge output/BFS queue;
// [2n,3n) component ordinals; [3n,4n) adjacency; [4n,4n+256) histogram.
// Scalar cache starts beyond both the per-cell state and 1024 histogram slots.
uniform int sortWidth,sortRead,sortMode;
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==7 || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==32 || ISO_NATIVE_ID==40 || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==49 || ISO_NATIVE_ID==54 || ISO_NATIVE_ID==100 || ISO_NATIVE_ID==102 || ISO_NATIVE_ID==105 || ISO_NATIVE_ID==106 || ISO_NATIVE_ID==107 || ISO_NATIVE_ID==108 || ISO_NATIVE_ID==109 || ISO_NATIVE_ID==125
shared double nativeMaximum[64];
shared vec2 nativeSum[64];
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100
// One histogram per component. Group-local accumulation avoids serializing
// an entire constant field on one device-memory atomic counter.
shared int nativeRejectHistogram[512];
uint nativeRejectKey(float value) {
    uint bits=floatBitsToUint(value);
    return (bits&0x80000000u)!=0u?~bits:(bits^0x80000000u);
}
float nativeRejectValue(uint key) {
    return uintBitsToFloat((key&0x80000000u)!=0u?(key^0x80000000u):~key);
}
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==108
shared int nativePaletteCount[16];
shared int nativePaletteX[16];
shared int nativePaletteY[16];
shared uint nativePaletteUnsafe;
#endif
int nativeCacheBase(){return max(1024,shape.x*shape.y);}

ivec3 sortRegion(int i) {
    if(idea!=41)return ivec3(0,shape.x*shape.y,i);
    int region=int(controls[0]),x=i%shape.x,y=i/shape.x;
    int x0=(x/region)*region,y0=(y/region)*region;
    int width=min(region,shape.x-x0),height=min(region,shape.y-y0);
    // Tiles are tightly packed, including the partial right and bottom tiles.
    int start=y0*shape.x+x0*height;
    return ivec3(start,width*height,start+(y-y0)*width+x-x0);
}
bool sortBefore(int a,int b) {
    double ka=scalars[nativeCacheBase()+a],kb=scalars[nativeCacheBase()+b];
    if(ka==kb)return a<b; // Native stable/explicit row-major tie order.
    return idea==109&&int(controls[1])==0?ka>kb:ka<kb;
}
double integralAt(int plane,int x,int y) {
    if(x<=0||y<=0)return 0.0LF;
    return scalars[plane*shape.x*shape.y+(y-1)*shape.x+x-1];
}
double integralSum(int plane,int x0,int y0,int x1,int y1) {
#ifdef ISO_METAL_FLOAT32
    if(idea==32){
        if(metadata[16]==0u){
            // Preserve the previous Metal rectangle order outside the exact
            // integer domain.  A large global FP32 prefix is not safe here.
            double sum=0.0LF;for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){vec2 a=readAt(x,y);sum+=plane==0?double(a.x):plane==1?double(a.y):dotv(a,a);}return sum;
        }
        int maximum=int(max(controls[0],controls[1])),ox=(x0/maximum)*maximum,oy=(y0/maximum)*maximum;
        double a=integralAt(plane,x1,y1),b=y0<=oy?0.0LF:integralAt(plane,x1,y0),c=x0<=ox?0.0LF:integralAt(plane,x0,y1),d=x0<=ox||y0<=oy?0.0LF:integralAt(plane,x0,y0);
        precise double value=a-b-c+d;return value;
    }
#endif
    // Preserve the CPU Integral::sum evaluation order, including subtraction.
    precise double value=integralAt(plane,x1,y1)-integralAt(plane,x1,y0)-integralAt(plane,x0,y1)+integralAt(plane,x0,y0);
    return value;
}
vec2 integralMean(int x0,int y0,int x1,int y1) {
    double n=double(x1-x0)*double(y1-y0);
#ifdef ISO_METAL_FLOAT32
    if(idea==54){
        // Unit vectors are fractional; preserve the old local FP32 addition
        // order, while reusing one normalization per input cell.
        precise dvec2 sum=dvec2(0);int count=shape.x*shape.y;
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)sum+=dvec2(state[4*count+y*shape.x+x]);
        return vec2(sum/n);
    }
    if((idea==40||idea==49)&&metadata[16]==0u)return rectangle(x0,y0,x1,y1);
#endif
    return vec2(integralSum(0,x0,y0,x1,y1)/n,integralSum(1,x0,y0,x1,y1)/n);
}
int histogramAt(int bin,int x,int y) {
    if(x<=0||y<=0)return 0;
    return scratch[bin*shape.x*shape.y+(y-1)*shape.x+x-1];
}
int histogramSum(int bin,int x0,int y0,int x1,int y1) {
    return histogramAt(bin,x1,y1)-histogramAt(bin,x1,y0)-histogramAt(bin,x0,y1)+histogramAt(bin,x0,y0);
}
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==106
// During hierarchical merging, one invocation owns an entire disjoint tile.
// Union-by-rank limits depth to floor(log2(512*512)) == 18. No atomics, global
// convergence loop, or whole-field serial walk is needed for discovery.
int islandRoot(int cell) {
    for(int hop=0;hop<19;++hop) {
        int parent=scratch[cell];
        if(parent==cell)return cell;
        cell=parent;
    }
    return cell; // The supported grid/rank invariant proves this is a root.
}
void islandJoin(int a,int b,int n) {
    a=islandRoot(a);b=islandRoot(b);if(a==b)return;
    int rankA=scratch[n+a],rankB=scratch[n+b];
    if(rankA<rankB||(rankA==rankB&&scratch[2*n+a]>scratch[2*n+b])) {
        int temporary=a;a=b;b=temporary;
    }
    scratch[b]=a;
    scratch[2*n+a]=min(scratch[2*n+a],scratch[2*n+b]);
    if(rankA==rankB)scratch[n+a]=rankA+1;
}
#endif

bool parallelGlobalStage(int i,int n) {
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==7 || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==108
    if(phase==17) {
        if((idea==7||idea==16)&&i<256)scratch[4*n+i]=0;
        if(idea==108&&i==0)metadata[16]=0u;
        if(idea==108&&i<clamp(int(controls[0]),2,16)&&schedule.w!=0)
            state[8*n+i]=readIndex(min(n-1,int((double(i)+.5LF)*double(n)/double(clamp(int(controls[0]),2,16)))));
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==7 || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==105 || ISO_NATIVE_ID==106 || ISO_NATIVE_ID==108
    if(phase==18) {
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==108
        if(idea==108) {
            // The CPU palette adds integer-valued float vectors in row order.
            // Within n*max(abs(component)) <= 2^24, every possible partial
            // sum is an exactly representable float integer. Integer group
            // sums then reproduce that same result, regardless of atomics'
            // arrival order. Out-of-domain values only set a fallback flag;
            // they are never converted to int or allowed to overflow a sum.
            uint lane=gl_LocalInvocationID.x;
            if(lane<16u){nativePaletteCount[lane]=0;nativePaletteX[lane]=0;nativePaletteY[lane]=0;}
            if(lane==0u)nativePaletteUnsafe=0u;
            barrier();
            int size=clamp(int(controls[0]),2,16);
            if(i<n) {
                vec2 a=readIndex(i);int selected=0;double best=1e300LF;
                for(int k=0;k<size;++k) {
                    vec2 palette=state[8*n+k],difference=subv(a,palette);
                    double distance=int(controls[2])==1?1.0LF-dotv(unitv(a),unitv(palette)):
                        int(controls[2])==2?abs(lengthv(a)-lengthv(palette)):dotv(difference,difference);
                    if(distance<best){best=distance;selected=k;}
                }
                scratch[i]=selected;
                atomicAdd(nativePaletteCount[selected],1);
                float bound=float(16777216/n);
                if(abs(a.x)<=bound&&abs(a.y)<=bound) {
                    atomicAdd(nativePaletteX[selected],int(a.x));
                    atomicAdd(nativePaletteY[selected],int(a.y));
                } else atomicOr(nativePaletteUnsafe,1u);
            }
            // Padded lanes must reach both barriers. Each group publishes
            // three fixed 16-entry planes: count, x sum and y sum.
            barrier();
            if(lane<uint(size)) {
                int base=n+int(gl_WorkGroupID.x)*48+int(lane);
                scratch[base]=nativePaletteCount[lane];
                scratch[base+16]=nativePaletteX[lane];
                scratch[base+32]=nativePaletteY[lane];
            }
            if(lane==0u&&nativePaletteUnsafe!=0u)atomicOr(metadata[16],1u);
            return true;
        }
#endif
        if(idea==16) {
            // Max is order independent.  Every lane participates, including
            // padded tail lanes, so no invocation exits before the barriers.
            double value=i<n?lengthv(readIndex(i)):0.0LF;
            if(i<n)scalars[nativeCacheBase()+i]=value;
            uint lane=gl_LocalInvocationID.x;
            nativeMaximum[lane]=value;barrier();
            for(uint stride=32u;stride!=0u;stride>>=1u) {
                if(lane<stride)nativeMaximum[lane]=max(nativeMaximum[lane],nativeMaximum[lane+stride]);
                barrier();
            }
            if(lane==0u)scalars[nativeCacheBase()+n+int(gl_WorkGroupID.x)]=nativeMaximum[0];
            return true;
        }
        if(i>=n)return true;
        vec2 a=readIndex(i);
        if(idea==7&&lengthv(a)>=controls[1]) {
            int bins=int(controls[0]);
            int bin=int(fractd(angle(a)/(2.0LF*ISO_PI))*double(bins))%bins;
            atomicAdd(scratch[4*n+bin],1);
        }
        if(idea==105) {
            double q=lengthv(a);
            // Interleaved products let three ordered accumulator lanes read
            // adjacent values without repeating square roots or coordinates.
            int base=nativeCacheBase()+3*i;
            scalars[base]=double(i%shape.x)*q;
            scalars[base+1]=double(i/shape.x)*q;
            scalars[base+2]=q;
        }
        if(idea==106) {
            int x=i%shape.x,y=i/shape.x,edges=0;
            if(x>0&&lengthv(subv(readIndex(i-1),a))<=controls[0])edges|=1;
            if(x+1<shape.x&&lengthv(subv(readIndex(i+1),a))<=controls[0])edges|=2;
            if(y>0&&lengthv(subv(readIndex(i-shape.x),a))<=controls[0])edges|=4;
            if(y+1<shape.y&&lengthv(subv(readIndex(i+shape.x),a))<=controls[0])edges|=8;
            scratch[3*n+i]=edges;
            if(int(controls[2])==3||n<=256)scratch[i]=-1;
            else {scratch[i]=i;scratch[n+i]=0;scratch[2*n+i]=i;}
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==106
    if(phase==46) {
        // Each invocation owns one disjoint 8x8 tile. Its bounded serial walk
        // joins all internal edges before the larger hierarchy merges tiles.
        const int span=8;int columns=(shape.x+span-1)/span;
        int rows=(shape.y+span-1)/span;if(i>=columns*rows)return true;
        int x0=(i%columns)*span,y0=(i/columns)*span;
        int x1=min(shape.x,x0+span),y1=min(shape.y,y0+span);
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x) {
            int cell=y*shape.x+x,edges=scratch[3*n+cell];
            if(x+1<x1&&(edges&2)!=0)islandJoin(cell,cell+1,n);
            if(y+1<y1&&(edges&8)!=0)islandJoin(cell,cell+shape.x,n);
        }
        return true;
    }
    if(phase==40) {
        // sortWidth is the current power-of-two tile span for this Mod only.
        // Each edge is considered at the unique hierarchy level whose middle
        // boundary separates its endpoints. Adjacent tiles never share state.
        int span=sortWidth,columns=(shape.x+span-1)/span;
        int rows=(shape.y+span-1)/span;if(i>=columns*rows)return true;
        int x0=(i%columns)*span,y0=(i/columns)*span;
        int x1=min(shape.x,x0+span),y1=min(shape.y,y0+span);
        int middleX=x0+span/2,middleY=y0+span/2;
        if(middleX<x1)for(int y=y0;y<y1;++y) {
            int left=y*shape.x+middleX-1;
            if((scratch[3*n+left]&2)!=0)islandJoin(left,left+1,n);
        }
        if(middleY<y1)for(int x=x0;x<x1;++x) {
            int top=(middleY-1)*shape.x+x;
            if((scratch[3*n+top]&8)!=0)islandJoin(top,top+shape.x,n);
        }
        return true;
    }
    if(phase==41) {
        // Snapshot labels before overwriting any union-find parent pointer.
        // Adjacency is now dead, so its plane becomes the component counters.
        if(i<n){scratch[n+i]=scratch[2*n+islandRoot(i)];scratch[3*n+i]=0;}
        return true;
    }
    if(phase==42) {
        if(i<n){int root=scratch[n+i];scratch[i]=root;atomicAdd(scratch[3*n+root],1);}
        return true;
    }
    if(phase==44) {
        // Independent row scans are bounded by 512 cells. Counts and ordinal
        // prefixes are integers, exactly represented even in the Metal path.
        if(i<shape.y) {
            int roots=0;
            for(int x=0;x<shape.x;++x) {
                int cell=i*shape.x+x;
                scalars[cell]=double(scratch[3*n+cell]);
                if(scratch[cell]==cell)++roots;
                scratch[n+cell]=roots;
            }
            scalars[nativeCacheBase()+i]=double(roots);
        }
        return true;
    }
    if(phase==45) {
        // Canonical roots are the minimum row-major cells, matching BFS start
        // order. Prefixing those roots therefore retains component numbering.
        if(i<shape.y) {
            int before=0;
            for(int y=0;y<i;++y)before+=int(scalars[nativeCacheBase()+y]);
            for(int x=0;x<shape.x;++x) {
                int cell=i*shape.x+x;
                if(scratch[cell]==cell)scratch[2*n+cell]=before+scratch[n+cell]-1;
            }
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==16 || ISO_NATIVE_ID==106 || ISO_NATIVE_ID==108
    if(phase==19) {
        if(idea==16&&i==0) {
            double value=1.0LF;
            for(int k=0;k<(n+63)/64;++k)value=max(value,scalars[nativeCacheBase()+n+k]);
            scalars[512]=value;
        }
        if(idea==108&&i<clamp(int(controls[0]),2,16)) {
            vec2 sum=vec2(0);int count=0;
            if(metadata[16]==0u) {
                ivec2 exactSum=ivec2(0);
                for(int group=0;group<(n+63)/64;++group) {
                    int base=n+group*48+i;
                    count+=scratch[base];exactSum+=ivec2(scratch[base+16],scratch[base+32]);
                }
                sum=vec2(exactSum);
            } else {
                // Preserve the original per-cluster row-major float sums
                // when any input could make reordered accumulation inexact.
                for(int j=0;j<n;++j)if(scratch[j]==i){sum=addv(sum,readIndex(j));++count;}
            }
            if(count!=0)state[8*n+i]=mixv(state[8*n+i],mulv(sum,1.0LF/double(count)),pct(controls[1]));
        }
        if(idea==106&&i<n&&scratch[i]==i) {
            double theta=(random01(uint(i)^editSeed)*2.0LF-1.0LF)*ISO_PI;
            if(int(controls[2])==0) {
                scalars[nativeCacheBase()+i]=native_cos(theta);
                scalars[nativeCacheBase()+n+i]=native_sin(theta);
            } else if(int(controls[2])==2) {
                precise double timePhase=tick*.15LF+theta;
                scalars[nativeCacheBase()+i]=1.0LF+native_sin(timePhase);
            }
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==109
    if(phase==20) {
        if(i>=n)return true;
        ivec3 region=sortRegion(i);
        scratch[region.z]=i;
        // Motion Sort's CPU comparator uses length, not squared length.
        // Keep that distinction even when two large keys round to one length.
        #ifdef ISO_METAL_FLOAT32
        // FP32 sqrt can create extra equal keys. Keep the existing Metal
        // squared-length comparison; GL retains the CPU double-length key.
        scalars[nativeCacheBase()+i]=sortKey(i,sortMode);
#else
        scalars[nativeCacheBase()+i]=idea==41&&sortMode==0?lengthv(readIndex(i)):sortKey(i,sortMode);
#endif
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==109
    if(phase==21) {
        if(i>=n)return true;
        ivec3 region=sortRegion(i);
        int position=region.z,relative=position-region.x;
        int pair=region.x+(relative/(2*sortWidth))*(2*sortWidth);
        int middle=min(region.x+region.y,pair+sortWidth),end=min(region.x+region.y,pair+2*sortWidth);
        bool left=position<middle;
        int runStart=left?pair:middle,lo=left?middle:pair,hi=left?end:middle,otherStart=lo;
        int source=sortRead*n,target=(1-sortRead)*n,value=scratch[source+position];
        // Binary-rank each item in the opposite sorted run.  The total order
        // includes the original index, so every output address has one writer.
        while(lo<hi){int mid=lo+(hi-lo)/2;if(sortBefore(scratch[source+mid],value))lo=mid+1;else hi=mid;}
        scratch[target+pair+(position-runStart)+(lo-otherStart)]=value;
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==41 || ISO_NATIVE_ID==109
    if(phase==22) {
        if(i>=n)return true;
        if(idea==41)state[7*n+i]=readIndex(scratch[sortRead*n+sortRegion(i).z]);
        if(idea==109) {
            int size=min(n,rounded(double(n)*pct(controls[0])));
            scalars[scratch[sortRead*n+i]]=i<size?1.0LF:0.0LF;
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100
    if(phase==53) {
        // Tiny fields need no histogram setup. At most four values per
        // component make stable rank counting bounded to 32 comparisons.
        if(i==0) {
            vec2 median=vec2(0);
            for(int axis=0;axis<2;++axis)for(int candidate=0;candidate<n;++candidate) {
                float value=readIndex(candidate)[axis];int rank=0;
                for(int other=0;other<n;++other) {
                    float compared=readIndex(other)[axis];
                    if(compared<value||(compared==value&&other<candidate))++rank;
                }
                if(rank==n/2)median[axis]=value;
            }
            state[8*n+1]=median;
        }
        return true;
    }
    if(phase==50) {
        if(i<512)scratch[i]=0;
        if(i==0){metadata[16]=0u;metadata[17]=uint(n/2);metadata[18]=0u;metadata[19]=uint(n/2);}
        return true;
    }
    if(phase==51) {
        uint lane=gl_LocalInvocationID.x;
        for(uint bin=lane;bin<512u;bin+=64u)nativeRejectHistogram[bin]=0;
        barrier();
        if(i<n) {
            // readIndex supplies exactly the values formerly passed to the
            // full sort: int32-to-float rounding is intentional, and absent
            // or invalid vectors are zero. All keys are finite, with +0.
            vec2 value=readIndex(i);
            uint xkey=nativeRejectKey(value.x),ykey=nativeRejectKey(value.y);
            uint mask=~(0xffffffffu>>uint(24-sortWidth));
            if((xkey&mask)==metadata[16])atomicAdd(nativeRejectHistogram[(xkey>>uint(sortWidth))&255u],1);
            if((ykey&mask)==metadata[18])atomicAdd(nativeRejectHistogram[256u+((ykey>>uint(sortWidth))&255u)],1);
        }
        barrier();
        for(uint bin=lane;bin<512u;bin+=64u)if(nativeRejectHistogram[bin]!=0)
            atomicAdd(scratch[bin],nativeRejectHistogram[bin]);
        return true;
    }
    if(phase==52) {
        if(i==0) {
            uint xrank=metadata[17],yrank=metadata[19],xbyte=0u,ybyte=0u;
            bool xfound=false,yfound=false;
            for(uint bin=0u;bin<256u;++bin) {
                uint nx=uint(scratch[bin]),ny=uint(scratch[256u+bin]);
                // Clearing here prepares the next radix round without a
                // separate dispatch. Only this invocation touches the bins.
                scratch[bin]=0;scratch[256u+bin]=0;
                if(!xfound){if(xrank<nx){xbyte=bin;xfound=true;}else xrank-=nx;}
                if(!yfound){if(yrank<ny){ybyte=bin;yfound=true;}else yrank-=ny;}
            }
            metadata[16]|=xbyte<<uint(sortWidth);metadata[17]=xrank;
            metadata[18]|=ybyte<<uint(sortWidth);metadata[19]=yrank;
            if(sortWidth==0)state[8*n+1]=vec2(nativeRejectValue(metadata[16]),nativeRejectValue(metadata[18]));
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==16
    if(phase==23) {
        if(i<n)atomicAdd(scratch[4*n+min(255,int(scalars[nativeCacheBase()+i]*255.0LF/scalars[512]))],1);
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100 || ISO_NATIVE_ID==107 || ISO_NATIVE_ID==125
    if(phase==24) {
        // Incoming fields are integer vectors converted to float.  If the
        // total absolute bound fits float's exact integer range, every tree
        // and ordered partial sum is identical.  Otherwise phase25 uses the
        // original ordered CPU sum; no approximate reduction is admitted.
        uint lane=gl_LocalInvocationID.x;
        vec2 value=i<n?readIndex(i):vec2(0);
        nativeSum[lane]=value;nativeMaximum[lane]=double(max(abs(value.x),abs(value.y)));barrier();
        for(uint stride=32u;stride!=0u;stride>>=1u){
            if(lane<stride){nativeSum[lane]=addv(nativeSum[lane],nativeSum[lane+stride]);nativeMaximum[lane]=max(nativeMaximum[lane],nativeMaximum[lane+stride]);}
            barrier();
        }
        if(lane==0u){int group=int(gl_WorkGroupID.x);state[5*n+group]=nativeSum[0];scalars[nativeCacheBase()+group]=nativeMaximum[0];}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==100 || ISO_NATIVE_ID==107 || ISO_NATIVE_ID==125
    if(phase==25) {
        if(i==0){
            vec2 sum=vec2(0);double maximum=0.0LF;
            for(int k=0;k<(n+63)/64;++k){sum=addv(sum,state[5*n+k]);maximum=max(maximum,scalars[nativeCacheBase()+k]);}
            state[8*n+2]=maximum<=double(16777216/n)?mulv(sum,1.0LF/double(n)):orderedGlobalMean(n);
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==32 || ISO_NATIVE_ID==40 || ISO_NATIVE_ID==49 || ISO_NATIVE_ID==54
    if(phase==30) {
#ifdef ISO_METAL_FLOAT32
        if(idea==54)return true;
#endif
        if(i<shape.y){
            // One invocation per row; every row sum has the CPU's x order.
            precise double sx=0.0LF,sy=0.0LF,sp=0.0LF;double maximumValue=0.0LF;
            for(int x=0;x<shape.x;++x){
#ifdef ISO_METAL_FLOAT32
                // Tile-local prefixes keep the FP32 bound small for adaptive
                // tiles.  Every requested rectangle lies in one root tile.
                if(idea==32&&x%int(max(controls[0],controls[1]))==0){sx=0.0LF;sy=0.0LF;sp=0.0LF;}
#endif
                int j=i*shape.x+x;vec2 value=idea==54?state[4*n+j]:readIndex(j);
                sx+=double(value.x);sy+=double(value.y);sp+=dotv(value,value);
                maximumValue=max(maximumValue,idea==32?dotv(value,value):double(max(abs(value.x),abs(value.y))));
                scalars[j]=sx;scalars[n+j]=sy;if(idea==32)scalars[2*n+j]=sp;
            }
            scalars[3*n+i]=maximumValue;
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==32 || ISO_NATIVE_ID==40 || ISO_NATIVE_ID==49 || ISO_NATIVE_ID==54
    if(phase==31) {
#ifdef ISO_METAL_FLOAT32
        if(idea==54)return true;
#endif
        if(i<shape.x){
            // Independent columns then reproduce the CPU's top+row sums.
            precise double sx=0.0LF,sy=0.0LF,sp=0.0LF;
            for(int y=0;y<shape.y;++y){
#ifdef ISO_METAL_FLOAT32
                if(idea==32&&y%int(max(controls[0],controls[1]))==0){sx=0.0LF;sy=0.0LF;sp=0.0LF;}
#endif
                int j=y*shape.x+i;sx+=scalars[j];sy+=scalars[n+j];scalars[j]=sx;scalars[n+j]=sy;if(idea==32){sp+=scalars[2*n+j];scalars[2*n+j]=sp;}
            }
        }
        if(i==0){
            double maximumValue=0.0LF;for(int y=0;y<shape.y;++y)maximumValue=max(maximumValue,scalars[3*n+y]);
            int maximum=int(max(controls[0],controls[1])),area=idea==32?maximum*maximum:n;
            metadata[16]=maximumValue<=double(16777216/area)?1u:0u;
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==54
    if(phase==35) {
        if(i<n)state[4*n+i]=unitv(readIndex(i));
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==102
    if(phase==32) {
        if(i<n){vec2 value=readIndex(i);scratch[8*n+i]=lengthv(value)>1e-8LF?(int(floor((angle(value)+ISO_PI)*4.0LF/ISO_PI))&7):-1;}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==102
    if(phase==33) {
        if(i<shape.y*8){int bin=i/shape.y,y=i%shape.y,sum=0;for(int x=0;x<shape.x;++x){int j=y*shape.x+x;sum+=scratch[8*n+j]==bin?1:0;scratch[bin*n+j]=sum;}}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==102
    if(phase==34) {
        if(i<shape.x*8){int bin=i/shape.x,x=i%shape.x,sum=0;for(int y=0;y<shape.y;++y){int j=y*shape.x+x;sum+=scratch[bin*n+j];scratch[bin*n+j]=sum;}}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==125
    if(phase==27) {
        if(i<n){scalars[2*n+i]-=scalars[3*n+6];if(resetState!=0)scalars[i]=0.0LF;}
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==125
    if(phase==28) {
        if(i<n)scalars[i]-=scalars[3*n+7];
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==105
    if(phase==60) {
        // One accumulator per lane, never a tree reduction: each component
        // sees the exact original row-order additions in GL double and MSL
        // float32. All lanes reach the barrier, including thin/one-cell grids.
        uint lane=gl_LocalInvocationID.x;
        if(lane<3u) {
            precise double sum=0.0LF;
            int base=nativeCacheBase()+int(lane);
            for(int j=0;j<n;++j)sum+=scalars[base+3*j];
            nativeMaximum[lane]=sum;
        }
        barrier();
        if(lane==0u) {
            double sx=nativeMaximum[0],sy=nativeMaximum[1],total=nativeMaximum[2];
            double cx=total>1e-8LF?sx/total:double(shape.x-1)*.5LF;
            double cy=total>1e-8LF?sy/total:double(shape.y-1)*.5LF;
            if(resetState!=0){scalars[0]=cx;scalars[1]=cy;}
            scalars[0]+=(cx-scalars[0])*pct(controls[0]);
            scalars[1]+=(cy-scalars[1])*pct(controls[0]);
        }
        return true;
    }
#endif
#if !defined(ISO_NATIVE_ID) || ISO_NATIVE_ID==125
    if(phase==62) {
        if(i==0) {
            // The final two padding slots avoid live solver/coefficients and
            // phase24's small-grid maximum at offset 1024, including n == 1.
            int geometry=4*n+1022;
            // Dimensions change only on reset. Retain the original nested
            // addition order rather than a closed form with different FP32 sums.
            if(resetState!=0) {
                precise double xx=0.0LF,yy=0.0LF;
                for(int y=0;y<shape.y;++y)for(int x=0;x<shape.x;++x) {
                    double dx=double(x)-double(shape.x-1)*.5LF;
                    double dy=double(y)-double(shape.y-1)*.5LF;
                    xx+=dx*dx;yy+=dy*dy;
                }
                scalars[geometry]=xx;scalars[geometry+1]=yy;
            }
            vec2 global=globalMean(n);
            precise double vxx=0.0LF,vxy=0.0LF,vyx=0.0LF,vyy=0.0LF;
            for(int y=0;y<shape.y;++y)for(int x=0;x<shape.x;++x) {
                double dx=double(x)-double(shape.x-1)*.5LF;
                double dy=double(y)-double(shape.y-1)*.5LF;
                vec2 u=subv(readAt(x,y),global);
                // Preserve the explicit multiply-before-add boundary in both
                // original GL double and the generated Metal FP32 profile.
                precise double px=double(u.x)*dx,py=double(u.x)*dy;
                precise double qx=double(u.y)*dx,qy=double(u.y)*dy;
                vxx+=px;vxy+=py;vyx+=qx;vyy+=qy;
            }
            double xx=scalars[geometry],yy=scalars[geometry+1];
            double axx=xx>1e-8LF?vxx/xx:0.0LF;
            double axy=yy>1e-8LF?vxy/yy:0.0LF;
            double ayx=xx>1e-8LF?vyx/xx:0.0LF;
            double ayy=yy>1e-8LF?vyy/yy:0.0LF;
            int q=3*n;
            scalars[q]=axx;scalars[q+1]=axy;scalars[q+2]=ayx;scalars[q+3]=ayy;
            scalars[q+4]=.5LF*(axy+ayx);scalars[q+5]=.5LF*(ayx-axy);
            state[8*n]=global;
        }
        return true;
    }
#endif
    return false;
}

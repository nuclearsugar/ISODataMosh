// Included inside Device::Impl. All timing and readback other than the existing
// synchronization is disabled unless explicitly requested by the test host.
struct FrameTrace {
    bool enabled=false,stages=false,state=false,counters=false,active=false;
    bool buffered=false;
    uint32_t count=0;
    uint64_t serial=0;
    ISOMetalCommand records[ISO_METAL_MAX_COMMANDS]{};
    uint64_t frame=0,copyBytes=0;
    double start=0,inputBlit=0,finishGL=0,encoding=0,wait=0,gpu=0,submit=0;
    double outputCopy=0,rebind=0,outputBlit=0,finishStart=0;
    int pending=-1;
    SubmissionStats before{};
    void setup(){
        const char* mode=std::getenv("ISO_METAL_TRACE");
        stages=mode && !std::strcmp(mode,"stages");
        state=mode && !std::strcmp(mode,"state");
        const char* v=std::getenv("ISO_METAL_COUNTERS");
        counters=v && !std::strcmp(v,"1");
        buffered=mode && !std::strcmp(mode,"buffered");
        enabled=buffered||stages||state||counters||(mode && !std::strcmp(mode,"bridge"));
    }
    static double clock(){return NSProcessInfo.processInfo.systemUptime*1000.0;}
    double now() const{return active?clock():0;}
    void begin(uint64_t id,const SubmissionStats& totals){
        if(!enabled)return;
        count=0;frame=id;before=totals;active=true;start=now();copyBytes=0;
        inputBlit=finishGL=encoding=wait=gpu=submit=outputCopy=rebind=outputBlit=finishStart=0;
        pending=-1;
    }
    void commit(id<MTLCommandBuffer> buffer) {
        const double t=clock();
        auto arrival=std::make_shared<std::atomic<double>>(0.0);
        [buffer addScheduledHandler:^(id<MTLCommandBuffer>){arrival->store(FrameTrace::clock());}];
        [buffer commit];
        const double sent=clock();
        [buffer waitUntilCompleted];
        const double done=clock();
        const double begin=buffer.GPUStartTime*1000.0,end=buffer.GPUEndTime*1000.0;
        const double duration=begin>0 && end>=begin?end-begin:-1;
        submit+=sent-t; wait+=done-sent;
        if(duration<0)gpu=-1;else if(gpu>=0)gpu+=duration;
        const double scheduled=arrival->load();
        if(buffered){
            if(count<ISO_METAL_MAX_COMMANDS)
                records[count]={++serial,t-start,sent-start,scheduled>0?scheduled-start:-1,done-start,
                                duration<0?-1:begin-start,duration<0?-1:end-start};
            ++count; // host rejects overflow instead of accepting incomplete evidence
            return;
        }
        std::fprintf(stderr,"ISO_COMMAND frame=%llu commit_ms=%.5f committed_ms=%.5f scheduled_ms=%.5f completed_ms=%.5f gpu_start_ms=%.5f gpu_end_ms=%.5f gpu_ms=%.5f wait_ms=%.5f\n",
            (unsigned long long)frame,t-start,sent-start,scheduled>0?scheduled-start:-1,done-start,
            begin>0?begin-start:-1,end>0?end-start:-1,duration,done-sent);
    }
} trace;
void endTrace(bool borrowed,uint64_t bytes){
    if(!trace.active)return;
    if(trace.buffered){trace.active=false;return;}
    const auto& b=trace.before;
    const double t=trace.now();
    std::fprintf(stderr,"ISO_BRIDGE frame=%llu device=%016llx context=%p size=%dx%d pending=%d input_blit_ms=%.5f gl_finish_ms=%.5f encode_span_ms=%.5f commit_ms=%.5f wait_ms=%.5f gpu_ms=%.5f finish_frame_ms=%.5f output_copy_encode_ms=%.5f rebind_ms=%.5f output_gl_blit_ms=%.5f borrowed=%d dispatches=%llu blits=%llu copies=%llu copy_bytes=%llu tracked_bytes=%llu allocated_bytes=%llu thermal=%ld\n",
        (unsigned long long)trace.frame,(unsigned long long)registryID,(void*)owner,width,height,trace.pending,
        trace.inputBlit,trace.finishGL,trace.encoding,trace.submit,trace.wait,trace.gpu,t-trace.finishStart,
        trace.outputCopy,trace.rebind,trace.outputBlit,int(borrowed),
        (unsigned long long)(submissions.computeDispatches-b.computeDispatches),
        (unsigned long long)(submissions.blitEncoders-b.blitEncoders),
        (unsigned long long)(submissions.outputCopies-b.outputCopies),
        (unsigned long long)trace.copyBytes,(unsigned long long)bytes,
        (unsigned long long)device.currentAllocatedSize,(long)NSProcessInfo.processInfo.thermalState);
    trace.active=false;
}
// Untimed, single-process parity replay. Hash only defined state. Exclude
// unused compact allocations and GPU-dependent scratch beyond the cache.
void stateDigest(const Shader& shader) {
    for(size_t i=0;i<shader.resourceCount;++i){
        const auto& r=shader.resources[i];
        if(r.kind!=ResourceKind::StorageBuffer)continue;
        const std::string key=r.name;
        if(key!="Output" && key!="Quantized" && key!="Dequantized" &&
           key!="Records" && key!="EPZSState" && key!="Vectors" &&
           key!="MotionStatistics" && key!="StaleHistory" && key!="StaleClock" &&
           key!="StalePicture" && key!="Control" && key!="YUV" && key!="Residuals")continue;
        const auto& view=storage[r.binding];
        const auto& src=buffers.at(view.name);
        size_t length=view.size;
        const size_t blocks=size_t((width+15)/16)*((height+15)/16);
        if(key=="EPZSState")length=std::min(length,(r.binding==1?130+24*blocks:194+2*blocks)*4);
        if(!length || length>src.size-view.offset)throw std::runtime_error("Bad Metal diagnostic range");
        auto temp=[device newBufferWithLength:length options:MTLResourceStorageModeShared];
        if(!temp)throw std::runtime_error("Cannot allocate Metal parity staging");
        auto blit=blitCommands("Cannot stage Metal parity data");
        [blit copyFromBuffer:src.object sourceOffset:view.offset toBuffer:temp destinationOffset:0 size:length];
        [blit endEncoding];drain();
        unsigned char digest[CC_SHA256_DIGEST_LENGTH]{};
        CC_SHA256(temp.contents,CC_LONG(length),digest);
        char hex[65]{};
        for(int j=0;j<32;++j)std::snprintf(hex+j*2,3,"%02x",digest[j]);
        std::fprintf(stderr,"ISO_STATE frame=%llu resource=%s size=%zu hash=%s\n",
            (unsigned long long)trace.frame,r.name,length,hex);
    }
}

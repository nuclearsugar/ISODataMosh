#pragma once
// Optional capture of FFGL submissions. A host draw isn't proof of a scanout.
// No output file or per-frame allocation on the render path.
#include <array>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
namespace iso::metal {
struct LiveCapture {
    struct Row {
        int64_t start,end;
        uint64_t epoch,frame,serial,reset,freeze,capture,play;
        int width,height,codec,passes,active,wet,retiring;
    };
    std::array<Row,72000> data;
    size_t count=0,dropped=0;
    std::string path;
    static std::unique_ptr<LiveCapture> create() noexcept {
        const char* dir=std::getenv("ISO_METAL_LIVE_DIR");
        if(!dir || dir[0]!='/')return {};
        try{
            std::unique_ptr<LiveCapture> result(new LiveCapture);
            result->path=std::string(dir)+"/ISO-Metal-XXXXXX.csv";
            return result;
        }catch(...){std::fputs("ISO_LIVE allocation failed\n",stderr);return {};}
    }
    void add(Row row) noexcept {
        if(count<data.size())data[count++]=row;else ++dropped;
    }
    ~LiveCapture(){
        if(!count)return;
        int fd=mkstemps(path.data(),4);
        if(fd<0){std::perror("ISO_LIVE create");return;}
        auto* f=fdopen(fd,"w");
        if(!f){close(fd);std::perror("ISO_LIVE stream");return;}
        std::fputs("callback,start_ns,draw_submitted_ns,epoch,id,serial,reset,freeze,capture,play,width,height,codec,passes,metal,wet,retiring,dropped,total\n",f);
        for(size_t i=0;i<count;i++){
            auto& r=data[i];
            std::fprintf(f,"%zu,%lld,%lld,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%d,%d,%d,%d,%d,%d,%d,%zu,%zu\n",
                i,r.start,r.end,r.epoch,r.frame,r.serial,r.reset,r.freeze,r.capture,r.play,
                r.width,r.height,r.codec,r.passes,r.active,r.wet,r.retiring,dropped,count);
        }
        if(std::fclose(f))std::perror("ISO_LIVE close");
    }
};
}

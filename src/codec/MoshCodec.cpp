#include "MoshCodec.hpp"
#include "ProcessingGeometry.hpp"
#include "ColorConversion.hpp"
#include "RefreshPattern.hpp"
#include "RefreshAnalysis.hpp"
#include "StaleRefresh.hpp"
#include "FFEditBridge.h"
#include "MoshMotion.h"
#include "MoshDecoder.h"
#include "../scripts/ScriptRuntime.h"
extern "C" {
#include "libavcodec/avcodec.h"
#include "libavcodec/ffedit.h"
#include "libavutil/error.h"
#include "libavutil/mem.h"
#include "libavutil/opt.h"
#include "libavutil/pixfmt.h"
}
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <tuple>

namespace iso {
namespace {
struct CodecFailure : std::runtime_error {
    CpuError category;
    CodecFailure(CpuError cause, const std::string& detail)
        : std::runtime_error(detail), category(cause) {}
};

void require(int value, const char *operation, CpuError category = CpuError::Frame) {
    if (value >= 0) return;
    if (value == AVERROR(ENOMEM)) category = CpuError::Memory;
    char error[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(value, error, sizeof(error));
    throw CodecFailure(category, std::string(operation) + ": " + error);
}
float safe(float value, float fallback, float low, float high) {
    return std::isfinite(value) ? std::max(low, std::min(high, value)) : fallback;
}
struct Packet {
    AVPacket *p = av_packet_alloc();
    Packet() { if (!p) throw std::bad_alloc(); }
    ~Packet() { av_packet_free(&p); }
    Packet(const Packet&) = delete;
    Packet& operator=(const Packet&) = delete;
};
struct Frame {
    AVFrame *p = av_frame_alloc();
    Frame() { if (!p) throw std::bad_alloc(); }
    ~Frame() { iso_motion_release_frame(p); av_frame_free(&p); }
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;
};
void releaseTransplication(AVCodecContext *ctx, bool destroy=false) {
    if (!ctx) return;
    for (size_t i=0; i<ctx->nb_ffe_xp_packets; ++i)
        av_freep(&ctx->ffe_xp_packets[i].data);
    if (destroy || !ctx->iso_reuse_transplicate) av_freep(&ctx->ffe_xp_packets);
    ctx->nb_ffe_xp_packets = 0;
}
struct StageTimer {
    bool enabled;
    double& total;
    std::chrono::steady_clock::time_point start{};
    StageTimer(bool on, double& value):enabled(on),total(value) {
        if(enabled) start=std::chrono::steady_clock::now();
    }
    ~StageTimer() {
        if(enabled) total+=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start).count();
    }
};
void freeArena(void*& arena) {
    iso_feature_arena_free(arena); arena=nullptr;
}
}

// A failed script stays latched for an unchanged configuration. Editing relevant
// controls allows one fresh attempt, without retrying on every incoming frame.
static auto faultRecoveryControls(const Parameters& p) {
    auto key=std::array{
        double(p.behavior),double(p.passes),double(p.bayOrder),double(p.bayMix),double(p.signalOrder),double(p.motionAmount),double(p.motionHold),
        double(p.density),double(p.freezeMotion),double(p.driftX),double(p.driftY),
        double(p.scaleDriftX),double(p.scaleDriftY),double(p.rotationDegreesPerSecond),
        double(p.driftAnchorX),double(p.driftAnchorY),
        double(p.refreshInterval),double(p.randomRefresh),double(p.motionSense),double(p.motionIntervalSeconds),double(p.sliceRefreshSeconds),
        double(p.sliceDelaySeconds),double(p.sliceOffset),double(p.sliceTriggerMode),double(p.refreshPattern),
        double(p.patternDirection),double(p.motionQuality),double(p.codecDetail),double(p.codec),
        double(p.refreshMask),double(p.maskThreshold),double(p.staleThreshold),double(p.staleDelaySeconds),double(p.staleFadeSeconds),
        double(p.detectCut),double(p.cutSensitivity),double(p.cutHandoffSeconds),double(p.motionHandoffSeconds)
    };
    // Host controls reject nonfinite input; keep direct codec callers bounded too.
    for(auto& value:key) if(!std::isfinite(value)) value=0;
    auto modKey=[](const ModSettings& mod) {
        const auto& c=mod.script;
        std::array<double,12> native{};
        std::copy(std::begin(c.nativeValues),std::end(c.nativeValues),native.begin());
        return std::make_tuple(mod.experiment,c.seed,c.resetSerial,c.customize,c.lengthFrames,
            c.burstFrames,c.modMix,c.amount,c.threshold,c.percent,c.feedback,c.triggerHeld,
            c.triggerPress,c.deactivated,c.disableSerial,c.reverseDisplacement,c.triggerThreshold,
            c.nativeValueCount,native);
    };
    std::array<decltype(modKey(p)),ModBayCount> mods;
    for (unsigned bay=0;bay<mods.size();++bay) mods[bay]=modKey(p.mod(bay));
    return std::make_pair(key,mods);
}

struct MoshCodec::Impl {
    AVCodecContext *encoder=nullptr, *parser=nullptr, *editor=nullptr, *decoder=nullptr;
    IsoMotionState *motion=iso_motion_create();
    struct RuntimeBay {
        std::unique_ptr<IsoScriptRuntime,decltype(&iso_script_destroy)> runtime{nullptr,iso_script_destroy};
        int id=0;
        uint32_t seed=0;
        uint64_t generation=0;
        void check(int status,const char* error) const {
            if (status>=0) return;
            const int cause = iso_script_failure(runtime.get());
            const auto* info=iso_script_info(id);
            const auto category = cause == ISO_SCRIPT_OUT_OF_MEMORY ? CpuError::Memory :
                                  cause == ISO_SCRIPT_EXCEPTION ? CpuError::Internal : CpuError::Mod;
            throw CodecFailure(category, std::string("Script ")+(info ? info->path : "initialization")+": "+error);
        }
        void prepare(unsigned bay, const ModSettings& mod, bool clean, bool detailed, bool reuse) {
            if (!mod.experiment) { runtime.reset(); id=0; return; }
            const bool reset=!runtime || id!=mod.experiment || seed!=mod.script.seed ||
                             generation!=mod.script.resetSerial || clean;
            if (!runtime) {
                runtime.reset(iso_script_create());
                if (!runtime) throw std::bad_alloc();
                iso_script_set_burst_stream(runtime.get(),bay);
            }
            id=mod.experiment;
            seed=mod.script.seed;
            generation=mod.script.resetSerial;
            if (!iso_script_info(id)) throw CodecFailure(CpuError::Mod, "Unknown experiment ID");
            iso_script_set_options(runtime.get(),detailed,reuse);
            char error[512]{};
            if (reset) check(iso_script_reset(runtime.get(),id,seed,error,sizeof(error)),error);
            check(iso_script_update(runtime.get(),&mod.script,error,sizeof(error)),error);
        }
    };
    std::array<RuntimeBay,ModBayCount> bays;
    IsoMoshMotion *selectedMotion=iso_mosh_motion_create();
    MoshDecoder selectedDecoder;
    AVCodecID codecId=AV_CODEC_ID_MPEG4;
    uint64_t featureMask=0;
    Frame yuv, parsed, edited, decoded;
    std::optional<Frame> bayMixFrame;
    Packet compressed, transplicated, playback, bloom;
    int width=0, height=0;
    MotionQuality motionQuality=MotionQuality::Full;
    CodecDetail codecDetail=CodecDetail::Full;
    uint64_t epoch=0, triggerSerial=0, resetSerial=0, freezeAllState=0, captureLoopState=0, playbackLoopState=0;
    uint64_t slicePressSerial=0; // Keep consumed presses across codec/format reopen.
    int64_t frameNumber=0;
    bool initialized=false, active=false, forceRecovery=true;
    bool needsBloomSeed=true, bloomActive=false, activeBeforeBloom=false;
    Behavior previousBehavior=Behavior::Continuous;
    double previousTime=0, lastFullRefresh=0;
    RefreshScheduler refreshScheduler;
    RefreshMaskAnalysis refreshMask;
    StaleRefresh staleRefresh;
    std::vector<uint8_t> staleIntraBlocks;
    SourceCutDetector cutDetector;
    std::optional<double> cutHandoffStart;
    double motionElapsedSeconds = -1; // Negative until the first eligible predictive frame.
    double motionThresholdSquared = -1; // Negative on frames between refresh opportunities.
    uint64_t motionRefreshedBlocks = 0; // The encoder is configured for a single thread.
    bool scriptFaulted=false;
    int faultWidth=0, faultHeight=0;
    uint64_t faultReset=0;
    decltype(faultRecoveryControls(Parameters{})) faultControls{};
    CpuError faultCategory = CpuError::None;
    std::string faultError;
    void* spareArena=nullptr;
    bool reuseArenas=true;

    static void* acquireArena(void* opaque,int large) {
        auto* self=static_cast<Impl*>(opaque);
        if(self->reuseArenas && self->spareArena) {
            auto* result=self->spareArena; self->spareArena=nullptr;
            return result;
        }
        return iso_feature_arena_create(self->reuseArenas ? 0 : large);
    }
    void releaseParsed(bool reuse) {
        auto* arena=parsed.p->jctx;
        parsed.p->jctx=nullptr;
        std::memset(parsed.p->ffedit_sd,0,sizeof(parsed.p->ffedit_sd));
        if(arena && reuse && iso_feature_arena_rewind(arena,8u*1024u*1024u)) {
            freeArena(spareArena); spareArena=arena;
        } else freeArena(arena);
        av_frame_unref(parsed.p);
    }


    Impl() { if (!motion || !selectedMotion) {
        iso_motion_destroy(motion);
        iso_mosh_motion_destroy(selectedMotion); throw std::bad_alloc();
    } }
    ~Impl() { close(); iso_motion_destroy(motion);
        iso_mosh_motion_destroy(selectedMotion); }

    void close(bool preserveMotionLoop=false) {
        bayMixFrame.reset();
        iso_motion_release_frame(parsed.p);
        av_frame_unref(parsed.p); av_frame_unref(edited.p); av_frame_unref(decoded.p);
        av_frame_unref(yuv.p);
        releaseTransplication(editor,true);
        freeArena(spareArena);
        avcodec_free_context(&encoder); avcodec_free_context(&parser);
        avcodec_free_context(&editor); avcodec_free_context(&decoder);
        av_packet_unref(compressed.p); av_packet_unref(transplicated.p);
        av_packet_unref(playback.p); av_packet_unref(bloom.p);
        iso_motion_clear(motion);
        if (!preserveMotionLoop) iso_mosh_motion_clear(selectedMotion);
        initialized=false; forceRecovery=true; needsBloomSeed=true; bloomActive=false; activeBeforeBloom=false;
        refreshScheduler.clear();
        refreshMask.clear();
        staleRefresh.clear();
        cutDetector.clear();
        cutHandoffStart.reset();
        frameNumber=0;
    }

    void prepareMotionRefresh(const Parameters& params, bool allowed, double frameSeconds) {
        motionRefreshedBlocks = 0;
        motionThresholdSquared = -1;
        const double sense = safe(params.motionSense, 0, 0, 1);
        if (!allowed || sense == 0) {
            motionElapsedSeconds = -1;
            return;
        }

        const double interval = safe(params.motionIntervalSeconds, 0, 0, 30);
        if (interval == 0 || motionElapsedSeconds < 0 || frameSeconds < 0) {
            motionElapsedSeconds = 0;
        } else {
            motionElapsedSeconds += frameSeconds;
            // Preserve the remainder at fractional frame rates, dropping missed ticks after stalls.
            const double ticks = std::floor(motionElapsedSeconds / interval + 1e-9);
            if (ticks < 1) return;
            motionElapsedSeconds = std::max(0.0, motionElapsedSeconds - ticks * interval);
        }
        const double speed = 0.5 * (1 - sense) * (1 - sense);
        const double displacement = speed * height * std::max(0.0, frameSeconds);
        motionThresholdSquared = std::max(1.0, displacement * displacement);
    }

    static int chooseBlock(void *opaque, int x, int y, int w, int h, int motionX, int motionY) {
        auto *self=static_cast<Impl*>(opaque);
        const size_t index=static_cast<size_t>(y)*w+x;
        const auto& mask=self->refreshScheduler.mask();
        if (x<0 || y<0 || x>=w || y>=h || index>=mask.size()) return 2;
        // ffgac's existing native MPEG candidate values: intra=1, inter=2.
        if (!self->refreshMask.allows(index)) return 2;
        if (mask[index]) return 1;
        if (self->motionThresholdSquared >= 0) {
            // Encoder search result is in whole pixels, before Core, Mods and Looper edits.
            const double magnitudeSquared = double(motionX) * motionX + double(motionY) * motionY;
            if (magnitudeSquared >= self->motionThresholdSquared) {
                ++self->motionRefreshedBlocks;
                return 1;
            }
        }
        return 2;
    }

    AVCodecContext *newDecoder(const AVCodec *codec, bool parseOnly,
                              uint64_t exportFeatures, uint64_t importFeatures,
                              uint64_t applyFeatures) {
        AVCodecContext *ctx=avcodec_alloc_context3(codec);
        if (!ctx) throw std::bad_alloc();
        ctx->thread_count=1;
        ctx->thread_type=FF_THREAD_SLICE;
        ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
        if (codec->id==AV_CODEC_ID_MPEG2VIDEO)
            ctx->strict_std_compliance=FF_COMPLIANCE_UNOFFICIAL;
        ctx->ffedit_export=exportFeatures;
        ctx->ffedit_import=importFeatures;
        ctx->ffedit_apply=applyFeatures;
        if (parseOnly) ctx->ffedit_flags=FFEDIT_FLAGS_PARSE_ONLY;
        // Core/Mods/Looper can intentionally move MPEG-2 predictions outside
        // the picture. Only the final decoder extends those reference edges;
        // source reconstruction and FFglitch's parse/edit contexts stay native.
        if (!parseOnly && codec->id==AV_CODEC_ID_MPEG2VIDEO)
            ctx->iso_mpeg2_edge_emulation=1;
        int status=avcodec_open2(ctx,codec,nullptr);
        if (status<0) { avcodec_free_context(&ctx); require(status,"Open experiment decoder", CpuError::Initialization); }
        return ctx;
    }

    void open(int w, int h, uint64_t newEpoch, const Parameters& params,
              bool preserveMotionLoop=false) {
        close(preserveMotionLoop); width=w; height=h; epoch=newEpoch;
        motionQuality=params.motionQuality; codecDetail=params.codecDetail;
        codecId=params.codec==Codec::MPEG2 ? AV_CODEC_ID_MPEG2VIDEO : AV_CODEC_ID_MPEG4;
        const AVCodec *enc=avcodec_find_encoder(codecId);
        const AVCodec *dec=avcodec_find_decoder(codecId);
        if (!enc || !dec) throw CodecFailure(CpuError::Initialization, "Pinned experiment codec unavailable");
        encoder=avcodec_alloc_context3(enc);
        if (!encoder) throw std::bad_alloc();
        encoder->width=w; encoder->height=h;
        encoder->pix_fmt=AV_PIX_FMT_YUV420P;
        encoder->time_base={1,60}; encoder->framerate={60,1};
        encoder->max_b_frames=0; encoder->gop_size=std::numeric_limits<int>::max();
        encoder->thread_count=1; encoder->thread_type=FF_THREAD_SLICE;
        encoder->flags |= AV_CODEC_FLAG_QSCALE;
        if (codecId==AV_CODEC_ID_MPEG2VIDEO) {
            // MPEG-2 otherwise queues one source frame even without B frames.
            // Both the internal encoder and all decoders must deliver immediately.
            encoder->flags |= AV_CODEC_FLAG_LOW_DELAY;
            // The internal pipeline supports the existing 4096/8192-side shapes;
            // MPEG-2's sequence extension carries the upper dimension bits.
            encoder->strict_std_compliance=FF_COMPLIANCE_UNOFFICIAL;
        }
        const int quantizer=codecDetail==CodecDetail::Low ? 16 : codecDetail==CodecDetail::Medium ? 8 : 4;
        encoder->global_quality=quantizer*FF_QP2LAMBDA;
        encoder->qmin=quantizer; encoder->qmax=quantizer;
        // me_range is in half-pixel units here. Full leaves all original search
        // defaults intact; the two cheaper modes limit source motion searches.
        // Fast additionally uses the narrowly scoped integer-pixel refinement
        // path in the bundled MPEG-4/MPEG-2 encoders (see patches/).
        if(motionQuality==MotionQuality::Balanced) encoder->me_range=64;
        if(motionQuality==MotionQuality::Fast) {
            encoder->me_range=16;
            encoder->me_subpel_quality=0;
        }
        encoder->mb_decision=FF_MB_DECISION_SIMPLE;
        encoder->color_range=AVCOL_RANGE_MPEG;
        encoder->colorspace=AVCOL_SPC_BT709;
        encoder->color_primaries=AVCOL_PRI_BT709;
        encoder->color_trc=AVCOL_TRC_BT709;
        encoder->ffedit_mb_type_callback=&chooseBlock;
        encoder->ffedit_mb_type_opaque=this;
        require(av_opt_set(encoder->priv_data,"mpv_flags","+forcemv+nopimb",0),"Force predictive vectors", CpuError::Initialization);
        require(av_opt_set_int(encoder->priv_data,"sc_threshold",std::numeric_limits<int>::max(),0),"Disable automatic source keyframes", CpuError::Initialization);
        // The pinned MPEG-2 encoder accepts f_code 1..5; MPEG-4 retains 6.
        require(av_opt_set(encoder->priv_data,"fcode",codecId==AV_CODEC_ID_MPEG2VIDEO ? "5" : "6",0),"Set motion-vector range", CpuError::Initialization);
        require(avcodec_open2(encoder,enc,nullptr),"Open experiment encoder", CpuError::Initialization);
        constexpr uint64_t mv=uint64_t{1}<<FFEDIT_FEAT_MV;
        featureMask=mv;
        parser=newDecoder(dec,true,featureMask | (uint64_t{1}<<FFEDIT_FEAT_INFO),0,0);
        parser->iso_acquire_json=&acquireArena; parser->iso_json_opaque=this;
        editor=newDecoder(dec,true,0,featureMask,featureMask|(uint64_t{1}<<FFEDIT_FEAT_LAST));
        decoder=newDecoder(dec,false,0,0,0);
        yuv.p->format=encoder->pix_fmt; yuv.p->width=w; yuv.p->height=h;
        require(av_frame_get_buffer(yuv.p,32),"Allocate source frame", CpuError::Initialization);
        refreshScheduler.resetForFrame(w,h);
        initialized=true;
    }

    bool encode(const FrameRequest& input, bool intra, double now, FrameResult& result) {
        bool suppressCutMotion;
        {
            StageTimer timer(input.profileStages,result.stages.inputMilliseconds);
            require(av_frame_make_writable(yuv.p),"Make source frame writable");
            if(input.inputLayout==InputLayout::Rgba8) {
                uint8_t* alpha=nullptr;
                if(input.gpuOutput && !input.rgbOnlyGpuOutput && active && !input.captureLease) {
                    result.alpha.resize(static_cast<size_t>(width)*height);
                    alpha=result.alpha.data();
                }
                rgbaToYuv420(input.rgba.data(),static_cast<std::ptrdiff_t>(width)*4,
                             yuv.p->data,yuv.p->linesize,width,height,alpha,width);
            } else {
                const size_t pixels=static_cast<size_t>(width)*height;
                const uint8_t* source[]={input.rgba.data(),input.rgba.data()+pixels,
                                         input.rgba.data()+pixels+pixels/4};
                for(int plane=0;plane<3;++plane) {
                    const int w=plane ? width/2 : width, h=plane ? height/2 : height;
                    for(int row=0;row<h;++row)
                        std::memcpy(yuv.p->data[plane]+static_cast<size_t>(row)*yuv.p->linesize[plane],
                                    source[plane]+static_cast<size_t>(row)*w,w);
                }
            }
        }
        {
            StageTimer timer(input.profileStages,result.stages.inputMilliseconds);
            RefreshSourceView source;
            source.width = width; source.height = height;
            for (int plane = 0; plane < 3; ++plane) {
                source.planes[plane] = yuv.p->data[plane];
                source.strides[plane] = yuv.p->linesize[plane];
            }
            refreshMask.prepare(source, input.params, active && !intra && !bloomActive);
            result.cutDetected = cutDetector.update(source, input.params.detectCut, input.params.cutSensitivity,
                intra || now < previousTime);
            suppressCutMotion = result.cutDetected && active && !intra && !bloomActive;
            // The refresh clock has already ticked. Ignore this one motion search
            // while leaving scheduled Blocks/Slice choices available to chooseBlock.
            if (suppressCutMotion) motionThresholdSquared = -1;
        }
        StageTimer timer(input.profileStages,result.stages.encodeMilliseconds);
        yuv.p->pts=frameNumber++;
        yuv.p->pict_type=intra ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_P;
        yuv.p->quality=encoder->global_quality;
        av_packet_unref(compressed.p);
        require(avcodec_send_frame(encoder,yuv.p),"Encode source frame", CpuError::Encoding);
        require(avcodec_receive_packet(encoder,compressed.p),"Receive low-delay encoded frame", CpuError::Encoding);
        compressed.p->pos=frameNumber;
        return suppressCutMotion && !(compressed.p->flags & AV_PKT_FLAG_KEY);
    }

    void processBays(const Parameters& params, FrameResult& result, bool needsTypedOutput) {
        const auto& order = BayRoutes[params.bayOrder < BayRoutes.size() ? params.bayOrder : 0].bays;
        std::array<RuntimeBay*, ModBayCount> activeBays{};
        size_t count = 0;
        for (unsigned index : order) {
            if (iso_script_needs_frame(bays[index].runtime.get()))
                activeBays[count++] = &bays[index];
        }
        if (!count) return;

        const float mix = safe(params.bayMix, 1, 0, 1);
        AVFrame* target = parsed.p;
        if (mix < 1) {
            // Mods read the input features and publish their edits into their own
            // arena. Keep the parsed frame alive while the chain borrows its input.
            if (!bayMixFrame) bayMixFrame.emplace();
            target = bayMixFrame->p;
            if (!target->jctx || !iso_feature_arena_rewind(target->jctx, 8u*1024u*1024u)) {
                iso_motion_release_frame(target);
                target->jctx = iso_feature_arena_create(0);
                if (!target->jctx) throw std::bad_alloc();
            }
            std::memcpy(target->ffedit_sd, parsed.p->ffedit_sd, sizeof(target->ffedit_sd));
        }

        for (size_t stage = 0; stage < count; ++stage) {
            RuntimeBay& bay = *activeBays[stage];
            char error[512]{};
            uint64_t changed = 0;
            bay.check(iso_script_edit_bay_frame(bay.runtime.get(), target, encoder->codec->name,
                                                 stage + 1 < count || needsTypedOutput, &changed, error, sizeof(error)), error);
            ++result.scriptCalls;
            result.scriptChangedValues += changed;
        }
        if (mix > 0 && mix < 1 && !iso_script_mix_chain(parsed.p, target, mix))
            throw CodecFailure(CpuError::Mod, "Cannot blend Mod bay motion-vector layout");
    }

    void rewrite(const FrameRequest& input, double now, double dt, bool changeMotion,
                 bool suppressCutMotion, bool discardEmission, FrameResult& result) {
        {
            StageTimer timer(input.profileStages,result.stages.parseMilliseconds);
            reuseArenas=input.optimizations.reuseFeatureArenas;
            if(!reuseArenas) freeArena(spareArena);
            releaseParsed(reuseArenas);
            av_frame_unref(edited.p);
            parser->ffedit_export=featureMask | (input.optimizations.compactInfo ? 0 : (uint64_t{1}<<FFEDIT_FEAT_INFO));
            parser->iso_track_intra_blocks=input.optimizations.compactInfo;
            require(avcodec_send_packet(parser,compressed.p),"Parse source bitstream");
            require(avcodec_receive_frame(parser,parsed.p),"Export compressed motion vectors");
            if (suppressCutMotion)
                result.editedVectors = iso_mosh_motion_suppress_cut(selectedMotion, parsed.p);
        }
        const auto& route = SignalRoutes[input.params.signalOrder < SignalRoutes.size() ? input.params.signalOrder : 0].stages;
        const bool driftFirst = route.front() == SignalStage::Drift;
        const bool looperLast = route.back() == SignalStage::Looper;
        IsoMotionOptions opts{};
        {
            StageTimer timer(input.profileStages,result.stages.motionMilliseconds);
            const bool eligible = changeMotion && !bloomActive && now >= previousTime &&
                                  !(compressed.p->flags & AV_PKT_FLAG_KEY);
            const double seconds = input.params.detectCut
                ? safe(input.params.motionHandoffSeconds, 0, 0, MaxMotionHandoffSeconds) : 0;
            if (!iso_mosh_motion_handoff(selectedMotion, eligible ? parsed.p : nullptr,
                                         now, seconds, suppressCutMotion, &result.editedVectors))
                throw CodecFailure(CpuError::Memory, "Cannot allocate motion handoff field");
            opts.amount=changeMotion ? safe(input.params.motionAmount,1.5f,-8,8) : 1;
            opts.hold=changeMotion ? safe(input.params.motionHold,0.35f,0,1) : 0;
            opts.density=changeMotion ? safe(input.params.density,1,0,1) : 0;
            opts.freeze=changeMotion && input.params.freezeMotion;
            opts.delta_seconds=dt;
            // A leading Drift shares the core pass, preserving its original single rounding.
            if (!driftFirst) result.editedVectors += iso_motion_edit(motion,parsed.p,&opts);
            opts.drift_x_pixels=changeMotion ? safe(input.params.driftX,0,-2,2)*width*dt : 0;
            opts.drift_y_pixels=changeMotion ? safe(input.params.driftY,0,-2,2)*height*dt : 0;
            // Exponential scale makes the intended rate independent of frame time.
            // Backward sampling uses the inverse scale: positive speed expands.
            constexpr double ln2=0.6931471805599453094;
            opts.scale_x_step=changeMotion ? std::expm1(-safe(input.params.scaleDriftX,0,-4,4)*ln2*dt) : 0;
            opts.scale_y_step=changeMotion ? std::expm1(-safe(input.params.scaleDriftY,0,-4,4)*ln2*dt) : 0;
            // Capture rows are bottom-up. Positive visual clockwise rotation uses
            // counterclockwise backward sampling. Compute trig once per frame.
            constexpr double radiansPerDegree=0.01745329251994329577;
            const double angle=changeMotion ? safe(input.params.rotationDegreesPerSecond,0,-360,360)*radiansPerDegree*dt : 0;
            opts.rotation_cos_minus_one=std::cos(angle)-1.0;
            opts.rotation_sin=std::sin(angle);
            opts.image_width=width; opts.image_height=height;
            opts.anchor_x_pixels=(1.0 + safe(input.params.driftAnchorX,0,-1,1)) * (0.5 * width);
            opts.anchor_y_pixels=(1.0 + safe(input.params.driftAnchorY,0,-1,1)) * (0.5 * height);
            if (driftFirst) result.editedVectors += iso_motion_edit(motion,parsed.p,&opts);
        }
        const bool driftActive = opts.density > 0 && (opts.drift_x_pixels || opts.drift_y_pixels ||
            opts.scale_x_step || opts.scale_y_step || opts.rotation_sin || opts.rotation_cos_minus_one);
        const auto& controls = input.params.mosh;
        const bool geometryActive = controls.motionGrid > 1 || controls.motionStep > 0 || controls.deadZone > 0;
        bool loopPending = true;
        bool driftPending = !driftFirst && driftActive;
        for (SignalStage stage : route) {
            switch (stage) {
            case SignalStage::Drift:
                if (driftPending) {
                    StageTimer timer(input.profileStages,result.stages.motionMilliseconds);
                    result.editedVectors += iso_motion_drift(parsed.p,&opts);
                    driftPending = false;
                }
                break;
            case SignalStage::Mods:
                if (changeMotion) {
                    StageTimer timer(input.profileStages,result.stages.scriptMilliseconds);
                    const bool needsTypedOutput = driftPending || geometryActive ||
                        (loopPending && iso_mosh_motion_needs_loop_field(selectedMotion));
                    processBays(input.params,result,needsTypedOutput);
                }
                break;
            case SignalStage::Looper:
                // Capture the incoming forward field before blending any recorded donor.
                if (!iso_mosh_motion_capture(selectedMotion,parsed.p))
                    throw CodecFailure(CpuError::Memory, "Cannot record motion donor");
                if (changeMotion) result.editedVectors += looperLast
                    ? iso_mosh_motion_apply(selectedMotion,parsed.p) : iso_mosh_motion_play(selectedMotion,parsed.p);
                loopPending = false;
                break;
            }
        }
        if (changeMotion && !looperLast && geometryActive)
            result.editedVectors += iso_mosh_motion_finish(selectedMotion,parsed.p);
        // Always emit key/reference packets through the established writer so
        // reference headers follow the original path. Only predictive packets
        // can omit unused/unchanged bytes. Detailed diagnostics also retain full
        // emission for the original packet counters.
        bool modsCouldWrite=false;
        for (unsigned bay=0;changeMotion && input.params.bayMix != 0 && bay<ModBayCount;++bay) {
            const auto& mod=input.params.mod(bay);
            if (mod.experiment && (!mod.script.deactivated || mod.script.triggerHeld)) modsCouldWrite=true;
        }
        const bool skipEmission=input.optimizations.selectiveEmission && !input.detailedDiagnostics &&
            !(compressed.p->flags & AV_PKT_FLAG_KEY) &&
            (discardEmission || (!modsCouldWrite && result.editedVectors==0));
        const auto growsBefore=editor->iso_xp_grows;
        {
            StageTimer timer(input.profileStages,result.stages.rewriteMilliseconds);
            iso_motion_attach(compressed.p,parsed.p);
            editor->iso_reuse_transplicate=input.optimizations.reusePacketBuffers;
            releaseTransplication(editor);
            editor->ffedit_apply=skipEmission ? 0 : featureMask|(uint64_t{1}<<FFEDIT_FEAT_LAST);
            // Imports and parsing continue even when emitted bytes are unused:
            // temporal headers, predictors, scripts and source history advance.
            require(avcodec_send_packet(editor,compressed.p),"Import edited motion syntax");
            require(avcodec_receive_frame(editor,edited.p),"Rewrite/advance compressed bitstream");
        }
        result.stages.packetScratchGrowths=editor->iso_xp_grows-growsBefore;
        result.stages.packetScratchCapacity=editor->iso_xp_capacity;
        StageTimer timer(input.profileStages,result.stages.packetMilliseconds);
        av_packet_unref(transplicated.p);
        // FFglitch's packet-property copier carries raw JSON pointers. Remove
        // those before referring the original packet or freeing its arena.
        std::memset(compressed.p->ffedit_sd,0,sizeof(compressed.p->ffedit_sd));
        compressed.p->jctx=nullptr;
        if(skipEmission) {
            require(av_packet_ref(transplicated.p,compressed.p),"Reference unchanged source packet");
            ++result.stages.emissionSkips;
        } else {
            if (editor->nb_ffe_xp_packets!=1 || !editor->ffe_xp_packets[0].data)
                throw CodecFailure(CpuError::Frame, "FFglitch did not return exactly one rewritten packet");
            auto& xp=editor->ffe_xp_packets[0];
            if (!xp.o_size || xp.o_size>static_cast<size_t>(std::numeric_limits<int>::max()-AV_INPUT_BUFFER_PADDING_SIZE))
                throw CodecFailure(CpuError::Frame, "Invalid rewritten packet size");
            result.stages.packetCopies=1; result.stages.packetBytesCopied=xp.o_size;
            if(input.detailedDiagnostics)
                result.editedPackets=(xp.o_size!=static_cast<size_t>(compressed.p->size) ||
                    std::memcmp(xp.data,compressed.p->data,xp.o_size)!=0) ? 1 : 0;
            if(input.optimizations.transferPacketOwnership) {
                // Producer includes zeroed AV_INPUT_BUFFER_PADDING_SIZE bytes.
                require(av_packet_from_data(transplicated.p,xp.data,static_cast<int>(xp.o_size)),
                        "Own rewritten packet");
                xp.data=nullptr;
            } else {
                require(av_new_packet(transplicated.p,static_cast<int>(xp.o_size)),"Allocate rewritten packet");
                std::memcpy(transplicated.p->data,xp.data,xp.o_size);
                ++result.stages.packetCopies; result.stages.packetBytesCopied+=xp.o_size;
            }
            transplicated.p->pts=compressed.p->pts; transplicated.p->dts=compressed.p->dts;
            transplicated.p->flags=compressed.p->flags;
            transplicated.p->duration=compressed.p->duration;
        }
        releaseTransplication(editor);
    }

    float cutResidualGain(const Parameters& params, bool cut, bool predictive, double now) {
        if (!params.detectCut || !active || bloomActive || !predictive || now < previousTime) {
            cutHandoffStart.reset();
            return 1.0f;
        }
        const float duration = safe(params.cutHandoffSeconds, DefaultCutHandoffSeconds, 0, MaxCutHandoffSeconds);
        if (cut) {
            if (duration > 0) cutHandoffStart = now;
            else cutHandoffStart.reset();
            return 0.0f;
        }
        if (!cutHandoffStart) return 1.0f;
        const double elapsed = now - *cutHandoffStart;
        if (elapsed >= duration) {
            cutHandoffStart.reset();
            return 1.0f;
        }
        return static_cast<float>(elapsed / duration);
    }

    void decodePacket(const AVPacket *packet, const FrameRequest& input, FrameResult& result, double now) {
        {
            StageTimer timer(input.profileStages,result.stages.decodeMilliseconds);
            auto frameControls = input.params.mosh;
            const float gain = cutResidualGain(input.params, result.cutDetected, !(packet->flags & AV_PKT_FLAG_KEY), now);
            result.residualSuppressed = gain < 1.0f;
            frameControls.residualAmount *= gain;
            selectedDecoder.configure(frameControls,width,height,active);
            selectedDecoder.attach(decoder);
            // This decoder holds the displayed mosh history. Advance it on the
            // chosen packet; clocks, the encoder and packet edits advance once.
            const int passes = active && !(packet->flags & AV_PKT_FLAG_KEY)
                ? std::clamp(input.params.passes, 1, iso::MaxPasses) : 1;
            for (int pass = 0; pass < passes; ++pass) {
                av_frame_unref(decoded.p);
                require(avcodec_send_packet(decoder,packet),"Decode rewritten/replayed packet", CpuError::Decoding);
                require(avcodec_receive_frame(decoder,decoded.p),"Receive datamoshed frame", CpuError::Decoding);
            }
            if (decoded.p->width!=width || decoded.p->height!=height)
                throw CodecFailure(CpuError::Decoding, "Unexpected decoded frame format");
            if(decoded.p->format!=AV_PIX_FMT_YUV420P)
                throw CodecFailure(CpuError::Decoding, "Unsupported MPEG reconstruction format");
        }
        StageTimer timer(input.profileStages,result.stages.outputMilliseconds);
        if (active && !bloomActive && safe(input.params.staleThreshold,0,0,1) > 0) {
            RefreshSourceView source;
            source.width = width; source.height = height;
            StaleYuvFrame wet;
            wet.width = width; wet.height = height;
            staleIntraBlocks.resize(size_t((width + 15) / 16) * ((height + 15) / 16));
            if (!iso_decoder_reference_info(decoder, decoded.p, staleIntraBlocks.data(), staleIntraBlocks.size(),
                                            &wet.codedWidth, &wet.codedHeight))
                throw CodecFailure(CpuError::Decoding, "Stale Refresh requires the current writable codec reference");
            for (int plane = 0; plane < 3; ++plane) {
                source.planes[plane] = yuv.p->data[plane]; source.strides[plane] = yuv.p->linesize[plane];
                wet.planes[plane] = decoded.p->data[plane]; wet.strides[plane] = decoded.p->linesize[plane];
            }
            // This single-thread decoder has not published this completed frame
            // yet. Its ref-counted image is deliberately shared with the next
            // prediction; make_writable would detach it and resurrect old mosh.
            staleRefresh.apply(source, wet, input.params, now, true, (packet->flags & AV_PKT_FLAG_KEY) != 0,
                               refreshMask, staleIntraBlocks.data());
        } else staleRefresh.clear();
        if (active && input.gpuOutput) {
            if(!result.yuv.owner || result.yuv.owner.use_count()!=1) {
                AVFrame* descriptor=av_frame_alloc();
                if(!descriptor) throw std::bad_alloc();
                result.yuv.owner=std::shared_ptr<void>(descriptor,[](void* frame) {
                    auto* typed=static_cast<AVFrame*>(frame); av_frame_free(&typed);
                });
            }
            auto* destination=static_cast<AVFrame*>(result.yuv.owner.get());
            av_frame_unref(destination);
            if(decoded.p->buf[0]) av_frame_move_ref(destination,decoded.p);
            else require(av_frame_ref(destination,decoded.p),"Own non-reference-counted decoded frame");
            result.yuv.unrefImage=[](void* frame) { av_frame_unref(static_cast<AVFrame*>(frame)); };
            result.yuv.width=width; result.yuv.height=height;
            for(int p=0;p<3;++p) {
                result.yuv.planes[p]=destination->data[p]; result.yuv.strides[p]=destination->linesize[p];
            }
            result.payloadKind=input.rgbOnlyGpuOutput ? PayloadKind::Yuv420Rgb : PayloadKind::Yuv420;
            // RGB-only output is independent of any idle snapshot. Releasing
            // that request's lease here avoids retaining an unused GPU image.
            if(!input.rgbOnlyGpuOutput) result.captureLease=input.captureLease;
        } else if (active) {
            result.wetRgba.resize(static_cast<size_t>(width)*height*4);
            const uint8_t* planes[] = {decoded.p->data[0],decoded.p->data[1],decoded.p->data[2]};
            yuv420ToRgba(planes,decoded.p->linesize,result.wetRgba.data(),
                         static_cast<std::ptrdiff_t>(width)*4,width,height,
                         input.rgba.data(),static_cast<std::ptrdiff_t>(width)*4);
        } else if(input.gpuOutput && input.captureLease && input.captureLease->fullRgba) {
            result.payloadKind=PayloadKind::CapturedRgba;
            result.captureLease=input.captureLease;
        } else if(input.inputLayout==InputLayout::Yuv420) {
            throw CodecFailure(CpuError::InvalidInput, "Idle planar input requires a full captured-RGBA lease");
        }
        // Every packet is decoded while idle, preserving the reference chain.
    }

    void process(const FrameRequest& input, FrameResult& result) {
        const auto start=std::chrono::steady_clock::now();
        result.resetFor(input);
        try {
            if(scriptFaulted && input.resetSerial==faultReset &&
               input.width==faultWidth && input.height==faultHeight &&
               faultControls==faultRecoveryControls(input.params)) {
                result.fail(faultCategory, faultError.c_str());
                result.processingMilliseconds=std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-start).count();
                return;
            }
            scriptFaulted=false;
            if (const char* error = exactWorkingSizeError(input.width, input.height, input.params.codec))
                throw CodecFailure(CpuError::InvalidInput, error);
            if (input.rgba.size()!=static_cast<size_t>(input.width)*input.height*
                    (input.inputLayout==InputLayout::Rgba8 ? 4 : 3)/
                    (input.inputLayout==InputLayout::Rgba8 ? 1 : 2))
                throw CodecFailure(CpuError::InvalidInput, "Codec input must contain complete packed RGBA/YUV420 rows");
            if(input.inputLayout!=InputLayout::Rgba8 && input.inputLayout!=InputLayout::Yuv420)
                throw CodecFailure(CpuError::InvalidInput, "Unknown codec input layout");
            if(input.rgbOnlyGpuOutput && !input.gpuOutput)
                throw CodecFailure(CpuError::InvalidInput, "RGB-only GPU output requires the GPU output backend");
            if(input.inputLayout==InputLayout::Yuv420 && (!input.gpuOutput ||
               (!input.rgbOnlyGpuOutput && !input.captureLease)))
                throw CodecFailure(CpuError::InvalidInput, "Planar input requires RGB-only GPU output or a matching capture lease");
            // A CPU-owned planar request already carries its serial and format
            // epoch; a GPU lease is needed only when pixels must be retained.
            // On Trigger may become idle on this request, including event edges.
            if(input.rgbOnlyGpuOutput && input.inputLayout==InputLayout::Yuv420 &&
               input.params.behavior==Behavior::OnTrigger &&
               (!input.captureLease || !input.captureLease->fullRgba))
                throw CodecFailure(CpuError::InvalidInput, "On Trigger planar input requires a full idle capture");
            if(input.captureLease && (input.captureLease->formatEpoch!=input.formatEpoch ||
               input.captureLease->captureSerial!=input.serial))
                throw CodecFailure(CpuError::InvalidInput, "Capture lease does not identify this input frame");
            reuseArenas=input.optimizations.reuseFeatureArenas;
            const bool formatFresh=!initialized || width!=input.width || height!=input.height || epoch!=input.formatEpoch;
            const bool qualityChanged=motionQuality!=input.params.motionQuality || codecDetail!=input.params.codecDetail;
            const AVCodecID requestedCodec=input.params.codec==Codec::MPEG2 ? AV_CODEC_ID_MPEG2VIDEO : AV_CODEC_ID_MPEG4;
            const bool codecChanged=codecId!=requestedCodec;
            const bool fresh=formatFresh || qualityChanged || codecChanged;
            const auto* handoff=formatFresh&&input.initialControlState.valid?&input.initialControlState:nullptr;
            const bool controlFormatFresh=handoff?(handoff->width!=input.width||handoff->height!=input.height):formatFresh;
            const bool controlQualityChanged=handoff?(handoff->motionQuality!=input.params.motionQuality||handoff->codecDetail!=input.params.codecDetail):qualityChanged;
            const bool controlCodecChanged=handoff?handoff->codec!=input.params.codec:codecChanged;
            const bool controlFresh=controlFormatFresh||controlQualityChanged||controlCodecChanged;
            const bool wasActive=handoff?handoff->active:active;
            const bool wasBloomActive=handoff?handoff->freezeActive:bloomActive;
            const bool wasActiveBeforeBloom=handoff?handoff->activeBeforeFreeze:activeBeforeBloom;
            // Both codecs use the same progressive half-pixel 16x16 motion grid.
            // Keep vector recordings/playheads across a same-format codec switch;
            // compressed references and frozen packets must always be discarded.
            if (fresh) open(input.width,input.height,input.formatEpoch,input.params,codecChanged && !formatFresh);
            // A new engine starts a clean codec reference, but its scalar
            // control history resumes at the last accepted source-engine frame.
            // Current/coalesced event edges are then applied in the usual order.
            if(handoff){
                active=handoff->active;bloomActive=handoff->freezeActive;activeBeforeBloom=handoff->activeBeforeFreeze;
                previousBehavior=handoff->behavior;triggerSerial=handoff->triggerSerial;resetSerial=handoff->resetSerial;
                freezeAllState=handoff->freezeAllState;captureLoopState=handoff->captureLoopState;
                playbackLoopState=handoff->playbackLoopState;slicePressSerial=handoff->slicePressSerial;
            }
            const double now=std::isfinite(input.timestampSeconds) ? input.timestampSeconds : frameNumber/60.0;
            double dt=fresh ? 1.0/30.0 : std::clamp(now-previousTime,1.0/240.0,0.25);
            // The interval since the previous held frame belongs to the hold,
            // including its final release/cancellation step. Preserve the time
            // remaining before Frame refresh; do not clamp long held gaps to dt.
            if (!fresh && bloomActive) lastFullRefresh+=std::max(0.0,now-previousTime);
            bool trigger=input.triggerSerial!=triggerSerial;
            bool reset=input.resetSerial!=resetSerial;
            const bool legacyHandoff=formatFresh&&input.initialActive>=0&&!handoff;
            if (legacyHandoff) trigger=reset=false;
            triggerSerial=input.triggerSerial; resetSerial=input.resetSerial;
            bool clean=forceRecovery || fresh;
            if (controlFresh || input.params.behavior!=previousBehavior) {
                // A codec/quality restart refreshes the codec reference without
                // stopping a previously triggered mosh or activating idle input.
                active=!controlFormatFresh && (controlQualityChanged || controlCodecChanged) && input.params.behavior==previousBehavior
                    ? (controlCodecChanged && wasBloomActive ? wasActiveBeforeBloom : wasActive)
                    : input.params.behavior==Behavior::Continuous;
                bloomActive=false;
                clean=true;
            }
            if (legacyHandoff) active=input.initialActive != 0;
            const bool freezeChanged=input.params.freezeAllState!=freezeAllState;
            const bool held=(input.params.freezeAllState & 1u)!=0;
            freezeAllState=input.params.freezeAllState;
            if (trigger && !reset) {
                active=true;
                bloomActive=false;
                needsBloomSeed=true;
                av_packet_unref(bloom.p);
            }
            // A release stops replay on this worker step. A new held generation
            // captures again, even if an intervening release frame was dropped.
            if ((freezeChanged || (!controlFormatFresh && controlCodecChanged && held && wasBloomActive && !trigger)) && !reset) {
                if (held) {
                    // A release/repress may be coalesced into a newer held token.
                    // Recapture the packet without mistaking temporary activation
                    // from an idle hold for a prior Trigger Mosh activation.
                    if (!bloomActive) activeBeforeBloom=active;
                    active=true;
                    bloomActive=true;
                } else if (bloomActive) {
                    bloomActive=false;
                    active=activeBeforeBloom;
                    if (!active) clean=true;
                }
                needsBloomSeed=true;
                av_packet_unref(bloom.p);
            }
            const bool loopPressed=iso_mosh_loop_press(input.params.mosh.captureLoopState)!=
                iso_mosh_loop_press(captureLoopState);
            captureLoopState=input.params.mosh.captureLoopState;
            const bool playbackChanged=input.params.mosh.playbackLoopState!=playbackLoopState;
            playbackLoopState=input.params.mosh.playbackLoopState;
            const bool startPlayback=playbackChanged && (playbackLoopState & 1u) &&
                iso_mosh_motion_recorded(selectedMotion)>0;
            if ((loopPressed || startPlayback) && !reset) {
                // Start immediately from the existing decoder reference, even
                // in idle On Trigger. Release resumes live motion without
                // deactivating or cleaning the image accumulated by the hold.
                active=true;
                bloomActive=false;
                needsBloomSeed=true;
                av_packet_unref(bloom.p);
            }
            if (reset) {
                clean=true; active=input.triggerAfterReset || input.params.behavior==Behavior::Continuous;
                bloomActive=false;
                iso_mosh_motion_reset(selectedMotion,input.params.mosh.captureLoopState,input.params.mosh.playbackLoopState,
                                      true,input.params.mosh.captureOnlyState);
            }
            if (input.params.resetCrossfade && bloomActive) {
                bloomActive = false;
                needsBloomSeed = true;
                av_packet_unref(bloom.p);
            }
            const float refresh=safe(input.params.refreshInterval,0,0,120);
            // Periodic refresh must not impose a hidden timeout on a held freeze.
            if (!input.params.resetCrossfade && active && !bloomActive && refresh>0 && now-lastFullRefresh>=refresh) clean=true;
            if (clean) {
                if(input.optimizations.reuseMotionHistory) iso_motion_invalidate(motion);
                else iso_motion_clear(motion);
                av_packet_unref(bloom.p); needsBloomSeed=true;
                lastFullRefresh=now;
            }
            // Every current script edits the codec's progressive motion-vector stream.
            // Its private runtime can restart on the existing predictive reference.
            for (unsigned bay=0;bay<ModBayCount;++bay)
                bays[bay].prepare(bay,input.params.mod(bay),clean || fresh,input.detailedDiagnostics,reuseArenas);
            const bool intra=clean;
            const uint64_t slicePress=input.params.sliceTriggerState >> 1;
            const bool newSlicePress=slicePress!=slicePressSerial && slicePress!=0;
            slicePressSerial=slicePress;
            const bool refreshEnabled=active;
            if (reset || !refreshEnabled) refreshScheduler.cancelManual();
            refreshScheduler.prepare(safe(input.params.sliceRefreshSeconds,0,0,12),safe(input.params.randomRefresh,0,0,1),dt,
                input.params.refreshPattern,input.params.patternDirection,refreshEnabled && !intra && !bloomActive,
                input.params.sliceTriggerMode, newSlicePress && refreshEnabled && !reset,
                (input.params.sliceTriggerState & 1u)!=0 && refreshEnabled,
                safe(input.params.sliceOffset,0,0,1),safe(input.params.sliceDelaySeconds,1,0,12),
                false, &input.params.sliceTurns);
            if(!iso_mosh_motion_prepare(selectedMotion,&input.params.mosh,width,height,active))
                throw CodecFailure(CpuError::InvalidInput, "Cannot prepare motion donor/geometry");
            prepareMotionRefresh(input.params, refreshEnabled && !intra && !bloomActive, now - previousTime);
            const bool suppressCutMotion = encode(input,intra,now,result);
            result.motionRefreshedBlocks = motionRefreshedBlocks;
            const bool discardEmission=bloomActive && !clean && !needsBloomSeed && bloom.p->data &&
                !(compressed.p->flags & AV_PKT_FLAG_KEY);
            rewrite(input,now,dt,active && !clean,suppressCutMotion,discardEmission,result);
            bool key=(transplicated.p->flags & AV_PKT_FLAG_KEY)!=0;
            if (clean && !key) throw CodecFailure(CpuError::Encoding, "Clean reference request did not produce an I frame");
            result.refreshedBlocks=key ? 0 : input.optimizations.compactInfo ?
                parser->iso_intra_blocks : iso_motion_count_intra(parsed.p);
            const AVPacket *chosen=transplicated.p;
            if (bloomActive && !clean && !key) {
                if (needsBloomSeed || !bloom.p->data) {
                    av_packet_unref(bloom.p);
                    require(av_packet_ref(bloom.p,transplicated.p),"Capture predictive packet");
                    needsBloomSeed=false;
                } else {
                    av_packet_unref(playback.p);
                    require(av_packet_ref(playback.p,bloom.p),"Replay predictive packet");
                    playback.p->pts=transplicated.p->pts; playback.p->dts=transplicated.p->dts;
                    chosen=playback.p; result.repeatedPackets=1;
                }
            }
            decodePacket(chosen,input,result,now);
            previousTime=now;
            previousBehavior=input.params.behavior;
            forceRecovery=false;
            result.valid=true; result.active=active; result.cleanReference=clean;
            auto& control=result.controlState;control.valid=true;
            control.active=active;control.freezeActive=bloomActive;control.activeBeforeFreeze=activeBeforeBloom;
            control.width=width;control.height=height;control.behavior=previousBehavior;control.codec=input.params.codec;
            control.motionQuality=motionQuality;control.codecDetail=codecDetail;control.triggerSerial=triggerSerial;control.resetSerial=resetSerial;
            control.freezeAllState=freezeAllState;control.captureLoopState=captureLoopState;
            control.playbackLoopState=playbackLoopState;control.slicePressSerial=slicePressSerial;
        } catch (const CodecFailure& e) {
            result.fail(e.category, e.what());
        } catch (const std::bad_alloc&) {
            result.fail(CpuError::Memory, "Memory allocation failed");
        } catch (const std::exception& e) {
            result.fail(CpuError::Internal, e.what());
        } catch (...) {
            result.fail(CpuError::Internal, "Unknown codec failure");
        }
        if (!result.valid) close();
        if(!result.valid && input.params.hasActiveMod()) {
            scriptFaulted=true;
            faultReset=input.resetSerial;
            faultWidth=input.width; faultHeight=input.height;
            faultCategory=result.failure;
            try { faultError=result.error; } catch (const std::bad_alloc&) { faultError.clear(); }
            faultControls=faultRecoveryControls(input.params);
        }
        result.processingMilliseconds=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start).count();
    }
};

MoshCodec::MoshCodec():impl_(std::make_unique<Impl>()) {}
MoshCodec::~MoshCodec()=default;
FrameResult MoshCodec::process(const FrameRequest& input) {
    FrameResult result;
    impl_->process(input,result);
    if (result.valid && !result.active && result.payloadKind==PayloadKind::Rgba8) result.wetRgba=input.rgba;
    return result;
}
void MoshCodec::process(FrameRequest& input, FrameResult& result) {
    impl_->process(input,result);
    if (result.valid && !result.active && result.payloadKind==PayloadKind::Rgba8) result.wetRgba.swap(input.rgba);
}
}

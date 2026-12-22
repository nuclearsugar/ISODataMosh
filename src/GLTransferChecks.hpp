#pragma once
#include "FFGLSDK.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdint>

namespace iso {
// Owned by one FFGL instance, used only by its render callbacks. A pending
// error belongs to the current context. Its producer cannot be inferred.
class GLTransferChecks {
    using Clock = std::chrono::steady_clock;
    struct Fault {
        const char* stage = nullptr;
        GLenum code = 0, status = 0;
        unsigned long long total = 0, suppressed = 0;
        Clock::time_point emitted{}, last{};
    };
    std::array<Fault, 24> faults_{};
    unsigned long long instance_ = 0, callback_ = 0, epoch_ = 0;
    unsigned sourceW_ = 0, sourceH_ = 0;
    int width_ = 0, height_ = 0, codec_ = -1;
    bool compute_ = false, active_ = false;

    void emit(const Fault& f, const char* event) const {
        GLint read = -1, draw = -1, pack = -1, unpack = -1;
        // Only query bindings on a fault that will actually be printed.
        if (f.code != 0x0507 && f.code != GL_OUT_OF_MEMORY && event[0] == 'f') {
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
            glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
        }
        char line[512];
        std::snprintf(line, sizeof(line),
            "ISO DataMosh GL event=%s stage=%s code=%u status=0x%04x instance=%llu callback=%llu "
            "source=%ux%u engine=%dx%d route=%s codec=%d epoch=%llu read=%d draw=%d pack=%d unpack=%d "
            "total=%llu suppressed=%llu", event, f.stage, unsigned(f.code), unsigned(f.status),
            instance_, callback_, sourceW_, sourceH_, width_, height_, compute_ ? "gpu" : "cpu",
            codec_, epoch_, read, draw, pack, unpack, f.total, f.suppressed);
        FFGLLog::LogToHost(line);
    }
    void fault(const char* stage, GLenum code, GLenum status = 0) {
        const auto now = Clock::now();
        Fault* empty = nullptr;
        for (auto& f : faults_) {
            if (!f.stage) { if (!empty) empty = &f; continue; }
            if (f.code != code || f.status != status || std::strcmp(f.stage,stage)) continue;
            ++f.total;
            f.last = now;
            if (now - f.emitted < std::chrono::seconds(1)) { ++f.suppressed; return; }
            emit(f,"fault");
            f.emitted = now;
            f.suppressed = 0;
            return;
        }
        // Never evict a noisy key and thereby restart its rate limit.
        if (!empty) return;
        active_ = true;
        *empty = {stage,code,status,1,0,now,now};
        emit(*empty,"fault");
    }
public:
    void reset() {
        static std::atomic<unsigned> ids{0};
        *this = {};
        instance_ = ++ids;
    }
    void format(int w, int h, bool compute, int codec, std::uint64_t epoch) {
        width_ = w; height_ = h; compute_ = compute; codec_ = codec; epoch_ = epoch;
    }
    GLenum check(const char* stage) {
        GLenum first = GL_NO_ERROR;
        for (int i = 0; i < 16; ++i) {
            const GLenum code = glGetError();
            if (code == GL_NO_ERROR) return first;
            if (!first || code == GL_OUT_OF_MEMORY || code == 0x0507) first = code;
            fault(stage, code);
        }
        // A broken context must never turn error collection into a wait.
        return 0x0507; // GL_CONTEXT_LOST is absent from older SDKs.
    }
    bool begin(unsigned w, unsigned h) {
        ++callback_;
        sourceW_ = w; sourceH_ = h;
        const GLenum code = check("entry");
        return code != GL_OUT_OF_MEMORY && code != 0x0507;
    }
    bool complete(GLenum target, const char* stage) {
        // An unsuccessful bind leaves the old (possibly complete) FBO bound.
        if (check(stage)) return false;
        const GLenum status = glCheckFramebufferStatus(target);
        if (check(stage)) return false;
        if (status == GL_FRAMEBUFFER_COMPLETE) return true;
        fault(stage, GL_NO_ERROR, status);
        return false;
    }
    void finish(bool teardown = false) {
        if (!active_) return;
        const auto now = Clock::now();
        active_ = false;
        for (auto& f : faults_) {
            if (!f.stage) continue;
            if (!teardown && now - f.last < std::chrono::seconds(1)) { active_ = true; continue; }
            emit(f, teardown ? "summary" : "recovered");
            f = {};
        }
    }
    // Declare before the GL state guard. Early exits also check the restore.
    struct Exit {
        GLTransferChecks& checks;
        bool teardown = false;
        ~Exit() {
            checks.check("restore");
            if (teardown) checks.finish(true);
        }
    };
};
}

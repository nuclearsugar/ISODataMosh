// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace iso {
// Each engine owns its state. A scoped pointer lets the embedded codec code
// report its actual decisions without depending on FFGL or changing its C ABI.
// No worker ever calls into the host. Standalone shader tools keep stderr.
class GpuOptimizationLog {
    struct Choice { std::string last, rejected; };
    std::map<std::string, Choice> choices_;
    std::vector<std::string> events_;
    int codec_ = -1;
    const char* route_ = "";
    inline static thread_local GpuOptimizationLog* current_ = nullptr;
    static std::string line(const char* text) {
        char value[384]{};
        std::snprintf(value, sizeof(value), "%s", text ? text : "");
        for (char& c : value) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        return value;
    }
public:
    class Scope {
        GpuOptimizationLog* previous_;
    public:
        explicit Scope(GpuOptimizationLog& log) noexcept : previous_(current_) { current_ = &log; }
        Scope(const Scope&) = delete;
        ~Scope() { current_ = previous_; }
    };
    void initialize(const char* route, int codec) noexcept {
        route_ = route;
        if (codec_ == codec) return;
        codec_ = codec;
        // A codec change activates a different set of kernels. Keep common
        // refresh choices across switches, resizes and quality changes.
        for (auto it = choices_.begin(); it != choices_.end(); ) {
            if (it->first.compare(0, 5, "MPEG-") == 0) it = choices_.erase(it);
            else ++it;
        }
    }
    static void reject(const char* name, const char* candidate, const char* reason) noexcept {
        if (!current_) return;
        try {
            auto& rejected = current_->choices_[name].rejected;
            if (!rejected.empty()) rejected += ", ";
            rejected += line(candidate) + " (" + line(reason) + ")";
        } catch (...) {} // Diagnostics must never fail an otherwise valid frame.
    }
    static void select(const char* name, const char* value) noexcept {
        if (!current_) return;
        try {
            auto& log = *current_;
            auto& choice = log.choices_[name];
            auto state = line(value);
            if (!choice.rejected.empty()) {
                state += " | fallback from " + choice.rejected;
                choice.rejected.clear();
            }
            if (state == choice.last) return;
            if (log.events_.size() < 64)
                log.events_.emplace_back(std::string("ISO DataMosh optimization [") + log.route_ +
                                         "] " + name + " selected=" + state);
            choice.last = std::move(state);
        } catch (...) {}
    }
    void failed() noexcept {
        for (auto& item : choices_)
            if (!item.second.rejected.empty()) select(item.first.c_str(), "unavailable");
    }
    void clear() noexcept { choices_.clear(); events_.clear(); codec_ = -1; }
    std::vector<std::string> take() noexcept {
        std::vector<std::string> result;
        result.swap(events_);
        return result;
    }
};
} // namespace iso

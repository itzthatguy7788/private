#include <android/log.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "config.h"
#include "il2cpp.hpp"

extern "C" {
int DobbyHook(void* address, void* replace_func, void** origin_func);
int DobbyDestroy(void* address);
}

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "monkeymod", __VA_ARGS__)

namespace {

void stubVoid(void*) {}
bool stubTrue(void*) { return true; }
bool stubFalse(void*) { return false; }

void* stubFor(cfg::Stub s) {
    switch (s) {
        case cfg::Stub::ReturnTrue:  return reinterpret_cast<void*>(&stubTrue);
        case cfg::Stub::ReturnFalse: return reinterpret_cast<void*>(&stubFalse);
        default:                     return reinterpret_cast<void*>(&stubVoid);
    }
}

struct Resolved {
    uintptr_t addr;
    cfg::Stub stub;
    bool hooked = false;
};

class Feature {
public:
    Feature(std::string name, const cfg::Target* t, size_t n) : name_(std::move(name)), targets_(t, t + n) {}

    void resolveAll(const il2::Api& api, const il2::Range& mod) {
        resolved_.clear();
        for (const auto& t : targets_) {
            if (auto a = il2::resolve(api, t, mod)) resolved_.push_back({*a, t.stub});
        }
        anySet_ = std::any_of(targets_.begin(), targets_.end(), [](auto& t) { return t.set(); });
        LOG("%s: %zu/%zu targets resolved%s", name_.c_str(), resolved_.size(), targets_.size(),
            anySet_ ? "" : " (UNSET in config.h, feature gated off)");
    }

    bool resolvedAll() const {
        size_t set = std::count_if(targets_.begin(), targets_.end(), [](auto& t) { return t.set(); });
        return set > 0 && resolved_.size() == set;
    }

    // All-or-nothing: on any failure, everything hooked in this call is rolled back.
    bool setEnabled(bool on) {
        if (resolved_.empty()) return false;
        if (on) {
            for (size_t i = 0; i < resolved_.size(); ++i) {
                auto& r = resolved_[i];
                if (r.hooked) continue;
                if (DobbyHook(reinterpret_cast<void*>(r.addr), stubFor(r.stub), nullptr) != 0) {
                    LOG("%s: hook failed at index %zu, rolling back", name_.c_str(), i);
                    setEnabled(false);
                    return false;
                }
                r.hooked = true;
            }
        } else {
            for (auto& r : resolved_) {
                if (r.hooked && DobbyDestroy(reinterpret_cast<void*>(r.addr)) == 0) r.hooked = false;
            }
        }
        return true;
    }

private:
    std::string name_;
    std::vector<cfg::Target> targets_;
    std::vector<Resolved> resolved_;
    bool anySet_ = false;
};

std::string packageName() {
    std::ifstream f("/proc/self/cmdline");
    std::string s;
    std::getline(f, s, '\0');
    return s;
}

std::map<std::string, bool> parseCfg(const std::string& path) {
    std::map<std::string, bool> out;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        out[line.substr(0, eq)] = line.substr(eq + 1) == "1";
    }
    return out;
}

void worker() {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 180s;

    std::optional<il2::Api> api;
    il2::Range mod;
    while (std::chrono::steady_clock::now() < deadline) {
        api = il2::loadApi();
        mod = il2::moduleRange(cfg::kIl2cppLib);
        if (api && mod.begin && api->domain_get()) break;
        api.reset();
        std::this_thread::sleep_for(500ms);
    }
    if (!api) { LOG("il2cpp not ready within timeout, giving up"); return; }
    api->thread_attach(api->domain_get());

    Feature ult("ultimate", cfg::kUltimate, std::size(cfg::kUltimate));
    Feature dom("domain", cfg::kDomain, std::size(cfg::kDomain));
    Feature cd("cooldowns", cfg::kCooldowns, std::size(cfg::kCooldowns));
    ult.resolveAll(*api, mod);
    dom.resolveAll(*api, mod);
    cd.resolveAll(*api, mod);

    const std::string path = "/data/data/" + packageName() + "/files/monkeymod.cfg";
    LOG("control file: %s (lines like ult=1, domain=1, cooldowns=1)", path.c_str());

    time_t lastMtime = 0;
    for (;;) {
        struct stat st{};
        if (stat(path.c_str(), &st) == 0 && st.st_mtime != lastMtime) {
            lastMtime = st.st_mtime;
            auto c = parseCfg(path);
            if (c.count("ult"))       LOG("ult -> %d", ult.setEnabled(c["ult"]));
            if (c.count("domain"))    LOG("domain -> %d", dom.setEnabled(c["domain"]));
            if (c.count("cooldowns")) LOG("cooldowns -> %d", cd.setEnabled(c["cooldowns"]));
        }
        std::this_thread::sleep_for(500ms);
    }
}

}  // namespace

// The lib stays loaded for the life of the process: hooks may still be reachable, so no unload.
__attribute__((constructor)) static void onLoad() { std::thread(worker).detach(); }

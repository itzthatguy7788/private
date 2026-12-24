#pragma once
#include <dlfcn.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <string>
#include <type_traits>

#include "config.h"

namespace il2 {

struct Range {
    uintptr_t begin = 0, end = 0;
    bool contains(uintptr_t p) const { return begin && p >= begin && p < end; }
};

// Coarse: spans every mapping whose path contains `name`.
inline Range moduleRange(const char* name) {
    Range r;
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        if (line.find(name) == std::string::npos) continue;
        unsigned long long b = 0, e = 0;
        if (std::sscanf(line.c_str(), "%llx-%llx", &b, &e) != 2) continue;
        if (!r.begin || b < r.begin) r.begin = b;
        if (e > r.end) r.end = e;
    }
    return r;
}

struct Api {
    void* (*domain_get)();
    void* (*thread_attach)(void*);
    void** (*domain_get_assemblies)(void*, size_t*);
    void* (*assembly_get_image)(void*);
    const char* (*image_get_name)(void*);
    void* (*class_from_name)(void*, const char*, const char*);
    const void* (*class_get_method_from_name)(void*, const char*, int);
};

inline std::optional<Api> loadApi() {
    void* lib = dlopen(cfg::kIl2cppLib, RTLD_NOW | RTLD_NOLOAD);
    if (!lib) return std::nullopt;
    Api a{};
    auto get = [&](auto& fn, const char* sym) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib, sym));
        return fn != nullptr;
    };
    if (!(get(a.domain_get, "il2cpp_domain_get") &&
          get(a.thread_attach, "il2cpp_thread_attach") &&
          get(a.domain_get_assemblies, "il2cpp_domain_get_assemblies") &&
          get(a.assembly_get_image, "il2cpp_assembly_get_image") &&
          get(a.image_get_name, "il2cpp_image_get_name") &&
          get(a.class_from_name, "il2cpp_class_from_name") &&
          get(a.class_get_method_from_name, "il2cpp_class_get_method_from_name")))
        return std::nullopt;
    return a;
}

// Returns the native entry of the method, or nullopt if anything is missing.
// Layout assumption: methodPointer is the first field of MethodInfo (verify on your Unity version).
inline std::optional<uintptr_t> resolve(const Api& api, const cfg::Target& t, const Range& mod) {
    if (!t.set()) return std::nullopt;
    void* domain = api.domain_get();
    if (!domain) return std::nullopt;
    size_t n = 0;
    void** asms = api.domain_get_assemblies(domain, &n);
    if (!asms || n == 0 || n > 4096) return std::nullopt;
    for (size_t i = 0; i < n; ++i) {
        void* img = api.assembly_get_image(asms[i]);
        const char* name = img ? api.image_get_name(img) : nullptr;
        if (!name || std::strcmp(name, t.assembly) != 0) continue;
        void* k = api.class_from_name(img, t.ns, t.klass);
        if (!k) return std::nullopt;
        const void* mi = api.class_get_method_from_name(k, t.method, t.argc);
        if (!mi) return std::nullopt;
        auto p = reinterpret_cast<uintptr_t>(*reinterpret_cast<void* const*>(mi));
        return mod.contains(p) ? std::optional<uintptr_t>(p) : std::nullopt;  // stripped/abstract = failure
    }
    return std::nullopt;
}

}  // namespace il2

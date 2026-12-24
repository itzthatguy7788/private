#include <jni.h>
#include <dlfcn.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#ifndef NT_PRSTATUS
#define NT_PRSTATUS 1
#endif

namespace {

struct Regs { uint64_t x[31]; uint64_t sp, pc, pstate; };  // arm64 user_pt_regs layout

bool getRegs(pid_t t, Regs& r) {
    iovec io{&r, sizeof r};
    return ptrace(PTRACE_GETREGSET, t, reinterpret_cast<void*>(NT_PRSTATUS), &io) == 0;
}
bool setRegs(pid_t t, Regs& r) {
    iovec io{&r, sizeof r};
    return ptrace(PTRACE_SETREGSET, t, reinterpret_cast<void*>(NT_PRSTATUS), &io) == 0;
}

uintptr_t moduleBase(pid_t pid, const std::string& path) {
    std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
    std::string line;
    while (std::getline(maps, line)) {
        if (line.size() < path.size() || line.compare(line.size() - path.size(), path.size(), path) != 0) continue;
        unsigned long long b = 0;
        if (std::sscanf(line.c_str(), "%llx-", &b) == 1) return static_cast<uintptr_t>(b);
    }
    return 0;
}

bool writeMem(pid_t t, uint64_t addr, const void* data, size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; i += 8) {
        uint64_t w = 0;
        std::memcpy(&w, p + i, std::min<size_t>(8, n - i));
        if (ptrace(PTRACE_POKEDATA, t, reinterpret_cast<void*>(addr + i), reinterpret_cast<void*>(w)) != 0) return false;
    }
    return true;
}

// Calls fn(a0, a1) inside the stopped target. lr = 0, so the return shows up as SIGSEGV at pc == 0.
bool callRemote(pid_t t, const Regs& saved, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t& ret) {
    Regs r = saved;
    r.sp = (saved.sp - 1024) & ~0xFull;
    r.x[0] = a0; r.x[1] = a1; r.x[30] = 0; r.pc = fn;
    if (!setRegs(t, r)) return false;
    if (ptrace(PTRACE_CONT, t, nullptr, nullptr) != 0) return false;
    int st = 0;
    if (waitpid(t, &st, __WALL) != t || !WIFSTOPPED(st) || WSTOPSIG(st) != SIGSEGV) return false;
    Regs after{};
    if (!getRegs(t, after) || after.pc != 0) return false;
    ret = after.x[0];
    return true;
}

int injectImpl(pid_t pid, const std::string& lib) {
    if (lib.size() > 255) return 1;
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(&dlopen), &info) || !info.dli_fname || !info.dli_fbase) return 2;
    uintptr_t remoteBase = moduleBase(pid, info.dli_fname);
    if (!remoteBase) return 3;
    uint64_t remoteDlopen = reinterpret_cast<uintptr_t>(&dlopen) - reinterpret_cast<uintptr_t>(info.dli_fbase) + remoteBase;

    if (ptrace(PTRACE_ATTACH, pid, nullptr, nullptr) != 0) return 4;
    int st = 0;
    if (waitpid(pid, &st, __WALL) != pid || !WIFSTOPPED(st)) return 5;

    int rc = 0;
    Regs saved{};
    if (!getRegs(pid, saved)) {
        rc = 6;
    } else {
        uint64_t strAddr = (saved.sp - 512) & ~0xFull;  // below the call frame used in callRemote
        char buf[256] = {};
        std::memcpy(buf, lib.c_str(), lib.size());
        uint64_t handle = 0;
        if (!writeMem(pid, strAddr, buf, sizeof buf)) rc = 7;
        else if (!callRemote(pid, saved, remoteDlopen, strAddr, 2 /*RTLD_NOW*/, handle)) rc = 8;
        else if (handle == 0) rc = 9;  // dlopen returned null (namespace or SELinux denial is the usual cause)
        setRegs(pid, saved);
    }
    ptrace(PTRACE_DETACH, pid, nullptr, nullptr);
    return rc;
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL Java_com_monkeymod_menu_Native_inject(JNIEnv* env, jclass, jint pid, jstring path) {
    const char* c = env->GetStringUTFChars(path, nullptr);
    if (!c) return 100;
    int rc = injectImpl(pid, c);
    env->ReleaseStringUTFChars(path, c);
    return rc;
}

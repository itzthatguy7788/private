#pragma once
// Every Target below is UNSET until filled from the user's dump.cs.
// Provenance for each: dump.cs of build <fill in>, names only, no offsets.
namespace cfg {

enum class Stub { Void, ReturnTrue, ReturnFalse };

struct Target {
    const char* assembly = nullptr;  // e.g. the image name from dump.cs
    const char* ns = nullptr;        // "" for global namespace
    const char* klass = nullptr;     // nested classes are not supported by class_from_name
    const char* method = nullptr;
    int argc = -1;                   // -1 = any overload
    Stub stub = Stub::Void;
    bool set() const { return assembly && ns && klass && method; }
};

inline constexpr const char* kIl2cppLib = "libil2cpp.so";  // assumption: IL2CPP

inline constexpr Target kUltimate[]  = {{}};  // unset
inline constexpr Target kDomain[]    = {{}};  // unset
inline constexpr Target kCooldowns[] = {{}};  // unset

}  // namespace cfg

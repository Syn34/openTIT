#pragma once

#include <cstdint>
#include <cstdio>

namespace navpower {

enum class BfxComponent : uint32_t {
    System = 0,
    Builder3D = 1,
    Builder = 2,
    Mover3D = 3,
    Mover = 4,
    Navigator = 5,
    Planner3D = 6,
    Planner = 7,
};

const char* ComponentName(BfxComponent component);

// Text-serialised boolean tuning parameter ("%u;" out, "%d" in).
struct BoolParam {
    bool* value = nullptr;
    void Write(std::FILE* file) const;
    void Read(std::FILE* file);
};


}  // namespace navpower

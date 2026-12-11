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

struct WalkerBehavior {
    enum class State : int32_t { DoneMoving, InitialRotation, PathMove, DecelToStop, FinalRotation, None };
    State state = State::None;  // field_120 in the original object
    const char* GetStateName() const;
};

struct JumpingBehavior {
    virtual ~JumpingBehavior() = default;
    virtual bool IsWaiting() const { return false; }
    bool customJump = false;  // field_9E
    const char* GetStateName() const;
};

struct IdleBehavior {
    enum class State : int32_t { AtRest = 0, Pushed = 1, GoingHome = 2 };
    State state = State::AtRest;
    const char* GetStateName() const;
};

// Text-serialised boolean tuning parameter ("%u;" out, "%d" in).
struct BoolParam {
    bool* value = nullptr;
    void Write(std::FILE* file) const;
    void Read(std::FILE* file);
};

void DebugPrint(const char* text);

}  // namespace navpower

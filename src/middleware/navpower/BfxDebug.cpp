// NavPower (BabelFlux "bfx") debug/introspection helpers: component names, behaviour state
// names shown by the debug overlay, and the text (de)serialisers of parameter fields.
#include "middleware/navpower/BfxDebug.h"

#include <cstdio>

namespace navpower {

// @func 0x0066AB98 bfxComponentName
const char* ComponentName(BfxComponent component) {
    switch (component) {
        case BfxComponent::System:    return "bfxSystem";
        case BfxComponent::Builder3D: return "bfxBuilder3D";
        case BfxComponent::Builder:   return "bfxBuilder";
        case BfxComponent::Mover3D:   return "bfxMover3D";
        case BfxComponent::Mover:     return "bfxMover";
        case BfxComponent::Navigator: return "bfxNavigator";
        case BfxComponent::Planner3D: return "bfxPlanner3D";
        case BfxComponent::Planner:   return "bfxPlanner";
    }
    return "<unknown>";
}

// @func 0x0068EAE4 bfxWalkerBehavior::GetStateName
const char* WalkerBehavior::GetStateName() const {
    switch (state) {
        case State::DoneMoving:      return "Walker: done_moving";
        case State::InitialRotation: return "Walker: initial_rotation";
        case State::PathMove:        return "Walker: path_move";
        case State::DecelToStop:     return "Walker: decel_to_stop";
        case State::FinalRotation:   return "Walker: final_rotation";
        default:                     return "Walker: none";
    }
}

// @func 0x006BD9E0 bfxJumpingBehavior::GetStateName
const char* JumpingBehavior::GetStateName() const {
    if (customJump)
        return "Jumping: custom";
    return IsWaiting() ? "Jumping: isWaiting" : "Jumping: DEFAULT";
}

// @func 0x00A78BD4 bfxIdleBehavior::GetStateName
const char* IdleBehavior::GetStateName() const {
    switch (state) {
        case State::Pushed:    return "Idle: pushed";
        case State::GoingHome: return "Idle: goingHome";
        default:               return "Idle: atRest";
    }
}

// @func 0x00677E88 bfxBoolParam::Write
void BoolParam::Write(std::FILE* file) const { std::fprintf(file, "%u;\n", static_cast<unsigned>(*value)); }

// @func 0x00677EBC bfxBoolParam::Read
void BoolParam::Read(std::FILE* file) {
    int parsed = 0;
    if (std::fscanf(file, "%d", &parsed) == 1)
        *value = (parsed == 1);
}

// @func 0x0067B644 bfxDebugPrint
void DebugPrint(const char* text) { std::printf("%s", text); }

}  // namespace navpower

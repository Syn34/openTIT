// Walker behaviour (r23::WalkerBehavior) steps: turning in place.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"

#include <cmath>

namespace navpower::r23 {

namespace {
constexpr float kTurnDoneRadians = 0.08726646f;  // 5 degrees
}  // namespace

// NOTE: inlined in the original wherever the client velocity is read.
Vec3 WalkerBehavior::ClientVelocity() {
    if (flag_16C) {
        flag_16C = 0;
        field_188 = {(field_170.x + field_17C.x) * 0.5f, (field_170.y + field_17C.y) * 0.5f,
                     (field_170.z + field_17C.z) * 0.5f};
    }
    return field_188;
}

// @func 0x006927B8 WalkerBehavior::TurnInPlace
void WalkerBehavior::TurnInPlace(float dt) {
    BehaviourAgent& agent = *agent_4;
    // Where to face: field_30, placed through the current frame when there is one.
    const Vec3 goal = frames_58 ? small3::TransformPoint(frames_58->frames_BE8[frames_58->current_1368], field_30)
                                : field_30;
    const bool clientMotion = agent.tune_4->clientMotion_FC;
    const Vec3& pos = agent.point_10.position_4;
    agent.contact_7C.TurnTowardsFacing(pos, clientMotion ? ClientVelocity() : velocity_14, dt, goal,
                                       agent.ForceClientMotion());

    if (state_120 == 1) {
        const Vec3 velocity = clientMotion ? ClientVelocity() : velocity_14;
        if (std::fabs(agent.contact_7C.AngleToFacingTarget(pos, velocity, goal)) < kTurnDoneRadians) SetState(2);
    } else if (state_120 == 4) {
        const float reach = 10.0f * small2::GetCurrentContextValue();
        const Vec3 ahead{pos.x + field_88.x * reach, pos.y + field_88.y * reach, pos.z + field_88.z * reach};
        const Vec3 velocity = clientMotion ? ClientVelocity() : velocity_14;
        if (std::fabs(agent.contact_7C.AngleToFacingTarget(pos, velocity, ahead)) < kTurnDoneRadians) {
            if (flags_13C[1]) {
                SurfaceContact& contact = agent.contact_7C;
                switch (facingAfterTurn_140) {
                case 0: contact.FaceDirectionOfTravel(); break;
                case 1: contact.FaceStrictlyDirectionOfTravel(); break;
                case 2: contact.FacePoint(facingAfterTurnValue_144); break;
                case 3: contact.FaceFixedDirection(facingAfterTurnValue_144); break;
                default: break;
                }
            }
            flags_13C[1] = 0;
            flag_124 = 1;
            SetState(0);
        }
    } else {
        return;
    }
    MoverOf(agent).speed_2D8 = 0;
}

}  // namespace navpower::r23

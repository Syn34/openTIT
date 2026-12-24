// openTIT - Instance description of the sentry light (SentryLightActor; see
// ActorEntities.h), built by its definition's Spawn and by the
// "Sly_SentryLight" setting association.
#pragma once

#include "sly/entity/ActorEntities.h"
#include "sly/objects/EntityPlacements.h"

namespace ape::setting { class Setting; }

namespace sly {
namespace entity {

struct SentryLightActorInstanceDesc : objects::GadgetActorInstanceDesc {
    using objects::GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    ape::ApeTArray<SentryLightActor::PatrolPoint> patrol{16, nullptr, true};   // 0xF0
    ape::world::ApeSplineInstance* spline = nullptr;   // 0x104
    Entity* activationTrigger = nullptr;               // 0x108
    float halfAngle = -1.0f;                           // 0x10C cone half angle (degrees; <= 0: the light's)
    float length = -1.0f;                              // 0x110 cone length (<= 0: the light's)
    float speedForward = 0.0f;                         // 0x114 overrides of the stops' values when positive
    float speedBackward = 0.0f;                        // 0x118
    float waitForward = 0.0f;                          // 0x11C
    float waitBackward = 0.0f;                         // 0x120
    int32_t patrolMode = 0;                            // 0x124 0 ping-pong, 1 linear
    int32_t startStop = -1;                            // 0x128
    // 0x12C bit 31 start reversed, bit 30 hide the whole actor when off.
    uint32_t flags = 0;
};

// Association callback of the "Sly_SentryLight" setting (0x001D2CFC): the
// light is built for the point instance `objectName` once the level runs.
void AssociateSentryLight(ape::setting::Setting* setting, const char* objectName, bool reload);

} // namespace entity
} // namespace sly

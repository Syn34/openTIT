// openTIT - Spline follower controller (<AeSpline>, vtable 0x00B1C4C8).
#include "sly/components/SplineFollower.h"

#include "sly/components/ComponentHooks.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/ObjectHelpers.h"

namespace sly {
namespace components {

// @func 0x00255CA8 SplineFollowerComponent::SplineFollowerComponent
// NOTE: the console builds the control base from a temporary copy of the
// description, whose destruction takes the description's name out of the
// component template table; the port does not copy it.
SplineFollowerComponent::SplineFollowerComponent(const entity::ComponentDesc* desc) : ControlComponent(desc) {}

// @func 0x00280780 SplineFollowerComponent::~SplineFollowerComponent
// @func 0x002808B4 SplineFollowerComponent::~SplineFollowerComponent (deleting)
SplineFollowerComponent::~SplineFollowerComponent()
{
    DequeueWorldCallback(0, reinterpret_cast<void*>(&WorldCallback), this, owner);
}

// @func 0x00280A08 SplineFollowerComponent::OnOwnerSpawned
void SplineFollowerComponent::OnOwnerSpawned(entity::Entity* newOwner)
{
    (void)newOwner;
}

// TODO(0x00280AD0 SplineFollowerComponent::Update): the motion along the
// spline (speed easing, free motion after detaching, screen space limits,
// facing) and the world callback that places the owner.
void SplineFollowerComponent::Update(float dt)
{
    (void)dt;
}

// @func 0x00763EF8 SplineFollowerComponent::Flag24
bool SplineFollowerComponent::Flag24() const
{
    return (flags & kFlag_24) != 0;
}

// @func 0x00282408 SplineFollowerComponent::SetSpline
void SplineFollowerComponent::SetSpline(uint32_t splineName)
{
    spline = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(splineName, ape::world::kObjType_SplineInstance));
    param = 0.0f;
    if (!spline)
        return;
    const ape::Vec3 position = owner->transform.translation;
    ape::Vec3 start{};
    spline->EvaluatePosition(0.0f, start, false);
    field_90 = 0;
    offset = {position.x - start.x, position.y - start.y, position.z - start.z, offset.pad};
}

// @func 0x00282090 SplineFollowerComponent::Configure
void SplineFollowerComponent::Configure(const SplineFollowerSettings& settings)
{
    // Three draws of the game generator (the console inlines them): the
    // stored value and two intermediate values, then the state moves on.
    const auto rotl = [](uint32_t v, int bits) { return v << bits | v >> (32 - bits); };
    ape::RandomState& random = ape::g_gameRandom;
    const uint32_t step1 = (rotl(random.seed, 4) + rotl(random.seed, 16)) ^ 0x87654321u;
    const uint32_t step2 = (rotl(step1, 20) + step1) ^ 0x87654321u;
    const uint32_t step3 = (rotl(step2, 20) + step2) ^ 0x87654321u;
    const float draw0 = float(random.value) / 65535.0f;
    const float draw1 = float(step1 & 0xFFFF) / 65535.0f;
    const float draw2 = float(step2 & 0xFFFF) / 65535.0f;
    random.value = step3 & 0xFFFF;
    random.seed = rotl(step3, 16);
    speed = settings.speedMin + (settings.speedMax - settings.speedMin) * draw0;
    value58 = settings.value58Min + (settings.value58Max - settings.value58Min) * draw1;
    // NOTE: written over the spline offset's y (SetSpline recomputes it).
    offset.y = settings.value64Min + (settings.value64Max - settings.value64Min) * draw2;

    flags = settings.flag31 ? (flags | kFlag_31) : (flags & ~kFlag_31);
    spline = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(settings.spline, ape::world::kObjType_SplineInstance));
    param = 0.0f;
    field_90 = 0;
    field_5C = 0;
    const bool screenAnchored = (settings.screenAnchored & 1) != 0;
    flags = screenAnchored ? (flags | kFlag_30) : (flags & ~kFlag_30);
    if (screenAnchored && spline) {
        spline->UpdateWorld(false, false);
        ape::Vec3 start{};
        spline->EvaluatePosition(0.0f, start, false);
        startOnScreen = WorldToScreenPoint(start);
    }
    flags = screenAnchored ? (flags | kFlag_28) : (flags & ~kFlag_28);
    flags = settings.flag27 ? (flags | kFlag_27) : (flags & ~kFlag_27);
    flags &= ~kFlag_22;
    freeRate = settings.freeRate;
    freeValue = settings.freeValue;
    valueA0 = settings.valueA0;
    valueA4 = settings.valueA4;
    flags = settings.flag23 ? (flags | kFlag_23) : (flags & ~kFlag_23);

    ape::world::ApeObj* start = ape::world::FindInstance(settings.startInstance, ape::world::kObjType_None);
    if (!start)
        start = ape::world::FindObject(settings.startInstance, ape::world::kObjType_PointInstance);
    if (start) {
        owner->SetTransform(start->GetWorld());
        ape::QuatFromMatrix34(startRotation, start->GetWorld());
    }
    constexpr uint32_t kType_AlterEgo = 0x800;   // type word 0 bit 11
    if (settings.playScriptA4 && (owner->typeBits[0] & kType_AlterEgo))
        static_cast<entity::AlterEgoEntity*>(owner)->PlayScript1A4(settings.scriptA4);
    if (settings.playScriptA0 && (owner->typeBits[0] & kType_AlterEgo))
        static_cast<entity::AlterEgoEntity*>(owner)->PlayScript1A0(settings.scriptA0);
}

void SplineFollowerComponent::SetAxis(uint32_t newAxis, uint32_t newPart, bool doTarget)
{
    axis = newAxis;
    part = newPart;
    flags = doTarget ? (flags | kFlag_DoTarget) : (flags & ~kFlag_DoTarget);
}

void SplineFollowerComponent::SetFreeMotion(float value, float rate)
{
    freeValue = value;
    freeRate = rate;
}

// @func 0x00283618 SplineFollowerComponent::WorldCallback
void SplineFollowerComponent::WorldCallback(void*, SplineFollowerComponent* follower)
{
    follower->PlaceOwner();
}

// TODO(0x00282638 SplineFollowerComponent::PlaceOwner): puts the owner (and
// the parts it faces) where the update left it.
void SplineFollowerComponent::PlaceOwner() {}

} // namespace components
} // namespace sly

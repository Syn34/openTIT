// openTIT - World frames of points on an entity (see EntityPartFrame.h).
#include "sly/game/EntityPartFrame.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"

#include <cmath>

namespace sly {

namespace {

constexpr float kCameraOffsetEpsilon = 0.01f;
const ape::Vec3 kWorldUp = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60

bool IsNearlyZero(const ape::Vec3& v)
{
    return std::fabs(v.x) < kCameraOffsetEpsilon && std::fabs(v.y) < kCameraOffsetEpsilon &&
           std::fabs(v.z) < kCameraOffsetEpsilon;
}

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

// Moves `position` by `offset` given in a frame whose z axis points from the
// position to the game camera and whose x axis is the world up crossed with
// it (not normalised, as on the console).
void ApplyCameraOffset(ape::Vec3& position, const ape::Vec3& offset)
{
    if (!g_game || !g_game->camera)
        return;
    const ape::Vec3& eye = g_game->camera->transform.translation;
    ape::Vec3 toCamera = {eye.x - position.x, eye.y - position.y, eye.z - position.z, 0.0f};
    const float scale = 1.0f / std::sqrt(toCamera.x * toCamera.x + toCamera.y * toCamera.y +
                                         toCamera.z * toCamera.z);
    toCamera.x *= scale;
    toCamera.y *= scale;
    toCamera.z *= scale;
    const ape::Vec3 side = Cross(kWorldUp, toCamera);
    const ape::Vec3 up = Cross(toCamera, side);
    position.x += side.x * offset.x + up.x * offset.y + toCamera.x * offset.z;
    position.y += side.y * offset.x + up.y * offset.y + toCamera.y * offset.z;
    position.z += side.z * offset.x + up.z * offset.y + toCamera.z * offset.z;
}

} // namespace

// @func 0x0049FFE0 EntityAttachFrame
ape::Matrix34 EntityAttachFrame(const entity::Entity* entity, const ape::world::ApeLocator* locator, int bone,
                                const ape::world::ApeObj* object, const ape::Vec3& offset,
                                const ape::Vec3& cameraOffset, const ape::Quat& rotation)
{
    ape::Matrix34 result = ape::world::kWorldIdentity;
    if (!entity || !entity->IsAlive())
        return result;

    ape::Matrix34 local;
    ape::Matrix34FromQuat(local, rotation, ape::world::kWorldZero);
    local.translation.x = offset.x;
    local.translation.y = offset.y;
    local.translation.z = offset.z;

    ape::Matrix34 frame = entity->transform;
    if (locator) {
        // The locator sits on a bone, both relative to the entity.
        ape::Matrix34 point = entity->BoneTransform(locator->bone, false, true);
        ape::Matrix34PreMultiply(point, locator->transform);
        ape::Matrix34PostMultiply(point, frame);
        frame = point;
    } else if (bone != -1) {
        frame = entity->BoneTransform(bone, true, true);
    } else if (object) {
        frame = object->GetWorld();
    }

    result = frame;
    ape::Matrix34PreMultiply(result, local);
    if (!IsNearlyZero(cameraOffset))
        ApplyCameraOffset(result.translation, cameraOffset);
    return result;
}

// @func 0x004A06E8 EntityPartFrame
ape::Matrix34 EntityPartFrame(const entity::Entity* entity, uint32_t part, const ape::Vec3& offset,
                              const ape::Vec3& cameraOffset, const ape::Quat& rotation)
{
    if (!entity || !entity->IsAlive())
        return ape::world::kWorldIdentity;

    const ape::world::ApeLocator* locator = nullptr;
    int bone = -1;
    const ape::world::ApeObj* object = nullptr;
    if (part != 0) {
        const ape::world::ApeDef* def = entity->object ? entity->object->GetDef() : nullptr;
        if (def && def->m_locators)
            locator = def->m_locators->Find(part);
        if (!locator) {
            bone = entity->FindBone(part);
            if (bone == -1)
                object = entity::EntityFindObject(entity, part);
        }
    }
    return EntityAttachFrame(entity, locator, bone, object, offset, cameraOffset, rotation);
}

} // namespace sly

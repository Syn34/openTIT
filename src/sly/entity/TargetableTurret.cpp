// openTIT - SystemCrackerDrone turret (0x001933F0; see PropEntities.h).
#include "sly/entity/PropEntities.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/CharacterHooks.h"

#include <cmath>

namespace sly {
namespace entity {

// @func 0x001933F0 SystemCrackerDrone::UpdateTurret
void SystemCrackerDrone::UpdateTurret()
{
    if (std::fabs(MinigameField174() - transform.translation.y) > 15.0f)
        return;
    EntityComponent* skin = EntitySkin(this);
    if (health <= 0.0f || !turretObject) {
        if (skin)
            SkinSetFlag30(skin, false);
        return;
    }
    ape::Matrix34 headingFrame;
    ape::MatrixAxisAngle(turretHeading, headingFrame, ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f});
    ape::Quat heading, body, turned;
    ape::QuatFromMatrix34(heading, headingFrame);
    ape::QuatFromMatrix34(body, transform);
    ape::QuatMul(turned, heading, body);
    ape::Matrix34 rotation;
    ape::Matrix34FromQuat(rotation, turned, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34& local = turretObject->m_local;
    local.xAxis = rotation.xAxis;
    local.yAxis = rotation.yAxis;
    local.zAxis = rotation.zAxis;
    turretObject->MarkDirty();
    if (skin)
        SkinSetFlag30(skin, turretFiring);
}

} // namespace entity
} // namespace sly

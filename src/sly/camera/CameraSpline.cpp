// openTIT - Spline camera construction (0x00108AF8; see CameraModes.h).
#include "sly/camera/CameraModes.h"
#include "ape/core/ApeString.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeTags.h"
#include "sly/entity/Entity.h"
#include "sly/tuning/CameraTuning.h"

#include <cstring>

namespace sly {
namespace camera {

namespace {

constexpr uint32_t kTagSet_SplineCamera = ape::NameHash("Spline");

const ape::world::ApeTagData* FindTagSet(const ape::world::ApeObj* object, uint32_t id)
{
    const ape::world::ApeTagBlock* tags = object ? object->GetTags() : nullptr;
    if (!tags)
        return nullptr;
    for (int i = 0; i < ape::world::ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        if (tags->entries[i]->id == id)
            return tags->entries[i];
    }
    return nullptr;
}

void ReadTagBit(const ape::world::ApeTagData* table, uint32_t key, uint32_t& flags, int bit)
{
    uint8_t value;
    if (ape::world::ReadTag(table, key, value))
        flags = (flags & ~(1u << bit)) | (uint32_t(value & 1u) << bit);
}

const ape::Vec3 kAxisX = { 1.0f, 0.0f, 0.0f, 0.0f };   // 0x01164B50
const ape::Vec3 kAxisZ = { 0.0f, 0.0f, 1.0f, 0.0f };   // 0x01164B70
const uint8_t kDefaultColor[4] = { 0x00, 0x00, 0x00, 0xFF };   // 0x01164CA8 (black)

} // namespace

// @func 0x00108AF8 SplineCameraMode::SplineCameraMode
SplineCameraMode::SplineCameraMode(GameCamera* owner, Entity* targetEntity, ape::world::ApeObj* position,
                                   ape::world::ApeObj* look)
    : CameraMode(owner)
{
    speedMax = sly::g_cameraSplineSpeedMax;
    speedInterp = sly::g_cameraSplineSpeedInterp;
    splineFov = sly::g_cameraSplineFOV;
    panAngleMaxH = sly::g_cameraSplinePanAngleMaxH;
    panAngleMaxV = sly::g_cameraSplinePanAngleMaxV;
    panResistance = sly::g_cameraSplinePanResistance;
    panSpeedMax = sly::g_cameraSplinePanSpeedMax;
    panDampingH = sly::g_cameraSplinePanDampingH;
    panDampingV = sly::g_cameraSplinePanDampingV;
    targetBlend = 1.0f;
    easeIn = sly::g_cameraSplineEaseInTime;
    easeOut = sly::g_cameraSplineEaseOutTime;
    trackPoint = ape::world::kWorldZero;
    field_70 = kAxisX;
    tagOffset = ape::world::kWorldZero;
    field_D0 = kAxisZ;
    savedView.transform = ape::world::kWorldIdentity;
    std::memcpy(savedView.filterColor, kDefaultColor, sizeof(savedView.filterColor));
    // Stick panning allowed; not placed, not locked.
    splineFlags = (splineFlags & 0x03FFFFFFu) | 0x50000000u;
    positionSpline = position;
    targetSpline = look;
    SetTarget(targetEntity);

    if (const ape::world::ApeTagData* tags = FindTagSet(positionSpline, kTagSet_SplineCamera)) {
        ape::world::ReadTag(tags, ape::NameHash("SpeedMax"), speedMax);
        ape::world::ReadTag(tags, ape::NameHash("SpeedInterp"), speedInterp);
        ape::world::ReadTag(tags, 0x000110ADu, splineFov);
        ape::world::ReadTag(tags, ape::NameHash("PanAngleMaxH"), panAngleMaxH);
        ape::world::ReadTag(tags, ape::NameHash("PanAngleMaxV"), panAngleMaxV);
        ape::world::ReadTag(tags, ape::NameHash("PanResistance"), panResistance);
        ape::world::ReadTag(tags, ape::NameHash("PanSpeedMax"), panSpeedMax);
        ape::world::ReadTag(tags, ape::NameHash("PanDampingH"), panDampingH);
        ape::world::ReadTag(tags, ape::NameHash("PanDampingV"), panDampingV);
        ape::world::ReadTag(tags, 0x9A056C52u, targetBlend);
        ape::world::ReadTag(tags, ape::NameHash("EaseInTime"), easeIn);
        ape::world::ReadTag(tags, ape::NameHash("EaseOutTime"), easeOut);
        ReadTagBit(tags, 0x9C5022BEu, splineFlags, 28);
        ReadTagBit(tags, 0x791455E7u, splineFlags, 26);
        ape::world::ReadTag(tags, 0x2F3F8EDBu, tagOffset.x);
        ape::world::ReadTag(tags, 0x2F3F8EDCu, tagOffset.y);
        ape::world::ReadTag(tags, 0x2F3F8EDDu, tagOffset.z);
        ReadTagBit(tags, 0x6199CD19u, splineFlags, 27);
    }
    // Without a target spline the camera looks at the target alone.
    if (!targetSpline)
        targetBlend = 1.0f;
}

} // namespace camera
} // namespace sly

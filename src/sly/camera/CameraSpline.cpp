// openTIT - Spline camera construction (0x00108AF8; see CameraModes.h).
#include "sly/camera/CameraModes.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeTags.h"
#include "sly/entity/Entity.h"
#include "sly/tuning/CameraTuning.h"

#include <cstring>

namespace sly {
namespace camera {

namespace {

constexpr uint32_t kTagSet_SplineCamera = 0x922D3BD1u;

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

// Value of `key` in a packed tag table (keys sorted ascending), or null.
const uint8_t* FindTagValue(const ape::world::ApeTagData* table, uint32_t key)
{
    for (uint16_t i = 0; i < table->count; ++i) {
        if (table->keys[i] == key)
            return table->values + table->valueOffsets[i];
        if (table->keys[i] > key)
            break;
    }
    return nullptr;
}

void ReadTag(const ape::world::ApeTagData* table, uint32_t key, float& out)
{
    if (const uint8_t* value = FindTagValue(table, key))
        std::memcpy(&out, value, sizeof(out));
}

void ReadTagBit(const ape::world::ApeTagData* table, uint32_t key, uint32_t& flags, int bit)
{
    if (const uint8_t* value = FindTagValue(table, key))
        flags = (flags & ~(1u << bit)) | (uint32_t(*value & 1u) << bit);
}

const ape::Vec3 kAxisX = { 1.0f, 0.0f, 0.0f, 0.0f };   // 0x01164B50
const ape::Vec3 kAxisZ = { 0.0f, 0.0f, 1.0f, 0.0f };   // 0x01164B70
const uint8_t kDefaultColor[4] = { 0x80, 0x80, 0x80, 0x80 };   // NOTE: value of 0x01164CA8 assumed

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
        ReadTag(tags, 0xAF9EDBBDu, speedMax);
        ReadTag(tags, 0x216839FBu, speedInterp);
        ReadTag(tags, 0x000110ADu, splineFov);
        ReadTag(tags, 0x216C76DAu, panAngleMaxH);
        ReadTag(tags, 0x216C76E8u, panAngleMaxV);
        ReadTag(tags, 0x66BCC076u, panResistance);
        ReadTag(tags, 0x6A96433Au, panSpeedMax);
        ReadTag(tags, 0x492B3B23u, panDampingH);
        ReadTag(tags, 0x492B3B31u, panDampingV);
        ReadTag(tags, 0x9A056C52u, targetBlend);
        ReadTag(tags, 0xEE3F6AE0u, easeIn);
        ReadTag(tags, 0x230A334Du, easeOut);
        ReadTagBit(tags, 0x9C5022BEu, splineFlags, 28);
        ReadTagBit(tags, 0x791455E7u, splineFlags, 26);
        ReadTag(tags, 0x2F3F8EDBu, tagOffset.x);
        ReadTag(tags, 0x2F3F8EDCu, tagOffset.y);
        ReadTag(tags, 0x2F3F8EDDu, tagOffset.z);
        ReadTagBit(tags, 0x6199CD19u, splineFlags, 27);
    }
    // Without a target spline the camera looks at the target alone.
    if (!targetSpline)
        targetBlend = 1.0f;
}

} // namespace camera
} // namespace sly

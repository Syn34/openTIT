// openTIT - Camera behaviour trigger volumes.
#include "sly/objects/TriggerCameraBehavior.h"

#include "ape/memory/ApeMem.h"

#include "sly/camera/CameraModes.h"
#include "sly/camera/FollowCameraMode.h"
#include "ape/xml/ApeXml.h"
#include "sly/camera/CameraSettings.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/objects/ObjectsHooks.h"

#include "sly/objects/TriggerTuning.h"
#include "sly/objects/TriggerTypes.h"

namespace sly {
namespace objects {

namespace {

constexpr uint32_t kAttr_Behavior = 0xFE3EB08Cu;
// Child element of each behaviour kind's parameters.
constexpr uint32_t kElem_Follow = 0x2C3DD477u;
constexpr uint32_t kElem_Vehicle = 0x2F378F92u;
constexpr uint32_t kElem_Track = 0xFB911A71u;
constexpr uint32_t kElem_Override = 0x243972E7u;
constexpr uint32_t kAttr_Fov = 0x000110ADu;   // "Fov"
constexpr float kUnset = 3.40282347e+38f;
constexpr float kDegToRad = 0.0174532924f;

// A float attribute that keeps the current value when missing.
void ReadFloat(const ape::xml::XmlElement* e, uint32_t name, float& value) { e->GetFloat(name, &value, value); }
void ReadInt(const ape::xml::XmlElement* e, uint32_t name, int32_t& value) { e->GetInt(name, &value, value); }
void ReadVec3(const ape::xml::XmlElement* e, uint32_t name, ape::Vec3& value)
{
    float v[3] = {value.x, value.y, value.z};
    e->GetVec3(name, v, v);
    value = {v[0], v[1], v[2], value.pad};
}

// The Follow mode settings (every Camera.Follow.* value).
void ParseFollow(const ape::xml::XmlElement* e, entity::SettingsBlockB14120& b)
{
    ReadFloat(e, 0xB789D30Bu, b.stepTimeMax);
    ReadFloat(e, kAttr_Fov, b.fOV);
    ReadFloat(e, 0xCE80BA27u, b.offsetZ);
    ReadFloat(e, 0xCE80BA26u, b.offsetY);
    ReadFloat(e, 0x5C37C778u, b.nearClip);
    ReadFloat(e, 0x2060DDF2u, b.colRadius);
    ReadFloat(e, 0x8DC57651u, b.colFractHS);
    ReadFloat(e, 0x11C3A874u, b.colInterp);
    ReadFloat(e, 0xEAAC3ACFu, b.colConeMin);
    ReadFloat(e, 0x8661F9E4u, b.colMomentMax);
    ReadFloat(e, 0xF3738581u, b.colRetract);
    ReadFloat(e, 0x922FF60Du, b.spring);
    ReadFloat(e, 0x807548E2u, b.damping);
    ReadFloat(e, 0xFB4B3F8Eu, b.springEnd);
    ReadFloat(e, 0x144E5053u, b.targetXZ);
    ReadFloat(e, 0x757BBD83u, b.targetYUp);
    ReadFloat(e, 0x057AB58Au, b.targetYDown);
    ReadFloat(e, 0x057EB549u, b.targetYMinSoft);
    ReadFloat(e, 0x057E9877u, b.targetYMaxSoft);
    ReadFloat(e, 0x057EB53Eu, b.targetYMinHard);
    ReadFloat(e, 0x057E986Cu, b.targetYMaxHard);
    ReadInt(e, 0x057ECA8Bu, b.targetYMode);
    ReadFloat(e, 0x9C92C3A9u, b.yShift);
    ReadFloat(e, 0xB3E244E4u, b.lookAheadXZ);
    ReadFloat(e, 0x47DE0237u, b.lookAheadY);
    ReadFloat(e, 0x7964EC63u, b.rotateScalar);
    ReadFloat(e, 0x68F8038Bu, b.rotateInterp);
    ReadFloat(e, 0xEF5ED774u, b.gimbalRadius);
    ReadFloat(e, 0x1BC7EE90u, b.gimbalMin);
    ReadFloat(e, 0x1BC7EDA2u, b.gimbalMax);
    ReadFloat(e, 0x49DA9940u, b.gimbalShift);
    ReadFloat(e, 0x66721F84u, b.gimbalOffsetY);
    ReadFloat(e, 0x66721F85u, b.gimbalOffsetZ);
    ReadFloat(e, 0xF12E8ACEu, b.gimbalScalar);
    ReadFloat(e, 0x37729D20u, b.gimbalInterpV);
    ReadFloat(e, 0x37729D0Eu, b.gimbalInterpD);
    ReadFloat(e, 0xBC6302A6u, b.gimbalInterpReturn);
    ReadInt(e, 0xEF9EA812u, b.gimbalReturn);
}

// The vehicle camera's target settings (the heading return is not read).
void ParseVehicle(const ape::xml::XmlElement* e, camera::VehicleChaseSettings& v)
{
    ReadFloat(e, kAttr_Fov, v.fov);
    ReadVec3(e, 0x8F9D2CF0u, v.localLookAtOffset);
    ReadFloat(e, 0x926B1348u, v.horzInputRotScalar);
    ReadFloat(e, 0x81FE2A70u, v.horzInputRotInterp);
    ReadFloat(e, 0x238FD5A8u, v.lookAtXZInterp);
    ReadFloat(e, 0x44BEE5F6u, v.lookAtYUpInterp);
    ReadFloat(e, 0xDF8310FDu, v.lookAtYDownInterp);
    ReadFloat(e, 0xEF5ED774u, v.gimbalRadius);
    ReadFloat(e, 0x2808107Fu, v.vertGimbalMin);
    ReadFloat(e, 0x28080F91u, v.vertGimbalMax);
    ReadFloat(e, 0x864E9D9Bu, v.vertGimbalRestShift);
    ReadVec3(e, 0xEA87CF75u, v.gimbalOffset);
    ReadFloat(e, 0x109E476Au, v.vertInputRotScalar);
    ReadFloat(e, 0x935F311Eu, v.vertInputRotAccelInterp);
    ReadFloat(e, 0xB1275893u, v.vertInputRotVelInterp);
    ReadFloat(e, 0x9134FDA6u, v.gimbalReturnInterp);
    ReadFloat(e, 0x2060DDF2u, v.colRadius);
    ReadFloat(e, 0x8DC57651u, v.colFractHS);
    ReadFloat(e, 0x11C3A874u, v.colInterp);
    ReadFloat(e, 0xEAAC3ACFu, v.colConeMin);
    ReadFloat(e, 0x8661F9E4u, v.colMomentMax);
    ReadFloat(e, 0xF3738581u, v.colRetract);
}

// The default camera settings override: each attribute given marks its
// field in the override mask (the field's bit, see CameraSettings).
void ParseOverride(const ape::xml::XmlElement* e, camera::CameraSettings& c)
{
    uint32_t mask = 0;
    auto read = [&](uint32_t name, float& value, uint32_t bit) {
        if (e->GetFloat(name, &value, value) == 0)
            mask |= 1u << bit;
    };
    read(0x81042B14u, c.interp, 0);
    read(kAttr_Fov, c.fov, 2);
    {
        float v[3] = {c.posAdjust.x, c.posAdjust.y, c.posAdjust.z};
        if (e->GetVec3(0xFD50EAC3u, v, v) == 0)
            mask |= 1u << 3;
        c.posAdjust = {v[0], v[1], v[2], c.posAdjust.pad};
    }
    read(0xEF5ED774u, c.gimbalRadius, 5);
    read(0x7D74DC12u, c.angleHome, 6);
    read(0xFBCA089Fu, c.angleMin, 7);
    read(0xFBCA07B1u, c.angleMax, 8);
    read(0xB3E244E4u, c.lookAheadXZ, 9);
    read(0x47DE0237u, c.lookAheadY, 10);
    read(0x057EB549u, c.targetYMinSoft, 11);
    read(0x057E9877u, c.targetYMaxSoft, 12);
    read(0x926B1348u, c.horzInputRotScalar, 13);
    read(0x238FD5A8u, c.lookAtXZInterp, 14);
    read(0x44BEE5F6u, c.lookAtYUpInterp, 15);
    read(0xDF8310FDu, c.lookAtYDownInterp, 16);
    read(0x109E476Au, c.vertInputRotScalar, 17);
    read(0xB1275893u, c.vertInputRotVelInterp, 18);
    read(0x2060DDF2u, c.colRadius, 19);
    c.overrideMask = mask;
}

// The track camera's offsets; the rotation is given in degrees.
void ParseTrack(const ape::xml::XmlElement* e, TrackCameraParams& t)
{
    ReadFloat(e, kAttr_Fov, t.fov);
    ReadVec3(e, 0x313AB0C1u, t.offsetPos);
    e->GetVec2(0x313AB844u, t.offsetRot, t.offsetRot);
    if (t.offsetRot[0] == kUnset)
        return;
    t.offsetRot[0] *= kDegToRad;
    t.offsetRot[1] *= kDegToRad;
}

// The deepest (oldest) mode of a type in the camera's stack.
camera::CameraMode* DeepestMode(entity::GameCamera* gameCamera, int32_t type)
{
    camera::CameraMode* found = nullptr;
    for (camera::CameraMode* mode = gameCamera->TopMode(); mode; mode = gameCamera->ModeBelow(mode)) {
        if (mode->GetType() == type)
            found = mode;
    }
    return found;
}

} // namespace

CameraBehaviorTriggerDefDesc::CameraBehaviorTriggerDefDesc(const EntityDefDesc& loader)
    : TriggerDefDesc(0x00400000u | kDefClass_CameraBehaviorTrigger, loader, "TriggerCameraBehavior_")
{
    follow.LoadDefaults();
    vehicle.LoadTuningDefaults();
}

// @func 0x00217470 ParseCameraBehaviorTriggerDef
// After the trigger attributes, the behaviour kind and the child element of
// its parameters.
static void ParseCameraBehaviorTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const EntityDefDesc& loader, const EntityDef* parent,
                                          CameraBehaviorTriggerDefDesc& desc)
{
    desc.Parse(root, elem, loader, parent);
    desc.field_20 = 1;
    elem->GetHash(kAttr_Behavior, &desc.behavior, 0);
    switch (desc.behavior) {
    case CameraBehaviorTriggerDef::kBehavior_Type1Mode:
        if (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Follow))
            ParseFollow(child, desc.follow);
        break;
    case CameraBehaviorTriggerDef::kBehavior_Vehicle:
        if (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Vehicle))
            ParseVehicle(child, desc.vehicle);
        break;
    case CameraBehaviorTriggerDef::kBehavior_Track:
        if (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Track))
            ParseTrack(child, desc.track);
        break;
    case CameraBehaviorTriggerDef::kBehavior_Override:
        if (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Override))
            ParseOverride(child, desc.overrideSettings);
        break;
    default:
        break;
    }
}

// @func 0x002183FC CreateCameraBehaviorTriggerDef
EntityDef* CreateCameraBehaviorTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const EntityDefDesc& loader, const EntityDef* parent)
{
    CameraBehaviorTriggerDefDesc desc(loader);
    ParseCameraBehaviorTriggerDef(root, elem, loader, parent, desc);
    return new CameraBehaviorTriggerDef(desc);
}

// @func 0x00216AB0 CameraBehaviorTriggerDef::CameraBehaviorTriggerDef
CameraBehaviorTriggerDef::CameraBehaviorTriggerDef(const CameraBehaviorTriggerDefDesc& desc)
    : TriggerDef(desc), behavior(desc.behavior)
{
    switch (behavior) {
    case kBehavior_Type1Mode:
        follow = new entity::SettingsBlockB14120(desc.follow);
        break;
    case kBehavior_Vehicle:
        vehicle = new camera::VehicleChaseSettings(desc.vehicle);
        break;
    case kBehavior_Track:
        track = new TrackCameraParams(desc.track);
        break;
    case kBehavior_Override:
        overrideSettings = new camera::CameraSettings(desc.overrideSettings);
        break;
    default:
        break;
    }
}

// @func 0x002172A8 CameraBehaviorTriggerDef::~CameraBehaviorTriggerDef
// @func 0x00217374 CameraBehaviorTriggerDef::~CameraBehaviorTriggerDef (deleting)
CameraBehaviorTriggerDef::~CameraBehaviorTriggerDef()
{
    delete overrideSettings;
    delete follow;
    delete vehicle;
    delete track;
}

// @func 0x00218DD8 CameraBehaviorTrigger::ApplyBehavior
// Characters take the Follow, Track and override behaviours, vehicles the
// vehicle and override ones; the deepest mode of the kind gets the values.
void CameraBehaviorTrigger::ApplyBehavior(Entity* entity)
{
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (!gameCamera || !entity)
        return;
    const auto* ownDef = static_cast<const CameraBehaviorTriggerDef*>(def);
    const bool character = entity->HasTypeBit(kType_Character);
    const bool vehicle = (EntityClass2(entity) & 0x400) != 0;
    switch (ownDef->behavior) {
    case CameraBehaviorTriggerDef::kBehavior_Type1Mode: {
        auto* mode = character ? static_cast<camera::FollowCameraMode*>(DeepestMode(gameCamera, camera::kCamMode_Follow))
                               : nullptr;
        if (!mode || !ownDef->follow)
            return;
        mode->settings = *ownDef->follow;
        mode->changedA = 0xFFFFFFFFu;
        mode->changedB |= 0x1Fu;
        mode->gimbalReturn = (ownDef->follow->gimbalReturn & 1) != 0;
        break;
    }
    case CameraBehaviorTriggerDef::kBehavior_Vehicle: {
        auto* mode = vehicle ? static_cast<camera::VehicleCameraMode*>(DeepestMode(gameCamera, camera::kCamMode_Vehicle))
                             : nullptr;
        if (!mode || !ownDef->vehicle)
            return;
        // Everything but the heading return.
        camera::VehicleChaseSettings& target = mode->goalSettings;
        const camera::VehicleChaseSettings heading = target;
        target = *ownDef->vehicle;
        target.headingReturnMinTimeDefault = heading.headingReturnMinTimeDefault;
        target.headingReturnMinTimeFwd = heading.headingReturnMinTimeFwd;
        target.headingReturnMinTimeReverse = heading.headingReturnMinTimeReverse;
        target.headingReturnLowMaxRotSpeed = heading.headingReturnLowMaxRotSpeed;
        target.headingReturnHighMaxRotSpeed = heading.headingReturnHighMaxRotSpeed;
        target.headingReturnLowSin = heading.headingReturnLowSin;
        target.headingReturnHighSin = heading.headingReturnHighSin;
        target.headingReturnFullSpeedElapsedTime = heading.headingReturnFullSpeedElapsedTime;
        break;
    }
    case CameraBehaviorTriggerDef::kBehavior_Track: {
        auto* mode = character ? static_cast<camera::TrackCameraMode*>(DeepestMode(gameCamera, camera::kCamMode_Track))
                               : nullptr;
        const TrackCameraParams* params = ownDef->track;
        if (!mode || !params)
            return;
        if (params->fov >= 0.0f)
            mode->targetFov = params->fov;
        if (params->offsetPos.x != kUnset)
            mode->targetOffsetPos = params->offsetPos;
        if (params->offsetRot[0] != kUnset) {
            mode->targetOffsetRot[0] = params->offsetRot[0];
            mode->targetOffsetRot[1] = params->offsetRot[1];
        }
        break;
    }
    case CameraBehaviorTriggerDef::kBehavior_Override: {
        if (!character && !vehicle)
            return;
        auto* mode = static_cast<camera::DefaultCameraMode*>(DeepestMode(gameCamera, camera::kCamMode_Default));
        if (mode && ownDef->overrideSettings)
            mode->PushOverride(ownDef->overrideSettings, false);
        break;
    }
    default:
        break;
    }
}

// @func 0x00218980 CameraBehaviorTriggerDef::Spawn
Entity* CameraBehaviorTriggerDef::Spawn(EntityPlacement* placement)
{
    if (TriggerPlacementSkips(placement, (placement->flags & kDefClass_CameraBehaviorTrigger) != 0))
        return nullptr;
    TriggerInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x01400000u;
    placement->FillInstanceDesc(desc);
    CameraBehaviorTrigger* trigger = new CameraBehaviorTrigger(desc);
    trigger->OnSpawn();
    return trigger;
}

// @func 0x00218D30 CameraBehaviorTrigger::~CameraBehaviorTrigger (deleting)
CameraBehaviorTrigger::~CameraBehaviorTrigger() = default;

// @func 0x00218D78 CameraBehaviorTrigger::Update
bool CameraBehaviorTrigger::Update(float dt)
{
    // Disabled volumes do not even process their reports.
    if (IsEnabled())
        return TriggerBase::Update(dt);
    return true;
}

// @func 0x0021941C CameraBehaviorTrigger::OnEnter
// Only player characters (or player vehicles, class2 flag 0x400) count.
void CameraBehaviorTrigger::OnEnter(Entity* entity)
{
    if (!entity)
        return;
    const bool character = entity->HasTypeBit(kType_Character);
    const bool vehicle = (EntityClass2(entity) & 0x400) != 0;
    if ((!character && !vehicle) || !EntityIsPlayer(entity))
        return;
    TriggerBase::OnEnter(entity);
    ApplyBehavior(entity);
}

// @func 0x002194DC CameraBehaviorTrigger::OnExit
void CameraBehaviorTrigger::OnExit(Entity* entity)
{
    // Entity type bit of the camera behaviour volumes (+0xC0 0x01000000).
    constexpr uint32_t kType_CameraBehaviorTrigger = 24;
    // Only characters and vehicles count; others do not even leave the
    // volume's list.
    if (!entity || (!entity->HasTypeBit(kType_Character) && !(EntityClass2(entity) & 0x400)))
        return;
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (gameCamera) {
        const auto* ownDef = static_cast<const CameraBehaviorTriggerDef*>(def);
        if (!entity->watchers)
            entity->watchers = new ape::ApeTArray<void*>();
        // The newest other behaviour volume the entity is in takes over.
        CameraBehaviorTrigger* next = nullptr;
        for (size_t i = entity->watchers->Count(); i-- > 0;) {
            auto* other = static_cast<Entity*>((*entity->watchers)[i]);
            if (!other || !other->HasTypeBit(kType_CameraBehaviorTrigger) || other == this)
                continue;
            auto* trigger = static_cast<CameraBehaviorTrigger*>(other);
            if (static_cast<const CameraBehaviorTriggerDef*>(trigger->def)->behavior ==
                CameraBehaviorTriggerDef::kBehavior_Override)
                continue;
            next = trigger;
            break;
        }

        if (next) {
            next->ApplyBehavior(entity);
        } else {
            // The deepest mode of a type in the camera's stack.
            auto deepest = [gameCamera](int32_t type) {
                camera::CameraMode* found = nullptr;
                for (camera::CameraMode* mode = gameCamera->TopMode(); mode; mode = gameCamera->ModeBelow(mode)) {
                    if (mode->GetType() == type)
                        found = mode;
                }
                return found;
            };
            switch (ownDef->behavior) {
            case CameraBehaviorTriggerDef::kBehavior_Type1Mode:
                if (camera::CameraMode* mode = deepest(1))
                    CameraModeType1Reset(mode);
                break;
            case CameraBehaviorTriggerDef::kBehavior_Vehicle:
                if (camera::CameraMode* mode = deepest(camera::kCamMode_Vehicle))
                    static_cast<camera::VehicleCameraMode*>(mode)->LoadTargetSettings();
                break;
            case CameraBehaviorTriggerDef::kBehavior_Override: {
                camera::CameraSettings* settings = ownDef->overrideSettings;
                for (camera::CameraMode* mode = gameCamera->TopMode(); mode; mode = gameCamera->ModeBelow(mode)) {
                    if (mode->GetType() == camera::kCamMode_Default) {
                        if (settings)
                            static_cast<camera::DefaultCameraMode*>(mode)->RemoveOverride(settings);
                        break;
                    }
                }
                break;
            }
            default:
                break;
            }
        }
    }
    TriggerBase::OnExit(entity);
}

// @func 0x00219864 CameraBehaviorTrigger::IsDebugDisplayed
bool CameraBehaviorTrigger::IsDebugDisplayed() const
{
    return TriggerDebugSwitch(g_debugDisplayTriggerCameraBehavior.Get());
}

} // namespace objects
} // namespace sly

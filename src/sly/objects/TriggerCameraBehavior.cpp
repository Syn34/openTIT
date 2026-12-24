// openTIT - Camera behaviour trigger volumes.
#include "sly/objects/TriggerCameraBehavior.h"
#include "ape/core/ApeString.h"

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

constexpr uint32_t kAttr_Behavior = ape::NameHash("BehaviorType");
// Child element of each behaviour kind's parameters.
constexpr uint32_t kElem_Follow = ape::NameHash("FollowParams");
constexpr uint32_t kElem_Vehicle = ape::NameHash("VehicleParams");
constexpr uint32_t kElem_Track = ape::NameHash("TrackParams");
constexpr uint32_t kElem_Default = ape::NameHash("DefaultParams");
constexpr uint32_t kAttr_Fov = ape::NameHash("Fov");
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
    ReadFloat(e, ape::NameHash("StepTimeMax"), b.stepTimeMax);
    ReadFloat(e, kAttr_Fov, b.fOV);
    ReadFloat(e, ape::NameHash("OffsetZ"), b.offsetZ);
    ReadFloat(e, ape::NameHash("OffsetY"), b.offsetY);
    ReadFloat(e, ape::NameHash("NearClip"), b.nearClip);
    ReadFloat(e, ape::NameHash("ColRadius"), b.colRadius);
    ReadFloat(e, ape::NameHash("ColFractHS"), b.colFractHS);
    ReadFloat(e, ape::NameHash("ColInterp"), b.colInterp);
    ReadFloat(e, ape::NameHash("ColConeMin"), b.colConeMin);
    ReadFloat(e, ape::NameHash("ColMomentMax"), b.colMomentMax);
    ReadFloat(e, ape::NameHash("ColRetract"), b.colRetract);
    ReadFloat(e, ape::NameHash("Spring"), b.spring);
    ReadFloat(e, ape::NameHash("damping"), b.damping);
    ReadFloat(e, ape::NameHash("SpringEnd"), b.springEnd);
    ReadFloat(e, ape::NameHash("TargetXZ"), b.targetXZ);
    ReadFloat(e, ape::NameHash("TargetYUp"), b.targetYUp);
    ReadFloat(e, ape::NameHash("TargetYDown"), b.targetYDown);
    ReadFloat(e, 0x057EB549u, b.targetYMinSoft);
    ReadFloat(e, 0x057E9877u, b.targetYMaxSoft);
    ReadFloat(e, 0x057EB53Eu, b.targetYMinHard);
    ReadFloat(e, 0x057E986Cu, b.targetYMaxHard);
    ReadInt(e, ape::NameHash("TargetYMode"), b.targetYMode);
    ReadFloat(e, ape::NameHash("YShift"), b.yShift);
    ReadFloat(e, ape::NameHash("LookAheadXZ"), b.lookAheadXZ);
    ReadFloat(e, ape::NameHash("LookAheadY"), b.lookAheadY);
    ReadFloat(e, ape::NameHash("RotScalar"), b.rotateScalar);
    ReadFloat(e, ape::NameHash("RotInterp"), b.rotateInterp);
    ReadFloat(e, ape::NameHash("GimbalRadius"), b.gimbalRadius);
    ReadFloat(e, ape::NameHash("GimbalMin"), b.gimbalMin);
    ReadFloat(e, ape::NameHash("GimbalMax"), b.gimbalMax);
    ReadFloat(e, ape::NameHash("GimbalShift"), b.gimbalShift);
    ReadFloat(e, ape::NameHash("GimbalOffsetY"), b.gimbalOffsetY);
    ReadFloat(e, ape::NameHash("GimbalOffsetZ"), b.gimbalOffsetZ);
    ReadFloat(e, ape::NameHash("GimbalScalar"), b.gimbalScalar);
    ReadFloat(e, ape::NameHash("GimbalInterpV"), b.gimbalInterpV);
    ReadFloat(e, ape::NameHash("GimbalInterpD"), b.gimbalInterpD);
    ReadFloat(e, ape::NameHash("GimbalInterpReturn"), b.gimbalInterpReturn);
    ReadInt(e, ape::NameHash("GimbalReturn"), b.gimbalReturn);
}

// The vehicle camera's target settings (the heading return is not read).
void ParseVehicle(const ape::xml::XmlElement* e, camera::VehicleChaseSettings& v)
{
    ReadFloat(e, kAttr_Fov, v.fov);
    ReadVec3(e, ape::NameHash("LocalLookAtOffset"), v.localLookAtOffset);
    ReadFloat(e, ape::NameHash("HorzInputRotScalar"), v.horzInputRotScalar);
    ReadFloat(e, ape::NameHash("HorzInputRotInterp"), v.horzInputRotInterp);
    ReadFloat(e, ape::NameHash("LookAtXZInterp"), v.lookAtXZInterp);
    ReadFloat(e, ape::NameHash("LookAtYUpInterp"), v.lookAtYUpInterp);
    ReadFloat(e, ape::NameHash("LookAtYDownInterp"), v.lookAtYDownInterp);
    ReadFloat(e, ape::NameHash("GimbalRadius"), v.gimbalRadius);
    ReadFloat(e, ape::NameHash("VertGimbalMin"), v.vertGimbalMin);
    ReadFloat(e, ape::NameHash("VertGimbalMax"), v.vertGimbalMax);
    ReadFloat(e, ape::NameHash("VertGimbalRestShift"), v.vertGimbalRestShift);
    ReadVec3(e, ape::NameHash("GimbalOffset"), v.gimbalOffset);
    ReadFloat(e, ape::NameHash("VertInputRotScalar"), v.vertInputRotScalar);
    ReadFloat(e, ape::NameHash("VertInputRotAccelInterp"), v.vertInputRotAccelInterp);
    ReadFloat(e, ape::NameHash("VertInputRotVelInterp"), v.vertInputRotVelInterp);
    ReadFloat(e, ape::NameHash("GimbalReturnInterp"), v.gimbalReturnInterp);
    ReadFloat(e, ape::NameHash("ColRadius"), v.colRadius);
    ReadFloat(e, ape::NameHash("ColFractHS"), v.colFractHS);
    ReadFloat(e, ape::NameHash("ColInterp"), v.colInterp);
    ReadFloat(e, ape::NameHash("ColConeMin"), v.colConeMin);
    ReadFloat(e, ape::NameHash("ColMomentMax"), v.colMomentMax);
    ReadFloat(e, ape::NameHash("ColRetract"), v.colRetract);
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
    read(ape::NameHash("Interp"), c.interp, 0);
    read(kAttr_Fov, c.fov, 2);
    {
        float v[3] = {c.posAdjust.x, c.posAdjust.y, c.posAdjust.z};
        if (e->GetVec3(ape::NameHash("PosAdjust"), v, v) == 0)
            mask |= 1u << 3;
        c.posAdjust = {v[0], v[1], v[2], c.posAdjust.pad};
    }
    read(ape::NameHash("GimbalRadius"), c.gimbalRadius, 5);
    read(ape::NameHash("AngleHome"), c.angleHome, 6);
    read(ape::NameHash("AngleMin"), c.angleMin, 7);
    read(ape::NameHash("AngleMax"), c.angleMax, 8);
    read(ape::NameHash("LookAheadXZ"), c.lookAheadXZ, 9);
    read(ape::NameHash("LookAheadY"), c.lookAheadY, 10);
    read(0x057EB549u, c.targetYMinSoft, 11);
    read(0x057E9877u, c.targetYMaxSoft, 12);
    read(ape::NameHash("HorzInputRotScalar"), c.horzInputRotScalar, 13);
    read(ape::NameHash("LookAtXZInterp"), c.lookAtXZInterp, 14);
    read(ape::NameHash("LookAtYUpInterp"), c.lookAtYUpInterp, 15);
    read(ape::NameHash("LookAtYDownInterp"), c.lookAtYDownInterp, 16);
    read(ape::NameHash("VertInputRotScalar"), c.vertInputRotScalar, 17);
    read(ape::NameHash("VertInputRotVelInterp"), c.vertInputRotVelInterp, 18);
    read(ape::NameHash("ColRadius"), c.colRadius, 19);
    c.overrideMask = mask;
}

// The track camera's offsets; the rotation is given in degrees.
void ParseTrack(const ape::xml::XmlElement* e, TrackCameraParams& t)
{
    ReadFloat(e, kAttr_Fov, t.fov);
    ReadVec3(e, ape::NameHash("OffsetPos"), t.offsetPos);
    e->GetVec2(ape::NameHash("OffsetRot"), t.offsetRot, t.offsetRot);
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
        if (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Default))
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

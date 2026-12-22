// openTIT - Game script commands, eighth block (Impulse to MapEntityToVar).
#include "sly/levels/script/ScriptCommand.h"
#include "sly/levels/script/ScriptCommands.h"

#include "ape/core/ApeString.h"

#include <cmath>
#include "sly/game/Upgrades.h"
#include "sly/levels/GameServices.h"
#include "sly/levels/LevelServices.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/PropEntities.h"
#include "sly/objects/Vehicle.h"

namespace sly {
namespace levels {

namespace {
constexpr uint32_t kAttrEntity = AnimHash("Entity");
constexpr uint32_t kAttrObject = AnimHash("object");
constexpr uint32_t kAttrChild = AnimHash("Child");
constexpr uint32_t kAttrImpulse = AnimHash("Impulse");
constexpr uint32_t kAttrRandomDir = AnimHash("RandomDir");
constexpr uint32_t kAttrAngular = AnimHash("angular");
constexpr uint32_t kAttrImpulseBit29 = 0x6BAA379Fu;  // NOTE: name unknown
constexpr uint32_t kAttrImpulseBit28 = 0x099CBC7Cu;  // NOTE: name unknown
constexpr uint32_t kAttrInputPoints = AnimHash("InputPoints");
constexpr uint32_t kAttrInputMover1C = 0xB3106A84u;  // NOTE: name unknown
constexpr uint32_t kAttrDoReset = AnimHash("DoReset");
constexpr uint32_t kAttrCameraWeight = AnimHash("CameraWeight");
constexpr uint32_t kAttrDuration = AnimHash("duration");
constexpr uint32_t kAttrCurve = AnimHash("Curve");
constexpr uint32_t kAttrExponent = AnimHash("Exponent");
constexpr uint32_t kCurve_Exp = AnimHash("Exp");
constexpr uint32_t kCurve_8105148C = 0x8105148Cu;     // NOTE: name unknown; exponent 0.5
constexpr uint32_t kAttrKill14 = 0x66D71193u;         // NOTE: name unknown
constexpr uint32_t kAttrKill15 = 0x739CF08Bu;         // NOTE: name unknown
constexpr uint32_t kAttrName = AnimHash("Name");
constexpr uint32_t kAttrLevel = AnimHash("level");
constexpr uint32_t kAttrObjectVar = AnimHash("ObjectVar");
constexpr uint32_t kAttrFromObjVar = AnimHash("fromObjVar");
constexpr uint32_t kAttrTrigger = AnimHash("trigger");
constexpr uint32_t kAttrSpawner = AnimHash("Spawner");
constexpr uint32_t kAttrSpawnerGroup = AnimHash("SpawnerGroup");
constexpr uint32_t kAttrLaser = AnimHash("laser");
constexpr uint32_t kAttrLaserField = AnimHash("LaserField");
constexpr uint32_t kAttrLaserGroup = AnimHash("LaserGroup");
constexpr uint32_t kAttrHudObj = AnimHash("HudObj");

const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};
// Physics component flag (+0x1A0): steer with field_2A0 on the next step.
constexpr uint32_t kPhysicsSteerPending = 0x00800000u;
} // namespace

// ---------------------------------------------------------------------------
// Impulse: pushes an entity's physics body.

class ImpulseCommand : public ApeAnimScriptCommand {
public:
    ImpulseCommand();
    explicit ImpulseCommand(XmlElement* element);
    ~ImpulseCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    ape::Vec3 m_impulse = {0.0f, 0.0f, 0.0f, 0.0f};  // +0x10 "Impulse"
    uint32_t m_object = 0;                           // +0x20 "object"
    uint32_t m_entity = 0;                           // +0x24 "Entity"
    // +0x28 bit field (bits 31..28).
    bool m_randomDir = false;  // bit 31 "RandomDir"
    bool m_angular = false;    // bit 30 "angular"
    bool m_bit29 = false;      // bit 29 attribute 0x6BAA379F
    bool m_bit28 = false;      // bit 28 attribute 0x099CBC7C
};

// @func 0x0007F5F0 ImpulseCommand::ImpulseCommand
ImpulseCommand::ImpulseCommand() = default;

// @func 0x0007F670 ImpulseCommand::ImpulseCommand
ImpulseCommand::ImpulseCommand(XmlElement* element)
{
    if (element->GetHash(kAttrEntity, &m_entity, 0) != ape::xml::kQuery_Ok &&
        element->GetHash(kAttrObject, &m_object, 0) != ape::xml::kQuery_Ok) {
        return;
    }
    element->GetVec3(kAttrImpulse, &m_impulse.x, &kZero.x);
    element->GetBool(kAttrRandomDir, &m_randomDir, m_randomDir);
    element->GetBool(kAttrAngular, &m_angular, m_angular);
    element->GetBool(kAttrImpulseBit29, &m_bit29, m_bit29);
    element->GetBool(kAttrImpulseBit28, &m_bit28, m_bit28);
}

// @func 0x0007F874 ImpulseCommand::~ImpulseCommand
// @func 0x0007F8A4 ImpulseCommand::~ImpulseCommand (deleting)
ImpulseCommand::~ImpulseCommand() = default;

// @func 0x0007F8FC ImpulseCommand::Create
ApeAnimScriptCommand* ImpulseCommand::Create(XmlElement* element) const
{
    return new ImpulseCommand(element);
}

// @func 0x0007F980 ImpulseCommand::Execute
// The impulse is given in the entity's frame (RandomDir scales each axis by
// a random unit direction). Characters steer their physics component with
// it, relative to their current velocity (vertically only with bit 29,
// horizontally unless bit 28); rigid bodies and vehicles are pushed at their
// centre (bits 29 / 28 cancel the current vertical / horizontal velocity
// first), or with "angular" get it as a rotational impulse.
void ImpulseCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* /*state*/)
{
    entity::Entity* target = nullptr;
    if (m_object) {
        if (ape::ApeAnimScriptObjectVar* var = FindObjectVar(instance, m_object))
            target = entity::EntityFromWorldObject(var->GetSceneObject(), false, false);
    }
    if (!target && m_entity)
        target = reinterpret_cast<entity::Entity*>(FindEntity(m_entity));
    if (!target)
        return;

    const ape::Matrix34& frame = target->transform;
    ape::Vec3 impulse = {
        frame.xAxis.x * m_impulse.x + frame.yAxis.x * m_impulse.y + frame.zAxis.x * m_impulse.z,
        frame.xAxis.y * m_impulse.x + frame.yAxis.y * m_impulse.y + frame.zAxis.y * m_impulse.z,
        frame.xAxis.z * m_impulse.x + frame.yAxis.z * m_impulse.y + frame.zAxis.z * m_impulse.z,
        0.0f};
    if (m_randomDir) {
        const float x = ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom);
        const float y = ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom);
        const float z = ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom);
        const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
        impulse.x *= x * inv;
        impulse.y *= y * inv;
        impulse.z *= z * inv;
    }

    // Cancels the parts of `velocity` the bits ask for.
    auto cancelVelocity = [this, &impulse](const ape::Vec3& velocity) {
        if (m_bit29)
            impulse.y -= velocity.y;
        if (m_bit28) {
            impulse.x -= velocity.x;
            impulse.z -= velocity.z;
        }
    };

    if (target->HasTypeBit(3)) {
        auto* physics = static_cast<components::PhysicsComponent*>(target->GetComponent00());
        if (!physics || m_angular)
            return;
        const ape::Vec3& velocity = physics->field_250;
        if (m_bit29)
            impulse.y += velocity.y;
        if (!m_bit28) {
            impulse.x += velocity.x;
            impulse.z += velocity.z;
        }
        // The physics component's steering vector (flag bit 23).
        physics->field_2A0 = impulse;
        physics->flags |= kPhysicsSteerPending;
    } else if (target->HasTypeBit(5)) {
        auto* body = static_cast<entity::TargetableCBase*>(target);
        if (m_angular) {
            body->ApplyImpulse(impulse);
            return;
        }
        cancelVelocity(body->GetVelocity());
        const float mass = body->Mass();
        body->ApplyPointImpulse({impulse.x * mass, impulse.y * mass, impulse.z * mass, 0.0f}, body->Position());
    } else if (target->HasTypeBit(64 + 10)) {
        auto* vehicle = static_cast<objects::VehicleEntity*>(target);
        if (m_angular) {
            vehicle->SetAngularVelocity(impulse);
            return;
        }
        cancelVelocity(vehicle->GetVelocity());
        const float mass = vehicle->GetMass();
        const ape::Vec3 centre = vehicle->GetCenterOfMass();
        vehicle->ApplyPointImpulse({impulse.x * mass, impulse.y * mass, impulse.z * mass, 0.0f}, centre);
    }
}

// ---------------------------------------------------------------------------
// InputMover

class InputMoverCommand : public ApeAnimScriptCommand {
public:
    InputMoverCommand();
    ~InputMoverCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;        // +0x0C "object"
    uint32_t m_entity = 0;        // +0x10 "Entity"
    WorldObject* m_mover = nullptr; // +0x14 mover found by the last Execute
    float m_inputPoints = -1.0f;  // +0x18 "InputPoints"
    bool m_flag1C = false;        // +0x1C attribute 0xB3106A84
    bool m_hasInputPoints = false;// +0x1D
    bool m_doReset = false;       // +0x1E "DoReset"
};

// @func 0x0007FFA8 InputMoverCommand::InputMoverCommand
InputMoverCommand::InputMoverCommand() = default;

// @func 0x0073D3B8 InputMoverCommand::~InputMoverCommand
// @func 0x0073D3E8 InputMoverCommand::~InputMoverCommand (deleting)
InputMoverCommand::~InputMoverCommand() = default;

// @func 0x00080010 InputMoverCommand::Create
ApeAnimScriptCommand* InputMoverCommand::Create(XmlElement* element) const
{
    auto* command = new InputMoverCommand();
    element->GetHash(kAttrEntity, &command->m_entity, 0);
    element->GetHash(kAttrObject, &command->m_object, command->m_object);
    if (element->GetFloat(kAttrInputPoints, &command->m_inputPoints, command->m_inputPoints) ==
        ape::xml::kQuery_Ok)
        command->m_hasInputPoints = true;
    element->GetBool(kAttrInputMover1C, &command->m_flag1C, command->m_flag1C);
    element->GetBool(kAttrDoReset, &command->m_doReset, command->m_doReset);
    return command;
}

// @func 0x00080170 InputMoverCommand::Execute
void InputMoverCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = ResolveEntity(instance, m_object, m_entity);
    m_mover = (entity && EntityIsInputMover(entity)) ? entity : nullptr;
    if (!m_mover)
        return;
    if (m_hasInputPoints)
        InputMoverSetPoints(m_mover, m_inputPoints, m_flag1C);
    if (m_doReset)
        InputMoverReset(m_mover);
}

// ---------------------------------------------------------------------------
// Hash 0x96EE417F (name unknown): blends the camera weight with a curve.

class CameraWeightCommand : public ApeAnimScriptCommand {
public:
    CameraWeightCommand();
    explicit CameraWeightCommand(XmlElement* element);
    ~CameraWeightCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    float m_cameraWeight = 1.0f;  // +0x0C "CameraWeight"
    float m_duration = 0.0f;      // +0x10 "duration"
    float m_exponent = 1.0f;      // +0x14 "Exponent" (default from "Curve")
};

// @func 0x000802E0 CameraWeightCommand::CameraWeightCommand
CameraWeightCommand::CameraWeightCommand() = default;

// @func 0x0073D440 CameraWeightCommand::~CameraWeightCommand
// @func 0x0073D470 CameraWeightCommand::~CameraWeightCommand (deleting)
CameraWeightCommand::~CameraWeightCommand() = default;

// @func 0x00080340 CameraWeightCommand::CameraWeightCommand
CameraWeightCommand::CameraWeightCommand(XmlElement* element)
{
    element->GetFloat(kAttrCameraWeight, &m_cameraWeight, 1.0f);
    element->GetFloat(kAttrDuration, &m_duration, 0.0f);
    uint32_t curve = 0;
    if (element->GetHash(kAttrCurve, &curve, 0) == ape::xml::kQuery_Ok) {
        // The curve name only picks the default exponent.
        if (curve == kCurve_8105148C)
            m_exponent = 0.5f;
        else if (curve == kCurve_Exp)
            m_exponent = 2.0f;
        else
            m_exponent = 1.0f;
    }
    element->GetFloat(kAttrExponent, &m_exponent, m_exponent);
    if (m_duration < 0.0f)
        m_duration = 0.0f;
}

// @func 0x000804DC CameraWeightCommand::Create
ApeAnimScriptCommand* CameraWeightCommand::Create(XmlElement* element) const
{
    return new CameraWeightCommand(element);
}

// @func 0x0008054C CameraWeightCommand::Execute
void CameraWeightCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    CameraBlendWeight(m_cameraWeight, m_duration, m_exponent);
}

// ---------------------------------------------------------------------------
// Hash 0x78811B3A (name unknown): acts on the boss "MsDecibel".

class MsDecibelCommand : public ApeAnimScriptCommand {
public:
    MsDecibelCommand();
    ~MsDecibelCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;
};

// @func 0x0008058C MsDecibelCommand::MsDecibelCommand
MsDecibelCommand::MsDecibelCommand() = default;

// @func 0x000805CC MsDecibelCommand::~MsDecibelCommand
// @func 0x000805FC MsDecibelCommand::~MsDecibelCommand (deleting)
MsDecibelCommand::~MsDecibelCommand() = default;

// @func 0x00080654 MsDecibelCommand::Create
ApeAnimScriptCommand* MsDecibelCommand::Create(XmlElement*) const
{
    return new MsDecibelCommand();
}

// @func 0x000806D4 MsDecibelCommand::Execute
// Pokes the level's decibel meter entity (fixed name 0xCD4F65FC).
void MsDecibelCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    WorldObject* meter = FindEntity(kDecibelMeterEntity);
    if (meter && EntityHasListener(meter))
        DecibelMeterTrigger(meter);
}

// ---------------------------------------------------------------------------
// Kill

class KillCommand : public ApeAnimScriptCommand {
public:
    KillCommand();
    ~KillCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;   // +0x0C "object"
    uint32_t m_child = 0;    // +0x10 "Child"
    bool m_flag14 = false;   // +0x14 attribute 0x66D71193
    bool m_flag15 = false;   // +0x15 attribute 0x739CF08B
};

// @func 0x00080720 KillCommand::KillCommand
KillCommand::KillCommand() = default;

// @func 0x0073D4C8 KillCommand::~KillCommand
// @func 0x0073D4F8 KillCommand::~KillCommand (deleting)
KillCommand::~KillCommand() = default;

// @func 0x00080778 KillCommand::Create
ApeAnimScriptCommand* KillCommand::Create(XmlElement* element) const
{
    auto* command = new KillCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrChild, &command->m_child, command->m_child);
    element->GetBool(kAttrKill14, &command->m_flag14, command->m_flag14);
    element->GetBool(kAttrKill15, &command->m_flag15, command->m_flag15);
    return command;
}

// @func 0x0008088C KillCommand::Execute
// Kills an entity (or a child of it). Killable entities may instead take
// damage equal to their health (attribute 0x66D71193). Unless attribute
// 0x739CF08B is set, the object variable is cleared afterwards.
void KillCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    ape::ApeAnimScriptObjectVar* var = FindObjectVar(instance, m_object);
    if (var && !var->GetObject())
        var = nullptr;
    WorldObject* entity = var ? EntityFromObject(var->GetObject()) : nullptr;
    if (!entity) {
        var = nullptr;
        entity = FindEntity(m_object);
    }
    if (entity) {
        if (EntityIsAlive(entity) && m_child != 0)
            entity = EntityFindChild(entity, m_child);
        if (entity && EntityIsAlive(entity)) {
            if (EntityHasClassFlag(entity, kEntityClass_Killable) && m_flag14)
                EntityApplyDamage(entity, EntityHealth(entity));
            else
                EntityRelease(entity, true);
        }
    }
    if (var && m_child == 0 && !m_flag15) {
        var->SetObject(nullptr);
        var->SetAnimController(nullptr);
    }
}

// ---------------------------------------------------------------------------
// KillSequence

class KillSequenceCommand : public ApeAnimScriptCommand {
public:
    KillSequenceCommand();
    ~KillSequenceCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_name = 0;  // +0x0C "Name"
};

// @func 0x00080A88 KillSequenceCommand::KillSequenceCommand
KillSequenceCommand::KillSequenceCommand() = default;

// @func 0x0073D550 KillSequenceCommand::~KillSequenceCommand
// @func 0x0073D580 KillSequenceCommand::~KillSequenceCommand (deleting)
KillSequenceCommand::~KillSequenceCommand() = default;

// @func 0x00080AD0 KillSequenceCommand::Create
ApeAnimScriptCommand* KillSequenceCommand::Create(XmlElement* element) const
{
    auto* command = new KillSequenceCommand();
    element->GetHash(kAttrName, &command->m_name, 0);
    return command;
}

// @func 0x00080B74 KillSequenceCommand::Execute
void KillSequenceCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    KillSequence(m_name);
}

// ---------------------------------------------------------------------------
// LoadLevel

class LoadLevelCommand : public ApeAnimScriptCommand {
public:
    LoadLevelCommand();
    ~LoadLevelCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_level = 0;  // +0x0C "level"
};

// @func 0x00080B9C LoadLevelCommand::LoadLevelCommand
LoadLevelCommand::LoadLevelCommand() = default;

// @func 0x0073D5D8 LoadLevelCommand::~LoadLevelCommand
// @func 0x0073D608 LoadLevelCommand::~LoadLevelCommand (deleting)
LoadLevelCommand::~LoadLevelCommand() = default;

// @func 0x00080BE4 LoadLevelCommand::Create
ApeAnimScriptCommand* LoadLevelCommand::Create(XmlElement* element) const
{
    auto* command = new LoadLevelCommand();
    element->GetHash(kAttrLevel, &command->m_level, 0);
    return command;
}

// @func 0x00080C88 LoadLevelCommand::Execute
void LoadLevelCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    if (m_level == 0)
        return;
    // Asking for the current level restarts it.
    if (CurrentLevelName() == m_level)
        RestartLevel();
    else
        ChangeLevel(m_level);
}

// ---------------------------------------------------------------------------
// MapEntityToVar: binds an object variable to a game object of some kind.

class MapEntityToVarCommand : public ApeAnimScriptCommand {
public:
    MapEntityToVarCommand();
    explicit MapEntityToVarCommand(XmlElement* element);
    ~MapEntityToVarCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_objectVar = 0;     // +0x0C "ObjectVar": variable to set
    uint32_t m_fromObjVar = 0;    // +0x10 "fromObjVar"
    uint32_t m_entity = 0;        // +0x14 "Entity"
    uint32_t m_trigger = 0;       // +0x18 "trigger"
    uint32_t m_spawner = 0;       // +0x1C "Spawner"
    uint32_t m_spawnerGroup = 0;  // +0x20 "SpawnerGroup"
    uint32_t m_laser = 0;         // +0x24 "laser"
    uint32_t m_laserField = 0;    // +0x28 "LaserField"
    uint32_t m_laserGroup = 0;    // +0x2C "LaserGroup"
    uint32_t m_hudObj = 0;        // +0x30 "HudObj"
    uint32_t m_child = 0;         // +0x34 "Child"
};

// @func 0x00080CF8 MapEntityToVarCommand::MapEntityToVarCommand
MapEntityToVarCommand::MapEntityToVarCommand() = default;

// @func 0x0073D660 MapEntityToVarCommand::~MapEntityToVarCommand
// @func 0x0073D690 MapEntityToVarCommand::~MapEntityToVarCommand (deleting)
MapEntityToVarCommand::~MapEntityToVarCommand() = default;

// @func 0x00080D68 MapEntityToVarCommand::MapEntityToVarCommand
MapEntityToVarCommand::MapEntityToVarCommand(XmlElement* element)
{
    element->GetHash(kAttrObjectVar, &m_objectVar, 0);
    element->GetHash(kAttrFromObjVar, &m_fromObjVar, 0);
    element->GetHash(kAttrEntity, &m_entity, 0);
    element->GetHash(kAttrTrigger, &m_trigger, 0);
    element->GetHash(kAttrSpawner, &m_spawner, 0);
    element->GetHash(kAttrSpawnerGroup, &m_spawnerGroup, 0);
    element->GetHash(kAttrLaser, &m_laser, 0);
    element->GetHash(kAttrLaserField, &m_laserField, 0);
    element->GetHash(kAttrLaserGroup, &m_laserGroup, 0);
    element->GetHash(kAttrHudObj, &m_hudObj, 0);
    element->GetHash(kAttrChild, &m_child, 0);
}

// @func 0x00080F54 MapEntityToVarCommand::Create
ApeAnimScriptCommand* MapEntityToVarCommand::Create(XmlElement* element) const
{
    return new MapEntityToVarCommand(element);
}

// @func 0x00080FC4 MapEntityToVarCommand::Execute
// Binds "ObjectVar" through the script binding code: to the first source
// given (another variable, an entity, a trigger, a spawner, a spawner group,
// a laser, a laser field, a laser group or a HUD object). With "Child" the
// variable gets the named child of the entity of fromObjVar / Entity.
void MapEntityToVarCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* /*state*/)
{
    TextField binding;
    binding.Clear();
    binding.id = m_objectVar;
    if (m_objectVar == 0)
        return;

    if (m_child != 0) {
        WorldObject* parent = nullptr;
        if (m_fromObjVar != 0) {
            parent = EntityFromVar(instance, m_fromObjVar);
            if (parent == nullptr)
                ape::TempFormat("MapEntityToVar cannot find fromObjVar (var) %s", ape::TempHexString(m_fromObjVar));
        } else if (m_entity != 0) {
            parent = FindEntity(m_entity);
            if (parent == nullptr)
                ape::TempFormat("MapEntityToVar cannot find entity (inst) %s", ape::TempHexString(m_entity));
        }
        if (parent != nullptr) {
            if (WorldObject* child = EntityFindChild(parent, m_child)) {
                binding.flagA = kBinding_Entity;
                binding.entity.object = child;
            } else {
                (void)ape::TempHexString(m_child);   // compiled-out warning (with the parent's name)
            }
        }
    } else if (m_fromObjVar != 0) {
        binding.flagA = kBinding_Var;
        binding.hash = m_fromObjVar;
    } else if (m_entity != 0) {
        binding.flagA = kBinding_Entity;
        binding.entity.name = m_entity;
    } else if (m_trigger != 0) {
        binding.flagA = kBinding_Trigger;
        binding.entity.name = m_trigger;
    } else {
        const struct { uint32_t name; ScriptBindingType type; } sources[] = {
            {m_spawner, kBinding_Spawner},       {m_spawnerGroup, kBinding_SpawnerGroup},
            {m_laser, kBinding_Laser},           {m_laserField, kBinding_LaserField},
            {m_laserGroup, kBinding_LaserGroup}, {m_hudObj, static_cast<ScriptBindingType>(9)},
        };
        for (const auto& source : sources) {
            if (source.name != 0) {
                binding.flagA = source.type;
                binding.hash = source.name;
                break;
            }
        }
    }
    if (binding.flagA == kBinding_None)
        return;
    // A variable copy reads from this same instance.
    ApplyScriptBinding(instance, binding, binding.flagA == kBinding_Var ? instance : nullptr, false, false);
}

// ---------------------------------------------------------------------------

void RegisterScriptCommandsJ()
{
    auto& prototypes = ape::CommandPrototypes();
    prototypes.Add(AnimHash("Impulse"), new ImpulseCommand());
    prototypes.Add(AnimHash("InputMover"), new InputMoverCommand());
    prototypes.Add(0x96EE417Fu, new CameraWeightCommand());
    prototypes.Add(0x78811B3Au, new MsDecibelCommand());
    prototypes.Add(AnimHash("Kill"), new KillCommand());
    prototypes.Add(AnimHash("KillSequence"), new KillSequenceCommand());
    prototypes.Add(AnimHash("LoadLevel"), new LoadLevelCommand());
    prototypes.Add(AnimHash("MapEntityToVar"), new MapEntityToVarCommand());
}

} // namespace levels
} // namespace sly

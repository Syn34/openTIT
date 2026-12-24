// openTIT - Game script commands, seventeenth block (player ability to the skin script command).
#include "sly/levels/script/ScriptCommand.h"
#include "ape/core/ApeString.h"
#include "sly/levels/script/ScriptCommands.h"

#include "sly/levels/GameServices.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ScriptServices.h"

#include "ape/math/ApeMatrixOps.h"

namespace sly {
namespace levels {

namespace {
constexpr uint32_t kAttrPlayerIdx = AnimHash("PlayerIdx");
constexpr uint32_t kAttrAbility = AnimHash("ability");
constexpr uint32_t kAttrBlock = AnimHash("block");
constexpr uint32_t kAttrEnable = AnimHash("enable");
constexpr uint32_t kAttrEntity = AnimHash("Entity");
constexpr uint32_t kAttrRefObject = AnimHash("RefObject");
constexpr uint32_t kAttrObject = AnimHash("object");
constexpr uint32_t kAttrSetLocked = AnimHash("SetLocked");
constexpr uint32_t kAttrLock15 = 0x1E389259u;    // NOTE: name unknown
constexpr uint32_t kAttrDuration = AnimHash("duration");
constexpr uint32_t kAttrActiveDuration = AnimHash("ActiveDuration");
constexpr uint32_t kAttrRefreshDuration = AnimHash("RefreshDuration");
constexpr uint32_t kAttrNoGravity = AnimHash("NoGravity");
constexpr uint32_t kAttrGravitySplineEnabled = ape::NameHash("SplineEnabled");
constexpr uint32_t kAttrGravity18 = 0xBE647980u; // NOTE: name unknown
constexpr uint32_t kAttrSpline = AnimHash("spline");
constexpr uint32_t kAttrReverse = AnimHash("Reverse");
constexpr uint32_t kAttrWorldObject = 0x6334AE6Fu;  // NOTE: name unknown; look the object up in the world
constexpr uint32_t kAttrSetting = AnimHash("Setting");
constexpr uint32_t kAttrLightDirection = AnimHash("LightDirection");
constexpr uint32_t kAttrScript = AnimHash("Script");
constexpr uint32_t kAttrPartIndex = AnimHash("PartIndex");

// Class flags (+0xC4) used here.
constexpr uint32_t kEntityClass3_Lockable = 0x20000u;  // NOTE: inferred from use
constexpr uint32_t kEntityClass3_Gravity = 0x1000u;    // NOTE: inferred from use

// NOTE: console global 0x01164B90; assumed to be a downward light.
const ape::Vec3 kDefaultLightDirection = {0.0f, -1.0f, 0.0f, 0.0f};
} // namespace

// ---------------------------------------------------------------------------
// Hash 0x3292B062 (name unknown): blocks or enables an ability for a whole
// player profile.

class PlayerAbilityCommand : public ApeAnimScriptCommand {
public:
    PlayerAbilityCommand();
    ~PlayerAbilityCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    int32_t m_playerIdx = 0;   // +0x0C "PlayerIdx" (1-based in data)
    uint32_t m_ability = 0;    // +0x10 "ability"
    bool m_block = false;      // +0x14 "block"
    bool m_hasBlock = false;   // +0x15
    bool m_enable = false;     // +0x16 "enable"
    bool m_hasEnable = false;  // +0x17
};

// @func 0x0008DA24 PlayerAbilityCommand::PlayerAbilityCommand
PlayerAbilityCommand::PlayerAbilityCommand() = default;

// @func 0x0008DA84 PlayerAbilityCommand::~PlayerAbilityCommand
// @func 0x0008DAB4 PlayerAbilityCommand::~PlayerAbilityCommand (deleting)
PlayerAbilityCommand::~PlayerAbilityCommand() = default;

// @func 0x0008DB0C PlayerAbilityCommand::Create
ApeAnimScriptCommand* PlayerAbilityCommand::Create(XmlElement* element) const
{
    auto* command = new PlayerAbilityCommand();
    int32_t playerIdx = 0;
    if (element->GetInt(kAttrPlayerIdx, &playerIdx, 0) == ape::xml::kQuery_Ok)
        command->m_playerIdx = playerIdx - 1 < 0 ? 0 : playerIdx - 1;
    element->GetHash(kAttrAbility, &command->m_ability, 0);
    if (element->GetBool(kAttrBlock, &command->m_block, false) == ape::xml::kQuery_Ok)
        command->m_hasBlock = true;
    if (element->GetBool(kAttrEnable, &command->m_enable, false) == ape::xml::kQuery_Ok)
        command->m_hasEnable = true;
    return command;
}

// @func 0x0008DC70 PlayerAbilityCommand::Execute
void PlayerAbilityCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    if (!m_hasBlock && !m_hasEnable)
        return;
    int ability = ProfileFindAbility(m_ability);
    if (ability == -1)
        return;
    if (m_hasBlock)
        ProfileSetAbilityBlocked(m_playerIdx, ability, m_block);
    else
        ProfileSetAbilityEnabled(m_playerIdx, ability, m_enable);
}

// ---------------------------------------------------------------------------
// "SetPos" (#152): moves an entity. The new transform is, in order of
// precedence: the transform of a reference entity (or one of its bones or
// sub-objects) with an offset and a rotation; a named point instance (or a
// random point of a spawner's spawn field); else the entity's own transform
// with the position, rotation and/or matrix of the command applied, either
// replacing it or, with "local", on top of it.

class SetPosCommand : public ApeAnimScriptCommand {
public:
    SetPosCommand();
    explicit SetPosCommand(XmlElement* element);
    ~SetPosCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    void Init();
    // Applies the command's own position/rotation/matrix to `transform`.
    // NOTE: values taken from variables are cached in the command, as on the
    // console.
    void ApplyOwnTransform(ApeAnimScriptInstance* instance, ape::Matrix34& transform);

    uint32_t m_entity = 0;            // +0x0C "entity"
    uint32_t m_object = 0;            // +0x10 "Object"
    uint32_t m_point = 0;             // +0x14 "PtName"
    uint32_t m_pointVar = 0;          // +0x18 "PtVar" (int variable holding the point name)
    // Rotation (axes) and position (translation) the command sets (+0x20).
    ape::Matrix34 m_local;
    ape::Vec3 m_refRotation;          // +0x60 attribute 0x73C52BD3, radians (degrees in data)
    ape::Vec3 m_refOffset;            // +0x70 attribute 0x486464F7
    uint32_t m_refObject = 0;         // +0x80 attribute 0x73C53923
    uint32_t m_refEntity = 0;         // +0x84 attribute 0x4BA42764
    uint32_t m_refPart = 0;           // +0x88 attribute 0x04DF3157 (bone or sub-object)
    bool m_relative = false;            // +0x8C "local"
    bool m_hasPosition = false;       // +0x8D
    bool m_hasRotation = false;       // +0x8E
    bool m_hasScale = false;          // +0x8F
    uint32_t m_matrixVar = 0;         // +0x90 "matrix" (matrix variable)
    uint32_t m_positionVars[3] = {};  // +0x94 "VarPosX/Y/Z" (float variables)
    uint32_t m_rotationVars[3] = {};  // +0xA0 "VarRotX/Y/Z" (float variables, degrees)
    bool m_hasMatrixVar = false;      // +0xAC
    ape::Vec3 m_rotation;             // +0xB0 "RotX/Y/Z", degrees
    ape::Vec3 m_position;             // +0xC0 "PosX/Y/Z"
    ape::Vec3 m_scale;                // +0xD0 "ScaleX/Y/Z"
    bool m_refreshCamera = false;     // +0xE0 attribute 0x850EFA8B
    bool m_isSpawnField = false;      // +0xE1 "IsSpawnField"
};

namespace {
constexpr uint32_t kAttrSetPosEntity = AnimHash("entity");
constexpr uint32_t kAttrPtName = AnimHash("PtName");
constexpr uint32_t kAttrPtVar = AnimHash("PtVar");
constexpr uint32_t kAttrIsSpawnField = AnimHash("IsSpawnField");
constexpr uint32_t kAttrMatrix = AnimHash("matrix");
constexpr uint32_t kAttrLocal = AnimHash("local");
constexpr uint32_t kAttrPos[3] = {AnimHash("PosX"), AnimHash("PosY"), AnimHash("PosZ")};
constexpr uint32_t kAttrScale[3] = {AnimHash("ScaleX"), AnimHash("ScaleY"), AnimHash("ScaleZ")};
constexpr uint32_t kAttrRot[3] = {AnimHash("RotX"), AnimHash("RotY"), AnimHash("RotZ")};
constexpr uint32_t kAttrVarPos[3] = {AnimHash("VarPosX"), AnimHash("VarPosY"), AnimHash("VarPosZ")};
constexpr uint32_t kAttrVarRot[3] = {AnimHash("VarRotX"), AnimHash("VarRotY"), AnimHash("VarRotZ")};
constexpr uint32_t kAttrRefRotation = ape::NameHash("TgtEntityRot");
constexpr uint32_t kAttrRefOffset = ape::NameHash("TgtEntityOffset");
constexpr uint32_t kAttrSetPosRefObject = ape::NameHash("TgtEntityVar");
constexpr uint32_t kAttrRefEntity = ape::NameHash("TgtEntity");
constexpr uint32_t kAttrRefPart = ape::NameHash("TgtEntityPart");
constexpr uint32_t kAttrRefreshCamera = 0x850EFA8Bu;  // NOTE: name unknown

constexpr float kSetPosDegToRad = 0.0174532924f;

ape::Quat AxisQuat(int axis, float halfAngle)
{
    ape::Quat q = {0.0f, 0.0f, 0.0f, ape::FastCos(halfAngle)};
    (&q.x)[axis] = ape::FastSin(halfAngle);
    return q;
}

// Rotation of the command's own angles (degrees): X, then Y, then Z
// quaternion factors.
void RotationFromDegrees(ape::Matrix34& out, const ape::Vec3& degrees)
{
    ape::Quat xy, q;
    ape::QuatMul(xy, AxisQuat(0, degrees.x * kSetPosDegToRad * 0.5f), AxisQuat(1, degrees.y * kSetPosDegToRad * 0.5f));
    ape::QuatMul(q, xy, AxisQuat(2, degrees.z * kSetPosDegToRad * 0.5f));
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, q, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    out.xAxis = m.xAxis;
    out.yAxis = m.yAxis;
    out.zAxis = m.zAxis;
}

// Rotation of the reference angles (radians), in the closed form the
// console inlines (Y, Z, X factor order).
ape::Quat QuatFromRadiansYZX(const ape::Vec3& radians)
{
    const float cx = ape::FastCos(radians.x * 0.5f), sx = ape::FastSin(radians.x * 0.5f);
    const float cy = ape::FastCos(radians.y * 0.5f), sy = ape::FastSin(radians.y * 0.5f);
    const float cz = ape::FastCos(radians.z * 0.5f), sz = ape::FastSin(radians.z * 0.5f);
    return ape::Quat{sy * sz * cx + cy * cz * sx, cz * sy * cx + cy * sz * sx,
                     cy * sz * cx - cz * sy * sx, cy * cz * cx - sy * sz * sx};
}

float FloatVarOr(ApeAnimScriptInstance* instance, uint32_t varHash, float fallback)
{
    ApeAnimScriptVar* var = instance->FindVar(varHash);
    if (var && var->GetType() == AnimScriptVarType::Float)
        return var->GetFloat();
    return fallback;
}

ape::Matrix34 MatrixVarOrIdentity(ApeAnimScriptInstance* instance, uint32_t varHash)
{
    ApeAnimScriptVar* var = instance->FindVar(varHash);
    if (var && var->GetType() == AnimScriptVarType::Matrix)
        return static_cast<ape::ApeAnimScriptMatrixVar*>(var)->GetMatrix();
    return IdentityTransform();
}
} // namespace

// @func 0x0008DD48 SetPosCommand::Init
void SetPosCommand::Init()
{
    m_local = IdentityTransform();
    m_entity = 0;
    m_object = 0;
    m_point = 0;
    m_pointVar = 0;
    m_matrixVar = 0;
    for (int i = 0; i < 3; ++i) {
        m_positionVars[i] = 0;
        m_rotationVars[i] = 0;
    }
    m_refRotation = {0.0f, 0.0f, 0.0f, 0.0f};
    m_refOffset = {0.0f, 0.0f, 0.0f, 0.0f};
    m_refObject = 0;
    m_refEntity = 0;
    m_refPart = 0;
    m_hasPosition = false;
    m_hasRotation = false;
    m_hasScale = false;
    m_hasMatrixVar = false;
    m_relative = false;
    m_refreshCamera = false;
    m_isSpawnField = false;
}

// @func 0x0008DE44 SetPosCommand::SetPosCommand
SetPosCommand::SetPosCommand()
{
    Init();
}

// @func 0x0008DE98 SetPosCommand::SetPosCommand(element)
SetPosCommand::SetPosCommand(XmlElement* element)
{
    Init();
    element->GetHash(kAttrSetPosEntity, &m_entity, m_entity);
    element->GetHash(kAttrObject, &m_object, m_object);
    element->GetHash(kAttrPtName, &m_point, m_point);
    element->GetHash(kAttrPtVar, &m_pointVar, m_pointVar);
    element->GetBool(kAttrIsSpawnField, &m_isSpawnField, m_isSpawnField);
    if (element->GetHash(kAttrMatrix, &m_matrixVar, 0) == ape::xml::kQuery_Ok)
        m_hasMatrixVar = true;
    element->GetBool(kAttrLocal, &m_relative, m_relative);

    float position[3] = {}, scale[3] = {}, rotation[3] = {};
    for (int i = 0; i < 3; ++i) {
        if (element->GetFloat(kAttrPos[i], &position[i], 0.0f) == ape::xml::kQuery_Ok)
            m_hasPosition = true;
    }
    m_position = {position[0], position[1], position[2], 0.0f};
    for (int i = 0; i < 3; ++i) {
        if (element->GetFloat(kAttrScale[i], &scale[i], 0.0f) == ape::xml::kQuery_Ok)
            m_hasScale = true;
    }
    m_scale = {scale[0], scale[1], scale[2], 0.0f};
    for (int i = 0; i < 3; ++i) {
        if (element->GetFloat(kAttrRot[i], &rotation[i], 0.0f) == ape::xml::kQuery_Ok)
            m_hasRotation = true;
    }
    m_rotation = {rotation[0], rotation[1], rotation[2], 0.0f};

    m_local.translation = m_position;
    RotationFromDegrees(m_local, m_rotation);

    // NOTE: any of the six variable names (rotation ones included) counts
    // as a position.
    for (int i = 0; i < 3; ++i) {
        if (element->GetHash(kAttrVarPos[i], &m_positionVars[i], 0) == ape::xml::kQuery_Ok)
            m_hasPosition = true;
    }
    for (int i = 0; i < 3; ++i) {
        if (element->GetHash(kAttrVarRot[i], &m_rotationVars[i], 0) == ape::xml::kQuery_Ok)
            m_hasPosition = true;
    }

    if (element->GetVec3(kAttrRefRotation, &m_refRotation.x, &m_refRotation.x) == ape::xml::kQuery_Ok) {
        m_refRotation.x *= kSetPosDegToRad;
        m_refRotation.y *= kSetPosDegToRad;
        m_refRotation.z *= kSetPosDegToRad;
    }
    element->GetVec3(kAttrRefOffset, &m_refOffset.x, &m_refOffset.x);
    element->GetHash(kAttrSetPosRefObject, &m_refObject, m_refObject);
    element->GetHash(kAttrRefEntity, &m_refEntity, m_refEntity);
    element->GetHash(kAttrRefPart, &m_refPart, m_refPart);
    element->GetBool(kAttrRefreshCamera, &m_refreshCamera, m_refreshCamera);
}

// @func 0x0073F110 SetPosCommand::~SetPosCommand
// @func 0x0073F140 SetPosCommand::~SetPosCommand (deleting)
SetPosCommand::~SetPosCommand() = default;

// @func 0x0008E614 SetPosCommand::Create
ApeAnimScriptCommand* SetPosCommand::Create(XmlElement* element) const
{
    return new SetPosCommand(element);
}

// @func 0x0008E690 SetPosCommand::ApplyOwnTransform
void SetPosCommand::ApplyOwnTransform(ApeAnimScriptInstance* instance, ape::Matrix34& transform)
{
    if (m_positionVars[0] || m_positionVars[1] || m_positionVars[2]) {
        m_local.translation.x = FloatVarOr(instance, m_positionVars[0], m_position.x);
        m_local.translation.y = FloatVarOr(instance, m_positionVars[1], m_position.y);
        m_local.translation.z = FloatVarOr(instance, m_positionVars[2], m_position.z);
    }
    if (m_rotationVars[0] || m_rotationVars[1] || m_rotationVars[2]) {
        const ape::Vec3 degrees = {FloatVarOr(instance, m_rotationVars[0], m_rotation.x),
                                   FloatVarOr(instance, m_rotationVars[1], m_rotation.y),
                                   FloatVarOr(instance, m_rotationVars[2], m_rotation.z), 0.0f};
        RotationFromDegrees(m_local, degrees);
        m_hasRotation = true;
    }

    if (m_relative) {
        // Relative to the current transform.
        ape::Matrix34 local = IdentityTransform();
        if (m_hasPosition)
            local.translation = m_local.translation;
        if (m_hasRotation) {
            local.xAxis = m_local.xAxis;
            local.yAxis = m_local.yAxis;
            local.zAxis = m_local.zAxis;
        }
        if (m_hasMatrixVar)
            local = MatrixVarOrIdentity(instance, m_matrixVar);
        ape::Matrix34PreMultiply(transform, local);
        return;
    }

    if (m_hasPosition) {
        transform.translation.x = m_local.translation.x;
        transform.translation.y = m_local.translation.y;
        transform.translation.z = m_local.translation.z;
    }
    if (m_hasRotation) {
        transform.xAxis = {m_local.xAxis.x, m_local.xAxis.y, m_local.xAxis.z, transform.xAxis.pad};
        transform.yAxis = {m_local.yAxis.x, m_local.yAxis.y, m_local.yAxis.z, transform.yAxis.pad};
        transform.zAxis = {m_local.zAxis.x, m_local.zAxis.y, m_local.zAxis.z, transform.zAxis.pad};
    }
    if (m_hasMatrixVar) {
        // A matrix variable replaces everything; its axes are normalised.
        transform = MatrixVarOrIdentity(instance, m_matrixVar);
        if (ape::Matrix34HasScale(1e-5f, transform)) {
            ape::Vec3 scale;
            ape::Matrix34GetScale(transform, scale);
            ape::Vec3* axes[3] = {&transform.xAxis, &transform.yAxis, &transform.zAxis};
            const float lengths[3] = {scale.x, scale.y, scale.z};
            for (int i = 0; i < 3; ++i) {
                axes[i]->x /= lengths[i];
                axes[i]->y /= lengths[i];
                axes[i]->z /= lengths[i];
            }
        }
    }
}

// @func 0x0008F0F0 SetPosCommand::Execute
void SetPosCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    // The entity name comes first here, then the object.
    WorldObject* entity = m_entity ? FindEntity(m_entity) : nullptr;
    if (!entity && m_object)
        entity = EntityFromObject(instance->ResolveObject(m_object, false));
    if (!entity)
        return;

    uint32_t point = m_point;
    if (m_pointVar) {
        ApeAnimScriptVar* var = instance->FindVar(m_pointVar);
        if (var && var->GetType() == AnimScriptVarType::Int)
            point = static_cast<uint32_t>(var->GetInt());
    }

    ape::Matrix34 transform = IdentityTransform();
    if (m_refEntity || m_refObject) {
        // NOTE: without the reference entity the identity is applied.
        if (WorldObject* ref = ResolveEntityByObjectName(instance, m_refEntity, m_refObject)) {
            ape::Matrix34 base = EntityWorldTransform(ref);
            if (m_refPart)
                EntityPartWorldTransform(ref, m_refPart, base);
            ape::Matrix34 local;
            ape::Matrix34FromQuat(local, QuatFromRadiansYZX(m_refRotation), m_refOffset);
            transform = base;
            ape::Matrix34PreMultiply(transform, local);
        }
    } else if (!point) {
        transform = EntityWorldTransform(entity);
        ApplyOwnTransform(instance, transform);
    } else {
        if (m_isSpawnField) {
            if (void* spawner = FindSpawner(point)) {
                transform = SpawnerTransform(spawner);
                if (!SpawnerRandomFieldPoint(spawner, transform.translation))
                    ScriptWarning("SetPos point %s is not a spawn field", point);
            } else if (m_pointVar) {
                ScriptWarning("SetPos cannot find spawner %s is not a spawner", point);
            } else {
                // NOTE: the console's message also names the variable, which
                // is not set on this path.
                ScriptWarning("SetPos variable %s does not refer to a valid a spawner", point);
            }
        }
        // A point instance of that name wins.
        if (WorldObject* instancePoint = FindPointInstance(point))
            transform = PointInstanceTransform(instancePoint);
    }

    EntityPlace(entity, transform, m_hasScale ? &m_scale : nullptr);
    if (m_refreshCamera)
        GameRefreshCamera();
}

// ---------------------------------------------------------------------------
// Hash 0x80866784 (name unknown): locks an entity (or releases it).

class SetLockedCommand : public ApeAnimScriptCommand {
public:
    SetLockedCommand();
    ~SetLockedCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_entity = 0;     // +0x0C "Entity"
    uint32_t m_refObject = 0;  // +0x10 "RefObject"
    bool m_setLocked = false;  // +0x14 "SetLocked"
    bool m_flag15 = false;     // +0x15 attribute 0x1E389259
};

// @func 0x0008FB3C SetLockedCommand::SetLockedCommand
SetLockedCommand::SetLockedCommand() = default;

// @func 0x0073F198 SetLockedCommand::~SetLockedCommand
// @func 0x0073F1C8 SetLockedCommand::~SetLockedCommand (deleting)
SetLockedCommand::~SetLockedCommand() = default;

// @func 0x0008FB8C SetLockedCommand::Create
ApeAnimScriptCommand* SetLockedCommand::Create(XmlElement* element) const
{
    auto* command = new SetLockedCommand();
    element->GetHash(kAttrEntity, &command->m_entity, 0);
    element->GetHash(kAttrRefObject, &command->m_refObject, command->m_refObject);
    element->GetBool(kAttrSetLocked, &command->m_setLocked, command->m_setLocked);
    element->GetBool(kAttrLock15, &command->m_flag15, command->m_flag15);
    return command;
}

// @func 0x0008FCA0 SetLockedCommand::Execute
void SetLockedCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = ResolveEntityByObjectName(instance, m_entity, m_refObject);
    if (!entity || !EntityHasClassFlag3(entity, kEntityClass3_Lockable))
        return;
    if (m_setLocked)
        LockableSetLocked(entity, m_flag15, true);
    else
        EntityVirtualCommand(entity, 0, 0);
}

// ---------------------------------------------------------------------------
// Hash 0x02C1266A (name unknown): sets the player's targeting durations.

class SetTargetingDurationCommand : public ApeAnimScriptCommand {
public:
    SetTargetingDurationCommand();
    ~SetTargetingDurationCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    float m_activeDuration = -1.0f;   // +0x0C "ActiveDuration" ("duration" sets both)
    float m_refreshDuration = -1.0f;  // +0x10 "RefreshDuration"
    // +0x14 bit field.
    bool m_hasActive = false;         // bit 31
    bool m_hasRefresh = false;        // bit 30
};

// @func 0x0008FE28 SetTargetingDurationCommand::SetTargetingDurationCommand
SetTargetingDurationCommand::SetTargetingDurationCommand() = default;

// @func 0x0008FE90 SetTargetingDurationCommand::~SetTargetingDurationCommand
// @func 0x0008FEC0 SetTargetingDurationCommand::~SetTargetingDurationCommand (deleting)
SetTargetingDurationCommand::~SetTargetingDurationCommand() = default;

// @func 0x0008FF20 SetTargetingDurationCommand::Create
ApeAnimScriptCommand* SetTargetingDurationCommand::Create(XmlElement* element) const
{
    auto* command = new SetTargetingDurationCommand();
    float duration = -1.0f;
    if (element->GetFloat(kAttrDuration, &duration, -1.0f) == ape::xml::kQuery_Ok) {
        command->m_hasActive = true;
        command->m_hasRefresh = true;
        command->m_activeDuration = duration;
        command->m_refreshDuration = duration;
    }
    if (element->GetFloat(kAttrActiveDuration, &command->m_activeDuration, -1.0f) == ape::xml::kQuery_Ok) {
        command->m_hasActive = true;
    } else if (element->GetFloat(kAttrRefreshDuration, &command->m_refreshDuration, -1.0f) ==
               ape::xml::kQuery_Ok) {
        // NOTE: the console overwrites the value read with 1.0 here and does
        // not set the "has refresh" bit (kept as is).
        command->m_refreshDuration = 1.0f;
    }
    return command;
}

// @func 0x0009008C SetTargetingDurationCommand::Execute
void SetTargetingDurationCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    void* gadget = EntityTargetingGadget(PlayerEntity());
    if (!gadget)
        return;
    if (m_hasActive)
        GadgetSetActiveDuration(gadget, m_activeDuration);
    if (m_hasRefresh)
        GadgetSetRefreshDuration(gadget, m_refreshDuration);
}

// ---------------------------------------------------------------------------
// Hash 0xD1BB9067 (name unknown): gravity switches of an entity.

class SetGravityCommand : public ApeAnimScriptCommand {
public:
    SetGravityCommand();
    ~SetGravityCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_entity = 0;        // +0x0C "Entity"
    uint32_t m_refObject = 0;     // +0x10 "RefObject"
    bool m_noGravity = false;     // +0x14 "NoGravity"
    bool m_hasNoGravity = false;  // +0x15
    bool m_flag16 = false;        // +0x16 attribute "SplineEnabled"
    bool m_hasFlag16 = false;     // +0x17
    bool m_flag18 = false;        // +0x18 attribute 0xBE647980
};

// @func 0x00090124 SetGravityCommand::SetGravityCommand
SetGravityCommand::SetGravityCommand() = default;

// @func 0x0073F220 SetGravityCommand::~SetGravityCommand
// @func 0x0073F250 SetGravityCommand::~SetGravityCommand (deleting)
SetGravityCommand::~SetGravityCommand() = default;

// @func 0x0009018C SetGravityCommand::Create
ApeAnimScriptCommand* SetGravityCommand::Create(XmlElement* element) const
{
    auto* command = new SetGravityCommand();
    element->GetHash(kAttrEntity, &command->m_entity, 0);
    element->GetHash(kAttrRefObject, &command->m_refObject, command->m_refObject);
    // Anything but "missing" counts as present (a wrong type too).
    if (element->GetBool(kAttrNoGravity, &command->m_noGravity, command->m_noGravity) != ape::xml::kQuery_Missing)
        command->m_hasNoGravity = true;
    if (element->GetBool(kAttrGravitySplineEnabled, &command->m_flag16, command->m_flag16) != ape::xml::kQuery_Missing)
        command->m_hasFlag16 = true;
    element->GetBool(kAttrGravity18, &command->m_flag18, command->m_flag18);
    return command;
}

// @func 0x000902F8 SetGravityCommand::Execute
void SetGravityCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = ResolveEntityByObjectName(instance, m_entity, m_refObject);
    if (!entity || !EntityHasClassFlag3(entity, kEntityClass3_Gravity))
        return;
    if (m_hasNoGravity)
        EntitySetNoGravity(entity, m_noGravity);
    if (m_flag18)
        PhysicsEntityReset1BD540(entity);
    if (m_hasFlag16)
        PhysicsEntitySet1BD450(entity, m_flag16);
}

// ---------------------------------------------------------------------------
// Hash 0xACE05706 (name unknown): puts an entity on a spline.

class SetEntitySplineCommand : public ApeAnimScriptCommand {
public:
    SetEntitySplineCommand();
    ~SetEntitySplineCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;      // +0x0C "object"
    uint32_t m_entity = 0;      // +0x10 "Entity"
    uint32_t m_spline = 0;      // +0x14 "spline"
    bool m_hasReverse = false;  // +0x18
    bool m_reverse = false;     // +0x19 "Reverse"
};

// @func 0x000903F8 SetEntitySplineCommand::SetEntitySplineCommand
SetEntitySplineCommand::SetEntitySplineCommand() = default;

// @func 0x0073F2A8 SetEntitySplineCommand::~SetEntitySplineCommand
// @func 0x0073F2D8 SetEntitySplineCommand::~SetEntitySplineCommand (deleting)
SetEntitySplineCommand::~SetEntitySplineCommand() = default;

// @func 0x00090450 SetEntitySplineCommand::Create
ApeAnimScriptCommand* SetEntitySplineCommand::Create(XmlElement* element) const
{
    auto* command = new SetEntitySplineCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrSpline, &command->m_spline, command->m_spline);
    if (element->GetBool(kAttrReverse, &command->m_reverse, command->m_reverse) != ape::xml::kQuery_Missing)
        command->m_hasReverse = true;
    return command;
}

// @func 0x0009057C SetEntitySplineCommand::Execute
// Puts a sentry light on another patrol spline and/or reverses it.
void SetEntitySplineCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = ResolveEntity(instance, m_object, m_entity);
    if (!entity || !EntityIsSentryLight(entity))
        return;
    if (m_spline != 0) {
        if (void* spline = FindSplineDefByName(m_spline))
            SentryLightSetSpline(entity, spline);
    }
    if (m_hasReverse)
        SentryLightReverse(entity);
}

// ---------------------------------------------------------------------------
// Hash 0x908A1BE5 (name unknown): shows or hides an entity's (or a world
// object's) render instance.

class SetRenderVisibleCommand : public ApeAnimScriptCommand {
public:
    SetRenderVisibleCommand();
    ~SetRenderVisibleCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;      // +0x0C "object"
    uint32_t m_entity = 0;      // +0x10 "Entity"
    bool m_enable = false;      // +0x14 "enable"
    bool m_fromWorld = false;   // +0x15 attribute 0x6334AE6F
};

// @func 0x000906E8 SetRenderVisibleCommand::SetRenderVisibleCommand
SetRenderVisibleCommand::SetRenderVisibleCommand() = default;

// @func 0x0073F330 SetRenderVisibleCommand::~SetRenderVisibleCommand
// @func 0x0073F360 SetRenderVisibleCommand::~SetRenderVisibleCommand (deleting)
SetRenderVisibleCommand::~SetRenderVisibleCommand() = default;

// @func 0x00090738 SetRenderVisibleCommand::Create
ApeAnimScriptCommand* SetRenderVisibleCommand::Create(XmlElement* element) const
{
    auto* command = new SetRenderVisibleCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetBool(kAttrEnable, &command->m_enable, command->m_enable);
    element->GetBool(kAttrWorldObject, &command->m_fromWorld, command->m_fromWorld);
    return command;
}

// @func 0x0009084C SetRenderVisibleCommand::Execute
void SetRenderVisibleCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = nullptr;
    if (m_object != 0 && !m_fromWorld)
        entity = EntityFromVar(instance, m_object);
    if (!entity && m_entity != 0)
        entity = FindEntity(m_entity);

    ape::ApeRefCounted* object = nullptr;
    if (entity)
        object = EntityWorldObject(entity);
    else if (m_object != 0 && m_fromWorld)
        object = instance->ResolveObject(m_object, true);
    if (!object || !ObjectIsRenderInstance(object))
        return;
    if (RenderInstanceShown(object) != m_enable) {
        RenderInstanceSetShown(object, m_enable);
        RenderInstanceRefresh(object);
    }
}

// ---------------------------------------------------------------------------
// Hash 0x6F37AF4C (name unknown): picks a lighting setting and/or the light
// direction of the level lighting object (console pointer 0x00F66FD0).

class SetLightSettingCommand : public ApeAnimScriptCommand {
public:
    SetLightSettingCommand();
    ~SetLightSettingCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_setting = 0;                          // +0x0C "Setting"
    ape::Vec3 m_direction = kDefaultLightDirection;  // +0x10 "LightDirection"
    bool m_hasSetting = false;                       // +0x20
    bool m_hasDirection = false;                     // +0x21

    // Presets of the two shadow modes.
    static void ApplyPresetMode0(SunLightSettings& light, uint32_t setting);
    static void ApplyPresetMode1(SunLightSettings& light, uint32_t setting);
};

// @func 0x000909E4 SetLightSettingCommand::SetLightSettingCommand
SetLightSettingCommand::SetLightSettingCommand() = default;

// @func 0x00090A5C SetLightSettingCommand::~SetLightSettingCommand
// @func 0x00090A8C SetLightSettingCommand::~SetLightSettingCommand (deleting)
SetLightSettingCommand::~SetLightSettingCommand() = default;

// @func 0x00090AE4 SetLightSettingCommand::Create
ApeAnimScriptCommand* SetLightSettingCommand::Create(XmlElement* element) const
{
    auto* command = new SetLightSettingCommand();
    if (element->GetHash(kAttrSetting, &command->m_setting, 0) == ape::xml::kQuery_Ok)
        command->m_hasSetting = true;
    if (element->GetVec3(kAttrLightDirection, &command->m_direction.x, &command->m_direction.x) ==
        ape::xml::kQuery_Ok)
        command->m_hasDirection = true;
    return command;
}

namespace {
// Light presets. NOTE: only "Default" is a known name.
constexpr uint32_t kLightPreset_67430483 = ape::NameHash("ToothpicksVault_IGC_ExitVault");
constexpr uint32_t kLightPreset_466CDEF5 = ape::NameHash("SaloonBug_IGC_RCEnd");
constexpr uint32_t kLightPreset_9535758E = ape::NameHash("RCCopter");
constexpr uint32_t kLightPresetDefault = ape::NameHash("Default");
} // namespace

// @func 0x00090D00 SetLightSettingCommand::ApplyPresetMode0
void SetLightSettingCommand::ApplyPresetMode0(SunLightSettings& light, uint32_t setting)
{
    if (setting != kLightPreset_9535758E)
        return;
    light.value100 = 60.0f;
    SunLightSetRange(light, 75.0f);
    light.value108 = 0.035f;
    light.value10C = 0.4f;
    if (light.cascades[0]) {
        light.cascades[0]->depthMin = -60.0f;
        light.cascades[0]->depthMax = 140.0f;
    }
}

// @func 0x00090C00 SetLightSettingCommand::ApplyPresetMode1
void SetLightSettingCommand::ApplyPresetMode1(SunLightSettings& light, uint32_t setting)
{
    if (setting == kLightPreset_67430483 || setting == kLightPreset_466CDEF5)
        return;
    if (setting == kLightPreset_9535758E) {
        SunLightCascade* nearCascade = light.cascades[0];
        SunLightCascade* farCascade = light.cascades[1];
        SunLightSetRange(light, 60.0f);
        nearCascade->splitStart = 0.0f;
        nearCascade->splitEnd = 1.0f;
        farCascade->splitStart = 1.0f;
        farCascade->splitEnd = 0.0f;
        nearCascade->depthMin = -60.0f;
        nearCascade->depthMax = 140.0f;
        farCascade->depthMin = -60.0f;
        farCascade->depthMax = 140.0f;
    } else if (setting == kLightPresetDefault) {
        SunLightRestoreDefaults();
    }
}

// @func 0x00090DB0 SetLightSettingCommand::Execute
void SetLightSettingCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    SunLightSettings* light = GetSunLightSettings();
    if (!light)
        return;
    if (m_hasSetting && m_setting != 0) {
        if (light->mode == 0)
            ApplyPresetMode0(*light, m_setting);
        else if (light->mode == 1)
            ApplyPresetMode1(*light, m_setting);
    }
    if (m_hasDirection)
        light->sunDirection = m_direction;
}


// ---------------------------------------------------------------------------
// Hash 0x92C1D3B7 (name unknown): runs a script on a part of an entity's skin.

class SetSkinScriptCommand : public ApeAnimScriptCommand {
public:
    SetSkinScriptCommand();
    ~SetSkinScriptCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;    // +0x0C "object"
    uint32_t m_entity = 0;    // +0x10 "Entity"
    uint32_t m_script = 0;    // +0x14 "Script"
    int32_t m_partIndex = 0;  // +0x18 "PartIndex"
};

// @func 0x00090E74 SetSkinScriptCommand::SetSkinScriptCommand
SetSkinScriptCommand::SetSkinScriptCommand() = default;

// @func 0x0073F3B8 SetSkinScriptCommand::~SetSkinScriptCommand
// @func 0x0073F3E8 SetSkinScriptCommand::~SetSkinScriptCommand (deleting)
SetSkinScriptCommand::~SetSkinScriptCommand() = default;

// @func 0x00090EC4 SetSkinScriptCommand::Create
ApeAnimScriptCommand* SetSkinScriptCommand::Create(XmlElement* element) const
{
    auto* command = new SetSkinScriptCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrScript, &command->m_script, command->m_script);
    element->GetInt(kAttrPartIndex, &command->m_partIndex, command->m_partIndex);
    return command;
}

// @func 0x00090FE0 SetSkinScriptCommand::Execute
void SetSkinScriptCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = ResolveEntity(instance, m_object, m_entity);
    if (!entity)
        return;
    if (void* skin = EntitySkin(entity))
        SkinSetScript(skin, m_script, m_partIndex);
}

// ---------------------------------------------------------------------------

void RegisterScriptCommandsS()
{
    auto& prototypes = ape::CommandPrototypes();
    prototypes.Add(0x3292B062u, new PlayerAbilityCommand());
    prototypes.Add(ape::NameHash("SetPos"), new SetPosCommand());
    prototypes.Add(0x80866784u, new SetLockedCommand());
    prototypes.Add(0x02C1266Au, new SetTargetingDurationCommand());
    prototypes.Add(0xD1BB9067u, new SetGravityCommand());
    prototypes.Add(0xACE05706u, new SetEntitySplineCommand());
    prototypes.Add(0x908A1BE5u, new SetRenderVisibleCommand());
    prototypes.Add(0x6F37AF4Cu, new SetLightSettingCommand());
    prototypes.Add(0x92C1D3B7u, new SetSkinScriptCommand());
}

} // namespace levels
} // namespace sly

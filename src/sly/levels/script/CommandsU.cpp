// openTIT - Game script commands, nineteenth block (SpawnEntity to the HUD stop command).
#include "sly/levels/script/ScriptCommand.h"
#include "sly/levels/script/ScriptCommands.h"

#include "sly/levels/GameServices.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ScriptServices.h"
#include "sly/entity/Entity.h"
#include "sly/entity/SpawnDefs.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/RopeEntity.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/GameMath.h"
#include "sly/game/SlyGame.h"
#include "sly/levels/script/ScriptVars.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/tuning/SpawnRopeTuning.h"

#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace sly {
namespace levels {

namespace {
constexpr uint32_t kAttrObject = AnimHash("object");
constexpr uint32_t kAttrRefObject = AnimHash("RefObject");
constexpr uint32_t kAttrSpawnPt = AnimHash("SpawnPT");
constexpr uint32_t kAttrOffsetPos = AnimHash("OffsetPos");
constexpr uint32_t kAttrSpawnOffsetPosRand = ape::NameHash("OffsetPosRand");      // vector
constexpr uint32_t kAttrOffsetRot = AnimHash("OffsetRot");
constexpr uint32_t kAttrSpawnOffsetRotRand = ape::NameHash("OffsetRotRand"); // degrees, stored in radians
constexpr uint32_t kAttrPart = AnimHash("part");
constexpr uint32_t kAttrPartVar = AnimHash("PartVar");
constexpr uint32_t kAttrEntityParams = AnimHash("EntityParams");
constexpr uint32_t kAttrEntityDefName = AnimHash("EntityDefName");
constexpr uint32_t kAttrMotionParams = AnimHash("MotionParams");
constexpr uint32_t kAttrCountMin = AnimHash("CountMin");
constexpr uint32_t kAttrCountMax = AnimHash("CountMax");
constexpr const char* kAttrEntityName = "entityName";
constexpr uint32_t kAttrImpulse = AnimHash("impulse");
constexpr uint32_t kAttrImpulseRand = AnimHash("ImpulseRand");
constexpr uint32_t kAttrImpulseOffset = ape::NameHash("ImpulseOffset");  // NOTE: name unknown (vector)
constexpr uint32_t kAttrDebrisSpin = 0x425E8628u;     // NOTE: name unknown (degrees, stored in radians)
constexpr uint32_t kElementChunk = AnimHash("Chunk");
constexpr uint32_t kAttrDef = AnimHash("def");
constexpr uint32_t kAttrChunk04 = 0x63BBEE91u;        // NOTE: name unknown
constexpr uint32_t kAttrRopeDef = AnimHash("RopeDef");
constexpr uint32_t kAttrStart = AnimHash("Start");
constexpr uint32_t kAttrEnd = AnimHash("end");
constexpr uint32_t kAttrRope1C = ape::NameHash("Final");  // NOTE: names unknown for the next four
constexpr uint32_t kAttrRope20 = 0xBFA06A67u;
constexpr uint32_t kAttrRope24 = 0x230121E0u;
constexpr uint32_t kAttrRope28 = 0x02F0137Bu;
constexpr uint32_t kAttrStartPart = AnimHash("StartPart");
constexpr uint32_t kAttrEndPart = AnimHash("EndPart");
constexpr uint32_t kAttrStartOffset = AnimHash("StartOffset");
constexpr uint32_t kAttrEndOffset = AnimHash("endOffset");
constexpr uint32_t kAttrRopeLength = ape::NameHash("FixedLength");  // float
constexpr const char* kAttrMsg = "msg";
constexpr uint32_t kAttrHudObj = AnimHash("HudObj");
constexpr uint32_t kAttrAnimMode = ape::NameHash("AnimMode");
constexpr uint32_t kAttrAnimRate = ape::NameHash("AnimRate");
constexpr uint32_t kAttrDisplayTime = ape::NameHash("DisplayTime");
constexpr uint32_t kAttrHudText28 = 0xC79F1CEEu;    // NOTE: name unknown
constexpr uint32_t kAttrForceStart = AnimHash("ForceStart");
constexpr uint32_t kAttrSoundGroup = AnimHash("SoundGroup");
constexpr uint32_t kAttrExclusivityGroup = AnimHash("ExclusivityGroup");
constexpr uint32_t kAttrStopSound14 = 0x06FA4B5Fu;  // NOTE: name unknown
constexpr uint32_t kAttrEntity = AnimHash("Entity");
constexpr uint32_t kAttrChild = AnimHash("Child");
constexpr uint32_t kAttrLayer = AnimHash("layer");
constexpr uint32_t kAttrHudStop10 = 0x2A1E8C78u;    // NOTE: name unknown
constexpr uint32_t kAttrForceStop = AnimHash("ForceStop");

constexpr float kDegToRad = 0.017453292f;
const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};          // NOTE: console global 0x01164B40
const ape::Vec4 kIdentityQuat = {0.0f, 0.0f, 0.0f, 1.0f};  // NOTE: console global 0x01164C90

ape::Vec3 ScaledVec(const ape::Vec3& v, float scale)
{
    return {v.x * scale, v.y * scale, v.z * scale, v.pad};
}

void CopyName(char* dest, size_t size, const char* source)
{
    std::strncpy(dest, source, size - 1);
    dest[size - 1] = '\0';
}
} // namespace

// ---------------------------------------------------------------------------
// "SpawnEntity" (NOTE: name from a hash match)

class SpawnEntityCommand : public ApeAnimScriptCommand {
public:
    SpawnEntityCommand();
    explicit SpawnEntityCommand(XmlElement* element);
    ~SpawnEntityCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    // The frame the entities spawn in: the spawn point's, or the reference
    // object's (at its part: a locator, a bone or a child object).
    ape::Matrix34 SpawnTransform(ApeAnimScriptInstance* instance) const;

    uint32_t m_object = 0;                 // +0x0C "object"
    uint32_t m_refObject = 0;              // +0x10 "RefObject"
    uint32_t m_spawnPt = 0;                // +0x14 "SpawnPT"
    ape::Vec3 m_offsetPos = kZero;         // +0x20 "OffsetPos"
    ape::Vec3 m_vector30 = kZero;          // +0x30 attribute "OffsetPosRand"
    ape::Vec4 m_offsetRot = kIdentityQuat; // +0x40 "OffsetRot" (degrees in data)
    ape::Vec3 m_angular = kZero;           // +0x50 attribute "OffsetRotRand" (radians)
    uint32_t m_part = 0;                   // +0x60 "part"
    uint32_t m_partVar = 0;                // +0x64 "PartVar"
    uint32_t m_entityParams = 0;           // +0x68 "EntityParams"
    uint32_t m_entityDefName = 0;          // +0x6C "EntityDefName"
    int32_t m_countMin = 1;                // +0x70 "CountMin"
    int32_t m_countMax = 1;                // +0x74 "CountMax"
    uint32_t m_motionParams = 0;           // +0x78 "MotionParams"
    char m_entityName[0x40] = {};          // +0x7D "entityName"
};

// @func 0x00093054 SpawnEntityCommand::SpawnEntityCommand
SpawnEntityCommand::SpawnEntityCommand() = default;

// @func 0x0073F770 SpawnEntityCommand::~SpawnEntityCommand
// @func 0x0073F7A0 SpawnEntityCommand::~SpawnEntityCommand (deleting)
SpawnEntityCommand::~SpawnEntityCommand() = default;

// @func 0x00093150 SpawnEntityCommand::SpawnEntityCommand
SpawnEntityCommand::SpawnEntityCommand(XmlElement* element)
{
    element->GetHash(kAttrObject, &m_object, 0);
    element->GetHash(kAttrRefObject, &m_refObject, 0);
    element->GetHash(kAttrSpawnPt, &m_spawnPt, m_spawnPt);
    element->GetVec3(kAttrOffsetPos, &m_offsetPos.x, &kZero.x);
    element->GetVec3(kAttrSpawnOffsetPosRand, &m_vector30.x, &kZero.x);
    ape::Vec3 rotation = kZero;
    element->GetVec3(kAttrOffsetRot, &rotation.x, &kZero.x);
    m_offsetRot = QuatFromEulerDegrees(rotation);
    element->GetVec3(kAttrSpawnOffsetRotRand, &m_angular.x, &kZero.x);
    m_angular = ScaledVec(m_angular, kDegToRad);
    element->GetHash(kAttrPart, &m_part, 0);
    element->GetHash(kAttrPartVar, &m_partVar, 0);
    element->GetHash(kAttrEntityParams, &m_entityParams, 0);
    element->GetHash(kAttrEntityDefName, &m_entityDefName, 0);
    element->GetHash(kAttrMotionParams, &m_motionParams, 0);
    int32_t count = 1;
    element->GetInt(kAttrCountMin, &count, 1);
    if (count >= 0)
        m_countMin = count;
    element->GetInt(kAttrCountMax, &count, 1);
    if (count >= m_countMin)
        m_countMax = count;
    if (const char* name = element->GetString(kAttrEntityName))
        CopyName(m_entityName, sizeof(m_entityName), name);
}

// @func 0x000935B4 SpawnEntityCommand::Create
ApeAnimScriptCommand* SpawnEntityCommand::Create(XmlElement* element) const
{
    return new SpawnEntityCommand(element);
}

ape::Matrix34 SpawnEntityCommand::SpawnTransform(ApeAnimScriptInstance* instance) const
{
    ape::Matrix34 frame{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                        {0.0f, 0.0f, 0.0f, 1.0f}};
    if (ape::world::ApeObj* point = ape::world::FindObject(m_spawnPt, ape::world::kObjType_PointInstance))
        frame = point->GetWorld();

    ape::ApeAnimScriptObjectVar* refVar = m_refObject ? FindObjectVar(instance, m_refObject) : nullptr;
    ape::world::ApeObj* reference = refVar ? refVar->GetSceneObject() : nullptr;
    if (!reference)
        return frame;
    ape::Matrix34NormalizeAxes(frame, reference->GetWorld());

    uint32_t part = m_part;
    if (m_partVar) {
        ape::ApeAnimScriptVar* var = instance->FindVar(m_partVar);
        if (var && var->GetType() == ape::AnimScriptVarType::Int)
            part = static_cast<uint32_t>(var->GetInt());
    }
    if (part == 0)
        return frame;
    ape::world::ApeSkeleton* skeleton = reference->GetSkeleton();
    if (!skeleton) {
        // A child object of that name gives the whole frame.
        if (ape::world::ApeObj* child = FindInHierarchy(reference, part))
            frame = child->GetWorld();
        return frame;
    }
    ape::world::ApeLocatorSet* locators = reference->GetDef() ? reference->GetDef()->m_locators : nullptr;
    if (ape::world::ApeLocator* locator = locators ? locators->Find(part) : nullptr) {
        ape::Matrix34PreMultiply(frame, skeleton->model[locator->bone]);
        ape::Matrix34PreMultiply(frame, locator->transform);
    } else {
        const int bone = skeleton->FindBone(part);
        if (bone >= 0)
            ape::Matrix34PreMultiply(frame, skeleton->model[bone]);
    }
    return frame;
}

// @func 0x00093624 SpawnEntityCommand::Execute
// Spawns the entity params group, or CountMin..CountMax entities of
// EntityDefName (unless an entity named entityName already exists), in the
// spawn frame with the motion parameters' volume; the first one (or the
// existing entity) goes into the "object" variable.
void SpawnEntityCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    entity::SpawnFrame frame(SpawnTransform(instance));
    frame.offset = m_offsetPos;
    frame.rotation = m_offsetRot;
    frame.offsetRange = m_vector30;
    frame.angleRange = m_angular;

    entity::SpawnedEntities spawned;
    entity::Entity* result = nullptr;
    if (m_entityParams != 0) {
        entity::SpawnGroupInVolume(frame, m_entityParams, m_motionParams, &spawned);
    } else {
        if (m_entityName[0] != '\0')
            result = entity::FindEntity(ape::HashNameNoCase(m_entityName));
        if (!result) {
            entity::SpawnRequest request;
            request.group.defName = m_entityDefName;
            request.group.minCount = m_countMin;
            request.group.maxCount = m_countMax;
            request.name = m_entityName[0] != '\0' ? m_entityName : nullptr;
            entity::SpawnRequestAt(frame, request, m_motionParams, &spawned);
        }
    }
    if (!result && spawned.Count() != 0)
        result = spawned[0];
    if (!result || !result->object || m_object == 0)
        return;
    // NOTE: the console also stores the entity's animation controller
    // (+0xA4) in the variable's word +0x24; the port's variable has no room.
    if (ape::ApeAnimScriptObjectVar* var = FindObjectVar(instance, m_object))
        var->SetSceneObject(result->object);
}

// ---------------------------------------------------------------------------
// "SpawnDebris" (NOTE: name from a hash match): spawns physics chunks.

class SpawnDebrisCommand : public ApeAnimScriptCommand {
public:
    SpawnDebrisCommand();
    explicit SpawnDebrisCommand(XmlElement* element);
    ~SpawnDebrisCommand() override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;

private:
    // One "Chunk" child (0x30 bytes on the console).
    struct Chunk {
        uint32_t def = 0;                    // +0x00 "def"
        uint32_t hash04 = 0;                 // +0x04 attribute 0x63BBEE91: object variable that
                                             //       receives the chunk
        uint32_t part = 0;                   // +0x08 "part"
        ape::Vec3 offsetPos = kZero;         // +0x10 "OffsetPos"
        ape::Vec4 rotation = kIdentityQuat;  // +0x20 "OffsetRot" (degrees in data)
    };

    uint32_t m_refObject = 0;          // +0x0C "RefObject"
    float m_impulse = 0.0f;            // +0x10 "impulse"
    float m_impulseRand = 0.0f;        // +0x14 "ImpulseRand"
    ape::Vec3 m_impulseOffset = kZero; // +0x20 attribute 0x76D0D5A8
    ape::Vec3 m_spin = kZero;          // +0x30 attribute 0x425E8628 (radians)
    std::vector<Chunk> m_chunks;       // +0x40 array of 0x30-byte records
};

// @func 0x00093C80 SpawnDebrisCommand::SpawnDebrisCommand
SpawnDebrisCommand::SpawnDebrisCommand()
{
    m_chunks.reserve(8);
}

// @func 0x00093D50 SpawnDebrisCommand::SpawnDebrisCommand
SpawnDebrisCommand::SpawnDebrisCommand(XmlElement* element)
{
    m_chunks.reserve(8);
    element->GetHash(kAttrRefObject, &m_refObject, 0);
    element->GetFloat(kAttrImpulse, &m_impulse, 0.0f);
    element->GetFloat(kAttrImpulseRand, &m_impulseRand, 0.0f);
    element->GetVec3(kAttrImpulseOffset, &m_impulseOffset.x, &kZero.x);
    element->GetVec3(kAttrDebrisSpin, &m_spin.x, &kZero.x);
    m_spin = ScaledVec(m_spin, kDegToRad);

    for (XmlElement* child = element->FirstChildElement(kElementChunk); child;
         child = child->NextSiblingElement(kElementChunk)) {
        Chunk chunk;
        if (child->GetHash(kAttrDef, &chunk.def, 0) != ape::xml::kQuery_Ok)
            continue;
        child->GetHash(kAttrPart, &chunk.part, 0);
        child->GetVec3(kAttrOffsetPos, &chunk.offsetPos.x, &kZero.x);
        ape::Vec3 rotation = kZero;
        child->GetVec3(kAttrOffsetRot, &rotation.x, &kZero.x);
        child->GetHash(kAttrChunk04, &chunk.hash04, 0);
        chunk.rotation = QuatFromEulerDegrees(rotation);
        m_chunks.push_back(chunk);
    }
}

// @func 0x000941FC SpawnDebrisCommand::~SpawnDebrisCommand
// @func 0x00094264 SpawnDebrisCommand::~SpawnDebrisCommand (deleting)
SpawnDebrisCommand::~SpawnDebrisCommand() = default;

// @func 0x000942EC SpawnDebrisCommand::Create
ApeAnimScriptCommand* SpawnDebrisCommand::Create(XmlElement* element) const
{
    return new SpawnDebrisCommand(element);
}

namespace {
// Definition class bit of the TargetableC family (the debris chunks).
constexpr uint32_t kDefClass_TargetableC = 0x20;
// Game flag (+0x1C bit 4) that suppresses debris. NOTE: meaning unknown.
constexpr uint8_t kGameFlag1C_NoDebris = 0x10;
// Below this an impulse (or distance) counts as zero.
constexpr float kDebrisEpsilon = 1e-5f;

// `frame` moved to the reference object's part: a locator, a bone, or (on an
// object without skeleton) the child object of that name.
ape::Matrix34 DebrisPartFrame(ape::world::ApeObj* reference, uint32_t part, const ape::Matrix34& frame)
{
    ape::Matrix34 result = frame;
    ape::world::ApeSkeleton* skeleton = reference->GetSkeleton();
    ape::world::ApeDef* def = reference->GetDef();
    ape::world::ApeLocatorSet* locators = def ? def->m_locators : nullptr;
    if (skeleton && locators) {
        if (ape::world::ApeLocator* locator = locators->Find(part)) {
            ape::Matrix34PreMultiply(result, skeleton->model[locator->bone]);
            ape::Matrix34PreMultiply(result, locator->transform);
            return result;
        }
    }
    if (skeleton) {
        const int bone = skeleton->FindBone(part);
        if (bone >= 0)
            ape::Matrix34PreMultiply(result, skeleton->model[bone]);
        return result;
    }
    if (reference->m_firstChild) {
        if (ape::world::ApeObj* child = FindInHierarchy(reference, part))
            ape::Matrix34NormalizeAxes(result, child->GetWorld());
    }
    return result;
}

ape::Vec3 RandomUnitDirection()
{
    ape::Vec3 dir = {ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom), ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom),
                     ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom), 0.0f};
    const float inv = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    return ScaledVec(dir, inv);
}
} // namespace

// @func 0x00094378 SpawnDebrisCommand::Execute
// Spawns every chunk whose definition is a TargetableC entity in the
// reference object's frame (at its part when given, offset and rotated by
// the chunk). Each chunk flies away from the impulse origin (the reference
// frame at the 0x76D0D5A8 offset) with impulse +- ImpulseRand (a random
// direction when it sits on the origin) and spins by up to +-spin per axis.
// The chunks share the reference entity's collision system group so they
// do not collide with it or each other; a new group is made (and given to
// the reference entity) when it has none.
// NOTE: the random draws use the game generator through RandomRange; the
// console interleaves the generator steps differently, so the values differ.
void SpawnDebrisCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* /*state*/)
{
    if (g_game && (g_game->flags1C & kGameFlag1C_NoDebris))
        return;

    ape::Matrix34 frame = ape::world::kWorldIdentity;
    ape::world::ApeObj* reference = nullptr;
    entity::Entity* referenceEntity = nullptr;
    if (ape::ApeAnimScriptObjectVar* var = FindObjectVar(instance, m_refObject)) {
        reference = var->GetSceneObject();
        if (reference) {
            referenceEntity = entity::EntityFromWorldObject(reference, false, false);
            ape::Matrix34NormalizeAxes(frame, reference->GetWorld());
        }
    }

    // The collision system group of the chunks.
    uint32_t group = referenceEntity ? referenceEntity->GetRenderId() : 0;
    if (reference && group == 0 &&
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(reference->field_114)) == entity::kUserTag_ReleasedEntity)
        group = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(reference->field_118));
    if (group == 0 || group == 0xFFFFFFFFu) {
        // "Can't find system group for entity with RB '%s'. This is a
        // potential Havok spike!" (the console's report is compiled out).
        if (uint32_t fresh = NewCollisionSystemGroup())
            group = fresh;
        if (referenceEntity)
            referenceEntity->SetRenderId(group);
    }

    ape::Vec3 origin;
    ape::Matrix34TransformPoint(origin, m_impulseOffset, frame);

    for (const Chunk& chunk : m_chunks) {
        entity::EntityDef* def = entity::FindEntityDef(chunk.def);
        if (!def || !(def->classBits & kDefClass_TargetableC))
            continue;
        const auto* targetDef = static_cast<const entity::TargetableDefC*>(def);

        objects::TargetableCPlacement placement(100.0f, "", def, nullptr, ape::world::kWorldIdentity,
                                                ape::world::kWorldUnitScale, true,
                                                (targetDef->hitFlags & 0x80000000u) != 0);
        placement.flags |= kDefClass_TargetableC;
        placement.settings.field_20 = 0.0f;
        placement.field_114 = -1.0f;
        placement.field_118 = 3.4028235e38f;
        placement.field_11C = true;

        // The chunk's frame.
        ape::Matrix34 chunkFrame;
        ape::Matrix34FromQuat(chunkFrame, chunk.rotation, chunk.offsetPos);
        ape::Matrix34 partFrame = frame;
        if (chunk.part != 0 && reference)
            partFrame = DebrisPartFrame(reference, chunk.part, frame);
        ape::Matrix34 world = partFrame;
        ape::Matrix34PreMultiply(world, chunkFrame);
        ape::Matrix34NormalizeAxes(world);
        placement.transform = world;

        // Linear velocity away from the impulse origin.
        const float impulse = m_impulse + ape::RandomRange(-m_impulseRand, m_impulseRand, ape::g_gameRandom);
        ape::Vec3 velocity = kZero;
        if (std::fabs(impulse) >= kDebrisEpsilon) {
            const ape::Vec3& at = world.translation;
            const ape::Vec3 away = {at.x - origin.x, at.y - origin.y, at.z - origin.z, 0.0f};
            const float distance = std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
            velocity = distance >= kDebrisEpsilon ? ScaledVec(away, impulse / distance)
                                                  : ScaledVec(RandomUnitDirection(), impulse);
        }
        placement.settings.field_00 = velocity;
        // Angular velocity.
        placement.settings.rotation = {ape::RandomRange(-m_spin.x, m_spin.x, ape::g_gameRandom),
                                       ape::RandomRange(-m_spin.y, m_spin.y, ape::g_gameRandom),
                                       ape::RandomRange(-m_spin.z, m_spin.z, ape::g_gameRandom), 0.0f};

        entity::Entity* spawned = def->Spawn(&placement);
        if (!spawned)
            continue;
        spawned->SetBusyFlag(true);
        spawned->SetRenderId(group);
        if (chunk.hash04 != 0) {
            // NOTE: the console also stores the entity's animation controller
            // in the variable (as SpawnEntity does); the port's variable has no room.
            if (FindObjectVar(instance, chunk.hash04))
                SetScriptObjectVar(instance, chunk.hash04, spawned->object);
            else
                ape::TempHexString(chunk.hash04);   // NOTE: the console formats it for a warning only
        }
    }
}

// ---------------------------------------------------------------------------
// "SpawnRope" (NOTE: name from a hash match)

class SpawnRopeCommand : public ApeAnimScriptCommand {
public:
    SpawnRopeCommand();
    explicit SpawnRopeCommand(XmlElement* element);
    ~SpawnRopeCommand() override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;

private:
    uint32_t m_ropeDef = 0;           // +0x0C "RopeDef"
    uint32_t m_object = 0;            // +0x10 "object"
    uint32_t m_start = 0;             // +0x14 "Start"
    uint32_t m_end = 0;               // +0x18 "end"
    uint32_t m_hash1C = 0;            // +0x1C attribute 0x03FCC956: entity the length is measured to
    uint32_t m_hash20 = 0;            // +0x20 attribute 0xBFA06A67: start instance (no start entity)
    uint32_t m_hash24 = 0;            // +0x24 attribute 0x230121E0: end instance (no end entity)
    uint32_t m_hash28 = 0;            // +0x28 attribute 0x02F0137B: length instance
    uint32_t m_startPart = 0;         // +0x2C "StartPart"
    uint32_t m_endPart = 0;           // +0x30 "EndPart"
    ape::Vec3 m_startOffset = kZero;  // +0x40 "StartOffset"
    ape::Vec3 m_endOffset = kZero;    // +0x50 "endOffset"
    float m_length = 0.0f;            // +0x60 attribute "FixedLength" (NOTE: not set by the constructor)
    char m_entityName[0x40] = {};     // +0x64 "entityName"
};

// @func 0x000951C0 SpawnRopeCommand::SpawnRopeCommand
SpawnRopeCommand::SpawnRopeCommand() = default;

// @func 0x0073F7F8 SpawnRopeCommand::~SpawnRopeCommand
// @func 0x0073F828 SpawnRopeCommand::~SpawnRopeCommand (deleting)
SpawnRopeCommand::~SpawnRopeCommand() = default;

// @func 0x00095270 SpawnRopeCommand::SpawnRopeCommand
SpawnRopeCommand::SpawnRopeCommand(XmlElement* element)
{
    element->GetHash(kAttrRopeDef, &m_ropeDef, 0);
    element->GetHash(kAttrObject, &m_object, m_object);
    element->GetHash(kAttrStart, &m_start, m_start);
    element->GetHash(kAttrEnd, &m_end, m_end);
    element->GetHash(kAttrRope1C, &m_hash1C, m_hash1C);
    element->GetHash(kAttrRope20, &m_hash20, m_hash20);
    element->GetHash(kAttrRope24, &m_hash24, m_hash24);
    element->GetHash(kAttrRope28, &m_hash28, m_hash28);
    element->GetHash(kAttrStartPart, &m_startPart, m_startPart);
    element->GetHash(kAttrEndPart, &m_endPart, m_endPart);
    element->GetVec3(kAttrStartOffset, &m_startOffset.x, &m_startOffset.x);
    element->GetVec3(kAttrEndOffset, &m_endOffset.x, &m_endOffset.x);
    element->GetFloat(kAttrRopeLength, &m_length, m_length);
    if (const char* name = element->GetString(kAttrEntityName))
        CopyName(m_entityName, sizeof(m_entityName), name);
}

// @func 0x00095508 SpawnRopeCommand::Create
ApeAnimScriptCommand* SpawnRopeCommand::Create(XmlElement* element) const
{
    return new SpawnRopeCommand(element);
}

namespace {
constexpr uint32_t kRopeDefTypeBit = 0x1000;   // EntityDef::typeBits of rope definitions

// The entity in the object variable `varHash`, else the live entity named
// by the same hash. False when the hash names something that is not found.
bool RopeAnchorEntity(ApeAnimScriptInstance* instance, uint32_t varHash, entity::Entity*& out)
{
    out = nullptr;
    if (varHash == 0)
        return true;
    if (ape::ApeAnimScriptObjectVar* var = FindObjectVar(instance, varHash))
        out = entity::EntityFromWorldObject(var->GetSceneObject(), false, false);
    if (!out)
        out = entity::FindEntity(varHash);
    return out != nullptr;
}

// A placed instance of that name, else a point instance.
ape::world::ApeObj* RopeAnchorInstance(uint32_t name)
{
    if (name == 0)
        return nullptr;
    if (ape::world::ApeObj* object = ape::world::FindInstance(name, 0))
        return object;
    return FindPointObject(name);
}

float Distance(const ape::Vec3& a, const ape::Vec3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
} // namespace

// @func 0x00095580 SpawnRopeCommand::Execute
// Spawns a rope of RopeDef from the start object to the end object (the
// objects of the Start / end entities, else the instances named by the
// attributes 0xBFA06A67 / 0x230121E0), optionally on child parts. Its
// length (attribute "FixedLength", else the distance from the start to the
// length object) is capped by Entity.SpawnRope.RangeMax and sets the segment
// count. The rope goes into the "object" variable.
void SpawnRopeCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* /*state*/)
{
    entity::EntityDef* def = m_ropeDef ? entity::FindEntityDef(m_ropeDef) : nullptr;
    if (!def || !(def->typeBits & kRopeDefTypeBit)) {
        ape::TempHexString(m_ropeDef);   // NOTE: the console formats the name for a warning only
        return;
    }

    entity::Entity* startEntity = nullptr;
    entity::Entity* endEntity = nullptr;
    entity::Entity* lengthEntity = nullptr;
    if (!RopeAnchorEntity(instance, m_start, startEntity)) {
        ape::TempHexString(m_start);
        return;
    }
    if (!RopeAnchorEntity(instance, m_end, endEntity)) {
        ape::TempHexString(m_end);
        return;
    }
    // A missing length entity falls back to the end entity.
    if (!RopeAnchorEntity(instance, m_hash1C, lengthEntity))
        lengthEntity = endEntity;

    ape::world::ApeObj* start = startEntity ? startEntity->object : nullptr;
    ape::world::ApeObj* end = endEntity ? endEntity->object : nullptr;
    ape::world::ApeObj* lengthObject = lengthEntity ? lengthEntity->object : nullptr;
    if (!start)
        start = RopeAnchorInstance(m_hash20);
    if (!end)
        end = RopeAnchorInstance(m_hash24);
    if (!lengthObject) {
        lengthObject = RopeAnchorInstance(m_hash28);
        if (!lengthObject)
            lengthObject = end;
    }
    if (!start) {
        ape::TempHexString(m_start ? m_start : m_hash20);   // NOTE: warnings only
        return;
    }
    if (!end) {
        ape::TempHexString(m_end ? m_end : m_hash24);
        return;
    }
    if (!lengthObject) {
        ape::TempHexString(m_hash1C ? m_hash1C : m_hash28);
        return;
    }

    float length = m_length;
    if (length <= 0.0f)
        length = Distance(lengthObject->GetLocal().translation, start->GetLocal().translation);
    const float rangeMax = float(g_spawnRopeRangeMax);
    if (length > rangeMax)
        length = rangeMax;

    if (m_startPart)
        start = FindInHierarchy(start, m_startPart);
    if (m_endPart)
        end = FindInHierarchy(end, m_endPart);
    if (!start)
        return;   // NOTE: the console would use the missing part

    const auto* ropeDef = static_cast<const entity::EntityDefRope*>(def);
    int segments = int(length / (ropeDef->segmentLength * ropeDef->tension) + 0.5f);
    if (segments < 1)
        segments = 1;

    const char* name = m_entityName[0] != '\0' ? m_entityName : ape::TempFormat("Rope_%s", start->GetName());
    objects::RopePlacement placement(name, def, start, start->GetWorld(), ape::world::kWorldUnitScale, true, false, 0,
                                     end, m_startOffset, m_endOffset, uint32_t(segments), false);
    entity::Entity* spawned = def->Spawn(&placement);
    if (!spawned)
        return;
    auto* rope = static_cast<entity::RopeEntity*>(spawned);
    rope->ropeFlags &= uint16_t(~entity::RopeEntity::kRope_2000);
    rope->SetRopeObjectVisible(true);
    if (m_object != 0)
        SetScriptObjectVar(instance, m_object, rope->object);
}

// ---------------------------------------------------------------------------
// Hash 0x34F5E762 (name unknown): shows a text on a HUD object.

class HudShowTextCommand : public ApeAnimScriptCommand {
public:
    HudShowTextCommand();
    ~HudShowTextCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    char m_message[0x81] = {};   // +0x0C "msg"
    uint32_t m_hudObj = 0;       // +0x90 "HudObj"
    uint32_t m_animMode = 0;     // +0x94 attribute 0xFF457B34
    float m_animRate = -1.0f;    // +0x98 attribute 0xFF478E71
    float m_displayTime = -1.0f; // +0x9C attribute 0xE690CE6F
    bool m_flagA0 = false;       // +0xA0 attribute 0xC79F1CEE
    bool m_forceStart = true;    // +0xA1 "ForceStart"
};

// @func 0x00095F10 HudShowTextCommand::HudShowTextCommand
HudShowTextCommand::HudShowTextCommand() = default;

// @func 0x0073F880 HudShowTextCommand::~HudShowTextCommand
// @func 0x0073F8B0 HudShowTextCommand::~HudShowTextCommand (deleting)
HudShowTextCommand::~HudShowTextCommand() = default;

// @func 0x00095F78 HudShowTextCommand::Create
ApeAnimScriptCommand* HudShowTextCommand::Create(XmlElement* element) const
{
    auto* command = new HudShowTextCommand();
    const char* message = element->GetString(kAttrMsg);
    if (message && *message)
        CopyName(command->m_message, 0x80, message);
    element->GetHash(kAttrHudObj, &command->m_hudObj, command->m_hudObj);
    element->GetHash(kAttrAnimMode, &command->m_animMode, command->m_animMode);
    element->GetFloat(kAttrAnimRate, &command->m_animRate, command->m_animRate);
    element->GetFloat(kAttrDisplayTime, &command->m_displayTime, command->m_displayTime);
    element->GetBool(kAttrHudText28, &command->m_flagA0, command->m_flagA0);
    element->GetBool(kAttrForceStart, &command->m_forceStart, command->m_forceStart);
    return command;
}

// @func 0x00096130 HudShowTextCommand::Execute
void HudShowTextCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    void* hud = FindHudObject(m_hudObj);
    if (!hud)
        return;
    if (m_animMode != 0)
        HudSetAnimMode(hud, m_animMode);
    HudSetAnimRate(hud, m_animRate);
    HudShowText(hud, m_message[0] ? m_message : nullptr, m_displayTime, m_forceStart, m_flagA0);
    if (m_message[0])
        HudSetTextScript(hud, instance);
}

// ---------------------------------------------------------------------------
// "StopSound" family (hash 0xE7024843, name unknown): stops a voice, a sound
// group or every sound.

class StopSoundsCommand : public ApeAnimScriptCommand {
public:
    StopSoundsCommand();
    ~StopSoundsCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_soundGroup = 0;        // +0x0C "SoundGroup"
    uint32_t m_exclusivityGroup = 0;  // +0x10 "ExclusivityGroup"
    bool m_flag14 = false;            // +0x14 attribute 0x06FA4B5F
};

// @func 0x000961F0 StopSoundsCommand::StopSoundsCommand
StopSoundsCommand::StopSoundsCommand() = default;

// @func 0x0073F908 StopSoundsCommand::~StopSoundsCommand
// @func 0x0073F938 StopSoundsCommand::~StopSoundsCommand (deleting)
StopSoundsCommand::~StopSoundsCommand() = default;

// @func 0x00096248 StopSoundsCommand::Create
ApeAnimScriptCommand* StopSoundsCommand::Create(XmlElement* element) const
{
    auto* command = new StopSoundsCommand();
    element->GetHash(kAttrSoundGroup, &command->m_soundGroup, 0);
    element->GetHash(kAttrExclusivityGroup, &command->m_exclusivityGroup, command->m_exclusivityGroup);
    element->GetBool(kAttrStopSound14, &command->m_flag14, command->m_flag14);
    return command;
}

// @func 0x00096334 StopSoundsCommand::Execute
void StopSoundsCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    if (m_exclusivityGroup != 0)
        AudioStopTrackedVoice(m_exclusivityGroup);
    else if (m_soundGroup != 0)
        AudioStopCategory(m_soundGroup, m_flag14);
    else
        AudioStopAll();
}

// ---------------------------------------------------------------------------
// Hash 0xF5C11B05 (name unknown): acts on an animation layer of an entity's child.

class ChildAnimLayerCommand : public ApeAnimScriptCommand {
public:
    ChildAnimLayerCommand();
    ~ChildAnimLayerCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;  // +0x0C "object"
    uint32_t m_entity = 0;  // +0x10 "Entity"
    uint32_t m_child = 0;   // +0x14 "Child"
    uint32_t m_layer = 0;   // +0x18 "layer"
};

// @func 0x000963A0 ChildAnimLayerCommand::ChildAnimLayerCommand
ChildAnimLayerCommand::ChildAnimLayerCommand() = default;

// @func 0x000963F0 ChildAnimLayerCommand::~ChildAnimLayerCommand
// @func 0x00096420 ChildAnimLayerCommand::~ChildAnimLayerCommand (deleting)
ChildAnimLayerCommand::~ChildAnimLayerCommand() = default;

// @func 0x00096478 ChildAnimLayerCommand::Create
ApeAnimScriptCommand* ChildAnimLayerCommand::Create(XmlElement* element) const
{
    auto* command = new ChildAnimLayerCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrChild, &command->m_child, command->m_child);
    element->GetHash(kAttrLayer, &command->m_layer, command->m_layer);
    return command;
}

// @func 0x0009658C ChildAnimLayerCommand::Execute
// Pauses an animation layer of an entity (or of one of its children).
void ChildAnimLayerCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = ResolveEntity(instance, m_object, m_entity);
    if (entity && m_child != 0)
        entity = EntityFindChild(entity, m_child);
    if (!entity)
        return;
    if (void* character = EntityCharacter(entity))
        CharacterPauseAnimLayer(character, m_layer);
    else
        EntitySetAnimPaused(entity, m_layer, true);
}

// ---------------------------------------------------------------------------
// Hash 0xF05E4B22 (name unknown): stops a HUD object's animation.

class HudStopCommand : public ApeAnimScriptCommand {
public:
    HudStopCommand();
    ~HudStopCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_hudObj = 0;    // +0x0C "HudObj"
    bool m_flag10 = false;    // +0x10 attribute 0x2A1E8C78
    bool m_forceStop = true;  // +0x11 "ForceStop"
};

// @func 0x000966D8 HudStopCommand::HudStopCommand
HudStopCommand::HudStopCommand() = default;

// @func 0x0073F990 HudStopCommand::~HudStopCommand
// @func 0x0073F9C0 HudStopCommand::~HudStopCommand (deleting)
HudStopCommand::~HudStopCommand() = default;

// @func 0x00096730 HudStopCommand::Create
ApeAnimScriptCommand* HudStopCommand::Create(XmlElement* element) const
{
    auto* command = new HudStopCommand();
    element->GetHash(kAttrHudObj, &command->m_hudObj, 0);
    element->GetBool(kAttrHudStop10, &command->m_flag10, command->m_flag10);
    element->GetBool(kAttrForceStop, &command->m_forceStop, command->m_forceStop);
    return command;
}

// @func 0x00096820 HudStopCommand::Execute
void HudStopCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    HudStopByName(m_hudObj, m_flag10, m_forceStop);
}

// ---------------------------------------------------------------------------

void RegisterScriptCommandsU()
{
    auto& prototypes = ape::CommandPrototypes();
    prototypes.Add(AnimHash("SpawnEntity"), new SpawnEntityCommand());
    prototypes.Add(AnimHash("SpawnDebris"), new SpawnDebrisCommand());
    prototypes.Add(AnimHash("SpawnRope"), new SpawnRopeCommand());
    prototypes.Add(0x34F5E762u, new HudShowTextCommand());
    prototypes.Add(ape::NameHash("StopAllSounds"), new StopSoundsCommand());
    prototypes.Add(0xF5C11B05u, new ChildAnimLayerCommand());
    prototypes.Add(0xF05E4B22u, new HudStopCommand());
}

} // namespace levels
} // namespace sly

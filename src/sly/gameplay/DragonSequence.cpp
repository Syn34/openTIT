// openTIT - Dragon boss attack sequences.
#include "sly/gameplay/DragonSequence.h"
#include "sly/entity/PhysicsHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/Projectiles.h"
#include "sly/entity/EntityHooks.h"
#include "sly/components/AnimComponent.h"
#include "sly/tuning/MegaKnightDragonTuning.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/GameMessages.h"
#include "sly/game/GameScripts.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/Wind.h"
#include "sly/entity/MiscEntities.h"
#include "sly/levels/GameServices.h"
#include "sly/levels/ai/AIController.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/script/ScriptVars.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/objects/ObjectsHooks.h"
#include "ape/world/ApeInstances.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AudioSystem.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Upgrades.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ComponentHooks.h"
#include "sly/game/GameEvent.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

// @func 0x002F63E0 DragonBoss::PlayClip
void DragonBoss::PlayClip(float blend, uint32_t clip, bool loop)
{
    auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent());
    anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, clip, 0, loop, -1);
    for (DragonBodyPart* head : heads) {
        if (head->alive && head->available)
            static_cast<components::AnimComponent*>(GetCharacterComponent())
                ->PlayAnim(1.0f, blend, 0.0f, 0.0f, clip, head->field_28, loop, -1);
    }
}

// @func 0x002FBCC8 DragonSpawnHeldProjectile
entity::Entity* DragonSpawnHeldProjectile(float speed, entity::Entity* owner, entity::EntityDef* def,
                                          const ape::Matrix34& frame, const ape::Vec3& target)
{
    ape::Matrix34 launch = ape::world::kWorldIdentity;
    launch.translation = {frame.translation.x, frame.translation.y, frame.translation.z, 1.0f};
    entity::Entity* spawned = entity::SpawnProjectile(speed, def, owner, launch, ape::world::kWorldZero,
                                                      owner->GetRenderId(), nullptr, nullptr, true);
    if (!spawned)
        return nullptr;
    auto* projectile = static_cast<entity::PhysicalEntity*>(spawned);
    ape::Matrix34 aim = ape::world::kWorldIdentity;
    aim.translation = {target.x, target.y, target.z, 1.0f};
    projectile->SetCarriedTransform(aim);
    projectile->launchPoint = frame.translation;
    return projectile;
}

namespace {

constexpr uint32_t kAttr_Name     = ape::NameHash("Name");
constexpr uint32_t kAttr_FireOnce = ape::NameHash("ExecuteOnce");
constexpr uint32_t kAttr_Time     = ape::NameHash("Duration");
constexpr uint32_t kAttr_State    = ape::NameHash("Script");
constexpr uint32_t kVar_Speed     = ape::NameHash("AnimSpeed");
constexpr uint32_t kVar_This      = ape::NameHash("this");
constexpr uint32_t kState_Idle    = ape::NameHash("Idle");

// Thread body part names.
constexpr uint32_t kPart_RandomA = ape::NameHash("Head1");
constexpr uint32_t kPart_RandomB = ape::NameHash("Head2");
constexpr uint32_t kPart_Root    = ape::NameHash("Root");
constexpr uint32_t kPart_Laser   = ape::NameHash("Laser");
// Command names that pick their own body part.
constexpr uint32_t kCmd_RootState = ape::NameHash("Smash");
constexpr uint32_t kCmd_Wind      = ape::NameHash("Wind");

// Element names of the commands.
constexpr uint32_t kElem_FireballA       = ape::NameHash("FireballA");
constexpr uint32_t kElem_FireballB       = ape::NameHash("FireballB");
constexpr uint32_t kElem_FireballC       = ape::NameHash("FireballC");
constexpr uint32_t kElem_FlameStart      = ape::NameHash("FlameStart");
constexpr uint32_t kElem_Rumble          = ape::NameHash("Rumble");
constexpr uint32_t kElem_FlameEnd        = ape::NameHash("FlameEnd");
constexpr uint32_t kElem_Wind            = ape::NameHash("Wind");
constexpr uint32_t kElem_Wait            = ape::NameHash("Wait");
constexpr uint32_t kElem_NextCollection  = ape::NameHash("StartNextCollection");
constexpr uint32_t kElem_Prime           = ape::NameHash("Prime");
constexpr uint32_t kElem_Laser           = ape::NameHash("Laser");
constexpr uint32_t kElem_Flame           = ape::NameHash("Flame");
constexpr uint32_t kElem_EnableThread    = ape::NameHash("EnableThread");
constexpr uint32_t kElem_SpawnBabyDragons = ape::NameHash("SpawnBabyDragons");
constexpr uint32_t kElem_UnPrime         = ape::NameHash("UnPrime");
constexpr uint32_t kElem_FireballHoming  = ape::NameHash("FireballHoming");
constexpr uint32_t kElem_Ignored         = ape::NameHash("Smash");
constexpr uint32_t kElem_Thread          = ape::NameHash("Thread");
constexpr uint32_t kElem_Collection      = ape::NameHash("ThreadCollection");

// Action states.
constexpr uint32_t kActionState[13] = {
    0, ape::NameHash("Prime"), ape::NameHash("UnPrime"), ape::NameHash("Rumble"), ape::NameHash("FireballA"), ape::NameHash("FireballB"), ape::NameHash("FireballC"),
    0, 0, 0, 0, 0, ape::NameHash("Smash"),
};
constexpr uint32_t kHomingDefaultState = ape::NameHash("FireballHoming");
constexpr uint32_t kEvent_ProjectileMissed = 0x82485B95;

// The game's shared random generator (0x01164890).
uint32_t s_randomSeed = 0x12345678;

uint32_t Rotl(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

void SetFloatVar(ape::ApeAnimScriptInstance* script, uint32_t name, float value)
{
    if (!script)
        return;
    if (ape::ApeAnimScriptVar* var = script->FindVar(name))
        if (var->GetType() == ape::AnimScriptVarType::Float)
            static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(value);
}

void SetIntVar(ape::ApeAnimScriptInstance* script, uint32_t name, int32_t value)
{
    if (!script)
        return;
    if (ape::ApeAnimScriptVar* var = script->FindVar(name))
        if (var->GetType() == ape::AnimScriptVarType::Int)
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(value);
}

void StepScript(ape::ApeAnimScriptInstance* script, float dt)
{
    if (script && !script->IsFinished(true))
        script->Update(dt);
}

} // namespace

// ===========================================================================
// Body parts

int DragonBoss::HeadIndex(const DragonBodyPart* part) const
{
    for (int i = 0; i < kHeadCount; ++i)
        if (heads[i] == part)
            return i;
    return -1;
}

// ===========================================================================
// Construction

// @func 0x00767C20 DragonBodyPart::DragonBodyPart
DragonBodyPart::DragonBodyPart(const char* partName, uint32_t layer, int32_t bone, uint32_t partId,
                               uint32_t neckBoneName)
    : field_24(partId), field_28(layer), neckBone(neckBoneName), field_30(bone)
{
    ape::StrCopy(name, partName);
    nameHash = ape::HashNameNoCase(name);
}

namespace {
// The head entities in the level (also the names NotifyHeadEvent knows).
constexpr uint32_t kHeadEntityNames[DragonBoss::kHeadCount] = {0x37C9BF3Cu, 0x37C9BF3Du, 0x37C9BF3Eu};
// Per head: the two models that mirror its states.
constexpr uint32_t kHeadModelNames[DragonBoss::kHeadCount][2] = {
    {0x897983F0u, 0x897983F6u}, {0x897987B1u, 0x897987B7u}, {0x89798B72u, 0x89798B78u}};

constexpr uint32_t kScript_Root = 0x7C9E2F53u;
constexpr uint32_t kScript_Head = 0x7576A015u;
constexpr uint32_t kScript_Laser = 0x96C0E3B0u;
constexpr uint32_t kVar_Dragon = 0x0027469Eu;      // object: the dragon's world object
constexpr uint32_t kVar_Layer = ape::NameHash("Layer");  // int: the part's animation layer
constexpr uint32_t kVar_PartId = ape::NameHash("Part");  // int: the part id
constexpr uint32_t kVar_NeckBone = ape::NameHash("NeckPart");  // int: the neck bone name
constexpr uint32_t kVar_HeadObject = ape::NameHash("HeadEntity");  // object: the head entity's world object
constexpr uint32_t kVar_PartSpeed = ape::NameHash("AnimSpeed");  // float
constexpr uint32_t kVar_HeadMaterial = 0xE6048E1Fu;
constexpr uint32_t kHeadMaterial0 = 0xEB54E7AAu;   // + head index
constexpr uint32_t kVar_WindObject0 = 0xC4CFC3B8u; // + index, root script: the wind instances
constexpr uint32_t kState_Start = ape::NameHash("Spawn");
constexpr uint32_t kSpawnerFirst = ape::NameHash("SAISpawner_mechdragon_A"), kSpawnerLast = ape::NameHash("SAISpawner_mechdragon_I");
constexpr uint32_t kHeadTargetDef = ape::NameHash("CarmelitaMarker");
constexpr uint32_t kHiddenTimeScale = ape::NameHash("onHide");  // value handed to SetTimeScale, as for the radar guides
constexpr uint32_t kIdleClip = 0x7990C48Au;
constexpr uint32_t kDragonListenGroup = ape::NameHash("EntityBossDragon");
constexpr uint32_t kWindName = 0x1D4EA02Cu;

// Typed lookup the constructor repeats for each name: the descendant only
// when it is an actor (type bit 2).
entity::Entity* FindActorDescendant(entity::Entity* root, uint32_t name)
{
    entity::Entity* found = root->FindDescendant(name);
    return found && found->HasTypeBit(2) ? found : nullptr;
}

entity::Entity* FindEntityWithTypeBit(uint32_t name, uint32_t typeBit)
{
    entity::Entity* found = entity::FindEntity(name);
    return found && found->HasTypeBit(typeBit) ? found : nullptr;
}

// A part script instance: kept after it finishes, bound to the dragon's
// object, with the part's layer and id and a speed of 1.
ape::ApeAnimScriptInstance* MakePartScript(uint32_t scriptName, ape::world::ApeObj* dragonObject,
                                           const DragonBodyPart& part)
{
    ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true);
    if (!script)
        return nullptr;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    instance->SetRemoveWhenFinished(false);
    levels::SetScriptObjectVar(instance, kVar_Dragon, dragonObject);
    SetIntVar(instance, kVar_Layer, int32_t(part.field_28));
    SetIntVar(instance, kVar_PartId, int32_t(part.field_24));
    return instance;
}

// Hides an instance found by name and keeps it in `list`; `first`..`last`
// numbers the format.
void CollectHiddenInstances(ape::ApeTArray<void*>& list, const char* format, uint32_t first, uint32_t last)
{
    for (uint32_t i = first; i <= last; ++i) {
        ape::world::ApeGeomInstance* instance =
            ape::world::FindAnyGeomInstance(ape::HashNameNoCase(ape::TempFormat(format, i)));
        if (!instance)
            continue;
        list.PushBack(instance);
        instance->SetVisible(false, true);
    }
}

void CollectEntities(ape::ApeTArray<void*>& list, const char* format, uint32_t first, uint32_t last,
                     uint32_t typeBit)
{
    for (uint32_t i = first; i <= last; ++i)
        if (entity::Entity* found = FindEntityWithTypeBit(ape::HashNameNoCase(ape::TempFormat(format, i)), typeBit))
            list.PushBack(found);
}
} // namespace

// @func 0x002F6578 DragonBoss::DragonBoss
DragonBoss::DragonBoss(const objects::ActorInstanceDesc& desc)
    : ActorEntity(desc),
      root("Root", 0, 0, 0, 0),
      laser("Laser", 0, 0, 0, 0),
      headParts{{"HeadA", 0x5DF8CDD3u, FindBone(ape::NameHash("NeckA_11")), ape::NameHash("HeadA"), ape::HashNameNoCase("NeckA_1")},
                {"HeadB", 0x5DF8CDD4u, FindBone(ape::NameHash("NeckB_11")), ape::NameHash("HeadB"), ape::HashNameNoCase("NeckB_1")},
                {"HeadC", 0x5DF8CDD5u, FindBone(ape::NameHash("NeckC_11")), ape::NameHash("HeadC"), ape::HashNameNoCase("NeckC_1")}}
{
    maxHealth = 100.0f;
    for (int i = 0; i < kHeadCount; ++i) {
        heads[i] = &headParts[i];
        heads[i]->dragon = this;
    }

    for (int i = 0; i < kHeadCount; ++i) {
        headModelA[i] = FindActorDescendant(this, kHeadModelNames[i][0]);
        headModelB[i] = FindActorDescendant(this, kHeadModelNames[i][1]);
    }
    // The head entities report projectile hits and refuse interactions.
    for (int i = 0; i < kHeadCount; ++i) {
        auto* head = static_cast<entity::ActorEntity*>(FindActorDescendant(this, kHeadEntityNames[i]));
        headEntities[i] = head;
        if (!head)
            continue;
        head->projectileFilter = &DragonBoss::NotifyHeadEvent;
        head->SetRenderId(GetRenderId());
        head->actorFlags |= 0x40000000u;
    }

    // Part scripts: the root, each head (with its entity, neck bone and
    // material) and the laser, all started in their first state.
    if (ape::ApeAnimScriptInstance* script = MakePartScript(kScript_Root, object, root)) {
        SetFloatVar(script, kVar_PartSpeed, 1.0f);
        script->SetStateAndUpdate(kState_Start);
        root.script = script;
    }
    for (int i = 0; i < kHeadCount; ++i) {
        ape::ApeAnimScriptInstance* script = MakePartScript(kScript_Head, object, *heads[i]);
        if (!script)
            continue;
        if (headEntities[i])
            levels::SetScriptObjectVar(script, kVar_HeadObject, headEntities[i]->object);
        SetIntVar(script, kVar_NeckBone, int32_t(heads[i]->neckBone));
        SetFloatVar(script, kVar_PartSpeed, 1.0f);
        if (void* material = levels::FindLiveMaterial(kHeadMaterial0 + uint32_t(i))) {
            if (ape::ApeAnimScriptVar* var = script->FindVar(kVar_HeadMaterial))
                if (var->GetType() == ape::AnimScriptVarType::Material)
                    static_cast<ape::ApeAnimScriptMaterialVar*>(var)->SetMaterial(material);
        }
        script->SetStateAndUpdate(kState_Start);
        heads[i]->script = script;
    }
    if (ape::ApeAnimScriptInstance* script = MakePartScript(kScript_Laser, object, laser)) {
        SetFloatVar(script, kVar_PartSpeed, 1.0f);
        script->SetStateAndUpdate(kState_Start);
        laser.script = script;
    }

    // The breath wind, made switched off. NOTE: the console takes the frame
    // from its identity matrix with the z axis replaced by the global axis
    // vector 0x01164B70 (taken here to be +z, i.e. identity).
    ape::Matrix34 windFrame;
    ape::Matrix34FromTranslation(windFrame, {0.0f, 0.0f, 0.0f, 0.0f});
    const objects::WindFieldParams windParams(kWindName, 0, windFrame, g_dragonBossWindStr.Get(),
                                              g_dragonBossRampUp.Get(), g_dragonBossRampDown.Get(), 0.0f,
                                              g_dragonBossAirDampeningTime.Get(),
                                              g_dragonBossAirDampeningPercent.Get(), true);
    wind = objects::WindFieldCreate(windParams);
    if (wind)
        wind->SetEnabled(false);

    // Level pieces the fight drives.
    CollectHiddenInstances(objectsB, "INST_DragonBreath%i", 1, 18);
    for (uint32_t i = 1; i <= 18; ++i) {
        const char* format = i <= 9 ? "TriggerFlame0%i_01" : "TriggerFlame%i_01";
        if (entity::Entity* trigger = FindEntityWithTypeBit(ape::HashNameNoCase(ape::TempFormat(format, i)), 27))
            bodies.PushBack(trigger);
    }
    CollectHiddenInstances(objectsA, "INST_DragonWind%i", 1, 6);
    for (uint32_t i = 0; i < objectsA.Count(); ++i)
        levels::SetScriptObjectVar(root.script, kVar_WindObject0 + i, static_cast<ape::world::ApeObj*>(objectsA[i]));
    for (uint32_t name = kSpawnerFirst; name <= kSpawnerLast; ++name)
        if (Spawner* spawner = g_spawnManager ? g_spawnManager->FindSpawner(name) : nullptr)
            field_408.PushBack(spawner);
    for (uint32_t i = 1; i <= 3; ++i)
        if (ape::world::ApeObj* point =
                levels::FindPointObject(ape::HashNameNoCase(ape::TempFormat("spawn_finisher_interact_0%i", i))))
            field_430.PushBack(point);

    // A hidden target guide per head, at its finisher point.
    entity::EntityDef* targetDef = entity::FindEntityDef(kHeadTargetDef);
    // NOTE: definition registry flag 0x80, as for the radar's guides.
    if (targetDef && (targetDef->registryFlags & 0x80u) != 0) {
        for (int i = 0; i < kHeadCount; ++i) {
            ape::Matrix34 frame;
            ape::Matrix34FromTranslation(frame, {0.0f, 0.0f, 0.0f, 0.0f});
            if (auto* point = static_cast<ape::world::ApeObj*>(field_430.Count() > uint32_t(i) ? field_430[i] : nullptr))
                frame.translation = {point->GetWorld().translation.x, point->GetWorld().translation.y,
                                     point->GetWorld().translation.z, frame.translation.pad};
            objects::PlacementB193A8 placement(targetDef->name, targetDef, frame, false, nullptr, false);
            entity::Entity* target = targetDef->Spawn(&placement);
            headTargets[i] = target;
            if (!target)
                continue;
            target->SetVisible(false, true, true, true);
            auto* guide = static_cast<entity::ScriptedObjectB193C8*>(target);
            guide->SetAnchor(frame);
            if (target->object)
                target->object->SetVisible(false, true);
            target->SetTimeScale(kHiddenTimeScale, true);
            guide->guideFlags &= ~entity::ScriptedObjectB193C8::kGuide_Shown;
        }
    }

    CollectEntities(field_44C, "INST_ENPlatformAA%i", 1, 4, 1);
    CollectEntities(field_44C, "INST_ENPlatformAB%i", 1, 20, 1);
    CollectEntities(field_44C, "INST_ENPlatformAC%i", 1, 18, 1);
    CollectEntities(field_44C, "INST_ENPlatformAD%i", 1, 10, 1);

    PlayClip(0.0f, kIdleClip, true);
    RegisterListener(this, kDragonListenGroup, true);
}

namespace {
constexpr uint32_t kMode1Clip = ape::NameHash("Dragon_Idle");
constexpr uint32_t kMode2Clip = 0xA4F1083Fu;
constexpr uint32_t kMode1Slot32Value = ape::NameHash("Phase1Start");   // NOTE: value handed to virtual slot 32
constexpr uint32_t kMode2Slot32Value = ape::NameHash("Phase2Start");
constexpr uint32_t kIntroHelpScript = 0x749321C8u;
constexpr uint64_t kPlatformClassBit = 0x40000u;   // cleared on every platform when a mode starts
constexpr int32_t kModeStartHold = 3;
} // namespace

// The parts both mode starts share: platforms, encounter, heads, the head
// alive tunings, and the phase state cleared.
static void ResetForMode(DragonBoss& dragon, int32_t headHP)
{
    for (void* platform : dragon.field_44C)
        static_cast<entity::Entity*>(platform)->SetClassBits(kPlatformClassBit, false, false);
    dragon.ResetEncounter();
    for (DragonBodyPart* head : dragon.heads) {
        head->field_3C = uint32_t(headHP);
        head->field_40 = headHP;
        head->alive = true;
        head->available = true;
        head->busy = false;
    }
    g_dragonBossHead1Alive.SetBool(true);
    g_dragonBossHead2Alive.SetBool(true);
    g_dragonBossHead3Alive.SetBool(true);
}

static void EmptySpawners(DragonBoss& dragon)
{
    for (void* entry : dragon.field_408) {
        auto* spawner = static_cast<Spawner*>(entry);
        spawner->DespawnAll(true);
        spawner->Deactivate(false);
    }
}

static void ClearPhaseState(DragonBoss& dragon)
{
    dragon.field_448 = 0;
    dragon.mode = 0;
    dragon.field_1B8 = 0.0f;
    dragon.currentPhase = nullptr;
    dragon.randomPartA = nullptr;
    dragon.randomPartB = nullptr;
    dragon.projectileDef = nullptr;
    dragon.projectileDefAlt = nullptr;
    dragon.homingSource = {0.0f, 0.0f, 0.0f, 0.0f};
    dragon.field_1F0 = false;
    dragon.field_1F4 = 0.0f;
    dragon.field_1F8 = false;
    dragon.field_200 = 0;
}

// Health from the living heads (plus `bonus`): a sixth of the maximum each.
static void SetHealthFromHeads(DragonBoss& dragon, int bonus)
{
    int count = bonus;
    for (DragonBodyPart* head : dragon.heads)
        if (head->alive)
            ++count;
    dragon.health = std::min(float(count) * (1.0f / 6.0f) * 100.0f, dragon.maxHealth);
    hud::SnapMeterA();
}

// @func 0x00301868 DragonBoss::StartMode1
void DragonBoss::StartMode1()
{
    ResetForMode(*this, int32_t(g_dragonBossPhase1HeadHP));
    hud::SetContextByString(this, "Dragon");
    hud::UpdateMeterA();
    SetTimeScale(kMode1Slot32Value, true);
    if (g_dragonBossContextualHelpEnabled.Get() && !field_218) {
        StartObjectScript(kIntroHelpScript, nullptr, 0, true);
        field_218 = true;
    }
    EmptySpawners(*this);
    PlayClip(g_dragonBossDefaultAnimBlend.Get(), kMode1Clip, true);
    ClearPhaseState(*this);
    field_219 = true;
    field_1B8 = 2.0f;
    field_200 = kModeStartHold;
    mode = 1;
    field_210 = 6;
    SetHealthFromHeads(*this, 3);
}

// @func 0x00301428 DragonBoss::StartMode2
void DragonBoss::StartMode2()
{
    ResetForMode(*this, int32_t(g_dragonBossPhase2HeadHP));
    if (!field_219) {
        hud::SetContextByString(this, "Dragon");
        hud::UpdateMeterA();
    }
    SetTimeScale(kMode2Slot32Value, true);
    EmptySpawners(*this);
    PlayClip(g_dragonBossDefaultAnimBlend.Get(), kMode2Clip, false);
    ClearPhaseState(*this);
    mode = 2;
    field_200 = kModeStartHold;
    if (field_219) {
        // Coming from mode 1: the first head models are let go.
        for (void*& model : headModelA) {
            if (model)
                static_cast<entity::Entity*>(model)->SetTimeScale(1, true);
            model = nullptr;
        }
    } else {
        field_1F8 = true;
        field_1F4 = 1.0f;
    }
    field_210 = 8;
    SetHealthFromHeads(*this, mode == 1 ? 3 : 0);
}

// @func 0x003011E0 DragonBoss::KillSpawnedEnemies
void DragonBoss::KillSpawnedEnemies()
{
    constexpr uint32_t kDeathScript = 0x61D2ACD0u;
    constexpr int32_t kAIState_Dying = 13;   // NOTE: name from use
    for (void* entry : field_408) {
        for (WorldObject* object : static_cast<Spawner*>(entry)->spawned) {
            auto* enemy = reinterpret_cast<entity::ScriptedEntity*>(object);
            if (!enemy->IsAlive())
                continue;
            auto* ai = static_cast<levels::ai::AIController*>(enemy->listener);
            if (!ai) {
                // NOTE: the console passes an undefined source.
                enemy->Damage(enemy->maxHealth, nullptr, 0);
                continue;
            }
            if (ai->state == kAIState_Dying)
                continue;
            // The death script runs on the enemy's world object ("this").
            if (ape::ApeAnimScriptInstance* script = StartObjectScript(kDeathScript, nullptr, 0, true)) {
                if (ape::ApeAnimScriptVar* self = script->FindVar(kVar_This)) {
                    if (self->GetType() == ape::AnimScriptVarType::Object)
                        static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetSceneObject(enemy->object);
                }
                levels::SetScriptObjectVar(script, kVar_Dragon, enemy->object);
                script->Update(0.0f);
            }
        }
    }
}

// ===========================================================================
// Level messages

namespace {

// Messages of the dragon's level scripts. NOTE: named from what they do here.
enum DragonMessage : uint32_t {
    kDragonMsg_FlameDone = 0x8024237Bu,        // argument: head index; a busy head's flame ended
    kDragonMsg_ProjectileA = 0x82485B95u,      // argument: head layer; passed to the running phase
    kDragonMsg_ProjectileB = ape::NameHash("FireballHoming"),
    kDragonMsg_HudPulse = 0x8D3A9BB0u,
    kDragonMsg_BurnHeld = 0x1B2F8E65u,         // the held fireballs burn up
    kDragonMsg_StartMode2 = ape::NameHash("StartPhase2"),
    kDragonMsg_StartMode1 = ape::NameHash("StartPhase1"),
    kDragonMsg_Roar = 0x3745FB08u,
    kDragonMsg_Idle = 0x36B5204Bu,
    kDragonMsg_EnemyDied = 0x2CEDC177u,        // sender: the enemy; may drop health
    kDragonMsg_RumbleSound = ape::NameHash("RumbleSoundStart"),
    kDragonMsg_WindOff = ape::NameHash("WindStop"),
    kDragonMsg_HeadLostLine = 0xE707023Du,
    kDragonMsg_CoupDeGrace = 0xD39C61BEu,
    kDragonMsg_StopRumble = 0xC5EFE200u,
    kDragonMsg_FireballFirst = ape::NameHash("FireballA"),  // 0x952A45AC-AE: fireball kinds; argument: head layer
    kDragonMsg_FireballLast = ape::NameHash("FireballC"),
    kDragonMsg_WindOn = ape::NameHash("WindStart"),
};
constexpr uint32_t kDragonEntityName = ape::NameHash("INST_Dragon01");
constexpr uint32_t kHeadLayerBase = 0x5DF8CDD3u;         // animation layer of head 0 (DragonBodyPart::field_28)
constexpr uint32_t kFlameDoneScript = 0x4CBF9462u;
constexpr uint32_t kClip_Roar = 0x0550CB23u;
constexpr uint32_t kClip_DeadHeadRoar = 0xE97C25E0u;
constexpr uint32_t kClip_Idle = ape::NameHash("Dragon_Idle");
constexpr uint32_t kHud_DragonPulse = 0xEC9B20D1u;
constexpr uint32_t kHudClip_Pulse = ape::NameHash("ButtonR1_Mash");
constexpr uint32_t kSound_Rumble = 0x03F0FDE2u;
constexpr uint32_t kSoundBank_Rumble = 0x16B2AE61u;
constexpr uint32_t kSoundKind_Rumble = 0x7641A763u;
constexpr uint32_t kSound_DragonRumble = ape::NameHash("DragonRumble");
// Lines when a head is lost: base + heads alive - 2 (mode 1 / mode 2).
constexpr uint32_t kHeadLostLineMode1 = 0x13CCF51Cu;
constexpr uint32_t kHeadLostLineMode2 = 0x48B3305Du;
constexpr uint32_t kCoupDeGraceSequence = 0x4F55EB07u;
constexpr uint32_t kPartState_Recovered = 0x94DFF41Du;
// Cut-scene variables of the coup de grace.
constexpr uint32_t kVar_Player = ape::NameHash("Player");
constexpr uint32_t kVar_HeadTarget = 0x59F75E35u;
constexpr uint32_t kHeadTargetMode1 = 0x9BD43F6Bu;      // + head index
constexpr uint32_t kHeadTargetMode2 = 0x9BD43F8Au;
constexpr uint32_t kVar_FailCamera = 0x9D7DF6DDu;
constexpr uint32_t kVar_C6191199 = 0xC6191199u;          // NOTE: always 0x57770D87
constexpr uint32_t kVar_HeadName = 0xB998F9BFu;          // head index - 0x642BC09B (a name hash range)
constexpr uint32_t kHeadNameBase = 0x642BC09Bu;

entity::Entity* PlayerCharacterOrNull()
{
    entity::Entity* player = g_game->Player(0).character;
    return player && player->HasTypeBit(3) ? player : nullptr;
}

components::AnimComponent* AnimOfDragon(DragonBoss* dragon)
{
    return static_cast<components::AnimComponent*>(dragon->GetCharacterComponent());
}

} // namespace

// @func 0x00301C48 DragonBoss::HandleMessage
// The script messages of the dragon fight: mode starts, roar / idle clips on
// the body and the living heads, fireballs from a head (projectile
// definition, FireballSrcOffset along the bone's x axis), projectile events
// for the running phase, the wind field on (with the player in it, the
// spawned enemies killed) and off, health dropped by dying enemies (the
// phase's HealthPercent chance), the HUD pulse, the rumble sound, the "head
// lost" line and the coup de grace: the finished head recovers (its models
// lose their damage stages) and the coup de grace sequence is queued with
// the player, the head's target, the fail camera and the head's name.
void DragonBoss::HandleMessage(const entity::EntityMessage& msg)
{
    if (nameHash != kDragonEntityName)
        return;
    const uint32_t id = msg.id;
    const float blend = g_dragonBossDefaultAnimBlend.Get();

    if (id >= kDragonMsg_FireballFirst && id <= kDragonMsg_FireballLast) {
        if (!projectileDef)
            return;
        DragonBodyPart* head = heads[msg.argument - kHeadLayerBase];
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        DragonBoneTransform(this, head->field_30, frame);
        const float offset = g_dragonBossFireballSrcOffset.Get();
        frame.translation = {frame.translation.x + frame.xAxis.x * offset, frame.translation.y + frame.xAxis.y * offset,
                             frame.translation.z + frame.xAxis.z * offset, 0.0f};
        SpawnFireball(frame, id, projectileDef);
        return;
    }

    switch (id) {
    case kDragonMsg_FlameDone: {
        const int32_t index = int32_t(msg.argument);
        if (index < 0 || index > 2)
            return;
        DragonBodyPart* head = heads[index];
        if (!head->busy)
            return;
        if (head->field_3C)
            --head->field_3C;
        StartObjectScript(kFlameDoneScript, nullptr, 0, true);
        return;
    }
    case kDragonMsg_ProjectileA:
    case kDragonMsg_ProjectileB:
        if (currentPhase)
            currentPhase->ForwardProjectileEvent(heads[msg.argument - kHeadLayerBase], id);
        return;
    case kDragonMsg_HudPulse: {
        hud::HudObject* pulse = hud::Find(kHud_DragonPulse);
        if (pulse && field_210 != 3 && pulse->animController)
            hud::PlayHudClip(pulse->animController, kHudClip_Pulse, 1.0f, true);
        return;
    }
    case kDragonMsg_BurnHeld:
        field_1F0 = true;
        return;
    case kDragonMsg_StartMode2:
        StartMode2();
        return;
    case kDragonMsg_StartMode1:
        StartMode1();
        return;
    case kDragonMsg_Roar: {
        // The body and the free living heads roar; in mode 1 the dead heads
        // play their own clip.
        components::AnimComponent* anim = AnimOfDragon(this);
        anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_Roar, 0, false, 0);
        for (DragonBodyPart* head : heads) {
            if (head->alive && head->available)
                anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_Roar, head->field_28, false, 0);
            else if (mode == 1 && !head->alive)
                anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_DeadHeadRoar, head->field_28, false, 0);
        }
        return;
    }
    case kDragonMsg_Idle: {
        components::AnimComponent* anim = AnimOfDragon(this);
        anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_Idle, 0, true, 0);
        for (DragonBodyPart* head : heads) {
            if (head->alive && head->available)
                anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_Idle, head->field_28, true, 0);
        }
        return;
    }
    case kDragonMsg_EnemyDied: {
        if (!currentPhase || mode == 0 || !msg.sender)
            return;
        const int chance = std::clamp(int((mode == 1 ? g_dragonBossPhase1HealthPercent : g_dragonBossPhase2HealthPercent).Get()), 0, 100);
        if (chance < ape::RandomInt(ape::g_gameRandom, 0, 99))
            return;
        entity::EntityDef* healthDef = CacheWindResourceB();
        if (!healthDef)
            return;
        entity::EntityPlacement placement("", healthDef, nullptr, msg.sender->transform, ape::world::kWorldUnitScale,
                                          true, false, 0);
        healthDef->Spawn(&placement);
        return;
    }
    case kDragonMsg_RumbleSound: {
        if (FindSoundVoice(kSound_Rumble) != 0)
            return;
        audio::SoundName* sound = audio::CreateSoundName(kSound_Rumble, kSoundBank_Rumble);
        PlaySound(sound, kSoundKind_Rumble, 0, false, true, 0, 0);
        audio::SoundNameRelease(sound);
        return;
    }
    case kDragonMsg_WindOff:
        if (wind)
            wind->SetEnabled(false);
        return;
    case kDragonMsg_WindOn: {
        if (!wind)
            return;
        wind->SetEnabled(true);
        KillSpawnedEnemies();
        entity::Entity* player = PlayerCharacterOrNull();
        if (!wind->HasSourceFor(player))
            objects::WindFieldAddEntity(wind, player);
        return;
    }
    case kDragonMsg_HeadLostLine: {
        int alive = 0;
        for (DragonBodyPart* head : heads)
            alive += head->alive ? 1 : 0;
        const uint32_t base = mode == 1 ? kHeadLostLineMode1 : kHeadLostLineMode2;
        StartObjectScript(base + uint32_t(alive) - 2u, nullptr, 0, true);
        return;
    }
    case kDragonMsg_CoupDeGrace:
        PlayCoupDeGrace();
        return;
    case kDragonMsg_StopRumble:
        if (const uint32_t voice = FindSoundVoice(kSound_DragonRumble))
            audio::StopVoice(voice, true);
        return;
    default:
        return;
    }
}

// The coup de grace (part of 0x00301C48): the finished head's models lose
// their damage stages, the head recovers, and the sequence is queued with
// its variables.
void DragonBoss::PlayCoupDeGrace()
{
    StopSequenceByName(field_448);
    field_448 = kCoupDeGraceSequence;
    // Bits 24-27 (death stage), the damage stage and kState_Defeated.
    constexpr uint32_t kRevive = 0x0F000000u | entity::ScriptedEntity::kState_StageMask |
                                 entity::ScriptedEntity::kState_Defeated;
    for (int i = 0; i < kHeadCount; ++i) {
        if (headModelA[i] && mode == 1)
            static_cast<entity::ScriptedEntity*>(headModelA[i])->stateFlags &= ~kRevive;
        if (headModelB[i])
            static_cast<entity::ScriptedEntity*>(headModelB[i])->stateFlags &= ~kRevive;
    }
    DragonBodyPart* part = field_390;
    part->field_3C = 1;
    part->field_40 = 1;
    part->alive = true;
    part->available = true;
    part->busy = false;
    part->SetState(kPartState_Recovered);

    std::vector<TextField> bindings;
    bindings.reserve(0x20);
    AddEntityBinding(bindings, kVar_Player, reinterpret_cast<WorldObject*>(PlayerCharacterOrNull()));
    const int head = HeadIndex(part);
    if (head >= 0) {
        const int phase = mode == 1 ? 1 : 2;
        AddUIntBinding(bindings, kVar_HeadTarget, uint32_t(head) + (mode == 1 ? kHeadTargetMode1 : kHeadTargetMode2));
        AddUIntBinding(bindings, kVar_FailCamera,
                       ape::HashNameNoCase(ape::TempFormat("Camera_CoupDeGrace_Phase%i_Pos%i_Fail_Shot1", phase, head + 1)));
        AddUIntBinding(bindings, kVar_C6191199, 0x57770D87u);
        AddUIntBinding(bindings, kVar_HeadName, uint32_t(head) - kHeadNameBase);
    }
    g_game->QueueCutscene(field_448, 0, false, bindings.data(), bindings.size(), 0, nullptr, false, false, false);
    field_210 = 3;
}

// @func 0x002F7BC4 DragonBossDef::Spawn
entity::Entity* DragonBossDef::Spawn(entity::EntityPlacement* placement)
{
    objects::ActorInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x80000u;   // type bit 19
    placement->FillInstanceDesc(desc);
    auto* dragon = new DragonBoss(desc);
    dragon->OnSpawn();
    return dragon;
}

// ===========================================================================
// Dragon entity (the parts of it that are ported)

// @func 0x002FE63C DragonBoss::~DragonBoss
// @func 0x002FE8E8 DragonBoss::~DragonBoss (deleting)
// @func 0x002FE9F0 DragonBoss::~DragonBoss (thunk, +0x17C)
// @func 0x002FE97C DragonBoss::~DragonBoss (deleting thunk, +0x17C)
// @func 0x002FE9C8 DragonBoss::~DragonBoss (thunk, +0x180)
// @func 0x002FE930 DragonBoss::~DragonBoss (deleting thunk, +0x180)
DragonBoss::~DragonBoss()
{
    for (int i = kHeadCount - 1; i >= 0; --i) {
        delete headParts[i].script;
        headParts[i].script = nullptr;
    }
    delete laser.script;
    laser.script = nullptr;
    delete root.script;
    root.script = nullptr;
}

// @func 0x002FFD68 DragonBoss::UpdateHomingSource
void DragonBoss::UpdateHomingSource()
{
    constexpr float kProbeLift = 2.0f;
    constexpr float kProbeDepth = 20.0f;
    constexpr uint32_t kGroundFilter = 0x0D;   // collision layer 13
    constexpr float kEpsilon = 1e-5f;

    entity::Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;
    if (!player || !player->HasTypeBit(3)) {
        homingSource = {0.0f, 0.0f, 0.0f, 0.0f};
        return;
    }
    ape::Vec3 pos = player->Position();
    if (player->GetComponent00()) {
        pos.y += kProbeLift;
        const ape::Vec3 to = {pos.x, pos.y - kProbeDepth, pos.z, 0.0f};
        physics::RayHit hit;
        if (physics::CastRayClosest(pos, to, kGroundFilter, hit))
            pos.y -= hit.fraction * kProbeDepth;
    }
    const bool unset = homingSource.x == 0.0f && homingSource.y == 0.0f && homingSource.z == 0.0f;
    if (!unset)
        pos.y = homingSource.y;
    if (std::fabs(pos.x - homingSource.x) < kEpsilon && std::fabs(pos.y - homingSource.y) < kEpsilon &&
        std::fabs(pos.z - homingSource.z) < kEpsilon)
        return;
    homingSource = {pos.x, pos.y, pos.z, 0.0f};
}

namespace {
// Stages of the fight (DragonBoss::field_210).
enum DragonStage : int32_t {
    kStage_Idle = 1,
    kStage_FinishCutscene = 2,   // the coup de grace cut-scene plays
    kStage_FinishFailed = 3,     // the player missed: back to the fight
    kStage_HeadDown = 4,         // the finished head goes down
    kStage_RootReact = 5,        // the root reacts, then the fight resumes
    kStage_PauseToMode1 = 6,
    kStage_PauseDefeated = 7,
    kStage_Mode2Intro = 8,
    kStage_FightA = 9,
    kStage_Fight = 10,
    kStage_Defeated = 11,
};

constexpr uint32_t kClip_FinishIdle = ape::NameHash("Dragon_Idle");
constexpr uint32_t kPartState_QteStun = ape::NameHash("QteStun");
constexpr uint32_t kPartState_Back = ape::NameHash("Idle");  // also given to the head models when a mode starts
constexpr uint32_t kPartState_DownMode1 = 0x1D69E19Bu;
constexpr uint32_t kPartState_DownMode2 = 0x1D69E19Cu;
constexpr uint32_t kRootState_HeadLost = 0x5AB22C79u;
constexpr uint32_t kModelState_Released = 0x2D15D466u;
constexpr uint32_t kModelState_B1BC9747 = ape::NameHash("DamageFinal");  // NOTE: name unknown; such a model is kept
constexpr uint32_t kDragonState_Defeated = ape::NameHash("Phase2End");  // script state of the dragon (slot 32)
constexpr uint32_t kDragonState_Reset = ape::NameHash("Phase1End");
constexpr uint32_t kEvent_DragonDefeated = ape::NameHash("Dragon_Phase2End");
constexpr uint32_t kEvent_DragonMode1Done = ape::NameHash("Dragon_Phase1End");
constexpr uint32_t kResumeScript = 0x4CBF9462u;
constexpr uint32_t kFinisherSequence = 0xE1625EB6u;
// Cut-scene variables of the finisher (see StartCoupDeGrace).
constexpr uint32_t kVar_FinishTarget = 0x59F75E35u;          // +1, +2: the other two targets
constexpr uint32_t kFinishTargetMode1 = 0x9BD43F65u;         // + head index (+3, +6)
constexpr uint32_t kFinishTargetMode2 = 0x9BD43F84u;
constexpr uint32_t kVar_ShotCamera = 0x9D7DF6DDu;            // six variables, Shot1..Shot6
constexpr uint32_t kVar_ShotValue = 0xC6191199u;             // six variables
constexpr uint32_t kShotValueMode1 = 0xC7143B26u;
constexpr uint32_t kShotValueMode2 = 0xFBFA7667u;
constexpr uint32_t kVar_Eye = 0xE64EEEBBu;
constexpr uint32_t kPhysMode_Ground = 1;                     // physics component movement mode

// The dragon's own and each available living head's idle loop (except `skip`).
void PlayFinishIdle(DragonBoss& dragon, float blend, const DragonBodyPart* skip)
{
    AnimOfDragon(&dragon)->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_FinishIdle, 0, true, -1);
    for (DragonBodyPart* head : dragon.heads) {
        if (head->alive && head->available && head != skip)
            AnimOfDragon(&dragon)->PlayAnim(1.0f, blend, 0.0f, 0.0f, kClip_FinishIdle, head->field_28, true, -1);
    }
}

// While a finish plays, the head actors keep their flame flag and the head
// scripts run on.
void StepHeadsDuringFinish(DragonBoss& dragon, float dt)
{
    for (entity::ActorEntity* head : dragon.headEntities)
        DragonHeadSetFlag30(head, true);
    for (DragonBodyPart* head : dragon.heads) {
        if (head->script && !head->script->IsFinished(true))
            head->script->Update(dt);
    }
}

// The game camera and the player are switched back on after a cut-scene
// (their slot 44).
void ReleaseFinishControl()
{
    if (entity::Entity* camera = components::GameCameraEntity())
        camera->SetActive(false);
    if (entity::Entity* player = PlayerCharacterOrNull())
        player->SetActive(false);
}

bool CutscenePending(const DragonBoss& dragon)
{
    return g_game->cutsceneQueue.Count() != 0 || g_game->IsSequenceQueued(dragon.field_448);
}

void PostDragonEvent(DragonBoss& dragon, uint32_t eventName)
{
    GameEvent event;
    InitEvent1C(event, eventName, 0, dragon.nameHash);
    g_game->RecordEvent(0, event);
}

// Clears the fight state that follows the mode (+0x1B4 .. +0x20F).
void ClearFightState(DragonBoss& dragon)
{
    const int32_t mode = dragon.mode;
    const uint32_t sequence = dragon.field_448;
    ClearPhaseState(dragon);
    dragon.mode = mode;
    dragon.field_448 = sequence;
    dragon.finishingHead = nullptr;
}
} // namespace

// @func 0x002FF9B8 DragonBoss::TryStartCoupDeGrace
bool DragonBoss::TryStartCoupDeGrace()
{
    entity::Entity* player = PlayerCharacterOrNull();
    const ape::Vec3 playerPos = player ? player->Position() : ape::Vec3{};

    DragonBodyPart* chosen = nullptr;
    bool inReach = false;
    const float radius = g_dragonBossFinishMoveRadius.Get();
    for (int i = 0; i < kHeadCount; ++i) {
        if (!heads[i]->field_47 || field_430.Count() <= uint32_t(i))
            continue;
        const ape::Vec3 point = static_cast<ape::world::ApeObj*>(field_430[i])->GetWorld().translation;
        const float dx = point.x - playerPos.x, dy = point.y - playerPos.y, dz = point.z - playerPos.z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) <= radius) {
            chosen = heads[i];
            inReach = true;
            field_444 = true;
        }
    }
    if (!inReach)
        field_444 = false;

    // Only from the ground, and only in normal play (game state 1, sub-state 2).
    auto* physics = player ? player->GetComponent00() : nullptr;
    if (physics && PhysicsCompMovementMode(physics) != int(kPhysMode_Ground))
        field_444 = false;
    if (field_444 && (g_game->GetState(0) != 1 || g_game->GetState(1) != 2))
        field_444 = false;
    if (!field_444)
        return false;

    // NOTE: the console also calls slot 3 of the player's controller
    // (Character +0x17C) here and drops the result.
    field_444 = false;
    StartCoupDeGrace(chosen);
    return true;
}

// @func 0x002FF1E8 DragonBoss::StartCoupDeGrace
void DragonBoss::StartCoupDeGrace(DragonBodyPart* head)
{
    for (void* entry : field_408) {
        auto* spawner = static_cast<Spawner*>(entry);
        spawner->DespawnAll(true);
        spawner->Deactivate(false);
    }
    // The player's aim is dropped and its cool-down restarted.
    if (entity::Entity* player = PlayerCharacterOrNull()) {
        if (auto* shooting = static_cast<components::ShootingComponent*>(entity::EntityComponent25(player))) {
            shooting->cooldownTimer = 0.0f;
            shooting->cooldownRunning = true;
            shooting->Update(0.0f);
        }
    }
    if (currentPhase)
        currentPhase->Reset(false);

    std::vector<DragonBodyPart*> others;
    for (DragonBodyPart* part : heads)
        if (part->alive && part != head)
            others.push_back(part);
    PlayFinishIdle(*this, 0.0f, head);
    ResetEncounter();

    // The other heads come back: a head that was burning or still had hit
    // points is revived with one.
    for (DragonBodyPart* part : others) {
        if (part->field_47 || part->field_3C == 0) {
            part->field_3C = 1;
            part->field_40 = 1;
            part->alive = true;
            part->available = true;
            part->busy = false;
        }
    }
    for (DragonBodyPart* part : heads) {
        part->field_47 = false;
        part->busy = false;
        if (part != head)
            part->available = true;
    }

    field_390 = head;
    head->SetStateAndStep(kPartState_QteStun);
    field_448 = kFinisherSequence;

    std::vector<TextField> bindings;
    bindings.reserve(0x20);
    AddEntityBinding(bindings, kVar_Player, reinterpret_cast<WorldObject*>(PlayerCharacterOrNull()));
    const int index = HeadIndex(head);
    if (index >= 0) {
        const bool mode1 = mode == 1;
        const uint32_t target = uint32_t(index) + (mode1 ? kFinishTargetMode1 : kFinishTargetMode2);
        AddUIntBinding(bindings, kVar_FinishTarget, target);
        AddUIntBinding(bindings, kVar_FinishTarget + 1, target + 3);
        AddUIntBinding(bindings, kVar_FinishTarget + 2, target + 6);
        // Six shots: "..._Shot1" hashes one below "..._Shot2" and so on.
        const uint32_t shot = ape::HashNameNoCase(
            ape::TempFormat("Camera_CoupDeGrace_Phase%i_Pos%i_Shot1", mode1 ? 1 : 2, index + 1));
        const uint32_t value = mode1 ? kShotValueMode1 : kShotValueMode2;
        for (uint32_t k = 0; k < 6; ++k) {
            AddUIntBinding(bindings, kVar_ShotCamera + k, shot + k);
            AddUIntBinding(bindings, kVar_ShotValue + k, value + k);
        }
        static const char kEyeLetter[kHeadCount] = {'A', 'B', 'C'};
        AddUIntBinding(bindings, kVar_Eye,
                       ape::HashNameNoCase(ape::TempFormat("DragonEye%c_%c", kEyeLetter[index], mode1 ? 'L' : 'R')));
    }
    g_game->QueueCutscene(field_448, 0, false, bindings.data(), bindings.size(), 0, nullptr, false, false, false);

    head->available = false;
    head->field_3C = 0;
    head->alive = false;
    ClearFightState(*this);
    finishingHead = head;
    resumeStage = field_210;
    field_210 = kStage_FinishCutscene;
}

// @func 0x00300078 DragonBoss::Update
// After the actor update (only for the level's dragon): the mode-start hold
// counts down (then the head models get state 0x2237D4), the mode 2 head
// models are released after their delay, the player is put into the wind
// field when it is on and has a body, the wind and the homing source follow,
// and the fight's stage runs.
bool DragonBoss::Update(float dt)
{
    if (!ActorEntity::Update(dt))
        return false;
    if (nameHash != kDragonEntityName)
        return false;

    if (field_200 && --field_200 == 0) {
        for (int i = 0; i < kHeadCount; ++i) {
            if (headModelA[i])
                static_cast<entity::Entity*>(headModelA[i])->SetTimeScale(kPartState_Back, true);
            if (headModelB[i])
                static_cast<entity::Entity*>(headModelB[i])->SetTimeScale(kPartState_Back, true);
        }
    }
    if (field_1F8) {
        field_1F4 -= dt;
        if (field_1F4 <= 0.0f) {
            field_1F8 = false;
            field_1F4 = 0.0f;
            for (void*& model : headModelA) {
                if (!model)
                    continue;
                auto* entity = static_cast<entity::Entity*>(model);
                const uint32_t state = entity->GetScriptStateHash();
                if (state == kModelState_B1BC9747 || state == kModelState_Released)
                    continue;
                entity->SetTimeScale(kModelState_Released, true);
                model = nullptr;
            }
        }
    }

    entity::Entity* player = PlayerCharacterOrNull();
    if (!player || !player->GetComponent00())
        return true;
    if (wind) {
        if (wind->enabled && !wind->HasSourceFor(player)) {
            auto* physics = static_cast<components::PhysicsComponent*>(player->GetComponent00());
            void* body = physics && physics->IsBodyEnabled() ? player->GetRigidBody() : nullptr;
            if (body && entity::RigidBodyInWorld(body))
                objects::WindFieldAddEntity(wind, player);
        }
        wind->Update(dt);
    }
    UpdateHomingSource();

    const float blend = g_dragonBossDefaultAnimBlend.Get();
    switch (field_210) {
    case kStage_FinishCutscene:
        StepHeadsDuringFinish(*this, dt);
        if (CutscenePending(*this))
            return true;
        ReleaseFinishControl();
        PlayFinishIdle(*this, blend, field_390);
        field_390->SetState(mode == 1 ? kPartState_DownMode1 : kPartState_DownMode2);
        field_210 = kStage_HeadDown;
        return true;

    case kStage_FinishFailed:
        StepHeadsDuringFinish(*this, dt);
        if (CutscenePending(*this))
            return true;
        PlayFinishIdle(*this, blend, nullptr);
        ReleaseFinishControl();
        field_390->SetStateAndStep(kPartState_Back);
        field_390 = nullptr;
        field_210 = resumeStage;
        return true;

    case kStage_HeadDown: {
        StepHeadsDuringFinish(*this, dt);
        if (field_390 && !field_390->script->IsFinished(true))
            return true;
        if (CutscenePending(*this))
            return true;
        field_390 = nullptr;
        int alive = 0;
        for (DragonBodyPart* head : heads)
            alive += head->alive ? 1 : 0;
        if (alive > 0) {
            SetHealthFromHeads(*this, mode == 1 ? 3 : 0);
            root.SetState(kRootState_HeadLost);
            field_210 = kStage_RootReact;
        } else if (mode == 1) {
            field_1B8 = 2.0f;
            field_210 = kStage_PauseDefeated;
        } else if (mode == 2) {
            UnregisterListener(this, true);
            hud::SetContext(nullptr, 0);
            hud::UpdateMeterA();
            ResetEncounter();
            mode = 0;
            field_210 = kStage_Defeated;
            SetTimeScale(kDragonState_Defeated, true);
            PostDragonEvent(*this, kEvent_DragonDefeated);
        }
        return true;
    }

    case kStage_RootReact:
        if (root.script && !root.script->IsFinished(true))
            root.script->Update(dt);
        if (!root.script || root.script->IsFinished(false))
            field_210 = resumeStage;
        return true;

    case kStage_PauseToMode1:
        field_1B8 -= dt;
        if (field_1B8 <= 0.0f) {
            ClearFightState(*this);
            mode = 1;
            field_210 = kStage_FightA;
        }
        return true;

    case kStage_PauseDefeated:
        field_1B8 -= dt;
        if (field_1B8 <= 0.0f) {
            ResetEncounter();
            mode = 0;
            field_210 = kStage_Idle;
            SetTimeScale(kDragonState_Reset, true);
            PostDragonEvent(*this, kEvent_DragonMode1Done);
        }
        return true;

    case kStage_Mode2Intro: {
        auto* anim = AnimOfDragon(this);
        if (!anim || anim->IsDone(0, false)) {
            PlayClip(blend, kClip_FinishIdle, true);
            field_210 = kStage_Fight;
        }
        return true;
    }

    case kStage_FightA:
    case kStage_Fight:
        if (field_460 & 0xFF00000000000000ull) {
            // NOTE: the console tests the first (big-endian) byte only.
            StartObjectScript(kResumeScript, nullptr, 0, true);
            field_460 = 0;
        }
        if (TryStartCoupDeGrace())
            return true;
        UpdatePhase(dt);
        return true;

    case kStage_Defeated:
        return false;

    default:
        return true;
    }
}

// @func 0x003011B8 DragonBoss::PostUpdate
bool DragonBoss::PostUpdate(float dt)
{
    return ActorEntity::PostUpdate(dt);
}

namespace {
// Offset from a head's marker object to where its target entity is shown
// (0x0106AC80). NOTE: its writer is not identified; zero until then.
ape::Vec3 s_headTargetOffset{0.0f, 0.0f, 0.0f, 0.0f};
constexpr uint32_t kState_Reset = 0x0001314F;
constexpr uint32_t kState_HeadDown = 0x9F60B8DA;
constexpr uint32_t kProjectileDefAlt = 0x1AA5830E;
} // namespace

// @func 0x002F9AC0 DragonBoss::SetHeadTargetActive
void DragonBoss::SetHeadTargetActive(bool active, DragonBodyPart* part)
{
    for (int i = 0; i < kHeadCount; ++i) {
        if (heads[i] != part)
            continue;
        entity::Entity* target = headTargets[i];
        if (!target)
            continue;   // PC: the target's definition is missing
        target->SetVisible(active, true, true, true);
        if (!active) {
            DragonHeadTargetSet(target, false, nullptr);
            continue;
        }
        ape::Vec3 position{0.0f, 0.0f, 0.0f, 0.0f};
        if (auto* marker = static_cast<ape::world::ApeObj*>(field_430[i])) {
            const ape::Vec3& at = marker->GetWorld().translation;
            position = {at.x + s_headTargetOffset.x, at.y + s_headTargetOffset.y, at.z + s_headTargetOffset.z, 0.0f};
        }
        ape::Matrix34 placement;
        ape::Matrix34FromTranslation(placement, position);
        DragonHeadTargetSet(target, true, &placement);
    }
}

// @func 0x002FEA20 DragonBoss::ResetEncounter
void DragonBoss::ResetEncounter()
{
    for (void* entry : spawners) {
        auto* spawner = static_cast<Spawner*>(entry);
        spawner->DespawnAll(false);
        spawner->Deactivate(false);
    }
    for (void* object : objectsB)
        static_cast<ape::world::ApeObj*>(object)->SetVisible(false, true);
    for (void* object : objectsA)
        static_cast<ape::world::ApeObj*>(object)->SetVisible(false, true);
    for (void* trigger : bodies)
        entity::TriggerSetEnabled(static_cast<entity::Entity*>(trigger), false);

    for (int i = 0; i < kHeadCount; ++i) {
        SetHeadTargetActive(false, heads[i]);
        heads[i]->SetStateAndStep(kState_HeadDown);
        heads[i]->SetStateAndStep(kState_Idle);
    }
    // The laser and the root are wound forward a whole second.
    for (DragonBodyPart* part : {&laser, &root}) {
        part->SetState(kState_Reset);
        StepScript(part->script, 1.0f);
    }
}

// @func 0x002FEFB4 DragonBoss::UpdatePhase
void DragonBoss::UpdatePhase(float dt)
{
    if (field_200)
        return;
    if (!currentPhase) {
        int aliveHeads = 0;
        for (DragonBodyPart* head : heads)
            if (head->alive)
                ++aliveHeads;
        auto* dragonDef = static_cast<DragonBossDef*>(def);
        for (DragonPhase* phase : dragonDef->phases) {
            if (phase->mode != mode || phase->headCount != aliveHeads)
                continue;
            currentPhase = phase;
            phase->dragon = this;
            phase->collectionIndex = 0;
            phase->current = nullptr;
            phase->advance = false;
            break;
        }
        if (currentPhase) {
            char name[64];
            std::snprintf(name, sizeof(name), "ProjectilePhase%i_NumHeads%i", mode == 1 ? 1 : 2, aliveHeads);
            entity::EntityDef* found = entity::FindEntityDef(ape::HashNameNoCase(name));
            if (found && found->IsClass(entity::kDefClass_Physical))
                projectileDef = found;
            found = entity::FindEntityDef(kProjectileDefAlt);
            if (found && found->IsClass(entity::kDefClass_Physical))
                projectileDefAlt = found;
        }
    }
    if (currentPhase) {
        currentPhase->Update(dt);
        field_1F0 = false;
    }
}

// @func 0x002FEEA0 DragonBoss::Release
bool DragonBoss::Release(bool kill)
{
    if (kill) {
        ResetEncounter();
        for (DragonPhase* phase : static_cast<DragonBossDef*>(def)->phases)
            phase->Reset(true);
        hud::SetContext(this, 0);
        hud::UpdateMeterA();
        UnregisterListener(this, true);
        delete wind;
        wind = nullptr;
    }
    return ActorEntity::Release(kill);
}

// @func 0x00302CCC DragonBoss::OnHitCategory0
void DragonBoss::OnHitCategory0(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00302CD4 DragonBoss::OnHitCategory1
void DragonBoss::OnHitCategory1(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00302CD8 DragonBoss::OnHitCategory2
void DragonBoss::OnHitCategory2(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00302CDC DragonBoss::OnHitCategory3
void DragonBoss::OnHitCategory3(entity::EntityHitRecord& hit) { (void)hit; }
// @func 0x00302CD0 DragonBoss::OnHitCategory4
void DragonBoss::OnHitCategory4(entity::EntityHitRecord& hit) { (void)hit; }

// @func 0x00302CF0 DragonBoss::NotifyHeadEvent
bool DragonBoss::NotifyHeadEvent(entity::ActorEntity* head, entity::EntityHitRecord& hit)
{
    (void)hit;
    if (!head)
        return false;
    uint32_t index = 0x0FFFFFFFu;
    for (uint32_t i = 0; i < kHeadCount; ++i) {
        if (head->nameHash == kHeadEntityNames[i]) {
            index = i;
            break;
        }
    }
    PostToListeners(head, ape::NameHash("EntityBossDragon"), 0x8024237Bu, index);
    return true;
}

// @func 0x00302CC4 DragonBoss::Interface17CSlot5
// @func 0x00302CC8 DragonBoss::Interface17CSlot5 (thunk, +0x17C)
void DragonBoss::Interface17CSlot5(const void* event) { (void)event; }

// @func 0x002F9424 DragonBodyPart::SetState
void DragonBodyPart::SetState(uint32_t state)
{
    if (script)
        script->SetState(state);
    if (!dragon)
        return;
    const int head = dragon->HeadIndex(this);
    if (head < 0)
        return;
    if (dragon->mode == 1 && dragon->headModelA[head])
        DragonModelSetState(dragon->headModelA[head], state);
    if (dragon->headModelB[head])
        DragonModelSetState(dragon->headModelB[head], state);
}

// @func 0x002F9540 DragonBodyPart::SetStateAndStep
void DragonBodyPart::SetStateAndStep(uint32_t state)
{
    SetState(state);
    StepScript(script, 0.1f);
}

// ===========================================================================
// Actions

// @func 0x002F969C DragonAction::~DragonAction
// @func 0x002F96AC DragonAction::~DragonAction (deleting)
DragonAction::~DragonAction() = default;

// @func 0x002F96F0 DragonAction::Start
void DragonAction::Start()
{
    if (part)
        SetFloatVar(part->script, kVar_Speed, speed);
}

// @func 0x002F978C DragonAction::Stop
void DragonAction::Stop(bool reset)
{
    if (!part)
        return;
    part->busy = false;
    if (reset)
        part->SetState(kState_Idle);
}

// @func 0x002F98D0 DragonAction::Update
void DragonAction::Update(float dt)
{
    if (part)
        StepScript(part->script, dt * speed);
}

// @func 0x002F9940 DragonAction::IsDone
bool DragonAction::IsDone()
{
    if (!part || !part->script)
        return true;
    return part->script->IsFinished(false);
}

// @func 0x002FCA64 DragonStateAction::Start
void DragonStateAction::Start()
{
    DragonAction::Start();
    if (state != 0 && part)
        part->SetState(state);
}

// @func 0x002FCC14 DragonStateAction::Update
void DragonStateAction::Update(float dt)
{
    if (part)
        StepScript(part->script, dt * speed);
}

// @func 0x002F99A0 DragonFlameAction::~DragonFlameAction
// @func 0x002F9A20 DragonFlameAction::~DragonFlameAction (deleting)
DragonFlameAction::~DragonFlameAction()
{
    delete effect;
    effect = nullptr;
}

// @func 0x002F9CA0 DragonFlameAction::Start
// The head's target goes away and its flag 30 follows the attack: the
// wind-up (kind 8) plays state "Flame_Start" (phase 1), the flame (9) marks
// the part busy and plays "Flame_Loop" (phase 2), the end (10) frees the part
// and plays "Stun_End" when the flame had really burnt (field_47, which it
// clears), else 0x5762718F (phase 8). The countdown restarts at field_1C.
void DragonFlameAction::Start()
{
    constexpr uint32_t kStateFlameStart = ape::NameHash("Flame_Start");
    constexpr uint32_t kStateFlame = ape::NameHash("Flame_Loop");
    constexpr uint32_t kStateStunEnd = ape::NameHash("Stun_End");
    constexpr uint32_t kStateEnd = ape::NameHash("Flame_End");

    DragonAction::Start();
    field_24 = field_1C;
    auto setTargetFlag = [this](bool on) {
        for (int i = 0; i < DragonBoss::kHeadCount; ++i)
            if (dragon->heads[i] == part)
                DragonHeadSetFlag30(dragon->headEntities[i], on);
    };
    switch (kind) {
    case 8:   // wind-up
        dragon->SetHeadTargetActive(false, part);
        setTargetFlag(true);
        part->SetState(kStateFlameStart);
        phase = 1;
        break;
    case 9:   // flame
        dragon->SetHeadTargetActive(false, part);
        setTargetFlag(false);
        part->busy = true;
        part->SetState(kStateFlame);
        phase = 2;
        break;
    case 10:  // end
        part->busy = false;
        dragon->SetHeadTargetActive(false, part);
        setTargetFlag(true);
        if (part->field_47) {
            part->SetState(kStateStunEnd);
            phase = 8;
            part->field_47 = false;
        } else {
            part->SetState(kStateEnd);
            phase = 8;
        }
        break;
    default:
        break;
    }
    field_28 = part->field_3C;
}

namespace {
// Points a trigger variable of `script` at `trigger` (null: none).
void SetScriptTriggerVar(ape::ApeAnimScriptInstance* script, uint32_t name, entity::Entity* trigger)
{
    ape::ApeAnimScriptVar* var = script ? script->FindVar(name) : nullptr;
    if (var && var->GetType() == static_cast<ape::AnimScriptVarType>(levels::kVarType_Trigger))
        static_cast<levels::ScriptTriggerVar*>(var)->SetValue(reinterpret_cast<WorldObject*>(trigger));
}
} // namespace

// @func 0x002FA680 DragonFlameAction::Update
// Steps the part's script and the flame effect, then runs the attack:
//   1 wind-up: once the clip ends, binds the part's group of six dragon
//     objects and bodies to its script, done;
//   2 flame: burns for field_24 seconds, restarting the effect whenever the
//     part's field_3C changes; when field_3C drops to 0 the flame is
//     interrupted (phase 6), when the time is up or the dragon stops the
//     fireballs the part plays the end state (phase 3);
//   3 end: done when the clip ends;
//   4/5 a second flame clip, interrupted like phase 2 when the part dies;
//   6 hurt: when the clip ends the part recovers and the countdown starts;
//   7 recovery: after field_20 seconds the part is restored, done (8).
void DragonFlameAction::Update(float dt)
{
    constexpr uint32_t kStateStunStart = ape::NameHash("Stun_Start");
    constexpr uint32_t kStateStunLoop = ape::NameHash("Stun_Loop");
    constexpr uint32_t kStateFlameEnd = 0xE0E8884Cu;
    constexpr uint32_t kStateFlameLoop = 0x1FAFDA65u;
    constexpr uint32_t kStateEnd = ape::NameHash("Flame_End");
    constexpr uint32_t kHelpLine = 0xCC1574B5u;
    constexpr uint32_t kGroupA = ape::NameHash("HeadA");
    constexpr uint32_t kGroupB = ape::NameHash("HeadC");
    constexpr uint32_t kVar_Object0 = 0x575B1FCDu;
    constexpr uint32_t kVar_Body0 = 0x7D33120Au;
    constexpr uint32_t kGroupSize = 6;

    if (part)
        StepScript(part->script, dt * speed);
    if (effect) {
        effect->Update(dt);
        if (effect->IsFinished(false)) {
            delete effect;
            effect = nullptr;
        }
    }

    auto clipRunning = [this]() { return part->script && !part->script->IsFinished(false); };
    auto setTargetFlag = [this](bool on) {
        for (int i = 0; i < DragonBoss::kHeadCount; ++i)
            if (dragon->heads[i] == part)
                DragonHeadSetFlag30(dragon->headEntities[i], on);
    };
    // An interrupted head: it can be targeted again and plays its hurt
    // state; the first time the contextual help line is started.
    auto interrupt = [&]() {
        dragon->SetHeadTargetActive(true, part);
        part->SetState(kStateStunStart);
        if (dragon->HeadIndex(part) >= 0 && g_dragonBossContextualHelpEnabled.Get() && dragon->field_218) {
            StartObjectScript(kHelpLine, nullptr, 0, true);
            dragon->field_218 = false;
        }
        phase = 6;
    };

    switch (phase) {
    case 1: { // wind-up
        if (clipRunning())
            return;
        const uint32_t first = part->nameHash == kGroupA ? kGroupSize
                             : part->nameHash == kGroupB ? 2 * kGroupSize : 0;
        for (uint32_t k = 0; k < kGroupSize; ++k) {
            const uint32_t i = first + k;
            auto* object = static_cast<ape::world::ApeObj*>(i < dragon->objectsB.Count() ? dragon->objectsB[i] : nullptr);
            DragonSetScriptObject(part->script, kVar_Object0 + k, object);
            SetScriptTriggerVar(part->script, kVar_Body0 + k,
                                i < dragon->bodies.Count() ? static_cast<entity::Entity*>(dragon->bodies[i]) : nullptr);
        }
        phase = 8;
        return;
    }
    case 2:   // flame
        field_24 -= dt;
        if (field_24 > 0.0f && !dragon->field_1F0) {
            if (part->field_3C != field_28) {
                field_28 = part->field_3C;
                StartEffect();
            }
            if (part->field_3C != 0 || field_14)
                return;
            delete effect;
            effect = nullptr;
            field_14 = true;
            part->busy = false;
            setTargetFlag(true);
            interrupt();
            return;
        }
        field_24 = 0.0f;
        delete effect;
        effect = nullptr;
        part->busy = false;
        setTargetFlag(true);
        part->SetState(kStateFlameEnd);
        phase = 3;
        return;
    case 3:   // end
        if (clipRunning())
            return;
        phase = 8;
        return;
    case 4:
        if (clipRunning())
            return;
        part->busy = true;
        part->SetState(kStateFlameLoop);
        phase = 5;
        return;
    case 5:
        if (!clipRunning()) {
            part->busy = false;
            part->SetState(kStateEnd);
            phase = 8;
            return;
        }
        if (part->alive || field_14)
            return;
        field_14 = true;
        part->busy = false;
        interrupt();
        return;
    case 6:   // hurt
        if (clipRunning())
            return;
        dragon->SetHeadTargetActive(true, part);
        part->SetState(kStateStunLoop);
        part->field_47 = true;
        phase = 7;
        field_24 = field_20;
        return;
    case 7:   // recovery
        field_24 -= dt;
        if (field_24 > 0.0f) {
            dragon->SetHeadTargetActive(true, part);
            return;
        }
        part->field_3C = 1;
        part->field_40 = 1;
        part->alive = true;
        part->busy = false;
        part->available = false;
        part->field_47 = false;
        dragon->SetHeadTargetActive(false, part);
        phase = 8;
        return;
    default:
        return;
    }
}

// @func 0x002FB460 DragonFlameAction::IsDone
bool DragonFlameAction::IsDone()
{
    // Only the last phase (the flame went out) can finish the action.
    if (phase != 8)
        return false;
    return DragonAction::IsDone();
}

// @func 0x002FA37C DragonFlameAction::Release
void DragonFlameAction::Release()
{
    Stop(false);
    delete effect;
    effect = nullptr;
}

// @func 0x002FA3F0 DragonFlameAction::StartEffect
void DragonFlameAction::StartEffect()
{
    delete effect;
    effect = nullptr;
    ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(0x1C7F7772, 0, true);
    if (!script)
        return;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    DragonSetScriptObject(instance, 0x0027469E, dragon ? dragon->object : nullptr);
    SetIntVar(instance, ape::NameHash("Layer"), int32_t(part ? part->field_28 : 0));
    SetIntVar(instance, ape::NameHash("Part"), int32_t(part ? part->field_24 : 0));
    SetFloatVar(instance, kVar_Speed, 1.0f);
    instance->SetStateAndUpdate(0x00011773);
    effect = instance;
}

DragonHomingAction::DragonHomingAction(DragonBoss* dragonIn, DragonBodyPart* partIn, uint32_t targetIn)
    : DragonAction(dragonIn, partIn), target(targetIn), projectiles(8)
{
}

// @func 0x002FB4E0 DragonHomingAction::~DragonHomingAction
// @func 0x002FB5B4 DragonHomingAction::~DragonHomingAction (deleting)
DragonHomingAction::~DragonHomingAction()
{
    // NOTE: the console releases each projectile through its slot 10.
    projectiles.Clear();
}

// @func 0x002FB6A8 DragonHomingAction::Start
void DragonHomingAction::Start()
{
    if (part)
        part->SetState(target);
    phase = kPhase_Firing;
}

// @func 0x002FB7DC DragonHomingAction::Update
// The held fireballs wait in front of the dragon (along the hold direction,
// raised by the homing depth offset tuning) and burn up while the dragon
// asks for it. Once all of them are gone and the part's animation is over,
// the action is done.
void DragonHomingAction::Update(float dt)
{
    DragonAction::Update(dt);

    auto fireballAt = [this](size_t i) { return static_cast<entity::PhysicalEntity*>(projectiles[i]); };
    const float* depthOffset = g_dragonBossHomingDepthOffset.Get();
    for (size_t i = 0; i < projectiles.Count(); ++i) {
        entity::PhysicalEntity* fireball = fireballAt(i);
        if (!fireball || !fireball->IsAlive())
            continue;
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        frame.translation = {dragon->homingSource.x + holdDirection.x * depthOffset[2],
                             dragon->homingSource.y + holdDirection.y * depthOffset[2] + depthOffset[1],
                             dragon->homingSource.z + holdDirection.z * depthOffset[2], 0.0f};
        fireball->SetCarriedTransform(frame);
    }
    if (dragon->field_1F0) {
        for (size_t i = 0; i < projectiles.Count(); ++i) {
            entity::PhysicalEntity* fireball = fireballAt(i);
            if (fireball->IsAlive())
                fireball->Damage(fireball->maxHealth, nullptr, 0);
        }
    }

    if (phase != kPhase_Firing)
        return;
    for (size_t i = 0; i < projectiles.Count();) {
        entity::PhysicalEntity* fireball = fireballAt(i);
        if (fireball->IsAlive()) {
            ++i;
            continue;
        }
        fireball->Release(false);
        projectiles.RemoveAt(i);
    }
    if (projectiles.Count() == 0 && (!part->script || part->script->IsFinished(false)))
        phase = kPhase_Done;
}

// @func 0x002FBB44 DragonBoneTransform
void DragonBoneTransform(entity::Entity* entity, int bone, ape::Matrix34& out)
{
    ape::world::ApeSkeletonBone* skeletonBone = entity->GetBone(bone);
    if (!skeletonBone)
        return;
    const ape::Matrix34 model = *skeletonBone->model;
    ape::world::Matrix34Mul(out, model, entity->object->GetWorld());
}

// @func 0x002FCA20 DragonHomingAction::OnProjectileEvent
void DragonHomingAction::OnProjectileEvent(void* projectile, uint32_t event)
{
    if (projectile == part)
        OnProjectileResult(event == kEvent_ProjectileMissed ? 2 : 1);
}

// @func 0x002FBF00 DragonBoss::SpawnFireball
entity::Entity* DragonBoss::SpawnFireball(const ape::Matrix34& frame, uint32_t kind, entity::EntityDef* def)
{
    constexpr uint32_t kFireballA = ape::NameHash("FireballA");
    constexpr uint32_t kFireballB = ape::NameHash("FireballB");
    constexpr uint32_t kFireballC = ape::NameHash("FireballC");
    constexpr uint32_t kFireballHoming = ape::NameHash("FireballHoming");
    constexpr float kArenaHalfX = 16.0f;
    constexpr float kArenaHalfZ = 12.0f;

    entity::Entity* player = entity::PlayerEntity(0);
    if (!player || !player->HasTypeBit(3) || !player->GetComponent00())
        return nullptr;

    // Aimed along the line from the frame through homingSource, past it by
    // the depth offset and raised.
    const ape::Vec3& from = frame.translation;
    ape::Vec3 dir{homingSource.x - from.x, homingSource.y - from.y, homingSource.z - from.z, 0.0f};
    const float inv = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    dir = {dir.x * inv, dir.y * inv, dir.z * inv, 0.0f};
    const float* depth = g_dragonBossFireballDepthOffset.Get();
    const ape::Vec3 target{homingSource.x + dir.x * depth[2], homingSource.y + dir.y * depth[2] + depth[1],
                           homingSource.z + dir.z * depth[2], 0.0f};
    const bool phase1 = mode == 1;

    if (kind == kFireballA) {
        const float speed = phase1 ? g_dragonBossPhase1FireballASpeed.Get() : g_dragonBossPhase2FireballASpeed.Get();
        DragonSpawnHeldProjectile(speed, this, def, frame, target);
        return nullptr;
    }
    if (kind == kFireballB) {
        // A pair, either side along the world x axis.
        const float side = g_dragonBossFireballBTargetOffset.Get();
        const float speed = phase1 ? g_dragonBossPhase1FireballBSpeed.Get() : g_dragonBossPhase2FireballBSpeed.Get();
        DragonSpawnHeldProjectile(speed, this, def, frame, {target.x + side, target.y, target.z, 0.0f});
        DragonSpawnHeldProjectile(speed, this, def, frame, {target.x - side, target.y, target.z, 0.0f});
        return nullptr;
    }
    if (kind == kFireballC) {
        // Led ahead of the player's ground velocity (with ProjectileB
        // definitions, by their lead time), kept over the arena.
        ape::Vec3 aim = target;
        ape::Vec3 velocity = player->GetVelocity();
        velocity.y = 0.0f;
        if (projectileDef && (projectileDef->classBits & 0x10000u)) {
            const float lead = static_cast<entity::ProjectileBDef*>(projectileDef)->field_19C;
            aim = {aim.x + velocity.x * lead, aim.y + velocity.y * lead, aim.z + velocity.z * lead, 0.0f};
        }
        aim.x = std::clamp(aim.x, -kArenaHalfX, kArenaHalfX);
        aim.z = std::clamp(aim.z, -kArenaHalfZ, kArenaHalfZ);
        const float speed = phase1 ? g_dragonBossPhase1FireballCSpeed.Get() : g_dragonBossPhase2FireballCSpeed.Get();
        DragonSpawnHeldProjectile(speed, this, def, frame, aim);
        return nullptr;
    }
    if (kind == kFireballHoming) {
        const float speed = phase1 ? g_dragonBossPhase1FireballASpeed.Get() : g_dragonBossPhase2FireballASpeed.Get();
        entity::Entity* fireball = DragonSpawnHeldProjectile(speed, this, def, frame, target);
        if (!fireball)
            return nullptr;
        static_cast<entity::PhysicalEntity*>(fireball)->SetTarget(player);
        return fireball;
    }
    return nullptr;
}

// @func 0x002FC600 DragonHomingAction::OnProjectileResult
// A fireball reported back: a new homing fireball leaves the part's bone
// (moved along the bone's x axis by FireballSrcOffset) and is held. After a
// miss the new one splits off sideways (HomingUpDir, every third one not,
// every other mirrored) and flies faster (MIRVSpeedMultiplier). Either way
// its flight starts MIRVStartTime of the way in. The hold direction is
// renewed from the bone towards homingSource.
void DragonHomingAction::OnProjectileResult(int result)
{
    constexpr int kMissed = 2;
    constexpr float kZero = 1e-5f;

    ape::Matrix34 frame = ape::world::kWorldIdentity;
    DragonBoneTransform(dragon, part->field_30, frame);
    const float src = g_dragonBossFireballSrcOffset.Get();
    frame.translation = {frame.translation.x + frame.xAxis.x * src, frame.translation.y + frame.xAxis.y * src,
                         frame.translation.z + frame.xAxis.z * src, frame.translation.pad};

    entity::Entity* spawned = dragon->SpawnFireball(frame, ape::NameHash("FireballHoming"), dragon->projectileDefAlt);
    if (spawned && spawned->HasTypeBit(16)) {
        auto* fireball = static_cast<entity::ProjectileB*>(spawned);
        fireball->AddRef();
        projectiles.PushBack(fireball);
        float duration = fireball->field_2A0;
        if (result == kMissed) {
            const float* up = g_dragonBossHomingUpDir.Get();
            ape::Vec3 side{up[0], up[1], up[2], 0.0f};
            if (std::fabs(side.x) < kZero && std::fabs(side.y) < kZero && std::fabs(side.z) < kZero)
                side = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
            const float len = 1.0f / std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
            side = {side.x * len, side.y * len, side.z * len, 0.0f};
            if (splitCount == 1)
                fireball->SetField280(side);
            else if (splitCount == 2)
                fireball->SetField280({-side.x, side.y, side.z, 0.0f});
            if (++splitCount == 3)
                splitCount = 0;
            fireball->field_2A0 *= g_dragonBossMIRVSpeedMultiplier.Get();
            duration = fireball->field_2A0;
        }
        fireball->field_290 = std::clamp(g_dragonBossMIRVStartTime.Get() * duration, 0.0f, duration);
    }

    ape::Matrix34 bone = ape::world::kWorldIdentity;
    DragonBoneTransform(dragon, part->field_30, bone);
    ape::Vec3 toSource{dragon->homingSource.x - bone.translation.x, dragon->homingSource.y - bone.translation.y,
                       dragon->homingSource.z - bone.translation.z, 0.0f};
    const float inv = 1.0f / std::sqrt(toSource.x * toSource.x + toSource.y * toSource.y + toSource.z * toSource.z);
    holdDirection = {toSource.x * inv, toSource.y * inv, toSource.z * inv, 0.0f};
}

// @func 0x002FBB30 DragonHomingAction::IsDone
bool DragonHomingAction::IsDone()
{
    return phase == kPhase_Done;
}

// ===========================================================================
// Commands

DragonCommand::DragonCommand(DragonThread* owner, const char* commandName) : thread(owner)
{
    std::strncpy(name, commandName, sizeof(name) - 1);
}

// @func 0x002FD540 DragonCommand::Parse
void DragonCommand::Parse(ape::xml::XmlElement* xml)
{
    xml->GetBool(kAttr_FireOnce, &fireOnce, fireOnce);
}

// @func 0x002FD580 DragonCommand::Reset
void DragonCommand::Reset(bool rearm)
{
    if (rearm)
        fired = false;
}

// @func 0x002FD598 DragonCommand::Start
bool DragonCommand::Start(DragonBodyPart* part)
{
    (void)part;
    if (fireOnce && fired)
        return true;
    fired = true;
    return false;
}

// @func 0x002FD5C8 DragonWaitCommand::Parse
void DragonWaitCommand::Parse(ape::xml::XmlElement* xml)
{
    xml->GetBool(kAttr_FireOnce, &fireOnce, fireOnce);
    xml->GetFloat(kAttr_Time, &duration, duration);
}

// @func 0x002FD640 DragonWaitCommand::Reset
void DragonWaitCommand::Reset(bool rearm)
{
    DragonCommand::Reset(rearm);
    remaining = duration;
}

// @func 0x002FD660 DragonWaitCommand::Start
bool DragonWaitCommand::Start(DragonBodyPart* part)
{
    (void)part;
    if (fireOnce && fired)
        return true;
    fired = true;
    remaining = duration;
    return false;
}

// @func 0x002FD6A0 DragonWaitCommand::Update
void DragonWaitCommand::Update(float dt)
{
    remaining -= dt;
    if (remaining < 0.0f)
        remaining = 0.0f;
}

// @func 0x002FD6D8 DragonWaitCommand::IsDone
bool DragonWaitCommand::IsDone()
{
    return remaining <= 0.0f;
}

// @func 0x002FD708 DragonNextCollectionCommand::Parse
void DragonNextCollectionCommand::Parse(ape::xml::XmlElement* xml)
{
    xml->GetBool(kAttr_FireOnce, &fireOnce, fireOnce);
}

// @func 0x002FD748 DragonNextCollectionCommand::Reset
void DragonNextCollectionCommand::Reset(bool rearm)
{
    DragonCommand::Reset(rearm);
}

// @func 0x002FD768 DragonNextCollectionCommand::Start
bool DragonNextCollectionCommand::Start(DragonBodyPart* part)
{
    (void)part;
    if (!fireOnce || !fired) {
        fired = true;
        DragonBoss* dragon = thread->collection->phase->dragon;
        if (dragon && dragon->currentPhase)
            dragon->currentPhase->advance = true;
    }
    return true;
}

// @func 0x002FD7B4 DragonNextCollectionCommand::Update
void DragonNextCollectionCommand::Update(float dt)
{
    (void)dt;
}

// @func 0x002FD7B8 DragonNextCollectionCommand::IsDone
bool DragonNextCollectionCommand::IsDone()
{
    return true;
}

// @func 0x002FD7C0 DragonActionCommand::~DragonActionCommand
// @func 0x002FD838 DragonActionCommand::~DragonActionCommand (deleting)
DragonActionCommand::~DragonActionCommand()
{
    delete action;
    action = nullptr;
}

// @func 0x002FD8D0 DragonActionCommand::Parse
void DragonActionCommand::Parse(ape::xml::XmlElement* xml)
{
    xml->GetBool(kAttr_FireOnce, &fireOnce, fireOnce);
}

// @func 0x002FD910 DragonActionCommand::Reset
void DragonActionCommand::Reset(bool rearm)
{
    DragonCommand::Reset(rearm);
    delete action;
    action = nullptr;
}

// @func 0x002FD988 DragonActionCommand::Start
bool DragonActionCommand::Start(DragonBodyPart* part)
{
    if (fireOnce && fired)
        return true;
    fired = true;
    delete action;
    action = nullptr;

    DragonBoss* dragon = thread->collection->phase->dragon;
    switch (type) {
    case kAction_FireballHoming:
        if (homingState == 0)
            homingState = kHomingDefaultState;
        action = new DragonHomingAction(dragon, part, homingState);
        break;
    case kAction_Prime:
    case kAction_UnPrime:
    case kAction_Rumble:
    case kAction_FireballA:
    case kAction_FireballB:
    case kAction_FireballC:
        action = new DragonStateAction(dragon, part, kActionState[type]);
        break;
    case kAction_FlameStart:
    case kAction_FlameEnd:
        action = new DragonFlameAction(dragon, part, type, 0.0f, 0.0f);
        break;
    case kAction_Flame:
        if (flameA == 0.0f)
            flameA = 1.0f;
        if (flameB == 0.0f)
            flameB = 1.0f;
        action = new DragonFlameAction(dragon, part, type, flameA, flameB);
        break;
    default:
        // NOTE: type 12 (a plain state action) exists on the console but no
        // command creates it.
        break;
    }
    done = false;
    if (!action)
        return true;
    action->Start();
    return false;
}

// @func 0x002FE020 DragonActionCommand::Update
void DragonActionCommand::Update(float dt)
{
    if (done || !action)
        return;
    action->Update(dt);
    if (action->IsDone()) {
        delete action;
        action = nullptr;
        done = true;
    }
}

// @func 0x002FE13C DragonActionCommand::OnProjectileEvent
void DragonActionCommand::OnProjectileEvent(void* projectile, uint32_t event)
{
    if (action)
        action->OnProjectileEvent(projectile, event);
}

// @func 0x002FE0EC DragonActionCommand::IsDone
bool DragonActionCommand::IsDone()
{
    return !action || action->IsDone();
}

// @func 0x002FE198 DragonPartStateCommand::Parse
void DragonPartStateCommand::Parse(ape::xml::XmlElement* xml)
{
    xml->GetBool(kAttr_FireOnce, &fireOnce, fireOnce);
    xml->GetHash(kAttr_State, &state, state);
}

// @func 0x002FE210 DragonPartStateCommand::Reset
void DragonPartStateCommand::Reset(bool rearm)
{
    DragonCommand::Reset(rearm);
    target = nullptr;
}

// @func 0x002FE230 DragonPartStateCommand::Start
bool DragonPartStateCommand::Start(DragonBodyPart* part)
{
    if (fireOnce && fired)
        return true;
    fired = true;
    // Some commands act on a fixed part instead of the thread's.
    DragonBoss* dragon = thread->collection->phase->dragon;
    const uint32_t key = ape::HashNameNoCase(name);
    if (dragon) {
        if (key == kCmd_RootState || key == kCmd_Wind)
            part = &dragon->root;
        else if (key == kPart_Laser)
            part = &dragon->laser;
    }
    if (!part || state == 0)
        return true;
    target = part;
    part->SetState(state);
    return false;
}

// @func 0x002FE448 DragonPartStateCommand::Update
void DragonPartStateCommand::Update(float dt)
{
    if (target)
        StepScript(target->script, dt);
}

// @func 0x002FE4B4 DragonPartStateCommand::IsDone
bool DragonPartStateCommand::IsDone()
{
    if (!target || !target->script)
        return true;
    return target->script->IsFinished(false);
}

// @func 0x002FE510 DragonEnableThreadCommand::Parse
void DragonEnableThreadCommand::Parse(ape::xml::XmlElement* xml)
{
    xml->GetBool(kAttr_FireOnce, &fireOnce, fireOnce);
    xml->GetHash(kAttr_Name, &threadName, threadName);
}

// @func 0x002FE584 DragonEnableThreadCommand::Reset
void DragonEnableThreadCommand::Reset(bool rearm)
{
    DragonCommand::Reset(rearm);
}

// @func 0x002FE59C DragonEnableThreadCommand::Start
bool DragonEnableThreadCommand::Start(DragonBodyPart* part)
{
    (void)part;
    if (!fireOnce || !fired) {
        fired = true;
        for (DragonThread* other : thread->collection->threads) {
            if (other->nameHash == threadName) {
                other->enabled = true;
                break;
            }
        }
    }
    return true;
}

// @func 0x002FE630 DragonEnableThreadCommand::Update
void DragonEnableThreadCommand::Update(float dt)
{
    (void)dt;
}

// @func 0x002FE634 DragonEnableThreadCommand::IsDone
bool DragonEnableThreadCommand::IsDone()
{
    return true;
}

// ===========================================================================
// Threads

// @func 0x002F7D60 DragonThread::Parse
void DragonThread::Parse(ape::xml::XmlElement* xml)
{
    if (const char* text = xml->GetString(kAttr_Name))
        std::strncpy(name, text, sizeof(name) - 1);
    xml->GetHash(kAttr_Name, &nameHash, nameHash);
    xml->GetHash(0x9C939FA0u, &bodyPart, bodyPart);
    xml->GetBool(0x98D03360u, &randomPart, randomPart);
    xml->GetBool(ape::NameHash("enabled"), &startEnabled, startEnabled);

    for (ape::xml::XmlElement* child = xml->FirstChildElement(); child;
         child = child->NextSiblingElement()) {
        const uint32_t key = child->GetNameHash();
        DragonCommand* command = nullptr;
        using Cmd = DragonActionCommand;
        switch (key) {
        case kElem_FireballA:  command = new Cmd(this, "FireballA", Cmd::kAction_FireballA); break;
        case kElem_FireballB:  command = new Cmd(this, "FireballB", Cmd::kAction_FireballB); break;
        case kElem_FireballC:  command = new Cmd(this, "FireballC", Cmd::kAction_FireballC); break;
        case kElem_FlameStart: command = new Cmd(this, "FlameStart", Cmd::kAction_FlameStart); break;
        case kElem_FlameEnd:   command = new Cmd(this, "FlameEnd", Cmd::kAction_FlameEnd); break;
        case kElem_Rumble:     command = new Cmd(this, "Rumble", Cmd::kAction_Rumble); break;
        case kElem_Prime:      command = new Cmd(this, "Prime", Cmd::kAction_Prime); break;
        case kElem_UnPrime:    command = new Cmd(this, "UnPrime", Cmd::kAction_UnPrime); break;
        case kElem_Flame: {
            auto* flame = new Cmd(this, "Flame", Cmd::kAction_Flame);
            child->GetFloat(ape::NameHash("FlameDuration"), &flame->flameA, 0.0f);
            child->GetFloat(ape::NameHash("StunDuration"), &flame->flameB, 0.0f);
            command = flame;
            break;
        }
        case kElem_FireballHoming: {
            auto* homing = new Cmd(this, "FireballHoming", Cmd::kAction_FireballHoming);
            child->GetHash(kAttr_State, &homing->homingState, 0);
            command = homing;
            break;
        }
        case kElem_Wind:             command = new DragonPartStateCommand(this, "Wind"); break;
        case kElem_Laser:            command = new DragonPartStateCommand(this, "Laser"); break;
        case kElem_SpawnBabyDragons: command = new DragonPartStateCommand(this, "SpawnBabyDragons"); break;
        case kElem_Wait:             command = new DragonWaitCommand(this, "Wait"); break;
        case kElem_NextCollection:   command = new DragonNextCollectionCommand(this, "StartNextCollection"); break;
        case kElem_EnableThread:     command = new DragonEnableThreadCommand(this, "EnableThread"); break;
        case kElem_Ignored:
            continue;
        default:
            std::fprintf(stderr, "Invalid sequence command type '%u'\n", key);
            continue;
        }
        command->Parse(child);
        commands.PushBack(command);
    }
}

// @func 0x002FCD4C DragonThread::Update
void DragonThread::Update(float dt)
{
    if (commands.Count() == 0 || finished || !enabled)
        return;

    if (!part && bodyPart != 0) {
        DragonBoss* dragon = collection->phase->dragon;
        DragonBodyPart* found = nullptr;
        if (bodyPart == kPart_RandomA || bodyPart == kPart_RandomB) {
            DragonBodyPart*& slot = bodyPart == kPart_RandomA ? dragon->randomPartA : dragon->randomPartB;
            if (!randomPart) {
                found = slot;
            } else {
                // Pick a random live, free head (the game's shared generator).
                const uint32_t seed = s_randomSeed;
                const uint32_t next = Rotl((Rotl(seed, 4) + Rotl(seed, 16)) ^ 0x87654321u, 16);
                uint32_t index = seed % 3;
                for (int tries = 0; tries < 3; ++tries) {
                    DragonBodyPart* head = dragon->heads[index];
                    if (head && head->alive && head->available) {
                        found = head;
                        break;
                    }
                    if (++index > 2)
                        index = 0;
                }
                s_randomSeed = next;
                slot = found;
            }
        } else if (bodyPart == kPart_Root) {
            found = &dragon->root;
        } else if (bodyPart == kPart_Laser) {
            found = &dragon->laser;
        } else {
            std::fprintf(stderr, "Can't find body part for thread '%s'!\n", name);
        }
        if (found && found->available)
            part = found;
    }
    if (!part && bodyPart != 0)
        return;

    if (!current) {
        // Commands that finish at once are skipped in the same update.
        while (commandIndex < commands.Count()) {
            current = commands[commandIndex];
            if (!current->Start(part))
                break;
            current = nullptr;
            ++commandIndex;
        }
        if (!current) {
            if (part) {
                part->available = true;
                part = nullptr;
            }
            finished = true;
            return;
        }
    }
    if (part)
        part->available = false;
    current->Update(dt);
    if (current->IsDone()) {
        current = nullptr;
        if (++commandIndex >= commands.Count()) {
            if (part) {
                part->available = true;
                part = nullptr;
            }
            finished = true;
        }
    }
}

// ===========================================================================
// Collections and phases

// @func 0x002F892C DragonCollection::Parse
void DragonCollection::Parse(ape::xml::XmlElement* xml)
{
    if (const char* text = xml->GetString(kAttr_Name))
        std::strncpy(name, text, sizeof(name) - 1);
    // NOTE: the attribute is passed by an address the decompiler did not
    // resolve (0x0027129B); read here as the "wait for scripts" flag.
    xml->GetBool(ape::NameHash("SYNC"), &waitForScripts, waitForScripts);
    for (ape::xml::XmlElement* child = xml->FirstChildElement(kElem_Thread); child;
         child = child->NextSiblingElement(kElem_Thread)) {
        auto* thread = new DragonThread;
        thread->collection = this;
        thread->Parse(child);
        threads.PushBack(thread);
    }
}

// @func 0x002FCC8C DragonCollection::ScriptsFinished
bool DragonCollection::ScriptsFinished() const
{
    for (const DragonThread* thread : threads)
        if (thread->enabled && thread->part && thread->part->script &&
            !thread->part->script->IsFinished(false))
            return false;
    return true;
}

// @func 0x002FD0AC DragonCollection::Update
void DragonCollection::Update(float dt)
{
    if (done || !running)
        return;
    for (DragonThread* thread : threads)
        thread->Update(dt);
    for (DragonThread* thread : threads)
        if (thread->enabled && !thread->finished)
            return;
    done = true;
    running = false;
}

// @func 0x002FD1B0 DragonCollection::Begin
void DragonCollection::Begin()
{
    done = false;
    running = true;
    for (DragonThread* thread : threads) {
        thread->commandIndex = 0;
        thread->finished = false;
        thread->current = nullptr;
        thread->part = nullptr;
        thread->enabled = thread->startEnabled;
        for (DragonCommand* command : thread->commands)
            command->Reset(false);
    }
}

// @func 0x002F8AFC DragonPhase::Parse
void DragonPhase::Parse(ape::xml::XmlElement* xml)
{
    if (const char* text = xml->GetString(kAttr_Name))
        std::strncpy(name, text, sizeof(name) - 1);
    xml->GetInt(ape::NameHash("Phase"), &mode, 0);
    xml->GetInt(ape::NameHash("NumHeads"), &headCount, 0);
    for (ape::xml::XmlElement* child = xml->FirstChildElement(kElem_Collection); child;
         child = child->NextSiblingElement(kElem_Collection)) {
        auto* collection = new DragonCollection;
        collection->phase = this;
        collection->Parse(child);
        collections.PushBack(collection);
    }
}

// @func 0x002FD2A8 DragonPhase::Update
void DragonPhase::Update(float dt)
{
    if (collections.Count() == 0)
        return;
    if (!current) {
        current = collections[collectionIndex];
        current->Begin();
    }
    for (DragonCollection* collection : collections)
        collection->Update(dt);
    if (!current || !(current->done || advance))
        return;
    if (current->waitForScripts)
        for (DragonCollection* collection : collections)
            if (!collection->ScriptsFinished())
                return;
    current = nullptr;
    advance = false;
    if (++collectionIndex >= collections.Count())
        collectionIndex = 0;
}

// @func 0x002FD414 DragonPhase::ForwardProjectileEvent
void DragonPhase::ForwardProjectileEvent(void* projectile, uint32_t event)
{
    for (DragonCollection* collection : collections) {
        if (!collection->running || collection->done)
            continue;
        for (DragonThread* thread : collection->threads)
            if (thread->enabled && thread->current)
                thread->current->OnProjectileEvent(projectile, event);
    }
}

// @func 0x002F6054 DragonPhase::Destroy
void DragonPhase::Destroy()
{
    for (DragonCollection* collection : collections) {
        if (!collection)
            continue;
        for (DragonThread* thread : collection->threads) {
            if (!thread)
                continue;
            for (DragonCommand* command : thread->commands)
                delete command;
            delete thread;
        }
        delete collection;
    }
    collections.Clear();
}

// @func 0x002F92C0 DragonPhase::Reset
void DragonPhase::Reset(bool rearm)
{
    collectionIndex = 0;
    current = nullptr;
    advance = false;
    for (DragonCollection* collection : collections) {
        collection->done = false;
        collection->running = false;
        for (DragonThread* thread : collection->threads) {
            thread->commandIndex = 0;
            thread->finished = false;
            thread->current = nullptr;
            thread->part = nullptr;
            for (DragonCommand* command : thread->commands)
                command->Reset(rearm);
        }
    }
}

// Helpers shared with the dragon's other actions.
void DragonHeadTargetSet(entity::Entity* target, bool active, const ape::Matrix34* placement)
{
    auto* guide = static_cast<entity::ScriptedObjectB193C8*>(target);
    if (active)
        guide->guideFlags |= entity::ScriptedObjectB193C8::kGuide_Shown;
    else
        guide->guideFlags &= ~entity::ScriptedObjectB193C8::kGuide_Shown;
    if (placement)
        guide->SetAnchor(*placement);
}

void DragonHeadSetFlag30(entity::ActorEntity* head, bool on)
{
    if (on)
        head->actorFlags |= 0x40000000u;
    else
        head->actorFlags &= ~0x40000000u;
}

// The model's script state (entity slot 32, which ScriptedEntity uses to
// set its anim script's state).
void DragonModelSetState(void* model, uint32_t state)
{
    if (model)
        static_cast<entity::Entity*>(model)->SetTimeScale(state, true);
}

void DragonSetScriptObject(ape::ApeAnimScriptInstance* script, uint32_t var, ape::world::ApeObj* object)
{
    if (script)
        levels::SetScriptObjectVar(script, var, object);
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kElem_Phase = ape::NameHash("BEHAVIOR");  // NOTE: name unknown (the phase element)

// The description of the dragon definition: the actor's, nothing more.
struct DragonBossDefDesc : entity::ActorDefDesc {
    explicit DragonBossDefDesc(const entity::EntityDefDesc& loader) : ActorDefDesc(loader) {}
    // The actor attributes. NOTE: the console also builds and frees an
    // empty array here, and warns (with the document path) when the parent
    // is not a dragon definition.
    // @func 0x002F8CF0 DragonBossDefDesc::Parse
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const entity::EntityDefDesc& loader,
               const entity::EntityDef* parent)
    {
        ActorDefDesc::Parse(root, elem, loader, parent);
    }
};

} // namespace

// @func 0x002F6218 DragonBossDef::~DragonBossDef
// @func 0x002F62E4 DragonBossDef::~DragonBossDef (deleting)
DragonBossDef::~DragonBossDef()
{
    for (DragonPhase* phase : phases) {
        if (phase) {
            phase->Destroy();
            delete phase;
        }
    }
}

// @func 0x002F8EE0 CreateDragonBossDef
entity::EntityDef* CreateDragonBossDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                       const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    DragonBossDefDesc desc(loader);
    desc.Parse(root, elem, loader, parent);
    // The phases are read first and handed over to the new definition.
    ape::ApeTArray<DragonPhase*> phases;
    for (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Phase); child;
         child = child->NextSiblingElement(kElem_Phase)) {
        auto* phase = new DragonPhase();
        phase->Parse(child);
        phases.PushBack(phase);
    }
    auto* def = new DragonBossDef(desc);
    for (DragonPhase* phase : phases)
        def->phases.PushBack(phase);
    delete desc.parts;
    return def;
}

} // namespace gameplay
} // namespace sly

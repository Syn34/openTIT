// openTIT - States of the Bentley alter ego entity (see AlterEgoBentley.h).
#include "sly/entity/AlterEgoBentley.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/SlyGame.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include <cmath>

namespace sly {
namespace entity {

// @func 0x0016CD1C AlterEgoBentleyState::~AlterEgoBentleyState
// @func 0x0016CD2C AlterEgoBentleyState::~AlterEgoBentleyState (deleting)
AlterEgoBentleyState::~AlterEgoBentleyState() = default;

// @func 0x0016CD70 AlterEgoBentleyState::Enter
void AlterEgoBentleyState::Enter(void* /*owner*/) {}

// @func 0x0016CD74 AlterEgoBentleyState::Exit
void AlterEgoBentleyState::Exit(void* /*owner*/) {}

namespace {

constexpr uint32_t kFx_PowerUp = 0xD467C476u;      // NOTE: names unknown
constexpr uint32_t kFx_Speed = ape::NameHash("PowerUpSpeed");
constexpr uint32_t kFx_Script = ape::NameHash("PowerUpDefence");
constexpr uint32_t kVar_SpeedLevel = ape::NameHash("Speed");
constexpr uint32_t kVar_This = ape::NameHash("this");
constexpr uint32_t kScript_PowerUpA = ape::NameHash("BentleyRambo_OrbLifetime");
constexpr uint32_t kScript_PowerUpB = ape::NameHash("BentleyRambo_ShieldLifetime");
constexpr uint32_t kState_Destroy = ape::NameHash("Destroy");
constexpr uint32_t kState_Refresh = 0x00011773u;   // NOTE: name unknown
constexpr float kScriptStep = 1.0f / 60.0f;

CompoundEntity* OwnerOf(void* owner) { return static_cast<CompoundEntity*>(owner); }

// Integer variable of the owner's anim script, or null.
ape::ApeAnimScriptIntVar* SpeedLevelVar(CompoundEntity* owner)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript());
    if (!script)
        return nullptr;
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_SpeedLevel);
    return (var && var->GetType() == ape::AnimScriptVarType::Int) ? static_cast<ape::ApeAnimScriptIntVar*>(var)
                                                                   : nullptr;
}

// Starts a power-up script with the owner's world object as "this".
ape::ApeAnimScriptInstance* StartPowerUpScript(uint32_t name, CompoundEntity* owner)
{
    ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(name);
    if (!script)
        return nullptr;
    if (ape::ApeAnimScriptVar* self = script->FindVar(kVar_This)) {
        if (self->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetSceneObject(owner->object);
    }
    return script;
}

} // namespace

// @func 0x0016CED8 AlterEgoBentleyStateA::Enter
void AlterEgoBentleyStateA::Enter(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    if (EntityComponent* skin = EntitySkin(bentley)) {
        savedRate = SkinRate(skin);
        savedCount = bentley->skinCount;
        const float period = savedRate > 0.0f ? 1.0f / savedRate : savedRate;
        SkinSetScale(skin, 1.0f / (period + 5.0f));
        SkinSetRate(skin, SkinComputeRate(skin));
        SkinSetLevel(skin, ++bentley->skinCount);
    }
    bentley->PlayPowerUpFx(kFx_PowerUp);
}

// @func 0x0016D068 AlterEgoBentleyStateA::Exit
void AlterEgoBentleyStateA::Exit(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    if (EntityComponent* skin = EntitySkin(bentley)) {
        SkinSetScale(skin, savedRate);
        SkinSetRate(skin, SkinComputeRate(skin));
        bentley->skinCount = savedCount;
        SkinSetLevel(skin, savedCount);
    }
}

// @func 0x0016D160 AlterEgoBentleyStateB::Enter
void AlterEgoBentleyStateB::Enter(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    savedSpeed = bentley->speedScale;
    bentley->speedScale = savedSpeed * 1.25f;
    bentley->PlayPowerUpFx(kFx_Speed);
    if (ape::ApeAnimScriptIntVar* level = SpeedLevelVar(bentley)) {
        savedLevel = level->GetInt();
        level->SetInt(savedLevel + 1);
    }
}

// @func 0x0016D314 AlterEgoBentleyStateB::Exit
void AlterEgoBentleyStateB::Exit(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    bentley->speedScale = savedSpeed;
    // NOTE: the console reads the current value back before writing it.
    if (ape::ApeAnimScriptIntVar* level = SpeedLevelVar(bentley)) {
        savedLevel = level->GetInt();
        level->SetInt(savedLevel);
    }
}

// @func 0x0016D460 AlterEgoBentleyStateC::Enter
void AlterEgoBentleyStateC::Enter(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    bentley->PlayPowerUpFx(kFx_PowerUp);
    EntityComponent* skin = EntitySkin(bentley);
    if (skin)
        skin = bentley->GetComponent(kComp_Skin, skin);   // the second skin
    if (skin) {
        savedLevel = bentley->skinLevel;
        SkinSetScale(skin, 1.0f / (float(savedLevel) + 1.0f));
        SkinSetRate(skin, SkinComputeRate(skin));
    }
    bentley->skinLevel = savedLevel + 1;
}

// @func 0x0016D5F0 AlterEgoBentleyStateC::Exit
void AlterEgoBentleyStateC::Exit(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    EntityComponent* skin = EntitySkin(bentley);
    if (skin)
        skin = bentley->GetComponent(kComp_Skin, skin);
    if (skin) {
        SkinSetScale(skin, 1.0f / float(savedLevel));
        SkinSetRate(skin, SkinComputeRate(skin));
    }
    bentley->skinLevel = savedLevel;
}

// @func 0x0016D720 AlterEgoBentleyStateD::Enter
void AlterEgoBentleyStateD::Enter(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    savedLevel = SkinVariant(EntitySkin(bentley));
    SkinSetVariant(EntitySkin(bentley), savedLevel + 3);
    bentley->PlayPowerUpFx(kFx_PowerUp);
}

// @func 0x0016D850 AlterEgoBentleyStateD::Exit
void AlterEgoBentleyStateD::Exit(void* owner)
{
    SkinSetVariant(EntitySkin(OwnerOf(owner)), savedLevel);
}

// @func 0x0016D9E8 AlterEgoBentleyScriptStateA::Enter
void AlterEgoBentleyScriptStateA::Enter(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    const uint32_t level = bentley->scriptLevel;
    if (level & 1)
        field_18 = -1.0f;
    savedLevel = level;
    bentley->scriptLevel = level + 1;
    strength *= float(double(level) * 0.4 + 1.0);
    bentley->PlayPowerUpFx(kFx_Script);
    if (!script) {
        auto* instance = StartPowerUpScript(kScript_PowerUpA, bentley);
        script = instance;
        if (instance) {
            AttachAnimScript(instance);
            SetAnimScriptKeepAlive(instance, true);
            // NOTE: slot 4 of the state runs once before the first script step.
            Update(owner, 0.0f);
            instance->Update(kScriptStep);
        }
    }
}

// @func 0x0016DC78 AlterEgoBentleyScriptStateA::Exit
void AlterEgoBentleyScriptStateA::Exit(void* owner)
{
    OwnerOf(owner)->scriptLevel = savedLevel;
    auto* instance = static_cast<ape::ApeAnimScriptInstance*>(script);
    DetachAnimScript(instance);
    SetAnimScriptKeepAlive(instance, false);
    instance->SetStateAndUpdate(kState_Destroy);
    script = nullptr;
}

namespace {
constexpr uint32_t kBone_Orbit = ape::NameHash("Pelvis");  // NOTE: bone name unknown
constexpr uint32_t kVar_OrbitMatrix = ape::NameHash("Ac9C");  // matrix variable following the point
constexpr uint32_t kVar_OrbitObject = 0x000132BFu;   // object shown while the owner has flag 0x80
constexpr uint32_t kReaction_Orbit = ape::NameHash("Fire");
// Definition whose entities take the knockback without damage.
constexpr uint32_t kDef_OrbitImmune = ape::NameHash("CPUBoss");
constexpr float kOrbitHitDamage = 100.0f;
// The broadphase box around the point (half size) and the squared distance
// a body's centre may be from the point.
constexpr float kOrbitBoxHalf = 1.0f;
constexpr float kOrbitReachSq = 100.0f;
constexpr int kMaxOrbitBodies = 64;
} // namespace

// @func 0x0016DDC0 AlterEgoBentleyScriptStateA::Update
void AlterEgoBentleyScriptStateA::Update(void* owner, float dt)
{
    CompoundEntity* bentley = OwnerOf(owner);
    time += dt;
    if (time > period)
        time -= period;

    // The owner's frame, placed at the bone when there is one.
    ape::Matrix34 frame = bentley->transform;
    if (ape::world::ApeSkeletonBone* bone = bentley->GetBoneByName(kBone_Orbit)) {
        ape::Matrix34 boneWorld;
        ape::world::Matrix34Mul(boneWorld, *bone->model, bentley->transform);
        frame.translation = boneWorld.translation;
    }
    const float angle = 6.283f * time * field_18 / period;
    ape::Vec3 point = frame.translation;
    point.x += std::cos(angle) * strength;
    point.y += std::sin(angle) * strength;

    auto* instance = static_cast<ape::ApeAnimScriptInstance*>(script);
    if (!instance) {
        Enter(owner);
        return;
    }
    if (ape::ApeAnimScriptVar* var = instance->FindVar(kVar_OrbitMatrix)) {
        if (var->GetType() == ape::AnimScriptVarType::Matrix) {
            ape::Matrix34 placed = frame;
            placed.translation = {point.x, point.y, point.z, frame.translation.pad};
            static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(placed);
        }
    }
    ape::world::ApeObj* marker = nullptr;
    if (ape::ApeAnimScriptVar* var = instance->FindVar(kVar_OrbitObject)) {
        if (var->GetType() == ape::AnimScriptVarType::Object)
            marker = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
    }
    if (marker)
        marker->SetVisible(bentley->IsFlag80Set(), true);

    entity::EntityHitRecord hit;
    hit.SetKnockback(bentley, kReaction_Orbit, 0, false, ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f}, kOrbitHitDamage, 0.0f);

    // The other player's Bentley (two players) is spared and forgets the
    // bodies of killed entities too.
    CompoundEntity* partner = nullptr;
    if (g_game->localPlayerCount != 1)
        partner = static_cast<CompoundEntity*>(g_game->Player(1 - bentley->playerIndex).character);

    const ape::Vec3 reach = {point.x - kOrbitBoxHalf, point.y - kOrbitBoxHalf, point.z - kOrbitBoxHalf, 0.0f};
    const ape::Vec3 reachMax = {point.x + kOrbitBoxHalf, point.y + kOrbitBoxHalf, point.z + kOrbitBoxHalf, 0.0f};
    physics::WorldObject* bodies[kMaxOrbitBodies];
    const int count = physics::QueryAabbObjects(reach, reachMax, bodies, kMaxOrbitBodies, false);
    for (int i = 0; i < count; ++i) {
        physics::Body* body = bodies[i]->AsBody();
        if (!body)
            continue;
        Entity* other = reinterpret_cast<Entity*>(uintptr_t(body->GetProperty(physics::kProp_OwnerPtr)));
        if (!other || !other->HasTypeBit(1) || other == bentley || other == partner)
            continue;
        // Physical entities thrown by this Bentley are not hit.
        if (other->HasTypeBit(13) && static_cast<PhysicalEntity*>(other)->owner == bentley)
            continue;
        const ape::Vec3& at = body->Position();
        const float dx = at.x - point.x, dy = at.y - point.y, dz = at.z - point.z;
        const float distSq = dx * dx + dy * dy + dz * dz;
        if (!(distSq > 0.0f) || !(distSq < kOrbitReachSq))
            continue;
        auto* target = static_cast<ScriptedEntity*>(other);
        hit.data.knock.amount = (target->def && target->def->nameHash == kDef_OrbitImmune) ? 0.0f : kOrbitHitDamage;
        target->OnHitCategory3(hit);
        if (target->health <= 0.0f) {
            bentley->ForgetHavokObject(bodies[i]);
            if (partner)
                partner->ForgetHavokObject(bodies[i]);
        }
    }
}

// @func 0x0016E908 AlterEgoBentleyScriptStateB::Enter
void AlterEgoBentleyScriptStateB::Enter(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    bentley->PlayPowerUpFx(kFx_Script);
    count = 1;
    bentley->buffFlags |= 0x2000000;
    if (!script) {
        auto* instance = StartPowerUpScript(kScript_PowerUpB, bentley);
        script = instance;
        if (instance) {
            AttachAnimScript(instance);
            SetAnimScriptKeepAlive(instance, true);
            instance->Update(kScriptStep);
        }
    }
}

// @func 0x0016EB20 AlterEgoBentleyScriptStateB::Exit
// Each exit uses up one charge; the last one ends the buff and its script.
void AlterEgoBentleyScriptStateB::Exit(void* owner)
{
    CompoundEntity* bentley = OwnerOf(owner);
    const uint32_t left = count - 1;
    auto* instance = static_cast<ape::ApeAnimScriptInstance*>(script);
    if (left == 0) {
        count = 0;
        bentley->buffFlags &= ~0x2000000u;
        if (instance) {
            DetachAnimScript(instance);
            SetAnimScriptKeepAlive(instance, false);
            instance->SetStateAndUpdate(kState_Destroy);
            script = nullptr;
        }
        return;
    }
    count = left;
    ++bentley->partLevel;
    bentley->buffFlags |= 0x2000000;
    bentley->buffRate = 1.0f / float(left);
    if (instance) {
        AttachAnimScript(instance);
        SetAnimScriptKeepAlive(instance, true);
        instance->SetStateAndUpdate(kState_Refresh);
    }
}

// @func 0x0016CD84 AlterEgoBentleyStateA::~AlterEgoBentleyStateA
// @func 0x0016CD94 AlterEgoBentleyStateA::~AlterEgoBentleyStateA (deleting)
AlterEgoBentleyStateA::~AlterEgoBentleyStateA() = default;

// @func 0x0016D0F8 AlterEgoBentleyStateB::~AlterEgoBentleyStateB
// @func 0x0016D108 AlterEgoBentleyStateB::~AlterEgoBentleyStateB (deleting)
AlterEgoBentleyStateB::~AlterEgoBentleyStateB() = default;

// @func 0x0016D3FC AlterEgoBentleyStateC::~AlterEgoBentleyStateC
// @func 0x0016D40C AlterEgoBentleyStateC::~AlterEgoBentleyStateC (deleting)
AlterEgoBentleyStateC::~AlterEgoBentleyStateC() = default;

// @func 0x0016D6B0 AlterEgoBentleyStateC::Update
void AlterEgoBentleyStateC::Update(void*, float) {}

// @func 0x0016D6BC AlterEgoBentleyStateD::~AlterEgoBentleyStateD
// @func 0x0016D6CC AlterEgoBentleyStateD::~AlterEgoBentleyStateD (deleting)
AlterEgoBentleyStateD::~AlterEgoBentleyStateD() = default;

void AlterEgoBentleyScriptState::ReleaseScript()
{
    if (!script)
        return;
    OrphanAndReleaseAnimScript(script);
    script = nullptr;
}

// @func 0x0016D8A0 AlterEgoBentleyScriptStateA::~AlterEgoBentleyScriptStateA
// @func 0x0016D928 AlterEgoBentleyScriptStateA::~AlterEgoBentleyScriptStateA (deleting)
AlterEgoBentleyScriptStateA::~AlterEgoBentleyScriptStateA()
{
    ReleaseScript();
}

// @func 0x0016E7C8 AlterEgoBentleyScriptStateB::~AlterEgoBentleyScriptStateB
// @func 0x0016E850 AlterEgoBentleyScriptStateB::~AlterEgoBentleyScriptStateB (deleting)
AlterEgoBentleyScriptStateB::~AlterEgoBentleyScriptStateB()
{
    ReleaseScript();
}

// @func 0x0016EC48 AlterEgoBentleyScriptStateB::Update
void AlterEgoBentleyScriptStateB::Update(void*, float) {}

} // namespace entity
} // namespace sly

// openTIT - Pattern boss behaviour (vtable 0x00B0E2F0).
#include "sly/levels/ai/AIBehaviours.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/levels/ai/AIHooks.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/EntityHits.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"

#include <cfloat>
#include <cmath>

namespace sly {
namespace levels {
namespace ai {

namespace {

constexpr uint32_t kMsg_Kill = 0x03DE9A54u;
constexpr uint32_t kBone_Effect = 0x001F0BAFu;          // NOTE: bone name unknown
constexpr uint32_t kScript_Loop = 0x5135BEBCu;          // NOTE: script name unknown
constexpr uint32_t kScriptState_Stop = 0x879F2BDAu;     // NOTE: state name unknown
constexpr uint32_t kScriptVar_This = 0x0027469Eu;       // "this"
constexpr int kState_Intro = 0;
constexpr int kState_Dead = 0x0C;

} // namespace

namespace {
constexpr uint32_t kInstance_Arena = 0xF857B41Au;      // NOTE: instance name unknown
constexpr uint32_t kCollisionLayer_Boss = 9;
// The entity the pattern boss drives (0x00F55830). NOTE: read by code not ported yet.
Entity* g_patternBossEntity = nullptr;
} // namespace

// @func 0x00027A00 PatternBossAI::Attach
// NOTE: the console also clears the byte at +0x133, which the port does not model.
void PatternBossAI::Attach(Entity* newEntity)
{
    AIController::Attach(newEntity);
    field_174 = 0;
    EntitySetEngaged(entity, true);
    AnimControllerSetEngaged(entity, true);
    leashRadius = 3.0f;
    state = kState_Intro;
    field_1C = kState_Intro;
    flags1 |= kF1_Hit;
    field_160 = 0;
    g_patternBossEntity = newEntity;
    bossHome = entity->transform.translation;
    invArenaHeight = 1.0f;
    if (ape::world::ApeObj* arena = ape::world::FindInstance(kInstance_Arena, 0)) {
        ape::Aabb box{{FLT_MAX, FLT_MAX, FLT_MAX, 0.0f}, {-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f}};
        ape::world::GetObjectWorldBounds(*arena, box);
        invArenaHeight = 1.0f / box.max.y;
    }
    field_15C = 40.0f;
    field_154 = 1.0f;
    field_158 = 0.2f;
    if (entity && entity->HasTypeBit(2)) {
        auto* actor = static_cast<entity::ActorEntity*>(entity);
        actor->SetCollisionFilterLow(kCollisionLayer_Boss);
        actor->projectileFilter = &PatternBossAI::HitFromFront;
        actor->actorFlags |= 0x80000000u;
        actor->health = std::max(actor->maxHealth, 0.0f);
        if (auto* meter = static_cast<hud::HudMeter*>(hud::Hud().meterA))
            meter->SetFill(1.0f);
    }
    loopScript = nullptr;
    field_178 = false;
    EnterState();
}

// @func 0x0002B430 PatternBossAI::HitFromFront
bool PatternBossAI::HitFromFront(entity::ActorEntity* actor, entity::EntityHitRecord& hit)
{
    ape::Vec3 forward{0.0f, 0.0f, 1.0f, 0.0f};
    ape::Vec3 origin{0.0f, 0.0f, 0.0f, 0.0f};
    const int bone = actor->FindBone(kBone_Effect);
    if (bone >= 0) {
        const ape::world::ApeSkeletonBone* boneData = actor->GetBone(bone);
        ape::Matrix34 frame;
        ape::world::Matrix34Mul(frame, *boneData->model, actor->transform);
        forward = frame.zAxis;
        origin = frame.translation;
    }
    const float dx = hit.vec10.x - origin.x;
    const float dy = hit.vec10.y - origin.y;
    const float dz = hit.vec10.z - origin.z;
    if (dx * forward.x + dy * forward.y + dz * forward.z <= 0.0f)
        return false;
    return std::fabs(dy) < 1.2f;
}

// @func 0x00027C4C PatternBossAI::Update
void PatternBossAI::Update(float dt)
{
    if (entity->flags & (0x40u | 0x20u))
        return;
    AIController::Update(dt);
    PreUpdate(dt);
    UpdateState(dt);
}

// @func 0x00027CFC PatternBossAI::PreUpdate
void PatternBossAI::PreUpdate(float dt)
{
    (void)dt;
    // NOTE: the console looks the bone up but does nothing with it.
    const int bone = entity->FindBone(kBone_Effect);
    if (bone >= 0)
        (void)entity->GetBone(bone);
}

// @func 0x00027D50 PatternBossAI::OnMessage
void PatternBossAI::OnMessage(const entity::EntityMessage& msg)
{
    if (msg.id == kMsg_Kill && state != kState_Dead)
        SetState(kState_Dead);
    AIController::OnMessage(msg);
}

// @func 0x00027DF0 PatternBossAI::OnDamaged
void PatternBossAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    if (amount <= 0.0f)
        return;
    // The damage goes to the entity itself when it is a player type entity.
    // NOTE: the console does not check for the null case.
    Entity* victim = (entity->typeBits[0] & 0x2u) ? entity : nullptr;
    if (victim)
        EntityDamage(victim, amount, info->source, 0);
}

// @func 0x00027E80 PatternBossAI::ChooseState
void PatternBossAI::ChooseState() {}

// @func 0x00027E88 PatternBossAI::Think
bool PatternBossAI::Think(float dt)
{
    (void)dt;
    return false;
}

// @func 0x00027E98 PatternBossAI::SetLoopScript
void PatternBossAI::SetLoopScript(bool on)
{
    if (!on) {
        if (loopScript) {
            loopScript->SetRemoveWhenFinished(true);
            loopScript->SetKeepAlive(false);
            loopScript->SetStateAndUpdate(kScriptState_Stop);
            loopScript = nullptr;
        }
        return;
    }
    if (loopScript)
        return;
    loopScript = ape::ApeAnimScriptInstance::Create(kScript_Loop);
    if (!loopScript)
        return;
    ape::ApeAnimScriptVar* var = loopScript->FindVar(kScriptVar_This);
    if (var && var->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetObject(
            EntityScriptObject(entity));
    loopScript->SetRemoveWhenFinished(false);
    loopScript->SetKeepAlive(true);
    loopScript->Update(1.0f / 60.0f);
}

// @func 0x0002B3BC PatternBossAI::ExitState
void PatternBossAI::ExitState()
{
    if (state == kState_Intro)
        HudSetContext(entity, "CPU");
}

// @func 0x000296BC PatternBossAI::RunPatternStep
void PatternBossAI::RunPatternStep(uint32_t step)
{
    if (++patternCursor >= patternCount)
        patternCursor = 0;
    switch (step) {
    case 0x04B38BFFu:   // "Shoot"
        SetState(4);
        break;
    case 0x040A726Fu:
        SetState(3);
        break;
    case 0xFB4F8FFEu:
        SetState(7);
        break;
    case 0xFB497E59u:
        SetState(10);
        break;
    case 0x002237D4u:   // "Idle"
    default:
        SetState(2);
        break;
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

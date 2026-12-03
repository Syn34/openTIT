// openTIT - Bismarque boss behaviour (vtable 0x00B0E888), partial.
#include "sly/levels/ai/AIBehaviours.h"

#include "ape/world/ApeObj.h"
#include "sly/levels/ai/AIHooks.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/game/SlyGame.h"
#include "sly/entity/Character.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/levels/LevelServices.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/GameMessages.h"
#include "sly/game/goals/GoalHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "ape/core/ApeString.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace levels {
namespace ai {

const BismarqueStepList& BismarqueAI::CurrentSteps() const
{
    const BismarquePhase& p = pattern->phases[phase];
    if (modeFlags & 0x40000000u)
        return p.modeC;
    if (modeFlags & 0x80000000u)
        return p.modeB;
    return p.normal;
}

// @func 0x000175FC BismarqueAI::BismarqueAI
BismarqueAI::BismarqueAI()
{
    pool1AC.reserve(10);
    modeFlags &= 0x3FFFFFFFu;
    currentAttack = -1;
    qteIntroDelay = g_bismarqueQTEGameIntroDelayTimeMax;
    counterCooldown = g_bismarqueCounterAttackDelayTimeMax;
    field_308 &= 0x1FFFFFFFu;
}

// @func 0x007392D8 BismarqueAI::~BismarqueAI
// @func 0x00739464 BismarqueAI::~BismarqueAI (deleting)
BismarqueAI::~BismarqueAI() = default;

// @func 0x0003E040 BismarqueAI::CurrentStep
const BismarqueStep& BismarqueAI::CurrentStep() const
{
    return CurrentSteps().steps[stepIndex];
}

// @func 0x00042D5C BismarqueAI::AdvanceStep
void BismarqueAI::AdvanceStep()
{
    if (!pattern)
        return;
    ++stepIndex;
    if (stepIndex >= int32_t(CurrentSteps().count)) {
        currentAttack = -1;
        stepIndex = 0;
    }
    EnterStepState();
}

// @func 0x0003E0CC BismarqueAI::EnterStepState
void BismarqueAI::EnterStepState()
{
    // AI state of each step kind. NOTE: the states' names are not known.
    static constexpr int kStepStates[13] = { 2, 5, 8, 0xC, 0xF, 0, 0x10, 0x11, 0x20, 0x21, 0x22, 0x23, 0x24 };
    if (!pattern)
        return;
    const int kind = CurrentStep().kind;
    SetState(kind >= 0 && kind < 13 ? kStepStates[kind] : 0);
}

// @func 0x00042D3C BismarqueAI::GetTargetPosition
ape::Vec3 BismarqueAI::GetTargetPosition()
{
    return AIController::GetTargetPosition();
}

// @func 0x0004377C BismarqueAI::Think
bool BismarqueAI::Think(float dt)
{
    (void)dt;
    return false;
}

// @func 0x0004399C BismarqueAI::UpdateMarkers
void BismarqueAI::UpdateMarkers()
{
    for (int i = 0; i < 2; ++i) {
        if (!markers[i] || !anchors[i])
            continue;
        ape::Matrix34 local = markers[i]->GetLocal();
        const ape::Vec3& at = anchors[i]->GetWorld().translation;
        local.translation.x = at.x;
        local.translation.y = at.y;
        local.translation.z = at.z;
        markers[i]->SetLocal(local);
        markers[i]->MarkDirty();
        markers[i]->UpdateWorld(false, false);
    }
}

// @func 0x00043A80 BismarqueAI::SetMarkersVisible
void BismarqueAI::SetMarkersVisible(bool first, bool second)
{
    if (markers[0])
        markers[0]->SetVisible(first, true);
    if (markers[1])
        markers[1]->SetVisible(second, true);
}

// @func 0x00044318 BismarqueAI::ScoreTargetPoint
float BismarqueAI::ScoreTargetPoint(const ape::Vec3& point, const ape::Vec3& direction) const
{
    const ape::Vec3& pos = transform.translation;
    const ape::Vec3& forward = transform.zAxis;
    const float dx = point.x - pos.x, dy = point.y - pos.y, dz = point.z - pos.z;
    const float dist = std::sqrt(dz * dz + dx * dx + dy * dy);
    const float inv = 1.0f / dist;
    const float turn = 1.0f - (direction.z * forward.z + direction.x * forward.x + direction.y * forward.y);
    const float aim = 1.0f - (forward.z * inv * dz + forward.x * inv * dx + forward.y * inv * dy);
    return turn * g_bismarqueTargetPointDeltaOrientationWeight + aim * g_bismarqueTargetPointAngleWeight +
           dist * g_bismarqueTargetPointDistanceWeight + 0.0f;
}

// @func 0x00046638 BismarqueAI::CounterAttackReady
bool BismarqueAI::CounterAttackReady(float dt)
{
    Entity* player = PlayerCharacter();
    if (!player)
        return false;
    counterCooldown -= dt;
    if (counterCooldown > 0.0f)
        return false;
    counterCooldown = 0.0f;
    const float dx = player->Position().x - transform.translation.x;
    const float dz = player->Position().z - transform.translation.z;
    const float range = g_bismarqueCounterAttackDistMin;
    return dz * dz + dx * dx + 0.0f < range * range;
}

// @func 0x000463A8 BismarqueAI::UpdateTurnClip
void BismarqueAI::UpdateTurnClip()
{
    constexpr uint32_t kClip_Idle = 0x04B4B51Au;
    constexpr uint32_t kClip_IdleState12 = 0x50292BA3u;   // states 0x12 and 0x14
    constexpr uint32_t kClip_IdleState3 = 0x82E16876u;
    constexpr uint32_t kClip_TurnLeft = 0x7BBD2697u;      // NOTE: sides assumed
    constexpr uint32_t kClip_TurnRight = 0xDAB0BC0Cu;
    if (!CharacterClipFinished(characterComp) && currentClip != kClip_Idle)
        return;
    uint32_t idleClip = kClip_Idle;
    if (state == 0x14 || state == 0x12)
        idleClip = kClip_IdleState12;
    else if (state == 3)
        idleClip = kClip_IdleState3;

    // Forward axis and wanted facing, flattened.
    auto flat = [](const ape::Vec3& v) {
        const float inv = 1.0f / std::sqrt(v.x * v.x + v.z * v.z);
        return ape::Vec3{v.x * inv, 0.0f, v.z * inv, 0.0f};
    };
    const ape::Vec3 forward = flat(transform.zAxis);
    const ape::Vec3 wanted = flat(facing);
    const float lengths = std::sqrt(forward.x * forward.x + forward.z * forward.z) *
                          std::sqrt(wanted.x * wanted.x + wanted.z * wanted.z);
    const float cosine = (forward.x * wanted.x + forward.z * wanted.z) / lengths;
    // NOTE: the console scales the angle by 180/pi before taking its cosine.
    if (cosine >= ape::FastCos(g_bismarqueTurnAnimMinAngle.Get() * 57.2958f)) {
        if (currentClip != idleClip && CharacterPlayClip(characterComp, idleClip))
            currentClip = idleClip;
        return;
    }
    const float side = transform.xAxis.x * wanted.x + transform.xAxis.z * wanted.z;
    const uint32_t turnClip = side > 0.0f ? kClip_TurnRight : kClip_TurnLeft;
    if (CharacterPlayClip(characterComp, turnClip))
        currentClip = turnClip;
}

// @func 0x00048CE0 BismarqueAI::GravitySpeed
float BismarqueAI::GravitySpeed()
{
    if (!(character->classBits & 0x4000u) && BodyMotionType(body) != 1)
        return -10.0f;
    return 0.0f;
}

// @func 0x000447E8 BismarqueAI::PickRetreatPoint
BismarqueAI::RetreatPoint* BismarqueAI::PickRetreatPoint()
{
    const uint32_t count = retreatPoints.Count();
    if (count == 0)
        return nullptr;
    static const ape::Vec3 kOrigin = {0.0f, 0.0f, 0.0f, 0.0f};
    Entity* player = PlayerCharacter();
    const ape::Vec3& playerPos = player ? player->transform.translation : kOrigin;
    const ape::Vec3& self = Position();
    const ape::Vec3& forward = transform.zAxis;
    float bestScore = -3.4028235e38f;
    int best = -1;
    for (uint32_t i = 0; i < count; ++i) {
        const ape::world::ApeObj* object = retreatPoints[i].object;
        const ape::Vec3& p = object ? object->GetWorld().translation : kOrigin;
        const float px = p.x - playerPos.x, pz = p.z - playerPos.z;
        const float sx = p.x - self.x, sz = p.z - self.z;
        const float score = sz * sz + sx * sx + pz * pz + px * px;
        if (score > bestScore && forward.z * sz + forward.x * sx >= 0.0f) {
            bestScore = score;
            best = int(i);
        }
    }
    if (best < 0)
        best = ape::RandomInt(ape::g_gameRandom, 0, int(count) - 1);
    return &retreatPoints[size_t(best)];
}

// @func 0x00041A08 BismarqueAI::SetFightVisualsHidden
void BismarqueAI::SetFightVisualsHidden(bool hidden)
{
    if (g_game->cutsceneQueue.Count() != 0 || state != 0x19)
        return;
    for (ape::world::ApeObj* marker : markers) {
        if (marker)
            marker->SetVisible(!hidden, true);
    }
    for (QteButton& button : qteButtons) {
        if (button.script)
            button.script->SetStateAndUpdate(hidden ? 0x8C3F8D2Eu : 0x28298107u);
    }
}

namespace {
constexpr uint32_t kBarrierState_Destroy = 0x879F2BDAu;

void KillBarrier(Entity* barrier)
{
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(barrier->GetAnimScript()))
        script->SetStateAndUpdate(kBarrierState_Destroy);
    barrier->Release(true);
}
} // namespace

// @func 0x0003F260 BismarqueAI::ClearAttack
void BismarqueAI::ClearAttack()
{
    stepIndex = 0;
    modeFlags &= 0x3FFFFFFFu;
    if (field_200) {
        field_200->Release(true);
        field_200 = nullptr;
    }
    for (Entity* barrier : pendingBarriers) {
        if (barrier)
            KillBarrier(barrier);
    }
    for (ThrownBarrier& thrown : thrownBarriers) {
        if (thrown.entity)
            KillBarrier(thrown.entity);
    }
    pendingBarriers.Clear();
    list1D8.Clear();
    thrownBarriers.Clear();
}

// @func 0x00040208 BismarqueAI::ThrowBarriers
void BismarqueAI::ThrowBarriers()
{
    for (size_t i = 0; i < pendingBarriers.Count(); ++i) {
        const float delay = (i & 1) ? float(g_bismarqueIceBarrierThrowOffsetTimemax) : 0.0f;
        thrownBarriers.PushBack({pendingBarriers[i], delay});
    }
    pendingBarriers.Clear();
    Entity* player = PlayerCharacter();
    if (player && player->HasTypeBit(3))
        static_cast<entity::Character*>(player)->SetReference1AC(nullptr);
}

// @func 0x00043784 BismarqueAI::RestartQteButtons
void BismarqueAI::RestartQteButtons(int skip)
{
    static const ape::Vec3 kOrigin = {0.0f, 0.0f, 0.0f, 0.0f};
    const int count = int(qteButtons.Count());
    int placed = 0;
    for (QteButton& button : qteButtons) {
        if (!button.object || button.done)
            continue;
        button.interpTime = g_bismarqueQTEButtonToGrizzIntroInterpTimeMax;
        button.delay = g_bismarqueQTEButtonToGrizzIntroDelayTimeMax * float(count - skip - placed - 1);
        const ape::Vec3& anchor = anchors[0] ? anchors[0]->GetWorld().translation : kOrigin;
        button.target = {anchor.x, anchor.y, anchor.z, button.target.pad};
        button.position = {anchor.x + g_bismarqueQTEButtonToGrizzStartXOffset, anchor.y, anchor.z,
                           button.position.pad};
        button.target.x += (g_bismarqueQTEGameGrizzTimeDelay + button.key->time) * g_bismarqueQTEGameDetectBarMoveSpeed;
        ape::Matrix34 local = button.object->GetLocal();
        local.translation = {button.position.x, button.position.y, button.position.z, local.translation.pad};
        button.object->SetLocalTransform(local);
        button.object->UpdateWorld(false, false);
        if (button.script)
            button.script->SetStateAndUpdate(0x9020A4D6u);
        ++placed;
    }
}

// @func 0x0003F444 BismarqueAI::ReleaseQteButton
void BismarqueAI::ReleaseQteButton(QteButton& button)
{
    if (button.object) {
        button.object->Release();
        button.object = nullptr;
    }
    if (button.script) {
        button.script->SetStateAndUpdate(0x00010CBBu);   // "End"
        button.script->SetRemoveWhenFinished(true);
        button.script = nullptr;
    }
}

// @func 0x00043B20 BismarqueAI::SetQteTriggersEnabled
void BismarqueAI::SetQteTriggersEnabled(bool first, bool second)
{
    if (qteTriggers[0])
        entity::TriggerSetEnabled(qteTriggers[0], first);
    if (qteTriggers[1])
        entity::TriggerSetEnabled(qteTriggers[1], second);
}

// @func 0x00040E90 BismarqueAI::ClampToPlayfield
void BismarqueAI::ClampToPlayfield(float margin, ape::Vec3& pos, uint32_t ring) const
{
    // NOTE: the console reads the centre object even when there is none.
    const ape::Vec3 centre = playfieldCentre ? playfieldCentre->GetWorld().translation : ape::Vec3{};
    float dx = pos.x - centre.x;
    float dy = 0.0f;
    float dz = pos.z - centre.z;
    float distance = dx * dx + dz * dz;
    if (distance > 1e-05f) {
        distance = std::sqrt(distance);
        const float inv = 1.0f / distance;
        dx *= inv;
        dy *= inv;
        dz *= inv;
    }
    const float limit = g_bismarquePlayfieldBoundRadius - margin;
    if (!(limit < distance))
        return;
    const float inset = float(ring) * 2.0f * margin;
    pos.x = centre.x + dx * limit - dx * inset;
    pos.y = centre.y + dy * limit - dy * inset;
    pos.z = centre.z + dz * limit - dz * inset;
}

// @func 0x00040FB0 BismarqueAI::RepelPlayer
void BismarqueAI::RepelPlayer()
{
    Entity* player = g_game->PlayerCharacter(0);
    constexpr uint32_t kType_Scripted = 0x02, kType_Character = 0x08;
    if (!player || !(player->typeBits[0] & kType_Scripted) || !(player->typeBits[0] & kType_Character))
        return;
    const ape::Vec3& from = transform.translation;
    const ape::Vec3& at = player->transform.translation;
    float dirX = at.x - from.x;
    float dirZ = at.z - from.z;
    const float height = at.y - from.y;
    const float distanceSq = dirX * dirX + dirZ * dirZ;
    const float maxDist = g_bismarqueRepelPlayerMaxDist;
    if (distanceSq > maxDist * maxDist)
        return;
    if (distanceSq > 1e-05f) {
        const float inv = 1.0f / std::sqrt(distanceSq);
        dirX *= inv;
        dirZ *= inv;
    }
    // Away along the ground, tilted up.
    const float upAngle = g_bismarqueRepelPlayerUpAngle * 0.017453292f;
    const float cosine = ape::FastCos(upAngle);
    dirX *= cosine;
    dirZ *= cosine;
    const float up = ape::FastSin(upAngle);
    const float inv = 1.0f / std::sqrt(dirX * dirX + up * up + dirZ * dirZ);
    const float force = height >= g_bismarqueRepelPlayerAirHeight ? g_bismarqueRepelPlayerAirForce
                                                                  : g_bismarqueRepelPlayerGroundForce;

    if (EntityComponent* component = entity::EntityComponent03(player))
        component->ResetState();
    constexpr uint32_t kClip_KnockBack = 0x0022EC2Eu;   // NOTE: name not known
    CharacterPlayClipNoBlend(player->GetCharacterComponent(), kClip_KnockBack);
    player->SetState(0, 1);
    player->SetState(1, 1);
    static_cast<entity::Character*>(player)->Launch({dirX * inv * force, up * inv * force, dirZ * inv * force, 0.0f});
    // Word +0x30 of the character's state data. NOTE: the meaning of the
    // three bits (30, 23 and 22) is not known.
    if (uint8_t* data = player->StateData(0)) {
        uint32_t word;
        std::memcpy(&word, data + 0x30, sizeof(word));
        word |= 0x40000000u | 0x00800000u | 0x00400000u;
        std::memcpy(data + 0x30, &word, sizeof(word));
    }
}

// @func 0x0003E280 BismarqueAI::StartPhase
void BismarqueAI::StartPhase()
{
    const BismarquePhase& current = pattern->phases[phase];
    if (character) {
        auto* body = static_cast<entity::ScriptedEntity*>(character);
        const float cap = phase == 0 ? float(g_bismarqueHealth) : g_bismarqueHealth * current.healthScale;
        body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));
        hud::SnapMeterA();
    }
    phaseTimer = g_bismarqueHealth * current.field_70;
    if (current.normal.count != 0) {
        phaseSpline = FindSplineDefByName(current.splineName);
        if (!phaseSpline)
            (void)ape::TempHexString(current.splineName);   // the release build's warning prints nothing
    }
    if (!effectScript)
        return;
    effectScript->SetStateAndUpdate(0xB454D2CAu);
    static const uint32_t kPhaseStates[3] = { 0x1C75088Du, 0x1E29E12Cu, 0x1FDEB9CBu };
    if (phase >= 0 && phase < 3)
        effectScript->SetStateAndUpdate(kPhaseStates[phase]);
}

// @func 0x000400D4 BismarqueAI::OnScriptCommand
void BismarqueAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    (void)arg1; (void)arg2; (void)value;
    // NOTE: the command names are not in the binary.
    switch (command) {
    case 0x2DAE1199u: SetState(0x1B); break;
    case 0xF3626E10u: SetState(0x19); break;
    case 0xDE321069u: SetState(0x1D); break;
    case 0xB9EDFAB5u: phase = 2; StartPhase(); break;
    case 0xB9EDFAB4u: phase = 1; StartPhase(); break;
    case 0xB9EDFAB3u: phase = 0; StartPhase(); break;
    default: break;
    }
}

// @func 0x000446A0 BismarqueAI::PlayStepClip
void BismarqueAI::PlayStepClip(int which)
{
    const BismarqueStep& step = CurrentSteps().steps[stepIndex];
    if (uint32_t(clipEntry) >= step.entryCount)
        return;
    const uint32_t clip = step.entries[clipEntry].clips[which];
    if (CharacterPlayClip(characterComp, clip))
        currentClip = clip;
}

// @func 0x0004038C BismarqueAI::ClearAttackRecords
void BismarqueAI::ClearAttackRecords()
{
    for (AttackRecord& record : attackRecords) {
        if (!record.field_14 && !record.field_10)
            continue;
        if (record.entity) {
            record.entity->Release(true);
            record.entity = nullptr;
        }
        if (!record.field_14)
            freeIds.PushBack(record.id);
    }
    attackRecords.Clear();
}

// @func 0x00048F48 BismarqueAI::FacingLockRadius
// NOTE: +0x4C ("turnRate" on the controller) scales the speed here.
float BismarqueAI::FacingLockRadius()
{
    const float remaining = (1.0f - entity->GetAnimProgress(0)) * entity->GetAnimDuration(0);
    ape::Matrix34 rest;
    entity->RootMotionDelta(rest, false, 0, remaining);
    const float speed = remaining > 0.0f ? rest.translation.z / remaining : 0.0f;
    return speed * CharacterLayerSpeed(characterComp, 0) * turnRate;
}

} // namespace ai
} // namespace levels
} // namespace sly

namespace sly {
namespace levels {
namespace ai {

// @func 0x0003F4E0 BismarqueAI::Detach
void BismarqueAI::Detach()
{
    for (CullHandle& cull : cullHandles) {
        entity::CullManagerRelease(cull.handle);
        cull.used = 0;
    }
    DropTarget();
    Entity* player = PlayerCharacter();
    if (player && player->HasTypeBit(1) && player->HasTypeBit(3))
        static_cast<entity::Character*>(player)->SetReference1AC(nullptr);
    UnregisterListener(entity, true);
    delete effectObject;
    effectObject = nullptr;
    for (ape::world::ApeObj*& marker : markers) {
        if (marker) {
            marker->Release();
            marker = nullptr;
        }
    }
    field_2B8 = 0;
    for (QteButton& button : qteButtons)
        ReleaseQteButton(button);
    qteButtons.Clear();
    ClearAttack();
    if (fightCamera) {
        ReleaseCameraMode(fightCamera);
        fightCamera = nullptr;
    }
    if (player && player->HasTypeBit(1))
        goals::PlayerTargeting29F428(false);
    AIController::Detach();
}

} // namespace ai
} // namespace levels
} // namespace sly

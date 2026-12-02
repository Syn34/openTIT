// openTIT - Ms Decibel boss behaviour (vtable 0x00B0EAF8), partial.
#include "sly/levels/ai/AIBehaviours.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"

#include "sly/levels/ai/AIHooks.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/WorldInterface.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/game/goals/JobManager.h"
#include "ape/core/ApeString.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/Entity.h"

#include <cmath>
#include <cstdio>

namespace sly {
namespace levels {
namespace ai {

namespace {
constexpr uint32_t kCmd_Phase3 = 0x0464F605u;   // NOTE: command names unknown
constexpr uint32_t kCmd_Phase8 = 0x8839CACDu;
constexpr int kPhase_Ground = 9;               // NOTE: the phase in which gravity applies
} // namespace

// @func 0x000575C4 MsDecibelAI::GetTargetPosition
ape::Vec3 MsDecibelAI::GetTargetPosition()
{
    return AIController::GetTargetPosition();
}

// @func 0x00057778 MsDecibelAI::GravitySpeed
float MsDecibelAI::GravitySpeed()
{
    if (phase == kPhase_Ground && state != 0x0B && state != 0x0A && state != 0x0C)
        return -10.0f;
    return 0.0f;
}

// @func 0x000577C0 MsDecibelAI::OnTauntChance
void MsDecibelAI::OnTauntChance()
{
    if (state == 0x13)
        SetState(0x15);
    else if (state == 0x0E)
        SetState(0x0F);
}

// @func 0x0005B964 MsDecibelAI::OnScriptCommand
void MsDecibelAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    (void)arg1; (void)arg2; (void)value;
    entity->SetActive(false);
    if (command == kCmd_Phase3)
        SetPhase(3);
    else if (command == kCmd_Phase8)
        SetPhase(8);
}

// @func 0x0005BB08 MsDecibelAI::Start
void MsDecibelAI::Start()
{
    started = true;
}

// @func 0x0005BA08 MsDecibelAI::SetSplineStretch
void MsDecibelAI::SetSplineStretch(uint32_t from, uint32_t to)
{
    stretchFrom = ape::world::FindObject(from, ape::world::kObjType_PointInstance);
    stretchTo = ape::world::FindObject(to, ape::world::kObjType_PointInstance);
    if (!spline)
        return;
    stretchStart = stretchFrom ? spline->FindClosestParam(stretchFrom->GetLocal().translation, nullptr, nullptr) : 0.0f;
    stretchEnd = stretchTo ? spline->FindClosestParam(stretchTo->GetLocal().translation, nullptr, nullptr) : 1.0f;
}

// TODO(0x00053A80 MsDecibelAI::SetPhase)
void MsDecibelAI::SetPhase(int newPhase)
{
    phase = newPhase;
}

// @func 0x000544B8 MsDecibelAI::CheckCounterAttack
void MsDecibelAI::CheckCounterAttack()
{
    if (state == 9 || state == 5 || state == 11 || state == 12)
        return;
    Entity* player = PlayerCharacter();
    if (!player)
        return;
    const float dx = player->transform.translation.x - Position().x;
    const float dz = player->transform.translation.z - Position().z;
    if (std::sqrt(dz * dz + dx * dx) >= g_msDecibelPlatformCounterAttackDist)
        return;
    if (counterAttacks > 0)
        --counterAttacks;
    SetState(9);
}

// @func 0x000542C0 MsDecibelAI::KeepPlayerOnPlatform
void MsDecibelAI::KeepPlayerOnPlatform()
{
    Entity* player = PlayerCharacter();
    if (!player)
        return;
    ape::Vec3 position = player->transform.translation;
    if (position.y < 42.0f) {
        position.y = 42.3f;
        ape::Matrix34 placed = player->transform;
        placed.translation = position;
        player->SetTransform(placed);
    }
    const bool counterState = (state >= 7 && state <= 8) || (state >= 13 && state <= 17);
    if (!counterState)
        return;
    const float dx = position.x - Position().x;
    const float dz = position.z - Position().z;
    if (std::sqrt(dx * dx + dz * dz) >= g_msDecibelPlatformCounterAttackDist)
        return;
    if (counterAttacks > 0)
        --counterAttacks;
    SetState(9);
}

// @func 0x000545E0 MsDecibelAI::UpdateShockWave
void MsDecibelAI::UpdateShockWave(float dt)
{
    Entity* player = PlayerCharacter();
    shockWaveRadius += dt * g_msDecibelFinalShockWaveSpeed;
    if (shockWaveRadius > g_msDecibelFinalShockWaveRange) {
        shockWaveActive = false;
        return;
    }
    // NOTE: the console reads the player without checking for one here.
    if (!player)
        return;
    // The ring runs on the platform: the stage height in phase 9, else just
    // above the current proxy point.
    const float ringY = phase == 9 ? 42.5f : InstancePosition(proxyPoint->object).y + 0.1f;
    const ape::Vec3& target = player->transform.translation;
    float dx = target.x - Position().x;
    float dz = target.z - Position().z;
    const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
    dx *= inv;
    dz *= inv;
    const float dy = target.y - ringY;
    if (!(dy > -0.5f) || !(dy < g_msDecibelFinalShockWaveHeight))
        return;
    const float rx = target.x - (Position().x + dx * shockWaveRadius);
    const float rz = target.z - (Position().z + dz * shockWaveRadius);
    if (!(rx * rx + rz * rz < g_msDecibelFinalShockWaveRadius * g_msDecibelFinalShockWaveRadius))
        return;
    entity::EntityHitRecord hit;
    hit.source = character;
    hit.reaction = 0x34F5E34Cu;
    hit.damageBits = 0;
    hit.flags = uint16_t(3u << 13);
    if (character && (character->classBits & 1))
        hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = { 0.0f, 1.0f, 0.0f, 0.0f };   // console global 0x01164B60
    hit.data.knock.amount = g_msDecibelFinalShockWaveDamage;
    hit.data.knock.knockback = 0.0f;
    static_cast<entity::ScriptedEntity*>(player)->OnHitCategory3(hit);
}

// @func 0x00054110 MsDecibelAI::SyncPhaseWithGoal
void MsDecibelAI::SyncPhaseWithGoal()
{
    const game::Goal* goal = game::GetJobManager()->trackedGoal;
    if (!goal)
        return;
    // NOTE: the goal names are not in the binary.
    int target = phase;
    switch (goal->nameHash) {
    case 0x28BD7B54u: target = 0; break;
    case 0x61EE7D6Eu: target = 1; break;
    case 0x9A087C42u: target = 2; break;
    case 0x85800157u: target = 3; break;
    case 0x9A087C43u: target = 4; break;
    case 0x3ECD0DB6u: target = 5; break;
    case 0xDBE13084u: target = 6; break;
    case 0x9A087C44u: target = 7; break;
    case 0x2A8029BBu: target = 8; break;
    case 0x9FBBC0E8u: target = 9; break;
    case 0xE7A66BC9u:
        if (state != 0x19)
            SetState(0x19);
        target = phase;
        break;
    default:
        break;
    }
    if (phase < target)
        SetPhase(target);
}

// @func 0x000575F0 MsDecibelAI::OnDamaged
void MsDecibelAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)kind;
    const bool open = state == 5 || (state == 12 && stateTime > 3.0f);
    if (!open || amount <= 0.0f)
        return;
    if (!(info->flags & 0x1000) || (info->flags >> 13) != 1)
        return;
    ++hitsTaken;
    if (phase != 9) {
        EntityDamage(character, amount, info->source, 0);
        hud::SnapMeterA();
    }
    flags1 |= 0x80;
    dodgeSide = (ape::g_gameRandom.seed & 1u) != 0;
    ape::RandomUnit(ape::g_gameRandom);
    if (info->hitSource) {
        const uint32_t side = info->hitSource->flags48 >> 30;
        if (side == 2)
            dodgeSide = true;
        else if (side == 1)
            dodgeSide = false;
    }
}

// @func 0x00052080 MsDecibelAI::GlassBlock::Bind
void MsDecibelAI::GlassBlock::Bind(int row, int column, int rowBase)
{
    char name[64];
    std::snprintf(name, sizeof name, "INST_GlassBlockA%d%d", row + rowBase + 1, column + 1);
    const uint32_t blockName = ape::HashNameNoCase(name);
    std::snprintf(name, sizeof name, "INST_GlassBlockArmA%d%d", row + rowBase + 1, column + 1);
    const uint32_t armName = ape::HashNameNoCase(name);
    block = entity::FindEntity(blockName);
    if (block)
        block->SetBusyFlag(true);
    arm = entity::FindEntity(armName);
    if (arm)
        arm->SetBusyFlag(true);
    if (block) {
        // NOTE: the console does not check the arm here.
        block->SetVisibilityDeferred(false, false);
        block->SetVisible(false, true, true, true);
        arm->SetVisibilityDeferred(false, false);
        arm->SetVisible(false, true, true, true);
    }
    state = 4;
}

// @func 0x00058848 MsDecibelAI::RaiseGlassBlocks
void MsDecibelAI::RaiseGlassBlocks()
{
    auto& set = glassBlocks[phase > 1 ? 1 : 0];
    for (auto& row : set) {
        for (GlassBlock& glass : row) {
            if (!glass.block)
                continue;
            glass.block->SetVisibilityDeferred(true, false);
            glass.block->SetVisible(true, true, true, true);
            glass.arm->SetVisibilityDeferred(true, false);
            glass.arm->SetVisible(true, true, true, true);
            glass.arm->SetScriptState(0x00000A9Bu);   // "Up"
            glass.arm->SetAnimElapsed(1.0f, true, 0);
            glass.state = 3;
            glass.timer = 0.5f;
        }
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

namespace sly {
namespace levels {
namespace ai {

// @func 0x000530B8 MsDecibelAI::Detach
void MsDecibelAI::Detach()
{
    constexpr uint32_t kScriptState_Detached = 0xB39ED94Du;   // NOTE: name unknown
    entity->SetScriptState(kScriptState_Detached);
    for (int i = 0; i < 5; ++i) {
        // NOTE: the console releases them without a null check (they are
        // always set there); the port skips missing ones.
        if (stageObjectsB[i])
            stageObjectsB[i]->Release();
        if (stageObjectsA[i])
            stageObjectsA[i]->Release();
    }
    for (Entity* spawn : spawned) {
        if (spawn)
            spawn->Release(true);
    }
    for (int i = 0; i < releasedCount; ++i)
        releasedOnDetach[i]->Release(false);
    releasedCount = 0;
    Entity* player = PlayerCharacter();
    if (player && player->HasTypeBit(1) && player->HasTypeBit(3))
        CharacterClearFlag2C6Bit6(player);
    if (fightCamera) {
        ReleaseCameraMode(fightCamera);
        fightCamera = nullptr;
    }
    if (field_1854 && field_1854->IsAlive())
        field_1854->Release(true);
    field_1854 = nullptr;
    if (AIManager* manager = GetAIManager())
        manager->listener = nullptr;
    field_1880 = 0;
    AIController::Detach();
}

} // namespace ai
} // namespace levels
} // namespace sly

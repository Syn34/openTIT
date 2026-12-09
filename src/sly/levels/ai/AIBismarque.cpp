// openTIT - Bismarque boss behaviour (vtable 0x00B0E888), partial.
#include "sly/levels/ai/AIBehaviours.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/game/Wind.h"
#include "sly/components/ComponentHooks.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/game/GameScripts.h"
#include "sly/game/ObjectHelpers.h"
#include "ape/world/ApeInstances.h"

#include "ape/world/ApeObj.h"
#include "ape/world/ApeDefTypes.h"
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
#include "sly/game/GameMath.h"
#include "sly/entity/GameCamera.h"
#include "sly/components/RadarComponent.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/ScriptedEntity.h"

#include "sly/physics/PhysicsWorld.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/game/FxManager.h"
#include "sly/game/FxEffects.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/EntityPartFrame.h"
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

// @func 0x0003F8B0 BismarqueAI::Update
void BismarqueAI::Update(float dt)
{
    AIController::Update(dt);
    if (blizzard) {
        ape::Matrix34 frame = character->transform;
        if (ape::Matrix34HasScale(1e-05f, frame))
            ape::Matrix34NormalizeAxes(frame);
        blizzard->SetTransform(frame);
        blizzard->Update(dt);
    }
    // Bismarque only ever fights the player.
    Entity* player = PlayerCharacter();
    if (target != player) {
        DropTarget();
        SetTarget(player);
    }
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

// @func 0x000443F8 BismarqueAI::PickTravelPoint
void BismarqueAI::PickTravelPoint()
{
    auto* spline = static_cast<ape::world::ApeSplineInstance*>(travelSpline);
    if (!spline)
        return;
    const float step = 0.5f / travelLength;
    uint32_t segment = 0;
    const float start = spline->FindClosestParam(transform.translation, &segment, nullptr);
    ape::Vec3 best;
    ape::Vec3 tangent;
    spline->Evaluate(start, best, tangent, segment, false);
    // NOTE: the score to beat stays the starting point's.
    const float startScore = ScoreTargetPoint(best, tangent);
    float ahead = start;
    float behind = start;
    for (int i = 0; i < 16; ++i) {
        ape::Vec3 point;
        ahead += step;
        if (ahead >= 1.0f)
            ahead -= 1.0f;
        spline->Evaluate(ahead, point, tangent, segment, false);
        if (startScore < ScoreTargetPoint(point, tangent))
            best = point;
        behind -= step;
        if (behind < 0.0f)
            behind += 1.0f;
        spline->Evaluate(behind, point, tangent, segment, false);
        if (startScore < ScoreTargetPoint(point, tangent))
            best = point;
    }
    field_240 = tangent;
    homePosition = best;
    if ((flags0 & kF0_NavMoving) && navAgent) {
        NavAgentRequestGoal(navAgent, homePosition);
        homePosition = NavAgentGoal(navAgent);
    }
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
    altBarriers.Clear();
    thrownBarriers.Clear();
}

// @func 0x007353C8 BismarqueAI::PredictPlayerPosition
ape::Vec3 BismarqueAI::PredictPlayerPosition(float dt) const
{
    Entity* player = PlayerCharacter();
    ape::Vec3 at = (player && player->HasTypeBit(1)) ? player->transform.translation : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    if (dt > 0.0f)
        at = {at.x + field_210.x * dt, at.y + field_210.y * dt, at.z + field_210.z * dt, at.pad};
    return at;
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

// @func 0x000460A0 BismarqueAI::BeatdownPunch
void BismarqueAI::BeatdownPunch(float dt, bool forced)
{
    constexpr uint32_t kClip_PunchRight = 0x70B11DC9u;   // NOTE: clip names unknown
    constexpr uint32_t kClip_PunchLeft = 0x24A8169Au;
    constexpr uint32_t kCommand_Idle = 0x9EA78345u;
    Entity* player = PlayerCharacter();
    const bool punchPressed = (Pad0ButtonsDown() & 0x30u) != 0;
    punchCooldown -= dt;
    if (!forced && !(punchPressed && punchCooldown <= 0.0f))
        return;

    const bool left = (field_308 & kBeat_LeftSide) != 0;
    const uint32_t clip = left ? kClip_PunchLeft : kClip_PunchRight;
    if (CharacterPlayClip(characterComp, clip))
        currentClip = clip;
    if (auto* playerAI = player ? dynamic_cast<AIController*>(player->listener) : nullptr)
        playerAI->OnScriptCommand(kCommand_Idle, left ? 0x202272F9u : 0xE4824D4Au, 0, 0.0f);
    field_308 ^= kBeat_LeftSide;
    punchCooldown = g_bismarqueBeatdownPunchCooldownTimeMax;

    if (!(field_308 & kBeat_Looted) && !forced) {
        // The first punch knocks the health loot out of him.
        field_308 |= kBeat_Looted;
        ThrowCollectibleParams loot;
        InitThrowCollectibleParams(loot);
        const float* offset = g_bismarqueHealthSpawnOffset.Get();
        loot.offset = {offset[0], offset[1], offset[2], 0.0f};
        loot.spawner = AsWorldObject(character);
        // NOTE: the top byte of the player's flag word, read as its index.
        loot.playerIndex = int8_t(player->flags >> 24);
        loot.flag2D = true;
        loot.flag2E = true;
        ThrowCollectibles(loot);
    }
    beatdownPuncher = player;
    beatdownDamage = forced ? 1000.0f : g_bismarqueBeatdownSmackDamage;
    field_308 |= kBeat_Landed;
    if (effectScript)
        effectScript->SetStateAndUpdate(0x8178FFDCu);
}

// @func 0x00043BC0 BismarqueAI::StartQteRound
void BismarqueAI::StartQteRound()
{
    // The buttons still out leave towards the end of the bar.
    const int oldCount = int(qteButtons.Count());
    for (int i = 0; i < oldCount; ++i) {
        QteButton& button = qteButtons[i];
        button.interpTime = g_bismarqueQTEButtonToGrizzOutroInterpTimeMax;
        button.delay = g_bismarqueQTEButtonToGrizzOutroDelayTimeMax * float(oldCount - i - 1);
        const ape::Vec3& at = button.object->GetWorld().translation;
        button.position = {at.x, at.y, at.z, button.position.pad};
        button.target = {at.x + g_bismarqueQTEButtonToGrizzEndXOffset, at.y, at.z, button.target.pad};
        button.done = true;
    }
    field_2B8 = 0;
    SetQteTriggersEnabled(true, false);
    if (effectScript)
        effectScript->SetStateAndUpdate(0x8C0A3A7Eu);
    qteHudState = 4;
    qteSetCount = 0;

    if (pattern) {
        const BismarquePhase& current = pattern->phases[phase];
        qteSetCount = current.field_0C;
        const auto* set = qteSetCount ? static_cast<const QtePatternSet*>(current.qteSets[qteSet]) : nullptr;
        if (set && set->count) {
            const QteKeyList* keys = set->patterns[ape::RandomInt(ape::g_gameRandom, 0, set->count - 1)];
            for (uint32_t k = 0; k < keys->count; ++k) {
                const QteKey& key = keys->keys[k];
                // Template and locator name by the button's kind.
                static const uint32_t kLocators[4] = {0x78C44B5Du, 0xADAA869Eu, 0xA52B5E59u, 0x814373A2u};
                static const int kTemplates[4] = {3, 1, 2, 0};
                if (key.kind > 3)
                    continue;
                ape::world::ApeObj* source = qteTemplates[kTemplates[key.kind]];
                if (!source || !anchors[0] || !anchors[1])
                    continue;
                QteButton button{};
                button.key = &key;
                button.object = source->Clone(5);
                button.locator = FindInHierarchy(button.object, kLocators[key.kind]);
                button.locatorZ = button.locator->GetLocal().translation.z;
                button.script = StartObjectScript(0x4838D5DCu, components::WorldObjectScriptRef(button.object), 0, true);
                ape::world::AddToDynamicObjects(button.object, true);
                if (ape::ApeAnimScriptInstance* script = button.script) {
                    script->SetRemoveWhenFinished(false);   // NOTE: flag 0x200 of +0x88 cleared
                    auto setInt = [script](uint32_t name, int32_t value) {
                        ape::ApeAnimScriptVar* var = script->FindVar(name);
                        if (var && var->GetType() == ape::AnimScriptVarType::Int)
                            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(value);
                    };
                    setInt(0x3257B96Cu, int32_t(key.kind));
                    setInt(0x71FE8003u, key.field_10 != 0);
                    script->Update(0.0f);
                }
                qteButtons.PushBack(button);
            }
        }
    }

    SetMarkersVisible(true, false);
    UpdateMarkers();
    RestartQteButtons(oldCount);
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

namespace {
constexpr uint32_t kCmd_Idle = 0x002237D4u;            // "Idle"
constexpr uint32_t kScript_QteGameEnd = 0x10853AC7u;   // NOTE: effect script state names unknown
constexpr uint32_t kScript_QteFailEnd = 0x8EE99063u;
constexpr uint32_t kHudClip_QteClose = 0x2DBFDC05u;
constexpr int kState_QteGame = 25;
constexpr int kState_QteFail = 27;

// The player character (type bits 1 and 3) gets its own controller back
// and its AI is told to idle.
void ReturnPlayerControl(Entity* player)
{
    if (!player)
        return;
    if (player->listener)
        static_cast<AIController*>(player->listener)->OnScriptCommand(kCmd_Idle, 0, 0, 0.0f);
    auto* character = static_cast<entity::Character*>(player);
    if (character->field_17C)
        character->field_17C->SetOption(false);
    character->field_17C = character->controller;
    if (entity::EntityComponent* controller = character->controller) {
        controller->SetOption(true);
        controller->ResetState();
    }
}
} // namespace

// @func 0x00048750 BismarqueAI::ExitState
void BismarqueAI::ExitState()
{
    Entity* player = PlayerCharacter();
    if (player && !(player->HasTypeBit(1) && player->HasTypeBit(3)))
        player = nullptr;

    switch (state) {
    case kState_QteFail:
        if (effectScript)
            effectScript->SetStateAndUpdate(kScript_QteFailEnd);
        ReturnPlayerControl(player);
        break;
    case kState_QteGame:
        if (effectScript)
            effectScript->SetStateAndUpdate(kScript_QteGameEnd);
        ReturnPlayerControl(player);
        if (qteHud) {
            if (qteHudState == 2 || qteHudState == 3)
                qteHud->SetStateAnim(4, kHudClip_QteClose, false);
            qteHud->Show(false, true, false);
        }
        qteHudState = 0;
        SetQteTriggersEnabled(false, false);
        SetMarkersVisible(false, false);
        field_2B8 = 0;
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        for (QteButton& button : qteButtons)
            ReleaseQteButton(button);
        qteButtons.Clear();
        if (qteEndTrigger)
            entity::TriggerSetEnabled(qteEndTrigger, true);
        if (player) {
            goals::PlayerTargeting29F428(false);
            player->classBits |= 1;
        }
        break;
    case 20:
    case 18:
    case 13:
    case 3:
    case 0:
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        break;
    default:
        break;
    }
}

void BismarqueAI::EndStep()
{
    flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
    AdvanceStep();
}

void BismarqueAI::TakeNextTravelSpline()
{
    travelLength = 0.0f;
    travelSpline = nextTravelSpline;
    if (nextTravelSpline) {
        auto* def = static_cast<ape::world::ApeSplineDef*>(nextTravelSpline->GetDef());
        travelLength = def ? def->m_spline.GetLength() : 0.0f;
    }
}

// @func 0x00042E30 BismarqueAI::ChooseState
void BismarqueAI::ChooseState()
{
    constexpr uint32_t kClip_QteGame = 0x04B4B51Au;      // NOTE: clip name unknown
    constexpr uint32_t kScript_StepsRestart = 0xB454D2CAu;
    if (characterComp && !CharacterClipFinished(characterComp))
        return;

    switch (state) {
    case 1:
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        counterCooldown = g_bismarqueCounterAttackDelayTimeMax;
        SetState(0);
        break;
    case 2:
        SetState(3);
        break;
    case 5:
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        SetState(6);
        break;
    case 6:
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        SetState(7);
        break;
    case 7:
        TakeNextTravelSpline();
        EndStep();
        break;
    case 9:
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        SetState(0x0A);
        break;
    case 0x0A:
        flags0 &= uint8_t(~(0x04 | kF0_NavMoving));
        SetState(0x0B);
        break;
    case 0x0B:
        // The next clip set of the step, or the step ends.
        ++clipEntry;
        if (pattern && uint32_t(clipEntry) < CurrentStep().entryCount) {
            SetState(9);
        } else {
            TakeNextTravelSpline();
            EndStep();
        }
        break;
    case 0x0C:
        SetState(0x0D);
        break;
    case 0x10:
    case 0x1F:
        EndStep();
        break;
    case 0x11:
        SetState(0x12);
        break;
    case 0x13:
        SetState(0x14);
        break;
    case 0x15:
        // Root motion stops moving and turning the character.
        if (character) {
            character->rootMotionScale = {0.0f, 0.0f, 0.0f, character->rootMotionScale.pad};
            character->rootMotionWeight = 0.0f;
            character->flags2 |= entity::kEnt2_RootMotionDamped;
        }
        SetState(0x16);
        break;
    case 0x16:
        break;
    case 0x19:
        PlayClip(kClip_QteGame);
        break;
    case 0x24:
        SetState(0x25);
        break;
    case 0x26:
        if (effectScript)
            effectScript->SetStateAndUpdate(kScript_StepsRestart);
        stepIndex = 0;
        EnterStepState();
        break;
    case 0x27:
        SetState(0x28);
        break;
    case 4:
    case 0x0E:
    case 0x0F:
    case 0x21:
    case 0x22:
    case 0x23:
    case 0x28:
        AdvanceStep();
        break;
    default:
        CharacterResetClipLoops(characterComp);
        break;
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
        if (!record.field_14 && !record.spawner)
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

// @func 0x000404E0 BismarqueAI::SpawnStalactiteMarkers
void BismarqueAI::SpawnStalactiteMarkers()
{
    if (!pattern)
        return;
    Entity* player = PlayerCharacter();
    const ape::Vec3 playerAt =
        (player && player->HasTypeBit(1)) ? player->transform.translation : ape::world::kWorldZero;
    const uint32_t count = pattern->phases[phase].stalactiteCount;
    for (uint32_t n = 0; n < count; ++n) {
        // The free spawner nearest the player.
        int best = -1;
        float bestDistSq = 3.40282e+38f;
        for (size_t i = 0; i < freeIds.Count(); ++i) {
            Spawner* spawner = spawners[freeIds[i]];
            if (!spawner)
                continue;
            const ape::Vec3 at = SpawnerTransform(spawner).translation;
            const float dx = playerAt.x - at.x, dy = playerAt.y - at.y, dz = playerAt.z - at.z;
            const float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                best = int(i);
            }
        }
        if (best < 0)
            continue;

        const uint32_t id = freeIds[best];
        Spawner* spawner = spawners[id];
        // The marker goes on the ground below the spawner.
        Entity* marker = nullptr;
        if (entity::EntityDef* markerDef = spawnDefs[1]) {
            ape::Matrix34 frame = ape::world::kWorldIdentity;
            frame.translation = SpawnerTransform(spawner).translation;
            frame.translation.y -= float(g_bismarqueStalactiteGroundOffset);
            entity::EntityPlacement placement(markerDef->name, markerDef, nullptr, frame,
                                              ape::world::kWorldUnitScale, true, false, 0);
            marker = markerDef->Spawn(&placement);
        }
        if (marker) {
            const float* scale = g_bismarqueStalactiteGroundMarkerScale.Get();
            marker->SetScale(ape::Vec3{scale[0], scale[1], scale[2], 0.0f}, true);
            if (auto* object = static_cast<ape::world::ApeRenderObj*>(marker->object)) {
                const ape::xml::Color8 color = g_bismarqueStalactiteGroundMarkerColorStart.Get();
                std::memcpy(object->m_color, &color, sizeof(object->m_color));
            }
        }
        // Take the spawner slot (the last free id fills the gap).
        freeIds.RemoveAtSwap(size_t(best));

        AttackRecord record{};
        record.field_00 = ape::world::kWorldZero;
        record.spawner = spawner;
        record.entity = marker;
        record.id = id;
        attackRecords.PushBack(record);
    }
}

// @func 0x00041314 BismarqueAI::StartBarrierAttack
void BismarqueAI::StartBarrierAttack()
{
    pendingBarriers.Clear();
    altBarriers.Clear();
    thrownBarriers.Clear();
    stepIndex = 0;
    if (field_200) {
        field_200->Release(true);
        field_200 = nullptr;
    }
    const BismarquePhase& current = pattern->phases[phase];
    entity::EntityDef* attackDef = attackDefs[0];
    if (!attackDef)
        return;

    // The attack entity: Bismarque's frame (the playfield centre's when there
    // is one), raised by the barrier offset.
    ape::Matrix34 frame = playfieldCentre ? playfieldCentre->GetLocal() : transform;
    frame.translation = transform.translation;
    frame.translation.y += float(g_bismarqueIceBarrierYOffset);
    {
        entity::EntityPlacement placement("FromTarget", attackDef, nullptr, frame, ape::world::kWorldUnitScale,
                                          true, false, 0);
        placement.field_88 = field_230;
        field_200 = SpawnFromDef(attackDef, placement);
    }
    if (field_200) {
        if (field_200->object)
            field_200->object->UpdateWorld(false, false);
        // A barrier at every part; the parts the phase lists get the
        // alternative barrier.
        for (uint16_t i = 0; i < pattern->barrierParts.count; ++i) {
            const uint32_t part = pattern->barrierParts.items[i];
            bool alternative = false;
            for (uint16_t k = 0; k < current.altBarrierParts.count; ++k) {
                if (reinterpret_cast<const uint32_t*>(current.altBarrierParts.steps)[k] == part) {
                    alternative = true;
                    break;
                }
            }
            entity::EntityDef* def = alternative ? attackDefs[2] : attackDefs[1];
            if (!def)
                continue;
            const ape::Matrix34 at =
                EntityPartFrame(field_200, part, ape::world::kWorldZero, ape::world::kWorldZero,
                                ape::Quat{0.0f, 0.0f, 0.0f, 1.0f});
            entity::EntityPlacement placement("FromTarget", def, nullptr, at, ape::world::kWorldUnitScale, true,
                                              false, 0);
            placement.field_88 = field_230;
            Entity* barrier = SpawnFromDef(def, placement);
            if (!barrier)
                continue;
            if (alternative)
                altBarriers.PushBack(barrier);
            pendingBarriers.PushBack(barrier);
        }
    }
    RepelPlayer();
    EnterStepState();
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
    for (uint32_t& trail : footTrails) {
        if (game::FxManager* fx = game::GetFxManager())
            fx->StopEffect(trail);
        trail &= 0xFFFF0000u;
    }
    DropTarget();
    Entity* player = PlayerCharacter();
    if (player && player->HasTypeBit(1) && player->HasTypeBit(3))
        static_cast<entity::Character*>(player)->SetReference1AC(nullptr);
    UnregisterListener(entity, true);
    delete blizzard;
    blizzard = nullptr;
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

namespace sly {
namespace levels {
namespace ai {

namespace {
// Listener groups of the fight.
constexpr uint32_t kListen_Game = 0x846BF162u;
constexpr uint32_t kListen_Bismarque = 0xD765879Au;
constexpr uint32_t kPoint_PlayfieldCentre = 0x075A938Bu;
constexpr uint32_t kHudContext_Bismarque = 0x869F408Fu;
constexpr uint32_t kHud_QteGame = 0x82E4A579u;
constexpr uint32_t kGeom_MarkerA = 0x8C6DAA6Fu;
constexpr uint32_t kGeom_MarkerB = 0xF1D6E7EBu;
constexpr uint32_t kHud_AnchorA = 0x3F5208CCu;
constexpr uint32_t kHud_AnchorB = 0xCF6FD02Cu;
// The QTE button templates, by key kind 0..3.
constexpr uint32_t kGeom_QteTemplates[4] = {0x39D56C70u, 0x39D56C6Cu, 0x39D56C67u, 0x39D56C6Bu};
constexpr uint32_t kEntity_QteTriggerA = 0xDAA26238u;
constexpr uint32_t kEntity_QteTriggerB = 0xDAA26237u;
constexpr uint32_t kEntity_QteEndTrigger = 0x431E9133u;
constexpr uint32_t kSpawnDefNames[3] = {0x3F039EACu, 0x28CF76CCu, 0xF393A4E2u};
constexpr uint32_t kHandBones[2] = {0x7BF1ACBBu, 0x7BF1ACC1u};
constexpr uint32_t kCutsceneLibrary = 0x7719A548u;
constexpr uint32_t kCutscene_ToBeatdown = 0x141B942Bu;
constexpr uint32_t kCutscene_ToBeatdownFinal = 0x1F5E180Bu;
constexpr int kState_Minigame = 0x17;
constexpr int kState_Beatdown = 0x1A;
// Trigger entities carry entity type bit 23 (the end trigger bit 24).
constexpr int kTypeBit_QteTrigger = 23;
constexpr int kTypeBit_EndTrigger = 24;

// A hidden copy (with its children) of a level geometry instance, kept up
// to date with the dynamic objects; the original is hidden.
ape::world::ApeObj* CloneHiddenGeometry(uint32_t nameHash)
{
    ape::world::ApeObj* original = ape::world::FindInstance(nameHash, 0);
    if (!original)
        return nullptr;
    original->SetVisible(false, true);
    ape::world::ApeObj* copy = original->Clone(ape::world::kClone_Children | 0x04u);
    if (copy)
        ape::world::AddToDynamicObjects(copy, true);
    return copy;
}
// A level geometry instance, hidden.
ape::world::ApeObj* FindHiddenGeometry(uint32_t nameHash)
{
    ape::world::ApeObj* object = ape::world::FindInstance(nameHash, 0);
    if (object)
        object->SetVisible(false, true);
    return object;
}
Entity* FindTypedEntity(uint32_t nameHash, int typeBit)
{
    Entity* found = entity::FindEntity(nameHash);
    return found && found->HasTypeBit(typeBit) ? found : nullptr;
}
} // namespace

// @func 0x0003E4D8 BismarqueAI::Attach
void BismarqueAI::Attach(Entity* attached)
{
    AIController::Attach(attached);
    EntitySetEngaged(entity, true);
    AnimControllerSetEngaged(entity, true);
    RegisterListener(entity, kListen_Game, true);
    RegisterListener(entity, kListen_Bismarque, true);

    auto* body = static_cast<entity::ScriptedEntity*>(character);
    body->maxHealth = g_bismarqueHealth;
    body->health = std::fmax(float(g_bismarqueHealth), 0.0f);

    playfieldCentre = ape::world::FindObject(kPoint_PlayfieldCentre, ape::world::kObjType_PointInstance);
    CreateNavAgent();
    hud::SetContext(character, kHudContext_Bismarque);

    // The blizzard blows towards Bismarque; it starts off.
    WindFieldDesc wind;
    wind.name = 0;
    wind.kind = 2;
    ape::Matrix34FromTranslation(wind.frame, {0.0f, 0.0f, 0.0f, 0.0f});
    wind.strength = g_bismarqueWindStrength;
    wind.rampUp = g_bismarqueWindRampUp;
    wind.rampDown = g_bismarqueWindRampDown;
    wind.field_5C = 0.0f;
    wind.airDampeningTime = g_bismarqueWindAirDampeningTime;
    wind.airDampeningPercent = g_bismarqueWindAirDampeningPercent;
    wind.field_68 = true;
    blizzard = new WindSystem(wind);
    blizzard->SetEnabled(false);

    EntityComponent* patternComponent = character->GetComponent0D();
    pattern = (patternComponent && patternComponent->type == BismarquePattern::kComponentType)
                  ? static_cast<const BismarquePattern*>(patternComponent)
                  : nullptr;
    fxComponent = character->GetComponent(entity::kComp_17);
    effectScript = static_cast<ape::ApeAnimScriptInstance*>(character->GetAnimScript());
    for (int i = 0; i < 3; ++i)
        spawnDefs[i] = entity::FindEntityDef(kSpawnDefNames[i]);
    field_230 = NewCollisionSystemGroup();

    if (pattern) {
        // The spawners the attacks draw from, all free to begin with.
        for (uint16_t i = 0; i < pattern->spawnerNames.count; ++i) {
            const uint32_t name = pattern->spawnerNames.items[i];
            if (!name)
                continue;
            auto* spawner = static_cast<Spawner*>(FindSpawnerByName(name));
            freeIds.PushBack(spawners.Count());
            spawners.PushBack(spawner);
        }
        nextTravelSpline = FindLevelSplineInstance(pattern->travelSplineName);
        for (int i = 0; i < 3; ++i)
            attackDefs[i] = entity::FindEntityDef(pattern->attackDefNames[i]);
        TakeNextTravelSpline();
        for (uint16_t i = 0; i < pattern->retreatPoints.count; ++i) {
            const BismarquePattern::RetreatPointNames& names = pattern->retreatPoints.items[i];
            if (!names.point || !names.partner)
                continue;
            ape::world::ApeObj* point = ape::world::FindObject(names.point, ape::world::kObjType_PointInstance);
            ape::world::ApeObj* partner = ape::world::FindObject(names.partner, ape::world::kObjType_PointInstance);
            if (point && partner)
                retreatPoints.PushBack({point, partner});
        }
    }

    // The QTE game: its HUD element with the two anchors, the ground
    // markers and the button templates.
    qteHud = hud::Find(kHud_QteGame);
    if (qteHud) {
        markers[0] = CloneHiddenGeometry(kGeom_MarkerA);
        markers[1] = CloneHiddenGeometry(kGeom_MarkerB);
        anchors[0] = FindInHierarchy(qteHud->object, kHud_AnchorA);
        anchors[1] = FindInHierarchy(qteHud->object, kHud_AnchorB);
        for (int kind = 0; kind < 4; ++kind)
            qteTemplates[kind] = FindHiddenGeometry(kGeom_QteTemplates[kind]);
    }
    qteTriggers[0] = FindTypedEntity(kEntity_QteTriggerA, kTypeBit_QteTrigger);
    qteTriggers[1] = FindTypedEntity(kEntity_QteTriggerB, kTypeBit_QteTrigger);
    // NOTE: the console also clears the "players only" flag of both triggers
    // (TriggerBase word +0x19C bit 30) and bit 28 of their word +0x1B4 (a
    // trigger subclass field); the port leaves the trigger flags alone.
    qteEndTrigger = FindTypedEntity(kEntity_QteEndTrigger, kTypeBit_EndTrigger);

    // The strafe camera keeps the player and Bismarque in view.
    Entity* player = PlayerCharacter();
    if (!fightCamera) {
        Entity* subject = (player && player->HasTypeBit(1) && player->HasTypeBit(3)) ? player : nullptr;
        fightCamera = new camera::StrafeCameraMode(transform.translation.y, g_game->camera, subject, character);
        g_game->camera->PushMode(-1.0f, fightCamera, false);
    }
    if (player && player->HasTypeBit(1)) {
        if (auto* radar = static_cast<components::RadarComponent*>(entity::EntityTargeting(player)))
            radar->ignoreEntities = true;
    }

    StartPhase();
    if (g_bismarqueDebugToBeatdownFinalState) {
        g_game->QueueCutscene(kCutscene_ToBeatdownFinal, kCutsceneLibrary, true, nullptr, 0, 0, nullptr, false,
                              false, false);
        SetState(kState_Beatdown);
    } else if (g_bismarqueDebugToBeatdownState) {
        g_game->QueueCutscene(kCutscene_ToBeatdown, kCutsceneLibrary, true, nullptr, 0, 0, nullptr, false, false,
                              false);
        SetState(kState_Beatdown);
    } else if (g_bismarqueDebugToMinigameState) {
        SetState(kState_Minigame);
    } else {
        stepIndex = 0;
        EnterStepState();
    }
    for (int i = 0; i < 2; ++i) {
        footTrails[i] &= 0xFFFF0000u;
        bones[i] = character->FindBone(kHandBones[i]);
    }
}

// @func 0x00048D30 BismarqueAI::OnContact
void BismarqueAI::OnContact(physics::ContactPointEvent& event)
{
    constexpr uint32_t kLayer_Player = 8;
    constexpr uint32_t kLayer_Static = 1, kLayer_StaticB = 0x17;
    entity::EntityComponent* physicsComponent = character ? character->GetComponent00() : nullptr;
    const physics::Body* mine =
        physicsComponent ? static_cast<components::PhysicsComponent*>(physicsComponent)->body : nullptr;
    // The other body, and the contact normal seen from it.
    const physics::Body* other = event.bodies[0];
    float normalY = event.normal.y;
    if (event.bodies[0] == mine)
        other = event.bodies[1];
    else
        normalY = -normalY;
    const uint32_t layer = other ? physics::FilterLayer(other->FilterInfo()) : 0;
    if (layer == kLayer_Player && state > 12 && state <= 14)
        event.disabled = true;
    if ((layer == kLayer_Static || layer == kLayer_StaticB) && std::fabs(normalY) < 0.5f) {
        if (state == 3)
            SetState(4);
        else if (state == 13)
            SetState(14);
    }
}

namespace {
constexpr int kState_PhaseWon = 0x1B;      // NOTE: names from the transitions
constexpr int kState_NextPhase = 0x1C;
constexpr int kState_FightWon = 0x1E;
constexpr uint32_t kPhaseScript_Phase0 = 0x648476DAu;
constexpr uint32_t kPhaseScript_Phase1 = 0xB52E54DBu;
constexpr uint32_t kPhaseScript_Phase2 = 0x05D832DCu;
constexpr uint32_t kEvent_BeatdownDone = 0x95A9D9BAu;
constexpr uint32_t kTrailTexture = 0x54A4C219u;
} // namespace

// @func 0x0003FAE8 BismarqueAI::TickEntity
void BismarqueAI::TickEntity(float dt)
{
    (void)dt;
    auto* meterA = static_cast<hud::HudMeter*>(hud::Hud().meterA);
    auto* meterB = static_cast<hud::HudMeter*>(hud::Hud().meterB);
    const bool hideMeters = state == 0x17 || state == 0x18 || state == 0x19;
    for (hud::HudMeter* meter : {meterB, meterA}) {
        if (!meter)
            continue;
        if (hideMeters)
            meter->Hide();
        else
            meter->Show();
    }

    if (hitQueued) {
        hitQueued = false;
        auto* body = static_cast<entity::ScriptedEntity*>(character);
        float amount = queuedHitAmount;
        const bool phaseOver = body->health - amount <= phaseHealthThreshold;
        if (phaseOver)
            amount = body->health - phaseHealthThreshold;
        body->Damage(amount, queuedHitSource, 0);
        hud::SnapMeterA();
        if (phaseOver && state == kState_PhaseWon) {
            switch (phase) {
            case 0:
                if (phaseScript)
                    phaseScript->SetStateAndUpdate(kPhaseScript_Phase0);
                break;
            case 1:
                if (phaseScript)
                    phaseScript->SetStateAndUpdate(kPhaseScript_Phase1);
                break;
            case 2: {
                if (phaseScript)
                    phaseScript->SetStateAndUpdate(kPhaseScript_Phase2);
                GameEvent event{};
                InitEvent1C(event, kEvent_BeatdownDone, 0, 0);
                g_game->RecordEvent(0xFFFFFFFFu, event);
                break;
            }
            default:
                break;
            }
            SetState(phase < 2 ? kState_NextPhase : kState_FightWon);
        }
    }

    // The foot trails: on while the foot is within WorldIcePosThreshold of
    // the ice level, two edge points Width apart around the foot's offset.
    game::FxManager* fx = game::GetFxManager();
    for (int i = 0; i < 2; ++i) {
        game::FxEffect** found = fx ? fx->effects.Get(footTrails[i]) : nullptr;
        auto* trail = found ? static_cast<game::FxTrailEffect*>(*found) : nullptr;
        const ape::Matrix34 foot = character->BoneTransform(bones[i], true, true);
        const bool onIce = g_bismarqueFootTrailEnable &&
                           std::fabs(g_bismarqueFootTrailWorldIcePos - foot.translation.y) <
                               g_bismarqueFootTrailWorldIcePosThreshold;
        if (!onIce) {
            if (trail) {
                trail->Detach();
                footTrails[i] &= 0xFFFF0000u;
            }
            continue;
        }
        const float* offset = i == 0 ? g_bismarqueFootTrailOffsetLeft.Get() : g_bismarqueFootTrailOffsetRight.Get();
        const float halfWidth = g_bismarqueFootTrailWidth * 0.5f;
        const ape::Vec3 inner = {offset[0] - halfWidth, offset[1], offset[2], 0.0f};
        const ape::Vec3 outer = {offset[0] + halfWidth, offset[1], offset[2], 0.0f};
        if (trail) {
            trail->offsets[0] = inner;
            trail->offsets[1] = outer;
            continue;
        }
        game::FxTrailDesc desc;
        desc.kind = game::kFx_Trail;
        desc.timeScale = 1.0f;
        desc.object = character->object;
        desc.length = g_bismarqueFootTrailLength;
        desc.lifetime = -1.0f;
        desc.texture = kTrailTexture;
        desc.wrap = 1.0f;
        const ape::xml::Color8 color = g_bismarqueFootTrailColor.Get();
        desc.color[0] = color.r;
        desc.color[1] = color.g;
        desc.color[2] = color.b;
        desc.color[3] = color.a;
        desc.blendMode = 3;
        desc.bones[0] = desc.bones[1] = 0;
        desc.offsets[0] = inner;
        desc.offsets[1] = outer;
        desc.alphaSpeed = g_bismarqueFootTrailAlphaSpeed;
        desc.pointAccelMax = -1.0f;
        desc.fadeTime = 0.0f;
        desc.frameRate = g_bismarqueFootTrailFPS;
        desc.strips = 1;
        if (fx)
            fx->Play(desc, &footTrails[i]);
    }
}

} // namespace ai
} // namespace levels
} // namespace sly

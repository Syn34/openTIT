// openTIT - Ms Decibel boss behaviour (vtable 0x00B0EAF8), partial.
#include "sly/levels/ai/AIBehaviours.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"

#include "sly/levels/ai/AIHooks.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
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
#include "sly/entity/EntityDef.h"

#include "sly/game/SlyGame.h"
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/spline/ApeSpline.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/game/SplineKinds.h"
#include "sly/components/RadarComponent.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/game/SlyGameRender.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/hud/HudHooks.h"
#include "agl/AglResources.h"
#include "agl/AglSceneDraw.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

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

namespace {
constexpr uint32_t kBone_LaneRoot = 0x047052BEu;        // NOTE: bone name unknown
constexpr int kLaneBones = 37;
constexpr float kLaneOffsets[5] = {-2.0f, -4.0f, 0.0f, 4.0f, 8.0f};
constexpr uint32_t kScriptState_Rig1 = 0x8839CACCu;     // NOTE: names unknown
constexpr uint32_t kScriptState_Rig2 = 0x8839CACDu;
} // namespace

// @func 0x000533A0 MsDecibelAI::BuildLaneSplines
void MsDecibelAI::BuildLaneSplines()
{
    if (!laneRig || !laneRig->object)
        return;
    const ape::Matrix34& rigFrame = laneRig->transform;
    for (int lane = 0; lane < 5; ++lane) {
        ape::world::ApeSkeleton* skeleton = laneRig->object->GetSkeleton();
        ape::world::ApeSplineDef* def = stageObjectsA[lane];
        if (!skeleton || !def)
            continue;
        const int root = skeleton->FindBone(kBone_LaneRoot);
        ape::SplinePoint* points = def->m_spline.GetPoints();
        ape::Vec3 previous = {0.0f, 0.0f, 0.0f, 0.0f};   // console global 0x01164B40
        float length = 0.0f;
        for (int i = 0; i < kLaneBones; ++i) {
            // The rig's bones from the far end of the chain to its root.
            ape::Matrix34 bone = laneRig->object->GetSkeleton()->model[root + (kLaneBones - 1) - i];
            ape::Matrix34PostMultiply(bone, rigFrame);
            ape::SplinePoint& point = points[i];
            point.position = {bone.translation.x + bone.xAxis.x * kLaneOffsets[lane] + bone.yAxis.x * 0.2f,
                              bone.translation.y + bone.xAxis.y * kLaneOffsets[lane] + bone.yAxis.y * 0.2f,
                              bone.translation.z + bone.xAxis.z * kLaneOffsets[lane] + bone.yAxis.z * 0.2f, 0.0f};
            float step = 0.0f;
            if (i > 0) {
                ape::Vec3 d;
                ape::Vec3Sub(d, point.position, previous);
                step = ape::Vec3Length(d);
            }
            length += step;
            previous = point.position;
            const float handle = step / 3.0f;
            point.inTangent = {bone.zAxis.x * handle, bone.zAxis.y * handle, bone.zAxis.z * handle, 0.0f};
            point.outTangent = {-bone.zAxis.x * handle, -bone.zAxis.y * handle, -bone.zAxis.z * handle, 0.0f};
        }
        def->UpdateBounds(false);
        def->m_spline.SetLength(length);
    }
}

// @func 0x00053A80 MsDecibelAI::SetPhase
void MsDecibelAI::SetPhase(int newPhase)
{
    phase = newPhase;
    patternStep = 0;
    float threshold = g_msDecibelHealth;

    // A platform phase: the rig shows, its lanes are rebuilt and made into
    // spline instances, and the intro (state 3) starts.
    auto startPlatform = [this](Entity* rig, uint32_t scriptState) {
        laneRig = rig;
        laneRig->SetVisible(true, true, true, true);
        laneRig->SetScriptState(scriptState);
        BuildLaneSplines();
        for (int i = 0; i < 5; ++i) {
            ape::world::ApeSplineInstance* lane = CreateTaggedSplineInstance(stageObjectsA[i], laneTags);
            stageObjectsB[i] = lane;
            if (lane)
                lane->SetBoundingRadius(100.0f);
        }
        SetState(3);
    };

    switch (newPhase) {
    case 0:
        SetState(1);
        break;
    case 1:
        SetState(2);
        break;
    case 2:
        pattern = 0;
        SetState(9);
        break;
    case 3:
        startPlatform(stageEntities[0], kScriptState_Rig1);
        threshold = g_msDecibelPlatform1HealthThreshold;
        break;
    case 4:
        pattern = 1;
        threshold = g_msDecibelPlatform1HealthThreshold;
        SetState(9);
        break;
    case 5:
        SetState(1);
        threshold = g_msDecibelPlatform2HealthThreshold;
        break;
    case 6:
        field_144 = 0;
        field_148 = 0;
        SetState(2);
        threshold = g_msDecibelPlatform2HealthThreshold;
        break;
    case 7:
        pattern = 2;
        threshold = g_msDecibelPlatform2HealthThreshold;
        SetState(9);
        break;
    case 8:
        startPlatform(stageEntities[1], kScriptState_Rig2);
        threshold = g_msDecibelPlatform3HealthThreshold;
        break;
    case 9: {
        // The final phase: its first pattern and the strafe camera.
        pattern = 3;
        SetState(NextPatternState());
        threshold = g_msDecibelPlatform3HealthThreshold;
        Entity* player = PlayerCharacter();
        entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
        fightCamera = new camera::StrafeCameraMode(transform.translation.y, gameCamera, player, entity);
        if (gameCamera)
            gameCamera->PushMode(0.0f, fightCamera, false);
        break;
    }
    default:
        break;
    }

    auto* body = static_cast<entity::ScriptedEntity*>(character);
    body->health = std::fmin(threshold, body->maxHealth);
    if (state != 0)
        hud::SetContextByString(character, "MsDecibel");

    Entity* player = PlayerCharacter();
    if (player && player->HasTypeBit(3)) {
        if (auto* radar = static_cast<components::RadarComponent*>(entity::EntityTargeting(player))) {
            radar->ClearTargets();
            radar->SetHudHidden(true);
        }
    }
}

namespace {
const char* PatternString(int pattern)
{
    static const ape::TuningString* const kPatterns[] = {
        &g_msDecibelPatternPlatform1, &g_msDecibelPatternPlatform2, &g_msDecibelPatternPlatform3,
        &g_msDecibelPatternFinal1,    &g_msDecibelPatternFinal2,    &g_msDecibelPatternFinal3,
        &g_msDecibelPatternFinal4,
    };
    constexpr int kCount = int(sizeof kPatterns / sizeof kPatterns[0]);
    // NOTE: the console indexes the table without a bound check.
    return kPatterns[pattern >= 0 && pattern < kCount ? pattern : kCount - 1]->Get();
}
} // namespace

int MsDecibelAI::NextPatternState()
{
    const char* letters = PatternString(pattern);
    int next = 12;
    if (patternStep < int(std::strlen(letters))) {
        switch (letters[patternStep]) {
        case 'W': next = 16; break;
        case 'M': next = 13; break;
        case 'H': next = 7; break;
        case 'B': next = 11; break;
        default: break;
        }
    }
    ++patternStep;
    return next;
}

// @func 0x00057848 MsDecibelAI::ChooseState
void MsDecibelAI::ChooseState()
{
    constexpr uint32_t kClip_Intro = 0x0464F605u;   // NOTE: clip names unknown
    constexpr uint32_t kClip_Open = 0x03DD24DCu;
    switch (state) {
    case 3:
        // The intro pose, unless a cut-scene is queued; she faces along her
        // patrol point.
        if (g_game && g_game->cutsceneQueue.Count() != 0)
            break;
        if (CharacterPlayClip(characterComp, kClip_Intro))
            currentClip = kClip_Intro;
        SetFacing(InstanceTransform(proxyPoint->object).zAxis);
        turnRate = 360.0f;
        break;
    case 5:
        if (CharacterPlayClip(characterComp, kClip_Open))
            currentClip = kClip_Open;
        break;
    case 6:
        hitsTaken = 0;
        patternStep = 0;
        SetState(NextPatternState());
        break;
    case 7: case 8: case 9: case 10: case 11:
    case 15:
        SetState(NextPatternState());
        break;
    case 12: SetState(5); break;
    case 13: SetState(14); break;
    case 16: SetState(17); break;
    case 18: SetState(19); break;
    case 20:
    case 22: SetState(18); break;
    case 21:
        // On to the next pattern.
        ++pattern;
        patternStep = 0;
        SetState(NextPatternState());
        break;
    case 23:
        SyncPhaseWithGoal();
        break;
    default:
        break;
    }
}

// @func 0x0005B430 MsDecibelAI::ExitState
void MsDecibelAI::ExitState()
{
    Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;
    if (player && !player->HasTypeBit(1))
        player = nullptr;
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    switch (state) {
    case 23:
        if (g_game && g_game->cutsceneQueue.Count() == 0) {
            transform = InstanceTransform(proxyPoint->object);
            entity->SetTransform(transform);
            BodySetEnabled(body, true);
        }
        break;
    case 19:
        if (finalCamera) {
            if (gameCamera)
                gameCamera->RemoveMode(g_msDecibelFinalSatCamInterpOut, finalCamera);
            finalCamera = nullptr;
        }
        field_184C = nullptr;
        break;
    case 5:
        // NOTE: Entity::SetCullDistance on the console; the camera notes
        // read it as the time scale.
        entity->SetCullDistance(1.0f, false);
        break;
    case 3: {
        constexpr uint32_t kScriptState_Fight = 0x879F2BDAu;   // NOTE: name unknown
        stageEntities[0]->SetVisible(false, true, true, true);
        stageEntities[1]->SetVisible(false, true, true, true);
        for (ape::world::ApeObj* object : stageObjectsB)
            object->SetVisible(false, false);
        for (Entity* spawn : spawned)
            spawn->SetScriptState(kScriptState_Fight);   // NOTE: as on the console, empty slots included
        if (introCamera) {
            if (gameCamera)
                gameCamera->RemoveMode(1.0f, introCamera);
            introCamera = nullptr;
        }
        break;
    }
    case 2: {
        constexpr uint32_t kScriptState_Down = 0x03D3BE2Du;   // NOTE: name unknown
        for (auto& row : glassBlocks[phase >= 6 ? 1 : 0]) {
            for (GlassBlock& glass : row) {
                if (!glass.block)
                    continue;
                glass.block->SetScriptState(kScriptState_Down);
                glass.block->SetFlag80(true, -1);
                glass.block->SetVisibilityDeferred(false, false);
                glass.arm->SetVisibilityDeferred(false, false);
                glass.arm->SetVisible(false, true, true, true);
            }
        }
        break;
    }
    case 0:
        entity->SetVisible(true, true, true, true);
        entity->SetTimeScale(0x1D6F9964u, false);   // NOTE: slot 32 given a hash here
        break;
    default:
        break;
    }
    if (player && gameCamera) {
        camera::CameraMode* top = gameCamera->TopMode();
        if (top && top->GetType() == camera::kCamMode_Default)
            static_cast<camera::DefaultCameraMode*>(top)->LoadTargetSettings();
    }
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
    if (patternStep > 0)
        --patternStep;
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
    if (patternStep > 0)
        --patternStep;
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

// @func 0x00055E10 MsDecibelAI::MoveJumboTron
void MsDecibelAI::MoveJumboTron(float dt)
{
    if (!g_game || !g_game->camera || !jumboTron || !spline)
        return;
    Entity* player = g_game->PlayerCharacter(0);
    ape::Vec3 focus{};
    if (g_msDecibelJumboTronPosTypeCamera.Get() && g_game->mainView) {
        const ape::Matrix34& camera = g_game->mainView->camera;
        const float offset = g_msDecibelJumboTronCamOffset.Get();
        focus = {camera.translation.x + camera.zAxis.x * offset, camera.translation.y + camera.zAxis.y * offset,
                 camera.translation.z + camera.zAxis.z * offset, 0.0f};
    } else if (player && player->HasTypeBit(1)) {
        focus = player->transform.translation;
    }
    const float closest = spline->FindClosestParam(focus, nullptr, nullptr);
    const float maxStep = g_msDecibelJumboTronMaxSpeed.Get() * dt / spline->GetSplineDef()->m_spline.GetLength();
    const float target = std::clamp(closest, stretchStart, stretchEnd);
    jumboTronParam += std::clamp(target - jumboTronParam, -maxStep, maxStep);
    if (started) {
        jumboTronParam = target;
        started = false;
    }

    ape::Vec3 position, tangent;
    spline->Evaluate(jumboTronParam, position, tangent, false);
    tangent.y = 0.0f;
    const float inv = 1.0f / std::sqrt(tangent.x * tangent.x + tangent.z * tangent.z);
    tangent = {tangent.x * inv, 0.0f, tangent.z * inv, 0.0f};
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    ape::Matrix34 frame;
    ape::Vec3Cross(frame.xAxis, up, tangent);
    frame.yAxis = up;
    frame.zAxis = tangent;
    frame.translation = position;
    jumboTron->SetTransform(frame);
}

// @func 0x000560A0 MsDecibelAI::UpdateMusicNotes
void MsDecibelAI::UpdateMusicNotes(float dt)
{
    musicNoteTime += dt;
    Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;
    if (!player || !player->HasTypeBit(1))
        return;   // NOTE: the console goes on with no player and reads through null
    const ape::Vec3 target = player->GetCenter();
    constexpr float kHitRadiusSq = 1.5f * 1.5f;
    for (int i = 0; i < releasedCount; ++i) {
        Entity* note = releasedOnDetach[i];
        if (!note->IsAlive()) {
            // Gone: forget it (the last note takes its place).
            note->Release(false);
            releasedOnDetach[i] = releasedOnDetach[--releasedCount];
            --i;
            continue;
        }
        if (state == 5)
            continue;
        const ape::Vec3 at = note->GetCenter();
        const float dx = at.x - target.x, dy = at.y - target.y, dz = at.z - target.z;
        if (!(dx * dx + dy * dy + dz * dz < kHitRadiusSq))
            continue;
        const ape::Vec3& from = Position();
        float ax = from.x - target.x, az = from.z - target.z;
        const float inv = 1.0f / std::sqrt(ax * ax + az * az);
        ax *= inv;
        az *= inv;
        entity::EntityHitRecord hit;
        hit.source = entity;
        hit.reaction = 0x34F5E34Cu;
        hit.damageBits = 0;
        hit.flags = uint16_t(1u << 13);   // impact
        if (entity && (entity->classBits & 1))
            hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.vec10 = from;
        hit.data.impact.direction = {ax, 0.0f, az, 0.0f};
        hit.data.impact.direction2 = {0.0f, 0.0f, 0.0f, 0.0f};
        hit.data.impact.damage = g_msDecibelFinalMusicNoteDamage;
        hit.data.impact.push = 0.0f;
        hit.data.impact.flags_48 = 0;
        hit.data.impact.linked = nullptr;
        static_cast<entity::ScriptedEntity*>(player)->OnHitCategory1(hit);
    }
}

// @func 0x00057270 MsDecibelAI::OnMessage
void MsDecibelAI::OnMessage(const entity::EntityMessage& msg)
{
    // NOTE: the message names are not in the binary.
    constexpr uint32_t kMsg_ShockWave = 0x4A6B8FC0u;
    constexpr uint32_t kMsg_ShockWave2 = 0xB94DFB74u;
    constexpr uint32_t kMsg_FlagOff = 0xBAC4B348u;
    constexpr uint32_t kMsg_FlagOn = 0x4A1B522Du;
    constexpr uint32_t kMsg_PreviousPoint = 0xF1BD7912u;
    constexpr uint32_t kMsg_FinalPoint = 0xCE762E1Cu;
    constexpr uint32_t kFinalPointKey = 0x2F700979u;

    auto moveTo = [this](AIProxyPoint* point) {
        proxyPoint = point;
        transform = InstanceTransform(point->object);
        entity->SetTransform(transform);
    };
    switch (msg.id) {
    case kMsg_ShockWave:
    case kMsg_ShockWave2:
        shockWaveActive = true;
        shockWaveRadius = 0.0f;
        break;
    case kMsg_FlagOff:
        field_1850 = false;
        break;
    case kMsg_FlagOn:
        field_1850 = true;
        break;
    case kMsg_PreviousPoint:
        if (AIProxyPoint* point = GetAIProxyPointTable()->AtIndex(proxyPoint->prev))
            moveTo(point);
        break;
    case kMsg_FinalPoint:
        if (AIProxyPoint* point = GetAIProxyPointTable()->Find(kFinalPointKey))
            moveTo(point);
        if (phase != kPhase_Ground)
            SetPhase(kPhase_Ground);
        break;
    default:
        break;
    }
    AIController::OnMessage(msg);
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
        const uint32_t side = info->hitSource->SwingSide();
        if (side == 2)
            dodgeSide = true;
        else if (side == 1)
            dodgeSide = false;
    }
}

// @func 0x00052250 MsDecibelAI::GlassBlock::Update
void MsDecibelAI::GlassBlock::Update(float dt)
{
    if (!block)
        return;
    timer -= dt;
    switch (state) {
    case 0:   // down: its time comes
        if (timer < 0.0f) {
            arm->DetachChild(block);
            state = 1;
            timer = g_msDecibelGlassResonateTime;
            EntitySetScriptState(block, 0x1A4E47B3u);
            if (PlayerPlayingScript())
                EntitySetScriptState(block, 0x84AEED65u);
        }
        break;
    case 1: {   // resonating around its rest position
        const ape::Vec3 rest = block->objectRestoreTransform.translation;
        if (timer >= 0.0f) {
            const float wobble = ape::FastSin(timer * g_msDecibelGlassResonateFrequency * 3.14159274f);
            ape::Matrix34 frame = block->transform;
            frame.translation = {rest.x, rest.y, wobble * g_msDecibelGlassResonateAmplitude + rest.z, 0.0f};
            block->SetTransform(frame);
            break;
        }
        // Shatters back onto the arm.
        entity::EntityChildLink link;
        link.offset = {0.0f, 18.0f, 0.0f, 0.0f};
        link.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
        link.partName = 0xA2255F9Du;
        link.child = block;
        arm->AttachChild(link);
        state = 2;
        timer = g_msDecibelGlassResetTime;
        EntitySetScriptState(block, PlayerPlayingScript() ? 0x964D4422u : 0xF499EED6u);
        EntitySetScriptState(block, 0xA53D8DB9u);
        EntitySetScriptState(arm, 0x00201CA2u);
        break;
    }
    case 2:   // shattered: reset
        if (timer < 0.0f && !g_msDecibelGlassResetAllAtOnce) {
            EntitySetScriptState(block, 0x04A4252Fu);
            EntitySetScriptState(arm, 0x00000A9Bu);
            state = 3;
            timer = 0.5f;
        }
        break;
    case 3:   // back down, next time at random (or left to the sequences)
        if (timer < 0.0f) {
            state = 0;
            timer = g_msDecibelGlassUseSequences
                        ? 128.0f
                        : ape::RandomUnit(ape::g_gameRandom) * g_msDecibelGlassShatterTimeVariance;
        }
        break;
    default:
        break;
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

namespace {
// The render pass of the video screen's view (0x00F9C01C).
RenderPass g_screenPass;

// Back to an unused pass: nothing recorded this frame or the last one.
void ResetPass(RenderPass& pass)
{
    pass.wasActive = false;
    pass.active = false;
    if (pass.view)
        *pass.view = PassView{};
    if (PassBlocks* blocks = pass.blocks) {
        for (ape::DeferredBlock& block : blocks->blocks)
            block = ape::DeferredBlock{};
        blocks->previous = blocks->current == &blocks->blocks[0] ? &blocks->blocks[1] : &blocks->blocks[0];
    }
}
} // namespace

// @func 0x00055558 MsDecibelAI::SpawnStage
void MsDecibelAI::SpawnStage()
{
    if (entity::EntityDef* screenDef = entity::FindEntityDef(0x459E5C35u)) {
        ape::Matrix34 at;
        ape::Matrix34FromTranslation(at, {0.0f, 0.0f, 0.0f, 0.0f});
        entity::EntityPlacement placement("INST_JumboTronA0", screenDef, nullptr, at, {1.0f, 1.0f, 1.0f, 0.0f}, true,
                                          false, 0);
        jumboTron = entity::SpawnFromDef(screenDef, placement);
    }

    spline = FindLevelSplineInstance(0x2102BA9Eu);
    jumboTronParam = 0.0f;
    if (spline) {
        stretchStart = stretchFrom ? spline->FindClosestParam(stretchFrom->GetLocal().translation, nullptr, nullptr)
                                   : 0.0f;
        stretchEnd = stretchTo ? spline->FindClosestParam(stretchTo->GetLocal().translation, nullptr, nullptr) : 1.0f;
    }

    screenView = g_game->silhouetteView;
    stageCamera = static_cast<ape::world::ApeCameraDef*>(
        ape::world::FindDef(0x55519E27u, ape::world::kObjType_CameraDef));
    screenGeom = ape::world::FindGeomInstance(0xA5C3BEA6u);
    if (screenGeom)
        screenMaterial = FindMaterialInHierarchy(screenGeom, 0xE0228A41u);
    singer = nullptr;
    if (AIManager* manager = GetAIManager())
        manager->listener = this;
    ResetPass(g_screenPass);
    if (field_1824) {
        screenEntity = field_1824->FindDescendant(0x4245F7C0u);
        screenEntity->object->SetBoundingRadius(40.0f);
    }
    singer = entity::FindEntity(0xFB7FA14Du);
}

bool MsDecibelAI::ScreenViewReady() const
{
    return screenView && stageCamera && screenMaterial && screenEntity;
}

// @func 0x00056ED0 MsDecibelAI::RecordScreenView
void MsDecibelAI::RecordScreenView(const agl::AglRenderTarget& mainView)
{
    if (!ScreenViewReady())
        return;
    screenView->drawScene = &agl::DrawScene;
    screenView->SetFar(mainView.zFar);
    screenView->SetNear(mainView.zNear);
    screenView->SetAspect(mainView.aspect);
    screenView->SetFov(stageCamera->m_fov);
    screenView->SetCameraMatrix(stageCamera->m_transform);

    g_screenPass.Begin(screenView, 0xFF);
    const ape::xml::Color8 top = g_msDecibelJumboTronBGColor0.Get();
    const ape::xml::Color8 bottom = g_msDecibelJumboTronBGColor1.Get();
    const uint8_t topBytes[4] = {top.r, top.g, top.b, top.a};
    const uint8_t bottomBytes[4] = {bottom.r, bottom.g, bottom.b, bottom.a};
    g_game->DrawScreenGradient(screenView, topBytes, bottomBytes);
    // The singer is lit by the screen's own light groups.
    ape::world::ApeObj* body = singer ? singer->object : nullptr;
    if (body && body->GetType() == ape::world::kObjType_GeomInstance) {
        auto* renderObj = static_cast<ape::world::ApeRenderObj*>(body);
        renderObj->SetLightGroupMask(0xD000u);
        if (renderObj->m_flags142 & 0x80) {
            renderObj->m_flags142 &= uint8_t(~0x80);
            renderObj->OnBoundsChanged();
        }
        hud::HudQueueObjectDraw2(body, true);
    }
    screenMaterial->SetTexture(screenView->texture, 0);
    g_screenPass.End();
}

// @func 0x000570A4 MsDecibelAI::OnMainView
void MsDecibelAI::OnMainView(agl::AglRenderTarget* view)
{
    RecordScreenView(*view);
    QueuePassFlip(g_screenPass);
}

// @func 0x00057178 MsDecibelAI::OnRenderFrame
void MsDecibelAI::OnRenderFrame()
{
    if (!g_screenPass.wasActive || !ScreenViewReady())
        return;
    DrawPassView(screenView, g_screenPass);
}

// @func 0x00055A60 MsDecibelAI::SetUpFight
void MsDecibelAI::SetUpFight()
{
    field_140 = true;
    field_1824 = entity::FindEntity(0x03C5B722u);
    for (int i = 0; i < 4; ++i) {
        Entity* satellite = entity::FindEntity(0x8FA1420Bu + uint32_t(i));
        satellites[i] = satellite && satellite->HasTypeBit(1) ? satellite : nullptr;
    }
    SpawnStage();
    field_6CE = false;
    SyncPhaseWithGoal();
    if (phase != 3 && phase != 8)
        field_6CE = true;
    if (!proxyPoint)
        return;
    // One patrol point per phase that has one.
    int steps = phase;
    if (phase >= 2)
        --steps;
    if (phase >= 4)
        --steps;
    if (phase >= 7)
        --steps;
    if (phase > 5)
        --steps;
    AIProxyPointTable* table = GetAIProxyPointTable();
    for (int i = 0; i < steps; ++i)
        proxyPoint = table->AtIndex(proxyPoint->prev);
    if (phase == 9)
        return;
    transform = InstanceTransform(proxyPoint->object);
    entity->SetTransform(transform);
}

// @func 0x00059E48 MsDecibelAI::UpdateSatelliteCamera
void MsDecibelAI::UpdateSatelliteCamera()
{
    Entity* player = PlayerCharacter();
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (!player || !gameCamera)
        return;
    Entity* nearest = nullptr;
    float nearestSq = 99999.0f;
    for (Entity* satellite : satellites) {
        if (!satellite)
            continue;
        ape::Vec3 delta;
        ape::Vec3Sub(delta, satellite->Position(), player->Position());
        const float distSq = ape::Vec3LengthSq(delta);
        if (nearestSq > distSq) {
            nearestSq = distSq;
            nearest = satellite;
        }
    }
    const float maxDist = g_msDecibelFinalSatCamDist;
    if (!nearest || !(nearestSq < maxDist * maxDist)) {
        field_184C = nullptr;
        if (finalCamera) {
            gameCamera->RemoveMode(g_msDecibelFinalSatCamInterpOut, finalCamera);
            finalCamera = nullptr;
        }
        return;
    }

    const ape::Vec3 satellite = nearest->Position();
    const ape::Vec3& self = transform.translation;
    const ape::Vec3& at = player->Position();
    ape::Vec3 line = {satellite.x - self.x, satellite.y - self.y, satellite.z - self.z, 0.0f};
    const ape::Vec3 centre = {(satellite.x + self.x + at.x) * 0.333333f, (satellite.y + self.y + at.y) * 0.333333f,
                              (satellite.z + self.z + at.z) * 0.333333f, 0.0f};
    const float length = std::sqrt(ape::Vec3LengthSq(line));
    const ape::Vec3 onLine = ClosestPointOnSegment(satellite, self, at);
    ape::Vec3 offLine;
    ape::Vec3Sub(offLine, at, onLine);
    const float spread = std::sqrt(ape::Vec3LengthSq(offLine));
    line = {line.x / length, line.y / length, line.z / length, 0.0f};
    // The line runs to the left of the current view.
    const agl::AglRenderTarget* view = g_game->mainView;
    if (view && ape::Vec3Dot(line, view->camera.xAxis) > 0.0f)
        line = {-line.x, -line.y, -line.z, 0.0f};
    const float backOff = spread * g_msDecibelFinalSatCamZMulSly + length * g_msDecibelFinalSatCamZMulSpread +
                          g_msDecibelFinalSatCamOffsetZ;
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    ape::Vec3 side;
    ape::Vec3Cross(side, line, up);
    const float lift = g_msDecibelFinalSatCamOffsetY;
    const ape::Vec3 eye = {centre.x + up.x * lift - side.x * backOff, centre.y + up.y * lift - side.y * backOff,
                           centre.z + up.z * lift - side.z * backOff, 0.0f};
    ape::Vec3 forward = {centre.x - eye.x, centre.y - eye.y, centre.z - eye.z, 0.0f};
    const float inverse = 1.0f / std::sqrt(ape::Vec3LengthSq(forward));
    forward = {forward.x * inverse, forward.y * inverse, forward.z * inverse, 0.0f};
    ape::Matrix34 frame;
    frame.xAxis = line;
    ape::Vec3Cross(frame.yAxis, forward, line);
    frame.zAxis = forward;
    frame.translation = eye;

    if (finalCamera && field_184C == nearest) {
        static_cast<camera::FixedCameraMode*>(finalCamera)->SetView(frame);
        return;
    }
    field_184C = nearest;
    if (finalCamera)
        gameCamera->RemoveMode(g_msDecibelFinalSatCamInterpOut, finalCamera);
    finalCamera = new camera::FixedCameraMode(gameCamera, frame, 53.5f, nullptr);
    gameCamera->PushMode(g_msDecibelFinalSatCamInterp, finalCamera, false);
}

// @func 0x0005A388 MsDecibelAI::SpawnShieldNotes
void MsDecibelAI::SpawnShieldNotes()
{
    constexpr float kDegrees = 0.0174533f;
    const float swing = std::fabs(ape::FastSin(stateTime / g_msDecibelShieldCycleDuration * 3.14159274f));
    const float speedAdd =
        swing * (g_msDecibelShieldSpeedAddMax - g_msDecibelShieldSpeedAddMin) + g_msDecibelShieldSpeedAddMin;
    // NOTE: the console works out three speeds and three angle offsets but
    // only spawns the first note.
    const float speed = g_msDecibelShieldSpeedBase + speedAdd * g_msDecibelShieldSpread;
    if (!(musicNoteTime > g_msDecibelShieldSpawnRate / 60.0f))
        return;
    musicNoteTime = 0.0f;

    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    ape::Matrix34 frame;
    frame.xAxis = {1.0f, 0.0f, 0.0f, 0.0f};
    frame.yAxis = up;
    frame.zAxis = {0.0f, 0.0f, 1.0f, 0.0f};
    frame.translation = {transform.translation.x + up.x * 7.2f, transform.translation.y + up.y * 7.2f,
                         transform.translation.z + up.z * 7.2f, 0.0f};
    ape::Matrix34 spin;
    ape::MatrixAxisAngle(g_msDecibelShieldOffset1 * kDegrees + g_msDecibelShieldSpinRate * kDegrees * stateTime, spin,
                         up);
    spin.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Matrix34PreMultiply(frame, spin);
    ape::Matrix34NormalizeAxes(frame);
    SpawnMusicNote(frame, speed);
}

// @func 0x00058488 MsDecibelAI::SpawnMusicNote
void MsDecibelAI::SpawnMusicNote(const ape::Matrix34& frame, float speed)
{
    if (releasedCount >= kMaxReleased || !musicNoteDef)
        return;
    const char* name = ape::TempFormat("INST_Shield_%f", stateTime);
    entity::EntityPlacement placement(name, musicNoteDef, nullptr, frame, ape::world::kWorldUnitScale, true, false, 0);
    Entity* note = musicNoteDef->Spawn(&placement);
    if (!note)
        return;
    note->SetVelocity({frame.zAxis.x * speed, frame.zAxis.y * speed, frame.zAxis.z * speed, 0.0f});
    note->SetBusyFlag(true);
    note->AddRef();
    releasedOnDetach[releasedCount++] = note;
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
    if (jumboTron && jumboTron->IsAlive())
        jumboTron->Release(true);
    jumboTron = nullptr;
    if (AIManager* manager = GetAIManager())
        manager->listener = nullptr;
    stageCamera = nullptr;
    AIController::Detach();
}

} // namespace ai
} // namespace levels
} // namespace sly

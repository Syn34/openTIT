// openTIT - Ms Decibel boss behaviour (vtable 0x00B0EAF8), partial.
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/components/CombatDefs.h"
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
#include "sly/entity/Character.h"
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
#include "sly/components/AnimComponent.h"
#include "sly/levels/GameServices.h"
#include "sly/components/PhysicsComponent.h"
#include "ape/world/ApeTags.h"
#include "agl/AglResources.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace levels {
namespace ai {

namespace {
constexpr uint32_t kCmd_Phase3 = ape::NameHash("Music");  // NOTE: command names unknown
constexpr uint32_t kCmd_Phase8 = ape::NameHash("music2");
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
constexpr uint32_t kBone_LaneRoot = ape::NameHash("Nose1");  // NOTE: bone name unknown
constexpr int kLaneBones = 37;
constexpr float kLaneOffsets[5] = {-2.0f, -4.0f, 0.0f, 4.0f, 8.0f};
constexpr uint32_t kScriptState_Rig1 = ape::NameHash("music1");
constexpr uint32_t kScriptState_Rig2 = ape::NameHash("music2");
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
        glassSequenceTime = 0.0f;
        glassGroup = 0;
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
    constexpr uint32_t kClip_Intro = ape::NameHash("Music");  // NOTE: clip names unknown
    constexpr uint32_t kClip_Open = ape::NameHash("Dazed");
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
        nearestSatellite = nullptr;
        break;
    case 5:
        // NOTE: Entity::SetCullDistance on the console; the camera notes
        // read it as the time scale.
        entity->SetCullDistance(1.0f, false);
        break;
    case 3: {
        constexpr uint32_t kScriptState_Fight = ape::NameHash("Destroy");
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
        constexpr uint32_t kScriptState_Down = ape::NameHash("Clear");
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
    constexpr uint32_t kMsg_ShockWave = ape::NameHash("LargeShockwave");
    constexpr uint32_t kMsg_SmallShockwave = ape::NameHash("SmallShockwave");
    constexpr uint32_t kMsg_FlagOff = ape::NameHash("vulnerable");
    constexpr uint32_t kMsg_FlagOn = ape::NameHash("Invulnerable");
    constexpr uint32_t kMsg_PreviousPoint = ape::NameHash("TraverseD");
    constexpr uint32_t kMsg_FinalPoint = ape::NameHash("StartFinalFight");
    constexpr uint32_t kFinalPointKey = 0x2F700979u;

    auto moveTo = [this](AIProxyPoint* point) {
        proxyPoint = point;
        transform = InstanceTransform(point->object);
        entity->SetTransform(transform);
    };
    switch (msg.id) {
    case kMsg_ShockWave:
    case kMsg_SmallShockwave:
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
    case ape::NameHash("Get to the next platform"): target = 5; break;
    case ape::NameHash("Decibel Glass Fight2"): target = 6; break;
    case 0x9A087C44u: target = 7; break;
    case ape::NameHash("Decibel Music Fight2"): target = 8; break;
    case ape::NameHash("Final Fight Decibel"): target = 9; break;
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
    if (info->attack) {
        const uint32_t side = info->attack->hitDirection;
        if (side == components::CombatAttack::kHit_Right)
            dodgeSide = true;
        else if (side == components::CombatAttack::kHit_Left)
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
            EntitySetScriptState(block, ape::NameHash("Resonate"));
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
        link.partName = ape::NameHash("STATIC_GlassBlockArmAD");
        link.child = block;
        arm->AttachChild(link);
        state = 2;
        timer = g_msDecibelGlassResetTime;
        EntitySetScriptState(block, PlayerPlayingScript() ? ape::NameHash("ShatterSoundSloMo") : ape::NameHash("ShatterSound"));
        EntitySetScriptState(block, ape::NameHash("shatter"));
        EntitySetScriptState(arm, ape::NameHash("Down"));
        break;
    }
    case 2:   // shattered: reset
        if (timer < 0.0f && !g_msDecibelGlassResetAllAtOnce) {
            EntitySetScriptState(block, ape::NameHash("Reset"));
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
    if (entity::EntityDef* screenDef = entity::FindEntityDef(ape::NameHash("JumboTronA"))) {
        ape::Matrix34 at;
        ape::Matrix34FromTranslation(at, {0.0f, 0.0f, 0.0f, 0.0f});
        entity::EntityPlacement placement("INST_JumboTronA0", screenDef, nullptr, at, {1.0f, 1.0f, 1.0f, 0.0f}, true,
                                          false, 0);
        jumboTron = entity::SpawnFromDef(screenDef, placement);
    }

    spline = FindLevelSplineInstance(ape::NameHash("spline_JumboTron"));
    jumboTronParam = 0.0f;
    if (spline) {
        stretchStart = stretchFrom ? spline->FindClosestParam(stretchFrom->GetLocal().translation, nullptr, nullptr)
                                   : 0.0f;
        stretchEnd = stretchTo ? spline->FindClosestParam(stretchTo->GetLocal().translation, nullptr, nullptr) : 1.0f;
    }

    screenView = g_game->silhouetteView;
    stageCamera = static_cast<ape::world::ApeCameraDef*>(
        ape::world::FindDef(ape::NameHash("Camera_JumboTargetParadox"), ape::world::kObjType_CameraDef));
    screenGeom = ape::world::FindGeomInstance(ape::NameHash("STATIC_JumbotronA"));
    if (screenGeom)
        screenMaterial = FindMaterialInHierarchy(screenGeom, ape::NameHash("Mat_JumbotronAScreenA"));
    singer = nullptr;
    if (AIManager* manager = GetAIManager())
        manager->listener = this;
    ResetPass(g_screenPass);
    if (blimp) {
        screenEntity = blimp->FindDescendant(0x4245F7C0u);
        screenEntity->object->SetBoundingRadius(40.0f);
    }
    singer = entity::FindEntity(ape::NameHash("Paradox"));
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
    fightSetUp = true;
    blimp = entity::FindEntity(ape::NameHash("Blimp"));
    for (int i = 0; i < 4; ++i) {
        Entity* satellite = entity::FindEntity(ape::NameHash("Radar1") + uint32_t(i));
        satellites[i] = satellite && satellite->HasTypeBit(1) ? satellite : nullptr;
    }
    SpawnStage();
    playPlatformIntro = false;
    SyncPhaseWithGoal();
    if (phase != 3 && phase != 8)
        playPlatformIntro = true;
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
        nearestSatellite = nullptr;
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

    if (finalCamera && nearestSatellite == nearest) {
        static_cast<camera::FixedCameraMode*>(finalCamera)->SetView(frame);
        return;
    }
    nearestSatellite = nearest;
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
            glass.arm->SetScriptState(ape::NameHash("Up"));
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

namespace {
constexpr uint32_t kTypeBit_PlayerScripted = 1;
constexpr uint32_t kTypeBit_PlayerCharacter = 3;
constexpr uint32_t kEnt_OutOfPlay = 0x40u | 0x20u;   // Entity::flags bits 6 and 5
constexpr int kState_Intro = 3;
constexpr int kState_Stunned = 5;
constexpr int kState_CounterAttack = 9;
constexpr int kState_Bounce1 = 11, kState_Bounce2 = 12;
constexpr int kState_Lost = 22;
constexpr int kState_Cutscene = 23;
constexpr int kState_Won = 24;
constexpr int kState_Gone = 25;
constexpr int kState_Charge = 18;
constexpr int kPhase_Final = 9;
// The player ability blocked during the fight (character +0x2C6).
// NOTE: which ability index 0x36 is is not known.
constexpr int kAbility_BlockedInFight = 0x36;

bool IsPlatformPhase(int phase) { return phase == 2 || phase == 4 || phase == 7; }

void SetStrafeTarget(camera::StrafeSettings& target, float interp, float gimbalRadius, float angle, float yOffset)
{
    target.interp = interp;
    target.gimbalRadius = std::max(gimbalRadius, 0.1f);
    target.angleHome = std::clamp(angle, -89.9f, 89.9f);
    target.posAdjust = {0.0f, yOffset, 0.45f, target.posAdjust.pad};
}
} // namespace

namespace {
constexpr uint32_t kScriptState_NoteLaunch = ape::NameHash("Create");  // NOTE: script state names unknown
constexpr uint32_t kScriptState_NoteFade = ape::NameHash("Destroy");
constexpr uint32_t kScriptState_NoteHit = 0x00011773u;
constexpr uint32_t kReaction_NoteKnockback = ape::NameHash("Electric");
constexpr float kLaneVisibleRadius = 100.0f;

// The glass group (0..2) of each block: character `row` of the tuning
// string of its column.
const ape::TuningString* const kGlassColumnStrings[7] = {
    &g_msDecibelGlassRow1, &g_msDecibelGlassRow2, &g_msDecibelGlassRow3, &g_msDecibelGlassRow4,
    &g_msDecibelGlassRow5, &g_msDecibelGlassRow6, &g_msDecibelGlassRow7,
};

// The V scroll of every animated material of the rig's geometry.
void SetLaneLights(Entity* rig, float offset)
{
    if (!rig || !rig->object)
        return;
    auto* def = static_cast<ape::world::ApeGeomDef*>(rig->object->GetDef());
    if (!def)
        return;
    for (int lod = 0; lod < def->m_lodCount; ++lod) {
        for (uint16_t i = 0; i < def->GetLodMeshCount(lod); ++i) {
            agl::AglMaterial* material = def->GetLodMaterial(lod, i);
            if (!material || !material->anim)
                continue;
            material->anim->v.SetManual();
            material->anim->v.value = offset;
        }
    }
}

// The state hash the entity's script is in. NOTE: entity slot 33
// (Entity::GetHudScript) returns it on the console; the port's version
// returns null for now.
uint32_t ScriptStateOf(Entity* e)
{
    return e->GetScriptStateHash();
}

Entity* FightPlayer()
{
    Entity* player = PlayerCharacter();
    if (player && !(player->HasTypeBit(1) && player->HasTypeBit(3)))
        return nullptr;
    return player;
}

float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
} // namespace

// @func 0x00052748 MsDecibelAI::Attach
void MsDecibelAI::Attach(Entity* attached)
{
    AIController::Attach(attached);
    for (int set = 0; set < 2; ++set) {
        for (int row = 0; row < kGlassRows; ++row) {
            for (int column = 0; column < kGlassColumns; ++column) {
                GlassBlock& glass = glassBlocks[set][row][column];
                glass.field_10 = uint32_t(kGlassColumnStrings[column]->Get()[row] - '1');
                glass.Bind(row, column, set == 0 ? 0 : 10);
            }
        }
    }
    glassSequenceTime = 0.0f;
    glassGroup = 0;
    musicNoteDef = entity::FindEntityDef(ape::NameHash("ShieldNoteA"));
    musicNoteTime = 0.0f;
    releasedCount = 0;
    noteSpawnTimer = 0.0f;

    // The two platform rigs start hidden, visible from far away.
    stageEntities[0] = entity::FindEntity(ape::NameHash("INST_MusicBarA1"));
    stageEntities[1] = entity::FindEntity(ape::NameHash("INST_MusicBarA2"));
    if (stageEntities[0] && stageEntities[1]) {
        for (Entity* rig : stageEntities)
            rig->SetVisible(false, true, true, true);
        for (Entity* rig : stageEntities)
            rig->object->SetBoundingRadius(kLaneVisibleRadius);
    }
    laneRig = nullptr;
    introCamera = nullptr;
    cameraLane = nullptr;

    // The five lane splines (rebuilt along the rig by BuildLaneSplines).
    for (int lane = 0; lane < 5; ++lane) {
        ape::world::ApeSplineDef* def = ape::world::ApeTDefList<ape::world::ApeSplineDef>::Create();
        stageObjectsA[lane] = def;
        ape::world::ApeSplineDefHeader header{};
        ape::StrNCopy(header.name, ape::TempFormat("Spline_%s_Music%d", "Rail", lane), 0x1F);
        header.flags |= 2;
        header.numPoints = 37;
        if (def)
            def->InitFromHeader(header);
    }
    laneTags = nullptr;
    if (ape::world::ApeObj* tagged = ape::world::FindObject(ape::NameHash("spline_AutoAttach"), ape::world::kObjType_SplineInstance)) {
        const ape::world::ApeTagBlock* tags = tagged->GetTags();
        const int set = ape::world::FindTagSet(tags, ape::NameHash("Spline"));
        if (set >= 0)
            laneTags = tags->entries[set];
    }
    for (int lane = 0; lane < 5; ++lane) {
        ape::world::ApeSplineInstance* instance = CreateTaggedSplineInstance(stageObjectsA[lane], laneTags);
        stageObjectsB[lane] = instance;
        if (instance) {
            instance->SetBoundingRadius(kLaneVisibleRadius);
            instance->SetVisible(false, false);
        }
    }

    // The lane notes.
    entity::EntityDef* noteDef = entity::FindEntityDef(ape::NameHash("MusicNoteA"));
    for (int i = 0; i < kMaxSpawned; ++i) {
        spawned[i] = nullptr;
        if (!noteDef)
            continue;   // NOTE: the console spawns through the missing definition
        entity::EntityPlacement placement(ape::TempFormat("INST_MusicNoteA%d", i), noteDef, nullptr,
                                          ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true, false, 0);
        spawned[i] = noteDef->Spawn(&placement);
    }

    shockWaveActive = false;
    blimp = nullptr;
    screenEntity = nullptr;
    for (Entity*& satellite : satellites)
        satellite = nullptr;
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    body->maxHealth = g_msDecibelHealth;
    body->health = std::fmax(float(g_msDecibelHealth), 0.0f);
    phase = -1;
    patternStep = 0;
    pattern = 0;
    state = 0;
    field_1821 = false;
    hitsTaken = 0;
    fightCamera = nullptr;
    jumboTron = nullptr;
    spline = nullptr;
    stretchFrom = stretchTo = nullptr;
    stretchStart = 0.0f;
    stretchEnd = 1.0f;
    fightSetUp = false;
    field_1850 = false;
    EnterState();
}

void MsDecibelAI::LaunchNote(int lane, float time)
{
    if (Entity* note = spawned[noteHead])
        note->SetScriptState(kScriptState_NoteLaunch);
    noteTime[noteHead] = time;
    noteLane[noteHead] = lane;
    field_12DC[noteHead] = 0;
    ++noteHead;
}

// @func 0x00054880 MsDecibelAI::UpdatePlatformLanes
void MsDecibelAI::UpdatePlatformLanes(float dt)
{
    float speed = g_msDecibelMusicSpeed;
    float tempo = g_msDecibelMusicTempoBPM;
    float introScale = 1.0f;
    float introLength = 7.6f;
    if (phase == 8) {
        speed = g_msDecibelMusicSpeed2;
        tempo = g_msDecibelMusicTempoBPM2;
        introScale = g_msDecibelMusicIntroSpeedScale;
        introLength = 3.0f;
    }

    // During the intro the rig's lights scroll in and the lanes are hidden.
    const bool intro = stateTime < introLength && playPlatformIntro;
    if (intro) {
        dt *= introScale;
        SetLaneLights(laneRig, stateTime / introLength * -0.5f);
    } else {
        SetLaneLights(laneRig, -0.5f);
    }
    for (ape::world::ApeObj* lane : stageObjectsB) {
        if (lane)
            lane->SetVisible(!intro, false);
    }
    BuildLaneSplines();

    // A note on every beat, on a random lane, while the ring has room.
    noteSpawnTimer += dt;
    if (noteSpawnTimer > 60.0f / tempo) {
        noteSpawnTimer = 0.0f;
        if (uint8_t(noteHead + 1) != noteTail)
            LaunchNote(ape::RandomInt(ape::g_gameRandom, 0, 4), 0.0f);
    }

    Entity* player = FightPlayer();
    if (!player)
        return;   // NOTE: the console reads through the missing player
    const ape::Vec3 playerCenter = player->GetCenter();
    // NOTE: the console also asks each lane for the parameter closest to the
    // player and drops the answers.

    // The music camera follows the lane the player grinds along, a look-
    // ahead further down the middle lane; it goes once the player is back
    // on the ground.
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (gameCamera && g_msDecibelMusicCamEnabled) {
        auto* body = static_cast<components::PhysicsComponent*>(player->GetComponent00());
        if (body && body->MovementMode() == components::kPhysMode_Ground) {
            if (introCamera) {
                gameCamera->RemoveMode(g_msDecibelMusicCamInterp, introCamera);
                introCamera = nullptr;
                cameraLane = nullptr;
            }
        } else {
            float param = 0.0f;
            if (ape::world::ApeSplineInstance* attachedLane =
                    static_cast<entity::Character*>(player)->AttachedSpline(&param, nullptr, nullptr))
                cameraLane = attachedLane;
            if (cameraLane && stageObjectsB[2]) {
                cameraLane = static_cast<ape::world::ApeSplineInstance*>(stageObjectsB[2]);
                const ape::Vec3 playerPos = player->Position();
                const float length = cameraLane->GetSplineDef()->m_spline.GetLength();
                const float t = Clamp01(cameraLane->FindClosestParam(playerPos, nullptr, nullptr) +
                                        g_msDecibelMusicCamLookAhead / length);
                ape::Vec3 lookAt;
                cameraLane->EvaluatePosition(t, lookAt, false);
                if (g_msDecibelMusicCamUsePlayerY)
                    lookAt.y = playerPos.y;
                lookAt.y += g_msDecibelMusicCamHeight;
                ape::Vec3 dir = {lookAt.x - playerPos.x, lookAt.y - playerPos.y, lookAt.z - playerPos.z, 0.0f};
                const float inv = 1.0f / std::sqrt(ape::Vec3LengthSq(dir));
                dir = {dir.x * inv, dir.y * inv, dir.z * inv, 0.0f};
                const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
                ape::Matrix34 frame;
                ape::Vec3Cross(frame.xAxis, up, dir);
                const float invX = 1.0f / std::sqrt(ape::Vec3LengthSq(frame.xAxis));
                frame.xAxis = {frame.xAxis.x * invX, frame.xAxis.y * invX, frame.xAxis.z * invX, 0.0f};
                ape::Vec3Cross(frame.yAxis, dir, frame.xAxis);
                frame.zAxis = dir;
                const float radius = g_msDecibelMusicCamGimbalRadius;
                const float lift = g_msDecibelMusicCamTargetYOffset;
                frame.translation = {playerPos.x + up.x * lift - dir.x * radius,
                                     playerPos.y + up.y * lift - dir.y * radius,
                                     playerPos.z + up.z * lift - dir.z * radius, 0.0f};
                if (!introCamera) {
                    introCamera = new camera::FixedCameraMode(gameCamera, frame, 55.0f, nullptr);
                    gameCamera->PushMode(g_msDecibelMusicCamInterp, introCamera, false);
                } else {
                    static_cast<camera::FixedCameraMode*>(introCamera)->SetView(frame);
                }
            }
        }
    }

    // The notes travel from the far end of their lane to its start, fade
    // near the end and knock back a player they touch.
    if (!stageObjectsA[1])
        return;
    const float laneLength = stageObjectsA[1]->m_spline.GetLength();
    const float travelTime = laneLength / speed;
    const float fadeParam = Clamp01(g_msDecibelMusicFadeDist / laneLength);
    for (uint8_t i = noteTail; i != noteHead; ++i) {
        noteTime[i] += dt;
        const float param = 1.0f - Clamp01(noteTime[i] / travelTime);
        if (param == 0.0f) {
            ++noteTail;
            continue;
        }
        Entity* note = spawned[i];
        auto* lane = static_cast<ape::world::ApeSplineInstance*>(stageObjectsB[noteLane[i]]);
        if (!note || !lane)
            continue;
        ape::Vec3 position, tangent;
        lane->Evaluate(param, position, tangent, false);
        const float inv = 1.0f / std::sqrt(tangent.x * tangent.x + tangent.z * tangent.z);
        tangent = {tangent.x * inv, 0.0f, tangent.z * inv, 0.0f};
        const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
        ape::Matrix34 frame;
        ape::Vec3Cross(frame.xAxis, up, tangent);
        frame.yAxis = up;
        frame.zAxis = tangent;
        frame.translation = position;
        note->SetTransform(frame);
        if (fadeParam > param) {
            if (ScriptStateOf(note) != kScriptState_NoteFade)
                note->SetScriptState(kScriptState_NoteFade);
            continue;
        }
        const float dx = playerCenter.x - position.x, dy = playerCenter.y - position.y,
                    dz = playerCenter.z - position.z;
        if (!(dx * dx + dy * dy + dz * dz < 2.25f))
            continue;
        entity::EntityHitRecord hit;
        hit.source = character;
        hit.reaction = kReaction_NoteKnockback;
        hit.damageBits = 0;
        hit.flags = uint16_t(3u << 13);
        if (character && (character->classBits & 1))
            hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.vec10 = up;
        hit.data.knock.amount = 1000.0f;
        hit.data.knock.knockback = 0.0f;
        static_cast<entity::ScriptedEntity*>(player)->OnHitCategory3(hit);
        note->SetScriptState(kScriptState_NoteHit);
    }
}

// @func 0x00058A00 MsDecibelAI::EnterState
void MsDecibelAI::EnterState()
{
    AIController::EnterState();
    // NOTE: class bit 14 of her character (0x00735E34); meaning unknown.
    character->SetClassBit(0x4000, true);

    auto playClip = [this](uint32_t clip) {
        if (CharacterPlayClip(characterComp, clip))
            currentClip = clip;
    };
    auto faceAlongPatrolPoint = [this]() {
        SetFacing(InstanceTransform(proxyPoint->object).zAxis);
        turnRate = 360.0f;
    };
    // The bounces of the platform phases keep her root motion vertical.
    auto verticalRootMotion = [this]() {
        if (IsPlatformPhase(phase) && state != kState_Cutscene) {
            character->rootMotionScale = {0.0f, 1.0f, 0.0f, character->rootMotionScale.pad};
            character->rootMotionWeight = 1.0f;
            character->flags2 |= entity::kEnt2_RootMotionDamped;
        }
    };

    switch (state) {
    case 0:
        entity->SetVisible(false, true, true, true);
        break;
    case 1:
        PlayClip(phase == 0 || phase == 4 || phase == 5 ? 0x00288AF9u : ape::NameHash("Idle"));
        break;
    case 2:
        RaiseGlassBlocks();
        PlayClip(ape::NameHash("Glass"));
        faceAlongPatrolPoint();
        break;
    case kState_Intro: {
        if (!g_game || g_game->cutsceneQueue.Count() == 0) {
            playClip(ape::NameHash("Music"));
            faceAlongPatrolPoint();
        }
        noteHead = noteTail = 0;
        if (playPlatformIntro) {
            // The lanes come in empty: one note waits on each.
            for (int lane = 0; lane < 5; ++lane) {
                if (stageObjectsB[lane])
                    stageObjectsB[lane]->SetVisible(false, false);
                if (uint8_t(noteHead + 1) != noteTail)
                    LaunchNote(lane, 0.0f);
            }
            break;
        }
        // Resumed on the platform: the lanes are already full of notes, one
        // per beat back to the fade distance.
        float speed = g_msDecibelMusicSpeed, tempo = g_msDecibelMusicTempoBPM, length = 190.0f;
        if (phase == 8) {
            speed = g_msDecibelMusicSpeed2;
            tempo = g_msDecibelMusicTempoBPM2;
            length = 170.0f;
        }
        const float beat = 60.0f / tempo;
        for (float time = (1.0f - g_msDecibelMusicFadeDist / length) * (length / speed); time > 0.0f; time -= beat) {
            if (uint8_t(noteHead + 1) != noteTail)
                LaunchNote(ape::RandomInt(ape::g_gameRandom, 0, 4), time);
        }
        break;
    }
    case 4: {
        // The shield burst: eight pairs of notes around her.
        playClip(ape::NameHash("shields"));
        turnRate = 360.0f;
        const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
        for (float angle = 0.0f; angle < 6.28319f; angle += 0.785398f) {
            ape::Matrix34 frame = transform;
            frame.translation = {transform.translation.x + transform.yAxis.x * 7.2f,
                                 transform.translation.y + transform.yAxis.y * 7.2f,
                                 transform.translation.z + transform.yAxis.z * 7.2f, 0.0f};
            ape::Matrix34 spin;
            ape::MatrixAxisAngle(angle, spin, up);
            spin.translation = {0.0f, 0.0f, 0.0f, 0.0f};
            ape::Matrix34PreMultiply(frame, spin);
            ape::Matrix34NormalizeAxes(frame);
            SpawnMusicNote(frame, g_msDecibelShieldSpeedBase);
            frame.translation = {transform.translation.x + frame.yAxis.x * 4.0f,
                                 transform.translation.y + frame.yAxis.y * 4.0f,
                                 transform.translation.z + frame.yAxis.z * 4.0f, 0.0f};
            SpawnMusicNote(frame, g_msDecibelShieldSpeedBase * 2.0f);
        }
        break;
    }
    case kState_Stunned: hitsTaken = 0; break;
    case 6: playClip(ape::NameHash("DazedRecover")); break;
    case 7: playClip(phase == kPhase_Final ? ape::NameHash("LobProjectiles2") : ape::NameHash("LobProjectiles")); break;
    case 8: playClip(ape::NameHash("TrunkSwipeCombo")); break;
    case kState_CounterAttack: playClip(ape::NameHash("TrunkSwipeSpin")); break;
    case 10: playClip(ape::NameHash("AirAttack")); break;
    case kState_Bounce1:
        playClip(ape::NameHash("BellyFlop"));
        verticalRootMotion();
        break;
    case kState_Bounce2:
        playClip(phase == kPhase_Final ? 0xA1651283u : ape::NameHash("BounceAttack"));
        verticalRootMotion();
        break;
    case 13: playClip(ape::NameHash("ProjectileStart")); break;
    case 14:
        turnRate = phase == kPhase_Final ? float(g_msDecibelFinalProjectileRotationRate)
                                         : float(g_msDecibelPlatformProjectileRotationRate);
        playClip(ape::NameHash("ProjectileLoop"));
        break;
    case 15: playClip(ape::NameHash("ProjectileEnd")); break;
    case 16: playClip(ape::NameHash("WalkStart")); break;
    case 17: playClip(ape::NameHash("Walk")); break;
    case kState_Charge:
        game::SetPlayersTargeting(true);
        playClip(ape::NameHash("DashStart"));
        break;
    case 19: playClip(ape::NameHash("DashLoop")); break;
    case 20: playClip(ape::NameHash("DashStop")); break;
    case 21:
        if (Entity* player = FightPlayer())
            static_cast<entity::Character*>(player)->StopScriptedAnimation();
        playClip(ape::NameHash("DashHit"));
        break;
    case kState_Lost: playClip(ape::NameHash("DashBellyBump")); break;
    case kState_Cutscene:
        static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(false);
        break;
    case kState_Won: playClip(ape::NameHash("Victory")); break;
    case kState_Gone:
        entity->SetScriptState(0xB39ED94Du);
        entity->SetVisible(false, true, true, true);
        if (fightCamera) {
            if (entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr)
                gameCamera->RemoveMode(0.0f, fightCamera);
            delete fightCamera;
            fightCamera = nullptr;
        }
        PostTowerDownEvent(character, character->def ? character->def->nameHash : 0, ape::NameHash("Final"));
        break;
    default:
        break;
    }
}

void MsDecibelAI::CrashIntoSatellite(int index)
{
    Entity* satellite = satellites[index];
    static_cast<entity::ScriptedEntity*>(character)->Damage(g_msDecibelPlatform3HealthThreshold / 2.5f, satellite, 0);
    hud::SnapMeterA();
    if (satellite->attachParent)
        satellite->attachParent->DetachChild(satellite);
    static_cast<entity::ScriptedEntity*>(satellite)->Damage(1000.0f, nullptr, 0);
    satellites[index] = nullptr;
    SetState(21);
}

// @func 0x0005A6A0 MsDecibelAI::UpdateState
void MsDecibelAI::UpdateState(float dt)
{
    stateTime += dt;
    Entity* player = g_game ? g_game->PlayerCharacter(0) : nullptr;
    if (!player || !player->HasTypeBit(1))
        return;
    const ape::Vec3& self = transform.translation;
    const ape::Vec3& at = player->Position();
    const float dx = at.x - self.x, dz = at.z - self.z;
    const float distSq = dx * dx + (at.y - self.y) * (at.y - self.y) + dz * dz;
    const float dist = std::sqrt(distSq);
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};

    switch (state) {
    case 2: {
        // Every GlassShatterSequenceTime the next glass group shatters,
        // block after block a frame apart.
        glassSequenceTime += dt;
        bool pulse = false;
        if (glassSequenceTime > g_msDecibelGlassShatterSequenceTime) {
            glassSequenceTime = 0.0f;
            pulse = true;
            glassGroup = (glassGroup + 1) % 3;
            StartOneShotScript(0xCC08F963u);
            entity->SetScriptState(0x504F7839u);
        }
        float stagger = 0.0f;
        for (auto& row : glassBlocks[phase == 6 ? 1 : 0]) {
            for (GlassBlock& glass : row) {
                if (pulse && glass.field_10 == uint32_t(glassGroup)) {
                    glass.timer = stagger;
                    stagger += 1.0f / 60.0f;
                }
                glass.Update(dt);
            }
        }
        break;
    }
    case kState_Intro:
        UpdatePlatformLanes(dt);
        break;
    case 4:
        SpawnShieldNotes();
        break;
    case kState_Stunned: {
        // The beatdown: she stays open for the phase's time.
        turnRate = 360.0f;
        entity->SetCullDistance(player->cullDistance, false);
        float beatdown = g_msDecibelBeatdownTime1;
        if (phase == 4)
            beatdown = g_msDecibelBeatdownTime2;
        else if (phase == 7)
            beatdown = g_msDecibelBeatdownTime3;
        if (stateTime > beatdown) {
            patternStep = 0;
            SetState(kState_CounterAttack);
        }
        break;
    }
    case 10: {
        // Sliding forward at 8 m/s spraying notes in every direction.
        const ape::Vec3& z = transform.zAxis;
        transform.translation = {self.x + z.x * 8.0f * dt, self.y + z.y * 8.0f * dt, self.z + z.z * 8.0f * dt,
                                 transform.translation.pad};
        if (!(musicNoteTime > 0.05f))
            break;
        musicNoteTime = 0.0f;
        ape::Matrix34 frame = transform;
        frame.translation = {self.x + transform.yAxis.x * -1.3f + z.x * 2.8f,
                             self.y + transform.yAxis.y * -1.3f + z.y * 2.8f,
                             self.z + transform.yAxis.z * -1.3f + z.z * 2.8f, 0.0f};
        ape::Matrix34 spin;
        ape::MatrixAxisAngle(ape::RandomUnit(ape::g_gameRandom) * 6.28319f, spin, up);
        spin.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PreMultiply(frame, spin);
        ape::Matrix34NormalizeAxes(frame);
        SpawnMusicNote(frame, 3.0f);
        break;
    }
    case 14: {
        // The volley: notes from her trunk bone towards the player, spread
        // by six degrees, fast enough to cover the distance.
        const float speed = dist * 1.5f + (ape::RandomUnit(ape::g_gameRandom) * 10.0f - 5.0f);
        if (musicNoteTime > 1.0f / 30.0f) {
            ape::Matrix34 frame = character->BoneTransformByName(ape::NameHash("Nose11"), true, true);
            musicNoteTime = 0.0f;
            constexpr float kSpread = 0.10472f;
            const float angle = -kSpread + 2.0f * kSpread * ape::RandomUnit(ape::g_gameRandom) + 1.5708f;
            ape::Matrix34 spin;
            ape::MatrixAxisAngle(angle, spin, up);
            spin.translation = {0.0f, 0.0f, 0.0f, 0.0f};
            ape::Matrix34PreMultiply(frame, spin);
            ape::Matrix34NormalizeAxes(frame);
            SpawnMusicNote(frame, speed);
        }
        if (stateTime > g_msDecibelProjectileTime)
            SetState(15);
        break;
    }
    case 17:
        // The trunk swipe (8) when the player comes close; on with the
        // pattern after five seconds.
        if (dist < g_msDecibelFinalTrunkSwipeDist)
            SetState(8);
        if (stateTime > 5.0f)
            SetState(NextPatternState());
        break;
    case kState_Charge:
        UpdateSatelliteCamera();
        break;
    case 19: {
        // The dash: she stops when the player gets too far off her line
        // (or close and off it), hits a player within 5 m and crashes into
        // a satellite she reaches.
        UpdateSatelliteCamera();
        const float invFlat = 1.0f / std::sqrt(dx * dx + dz * dz);
        const ape::Vec3 toPlayer = {dx * invFlat, 0.0f, dz * invFlat, 0.0f};
        const float cosine = std::clamp(ape::Vec3Dot(toPlayer, transform.zAxis), -1.0f, 1.0f);
        const float angle = std::fabs(std::acos(cosine) * 57.2958f);
        const float closeDist = g_msDecibelFinalDashCloseDist;
        if (angle > g_msDecibelFinalDashStopAngle ||
            (distSq < closeDist * closeDist && angle > g_msDecibelFinalDashCloseAngle)) {
            SetState(20);
            break;
        }
        if (dist < 5.0f) {
            entity::EntityHitRecord hit;
            hit.source = entity;
            hit.reaction = 0;
            hit.damageBits = 0;
            hit.flags = uint16_t(1u << 13);
            if (entity && (entity->classBits & 1))
                hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
            hit.vec10 = self;
            hit.data.impact.direction = toPlayer;
            hit.data.impact.direction2 = {0.0f, 0.0f, 0.0f, 0.0f};
            hit.data.impact.damage = 30.0f;
            hit.data.impact.push = 0.0f;
            hit.data.impact.flags_48 = 0;
            hit.data.impact.linked = nullptr;
            static_cast<entity::ScriptedEntity*>(player)->OnHitCategory1(hit);
            SetState(kState_Lost);
            break;
        }
        float nearestPlayerSq = 999999.0f, nearestSelfSq = 999999.0f;
        for (int i = 0; i < 4; ++i) {
            Entity* satellite = satellites[i];
            if (!satellite)
                continue;
            ape::Vec3 toSatellite, fromSelf;
            ape::Vec3Sub(toSatellite, satellite->Position(), at);
            ape::Vec3Sub(fromSelf, satellite->Position(), self);
            const float playerSq = ape::Vec3LengthSq(toSatellite);
            const float selfSq = ape::Vec3LengthSq(fromSelf);
            if (nearestPlayerSq > playerSq) {
                nearestPlayerSq = playerSq;
                nearestSelfSq = selfSq;
            }
            if (selfSq < 25.0f) {
                CrashIntoSatellite(i);
                return;
            }
        }
        // The player hides by a satellite closer than she is: she stops.
        if (nearestPlayerSq < 9.0f && nearestSelfSq < distSq)
            SetState(20);
        break;
    }
    case 20:
        for (int i = 0; i < 4; ++i) {
            Entity* satellite = satellites[i];
            if (!satellite)
                continue;
            ape::Vec3 fromSelf;
            ape::Vec3Sub(fromSelf, satellite->Position(), self);
            if (ape::Vec3LengthSq(fromSelf) < 25.0f) {
                CrashIntoSatellite(i);
                break;
            }
        }
        break;
    default:
        break;
    }
}

// @func 0x00056468 MsDecibelAI::Update
void MsDecibelAI::Update(float dt)
{
    entity::Entity* player = PlayerCharacter();
    if (player && !(player->HasTypeBit(kTypeBit_PlayerScripted) && player->HasTypeBit(kTypeBit_PlayerCharacter)))
        player = nullptr;
    if (target != player) {
        if (target)
            target->Release(false);
        if (player)
            player->AddRef();
    }
    target = player;
    if (!player)
        return;
    if ((character->flags & kEnt_OutOfPlay) && state != kState_Cutscene)
        return;
    if (state == kState_Gone)
        return;
    AIController::Update(dt);
    UpdateMusicNotes(dt);
    MoveJumboTron(dt);
    if (!fightSetUp) {
        // The fight is set up on the third frame.
        if (patternStep == 2)
            SetUpFight();
        else
            ++patternStep;
        return;
    }
    entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr;
    if (!gameCamera)
        return;
    auto* playerCharacter = static_cast<entity::Character*>(player);
    if (phase != -1 && playerCharacter->abilities.IsUsable(kAbility_BlockedInFight))
        playerCharacter->abilities.state[kAbility_BlockedInFight] |= entity::kAbility_Blocked;
    SetTarget(player);

    // The fight camera.
    if (fightCamera) {
        auto* strafe = static_cast<camera::StrafeCameraMode*>(fightCamera);
        strafe->SetSubject(player);
        strafe->current.height = player->transform.translation.y;
        strafe->target.height = player->transform.translation.y;
        if (state == kState_Stunned) {
            // From the stunned settings up close to the shield settings 10 m away.
            ape::Vec3 offset;
            ape::Vec3Sub(offset, player->transform.translation, transform.translation);
            const float t = std::clamp((ape::Vec3LengthSq(offset) - 2.0f) / 100.0f, 0.0f, 1.0f);
            auto lerp = [t](float from, float to) { return (to - from) * t + from; };
            SetStrafeTarget(strafe->target, g_msDecibelPlatformStunnedCamInterp,
                            lerp(g_msDecibelPlatformStunnedCamGimbalRadius, g_msDecibelPlatformShieldCamGimbalRadius),
                            lerp(g_msDecibelPlatformStunnedCamAngle, g_msDecibelPlatformShieldCamAngle),
                            lerp(g_msDecibelPlatformStunnedCamTargetYOffset, g_msDecibelPlatformShieldCamTargetYOffset));
        } else if (IsPlatformPhase(phase) && state != kState_Cutscene) {
            SetStrafeTarget(strafe->target, g_msDecibelPlatformShieldCamInterp, g_msDecibelPlatformShieldCamGimbalRadius,
                            g_msDecibelPlatformShieldCamAngle, g_msDecibelPlatformShieldCamTargetYOffset);
        } else if (phase == kPhase_Final) {
            if (state == kState_Bounce1 || state == kState_Bounce2)
                SetStrafeTarget(strafe->target, g_msDecibelFinalBounceCamInterp, g_msDecibelFinalBounceCamGimbalRadius,
                                g_msDecibelFinalBounceCamAngle, g_msDecibelFinalBounceCamTargetYOffset);
            else
                SetStrafeTarget(strafe->target, g_msDecibelFinalCamInterp, g_msDecibelFinalCamGimbalRadius,
                                g_msDecibelFinalCamAngle, g_msDecibelFinalCamTargetYOffset);
        } else {
            gameCamera->RemoveMode(0.0f, fightCamera);
            delete fightCamera;
            fightCamera = nullptr;
        }
    } else if ((IsPlatformPhase(phase) && state != kState_Cutscene) || phase == kPhase_Final) {
        fightCamera = new camera::StrafeCameraMode(transform.translation.y, gameCamera, player, entity);
        gameCamera->PushMode(1.0f, fightCamera, false);
    }

    if (g_game->cutsceneQueue.Count() != 0 || state == kState_Cutscene) {
        if (state == kState_Intro)
            UpdatePlatformLanes(dt);
        return;
    }
    entity->SetCullDistance(state == kState_CounterAttack || state == kState_Stunned ? player->cullDistance : 1.0f,
                            false);
    if (shockWaveActive)
        UpdateShockWave(dt);
    if (IsPlatformPhase(phase)) {
        if (state != kState_Cutscene)
            CheckCounterAttack();
    } else if (phase == kPhase_Final) {
        KeepPlayerOnPlatform();
    }
    if (static_cast<entity::ScriptedEntity*>(player)->IsDead() && state != kState_Lost && state != kState_Won &&
        state != kState_Bounce1 && state != kState_Bounce2) {
        if (phase == kPhase_Final || (IsPlatformPhase(phase) && state != kState_Cutscene))
            SetState(kState_Won);
    }

    // Outside the final phase she stands on her patrol point (at her height).
    if (proxyPoint && phase != kPhase_Final && state != kState_Bounce1 && state != kState_Cutscene &&
        state != kState_Bounce2) {
        const ape::Vec3 at = InstancePosition(proxyPoint->object);
        transform.translation = {at.x, transform.translation.y, at.z, transform.translation.pad};
        ape::Matrix34 frame;
        ape::Matrix34FromRotationTranslation(frame, character->transform, transform.translation);
        entity->SetTransform(frame);
    }

    if (state != 2 && state != kState_Intro) {
        facing = {player->transform.translation.x - transform.translation.x,
                  player->transform.translation.y - transform.translation.y,
                  player->transform.translation.z - transform.translation.z, facing.pad};
        if (!(flags1 & kF1_FreeFacing) && ((flags1 & kF1_FlatFacing) || !CanPitch()))
            facing.y = 0.0f;
        const float inv = 1.0f / std::sqrt(facing.x * facing.x + facing.y * facing.y + facing.z * facing.z);
        facing = {facing.x * inv, facing.y * inv, facing.z * inv, facing.pad};
    }
    if (state == kState_Cutscene || g_game->cutsceneQueue.Count() != 0)
        return;
    SyncPhaseWithGoal();
}

namespace {
constexpr uint32_t kScriptState_Hit = ape::NameHash("HitFX");  // NOTE: script state names unknown
constexpr uint32_t kClip_Stagger = ape::NameHash("LeftHit");
constexpr uint32_t kClip_StaggerOtherSide = ape::NameHash("RightHit");
} // namespace

// @func 0x00057E30 MsDecibelAI::Think
bool MsDecibelAI::Think(float dt)
{
    (void)dt;
    if (state == kState_Gone)
        return false;
    entity::Entity* player = PlayerCharacter();
    if (player && !(player->HasTypeBit(kTypeBit_PlayerScripted) && player->HasTypeBit(kTypeBit_PlayerCharacter)))
        player = nullptr;
    if (!(flags1 & kF1_Hit))
        return false;
    if (player)
        static_cast<entity::Character*>(player)->StopScriptedAnimation();
    flags1 &= ~kF1_Hit;
    entity->SetScriptState(kScriptState_Hit);
    if (phase == kPhase_Final && hitsTaken >= g_msDecibelFinalHitsToCharge) {
        SetState(kState_Charge);
        return true;
    }

    // The phase's health threshold, goal event and, for the second and
    // third platforms, the jump-off point and clip of the cut scene.
    float threshold = 0.0f;
    uint32_t goalEvent = 0, jumpClip = 0, jumpPoint = 0;
    switch (phase) {
    case 9: goalEvent = ape::NameHash("Final"); break;
    case 8: goalEvent = ape::NameHash("Music"); break;
    case 7:
        threshold = g_msDecibelPlatform3HealthThreshold;
        goalEvent = ape::NameHash("Glass");
        jumpClip = ape::NameHash("TraverseD");
        jumpPoint = ape::NameHash("SPAWN_MsDecibel_TraverseD");
        break;
    case 4:
        threshold = g_msDecibelPlatform2HealthThreshold;
        goalEvent = ape::NameHash("Music");
        jumpClip = ape::NameHash("TraverseC");
        jumpPoint = ape::NameHash("SPAWN_MsDecibel_TraverseC");
        break;
    case 2:
        threshold = g_msDecibelPlatform1HealthThreshold;
        goalEvent = ape::NameHash("Glass");
        break;
    default:
        break;
    }

    auto* body = static_cast<entity::ScriptedEntity*>(character);
    if (!(body->health <= threshold)) {
        if (state != kState_Stunned)
            SetState(kState_Stunned);
        auto* anim = static_cast<components::AnimComponent*>(characterComp);
        const uint32_t clip = dodgeSide ? kClip_StaggerOtherSide : kClip_Stagger;
        if (anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0))
            currentClip = clip;
        return false;
    }

    if (goalEvent)
        PostTowerDownEvent(character, character->def ? character->def->nameHash : 0, goalEvent);
    body->health = std::fmax(0.0f, std::fmin(body->maxHealth, threshold));
    if (proxyPoint)
        proxyPoint = GetAIProxyPointTable()->AtIndex(proxyPoint->prev);
    if (fightCamera) {
        if (entity::GameCamera* gameCamera = g_game ? g_game->camera : nullptr)
            gameCamera->RemoveMode(0.0f, fightCamera);
        delete fightCamera;
        fightCamera = nullptr;
    }
    SetState(kState_Cutscene);
    if (jumpClip) {
        // NOTE: the console copies the point's matrix at +0x10.
        if (WorldObject* point = FindPointInstance(jumpPoint)) {
            transform = InstanceTransform(point);
            entity->SetTransform(transform);
        }
        auto* anim = static_cast<components::AnimComponent*>(characterComp);
        if (anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, jumpClip, 0, false, 0))
            currentClip = jumpClip;
    }
    return true;
}

} // namespace ai
} // namespace levels
} // namespace sly

// openTIT - The fishing and fencing minigames' set-up and the fishing game's
// fish and catch handling (see MinigameClasses.h).
#include "sly/gameplay/MinigameClasses.h"
#include "sly/gameplay/BvpTuning.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/game/GameMath.h"
#include "sly/camera/CameraModes.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/hud/HudManager.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/game/hud/HudType8000.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/GameCamera.h"
#include "ape/input/ApeInputDevice.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/GameMessages.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/AppRuntime.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeObj.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/levels/ai/AIController.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/levels/ScriptServices.h"
#include "ape/core/ApeString.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace gameplay {

namespace {

// Script states of the fishing game. NOTE: names unknown.
constexpr uint32_t kFishSwimSlow = 0x002237D4u;
constexpr uint32_t kFishSwimFast = 0x7B2E3209u;
constexpr uint32_t kTrackBandStates[3] = {0x623497B4u, 0x37E2E82Cu, 0x68D46DA2u};
constexpr uint32_t kCatchLanded = 0x7CA1A33Fu;
constexpr uint32_t kCatchLandedLast = 0x096F2755u;   // director script, enough fish landed
constexpr uint32_t kCatchLost = 0xB690EBCEu;
constexpr uint32_t kCatchSnapped = 0xF8AD2842u;
constexpr uint32_t kCatchTooFast = 0x6236A6FAu;
// Lost while in a tracking band (none for the last band).
constexpr uint32_t kEscapeStates[3] = {0x6AA200A6u, 0x6AA2031Eu, 0xE99C2A70u};

ape::ApeAnimScriptInstance* ScriptOf(entity::Entity* entity)
{
    return entity ? static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()) : nullptr;
}

void SetScriptStateOf(entity::Entity* entity, uint32_t state)
{
    if (ape::ApeAnimScriptInstance* script = ScriptOf(entity))
        script->SetStateAndUpdate(state);
}

// Fishing script variables and components. NOTE: names unknown.
constexpr uint32_t kVar_LineObject = 0xE2E7A2C0u;   // object stretched to the hooked catch
constexpr uint32_t kVar_LineLength = 0x2B055B79u;   // its length at scale 1
constexpr float kDefaultLineLength = 5.0f;
constexpr uint32_t kComp_IdleLine = 0xA848D08Eu;    // shown while nothing is hooked
// NOTE: catches whose AI is in state 8 are not offered.
constexpr int kAIState_NotCatchable = 8;

} // namespace

// @func 0x003D8B34 FencingMinigame::FencingMinigame
// NOTE: the meaning of flags1C bit 3 is unknown.
FencingMinigame::FencingMinigame(SlyGame* gameIn, const void* configIn, uint32_t scriptLibraryIn,
                                 uint32_t scriptNameIn, void* ownerIn)
    : Minigame(gameIn, scriptLibraryIn, scriptNameIn, ownerIn), config(configIn)
{
    flags1C |= 0x8u;
}

// @func 0x003B3148 FishingMinigame::FishingMinigame
// NOTE: the meaning of flags1C bit 4 is unknown.
FishingMinigame::FishingMinigame(SlyGame* gameIn, const goals::FishingConfig* configIn, uint32_t scriptLibraryIn,
                                 void* ownerIn)
    : Minigame(gameIn, scriptLibraryIn, configIn->lifetimeScript, ownerIn), catchList(0x20), config(configIn)
{
    flags1C |= 0x10u;
}

// @func 0x003B6F68 FishingMinigame::SetHudHidden
void FishingMinigame::SetHudHidden(bool hidden)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    Minigame::SetHudHidden(hidden);
    if (hidden)
        hud::ShowTextByName(-1.0f, config->capture_521131D6, nullptr, true, false, nullptr, kNoTint);
    else
        hud::ShowByName(config->capture_521131D6, true, true, false);
}

// @func 0x003B39A8 FishingMinigame::Reset
void FishingMinigame::Reset()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    // The fish body (an hkpCharacterRigidBody on the console): a capsule of
    // radius 1 around a unit segment along y, nearly frictionless, without
    // a speed limit, on collision layer 4.
    constexpr float kFishBodyRadius = 1.0f;
    constexpr float kFishBodyHalfLength = 0.5f;
    constexpr float kFishBodyMass = 1.0f;
    constexpr float kFishBodyFriction = 1e-5f;
    constexpr uint32_t kFishBodyLayer = 4;

    hooked = nullptr;
    trackBand = -1;
    catches = 0;
    reactionTime = 0.0f;
    lost = false;
    started = false;
    startDelay = 0.25f;
    if (config->general_9D597CD8)
        spawnGroup = g_spawnManager ? g_spawnManager->FindGroup(config->general_9D597CD8) : nullptr;

    SlyGame* game = GetGame();
    GamePlayer& local = game->Player(0);
    if (entity::Entity* player = local.character) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
            targeting->SetOption(false);
        player->AddRef();
        player->SetActive(true);
        if (entity::EntityComponent* body = player->GetComponent00())
            static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(false);
    }

    // The capture texts: landed so far / needed.
    hud::ShowTextByName(-1.0f, config->capture_521131D6, nullptr, true, false, nullptr, kNoTint);
    if (hud::HudObject* counter = hud::Find(config->capture_521131D6)) {
        counter->SetFieldText(ape::TempFormat("%i", int(catches)), 0);
        counter->SetFieldText(ape::TempFormat("%i", config->general_E2AB5482), 1);
    }

    if (spawnGroup) {
        spawnGroup->SetSpawnerValues(&FishingMinigame::OnCatchSpawned, this);
        spawnGroup->Activate(false);
    }

    // The fish starts in the pond frame (the spawn group's level object),
    // raised by the visual offset.
    ape::Matrix34 start = spawnGroup && spawnGroup->levelObject
                              ? reinterpret_cast<const ape::world::ApeObj*>(spawnGroup->levelObject)->GetWorld()
                              : ape::world::kWorldIdentity;
    start.translation.y += config->visualYOffset;

    if (physics::World* world = physics::CurrentWorld()) {
        physics::BodyInfo info;
        info.shape = physics::Shape::MakeCapsule({0.0f, kFishBodyHalfLength, 0.0f, 0.0f},
                                                 {0.0f, -kFishBodyHalfLength, 0.0f, 0.0f}, kFishBodyRadius);
        info.transform = start;
        info.motionType = physics::MotionType::Dynamic;
        info.mass = kFishBodyMass;
        info.friction = kFishBodyFriction;
        info.filterInfo = physics::MakeFilterInfo(kFishBodyLayer, 0);
        fishBody = new physics::Body(info);
        fishBody->SetMaxLinearVelocity(3.4028235e38f);
        world->Add(fishBody);
        fishBody->RemoveReference();   // the world holds the body; Slot21 removes it
    }
    field_6C = nullptr;

    if (config->entityDef) {
        entity::EntityPlacement placement("", nullptr);
        placement.transform = start;
        fish = entity::SpawnEntity(config->entityDef, placement);
        if (fish) {
            if (config->detectPart) {
                detectBone = fish->GetBoneByName(config->detectPart);
                if (!detectBone)
                    detectObject = entity::EntityFindObject(fish, config->detectPart);
            }
            UpdateFishPosition();
            UpdateFishAnimation();
        }
    }

    // The fishing camera: the start camera definition turned to face the
    // other way, slid along its view axis to the point level with the fish's
    // camera offset point (as UpdateCamera keeps it).
    if (entity::GameCamera* camera = game->camera) {
        ape::Matrix34 view = ape::world::kWorldIdentity;
        if (const auto* def = static_cast<const ape::world::ApeCameraDef*>(
                ape::world::FindDef(config->cameraStartDef, ape::world::kObjType_CameraDef))) {
            view = def->m_transform;
            view.xAxis = {-view.xAxis.x, -view.xAxis.y, -view.xAxis.z, view.xAxis.pad};
            view.zAxis = {-view.zAxis.x, -view.zAxis.y, -view.zAxis.z, view.zAxis.pad};
        }
        const ape::Vec3 offset = {config->cameraOffset[0], config->cameraOffset[1], config->cameraOffset[2], 0.0f};
        ape::Vec3 focus{};
        ape::Matrix34TransformPoint(focus, offset, fish ? fish->transform : ape::world::kWorldIdentity);
        const ape::Vec3& axis = view.zAxis;
        const float along = (view.translation.y - focus.y) / axis.y;
        view.translation = {focus.x + axis.x * along, focus.y + axis.y * along, focus.z + axis.z * along,
                            view.translation.pad};
        cameraMode = new camera::FixedCameraMode(camera, view, config->fov, nullptr);
        camera->PushMode(config->easeInTime, cameraMode, false);
    }

    levels::GameStateSetPauseFlag(true);
    if (hud::HudObject* meter = hud::Hud().meterB)
        static_cast<hud::HudMeter*>(meter)->Hide();
    if (entity::Entity* player = local.character) {
        if (entity::EntityTargeting(player))
            hud::HudType8000::SetFollowElementBlocked(true);
    }
}

// @func 0x003B3298 FishingMinigame::UpdateFishAnimation
void FishingMinigame::UpdateFishAnimation()
{
    if (!fish)
        return;
    const ape::Vec3 v = fish->GetVelocity();
    const bool fast = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) >= config->speedThreshold;
    const uint32_t clip = fast ? config->fish_708ACE28 : config->fish_BC0FA89F;
    const uint32_t state = fast ? kFishSwimFast : kFishSwimSlow;

    if (clip) {
        auto* anim = static_cast<components::AnimComponent*>(fish->GetCharacterComponent());
        if (anim && anim->IsDone(0, false))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0);
    }
    if (holdFishScript)
        return;
    ape::ApeAnimScriptInstance* script = ScriptOf(fish);
    if (!script || !script->IsFinished(false))
        return;
    const ape::ApeAnimScriptState* current = script->GetState();
    if (!current || current->GetNameHash() != state)
        script->SetStateAndUpdate(state);
}

// @func 0x003B4D24 FishingMinigame::SetTrackBand
// The bands are bounded by the configured threshold percents; a pull at or
// below the lowest bound is in no band, one above the highest in band 3
// (which has no state of its own).
// NOTE: the console reads the lowest bound from the word before the
// threshold table, which the goal's parser leaves zero.
void FishingMinigame::SetTrackBand(float percent)
{
    int band = -1;
    float bound = 0.0f;
    while (band < 3 && percent > bound) {
        ++band;
        if (band < 3)
            bound = config->trackThresholds[band];
    }
    if (band == -1 || band == trackBand)
        return;
    trackBand = band;
    if (band > 2)
        return;
    const uint32_t state = kTrackBandStates[band];
    SetScriptStateOf(fish, state);
    if (hooked)
        SetScriptStateOf(hooked->entity, state);
    if (script)
        script->SetStateAndUpdate(state);
}

// @func 0x003B4A44 FishingMinigame::EndCatch
// The capture element is put away. Landed, the fish and the catch play the
// landed state and the director script too, or its final state once the
// configured number of fish has been landed. Lost, each first plays the
// lost state and then the reason: snapped, too fast, or the band's escape.
void FishingMinigame::EndCatch(bool caught, bool snapped, bool tooFast)
{
    hud::ShowByName(config->capture_B908B96B, true, true, false);
    const uint32_t escape = (trackBand >= 0 && trackBand <= 2) ? kEscapeStates[trackBand] : 0u;
    const uint32_t reason = snapped ? kCatchSnapped : (tooFast ? kCatchTooFast : escape);
    auto play = [&](ape::ApeAnimScriptInstance* target, uint32_t landedState) {
        if (!target)
            return;
        if (caught) {
            target->SetStateAndUpdate(landedState);
        } else {
            target->SetStateAndUpdate(kCatchLost);
            target->SetStateAndUpdate(reason);
        }
    };

    play(ScriptOf(fish), kCatchLanded);
    holdFishScript = 0;
    if (hooked)
        play(ScriptOf(hooked->entity), kCatchLanded);
    const uint32_t needed = static_cast<uint32_t>(config->general_E2AB5482);
    play(script, catches < needed ? kCatchLanded : kCatchLandedLast);

    trackBand = -1;
    hooked = nullptr;
}

// @func 0x003B5388 FishingMinigame::PublishTrackValue
void FishingMinigame::PublishTrackValue()
{
    constexpr uint32_t kVar_Track = 0xE965B9B4u;
    constexpr uint32_t kState_Track = 0xAAC9DC92u;
    auto publish = [this](ape::ApeAnimScriptInstance* target) {
        if (!target)
            return;
        ape::ApeAnimScriptVar* var = target->FindVar(kVar_Track);
        if (var && var->GetType() == ape::AnimScriptVarType::Float)
            static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(config->track_E965B9B4);
        target->SetStateAndUpdate(kState_Track);
    };
    publish(ScriptOf(fish));
    if (hooked)
        publish(ScriptOf(hooked->entity));
    publish(script);
}

// @func 0x003B6420 FishingMinigame::UpdateCamera
void FishingMinigame::UpdateCamera(float dt)
{
    constexpr float kSettled = 1e-5f;
    camera::FixedCameraMode* mode = cameraMode;
    if (!mode)
        return;
    float targetFov = hooked ? config->camera_0460BCBD : config->fov;
    if (std::fabs(mode->fov - targetFov) >= kSettled)
        targetFov = ApproachExp(mode->fov, targetFov, config->fovInterp, dt);
    mode->fov = targetFov;

    ape::Matrix34 view = mode->transform;
    const ape::Vec3 offset = {config->cameraOffset[0], config->cameraOffset[1], config->cameraOffset[2], 0.0f};
    ape::Vec3 focus{};
    ape::Matrix34TransformPoint(focus, offset, fish ? fish->transform : ape::world::kWorldIdentity);
    // The point of the camera's view line through the focus at the
    // camera's height.
    const ape::Vec3& axis = view.zAxis;
    const float along = (view.translation.y - focus.y) / axis.y;
    const ape::Vec3 target = {focus.x + axis.x * along, focus.y + axis.y * along, focus.z + axis.z * along, 0.0f};
    const ape::Vec3& at = view.translation;
    if (std::fabs(target.x - at.x) >= kSettled || std::fabs(at.y - target.y) >= kSettled ||
        std::fabs(at.z - target.z) >= kSettled) {
        ape::Vec3 moved{};
        ApproachExp3(moved, config->panInterp, dt, at, target);
        view.translation = {moved.x, moved.y, moved.z, view.translation.pad};
    }
    mode->transform = view;
}

// @func 0x003B34B0 FishingMinigame::UpdateFishPosition
void FishingMinigame::UpdateFishPosition()
{
    if (fish && fishBody && fishBody->InWorld()) {
        const ape::Matrix34 frame = fishBody->Transform();
        fish->SetTransform(frame);
        fish->SetLocalTransform(frame);
        if (fish->object)
            fish->object->UpdateWorld(false, false);
        if (detectBone)
            ape::Matrix34TransformPoint(detectPoint, detectBone->model->translation, frame);
        else if (detectObject)
            detectPoint = detectObject->GetWorld().translation;
        else
            detectPoint = frame.translation;
    }
    if (fish) {
        if (entity::EntityComponent* line = fish->FindComponentById(kComp_IdleLine))
            line->SetOption(hooked == nullptr);
    }
    if (!hooked || !fish)
        return;
    ape::ApeAnimScriptInstance* fishScript = ScriptOf(fish);
    if (!fishScript)
        return;
    ape::ApeAnimScriptVar* lineVar = fishScript->FindVar(kVar_LineObject);
    if (!lineVar || lineVar->GetType() != ape::AnimScriptVarType::Object)
        return;
    ape::world::ApeObj* line = static_cast<ape::ApeAnimScriptObjectVar*>(lineVar)->GetSceneObject();
    if (!line)
        return;
    float length = kDefaultLineLength;
    if (ape::ApeAnimScriptVar* lengthVar = fishScript->FindVar(kVar_LineLength);
        lengthVar && lengthVar->GetType() == ape::AnimScriptVarType::Float)
        length = static_cast<ape::ApeAnimScriptFloatVar*>(lengthVar)->GetFloat();
    g_game->AddCallback(1, reinterpret_cast<void*>(&LineCallback), this, nullptr);
    const ape::Vec3& from = line->GetWorld().translation;
    const ape::Vec3& to = hooked->entity->Position();
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float dz = to.z - from.z;
    const float scale = std::sqrt(dx * dx + dy * dy + dz * dz) / length;
    line->SetScale({scale, scale, scale, 0.0f}, false);
}

// @func 0x003B4EC0 FishingMinigame::AttachCatch
void FishingMinigame::AttachCatch(entity::Entity* catchEntity, ape::Vec3* offset)
{
    if (offset)
        *offset = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!fish || !catchEntity)
        return;
    entity::EntityChildLink link;
    const ape::Vec3& at = catchEntity->Position();
    const ape::Vec3& origin = fish->Position();
    const ape::Vec3 delta = {at.x - origin.x, at.y - origin.y, at.z - origin.z, 0.0f};
    ape::Matrix34InvRotateVector(link.offset, delta, fish->transform);
    link.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    link.flags = entity::kChild_KeepRotation;
    link.child = catchEntity;
    fish->AttachChild(link);
    if (offset)
        *offset = link.offset;
}

// @func 0x003B5170 FishingMinigame::GrabPoint
ape::Vec3 FishingMinigame::GrabPoint(entity::Entity* target) const
{
    ape::Vec3 point = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!target)
        return point;
    const ape::Vec3 local = {config->move_C629C924[0], config->move_C629C924[1], config->move_C629C924[2], 0.0f};
    ape::Matrix34TransformPoint(point, local, target->transform);
    const ape::Matrix34& pond = spawnGroup && spawnGroup->levelObject
                                    ? reinterpret_cast<const ape::world::ApeObj*>(spawnGroup->levelObject)->GetWorld()
                                    : ape::world::kWorldIdentity;
    const ape::Vec3 shift = {config->move_9B49D0E5[0], config->move_9B49D0E5[1], config->move_9B49D0E5[2], 0.0f};
    ape::Vec3 rotated = shift;
    ape::Matrix34RotateVectorInPlace(rotated, pond);
    point.x += rotated.x;
    point.y += rotated.y;
    point.z += rotated.z;
    return point;
}

// @func 0x003B55B8 FishingMinigame::FindNearestCatch
FishingMinigame::Catch* FishingMinigame::FindNearestCatch(const ape::Vec3& point)
{
    Catch* nearest = nullptr;
    float bestDistSq = 3.4028235e38f;
    for (size_t i = 0; i < catchList.Count(); ++i) {
        Catch& candidate = catchList[i];
        entity::Entity* target = candidate.entity;
        if (!target || candidate.state != Catch::kFree)
            continue;
        if (target->listener &&
            static_cast<levels::ai::AIController*>(target->listener)->state == kAIState_NotCatchable)
            continue;
        const ape::Vec3 grab = GrabPoint(target);
        const float dx = grab.x - point.x;
        const float dz = grab.z - point.z;
        const float distSq = dx * dx + dz * dz;
        if (distSq < bestDistSq && distSq <= config->trackDistSq) {
            bestDistSq = distSq;
            nearest = &candidate;
        }
    }
    return nearest;
}

// @func 0x003B6C30 FishingMinigame::OnMessage
bool FishingMinigame::OnMessage(const Message& message)
{
    constexpr uint32_t kMsgKey_Fishing = 0x96C4050Cu;
    constexpr uint32_t kMsg_FishingLost = 0x9CB5529Eu;
    constexpr uint32_t kScript_Start = 0xCBF1C4F3u;
    constexpr uint32_t kHud_CapturePrompt = 0x569F957Fu;
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4

    const auto* goal = static_cast<const goals::Goal*>(owner);
    if (!lost && goal && goal->status == goals::kGoal_Failed) {
        lost = true;
        PostToListeners(fish, kMsgKey_Fishing, kMsg_FishingLost, 0);
        if (hooked) {
            hooked->state = Catch::kStunned;
            const float track = config->track_E965B9B4;
            const float share = track > 0.0f ? hooked->timer / track : 0.0f;
            hooked->timer = share * config->maxStunTime;
        }
        EndCatch(false, false, false);
        if (fishBody && fishBody->InWorld())
            fishBody->SetLinearVelocity({0.0f, 0.0f, 0.0f, 0.0f});
    }

    if (message.type == kMsg_Update) {
        if (hud::HudObject* meter = hud::Hud().meterB)
            static_cast<hud::HudMeter*>(meter)->Hide();
        SteerFish();
        g_game->AddCallback(0, reinterpret_cast<void*>(&RodCallback), this, nullptr);
        if (!g_game->screenFade.active)
            hud::ShowTextByName(-1.0f, kHud_CapturePrompt, nullptr, true, false, nullptr, kNoTint);
    } else if (message.type == kMsg_LateUpdate) {
        if (g_game->cutsceneQueue.Count() == 0 && !AnySequenceRunning() && !started) {
            startDelay -= message.dt;
            if (startDelay <= 0.0f && catchList.Count() >= uint32_t(config->general_E2AB5482)) {
                if (script)
                    script->SetStateAndUpdate(kScript_Start);
                started = true;
                hud::ShowTextByName(-1.0f, config->capture_521131D6, nullptr, true, false, nullptr, kNoTint);
                // The level's countdown starts running.
                if (auto* timer = static_cast<goals::GoalTimer*>(game::GetJobManager()->timerGoal))
                    timer->paused = false;
            }
        }
        UpdateFishPosition();
        UpdateCamera(message.dt);
        UpdateCatching(message.dt);
    }
    return true;
}

// @func 0x003B6760 FishingMinigame::SteerFish
// NOTE: a global flag (0x01085294, not identified) also selects the motion
// steering on the console; it is taken as clear.
void FishingMinigame::SteerFish()
{
    constexpr uint32_t kButton_Boost = 0x200u;
    if (lost)
        return;
    AppPlayer& pad = GetGame()->Player(0).Pad();

    float input[2] = {0.0f, 0.0f};   // x and z
    bool fromMotion = false;
    if (config->input_D671941C && pad.pad && pad.pad->IsPad()) {
        static ape::Vec3 samples[PadMotionHistory::kSamples * 2];
        uint32_t count = 0;
        if (pad.motion.Collect(0.25f, samples, &count)) {
            ape::Vec3 sum = {0.0f, 0.0f, 0.0f, 0.0f};
            for (uint32_t i = 0; i < count; ++i) {
                sum.x += samples[i].x;
                sum.y += samples[i].y;
                sum.z += samples[i].z;
            }
            const float n = float(count);
            sum.x /= n;
            sum.y /= n;
            sum.z /= n;
            const float length = std::sqrt(sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
            if (length > 1e-5f) {
                sum.x /= length;
                sum.z /= length;
            }
            input[0] = sum.x;
            input[1] = sum.z;
            fromMotion = true;
        }
    }
    if (!fromMotion) {
        input[0] = pad.GetAnalog(0);
        input[1] = pad.GetAnalog(1);
    }

    float scale[2] = {config->input_2443DEE4[0], config->input_2443DEE4[1]};
    if (pad.inputFlags & kButton_Boost) {
        scale[0] *= config->input_4343FBEC;
        scale[1] *= config->input_4343FBEC;
    }
    // Below the lower bound an axis keeps its raw value; between the bounds
    // it is scaled, above the upper one it is full.
    for (int i = 0; i < 2; ++i) {
        const float magnitude = std::fabs(input[i]);
        if (magnitude < config->inputRangeMin[i])
            continue;
        float value = input[i];
        if (magnitude >= config->inputRangeMax[i])
            value = input[i] < 0.0f ? -1.0f : 1.0f;
        input[i] = value * scale[i];
    }

    if (!fishBody || !fishBody->InWorld())
        return;
    ape::Vec3 velocity = {input[0], 0.0f, input[1], 0.0f};
    ape::Matrix34RotateVectorInPlace(velocity, fishBody->Transform());
    velocity.pad = 0.0f;
    fishBody->SetLinearVelocity(velocity);
}

// @func 0x003B5720 FishingMinigame::UpdateCatching
void FishingMinigame::UpdateCatching(float dt)
{
    constexpr uint32_t kButton_Land = 0x80u;
    constexpr uint32_t kMsgKey_Fishing = 0x96C4050Cu;
    constexpr uint32_t kMsg_CatchReleased = 0x9CB5529Eu;   // NOTE: name from use (sent when a catch ends)
    constexpr uint32_t kState_LandPrompt = 0x8053F8CDu;
    constexpr uint32_t kAICommand_Landed = 0x03DE9A54u;
    // Mechanic.Fishing.ExitCaptureOnSingleInput: any single button press
    // during the reaction time loses the catch at once.
    const bool anyPressLoses = g_mechanicFishingExitCaptureOnSingleInput;
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    const ape::Vec3 kUnitScale = {1.0f, 1.0f, 1.0f, 0.0f};   // 0x01164B30

    const AppPlayer& pad = GetGame()->Player(0).Pad();
    const uint32_t pressed = pad.inputFlags & pad.inputMask;
    const bool singlePress = pressed != 0 && (pressed & (pressed - 1)) == 0;
    const bool landPressed = (pressed & kButton_Land) != 0;

    UpdateFishAnimation();
    if (!hooked && !lost) {
        hooked = FindNearestCatch(detectPoint);
        if (hooked) {
            holdFishScript = 1;
            PublishTrackValue();
        }
    }

    const float trackTime = config->track_E965B9B4;
    auto shareOf = [](float time, float total) { return total > 0.0f ? time / total : 0.0f; };
    // The hooked catch gets away (stunned for its share of the stun time).
    auto escape = [&](Catch& record, bool snapped, bool tooFast) {
        record.state = Catch::kStunned;
        record.timer = shareOf(record.timer, trackTime) * config->maxStunTime;
        EndCatch(false, snapped, tooFast);
    };
    auto setStateOf = [](ape::ApeAnimScriptInstance* target, uint32_t state) {
        if (target)
            target->SetStateAndUpdate(state);
    };

    for (size_t i = 0; i < catchList.Count(); ++i) {
        Catch& record = catchList[i];
        entity::Entity* target = record.entity;
        if (!target)
            continue;
        bool finished = false;

        if (hooked && hooked->entity == target) {
            const ape::Vec3 grab = GrabPoint(target);
            const float dx = grab.x - detectPoint.x;
            const float dz = grab.z - detectPoint.z;
            if (dx * dx + dz * dz > config->trackDistSq) {
                escape(record, false, false);
            } else if (record.timer < trackTime) {
                // Tracking: the band follows the share of the track time.
                record.timer = std::clamp(record.timer + dt, 0.0f, trackTime);
                SetTrackBand(shareOf(record.timer, trackTime));
                if (record.timer >= trackTime) {
                    if (!config->general_60FC5D53)
                        hud::ShowTextByName(0.0f, config->capture_B908B96B, config->captureStr, true, false, nullptr,
                                            kNoTint);
                    setStateOf(ScriptOf(fish), kState_LandPrompt);
                    if (hooked && hooked->entity)
                        setStateOf(ScriptOf(hooked->entity), kState_LandPrompt);
                    setStateOf(script, kState_LandPrompt);
                    reactionTime = 0.0f;
                }
            } else if (config->general_60FC5D53 || landPressed) {
                // Landed (counted unless a cut scene or a sequence runs).
                if (g_game->cutsceneQueue.Count() == 0 && !AnySequenceRunning()) {
                    ++catches;
                    if (hud::HudObject* counter = hud::Find(config->capture_521131D6)) {
                        counter->SetFieldText(ape::TempFormat("%i", int(catches)), 0);
                        counter->SetFieldText(ape::TempFormat("%i", config->general_E2AB5482), 1);
                    }
                }
                record.state = Catch::kLanded;
                PostToListeners(fish, kMsgKey_Fishing, kMsg_CatchReleased, 0);
                if (auto* controller = static_cast<levels::ai::AIController*>(hooked->entity->listener))
                    controller->OnScriptCommand(kAICommand_Landed, 0, 0, 0.0f);
                record.timer = config->move_A4C44A18;
                ape::QuatFromMatrix34(record.rotation, target->transform);
                AttachCatch(hooked->entity, &record.offset);
                EndCatch(true, false, false);
            } else {
                reactionTime += dt;
                if ((anyPressLoses && singlePress) || reactionTime > config->move_AE23BF2F) {
                    PostToListeners(fish, kMsgKey_Fishing, kMsg_CatchReleased, 0);
                    escape(record, singlePress, !singlePress);
                }
            }
        } else if (record.state == Catch::kStunned) {
            record.timer -= dt;
            if (record.timer <= 0.0f) {
                record.timer = 0.0f;
                record.state = Catch::kFree;
            }
        } else if (record.state == Catch::kLanded) {
            record.timer -= dt;
            if (record.timer <= 0.0f) {
                record.timer = 0.0f;
                finished = true;
            }
            // Swing onto the fish with an eased blend (0 -> 1 over the landing time).
            const float landTime = config->move_A4C44A18;
            const float progress = landTime > 0.0f ? 1.0f - record.timer / landTime : 1.0f;
            const float blend = (ape::FastCos(3.14159265f - progress * 3.14159265f) + 1.0f) * 0.5f;
            ape::Quat fishRotation = record.rotation;
            if (fish)
                ape::QuatFromMatrix34(fishRotation, fish->transform);
            ape::Quat rotation;
            ape::QuatSlerp(rotation, record.rotation, fishRotation, blend);
            ape::Matrix34 frame;
            ape::Matrix34FromQuat(frame, rotation, target->Position());
            target->SetTransform(frame);
            // NOTE: the console also stores the new transform at +0x20.
            target->objectRestoreTransform = frame;
            target->rootMotionScale = kUnitScale;
            target->rootMotionWeight = 1.0f;
            target->flags2 |= entity::kEnt2_RootMotionDamped;
            if (fish) {
                if (entity::EntityChildLink* link = fish->FindChildLink(target)) {
                    link->offset.x = record.offset.x + (0.0f - record.offset.x) * blend;
                    link->offset.z = record.offset.z + (0.0f - record.offset.z) * blend;
                }
            }
        }

        if (record.state == Catch::kLanded) {
            if (!finished)
                continue;
            // The landed catch is done: let it go and drop its record.
            target->Release(false);
            UnregisterListener(target, true);
            catchList.RemoveAtSwap(i);
            --i;
            if (catches >= uint32_t(config->general_E2AB5482)) {
                GameEvent event;
                InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
                GetGame()->RecordEvent(0, event);
            }
            continue;
        }

        // Swimming: lifted from the pond level by the move offset as the
        // timer runs (against the stun or the track time).
        ape::Matrix34 frame = target->transform;
        const float pondY = spawnGroup && spawnGroup->levelObject
                                ? reinterpret_cast<const ape::world::ApeObj*>(spawnGroup->levelObject)->GetWorld()
                                      .translation.y
                                : 0.0f;
        const float limit = record.state == Catch::kStunned ? config->maxStunTime : trackTime;
        frame.translation.y = config->moveYOffset * shareOf(record.timer, limit) + pondY;
        target->SetTransform(frame);
        target->objectRestoreTransform = frame;   // NOTE: as above

        // The root motion of the catch is scaled by its speed scale (eased
        // towards the track speed scale while hooked).
        record.targetSpeedScale = (hooked && hooked->entity == target) ? config->trackSpeedScale : 1.0f;
        if (record.targetSpeedScale != record.speedScale)
            record.speedScale = ApproachExp(record.speedScale, record.targetSpeedScale, config->move_810AA162, dt);
        target->rootMotionScale = {kUnitScale.x * record.speedScale, kUnitScale.y * record.speedScale,
                                   kUnitScale.z * record.speedScale, 0.0f};
        target->rootMotionWeight = 1.0f;
        target->flags2 |= entity::kEnt2_RootMotionDamped;
        if (auto* critter = static_cast<levels::ai::CritterAI*>(target->listener)) {
            const bool tracked = hooked && hooked->entity == target;
            critter->SetMoveClip(tracked ? config->move_72BEA0EF : config->idleAnim);
        }
    }
}

// @func 0x003B8338 FishingMinigame::RodCallback
void FishingMinigame::RodCallback(void* unused, void* context)
{
    (void)unused;
    static_cast<FishingMinigame*>(context)->UpdateRod();
}

namespace {

// The rotation taking the unit vector `from` onto the direction of `to`
// (normalized half-way form); opposite vectors turn half way around an
// axis perpendicular to `from`, a degenerate `from` gives no rotation.
ape::Quat ShortestArc(const ape::Vec3& from, const ape::Vec3& to)
{
    const float toLength = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    const ape::Vec3 dir = {to.x / toLength, to.y / toLength, to.z / toLength, 0.0f};
    const float w = (from.x + dir.x) * from.x + (from.y + dir.y) * from.y + (from.z + dir.z) * from.z;
    if (std::fabs(w) > 0.001f) {
        ape::Quat q = {from.y * dir.z - from.z * dir.y, from.z * dir.x - from.x * dir.z,
                       from.x * dir.y - from.y * dir.x, w};
        const float inv = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
    }
    if (from.x > from.y) {
        const float length = std::sqrt(from.z * from.z + from.x * from.x);
        if (length < 0.0001f)
            return {0.0f, 0.0f, 0.0f, 1.0f};
        return {-from.z / length, 0.0f, from.x / length, 0.0f};
    }
    const float length = std::sqrt(from.y * from.y + from.z * from.z);
    if (length < 0.0001f)
        return {0.0f, 0.0f, 0.0f, 1.0f};
    return {0.0f, from.z / length, -from.y / length, 0.0f};
}

} // namespace

// @func 0x003B7050 FishingMinigame::UpdateRod
// The rod object of the level ("pivot" of instance 0x45A6A51A) is tilted by
// the first pad's motion sensors: the averaged reading of the last quarter
// second gives a sideways (x) and a forward (z) lean, each turning the up
// axis, and the combined rotation is applied to the rod's pivot.
// NOTE: the rotation is applied to the pivot every frame, as on the console.
void FishingMinigame::UpdateRod()
{
    constexpr uint32_t kObject_Rod = 0x45A6A51Au;
    const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
    ape::world::ApeObj* rod = ape::world::FindInstance(kObject_Rod, 0);
    if (!rod || rod->m_pivot == &ape::world::kWorldIdentity)
        return;

    float leanX = 0.0f;
    float leanZ = 0.0f;
    AppPlayer& pad = GetAppRuntime().players[0];
    if (pad.pad && pad.pad->IsPad()) {
        static ape::Vec3 samples[PadMotionHistory::kSamples * 2];
        uint32_t count = 0;
        if (pad.motion.Collect(0.25f, samples, &count)) {
            ape::Vec3 sum = {0.0f, 0.0f, 0.0f, 0.0f};
            for (uint32_t i = 0; i < count; ++i) {
                sum.x += samples[i].x;
                sum.y += samples[i].y;
                sum.z += samples[i].z;
            }
            const float n = float(count);
            leanX = sum.x / n;
            leanZ = sum.z / n;
            const float y = sum.y / n;
            const float length = std::sqrt(leanX * leanX + y * y + leanZ * leanZ);
            if (length > 1e-5f) {
                leanX /= length;
                leanZ /= length;
            }
        }
    }

    const ape::Quat sideways = ShortestArc(kUp, {leanX, 1.0f, 0.0f, 0.0f});
    const ape::Quat forward = ShortestArc(kUp, {0.0f, 1.0f, leanZ, 0.0f});
    ape::Quat tilt;
    ape::QuatMul(tilt, forward, sideways);
    ape::Matrix34 rotation;
    ape::Matrix34FromQuat(rotation, tilt, ape::world::kWorldZero);
    auto* pivot = const_cast<ape::Matrix34*>(rod->m_pivot);
    ape::Matrix34PreMultiply(*pivot, rotation);
    for (ape::world::ApeObj* object = rod; object; object = object->GetParent())
        object->MarkDirty();
}

// @func 0x003B4670 FishingMinigame::Slot21
void FishingMinigame::Slot21()
{
    constexpr uint32_t kHud_CapturePrompt = 0x569F957Fu;
    hud::ShowByName(kHud_CapturePrompt, false, true, false);
    if (fish && (fish->flags & entity::kEnt_Alive)) {
        fish->Release(true);
        fish = nullptr;
        detectObject = nullptr;
        detectBone = nullptr;
    }
    hud::ShowByName(config->capture_B908B96B, true, true, false);
    trackBand = -1;
    hooked = nullptr;
    // NOTE: field_6C (the body's Havok construction data) is released on
    // the console; the port keeps none.
    if (fishBody) {
        if (fishBody->InWorld())
            fishBody->GetWorld()->Remove(fishBody);
        fishBody = nullptr;
    }
    field_6C = nullptr;

    for (size_t i = 0; i < catchList.Count(); ++i) {
        entity::Entity* target = catchList[i].entity;
        UnregisterListener(target, true);
        if (target)
            target->Release(false);
    }
    catchList.Clear();
    if (spawnGroup) {
        spawnGroup->SetSpawnerValues(nullptr, nullptr);
        spawnGroup->Deactivate(false);
    }

    if (entity::GameCamera* camera = GetGame()->camera; camera && cameraMode) {
        camera->RemoveMode(config->easeOutTime, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }

    if (entity::Entity* player = GetGame()->Player(0).character) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player)) {
            targeting->SetOption(true);
            hud::HudType8000::SetFollowElementBlocked(false);
        }
        player->SetActive(false);
        player->Release(false);
        if (entity::EntityComponent* body = player->GetComponent00())
            static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(true);
    }
    hud::ShowByName(config->capture_B908B96B, true, true, false);
    hud::ShowByName(config->capture_521131D6, true, true, false);
    if (hud::HudObject* meter = hud::Hud().meterB)
        static_cast<hud::HudMeter*>(meter)->Show();
}

// @func 0x003B77D8 FishingMinigame::OnCatchSpawned
void FishingMinigame::OnCatchSpawned(WorldObject* object, void* minigame)
{
    constexpr uint32_t kMsgKey_Fishing = 0x96C4050Cu;
    constexpr size_t kMaxCatches = 0x20;
    auto* game = static_cast<FishingMinigame*>(minigame);
    auto* catchEntity = reinterpret_cast<entity::Entity*>(object);
    if (!game || !catchEntity || game->catchList.Count() == kMaxCatches)
        return;
    catchEntity->AddRef();
    RegisterListener(catchEntity, kMsgKey_Fishing, true);
    Catch record;
    record.entity = catchEntity;
    game->catchList.PushBack(record);
}

// @func 0x003B8314 FishingMinigame::LineCallback
void FishingMinigame::LineCallback(void* unused, void* context)
{
    (void)unused;
    static_cast<FishingMinigame*>(context)->UpdateLine();
}

// @func 0x003B7998 FishingMinigame::UpdateLine
// The line hangs from the parent of the fish script's line object: its
// line bone (0x906C1024) is turned so that its x axis points at the hooked
// catch (at the catch's bone 0x0021C5E0 when it has one), keeping (0,0,1)
// as the reference for its other axes, and the skeleton and object are
// brought up to date.
// NOTE: the console builds the new local matrix as aim frame * inverse of
// the bone's world frame * old local matrix; the port does the same with
// the bone's current position as the aim frame's origin.
void FishingMinigame::UpdateLine()
{
    constexpr uint32_t kBone_Line = 0x906C1024u;
    constexpr uint32_t kBone_CatchMouth = 0x0021C5E0u;
    if (!hooked || !fish)
        return;
    ape::ApeAnimScriptInstance* fishScript = ScriptOf(fish);
    ape::ApeAnimScriptVar* lineVar = fishScript ? fishScript->FindVar(kVar_LineObject) : nullptr;
    if (!lineVar || lineVar->GetType() != ape::AnimScriptVarType::Object)
        return;
    ape::world::ApeObj* line = static_cast<ape::ApeAnimScriptObjectVar*>(lineVar)->GetSceneObject();
    ape::world::ApeObj* holder = line ? line->GetParent() : nullptr;
    ape::world::ApeSkeleton* skeleton = holder ? holder->GetSkeleton() : nullptr;
    if (!skeleton)
        return;
    const int boneIndex = skeleton->FindBone(kBone_Line);
    if (boneIndex == -1)
        return;
    ape::world::ApeSkeletonBone& bone = skeleton->bones[boneIndex];

    ape::Vec3 target = hooked->entity->Position();
    if (ape::world::ApeObj* catchObject = hooked->entity->object) {
        if (ape::world::ApeSkeleton* catchSkeleton = catchObject->GetSkeleton()) {
            const int mouth = catchSkeleton->FindBone(kBone_CatchMouth);
            if (mouth != -1)
                ape::Matrix34TransformPoint(target, catchSkeleton->bones[mouth].model->translation,
                                            catchObject->GetWorld());
        }
    }

    ape::Matrix34 boneWorld;
    ape::world::Matrix34Mul(boneWorld, *bone.model, holder->GetWorld());
    const ape::Vec3& origin = boneWorld.translation;
    ape::Vec3 dir = {target.x - origin.x, target.y - origin.y, target.z - origin.z, 0.0f};
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (length <= 0.0f)
        return;
    dir = {dir.x / length, dir.y / length, dir.z / length, 0.0f};
    const ape::Vec3 reference = {0.0f, 0.0f, 1.0f, 0.0f};
    const auto cross = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
    };
    ape::Matrix34 aim;
    aim.xAxis = dir;
    aim.yAxis = cross(reference, dir);
    aim.zAxis = cross(dir, aim.yAxis);
    aim.translation = {origin.x, origin.y, origin.z, 1.0f};
    ape::Matrix34NormalizeAxes(aim);

    ape::Matrix34 toBone;
    ape::Matrix34InverseRigid(toBone, boneWorld);
    ape::Matrix34 delta;
    ape::world::Matrix34Mul(delta, aim, toBone);
    ape::Matrix34 newLocal;
    ape::world::Matrix34Mul(newLocal, delta, *bone.local);
    *bone.local = newLocal;
    holder->MarkDirty();
    skeleton->flags |= ape::world::kSkelFlag_Dirty;
    skeleton->UpdateModel();
    holder->UpdateWorld(false, false);
}

} // namespace gameplay
} // namespace sly

// openTIT - Penguin balance (PenguinBalanceMinigame): set-up, the montage
// round hooks, the game frame (slots 28/34) and the penguins hopping onto
// the board (PenguinBalanceRecord).
#include "sly/gameplay/MinigameClasses.h"

#include "sly/camera/CameraModes.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/game/hud/HudManager.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/AppRuntime.h"
#include "ape/input/ApeInputDevice.h"
#include "sly/game/GamePlayer.h"
#include "sly/anim/AnimController.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/components/AnimComponent.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/gameplay/Sequencer.h"
#include "ape/world/ApeRenderNode.h"
#include "sly/entity/EntityDef.h"
#include "crt/libc/Libc.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

// HUD elements. NOTE: names unknown.
constexpr uint32_t kHud_BalanceCounter = 0x811E9BA0u;
constexpr uint32_t kHud_BalanceBanner = 0x569F957Fu;
// Global scripts run when a round starts / ends.
constexpr uint32_t kScript_RoundStart = 0xE3B75305u;
constexpr uint32_t kScript_RoundEnd = 0x93330CE9u;
// Part of the stand-in kept hidden (the same part the other penguin games hide).
constexpr uint32_t kPart_Hidden = 0x435538CBu;
// Result text (counter fields 0 and 1) and the cutscene of a won game.
constexpr uint32_t kHud_ResultText = 0x35B15B25u;
constexpr uint32_t kCutscene_Won = 0x40877911u;
// Job variable counting the balance games won (uint). NOTE: name not recovered.
constexpr uint32_t kVar_BalanceWins = 0x1B2EEF42u;
// Configuration words.
constexpr int kConfig_ScriptName = 0;
constexpr int kConfig_CameraName = 2;
constexpr int kConfig_CameraFov = 4;
constexpr int kConfig_Word16 = 16;

void ShowEntity(entity::Entity* entity, bool visible)
{
    if (entity)
        entity->SetVisible(visible, true, true, true);
}

void SetCounterText(uint32_t element, int32_t value, uint32_t field)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%d", value);
    if (hud::HudObject* object = hud::Find(element))
        object->SetFieldText(text, field);
}

} // namespace

// @func 0x003F834C PenguinBalanceMinigame::PenguinBalanceMinigame
// NOTE: the meaning of flags1C bit 9 is unknown.
PenguinBalanceMinigame::PenguinBalanceMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibraryIn,
                                               void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibraryIn, static_cast<const uint32_t*>(configWords)[kConfig_ScriptName],
                      ownerIn),
      config(static_cast<const uint32_t*>(configWords)), penguins(4)
{
    const float* words = static_cast<const float*>(configWords);
    spawnTimer = words[kConfig_Word16];
    flags1C |= 0x200u;
}

// @func 0x003FE750 PenguinBalanceMinigame::Slot23
void PenguinBalanceMinigame::Slot23()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    flags[3] = 0;
    hud::ShowTextByName(-1.0f, kHud_BalanceCounter, nullptr, true, false, nullptr, kNoTint);
    RunGlobalScript(kScript_RoundStart);
    ShowEntity(standIn, true);
    if (standIn) {
        if (entity::Entity* part = standIn->FindDescendant(kPart_Hidden))
            part->SetVisible(false, true, true, true);
    }
    entity::GameCamera* camera = GetGame()->camera;
    if (camera && !camera->HasMode(cameraMode))
        camera->PushMode(-1.0f, cameraMode, false);
    hud::ShowTextByName(-1.0f, kHud_BalanceBanner, nullptr, true, false, nullptr, kNoTint);
}

// @func 0x003FE918 PenguinBalanceMinigame::Slot24
void PenguinBalanceMinigame::Slot24()
{
    if (!running)
        return;
    GetGame()->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kHud_BalanceCounter, false, true, false);
    RunGlobalScript(kScript_RoundEnd);
    ShowEntity(standIn, false);
    entity::GameCamera* camera = GetGame()->camera;
    if (camera && camera->HasMode(cameraMode))
        camera->RemoveMode(-1.0f, cameraMode);
    hud::ShowByName(kHud_BalanceBanner, false, true, false);
}

// @func 0x003FA828 PenguinBalanceMinigame::AimCamera
void PenguinBalanceMinigame::AimCamera()
{
    if (!cameraMode)
        return;
    const float* words = reinterpret_cast<const float*>(config);
    penguin::AimCamera(cameraMode, config[kConfig_CameraName], words[kConfig_CameraFov]);
}

// @func 0x003FA970 PenguinBalanceMinigame::Win
void PenguinBalanceMinigame::Win()
{
    if (inMontage) {
        flags[1] = flags[0] = 1;
    } else {
        resultPending = true;
        if (!field_160[1]) {
            // Outside the montage the job counts the win, the result text
            // shows the count and the won cutscene plays.
            game::JobManager* jobs = game::GetJobManager();
            if (game::Episode* job = jobs ? jobs->instance : nullptr) {
                TextField wins;
                wins.Clear();
                wins.uintValue = 1;
                wins.id = kVar_BalanceWins;
                wins.flagA = kBinding_UInt;
                job->LoadText(wins);
                ++wins.uintValue;
                job->StoreText(wins);
                SetCounterText(kHud_ResultText, static_cast<int32_t>(wins.uintValue), 0);
                SetCounterText(kHud_ResultText, 6, 1);
            }
            GetGame()->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
        }
    }
    hud::ShowByName(kHud_BalanceCounter, false, true, false);
    RunGlobalScript(kScript_RoundEnd);
    field_160[1] = 1;
    flags[0] = flags[1] = 1;
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

// @func 0x0077EF68 PenguinBalanceMinigame::Slot30
void PenguinBalanceMinigame::Slot30(bool value)
{
    field_36 = value ? 1 : 0;
    if (!prop)
        return;
    prop->SetVisible(!value, true, true, true);
    if (field_160[3])
        GetGame()->AddCallback(0, reinterpret_cast<void*>(&PenguinBalanceMinigame::FollowCallback), this, nullptr);
}

// @func 0x003FF82C PenguinBalanceMinigame::FollowCallback
void PenguinBalanceMinigame::FollowCallback(void* context, entity::Entity* owner)
{
    (void)owner;
    static_cast<PenguinBalanceMinigame*>(context)->FollowStandIn();
}

namespace {

constexpr uint32_t kObj_BalanceBoard = 0x45A6A51Au;   // world object whose pivot turns
constexpr uint32_t kBone_Carry = 0x03D69F9Cu;         // stand-in bone the prop rides on
constexpr uint32_t kBone_LeanA = 0x7E956482u;         // the two balance bones
constexpr uint32_t kBone_LeanB = 0x7E95647Cu;
constexpr float kParallelLimit = 0.001f;
constexpr float kAxisLimit = 0.0001f;
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};       // 0x01164B60

// World transform of a bone of `owner`.
ape::Matrix34 BoneWorld(const entity::Entity* owner, const ape::world::ApeSkeletonBone* bone)
{
    ape::Matrix34 world;
    ape::world::Matrix34Mul(world, *bone->model, owner->transform);
    return world;
}

// Shortest-arc rotation taking unit vector `from` onto unit vector `to`
// (any half turn about an axis perpendicular to `from` when they are opposite).
ape::Quat RotationBetween(const ape::Vec3& from, const ape::Vec3& to)
{
    const ape::Vec3 half = {from.x + to.x, from.y + to.y, from.z + to.z, 0.0f};
    const float w = half.x * from.x + half.y * from.y + half.z * from.z;
    if (std::fabs(w) > kParallelLimit) {
        ape::Quat q = {from.y * to.z - from.z * to.y, from.z * to.x - from.x * to.z,
                       from.x * to.y - from.y * to.x, w};
        const float inv = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
    }
    if (from.y < from.x) {
        const float len = std::sqrt(from.z * from.z + from.x * from.x);
        if (len < kAxisLimit)
            return {0.0f, 0.0f, 0.0f, 1.0f};
        return {-from.z / len, 0.0f, from.x / len, 0.0f};
    }
    const float len = std::sqrt(from.z * from.z + from.y * from.y);
    if (len < kAxisLimit)
        return {0.0f, 0.0f, 0.0f, 1.0f};
    return {0.0f, from.z / len, -from.y / len, 0.0f};
}

// Turns the bone (its local rotation) so that its y axis points along
// `direction` (world space).
void LeanBone(const entity::Entity* owner, ape::world::ApeSkeletonBone* bone, const ape::Vec3& direction)
{
    const ape::Matrix34 world = BoneWorld(owner, bone);
    ape::Vec3 target = direction;
    ape::Vec3 axis = world.yAxis;
    ape::Matrix34InvRotateVectorInPlace(target, world);
    ape::Matrix34InvRotateVectorInPlace(axis, world);
    const float axisInv = 1.0f / std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
    const float targetInv = 1.0f / std::sqrt(target.x * target.x + target.y * target.y + target.z * target.z);
    const ape::Vec3 from = {axis.x * axisInv, axis.y * axisInv, axis.z * axisInv, 0.0f};
    const ape::Vec3 to = {target.x * targetInv, target.y * targetInv, target.z * targetInv, 0.0f};

    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, RotationBetween(from, to), ape::world::kWorldZero);
    ape::Matrix34 local;
    ape::Matrix34MulRotation(local, turn, *bone->local);
    local.translation = bone->local->translation;
    *bone->local = local;
}

} // namespace

// @func 0x003FEAB0 PenguinBalanceMinigame::FollowStandIn
void PenguinBalanceMinigame::FollowStandIn()
{
    // The board: its own pivot (never the shared identity) turns by field_F0.
    if (field_160[2]) {
        ape::world::ApeObj* board = ape::world::FindInstance(kObj_BalanceBoard, 0);
        if (board && board->m_pivot != &ape::world::kWorldIdentity) {
            ape::Matrix34 turn;
            ape::Matrix34FromQuat(turn, field_F0, ape::world::kWorldZero);
            auto* pivot = const_cast<ape::Matrix34*>(board->m_pivot);
            ape::Matrix34 turned;
            ape::world::Matrix34Mul(turned, turn, *pivot);
            *pivot = turned;
            board->MarkDirty();
            for (ape::world::ApeObj* o = board; o; o = o->GetParent())
                o->MarkDirty();
        }
    }

    if (field_160[3]) {
        // The prop rides on the stand-in's carry bone.
        const ape::Matrix34 world = BoneWorld(standIn, standIn->GetBoneByName(kBone_Carry));
        if (prop) {
            prop->SetTransform(world);
            prop->SetVisible((standIn->flags & entity::kEnt_Visible) != 0, true, true, true);
        }
        return;
    }

    entity::GameCamera* camera = GetGame()->camera;
    if (!camera)
        return;
    // The camera's up direction rolled by the tilt about its view.
    const ape::Vec3 right = camera->transform.xAxis;
    ape::world::ApeSkeletonBone* boneA = standIn->GetBoneByName(kBone_LeanA);
    ape::world::ApeSkeletonBone* boneB = standIn->GetBoneByName(kBone_LeanB);
    const float s = ape::FastSin(-tilt);
    const float c = ape::FastCos(-tilt);
    const ape::Vec3 lean = {right.x * s + kUp.x * c, right.y * s + kUp.y * c, right.z * s + kUp.z * c, 0.0f};
    LeanBone(standIn, boneA, {-lean.x, -lean.y, -lean.z, 0.0f});
    LeanBone(standIn, boneB, lean);

    if (ape::world::ApeObj* object = standIn->object) {
        object->MarkDirty();
        if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
            skeleton->flags |= ape::world::kSkelFlag_Dirty;
    }
}

namespace {

constexpr uint32_t kScript_TipRight = 0x603D2AEEu;   // anim script states of the board
constexpr uint32_t kScript_TipLeft = 0xA7BE93F5u;
constexpr int kConfig_BobAmplitude = 8;
constexpr int kConfig_TiltLimit = 11;
constexpr float kTwoPi = 6.283f;
// Periods and phase offsets of the three bob waves.
constexpr float kBobPeriod[3] = {8.6f, 11.7f, 7.0f};
constexpr float kBobOffset[3] = {1.2f, 2.2f, 0.0f};
constexpr float kBobWeight = 0.2f;
constexpr float kTiltSpring = 5.0f;

} // namespace

// @func 0x003FA110 PenguinBalanceMinigame::UpdateBoard
void PenguinBalanceMinigame::UpdateBoard(float dt)
{
    const float* words = reinterpret_cast<const float*>(config);

    // Bob: three slow sine waves.
    float bob = boardBob;
    for (int i = 0; i < 3; ++i)
        bob += ape::FastSin(boardBobPhase[i] * kTwoPi / kBobPeriod[i] + kBobOffset[i]) *
               words[kConfig_BobAmplitude] * kBobWeight;
    for (int i = 0; i < 3; ++i)
        boardBobPhase[i] += dt;
    if (boardBobPhase[0] > kBobPeriod[0])
        boardBobPhase[0] -= kBobPeriod[0];
    if (boardBobPhase[1] > kBobPeriod[1])
        boardBobPhase[1] -= 3.7f;   // NOTE: the console wraps the second wave by 3.7, not its period
    if (boardBobPhase[2] > kBobPeriod[2])
        boardBobPhase[2] -= kBobPeriod[2];

    ape::Matrix34 bobbed = board->transform;
    bobbed.translation = { boardBase.translation.x, boardBase.translation.y + bob, boardBase.translation.z, 0.0f };
    board->SetTransform(bobbed);

    // Tilt: a damped spring towards the clamped input.
    const float limit = words[kConfig_TiltLimit];
    const float wanted = std::fmax(-limit, std::fmin(limit, boardTiltInput * limit));
    const float accel = (wanted - boardTilt) * kTiltSpring - boardTiltVelocity;
    boardTilt += boardTiltVelocity * dt + accel * 0.5f * dt * dt;
    boardTiltVelocity += accel * dt;
    if (boardTilt > limit) {
        boardTilt = limit;
        if (boardTiltVelocity > 0.0f)
            boardTiltVelocity = 0.0f;
    }
    if (boardTilt < -limit) {
        boardTilt = -limit;
        if (boardTiltVelocity < 0.0f)
            boardTiltVelocity = 0.0f;
    }
    if (boardTiltVelocity > 0.0f) {
        if (boardTipSide < 0 && board->GetAnimScript())
            board->SetScriptState(kScript_TipRight);
        boardTipSide = 1;
    } else if (boardTiltVelocity < 0.0f) {
        if (boardTipSide > 0 && board->GetAnimScript())
            board->SetScriptState(kScript_TipLeft);
        boardTipSide = -1;
    }
    boardBob = 0.0f;
    boardTiltInput = 0.0f;

    entity::GameCamera* camera = GetGame()->camera;
    if (!camera)
        return;

    // Turn the board so that its x axis follows the camera's, rolled by the tilt.
    const float radians = boardTilt * -3.1415f / 180.0f;
    const ape::Vec3 right = camera->transform.xAxis;
    const float c = ape::FastCos(radians);
    const float s = ape::FastSin(radians);
    ape::Vec3 target = { right.x * c + kUp.x * s, right.y * c + kUp.y * s, right.z * c + kUp.z * s, 0.0f };
    ape::Vec3 axis = right;
    ape::Matrix34InvRotateVectorInPlace(target, boardBase);
    ape::Matrix34InvRotateVectorInPlace(axis, boardBase);
    ape::Vec3Normalize(axis);
    ape::Vec3Normalize(target);

    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, RotationBetween(axis, target), ape::world::kWorldZero);
    ape::Matrix34 turned;
    ape::Matrix34MulRotation(turned, turn, boardBase);
    turned.translation = board->transform.translation;
    board->SetTransform(turned);
}

namespace {

constexpr uint32_t kScript_WobbleHard = 0x2874B3ADu;   // player anim script states
constexpr uint32_t kScript_Wobble = 0x287AC552u;
constexpr uint32_t kScript_Fall = 0xEA31D667u;
constexpr uint32_t kPoint_Balance = 0xD906B0C2u;       // point instance whose rotation the stand-in takes
constexpr int kConfig_LeanForce = 6;
constexpr int kConfig_LeanDamping = 7;
constexpr float kQuarterTurn = 0.785375f;

uint32_t ScriptStateHash(entity::Entity* entity)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
    const ape::ApeAnimScriptState* state = script ? script->GetState() : nullptr;
    return state ? state->GetNameHash() : 0;
}

} // namespace

// @func 0x003FAF68 PenguinBalanceMinigame::UpdateBalance
void PenguinBalanceMinigame::UpdateBalance(float dt)
{
    const float* words = reinterpret_cast<const float*>(config);
    if (!field_160[0]) {
        const float accel = (tilt * words[kConfig_LeanForce] - balanceVelocity * words[kConfig_LeanDamping]) / field_70;
        balance += balanceVelocity * dt + accel * 0.5f * dt * dt;
        balanceVelocity += accel * dt;

        // Wobble states. NOTE: as on the console, a player already in the
        // hard wobble is sent to the light one (and back on the next frame).
        const float speed = std::fabs(balanceVelocity);
        if (speed > 0.6f && ScriptStateHash(player) != kScript_WobbleHard)
            player->SetScriptState(kScript_WobbleHard);
        else if (speed > 0.2f && ScriptStateHash(player) != kScript_Wobble)
            player->SetScriptState(kScript_Wobble);

        // Falling off either end.
        auto fall = [this](bool flip) {
            if (field_160[1])
                return;
            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(player->GetAnimScript()))
                script->SetStateAndUpdate(kScript_Fall);
            if (flip)
                field_150 = { -field_150.x, -field_150.y, -field_150.z, field_150.pad };
            field_150.y += 1.0f;
            field_160[0] = 1;
        };
        if (balance > 1.0f) {
            balance = 1.0f;
            if (balanceVelocity > 0.0f)
                balanceVelocity = 0.0f;
            fall(true);
        }
        if (balance < -1.0f) {
            balance = -1.0f;
            if (balanceVelocity < 0.0f)
                balanceVelocity = 0.0f;
            fall(false);
        }
    }

    // NOTE: the console clamps (-tilt) + tilt to a quarter turn, which is
    // always zero, so the stand-in simply turns by the board tilt.
    const float tiltRadians = boardTilt * 3.1415f / 180.0f;
    float lean = -tiltRadians;
    if (lean + tiltRadians < -kQuarterTurn)
        lean = -kQuarterTurn - tiltRadians;
    if (lean + tiltRadians > kQuarterTurn)
        lean = kQuarterTurn - tiltRadians;

    if (!GetGame()->camera)
        return;
    ape::Quat turnQuat;
    ape::QuatFromAxisAngle(turnQuat, { 0.0f, 0.0f, 1.0f, 0.0f }, -lean);   // console global 0x01164B70
    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, turnQuat, ape::world::kWorldZero);
    ape::world::ApeObj* point = ape::world::FindObject(kPoint_Balance, ape::world::kObjType_PointInstance);
    if (!point)
        return;

    ape::Matrix34 placed;
    ape::Matrix34MulRotation(placed, turn, point->GetLocal());
    const ape::Matrix34& onBoard = board->transform;
    placed.translation = {
        onBoard.translation.x + onBoard.xAxis.x * field_E0.x + onBoard.yAxis.x * field_E0.y + onBoard.zAxis.x * field_E0.z,
        onBoard.translation.y + onBoard.xAxis.y * field_E0.x + onBoard.yAxis.y * field_E0.y + onBoard.zAxis.y * field_E0.z,
        onBoard.translation.z + onBoard.xAxis.z * field_E0.x + onBoard.yAxis.z * field_E0.y + onBoard.zAxis.z * field_E0.z,
        0.0f };
    standIn->SetTransform(placed);
    standIn->SetVisible(true, true, true, true);
    if (entity::Entity* part = standIn->FindDescendant(kPart_Hidden))
        part->SetVisible(false, true, true, true);
}

namespace {

constexpr uint32_t kIkGoal_FootA = 0x00239807u;   // the stand-in's two foot IK goals
constexpr uint32_t kIkGoal_FootB = 0x04A5C9FCu;
constexpr int kConfig_HoldDistance = 15;          // how far beside the feet (minus 3) the prop is held
const ape::Vec3 kAxisX = {1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B50
const ape::Vec3 kAxisZ = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70
const ape::Quat kIdentity = {0.0f, 0.0f, 0.0f, 1.0f};   // 0x01164C90

ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b, float scale)
{
    return {a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale, 0.0f};
}

ape::Quat Normalized(const ape::Quat& q)
{
    const float inv = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

// Normalised linear blend from `from` to `to` (shorter way round).
ape::Quat Nlerp(const ape::Quat& from, ape::Quat to, float t)
{
    if (from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w < 0.0f)
        to = {-to.x, -to.y, -to.z, -to.w};
    return Normalized({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t,
                       from.z + (to.z - from.z) * t, from.w + (to.w - from.w) * t});
}

} // namespace

// @func 0x003FB600 PenguinBalanceMinigame::UpdateStandIn
void PenguinBalanceMinigame::UpdateStandIn(bool readMotion)
{
    if (readMotion) {
        GetGame()->AddCallback(0, reinterpret_cast<void*>(&PenguinBalanceMinigame::FollowCallback), this, nullptr);
        // Sideways tilt of the pad, averaged over the last quarter second.
        float side = 0.0f;
        AppPlayer& pad = GetGame()->Player(0).Pad();
        if (pad.pad && pad.pad->IsPad()) {
            static ape::Vec3 samples[PadMotionHistory::kSamples * 2];
            uint32_t count = 0;
            if (pad.motion.Collect(0.25f, samples, &count)) {
                ape::Vec3 sum = {0.0f, 0.0f, 0.0f, 0.0f};
                for (uint32_t i = 0; i < count; ++i)
                    sum = Add(sum, samples[i], 1.0f);
                const float n = float(count);
                sum = {sum.x / n, sum.y / n, sum.z / n, 0.0f};
                const float length = std::sqrt(sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
                side = length > 1e-5f ? sum.x / length : sum.x;
            }
        }
        // The board pivot leans the same way.
        const float leanInv = 1.0f / std::sqrt(side * side + 1.0f);
        const ape::Vec3 leaned = {side * leanInv, leanInv, 0.0f, 0.0f};
        ape::Quat lean, none;
        ape::QuatRotationArc(lean, kUp, leaned);
        ape::QuatRotationArc(none, kUp, kUp);
        ape::Quat pivot;
        ape::QuatMul(pivot, none, lean);
        field_F0 = {pivot.x, pivot.y, pivot.z, pivot.w};
        motionTilt = side;
    }

    entity::GameCamera* camera = GetGame()->camera;
    // NOTE: the console goes on without a camera, with unset foot targets.
    if (!camera)
        return;

    // Feet: fixed spots on the stand-in at the board's balance point,
    // raised / lowered about their midpoint by the board tilt.
    const ape::Matrix34& onBoard = board->transform;
    const ape::Vec3 base = Add(Add(Add(onBoard.translation, onBoard.xAxis, field_E0.x), onBoard.yAxis, field_E0.y),
                               onBoard.zAxis, field_E0.z);
    const ape::Matrix34& body = standIn->transform;
    ape::Vec3 footA = Add(Add(Add(base, body.xAxis, 1.112f), body.yAxis, 2.09f), body.zAxis, 0.67f);
    ape::Vec3 footB = Add(Add(Add(base, body.xAxis, -0.828f), body.yAxis, 2.136f), body.zAxis, 0.654f);
    {
        const float angle = boardTilt * -3.1415f / 180.0f + motionTilt;
        const ape::Vec3 mid = {(footA.x + footB.x) * 0.5f, (footA.y + footB.y) * 0.5f, (footA.z + footB.z) * 0.5f, 0.0f};
        const float reachA = std::sqrt((footA.x - mid.x) * (footA.x - mid.x) + (footA.z - mid.z) * (footA.z - mid.z));
        const float reachB = std::sqrt((footB.x - mid.x) * (footB.x - mid.x) + (footB.z - mid.z) * (footB.z - mid.z));
        footA.y = mid.y + std::max(-0.2f, ape::FastSin(-angle) * reachA);
        footB.y = mid.y + std::max(-0.2f, ape::FastSin(angle) * reachB);
    }
    auto* controller = static_cast<anim::AnimController*>(standIn->animController);
    controller->SetIkGoalEnabled(kIkGoal_FootB, true);
    controller->SetIkGoalEnabled(kIkGoal_FootA, true);
    controller->SetIkGoalTarget(kIkGoal_FootB, footB);
    controller->SetIkGoalTarget(kIkGoal_FootA, footA);

    // The foot line and the prop's frame under the feet.
    ape::Vec3 dir = {footB.x - footA.x, footB.y - footA.y, footB.z - footA.z, 0.0f};
    {
        const float inv = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        dir = {dir.x * inv, dir.y * inv, dir.z * inv, 0.0f};
    }
    const ape::Vec3 center = Add({(footA.x + footB.x) * 0.5f, (footA.y + footB.y) * 0.5f, (footA.z + footB.z) * 0.5f, 0.0f},
                                 kUp, 0.1f);
    ape::Quat alongFeet, sideways, turned, underFeet;
    ape::QuatRotationArc(alongFeet, kUp, dir);
    ape::QuatRotationArc(sideways, kAxisX, kAxisZ);
    ape::QuatMul(turned, alongFeet, sideways);
    ape::QuatMul(underFeet, turned, sideways);
    underFeet = Normalized(underFeet);
    ape::Matrix34 propFrame;
    ape::Matrix34FromQuat(propFrame, underFeet, center);

    // Before the hop the prop is held beside the feet, turned an eighth of a turn about z.
    const float hold = reinterpret_cast<const float*>(config)[kConfig_HoldDistance] - 3.0f;
    const ape::Vec3 heldPos = Add(center, camera->transform.xAxis, hold);
    const ape::Quat eighth = {0.0f, 0.0f, ape::FastSin(0.392687f), ape::FastCos(0.392687f)};
    ape::Quat held;
    ape::QuatMul(held, eighth, underFeet);

    const bool rides = field_160[3] != 0;
    ape::Vec3 propPos = center;
    if (propHop > 0.0f && !rides) {
        const float t = 1.0f - propHop;
        const float arc = (t - 0.5f) * 2.0f;
        propPos = {heldPos.x + (center.x - heldPos.x) * t,
                   heldPos.y + (center.y - heldPos.y) * t - arc * arc + 1.0f,
                   heldPos.z + (center.z - heldPos.z) * t, 0.0f};
        ape::Matrix34FromQuat(propFrame, Nlerp(held, underFeet, t), propPos);
        prop->SetTransform(propFrame);
    } else if (propHop > 0.0f) {
        propFrame = prop->transform;
        propPos = propFrame.translation;
    } else if (!rides) {
        prop->SetTransform(propFrame);
    }

    // The player stands on the prop, rolled by the balance.
    if (!field_160[0]) {
        const float roll = balance * 3.1415f;
        const float lift = std::fabs(ape::FastSin(roll) * 0.1f) + std::fabs(ape::FastCos(roll)) * 0.3f + 0.3f;
        standPos = Add(Add(center, propFrame.yAxis, -balance * 2.3f), kUp, lift);
        const float s = ape::FastSin(roll * 0.5f);
        const ape::Quat rolled = {kAxisZ.x * s, kAxisZ.y * s, kAxisZ.z * s, ape::FastCos(roll * 0.5f)};
        ape::Matrix34 placed;
        ape::Matrix34FromQuat(placed, rolled, standPos);
        field_150 = dir;

        if (propHop > 0.0f) {
            // Jumping on from the other side of the feet.
            const float t = 1.0f - propHop;
            const float arc = (t - 0.5f) * 2.0f;
            const ape::Vec3 start = Add(center, camera->transform.xAxis, -hold);
            ape::Quat target;
            ape::QuatFromMatrix34(target, placed);
            const ape::Vec3 pos = {start.x + (standPos.x - start.x) * t, propPos.y - (arc * arc - 1.0f) * 3.0f,
                                   start.z + (standPos.z - start.z) * t, 0.0f};
            ape::Matrix34FromQuat(placed, Nlerp(kIdentity, target, t), pos);
        }
        player->SetTransform(placed);
    }

    // The stand-in leans by the pitch of the foot line.
    tilt = crt::ATan2F(dir.x * kUp.x + dir.y * kUp.y + dir.z * kUp.z, std::sqrt(dir.x * dir.x + dir.z * dir.z));
}

// ---------------------------------------------------------------------------
// The penguins hopping onto the board (PenguinBalanceRecord).

namespace {

constexpr uint32_t kDef_BalancePenguin = 0x802B5FF9u;     // the penguin definition (shared with dodge)
constexpr uint32_t kClip_BalanceSpawn = 0xD0084CD4u;
constexpr uint32_t kClip_BalanceHop = 0xDFFB7A3Cu;
constexpr uint32_t kClip_BalanceLand = 0x1F78AF19u;
constexpr uint32_t kClip_BalanceIdle = 0x002237D4u;
constexpr uint32_t kClip_BalanceJumpLeft = 0x03F572F4u;   // jumping off towards -x / +x of the camera
constexpr uint32_t kClip_BalanceJumpRight = 0x03F572EEu;
constexpr uint32_t kVar_PenguinTransform = 0x87208BC1u;   // matrix variable of the penguin's anim script
constexpr uint32_t kScript_PenguinLanded = 0x002389EBu;
constexpr uint32_t kScript_PenguinSplash = 0x922D1E67u;
// Configuration words read by the penguins.
constexpr int kWord_Height = 8;         // height above the board (also the bob amplitude)
constexpr int kWord_LateralMin = 12;
constexpr int kWord_LateralMax = 13;
constexpr int kWord_JumpTime = 14;      // hop on / jump off duration
constexpr int kWord_Along = 15;         // hop-in distance (and the tilt divisor)
constexpr int kWord_SpawnInterval = 16;
constexpr int kWord_ArcHeight = 17;
constexpr int kWord_StandMin = 19;
constexpr int kWord_StandMax = 20;
constexpr int kWord_PenguinCount = 22;
constexpr float kSplashHeight = -0.5f;  // the penguin enters the water below this height

ape::Vec3 Scaled(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
ape::Vec3 Lerp(const ape::Vec3& a, const ape::Vec3& b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 0.0f};
}
float Arc(float t)
{
    const float u = (0.5f - t) * 2.0f;
    return 1.0f - u * u;
}

// Upright frame (y up) looking along `forward` flattened.
ape::Matrix34 FacingFrame(const ape::Vec3& forward)
{
    ape::Matrix34 m = ape::world::kWorldIdentity;
    ape::Vec3 x;
    ape::Vec3Cross(x, kUp, forward);
    ape::Vec3Normalize(x);
    ape::Vec3 z;
    ape::Vec3Cross(z, x, kUp);
    ape::Vec3Normalize(z);
    m.xAxis = x;
    m.yAxis = kUp;
    m.zAxis = z;
    m.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    return m;
}

const ape::Matrix34& BoardFrame(const PenguinBalanceMinigame* game)
{
    return game->board ? game->board->transform : ape::world::kWorldIdentity;
}

entity::GameCamera* CameraOf(const PenguinBalanceMinigame* game) { return game->GetGame()->camera; }

float Uniform(uint16_t value) { return float(value) * (1.0f / 65536.0f); }

} // namespace

float PenguinBalanceRecord::Word(int i) const
{
    float value;
    std::memcpy(&value, &configCopy[i], sizeof(value));
    return value;
}

ape::Vec3 PenguinBalanceRecord::StandOffset() const
{
    const ape::Vec3& up = BoardFrame(game).yAxis;
    const ape::Vec3& right = CameraOf(game)->transform.xAxis;
    const float d = up.x * right.x + up.y * right.y + up.z * right.z;
    ape::Vec3 flat = {right.x - up.x * d, right.y - up.y * d, right.z - up.z * d, 0.0f};
    ape::Vec3Normalize(flat);
    return Scaled(flat, lateral);
}

void PenguinBalanceRecord::PlaceAtBoard(const ape::Vec3& offset)
{
    const ape::Vec3& origin = BoardFrame(game).translation;
    ape::Matrix34 m = entity->transform;
    m.translation = {offset.x + origin.x, offset.y + origin.y, offset.z + origin.z, 0.0f};
    entity->SetTransform(m);
}

// @func 0x003F6920 PenguinBalanceRecord::Init
void PenguinBalanceRecord::Init(const uint32_t* config, PenguinBalanceMinigame* owner)
{
    std::memcpy(configCopy, config, sizeof(configCopy));
    game = owner;
    state = kState_Spawned;
    timer = duration = Word(kWord_JumpTime);

    entity::GameCamera* camera = CameraOf(game);
    if (!camera)
        return;

    // A random side of the board, hop-in distance and standing spot.
    uint16_t r[3];
    penguin::RandomSteps(3, r);
    side = r[0] >= 0x8000 ? -1.0f : 1.0f;
    const float alongBase = Word(kWord_Along) - 3.0f;
    along = side * (alongBase + 3.0f * Uniform(r[1]));
    lateral = side * (Word(kWord_LateralMin) + (Word(kWord_LateralMax) - Word(kWord_LateralMin)) * Uniform(r[2]));
    const ape::Vec3& right = camera->transform.xAxis;
    hopFrom = Scaled(right, along);
    standAt = Scaled(right, lateral);

    // Facing across the board, towards its centre.
    const ape::Matrix34 frame = FacingFrame(side > 0.0f ? Scaled(right, -1.0f) : right);
    entity = penguin::SpawnActor(kDef_BalancePenguin, "PenguinBalance", frame);
    if (!entity)
        return;
    ShowEntity(entity, true);
    entity->SetTransform(frame);
    penguin::PlayClip(entity, kClip_BalanceSpawn);
}

// @func 0x003F7D20 PenguinBalanceRecord::UpdateHopOn
void PenguinBalanceRecord::UpdateHopOn(float dt)
{
    if (penguin::ClipEnded(entity))
        penguin::PlayClip(entity, kClip_BalanceHop);

    timer -= dt;
    if (CameraOf(game)) {
        // From the hop-in spot to the standing spot in an arc.
        const float t = 1.0f - std::max(timer / duration, 0.0f);
        const ape::Vec3 to = Lerp(StandOffset(), standAt, t);
        ape::Vec3 pos = Lerp(hopFrom, to, t);
        pos.y += Word(kWord_Height) + Word(kWord_ArcHeight) * Arc(t);
        if (entity)
            PlaceAtBoard(pos);
    }
    if (timer < 0.0f) {
        if (entity)
            penguin::SetScriptTransform(entity, kVar_PenguinTransform, kScript_PenguinLanded);
        state = kState_Standing;
        uint16_t r;
        penguin::RandomSteps(1, &r);
        timer = duration = Word(kWord_StandMin) + (Word(kWord_StandMax) - Word(kWord_StandMin)) * Uniform(r);
        penguin::PlayClip(entity, kClip_BalanceLand);
    }
}

// @func 0x003F7660 PenguinBalanceRecord::UpdateStanding
void PenguinBalanceRecord::UpdateStanding(float dt)
{
    if (penguin::ClipEnded(entity))
        penguin::PlayClip(entity, kClip_BalanceIdle);

    timer -= dt;
    const float t = std::max(timer / duration, 0.0f);
    // Its weight: a growing wobble pushes the board down, and it tilts
    // the board towards its side.
    const float wobble = ape::FastCos((1.0f - t) * 3.1415f * 0.5f) * ape::FastCos(t * 3.1415f * 2.0f * 2.0f + 1.57075f);
    game->boardBob += wobble * Word(kWord_Height) * 0.1f;
    game->boardTiltInput += lateral / Word(kWord_Along);

    entity::GameCamera* camera = CameraOf(game);
    if (timer < 0.0f) {
        // Time to jump off, away from the centre.
        state = kState_JumpOff;
        timer = duration = Word(kWord_JumpTime);
        if (camera) {
            const ape::Vec3& right = camera->transform.xAxis;
            ape::Matrix34 frame = FacingFrame(side < 0.0f ? Scaled(right, -1.0f) : right);
            if (entity) {
                frame.translation = entity->transform.translation;
                entity->SetTransform(frame);
            }
        }
        penguin::PlayClip(entity, side < 0.0f ? kClip_BalanceJumpLeft : kClip_BalanceJumpRight);
    }

    if (camera && entity) {
        ape::Vec3 pos = StandOffset();
        pos.y += Word(kWord_Height);
        PlaceAtBoard(pos);
    }
}

// @func 0x003F70C8 PenguinBalanceRecord::UpdateJumpOff
void PenguinBalanceRecord::UpdateJumpOff(float dt)
{
    timer -= dt;
    if (entity::GameCamera* camera = CameraOf(game)) {
        // Back past the standing spot, out in front of the camera and down
        // into the water.
        const float t = std::max(timer / duration, 0.0f);
        const float u = 1.0f - t;
        const ape::Vec3& forward = camera->transform.zAxis;
        ape::Vec3 pos = Lerp(StandOffset(), standAt, t);
        pos.x += forward.x * 6.0f * u;
        pos.y += (forward.y * 6.0f - 4.0f) * u + Word(kWord_Height) + Word(kWord_ArcHeight) * Arc(t);
        pos.z += forward.z * 6.0f * u;
        if (entity) {
            const float worldY = pos.y + BoardFrame(game).translation.y;
            if (entity->transform.translation.y > kSplashHeight && worldY <= kSplashHeight)
                penguin::SetScriptTransform(entity, kVar_PenguinTransform, kScript_PenguinSplash);
            PlaceAtBoard(pos);
        }
    }
    if (timer < 0.0f && penguin::ClipEnded(entity)) {
        state = kState_Done;
        uint16_t r;
        penguin::RandomSteps(1, &r);
        // NOTE: the console lerps between word 19 and itself here.
        timer = duration = Word(kWord_StandMin);
        entity->SetVisible(false, false, true, true);
    }
}

// @func 0x003FAB70 PenguinBalanceMinigame::UpdatePenguins
void PenguinBalanceMinigame::UpdatePenguins(float dt, bool allowSpawn)
{
    const int32_t total = int32_t(config[kWord_PenguinCount]);
    spawnTimer -= dt;
    if (spawnTimer < 0.0f && spawned < total && allowSpawn) {
        spawnTimer = reinterpret_cast<const float*>(config)[kWord_SpawnInterval];
        auto* record = new PenguinBalanceRecord();
        record->Init(config, this);
        penguins.PushBack(record);
        // Progress flag after a third and after two thirds of the penguins.
        const int32_t before = spawned++;
        for (int32_t mark : {total / 3, total * 2 / 3}) {
            if (spawned >= mark && before < mark)
                flags[3] = 1;
        }
    }

    for (uint32_t i = 0; i < penguins.Count();) {
        PenguinBalanceRecord* record = penguins[i];
        switch (record->state) {
        case PenguinBalanceRecord::kState_Spawned: record->state = PenguinBalanceRecord::kState_HopOn; break;
        case PenguinBalanceRecord::kState_HopOn: record->UpdateHopOn(dt); break;
        case PenguinBalanceRecord::kState_Standing: record->UpdateStanding(dt); break;
        case PenguinBalanceRecord::kState_JumpOff: record->UpdateJumpOff(dt); break;
        default: break;
        }
        if (record->state != PenguinBalanceRecord::kState_Done) {
            ++i;
            continue;
        }
        delete record;
        penguins.RemoveAtSwap(i);
        if (++penguinsDone == total)
            Win();
    }
}

namespace {

constexpr uint32_t kHud_StartText = 0xF6B16611u;
constexpr uint32_t kClip_StandInStart = 0x96C32576u;
constexpr uint32_t kClip_StandInBalance = 0xDB8DE820u;
constexpr uint32_t kScript_StandInSink = 0x879F2BDAu;   // anim script state of the fallen player
constexpr int kConfig_WinTime = 1;
constexpr float kDropHeight = 20.0f;      // the player and the prop start this high above the board
constexpr float kFallGravity = -4.0f;
constexpr float kSinkDepth = 0.9f;        // height above the board where the fallen player sinks
constexpr float kLostDepth = 0.3f;        // height above the board where the round is lost

void SetTargetingEnabled(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
        targeting->SetOption(enabled);
}

void ShowPart(entity::Entity* entity, uint32_t part, bool visible)
{
    if (entity::Entity* child = entity->FindDescendant(part))
        ShowEntity(child, visible);
}

void MoveKeepingRotation(entity::Entity* entity, const ape::Vec3& pos)
{
    ape::Matrix34 m = entity->transform;
    m.translation = pos;
    entity->SetTransform(m);
}

} // namespace

// @func 0x003FD8D0 PenguinBalanceMinigame::Slot28
void PenguinBalanceMinigame::Slot28(float dt)
{
    SlyGame* world = GetGame();
    const float* words = reinterpret_cast<const float*>(config);

    if (TimeInState(0) == 0.0f) {
        // First frame: player and prop drop in from above the board, the
        // stand-in waits on the balance point.
        balance = 0.0f;
        balanceVelocity = 0.0f;
        motionTilt = 0.0f;
        boardTilt = 0.0f;
        field_160[0] = field_160[1] = field_160[2] = 0;
        propHop = 1.0f;
        ape::Vec3 drop = board->transform.translation;
        drop.y += kDropHeight;
        MoveKeepingRotation(player, drop);
        MoveKeepingRotation(prop, drop);
        if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_Balance)) {
            standIn->SetActive(true);
            standIn->SetTransform(point->GetLocal());
            ShowEntity(standIn, true);
            SetTargetingEnabled(standIn, false);
            if (entity::EntityComponent* body = standIn->GetComponent00())
                levels::ai::BodySetEnabled(body, false);
            ShowPart(standIn, kPart_Hidden, false);
        }
    }

    SetTargetingEnabled(standIn, false);
    SetTargetingEnabled(world->PlayerCharacter(), false);
    // The montage drives the game without the state machine update, so
    // the state timers advance here.
    for (float& time : m_times)
        time += dt;

    if (field_160[0]) {
        // Fallen: the player drops under gravity.
        field_150.y += kFallGravity * dt;
        standPos.x += field_150.x * dt;
        standPos.y += field_150.y * dt + 0.5f * kFallGravity * dt * dt;
        standPos.z += field_150.z * dt;
        MoveKeepingRotation(player, standPos);

        const ape::Matrix34& onBoard = board->transform;
        const ape::Vec3 rel = {standPos.x - onBoard.translation.x, standPos.y - onBoard.translation.y,
                               standPos.z - onBoard.translation.z, 0.0f};
        const float height = rel.x * onBoard.yAxis.x + rel.y * onBoard.yAxis.y + rel.z * onBoard.yAxis.z;
        if (height < kSinkDepth) {
            if (ScriptStateHash(player) != kScript_StandInSink)
                player->SetScriptState(kScript_StandInSink);
            field_150.y = -1.0f;
        }
        if (height < kLostDepth && !flags[0]) {
            flags[0] = 1;   // over
            flags[2] = 1;   // lost
            hud::ShowByName(kHud_BalanceCounter, false, true, false);
            RunGlobalScript(kScript_RoundEnd);
            goals::GoalPenguinMontageGame::s_roundLost = true;
        }
    }

    SetCounterText(kHud_BalanceCounter, int32_t(balanceTime), 0);
    SetCounterText(kHud_BalanceCounter, int32_t(words[kConfig_WinTime]), 1);
    if (field_160[3])
        world->AddCallback(0, reinterpret_cast<void*>(&PenguinBalanceMinigame::FollowCallback), this, nullptr);

    if (!startText) {
        // Intro, first step: the start text and the stand-in's start clip;
        // the prop rides on the stand-in.
        startText = hud::FindType4000(kHud_StartText);
        if (!standIn)
            return;
        penguin::PlayClip(standIn, kClip_StandInStart);
        field_160[3] = 1;
        ShowEntity(prop, true);
        return;
    }

    if (!field_160[2]) {
        // Intro, second step: after the start clip the balance clip plays
        // and the game starts; until then the stand-in stands on the board.
        if (penguin::ClipEnded(standIn)) {
            penguin::PlayClip(standIn, kClip_StandInBalance);
            field_160[2] = 1;
        }
        if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_Balance)) {
            ape::Matrix34 placed;
            ape::Matrix34MulRotation(placed, ape::world::kWorldIdentity, point->GetLocal());
            ape::Matrix34TransformPoint(placed.translation, field_E0, board->transform);
            standIn->SetTransform(placed);
            ShowEntity(standIn, true);
            ShowPart(standIn, kPart_Hidden, false);
        }
        field_F0 = {0.0f, 0.0f, 0.0f, 1.0f};
        static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
        hud::ShowTextByName(-1.0f, kHud_BalanceBanner, nullptr, true, false, nullptr, kNoTint);
        hud::ShowTextByName(-1.0f, kHud_BalanceCounter, nullptr, true, false, nullptr, kNoTint);
        RunGlobalScript(kScript_RoundStart);
        UpdatePenguins(dt, true);
        UpdateBoard(dt);
        return;
    }

    // Playing. NOTE: the console asks whether the player character's (not
    // the stand-in's) default layer loops here.
    const components::AnimComponent* standInAnim = penguin::AnimOf(standIn);
    const components::AnimComponent* playerAnim = penguin::AnimOf(world->PlayerCharacter());
    if (standInAnim && standInAnim->IsDone(0, false) && !(playerAnim && playerAnim->IsLoopingLayer(0)))
        penguin::PlayClip(standIn, kClip_StandInBalance);
    if (propHop > 0.0f) {
        balanceTime = 0.0f;
        propHop -= dt;
    } else {
        field_160[3] = 0;
    }
    ShowEntity(player, true);
    if (!field_160[0])
        balanceTime += dt / field_48;
    if (balanceTime > words[kConfig_WinTime])
        Win();
    UpdatePenguins(dt, true);
    AimCamera();
    UpdateBoard(dt);
    UpdateStandIn(!field_160[3]);
    UpdateBalance(dt);
}

namespace {

constexpr uint32_t kClip_StandInLost = 0xDB8C7F6Au;
constexpr uint32_t kCutscene_Lost = 0x9718066Du;
constexpr float kIntroRush = 1.3f;       // the penguins run faster during the intro
constexpr float kIntroDamping = 0.9f;    // the balance settles during the intro

bool CutsceneOrSequenceRunning(SlyGame* game)
{
    return game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

void ClearTargeting(entity::Entity* entity)
{
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity)) {
        game::TargetingClearTargets(targeting);
        targeting->SetOption(false);
    }
}

} // namespace

// @func 0x003FC468 PenguinBalanceMinigame::HandleGameMessage
bool PenguinBalanceMinigame::HandleGameMessage(const Message& message)
{
    SlyGame* world = GetGame();
    const float* words = reinterpret_cast<const float*>(config);
    auto* goal = static_cast<goals::Goal*>(owner);
    if (!goalFailed && goal && goal->status == goals::kGoal_Failed) {
        goalFailed = true;
        hud::ShowByName(kHud_BalanceBanner, false, true, false);
        RunGlobalScript(kScript_RoundEnd);
    }
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4

    if (message.type == kMsg_Exit) {
        hud::ShowByName(kHud_BalanceBanner, false, true, false);
        RunGlobalScript(kScript_RoundEnd);
        return true;
    }
    if (message.type == kMsg_LateUpdate) {
        // Count down to the start, then set the round up.
        if (CutsceneOrSequenceRunning(world) || countdownDone)
            return true;
        countdown -= message.dt;
        if (countdown > 0.0f)
            return true;
        countdownDone = true;
        penguinsDone = 0;
        spawned = 0;
        hud::ShowTextByName(-1.0f, kHud_BalanceBanner, nullptr, true, false, nullptr, kNoTint);
        RunGlobalScript(kScript_RoundStart);
        balance = 0.0f;
        balanceVelocity = 0.0f;
        motionTilt = 0.0f;
        boardTilt = 0.0f;
        field_F0 = {0.0f, 0.0f, 0.0f, 1.0f};
        hud::ShowTextByName(-1.0f, kHud_BalanceCounter, nullptr, true, false, nullptr, kNoTint);
        field_160[0] = field_160[1] = field_160[2] = 0;
        if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_Balance)) {
            standIn->SetTransform(point->GetLocal());
            ShowEntity(standIn, true);
            ShowPart(standIn, kPart_Hidden, false);
        }
        ClearTargeting(standIn);
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    const float dt = message.dt;
    if (placePending && !CutsceneOrSequenceRunning(world)) {
        if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_Balance)) {
            standIn->SetTransform(point->GetLocal());
            ShowEntity(standIn, true);
            ShowPart(standIn, kPart_Hidden, false);
        }
        placePending = false;
    }
    if (TimeInState(0) == 0.0f) {
        // First frame: player and prop drop in from above the board.
        propHop = 1.0f;
        ape::Vec3 drop = board->transform.translation;
        drop.y += kDropHeight;
        MoveKeepingRotation(player, drop);
        MoveKeepingRotation(prop, drop);
    }

    if (field_160[0]) {
        // Fallen: the player drops under gravity; sunk below the board the
        // round is lost.
        field_150.y += kFallGravity * dt;
        standPos.x += field_150.x * dt;
        standPos.y += field_150.y * dt + 0.5f * kFallGravity * dt * dt;
        standPos.z += field_150.z * dt;
        MoveKeepingRotation(player, standPos);

        const ape::Matrix34& onBoard = board->transform;
        const ape::Vec3 rel = {standPos.x - onBoard.translation.x, standPos.y - onBoard.translation.y,
                               standPos.z - onBoard.translation.z, 0.0f};
        const float height = rel.x * onBoard.yAxis.x + rel.y * onBoard.yAxis.y + rel.z * onBoard.yAxis.z;
        if (height < kSinkDepth) {
            if (ScriptStateHash(player) != kScript_StandInSink)
                player->SetScriptState(kScript_StandInSink);
            field_150.y = -1.0f;
        }
        if (height < kLostDepth) {
            goals::GoalPenguinMontageGame::s_roundLost = true;
            if (inMontage) {
                flags[2] = 1;
                flags[0] = 1;
            } else if (!goalFailed && goal && goal->status != goals::kGoal_Failed && !flags[0]) {
                hud::ShowByName(kHud_BalanceCounter, false, true, false);
                RunGlobalScript(kScript_RoundEnd);
                penguin::PlayClip(standIn, kClip_StandInLost);
                world->QueueCutscene(kCutscene_Lost, 0, false, nullptr, 0, 0, nullptr, false, false, false);
                flags[0] = 1;
                flags[2] = 1;
                resultPending = true;
                goalFailed = true;
            }
        }
    }

    SetCounterText(kHud_BalanceCounter, int32_t(balanceTime), 0);
    SetCounterText(kHud_BalanceCounter, int32_t(words[kConfig_WinTime]), 1);

    // While the intro runs the penguins are rushed and the balance settles.
    auto introFrame = [&]() {
        UpdatePenguins(dt * kIntroRush, false);
        balance *= kIntroDamping;
        balanceVelocity *= kIntroDamping;
        motionTilt *= kIntroDamping;
        boardTilt *= kIntroDamping;
    };

    if (!flags[0]) {
        if (field_160[3])
            world->AddCallback(0, reinterpret_cast<void*>(&PenguinBalanceMinigame::FollowCallback), this, nullptr);

        if (!countdownDone) {
            propHop -= dt;
            if (CutsceneOrSequenceRunning(world))
                UpdatePenguins(dt, true);
            else
                introFrame();
            AimCamera();
            UpdateBoard(dt);
        } else if (!startText) {
            // Intro, first step: the start text and the stand-in's start
            // clip; the prop rides on the stand-in.
            startText = hud::FindType4000(kHud_StartText);
            hud::ReshowText(-1.0f, startText, nullptr, true);
            if (standIn) {
                penguin::PlayClip(standIn, kClip_StandInStart);
                field_160[3] = 1;
                ShowEntity(prop, true);
                propHop = 1.0f;
            }
            introFrame();
        } else if (!static_cast<hud::HudSubtitle*>(startText)->IsFinished() || !field_160[2]) {
            // Intro, second step: after the start clip the balance clip
            // plays; the stand-in stands on the board.
            if (penguin::ClipEnded(standIn)) {
                penguin::PlayClip(standIn, kClip_StandInBalance);
                field_160[2] = 1;
                ShowEntity(player, true);
                propHop = 1.0f;
            }
            if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_Balance)) {
                ape::Matrix34 placed;
                ape::Matrix34MulRotation(placed, ape::world::kWorldIdentity, point->GetLocal());
                ape::Matrix34TransformPoint(placed.translation, field_E0, board->transform);
                standIn->SetTransform(placed);
                ShowEntity(standIn, true);
                ShowPart(standIn, kPart_Hidden, false);
            }
            introFrame();
            penguinsDone = 0;
            spawned = 0;
            UpdateBoard(dt);
            propHop = 1.0f;
        } else {
            // Playing. NOTE: as in Slot28 the console asks whether the
            // player character's (not the stand-in's) default layer loops.
            const components::AnimComponent* standInAnim = penguin::AnimOf(standIn);
            const components::AnimComponent* playerAnim = penguin::AnimOf(world->PlayerCharacter());
            if (standInAnim && standInAnim->IsDone(0, false) && !(playerAnim && playerAnim->IsLoopingLayer(0)))
                penguin::PlayClip(standIn, kClip_StandInBalance);
            if (propHop > 0.0f) {
                balanceTime = 0.0f;
                propHop -= dt;
            } else {
                if (!field_160[0])
                    balanceTime += dt;
                field_160[3] = 0;
            }
            if (balanceTime > words[kConfig_WinTime])
                Win();
            UpdatePenguins(dt, true);
            AimCamera();
            UpdateBoard(dt);
            UpdateStandIn(!field_160[3]);
            UpdateBalance(dt);
        }
    }

    ShowPart(standIn, kPart_Hidden, false);
    ClearTargeting(standIn);
    if (CutsceneOrSequenceRunning(world)) {
        hud::ShowByName(kHud_BalanceCounter, false, true, false);
        RunGlobalScript(kScript_RoundEnd);
    }
    return true;
}

namespace {

constexpr uint32_t kPoint_PlayerReturnBalance = 0x9194CFBAu;
constexpr uint32_t kIk_HandL = 0x00239807u;   // the stand-in's arm IK goals (placed by UpdateStandIn)
constexpr uint32_t kIk_HandR = 0x04A5C9FCu;

} // namespace

// @func 0x003F9A40 PenguinBalanceMinigame::Slot21
void PenguinBalanceMinigame::Slot21()
{
    PenguinMinigame::Slot21();
    if (!running)
        return;
    static_cast<anim::AnimController*>(standIn->animController)->ClearIkGoals();
    running = false;

    SlyGame* world = GetGame();
    if (cameraMode) {
        if (world->camera)
            world->camera->RemoveMode(-1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }

    if (entity::Entity* character = world->PlayerCharacter()) {
        SetTargetingEnabled(character, true);
        character->SetActive(false);
        character->Release(false);
        if (entity::EntityComponent* body = character->GetComponent00())
            levels::ai::BodySetEnabled(body, true);
        ShowEntity(character, true);
        ape::world::ApeObj* point = penguin::FindPoint(kPoint_PlayerReturnBalance);
        if (point && !inMontage)
            MoveKeepingRotation(character, point->GetLocal().translation);
    }
    hud::ShowType4000ByName(kHud_StartText, false, true, false);
    RunGlobalScript(kScript_RoundEnd);
    startText = nullptr;
    for (PenguinBalanceRecord* record : penguins)
        delete record;
    penguins.Clear();

    auto* ik = static_cast<anim::AnimController*>(standIn->animController);
    ik->SetIkGoalEnabled(kIk_HandL, false);
    ik->SetIkGoalEnabled(kIk_HandR, false);
    // The spawned player and prop (and the montage's stand-in) go back to
    // the world. NOTE: player and prop keep their pointers, as on the console.
    if (player)
        player->flags2 |= entity::kEnt2_NoUpdate;
    if (prop)
        prop->flags2 |= entity::kEnt2_NoUpdate;
    if (standIn && inMontage)
        penguin::Retire(standIn);

    board->SetTransform(boardBase);
    if (ape::world::ApeRenderNode* node = board->object->GetRenderNode())
        ape::world::GetRenderNodeBounds(node)->flags1C &= ~ape::world::kRenderNodeBounds_ProcAnimOff;
    balance = 0.0f;
    balanceVelocity = 0.0f;
    motionTilt = 0.0f;
    boardTilt = 0.0f;
    field_80 = 0.0f;
    boardTiltVelocity = 0.0f;
}

namespace {

constexpr int kConfig_BoardName = 3;
constexpr int kConfig_CameraBlend = 5;
constexpr uint32_t kDef_BalanceEgg = 0x6E8847A9u;
constexpr uint32_t kDef_BalanceBeam = 0x627F486Bu;
// Job variable set when a balance round starts (uint). NOTE: name not recovered.
constexpr uint32_t kVar_BalanceStarted = 0x0842F228u;
// Arm chains of the stand-in's IK goals: Spine_3 (or Spine_2) to each hand.
constexpr uint32_t kBone_Spine3 = 0xB3521F37u;
constexpr uint32_t kBone_Spine2 = 0xB3521F36u;
constexpr float kStartCountdown = 0.25f;

// One arm goal (the console keeps the two goals in static records).
anim::AnimIkGoal ArmGoal(const entity::Entity* owner, uint32_t name, const char* endName, uint32_t endBone)
{
    anim::AnimIkGoal goal;
    goal.name = name;
    goal.rootBone = "Spine_3";
    goal.endBone = endName;
    goal.rootIndex = owner->FindBone(kBone_Spine3);
    if (goal.rootIndex == -1) {
        const int spine2 = owner->FindBone(kBone_Spine2);
        if (spine2 != -1) {
            goal.rootIndex = spine2;
            goal.rootBone = "Spine_2";
        }
    }
    const int end = owner->FindBone(endBone);
    if (end != -1)
        goal.endIndex = end;
    goal.enabled = false;
    return goal;
}

// Spawns `def` at the balance point's world frame, shows it (or not) and
// drops it 20 units above the point.
entity::Entity* SpawnAtBalancePoint(uint32_t def, const char* name, const ape::world::ApeObj& point, bool visible)
{
    const ape::Matrix34& at = point.GetWorld();
    entity::Entity* spawned = penguin::SpawnActor(def, name, at);
    if (!spawned)
        return nullptr;
    ShowEntity(spawned, visible);
    spawned->SetTransform(at);
    MoveKeepingRotation(spawned, {at.translation.x, at.translation.y + kDropHeight, at.translation.z, 0.0f});
    return spawned;
}

} // namespace

// @func 0x003F84E8 PenguinBalanceMinigame::Reset
void PenguinBalanceMinigame::Reset()
{
    PenguinMinigame::Reset();
    boardTipSide = 0;
    goalFailed = false;
    countdownDone = false;
    countdown = kStartCountdown;
    field_160[0] = field_160[1] = 0;
    flags[2] = flags[0] = 0;
    field_36 = 0;

    game::JobManager* jobs = game::GetJobManager();
    if (game::Episode* job = jobs ? jobs->instance : nullptr) {
        TextField started;
        started.Clear();
        started.uintValue = 1;
        started.id = kVar_BalanceStarted;
        started.flagA = kBinding_UInt;
        job->StoreText(started);
    }
    if (standIn && inMontage)
        penguin::Retire(standIn);

    SlyGame* world = GetGame();
    if (entity::Entity* character = world->PlayerCharacter()) {
        if (!inMontage) {
            standIn = character;
        } else if (character->def && character->def->nameHash) {
            standIn = penguin::SpawnActor(character->def->nameHash, "PlayerBalance", character->transform);
        }
        ClearTargeting(character);
        character->AddRef();
        character->SetActive(true);
        if (entity::EntityComponent* body = character->GetComponent00())
            levels::ai::BodySetEnabled(body, false);
        SetTargetingEnabled(standIn, false);
        if (entity::EntityComponent* body = standIn->GetComponent00())
            levels::ai::BodySetEnabled(body, false);
        standIn->SetActive(true);
        placePending = true;
    }

    const float* words = reinterpret_cast<const float*>(config);
    if (entity::GameCamera* camera = world->camera) {
        cameraMode = penguin::CreateCamera(camera, config[kConfig_CameraName], words[kConfig_CameraFov]);
        camera->PushMode(words[kConfig_CameraBlend], cameraMode, false);
    }
    if (jobs && jobs->timerGoal)
        static_cast<goals::GoalTimer*>(jobs->timerGoal)->paused = true;

    // The board: its procedural animation pauses while the game tilts it.
    board = entity::FindEntity(config[kConfig_BoardName]);
    if (board) {
        if (ape::world::ApeRenderNode* node = board->object->GetRenderNode())
            ape::world::GetRenderNodeBounds(node)->flags1C |= ape::world::kRenderNodeBounds_ProcAnimOff;
        boardBase = board->transform;
    } else {
        boardBase = ape::world::kWorldIdentity;
    }
    ape::world::ApeObj* point = penguin::FindPoint(kPoint_Balance);
    if (point) {
        const ape::Vec3& at = point->GetLocal().translation;
        const ape::Vec3 offset = {at.x - boardBase.translation.x, at.y - boardBase.translation.y,
                                  at.z - boardBase.translation.z, 0.0f};
        ape::Matrix34InvRotateVector(field_E0, offset, boardBase);
    }
    boardBob = 0.0f;
    boardBobPhase[0] = boardBobPhase[1] = boardBobPhase[2] = 0.0f;
    boardTiltInput = 0.0f;
    startText = nullptr;
    spawned = 0;
    penguinsDone = 0;
    for (PenguinBalanceRecord* record : penguins)
        delete record;
    penguins.Clear();

    // The stand-in's arms reach for the board.
    auto* controller = static_cast<anim::AnimController*>(standIn->animController);
    controller->AddIkGoal(ArmGoal(standIn, kIk_HandL, "Hand_L", kBone_LeanB));
    controller->AddIkGoal(ArmGoal(standIn, kIk_HandR, "Hand_R", kBone_LeanA));

    // The egg and the beam fall in from above the balance point.
    if (point) {
        if (entity::FindEntityDef(kDef_BalanceEgg)) {
            player = SpawnAtBalancePoint(kDef_BalanceEgg, "BalanceEgg", *point, false);
            if (player) {
                field_150 = ape::world::kWorldZero;
                standPos = ape::world::kWorldZero;
            }
        }
        if (entity::FindEntityDef(kDef_BalanceBeam))
            prop = SpawnAtBalancePoint(kDef_BalanceBeam, "BalanceBeam", *point, true);
    }

    ShowPart(standIn, kPart_Hidden, false);
    field_160[2] = field_160[3] = 0;
    running = true;
    balanceTime = 0.0f;
}

} // namespace gameplay
} // namespace sly

// openTIT - Penguin slingshot (see MinigameClasses.h): the stand-in pulls
// the level's slingshot back with the stick and shoots the seated penguin at
// a target carried by a pterodactyl. The penguin records (walk in, ride the
// band, fly, bounce, fall), the band, the pterodactyl and the game's set-up,
// message handler and montage frame.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/level/ApeGuiFile.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudPopup.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/ai/AIHooks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

// HUD elements, scripts, cutscenes.
constexpr uint32_t kHud_Counter = 0xBB9F16F3u;     // "hits / needed"
constexpr uint32_t kHud_StartText = ape::NameHash("CountDown");
constexpr uint32_t kHud_ResultText = 0x35B15B25u;
constexpr uint32_t kScript_GameStart = 0x164A530Cu;
constexpr uint32_t kScript_GameEnd = 0xB3000DC2u;
constexpr uint32_t kCutscene_Won = 0x02E6CA58u;
constexpr uint32_t kCutscene_Lost = 0xF78970B4u;
// The slingshot entity and its bones; the stand-in's hand bones.
constexpr uint32_t kEntity_Slingshot = 0x03F0D20Bu;
constexpr uint32_t kBone_Band = ape::NameHash("Shot");
constexpr uint32_t kBone_BandParent = ape::NameHash("body");
constexpr uint32_t kBone_HandA = ape::NameHash("Hand_L");
constexpr uint32_t kBone_HandB = ape::NameHash("Hand_R");
constexpr float kBandRestDepth = 0.64f;
// The slingshot's anim script states. NOTE: names from use.
constexpr uint32_t kSlingshot_Idle = ape::NameHash("Idle");
constexpr uint32_t kSlingshot_Pull = ape::NameHash("PullBack");
constexpr uint32_t kSlingshot_Release = ape::NameHash("release");
// Stand-in clips.
constexpr uint32_t kClip_StandInIdle = ape::NameHash("GettingStronger_Idle");
constexpr uint32_t kClip_StandInPull = ape::NameHash("CavemanCooper_Slingshot_Pullback");
constexpr uint32_t kClip_StandInRelease = 0x0E984C33u;
constexpr uint32_t kClip_StandInWalkBack = ape::NameHash("SlingshotWalk");
// Penguin clips and anim script states. NOTE: names from use.
constexpr uint32_t kClip_PenguinWalk = ape::NameHash("MoveFast");
constexpr uint32_t kClip_PenguinIdle = ape::NameHash("Idle");
constexpr uint32_t kClip_PenguinPulled = ape::NameHash("Taunt");
constexpr uint32_t kClip_PenguinPulledEarly = ape::NameHash("Spook");
constexpr uint32_t kClip_PenguinFly = ape::NameHash("JumpAir");
constexpr uint32_t kClip_PenguinHit = ape::NameHash("Penguin_Punch_Hit");
constexpr uint32_t kVar_Transform = ape::NameHash("Matrix");
constexpr uint32_t kState_PenguinLaunched = ape::NameHash("slingshotair");
constexpr uint32_t kState_PenguinHit = ape::NameHash("SlingshotHit");
// The pterodactyl, its target and the spline flown during the intro.
constexpr uint32_t kClip_Pterodactyl = ape::NameHash("PterodactylBaby_Fly");
constexpr uint32_t kDef_Target = 0xC5877D2Du;
constexpr uint32_t kSpline_Intro = 0xE720C39Cu;
// The level's slingshot props, hidden while the game runs.
constexpr uint32_t kSlingshotProps[] = {
    0x13032ED3u, 0x4D62ABFEu, 0x13032ED4u, 0x4D62ABDDu, 0x4D62ABDEu, 0x4D62ABBEu,
    0x4D62ABBFu, 0x4D62ABC0u, 0x13032ED5u, 0x4D62ABFCu, 0x4D62ABFDu,
};
constexpr uint32_t kPart_Hidden = ape::NameHash("CavemanCooperBone");
constexpr uint32_t kHud_MissCounter = ape::NameHash("MissCounter");
constexpr uint32_t kHud_Lives5 = 0xD45C946Eu;

constexpr ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
constexpr float kQuarterTurn = 0.7853982f;
// The penguins walk in from this far along the seat's side axis.
constexpr float kWalkInDistance = 10.0f;
// NOTE: an absolute height on the console.
constexpr float kLoadedHeight = 4.3f;
constexpr float kMaxPull = 3.0f;
constexpr float kPullRate = 5.0f;
constexpr float kStickDeadZone = 0.1f;
constexpr float kWalkBackSpeed = 0.1f * 60.0f;
constexpr float kAimDistance = 16.0f;
constexpr float kTargetDrop = 3.0f;

ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 Scale(const ape::Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s, 0.0f}; }
ape::Vec3 Neg(const ape::Vec3& a) { return {-a.x, -a.y, -a.z, 0.0f}; }
float Length(const ape::Vec3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
ape::Vec3 Normalized(const ape::Vec3& a) { return Scale(a, 1.0f / Length(a)); }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

ape::Matrix34 Frame(const ape::Vec3& x, const ape::Vec3& y, const ape::Vec3& z, const ape::Vec3& t)
{
    ape::Matrix34 m;
    m.xAxis = x;
    m.yAxis = y;
    m.zAxis = z;
    m.translation = t;
    return m;
}

ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& p)
{
    return {m.xAxis.x * p.x + m.yAxis.x * p.y + m.zAxis.x * p.z + m.translation.x,
            m.xAxis.y * p.x + m.yAxis.y * p.y + m.zAxis.y * p.z + m.translation.y,
            m.xAxis.z * p.x + m.yAxis.z * p.y + m.zAxis.z * p.z + m.translation.z, 0.0f};
}

ape::world::ApeSplineInstance* FindSpline(uint32_t nameHash)
{
    return static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance));
}

bool CutsceneOrSequenceRunning(SlyGame* game)
{
    return game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

void SetCounterText(uint32_t element, int32_t value, uint32_t field)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%d", value);
    if (hud::HudObject* object = hud::Find(element))
        object->SetFieldText(text, field);
}

void ShowEntity(entity::Entity* entity, bool visible)
{
    if (entity)
        entity->SetVisible(visible, true, true, true);
}

void HidePart(entity::Entity* entity)
{
    if (entity)
        if (entity::Entity* part = entity->FindDescendant(kPart_Hidden))
            part->SetVisible(false, true, true, true);
}

void SetTargeting(entity::Entity* entity, bool enabled)
{
    if (entity)
        if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
            targeting->SetOption(enabled);
}

void SetBody(entity::Entity* entity, bool enabled)
{
    if (entity)
        if (entity::EntityComponent* body = entity->GetComponent00())
            levels::ai::BodySetEnabled(body, enabled);
}

bool HasAnim(entity::Entity* entity) { return penguin::AnimOf(entity) != nullptr; }

void ShowPopup(hud::HudObject* popup)
{
    if (!popup)
        return;
    static_cast<hud::HudPopup*>(popup)->active = true;
    popup->SetEnabled(true, false);
}

void SetSlingshotState(entity::Entity* slingshot, uint32_t state)
{
    if (!slingshot)
        return;
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(slingshot->GetAnimScript()))
        script->SetState(state);
}

void MarkPoseDirty(entity::Entity* entity)
{
    if (ape::world::ApeObj* object = entity->object) {
        object->MarkDirty();
        if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
            skeleton->flags |= ape::world::kSkelFlag_Dirty;
    }
}

// The running job's stored copy of the empty text field is replaced.
void ClearJobText()
{
    if (game::JobManager* jobs = game::GetJobManager()) {
        if (game::Episode* job = jobs->instance) {
            TextField text;
            text.Clear();
            job->StoreText(text);
        }
    }
}

} // namespace

// ===========================================================================
// The penguins

// @func 0x0040AB98 PenguinSlingshotRecord::PenguinSlingshotRecord
PenguinSlingshotRecord::PenguinSlingshotRecord()
{
    // Defaults of the configuration copy: fov -1, blend 1, three lives.
    const float fov = -1.0f;
    const float blend = 1.0f;
    std::memcpy(&configCopy[2], &fov, 4);
    std::memcpy(&configCopy[3], &blend, 4);
    configCopy[16] = 3;
}

// @func 0x0040AD98 PenguinSlingshotRecord::Init
void PenguinSlingshotRecord::Init(const void* config, PenguinSlingshotMinigame* owner)
{
    state = kState_Spawn;
    std::memcpy(configCopy, config, sizeof(configCopy));
    game = owner;
    timer = 0.0f;
    duration = 0.0f;
    field_170 = false;
    const auto* words = static_cast<const PenguinSlingshotMinigame::Config*>(config);
    ape::world::ApeObj* seatPoint = penguin::FindPoint(words->seatPoint);
    if (!seatPoint || !entity::FindEntityDef(kDef))
        return;
    const ape::Matrix34& at = seatPoint->GetWorld();
    entity = penguin::SpawnActor(kDef, "PenguinSlingshot", at);
    if (entity) {
        entity->SetVisible(false, true, true, true);
        entity->SetScale({1.5f, 1.5f, 1.5f, 0.0f}, false);
        entity->SetTransform(at);
        if (HasAnim(entity))
            penguin::PlayClip(entity, kClip_PenguinIdle);
    }
    position = at.translation;
    seat = at.translation;
    seatForward = at.zAxis;
    seatSide = at.xAxis;
    seatFrame = at;
}

ape::Vec3 PenguinSlingshotRecord::BesideSeat(float offset) const
{
    return Sub(seat, Scale(seatSide, offset));
}

// @func 0x0040D230 PenguinSlingshotRecord::Spawn
void PenguinSlingshotRecord::Spawn()
{
    ShowEntity(entity, true);
    position = BesideSeat(kWalkInDistance);
    entity->SetTransform(Frame(Neg(seatForward), kUp, seatSide, position));
    penguin::PlayClip(entity, kClip_PenguinWalk);
    timer = 0.0f;
    maxPull = 0.0f;
    state = kState_WalkIn;
    duration = 1.0f;
}

// @func 0x0040CFA0 PenguinSlingshotRecord::WalkIn
void PenguinSlingshotRecord::WalkIn(float dt)
{
    timer += dt;
    const float t = std::min(timer / duration, 1.0f);
    position = BesideSeat(kWalkInDistance * (1.0f - t));
    entity->SetPosition(position);
    if (t != 1.0f)
        return;
    // Seated: the penguin rides the band's pocket from here.
    state = kState_Seated;
    pocketAtLoad = pocket;
    positionAtLoad = pocket;
    positionAtLoad.y = kLoadedHeight;
    timer = 0.0f;
    entity->SetTransform(seatFrame);
    if (HasAnim(entity))
        penguin::PlayClip(entity, kClip_PenguinIdle);
}

void PenguinSlingshotRecord::Launch()
{
    // The shot goes where the band was aimed: back along the seat's forward
    // axis by the pull, sideways by the side offset at the release.
    const ape::Vec3 aim = Normalized(Sub(Scale(Neg(seatForward), maxPull),
                                         Scale(seatFrame.xAxis, game->band.releasedSide)));
    const ape::Vec3 aimPoint = Add(seatFrame.translation, Scale(aim, kAimDistance));
    ape::Vec3 end = aimPoint;
    if (ape::world::ApeSplineInstance* spline = game->flyer.spline) {
        const float t = spline->FindClosestParam(aimPoint, nullptr, nullptr);
        spline->EvaluatePosition(t, end, false);
    }
    flightStart = seatFrame.translation;
    flightEnd = end;
    flightEnd.y -= kTargetDrop;
    // A harder pull flies lower and faster.
    const float power = std::clamp(maxPull / 6.0f, 0.0f, 1.0f);
    flightTime = 0.0f;
    velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    position = flightStart;
    arcHeight = (1.0f - power) * 3.0f + power;
    flightSpeed = (1.0f - power) * 0.5f + power * 3.0f;
    if (HasAnim(entity))
        penguin::PlayClip(entity, kClip_PenguinFly);
}

// @func 0x0040CA90 PenguinSlingshotRecord::WalkInAimed
void PenguinSlingshotRecord::WalkInAimed(float dt)
{
    timer += dt;
    const float t = std::min(timer / duration, 1.0f);
    position = BesideSeat(kWalkInDistance * (1.0f - t));
    const float pull = game->band.pull;
    if (!game->aiming) {
        if (pull <= 0.0f) {
            if (t <= 0.8f) {
                field_170 = false;
                state = kState_WalkIn;
                return;
            }
            Launch();
        }
    } else if (maxPull < pull) {
        maxPull = pull;
    }
    entity->SetPosition(position);
    if (t == 1.0f) {
        state = kState_Pulled;
        timer = 0.0f;
        entity->SetTransform(seatFrame);
        if (HasAnim(entity))
            penguin::PlayClip(entity, kClip_PenguinPulledEarly);
    }
}

// @func 0x0040C848 PenguinSlingshotRecord::WaitSeated
void PenguinSlingshotRecord::WaitSeated()
{
    if (!game->aiming)
        return;
    state = kState_Pulled;
    timer = 0.0f;
    // Tipped back a quarter turn into the band.
    ape::Matrix34 tilt;
    ape::Matrix34RotationX(-kQuarterTurn, tilt);
    ape::Matrix34 m = seatFrame;
    ape::Matrix34PreMultiply(m, tilt);
    entity->SetTransform(m);
    if (HasAnim(entity))
        penguin::PlayClip(entity, kClip_PenguinPulled);
}

// @func 0x0040C330 PenguinSlingshotRecord::RideBand
void PenguinSlingshotRecord::RideBand()
{
    // Follows the pocket on the ground plane (with a little extra lead).
    const ape::Vec3 moved{pocket.x - pocketAtLoad.x, 0.0f, pocket.z - pocketAtLoad.z, 0.0f};
    ape::Vec3 lead = moved;
    const float length = Length(moved);
    if (length > 1.0f)
        lead = Scale(moved, 0.2f / length);
    position = Add(Add(positionAtLoad, moved), lead);
    entity->SetPosition(position);

    const float pull = game->band.pull;
    if (maxPull < pull)
        maxPull = pull;
    if (pull > 0.0f)
        return;
    // The band snapped back: off it goes.
    Launch();
    state = kState_Flying;
    penguin::SetScriptTransform(entity, kVar_Transform, kState_PenguinLaunched);
    game->SpawnPenguinIfNone();
}

// @func 0x0040BD30 PenguinSlingshotRecord::Fly
void PenguinSlingshotRecord::Fly(float dt)
{
    if (dt == 0.0f)
        return;
    flightTime += flightSpeed * dt;
    const ape::Vec3 before = position;
    const float t = flightTime;
    position = Add(Scale(flightStart, 1.0f - t), Scale(flightEnd, t));
    const float k = (0.5f - t) * 2.0f;
    position.y += arcHeight * (1.0f - k * k);
    velocity = Scale(Sub(position, before), 1.0f / dt);
    entity->SetPosition(position);
    if (flightTime > 2.0f)
        state = kState_Gone;

    if (!game->flyer.TryHit(position))
        return;
    // A hit: the penguin bounces off.
    state = kState_Bounce;
    PenguinSlingshotMinigame& owner = *game;
    ++owner.resolved;
    const int32_t before_hits = owner.hits++;
    timer = 0.0f;
    duration = 1.0f;
    spin = 0.0f;
    velocity = Scale(velocity, 0.5f);
    velocity.y = 6.0f;
    const int32_t needed = owner.config.hitsNeeded;
    if (needed / 3 <= owner.hits && before_hits < needed / 3)
        owner.flags[3] = 1;
    if (needed * 2 / 3 <= owner.hits && before_hits < needed * 2 / 3)
        owner.flags[3] = 1;
    if (HasAnim(entity))
        penguin::PlayClip(entity, kClip_PenguinHit);
    penguin::SetScriptTransform(entity, kVar_Transform, kState_PenguinHit);
}

void PenguinSlingshotRecord::ApplySpin()
{
    const float half = spin * 0.5f;
    const ape::Quat turn{0.0f, ape::FastSin(half), 0.0f, ape::FastCos(half)};
    ape::Quat rest;
    ape::QuatFromMatrix34(rest, seatFrame);
    ape::Quat q;
    ape::QuatMul(q, turn, rest);
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, q, position);
    entity->SetTransform(m);
}

void PenguinSlingshotRecord::Ballistic(float dt, float gravity)
{
    const ape::Vec3 start = velocity;
    velocity.y += gravity * dt;
    timer += dt;
    position = Add(position, Scale(start, dt));
    position.y += gravity * 0.5f * dt * dt;
    entity->SetPosition(position);
    ApplySpin();
}

// @func 0x0040B6F0 PenguinSlingshotRecord::Bounce
void PenguinSlingshotRecord::Bounce(float dt)
{
    Ballistic(dt, -4.0f);
    if (timer > duration) {
        state = kState_Falling;
        if (velocity.y > 0.0f)
            velocity.y = -velocity.y;
        timer = 0.0f;
    }
}

// @func 0x0040B3C0 PenguinSlingshotRecord::Fall
void PenguinSlingshotRecord::Fall(float dt)
{
    Ballistic(dt, -20.0f);
    if (position.y < -10.0f)
        state = kState_Gone;
}

// ===========================================================================
// The band

// @func 0x0040D428 PenguinSlingshotMinigame::Band::Update
void PenguinSlingshotMinigame::Band::Update()
{
    if (!entity || !holder)
        return;
    ape::Vec3 at{0.0f, 0.0f, 0.0f, 0.0f};
    if (pulling) {
        // The band bone sits between the holder's hands.
        if (holder->object)
            holder->object->UpdateWorld(false, false);
        if (entity->object)
            entity->object->UpdateWorld(false, false);
        ape::world::ApeSkeletonBone* band = entity->GetBoneByName(kBone_Band);
        ape::world::ApeSkeletonBone* parent = entity->GetBoneByName(kBone_BandParent);
        ape::world::ApeSkeletonBone* handA = holder->GetBoneByName(kBone_HandA);
        ape::world::ApeSkeletonBone* handB = holder->GetBoneByName(kBone_HandB);
        if (band && parent && handA && handB) {
            const ape::Vec3 a = TransformPoint(holder->transform, handA->model->translation);
            const ape::Vec3 b = TransformPoint(holder->transform, handB->model->translation);
            ape::Vec3 local;
            ape::Matrix34InvTransformPoint(local, Scale(Add(a, b), 0.5f), entity->transform);
            // Relative to the parent bone: the band keeps its pose, moved
            // to the hands.
            const ape::Matrix34& parentPose = *parent->model;
            const ape::Matrix34& pose = *band->model;
            ape::Matrix34 relative;
            ape::Matrix34InvRotateVector(relative.xAxis, pose.xAxis, parentPose);
            ape::Matrix34InvRotateVector(relative.yAxis, pose.yAxis, parentPose);
            ape::Matrix34InvRotateVector(relative.zAxis, pose.zAxis, parentPose);
            ape::Matrix34InvTransformPoint(relative.translation, local, parentPose);
            *band->local = relative;
            MarkPoseDirty(entity);
            at = TransformPoint(entity->transform, band->model->translation);
        }
    } else if (ape::world::ApeSkeletonBone* band = entity->GetBoneByName(kBone_Band)) {
        band->local->translation.x = -side;
        band->local->translation.y = -band->def->inverseBind.translation.y;
        band->local->translation.z = kBandRestDepth - pull;
        MarkPoseDirty(entity);
        at = TransformPoint(entity->transform, band->model->translation);
    }
    pocket = at;
}

void PenguinSlingshotMinigame::Band::Spring(float dt)
{
    // A damped spring back to rest, in two steps per frame; the side
    // offset dies away.
    const float half = dt * 0.5f * dt;
    const float a0 = -(pullSpeed * damping + pull * stiffness);
    const float x1 = half * a0 + pullSpeed * dt + pull;
    const float v1 = a0 * dt + pullSpeed;
    side *= ape::KeepPerFrame(0.9f * 0.9f);
    const float a1 = -(v1 * damping + x1 * stiffness);
    pull = half * a1 + v1 * dt + x1;
    pullSpeed = a1 * dt + v1;
}

// @func 0x00413088 PenguinSlingshotMinigame::FrameCallback
void PenguinSlingshotMinigame::FrameCallback(void* owner, void* context)
{
    (void)owner;
    auto* game = static_cast<PenguinSlingshotMinigame*>(context);
    game->band.Update();
    for (PenguinSlingshotRecord* record : game->penguins)
        record->pocket = game->band.pocket;
}

// ===========================================================================
// The pterodactyl

ape::world::ApeSplineInstance* PenguinSlingshotMinigame::Flyer::PickSpline(int index) const
{
    return FindSpline(config.flightSplines[index]);
}

// @func 0x0040DBA0 PenguinSlingshotMinigame::Flyer::Init
void PenguinSlingshotMinigame::Flyer::Init(const Config& configIn, PenguinSlingshotMinigame* owner)
{
    if (pterodactyl) {
        penguin::Retire(pterodactyl);
        penguin::Retire(target);
    }
    state = kState_Spawn;
    config = configIn;
    game = owner;
    timer = 0.0f;
    duration = 5.0f;
    spline = PickSpline(ape::RandomInt(ape::g_gameRandom, 0, 2));
    // Before the game starts the intro path is flown.
    if (!game->inMontage && !game->countdownDone)
        spline = FindSpline(kSpline_Intro);
    if (pterodactyl || !spline || config.pterodactylDef == 0 || !entity::FindEntityDef(config.pterodactylDef))
        return;
    spline->Evaluate(0.0f, position, tangent, false);
    const ape::Vec3 side = Normalized(Cross(kUp, tangent));
    const ape::Vec3 up = Normalized(Cross(tangent, side));
    const ape::Matrix34 at = Frame(side, up, tangent, position);
    pterodactyl = penguin::SpawnActor(config.pterodactylDef, "Pterodactyl", at);
    if (pterodactyl) {
        pterodactyl->SetVisible(true, true, true, true);
        pterodactyl->SetTransform(at);
    }
}

void PenguinSlingshotMinigame::Flyer::SpawnTarget()
{
    speed = ape::RandomRange(0.8f, 1.5f, ape::g_gameRandom);
    penguin::Retire(target);
    reversed = ape::RandomInt(ape::g_gameRandom, 0, 3) == 1;
    const int index = ape::RandomInt(ape::g_gameRandom, 0, 2);
    timer = 0.0f;
    duration = 5.0f;
    spline = PickSpline(index);
    if (!game->inMontage && !game->countdownDone) {
        spline = FindSpline(kSpline_Intro);
        reversed = false;
    }
    state = kState_Flying;
    velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    penguin::PlayClip(pterodactyl, kClip_Pterodactyl);
    if (!spline || !entity::FindEntityDef(kDef_Target))
        return;
    spline->Evaluate(reversed ? 1.0f : 0.0f, position, tangent, false);
    if (reversed)
        tangent = Neg(tangent);
    const ape::Vec3 side = Normalized(Cross(kUp, tangent));
    const ape::Vec3 up = Normalized(Cross(tangent, side));
    ape::Vec3 x = Neg(tangent);
    ape::Vec3 z = side;
    if (reversed) {
        x = tangent;
        z = Neg(side);
    }
    const ape::Matrix34 at = Frame(x, up, z, Sub(position, kUp));
    target = penguin::SpawnActor(kDef_Target, "Target", at);
    if (target) {
        target->SetVisible(true, true, true, true);
        target->SetTransform(at);
    }
}

// @func 0x0040E6E0 PenguinSlingshotMinigame::Flyer::Fly
void PenguinSlingshotMinigame::Flyer::Fly(float dt)
{
    timer += dt * speed;
    if (timer > duration) {
        state = kState_Escaped;
        return;
    }
    float t = timer / duration;
    if (reversed)
        t = 1.0f - t;
    if (spline)
        spline->Evaluate(t, position, tangent, false);
    if (reversed)
        tangent = Neg(tangent);
    const ape::Vec3 side = Normalized(Cross(kUp, tangent));
    const ape::Vec3 up = Normalized(Cross(tangent, side));
    if (pterodactyl)
        pterodactyl->SetTransform(Frame(side, up, tangent, position));
    velocity = tangent;
    // The target hangs a unit below.
    targetPosition = Sub(position, kUp);
    if (target)
        target->SetTransform(Frame(Neg(tangent), up, side, targetPosition));
}

// @func 0x0040E400 PenguinSlingshotMinigame::Flyer::FallAway
void PenguinSlingshotMinigame::Flyer::FallAway(float dt)
{
    timer += dt;
    if (timer > duration) {
        if (stopped) {
            ShowEntity(target, false);
            ShowEntity(pterodactyl, false);
            return;
        }
        state = kState_Spawn;
    }
    position = Add(position, Scale(velocity, dt * 10.0f));
    if (pterodactyl)
        pterodactyl->SetPosition(position);
    targetPosition = Add(targetPosition, Scale(targetVelocity, dt));
    targetPosition.y += -2.0f * dt * dt;
    targetVelocity.y += -4.0f * dt;
    if (target)
        target->SetPosition(targetPosition);
}

// @func 0x0040BA58 PenguinSlingshotMinigame::Flyer::TryHit
bool PenguinSlingshotMinigame::Flyer::TryHit(const ape::Vec3& at)
{
    if (stopped || state != kState_Flying)
        return false;
    const ape::Vec3& t = targetPosition;
    const bool inside = at.y <= t.y + 5.0f && at.y >= t.y - 4.0f && at.z <= t.z + 2.0f && at.z >= t.z - 2.0f &&
                        at.x <= t.x + 4.0f && at.x >= t.x - 3.0f;
    if (!inside)
        return false;
    // The pterodactyl speeds off; the target is knocked away.
    velocity = Add(Scale(velocity, 2.0f), tangent);
    state = kState_Hit;
    timer = 0.0f;
    duration = 1.0f;
    targetVelocity = Add(Scale(tangent, 0.3f), Scale(velocity, 2.5f));
    targetVelocity.y = -6.0f;
    if (target && (target->typeBits[0] & 2u)) {
        entity::EntityHitRecord hit;
        hit.vec10 = targetVelocity;
        hit.data.knock.amount = 20.0f;
        hit.data.knock.knockback = 0.0f;
        static_cast<entity::ScriptedEntity*>(target)->OnHitCategory3(hit);
    }
    target = nullptr;
    return true;
}

// @func 0x0040EA08 PenguinSlingshotMinigame::Flyer::Update
void PenguinSlingshotMinigame::Flyer::Update(float dt)
{
    switch (state) {
    case kState_Escaped:
        state = kState_Spawn;
        // Outside the intro an escaped target costs a life.
        if (game->inMontage || game->countdownDone) {
            ++game->resolved;
            ++game->misses;
            if (game->misses == game->config.lives)
                game->Lose();
            penguin::SetPopupVariant(game->lifePopup, game->misses);
            goals::GoalPenguinMontageGame::s_roundLost = true;
        }
        break;
    case kState_Hit:
        FallAway(dt);
        break;
    case kState_Flying:
        Fly(dt);
        break;
    case kState_Spawn:
        SpawnTarget();
        break;
    default:
        break;
    }
}

// ===========================================================================
// The game

// @func 0x0040F244 PenguinSlingshotMinigame::PenguinSlingshotMinigame
PenguinSlingshotMinigame::PenguinSlingshotMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibrary,
                                                   void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibrary, static_cast<const Config*>(configWords)->scriptName, ownerIn)
{
    std::memcpy(&config, configWords, sizeof(config));
    // NOTE: the meaning of flags1C bit 13 is unknown.
    flags1C |= 0x2000u;
}

// @func 0x00410D50 PenguinSlingshotMinigame::RefreshCamera
void PenguinSlingshotMinigame::RefreshCamera()
{
    if (cameraMode)
        penguin::AimCamera(cameraMode, config.cameraName, config.cameraFov);
}

void PenguinSlingshotMinigame::PlaceStandInAndBand()
{
    ape::world::ApeObj* point = penguin::FindPoint(config.playerStart);
    if (!point || !standIn)
        return;
    const ape::Matrix34& at = point->GetLocal();
    standIn->SetTransform(at);
    standInStart = at.translation;
    aimForward = at.zAxis;
}

// @func 0x0040C1E4 PenguinSlingshotMinigame::SpawnPenguinIfNone
void PenguinSlingshotMinigame::SpawnPenguinIfNone()
{
    for (PenguinSlingshotRecord* record : penguins) {
        if (record->state <= 5)
            return;
    }
    auto* record = new PenguinSlingshotRecord();
    record->Init(&config, this);
    penguins.PushBack(record);
}

// @func 0x00410E98 PenguinSlingshotMinigame::UpdatePenguins
void PenguinSlingshotMinigame::UpdatePenguins(float dt)
{
    uint32_t i = 0;
    while (i < penguins.Count()) {
        PenguinSlingshotRecord* record = penguins[i];
        switch (record->state) {
        case PenguinSlingshotRecord::kState_Falling: record->Fall(dt); break;
        case PenguinSlingshotRecord::kState_Bounce: record->Bounce(dt); break;
        case PenguinSlingshotRecord::kState_Flying: record->Fly(dt); break;
        case PenguinSlingshotRecord::kState_Pulled: record->RideBand(); break;
        case PenguinSlingshotRecord::kState_Seated: record->WaitSeated(); break;
        case PenguinSlingshotRecord::kState_WalkInAimed: record->WalkInAimed(dt); break;
        case PenguinSlingshotRecord::kState_WalkIn: record->WalkIn(dt); break;
        case PenguinSlingshotRecord::kState_Spawn: record->Spawn(); break;
        default: break;
        }
        if (penguins[i]->state == PenguinSlingshotRecord::kState_Gone) {
            delete penguins[i];
            penguins.RemoveAtSwap(i);
        } else {
            ++i;
        }
    }
}

// @func 0x00411088 PenguinSlingshotMinigame::UpdateAimInput
void PenguinSlingshotMinigame::UpdateAimInput(float dt)
{
    float stickX = 0.0f;
    float stickY = 0.0f;
    const float stick = penguin::ReadStick(GetGame(), stickX, stickY);

    // The band can be taken only with the stand-in back at its start.
    components::AnimComponent* anim = penguin::AnimOf(standIn);
    bool atStart = true;
    if (returning || (anim && anim->SlotClipName(0) == kClip_StandInRelease)) {
        if (Length(Sub(standInStart, standIn->Position())) > 0.1f)
            atStart = false;
    }
    bool pull = false;
    if (stick > kStickDeadZone && atStart) {
        bool seated = false;
        for (PenguinSlingshotRecord* record : penguins)
            if (record->state == PenguinSlingshotRecord::kState_Seated)
                seated = true;
        pull = seated && stickY > kStickDeadZone;
    }
    if (!pull && aiming && atStart && stick > kStickDeadZone)
        pull = true;

    if (pull) {
        // Pulling: stick down draws the band back, sideways aims it.
        const float back = std::max(0.0f, stickY);
        if (!band.pulling) {
            band.pulling = true;
            band.pull = 0.0f;
            band.side = 0.0f;
        }
        band.pull = std::min(band.pull + dt * back * kPullRate, kMaxPull);
        band.side = std::clamp(band.side + dt * stickX * kPullRate, -kMaxPull, kMaxPull);
        const ape::Vec3 at = Sub(Add(standInStart, Scale(Neg(aimForward), band.pull)),
                                 Scale(standIn->transform.xAxis, band.side));
        standIn->SetPosition(at);
        if (!aiming && anim)
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_StandInPull, 0, false, 0);
        aiming = true;
        SetSlingshotState(band.entity, kSlingshot_Pull);
        returning = false;
        settled = false;
        return;
    }

    if (aiming) {
        // Let go.
        band.pulling = false;
        band.releasedSide = band.side;
        penguin::PlayClip(standIn, kClip_StandInRelease);
        aiming = false;
        settled = false;
        SetSlingshotState(band.entity, kSlingshot_Release);
    } else {
        bool walked = false;
        if (anim && !anim->IsLoopingLayer(0) && anim->IsDone(0, false) && !returning) {
            // The release clip ended: walk back (or just idle when close).
            if (Length(Sub(standIn->Position(), standInStart)) < 0.5f) {
                penguin::PlayClip(standIn, kClip_StandInIdle);
                settled = true;
            } else {
                penguin::PlayClip(standIn, kClip_StandInWalkBack);
                settled = false;
            }
            returning = true;
            walked = true;
        }
        if (!walked && anim && anim->IsLoopingLayer(0) && returning &&
            Length(Sub(standIn->Position(), standInStart)) < 0.5f && !settled) {
            penguin::PlayClip(standIn, kClip_StandInIdle);
            settled = true;
        }
    }

    if (returning) {
        const ape::Vec3 toStart = Sub(standInStart, standIn->Position());
        const float distance = Length(toStart);
        if (distance > 0.001f) {
            const float step = std::min(kWalkBackSpeed * dt, distance);
            standIn->SetPosition(Add(standIn->Position(), Scale(toStart, step / distance)));
        }
    }
    heldPenguin = -1;
}

// @func 0x00411AB0 PenguinSlingshotMinigame::Win
void PenguinSlingshotMinigame::Win()
{
    if (flags[1])
        return;
    if (!inMontage) {
        if (game::JobManager* jobs = game::GetJobManager()) {
            if (game::Episode* job = jobs->instance) {
                TextField text;
                text.Clear();
                job->LoadText(text);
                job->StoreText(text);
                // NOTE: the meaning of 2 and 6 is unknown.
                SetCounterText(kHud_ResultText, 2, 0);
                SetCounterText(kHud_ResultText, 6, 1);
            }
        }
        flags[1] = 1;
        resultPending = true;
        g_game->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
    } else {
        flags[1] = 1;
        flags[0] = 1;
    }
    hud::ShowByName(kHud_Counter, false, true, false);
    RunGlobalScript(kScript_GameEnd);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
    if (band.entity && band.entity->GetAnimScript()) {
        aiming = false;
        SetSlingshotState(band.entity, kSlingshot_Idle);
    }
}

// @func 0x0040E220 PenguinSlingshotMinigame::Lose
void PenguinSlingshotMinigame::Lose()
{
    if (!inMontage) {
        auto* goal = static_cast<goals::Goal*>(owner);
        if (!goalFailed && goal && goal->status != goals::kGoal_Failed && !flags[0]) {
            g_game->QueueCutscene(kCutscene_Lost, 0, false, nullptr, 0, 0, nullptr, false, false, false);
            flags[0] = 1;
            flags[2] = 1;
            RunGlobalScript(kScript_GameEnd);
            if (lifePopup)
                lifePopup->SetEnabled(false, false);
            hud::ShowByName(kHud_Counter, false, true, false);
            RunGlobalScript(kScript_GameEnd);
            resultPending = true;
            goalFailed = true;
        }
    } else {
        flags[2] = 1;
        flags[0] = 1;
    }
    if (band.entity && band.entity->GetAnimScript()) {
        aiming = false;
        SetSlingshotState(band.entity, kSlingshot_Idle);
    }
}

// @func 0x0040F460 PenguinSlingshotMinigame::Reset
void PenguinSlingshotMinigame::Reset()
{
    countdown = 0.25f;
    heldPenguin = -1;
    resolved = 0;
    hits = 0;
    goalFailed = false;
    countdownDone = false;
    field_36 = 0;
    introDone = false;
    usesStand[1] = false;
    PenguinMinigame::Reset();
    ClearJobText();
    if (standIn && inMontage)
        penguin::Retire(standIn);
    TakeOverPlayer(standIn, "PlayerBalance");
    OpenCamera(config.cameraName, config.cameraFov, config.cameraBlend);
    SetHudCounterVisible(true);
    placePending = true;
    gui = OpenHud();
    startText = nullptr;
    introDone = false;
    band.entity = entity::FindEntity(kEntity_Slingshot);
    while (penguins.Count() != 0) {
        delete penguins[penguins.Count() - 1];
        penguins.PopBack();
    }
    for (uint32_t prop : kSlingshotProps) {
        if (ape::world::ApeObj* object = ape::world::FindInstance(prop, 0))
            object->SetVisible(false, false);
    }
    flags[0] = flags[1] = flags[2] = 0;
    running = true;
    if (hud::HudObject* popup = hud::Find(config.lives == 5 ? kHud_Lives5 : kHud_MissCounter))
        lifePopup = (popup->typeFlags & hud::kHud_Popup) ? popup : nullptr;
    HidePart(GetGame()->PlayerCharacter());
    misses = 0;
    if (!inMontage)
        flyer.Init(config, this);
}

// @func 0x00412EE0 PenguinSlingshotMinigame::Slot24
void PenguinSlingshotMinigame::Slot24()
{
    SetSlingshotState(band.entity, kSlingshot_Idle);
    if (!running)
        return;
    SlyGame* world = GetGame();
    world->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kHud_Counter, false, true, false);
    RunGlobalScript(kScript_GameEnd);
    ShowEntity(standIn, false);
    entity::GameCamera* camera = world->camera;
    if (camera && camera->HasMode(cameraMode))
        camera->RemoveMode(-1.0f, cameraMode);
    const uint8_t pad = world->Player(0).padIndex;
    GetAppRuntime().players[pad < kLocalPlayerCount ? pad : 0].StopRumble();
}

// @func 0x00411D30 PenguinSlingshotMinigame::HandleGameMessage
bool PenguinSlingshotMinigame::HandleGameMessage(const Message& message)
{
    SlyGame* world = GetGame();
    auto* goal = static_cast<goals::Goal*>(owner);
    if (!goalFailed && goal && goal->status == goals::kGoal_Failed)
        goalFailed = true;
    const float dt = message.dt;

    if (message.type == kMsg_LateUpdate) {
        if (CutsceneOrSequenceRunning(world)) {
            // The pterodactyl flies its intro path during the cutscene.
            if (!countdownDone)
                flyer.Update(dt);
            return true;
        }
        if (countdownDone)
            return true;
        countdown -= dt;
        if (countdown > 0.0f)
            return true;
        countdownDone = true;
        hud::ShowTextByName(-1.0f, kHud_Counter, nullptr, true);
        RunGlobalScript(kScript_GameStart);
        PlaceStandInAndBand();
        HidePart(standIn);
        band.holder = standIn;
        flyer.Init(config, this);
        aiming = false;
        if (standIn) {
            if (entity::EntityComponent* targeting = entity::EntityTargeting(standIn)) {
                game::TargetingClearTargets(targeting);
                targeting->SetOption(false);
            }
        }
        ShowEntity(standIn, true);
        if (lifePopup) {
            ShowPopup(lifePopup);
            penguin::SetPopupVariant(lifePopup, 0);
        }
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    if (placePending && !CutsceneOrSequenceRunning(world)) {
        if (ape::world::ApeObj* point = penguin::FindPoint(config.playerStart))
            if (standIn)
                standIn->SetTransform(point->GetLocal());
        placePending = false;
    }
    SetCounterText(kHud_Counter, hits, 0);
    SetCounterText(kHud_Counter, config.hitsNeeded, 1);
    HidePart(world->players[0].character);
    if (flags[0]) {
        if (flags[2])
            Lose();
        return true;
    }
    if (!countdownDone) {
        RefreshCamera();
        return true;
    }
    if (config.hitsNeeded <= hits) {
        // Enough hits: no more targets; won once the last hit penguin is
        // on its way down.
        flyer.stopped = true;
        bool waiting = false;
        if (penguins.Count() != 0) {
            const PenguinSlingshotRecord* front = penguins[0];
            waiting = (front->state == PenguinSlingshotRecord::kState_Falling && front->timer < 0.5f) ||
                      front->state == PenguinSlingshotRecord::kState_Bounce || front->state == 10;
        }
        if (!waiting)
            Win();
    }
    RefreshCamera();
    if (!startText || !static_cast<hud::HudSubtitle*>(startText)->IsFinished() || !introDone) {
        if (!startText) {
            startText = hud::FindSubtitle(kHud_StartText);
            hud::ReshowText(-1.0f, startText, nullptr, true);
            penguin::PlayClip(standIn, kClip_StandInIdle);
            SpawnPenguinIfNone();
        } else {
            if (penguin::ClipEnded(standIn))
                penguin::PlayClip(standIn, kClip_StandInIdle);
            introDone = true;
            UpdatePenguins(dt);
        }
        return true;
    }
    UpdatePenguins(dt);
    flyer.Update(dt);
    world->AddCallback(0, reinterpret_cast<void*>(&PenguinSlingshotMinigame::FrameCallback), this, nullptr);
    if (!band.pulling)
        band.Spring(dt);
    UpdateAimInput(dt);
    return true;
}

// @func 0x00412640 PenguinSlingshotMinigame::Slot28
void PenguinSlingshotMinigame::Slot28(float dt)
{
    SlyGame* world = GetGame();
    if (TimeInState(0) == 0.0f) {
        // The first frame of the round.
        PlaceStandInAndBand();
        penguin::SetPopupVariant(lifePopup, 0);
        SetTargeting(standIn, false);
        if (standIn)
            standIn->SetActive(true);
        SetBody(standIn, false);
        HidePart(standIn);
        band.holder = standIn;
        flyer.Init(config, this);
        aiming = false;
    }
    SetTargeting(standIn, false);
    SetTargeting(world->players[0].character, false);
    SetCounterText(kHud_Counter, hits, 0);
    SetCounterText(kHud_Counter, config.hitsNeeded, 1);

    if (!startText || !introDone) {
        if (!startText) {
            startText = hud::FindSubtitle(kHud_StartText);
            SpawnPenguinIfNone();
        } else {
            UpdatePenguins(dt);
            if (penguin::ClipEnded(standIn)) {
                penguin::PlayClip(standIn, kClip_StandInIdle);
                introDone = true;
                hud::ShowTextByName(-1.0f, kHud_Counter, nullptr, true);
                RunGlobalScript(kScript_GameStart);
                if (lifePopup) {
                    ShowPopup(lifePopup);
                    penguin::SetPopupVariant(lifePopup, 0);
                }
            }
        }
    } else {
        ShowPopup(lifePopup);
        if (config.hitsNeeded <= hits) {
            flyer.stopped = true;
            bool waiting = false;
            if (penguins.Count() != 0) {
                const PenguinSlingshotRecord* front = penguins[0];
                waiting = (front->state == PenguinSlingshotRecord::kState_Falling && front->timer < 0.5f) ||
                          front->state == PenguinSlingshotRecord::kState_Bounce || front->state == 10;
            }
            if (!waiting)
                Win();
        }
        UpdatePenguins(dt);
        flyer.Update(dt);
        world->AddCallback(0, reinterpret_cast<void*>(&PenguinSlingshotMinigame::FrameCallback), this, nullptr);
        if (!band.pulling)
            band.Spring(dt);
        UpdateAimInput(dt);
    }
    RefreshCamera();
    for (float& time : m_times)
        time += dt;
}

} // namespace gameplay
} // namespace sly

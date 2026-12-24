// openTIT - CompoundEntity (the Bentley ship of the hacking shooter) per-frame
// update (0x00173390; see PropEntities.h).
//
// The ship is steered on screen: the left stick moves a point in normalised
// screen space (screenPos, kept within the tuning's bounds) and the ship
// flies to where that point projects onto the z = 0 play plane. The right
// stick turns the ship left or right and fires. Bodies the ship touched
// this frame are rammed (shooter enemies are hit, other targets killed).
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"

#include "agl/AglRenderTarget.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeBase.h"
#include "sly/anim/AnimController.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/AlterEgoBentley.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/Players.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/LevelParams.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SlyGameStates.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/gameplay/Minigame.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/physics/PhysicsWorld.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/physics/PhysicsQuery.h"

#include <cmath>

namespace sly {
namespace entity {

namespace {
// Goals that change the ship's update. NOTE: goal names unknown.
constexpr uint32_t kGoal_ShooterOver = ape::NameHash("WinAlterEgo");  // the ship stops (state 16)
constexpr uint32_t kGoal_HideShip = 0x00014FBCu;        // hidden on levels with flag 21 and field_15C8
constexpr uint32_t kGoal_TargetNearest = 0x0978863Cu;   // s_target follows the nearest enemy
constexpr uint32_t kDef_ShooterEnemy = ape::NameHash("CPUBoss");

// The hit indicator: script, its object and heading variables.
constexpr uint32_t kScript_HitIndicator = ape::NameHash("BentleyRambo_Damage");
constexpr uint32_t kVar_Bentley = 0x0027469Eu;
constexpr uint32_t kVar_Heading = ape::NameHash("ANGLE");
constexpr float kHitIndicatorRepeat = 0.5f;
constexpr uint32_t kScript_LevelDown = ape::NameHash("AlterEgo_LevelDown");
constexpr float kScriptStep = 1.0f / 60.0f;

// Effects. NOTE: names from where they are played.
constexpr uint32_t kFx_LoseLevel = ape::NameHash("DownGrade");
constexpr uint32_t kFx_LosePips = ape::NameHash("Damage");
// Movement clips, played through PlayPowerUpFx: (aiming, not aiming).
constexpr uint32_t kFx_Idle[2] = {ape::NameHash("Idle"), ape::NameHash("Shoot")};
constexpr uint32_t kFx_Forward[2] = {ape::NameHash("forward"), ape::NameHash("ForwardShoot")};
constexpr uint32_t kFx_Backward[2] = {0x001EFCE7u, ape::NameHash("BackShoot")};
constexpr uint32_t kFx_Up[2] = {ape::NameHash("Down"), ape::NameHash("DownShoot")};
constexpr uint32_t kFx_Down[2] = {0x00000A9Bu, ape::NameHash("UpShoot")};

// Ramming: damage dealt to touched shooter enemies and other targets.
constexpr float kRamKillDamage = 5.0f;
constexpr float kRamEnemyDamage = 0.2f;
// Damage taken when the ship leaves the screen. NOTE: the console also
// passes the hash 0x811B1D5E to Damage.
constexpr float kOffScreenDamage = 5.0f;

constexpr float kLeftStickDeadZone = 0.05f;
constexpr float kRightStickDeadZone = 1e-5f;
constexpr float kIdleStick = 1e-5f;
constexpr float kScreenLeash = 0.02f;       // screenPos stays this close to the body's screen point
constexpr float kAspectY = 4.0f / 3.0f;
constexpr float kMinCameraHeight = 2.0f;    // camera z below which the ship is not moved
constexpr uint32_t kButton_Bomb = 0x200u;

// Game layer 1 states during which the off-screen rewind does not end the game.
// NOTE: names unknown.
constexpr uint8_t kGameSub_3 = 3, kGameSub_5 = 5, kGameSub_6 = 6;

// Animation events of the ship's controller go to its OnAnimEvent.
void ForwardAnimEvent(const char* event, bool fromAnnotation, void* entity)
{
    EntityAnimEventListener(event, fromAnnotation, entity);
}

// Stick values form a square; scaled by max(|cos|, |sin|) of their angle
// they fill a circle. Within the dead zone the result stays as it is,
// outside it it is normalised (the stick gives a direction only).
ape::Vec3 StickDirection(const AppPlayer& pad, uint32_t xIndex, uint32_t yIndex, float deadZone)
{
    ape::Vec3 v{pad.GetAnalog(xIndex), pad.GetAnalog(yIndex), 0.0f, 0.0f};
    const float angle = std::atan2(v.y, v.x);
    const float scale = std::fabs(ape::FastCos(angle)) > std::fabs(ape::FastSin(angle)) ? ape::FastCos(angle)
                                                                                         : ape::FastSin(angle);
    ape::Vec3ScaleInPlace(std::fabs(scale), v);
    const float length = std::fmin(ape::Vec3Length(v), 1.0f);
    if (length >= deadZone)
        ape::Vec3Normalize(v);
    return v;
}

const goals::Goal* TrackedGoal()
{
    const game::JobManager* jobs = game::GetJobManager();
    return jobs ? jobs->trackedGoal : nullptr;
}

hud::HudPowMeter* PowMeter() { return static_cast<hud::HudPowMeter*>(hud::Hud().powMeter); }

CompoundEntity* OtherShip(const CompoundEntity& self)
{
    return static_cast<CompoundEntity*>(OtherPlayerEntity(self.playerIndex));
}

// Keeps one screen coordinate within the bounds; a velocity pushing out is stopped.
void ClampAxis(float& pos, float& velocity, float lo, float hi)
{
    if (pos < lo) {
        if (velocity < 0.0f)
            velocity = 0.0f;
        pos = lo;
    }
    if (pos > hi) {
        if (velocity > 0.0f)
            velocity = 0.0f;
        pos = hi;
    }
}
} // namespace

// @func 0x00173390 CompoundEntity::Update
bool CompoundEntity::Update(float dt)
{
    if (IsFlashing() && health > 0.0f) {
        flashTime += dt;
        AddToInstanceRenderList(this);
    }
    if (propState == 16 || propState == 17)
        return ScriptedEntity::Update(dt);

    const goals::Goal* goal = TrackedGoal();
    if (goal && goal->nameHash == kGoal_ShooterOver) {
        propState = 16;
        buffFlags |= kBuff_MinigameOver;
        return ScriptedEntity::Update(dt);
    }

    ShowLevel(int32_t(partLevel), false);
    ScriptedEntity::Update(dt);

    // Waiting at the start: the ship (and the other player's) sits on its
    // starting transform with the POW meter hidden.
    if (propState == 1 && !(buffFlags & kBuff_MinigameOver)) {
        if (hud::HudPowMeter* meter = PowMeter())
            meter->Hide();
        SetTransform(startTransform);
        if (CompoundEntity* other = OtherShip(*this)) {
            other->propState = 1;
            other->SetTransform(other->startTransform);
        }
        UpdateParts(dt);
        return true;
    }

    const bool cutscene = g_game->cutsceneQueue.Count() != 0 || gameplay::AnySequenceRunning();
    if (cutscene && (buffFlags & kBuff_MinigameOver)) {
        UpdateParts(dt);
        return true;
    }
    if (goal && goal->nameHash == kGoal_HideShip) {
        const LevelParams* params = g_game->levelParams;
        if (params && (params->flags & (1u << 21)) && params->field_15C8 != 0)
            SetVisible(false, true, true, true);
        UpdateParts(dt);
        return true;
    }
    if (dt == 0.0f)
        return true;
    // NOTE: these paths run the scripted update a second time this frame.
    if (g_game->GetState(1) == kGameSub_3)
        return ScriptedEntity::Update(dt);
    if (health <= 0.0f)
        return ScriptedEntity::Update(dt);

    // Spawning: the POW meter's screen, then the ship waits at its start
    // (state 4) with the steering point where it shows.
    if (propState == 2) {
        hud::SetPowMeterPrefix("AlterEgo_Bentley");
        hud::RequestScreen(false, g_game->localPlayerCount == 2 ? "AlterEgo_Bentley2P" : "AlterEgo_Bentley");
        SetPropState(4, 0);
        skinLevel = 0;
        SetTransform(startTransform);
        screenPos = WorldToScreenPoint(Position());
        return true;
    }

    UpdateScalePulse(dt);
    hitIndicatorTime -= dt;
    if (hitIndicatorTime < 0.0f)
        hitIndicatorTime = 0.0f;
    if (buffFlags & kBuff_Damaged)
        TakeDamageLevelLoss();
    UpdateParts(dt);
    EnsureAnimController();
    if (g_game->timeSource)
        return true;

    if (propState == 6) {
        buffFlags = (buffFlags & ~(kBuff_Hit | kBuff_HitLastFrame)) | ((buffFlags & kBuff_Hit) ? kBuff_HitLastFrame : 0u);
        if (rigidBody) {
            bodyCenter = RigidBodyCenterOfMass(rigidBody);
            SetPosition(bodyCenter);
            const ape::Vec3 screen = WorldToScreenPoint(bodyCenter);
            if (screen.x < 0.0f || screen.x > 1.0f || screen.y < 0.0f || screen.y > 1.0f) {
                bool result = true;
                if (HandleOffScreen(dt, result))
                    return result;
            }
        }
    }

    // The paused overlay of the shooter holds the ship still.
    // NOTE: the console reads the overlay flag of whatever minigame runs.
    auto* shooter = static_cast<gameplay::MinigameB20748*>(g_game->minigame);
    if (shooter && shooter->IsOverlayShown()) {
        screenVelocity = ape::world::kWorldZero;
        SetVelocity(ape::world::kWorldZero);
        return true;
    }

    AppPlayer& pad = g_game->Player(shipIndex).Pad();
    const ape::Vec3 stick = StickDirection(pad, 0, 1, kLeftStickDeadZone);

    if (GameCamera* camera = g_game->camera) {
        camera::CameraMode* mode = camera->TopMode();
        if (mode && mode->GetType() == camera::kCamMode_Shooter) {
            const float t = (screenPos.x - tuning->screenMin) / (tuning->screenMax - tuning->screenMin);
            static_cast<camera::ShooterCameraMode*>(mode)->speed =
                tuning->cameraSpeedLeft * (1.0f - t) + tuning->cameraSpeedRight * t;
        }
        if (rigidBody && RigidBodyInWorld(rigidBody))
            RamTouchedBodies();
    }
    touchingBodies.size = 0;
    contactCounts.size = 0;

    const ape::Vec3 aim = StickDirection(pad, 2, 3, kRightStickDeadZone);
    const bool aiming = UpdateAim(aim);
    if ((pad.ButtonsPressed() & kButton_Bomb) && bombs != 0)
        DropBomb();

    if (aiming) {
        // Face the stick's side and fire the main weapon once.
        ape::Matrix34 facing = transform;
        const float side = aim.x > 0.0f ? 1.0f : -1.0f;
        ape::Matrix34SetZAxis(facing, {side, 0.0f, 0.0f, 0.0f});
        ape::Vec3Copy(facing.xAxis, {0.0f, 0.0f, -side, 0.0f});
        ape::Matrix34SetYAxis(facing, {0.0f, 1.0f, 0.0f, 0.0f});
        ape::Matrix34SetTranslation(facing, bodyCenter);
        SetTransform(facing);
        if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this)))
            weapon->SetFireOnce(true);

        if (targetWeapon) {
            if (goal && goal->nameHash == kGoal_TargetNearest)
                s_target = FindNearestEntityOfDef(kDef_ShooterEnemy, Position());
            auto* target = static_cast<ScriptedEntity*>(s_target);
            if (target && !target->IsDead())
                targetWeapon->SetTarget(target, true);
            else
                targetWeapon->SetTarget(nullptr, false);
            targetWeapon->SetFireOnce(true);
        }
    }

    auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent());
    if (anim && (anim->IsDone(0, false) || anim->IsLoopingLayer(0)))
        PlayMoveAnim(stick, aiming);

    MoveScreenPos(stick, dt);
    FlyToScreenPos(dt);
    return true;
}

// Runs the entered power-up states (levels 0..partLevel).
void CompoundEntity::UpdateParts(float dt)
{
    for (uint32_t i = 0; i <= partLevel; ++i)
        parts[i]->Update(this, dt);
}

// Shows where the last hit came from (at most every half second).
void CompoundEntity::ShowHitIndicator()
{
    if (hitHeading == -1.0f || hitIndicatorTime > 0.0f)
        return;
    ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(kScript_HitIndicator);
    if (!script)
        return;
    script->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_Bentley);
    if (var && var->GetType() == ape::AnimScriptVarType::Object)
        static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(object);
    // NOTE: the console stores the heading without checking the variable's type.
    if (ape::ApeAnimScriptVar* heading = script->FindVar(kVar_Heading))
        static_cast<ape::ApeAnimScriptFloatVar*>(heading)->SetFloat(hitHeading);
    hitHeading = -1.0f;
    script->Update(kScriptStep);
    hitIndicatorTime = kHitIndicatorRepeat;
}

// Damage was taken: the hit indicator shows and the ship pays with its
// power. With the shield buff a level goes (its Exit uses one charge);
// otherwise the POW pips go, and unless the ship was hit two frames running
// (kBuff_Hit, kBuff_HitLastFrame) a power-up level as well.
void CompoundEntity::TakeDamageLevelLoss()
{
    ShowHitIndicator();
    hud::HudPowMeter* meter = PowMeter();
    const bool hitTwice = (buffFlags & kBuff_Hit) && (buffFlags & kBuff_HitLastFrame);

    if (buffFlags & kBuff_Shield) {
        parts[partLevel]->Exit(this);
        --partLevel;
        PlayPowerUpFx(kFx_LoseLevel);
        if (meter) {
            RefreshPowMeter();
            if (ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(kScript_LevelDown)) {
                script->Update(kScriptStep);
                script->SetRemoveWhenFinished(true);
            }
        }
        if (powPips != 0 && meter) {
            meter->PlayIntroScript();
            powPips = 0;
            meter->SetPipCount(0);
        }
    } else if (powPips != 0) {
        if (meter) {
            meter->PlayIntroScript();
            powPips = 0;
            meter->SetPipCount(0);
        }
        PlayPowerUpFx(kFx_LosePips);
        if (!hitTwice) {
            if (partLevel != 0) {
                parts[partLevel]->Exit(this);
                --partLevel;
            }
            if (meter)
                RefreshPowMeter();
        }
    } else if (!hitTwice) {
        if (partLevel != 0) {
            PlayPowerUpFx(kFx_LoseLevel);
            parts[partLevel]->Exit(this);
            --partLevel;
        }
        if (meter)
            RefreshPowMeter();
    }
    buffFlags &= ~kBuff_Damaged;
}

// The ship gets its own animation controller (forwarding events to the
// entity) the first time, handed to its animation component.
void CompoundEntity::EnsureAnimController()
{
    if (animController)
        return;
    auto* controller = new anim::AnimController(object);
    animController = controller;
    controller->eventCallback = ForwardAnimEvent;
    controller->eventUserData = this;
    if (auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent()))
        anim->SetController(controller);
}

// The body left the screen: the ship is hurt and rewound (state 3), the
// other player's ship too. When the game is not already in one of its
// end states, the power-ups are taken off and the game moves on to layer 1
// state 3. True when the update ends here (with `result`).
bool CompoundEntity::HandleOffScreen(float dt, bool& result)
{
    Damage(kOffScreenDamage, nullptr, 0);
    if (health <= 0.0f) {
        result = ScriptedEntity::Update(dt);
        return true;
    }
    SetPropState(3, 0);
    if (CompoundEntity* other = OtherShip(*this)) {
        other->screenPos.x = 0.5f;
        other->screenPos.y = 0.52f;
        other->SetPropState(3, 0);
    }
    const uint8_t gameState = g_game->GetState(1);
    if (gameState == kGameSub_3 || gameState == kGameSub_6 || gameState == kGameSub_5)
        return false;
    for (; partLevel != 0; --partLevel)
        parts[partLevel]->Exit(this);
    g_game->ChangeState(1, 3);
    gameplay::Minigame* minigame = g_game->minigame;
    if (minigame && states::MinigameHasFlag(minigame, 5))
        minigame->field_105 = 0;
    result = true;
    return true;
}

// Entities whose bodies the ship touched this frame: targets (type bit 11)
// still alive take an impact and are killed (and forgotten by the other
// ship), shooter enemies (type bit 2) only take an impact. The ship itself
// takes the impact hit (OnHitCategory1) while its body is active.
// NOTE: the console only looks at bodies in the level's physics world.
void CompoundEntity::RamTouchedBodies()
{
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    for (int32_t i = 0; i < touchingBodies.size; ++i) {
        void* body = touchingBodies.data[i];
        if (!body || !RigidBodyInWorld(body) || RigidBodyOwnerType(body) != physics::kOwner_Entity)
            continue;
        auto* target = static_cast<ScriptedEntity*>(RigidBodyOwner(body));
        if (!target)
            continue;
        if (target->HasTypeBit(11)) {
            if (target->IsDead())
                continue;
            EntityHitRecord hit;
            hit.SetImpact(target, 0, 0, false, target->Position(), up, ape::world::kWorldZero, kRamKillDamage, 0.0f,
                          false, false, nullptr);
            if (propState == 6)
                OnHitCategory1(hit);
            target->Kill(this, 0);
            if (CompoundEntity* other = OtherShip(*this))
                other->ForgetHavokObject(body);
        } else if (target->HasTypeBit(2) && target->def && target->def->nameHash == kDef_ShooterEnemy) {
            EntityHitRecord hit;
            hit.SetImpact(target, 0, 0, false, target->Position(), up, ape::world::kWorldZero, kRamEnemyDamage, 0.0f,
                          false, false, nullptr);
            if (propState == 6)
                OnHitCategory1(hit);
        }
    }
}

// The right stick: its angle above the horizontal (degrees) is recorded;
// true while it is pushed.
bool CompoundEntity::UpdateAim(const ape::Vec3& aim)
{
    if (std::fmin(ape::Vec3Length(aim), 1.0f) < kRightStickDeadZone)
        return false;
    // NOTE: the console converts with 3.1415 rather than pi.
    aimAngle = std::atan2(-aim.y, std::fabs(aim.x)) * 180.0f / 3.1415f;
    return true;
}

// Picks the movement clip from the stick (idle, forward/backward along
// the facing, up/down), with the aiming variant while firing; a clip
// already playing is not restarted.
void CompoundEntity::PlayMoveAnim(const ape::Vec3& stick, bool aiming)
{
    const uint32_t* clips = nullptr;
    if (ape::Vec3Length(stick) < kIdleStick)
        clips = kFx_Idle;
    else if (std::fabs(stick.x) > std::fabs(stick.y))
        clips = ape::Vec3Dot(transform.zAxis, {stick.x, 0.0f, 0.0f, 0.0f}) > 0.0f ? kFx_Forward : kFx_Backward;
    else
        clips = stick.y > 0.0f ? kFx_Up : kFx_Down;
    const uint32_t clip = clips[aiming ? 1 : 0];
    if (lastFx != clip)
        PlayPowerUpFx(clip);
}

// The stick moves the steering point (y scaled for the 4:3 screen).
void CompoundEntity::MoveScreenPos(const ape::Vec3& stick, float dt)
{
    ape::Vec3Scale(screenVelocity, stick, speedScale);
    screenVelocity.y = screenVelocity.y * 4.0f / 3.0f;
    ape::Vec3 step;
    ape::Vec3Scale(step, screenVelocity, dt);
    ape::Vec3AddInPlace(screenPos, step);
    ClampScreenPos();
}

void CompoundEntity::ClampScreenPos()
{
    ClampAxis(screenPos.x, screenVelocity.x, tuning->screenMin, tuning->screenMax);
    ClampAxis(screenPos.y, screenVelocity.y, tuning->screenMin, tuning->screenMax);
}

// Where screenPos meets the z = 0 play plane: the point on the main view's
// near plane at distance 1 under screenPos, cast from the camera position
// down to z = 0.
bool CompoundEntity::ProjectScreenPos(ape::Vec3& out) const
{
    GameCamera* camera = g_game->camera;
    if (!camera)
        return false;
    CameraView view;
    camera->GetView(view);
    const ape::Vec3 eye = view.transform.translation;
    if (eye.z < kMinCameraHeight)
        return false;

    agl::AglRenderTarget* mainView = g_game->mainView;
    const float savedNear = mainView->zNear;
    mainView->SetNear(1.0f);
    ape::Vec3 nearPoint{};
    mainView->ScreenToWorld(&nearPoint.x, screenPos.x, screenPos.y);
    mainView->SetNear(savedNear);

    ape::Vec3 ray;
    ape::Vec3Sub(ray, nearPoint, eye);
    ape::Vec3ScaleInPlace(eye.z, ray);
    ape::Vec3Add(out, eye, ray);
    return true;
}

// The steering point (leashed to the body's screen point while the body
// is active) projected onto the play plane: an active body is driven
// there, otherwise the entity is placed there.
void CompoundEntity::FlyToScreenPos(float dt)
{
    if (propState == 6) {
        const ape::Vec3 bodyScreen = WorldToScreenPoint(bodyCenter);
        ape::Vec3 offset;
        ape::Vec3Sub(offset, screenPos, bodyScreen);
        if (ape::Vec3Length(offset) > kScreenLeash) {
            ape::Vec3Normalize(offset);
            ape::Vec3ScaleInPlace(kScreenLeash, offset);
            ape::Vec3Add(screenPos, bodyScreen, offset);
            ClampScreenPos();
        }
    }
    ape::Vec3 target;
    if (!ProjectScreenPos(target))
        return;
    if (propState == 6)
        DriveTowards(target, dt);
    else
        SetPosition(target);
}

namespace {
constexpr uint32_t kFx_Death = ape::NameHash("Death");
// Muzzle of the ship's weapon in its unrotated frame.
constexpr ape::Vec3 kMuzzleOffset = {0.0f, -0.3f, 1.4f, 0.0f};
constexpr float kFaceCameraBlend = 0.1f;
constexpr uint32_t kBodyLayer = 8;

// The ship's weapon fires along the stick: it shoots along its muzzle
// instead of towards the aim frame (WeaponComponent flag bit 27 clear).
constexpr uint32_t kWeaponFlag_AimAlongMuzzle = 0x08000000u;

ape::Matrix34 RotationAt(const ape::Matrix34& rotation, const ape::Vec3& position)
{
    ape::Matrix34 m;
    ape::Matrix34FromRotationTranslation(m, rotation, position);
    return m;
}
} // namespace

// @func 0x00170E90 CompoundEntity::PostUpdate
// States: 3 rewound to the checkpoint (back to 6 unless the shooter
// camera is still rewinding), 4 the body is built or reset at the start
// (-> 5), 5 spawns at the steering point with full health (-> 6), 6 plays,
// 7 -> 4, 8 -> 7, 10 -> 11, 11 ends the entity, 12 dead; 16 turns to the
// camera after the game, 17 hides the POW meter.
bool CompoundEntity::PostUpdate(float dt)
{
    if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this)))
        AimFirePoint(*weapon);
    SetBombs(bombs);

    if (propState == 16) {
        PostUpdateFinished();
        return ScriptedEntity::PostUpdate(dt);
    }
    if (propState == 17) {
        if (hud::HudPowMeter* meter = PowMeter()) {
            meter->Hide();
            meter->SetActive(false);
        }
        return ScriptedEntity::PostUpdate(dt);
    }
    ScriptedEntity::PostUpdate(dt);

    ape::Vec3 onPlane;
    if (!ProjectScreenPos(onPlane))
        return true;

    switch (propState) {
    case 3:
        PostUpdateRewind();
        break;
    case 4:
        PostUpdateStart();
        break;
    case 5:
        PostUpdateSpawn(onPlane);
        break;
    case 6:
        PostUpdatePlay(dt);
        break;
    case 7:
        touchingBodies.size = 0;
        contactCounts.size = 0;
        SetPropState(4, 0);
        FindPlayerIndex();
        hazardCooldown = 0.0f;
        break;
    case 8:
        touchingBodies.size = 0;
        contactCounts.size = 0;
        SetPropState(7, 0);
        hazardCooldown = 0.0f;
        break;
    case 10:
        SetPropState(11, 0);
        break;
    case 11:
        return false;
    case 12:
        if (health <= 0.0f)
            buffFlags &= ~kBuff_Damaged;
        break;
    default:
        break;
    }
    stateTime += dt;
    return true;
}

// The weapon's first firing point turns with the right stick about x.
// NOTE: the console then looks up the bones 0x5039FCD2, 0x92915E04,
// 0x5039FCCC and 0x92915E05 and drops the results.
void CompoundEntity::AimFirePoint(components::WeaponComponent& weapon)
{
    // NOTE: the console converts with 3.1415 rather than pi.
    const float pitch = aimAngle * -3.1415f / 180.0f;
    ape::Quat rotation;
    ape::QuatFromEuler(pitch, 0.0f, 0.0f, rotation);
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, ape::world::kWorldZero);
    ape::Vec3 offset = kMuzzleOffset;
    ape::Matrix34TransformPointInPlace(offset, frame);
    weapon.SetFirePoint(0, {pitch, 0.0f, 0.0f, 0.0f}, offset);
}

// After the game: the power-ups come off and the ship slowly turns to face
// the camera (the second player's ship also drifts towards the first's).
void CompoundEntity::PostUpdateFinished()
{
    for (; partLevel != 0; --partLevel)
        parts[partLevel]->Exit(this);
    CameraView view;
    g_game->camera->GetView(view);
    ape::Vec3 toCamera;
    ape::Vec3Sub(toCamera, view.transform.translation, Position());
    const ape::Vec3 forward{0.0f, 0.0f, 1.0f, 0.0f};   // console global 0x01164B70 (assumed)
    ape::Quat facing, current, blended;
    ape::QuatRotationArc(facing, forward, toCamera);
    ape::QuatFromMatrix34(current, transform);
    ape::QuatBlend(blended, current, facing, kFaceCameraBlend);
    ape::QuatNormalizeInPlace(blended);
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, blended, Position());
    if (playerIndex == 1) {
        if (CompoundEntity* other = OtherShip(*this)) {
            ape::Vec3 position;
            ape::Vec3Lerp(kFaceCameraBlend, position, Position(), other->Position());
            ape::Matrix34SetTranslation(m, position);
        }
    }
    SetTransform(m);
}

// State 3: the ship lost a life; it waits at the shooter's checkpoint (the
// second player's one unit higher), hidden while the camera rewinds, then
// its body rejoins the world and play resumes (state 6).
void CompoundEntity::PostUpdateRewind()
{
    hazardCooldown = 0.0f;
    RefreshPowMeter();
    skinLevel = 0;
    s_target = nullptr;
    SetBombs(0);
    touchingBodies.size = 0;
    contactCounts.size = 0;
    if (!rigidBody)
        return;
    if (RigidBodyInWorld(rigidBody))
        RigidBodyRemoveFromWorld(rigidBody);
    GameCamera* camera = g_game->camera;
    if (!camera)
        return;
    camera::CameraMode* mode = camera->TopMode();
    CameraView view;
    camera->GetView(view);
    ape::Vec3 position = view.transform.translation;
    position.z = 0.0f;
    screenPos.x = 0.5f;
    screenPos.y = 0.5f;
    auto* shooter = static_cast<gameplay::MinigameB20748*>(g_game->minigame);
    if (shooter && shooter->CheckpointPoint()) {
        position = shooter->CheckpointPoint()->LocalPosition();
        if (playerIndex == 1)
            position.y += 1.0f;
        const ape::Vec3 screen = WorldToScreenPoint(position);
        screenPos.x = screen.x;
        screenPos.y = screen.y;
        screenPos.z = screen.z;
        bodyCenter = position;
    }
    SetPosition(position);
    bodyCenter = position;
    if (!mode || mode->GetType() != camera::kCamMode_Shooter)
        return;

    if (static_cast<camera::ShooterCameraMode*>(mode)->rewinding) {
        SetFlag80(true, -1);
        object->SetVisible(false, true);
        SetTransform(RotationAt(transform, position));
        return;
    }
    SetFlag80(false, -1);
    object->SetVisible(true, true);
    classBits |= 1;   // NOTE: class bit 0, meaning unknown
    SetTransform(RotationAt(transform, position));
    if (!RigidBodyInWorld(rigidBody)) {
        RigidBodySetFilterInfo(rigidBody, physics::MakeFilterInfo(kBodyLayer, collisionGroup));
        ape::Matrix34 bodyFrame = RigidBodyTransform(rigidBody);
        bodyFrame.translation = {position.x, position.y, position.z, 0.0f};
        RigidBodySetTransform(rigidBody, bodyFrame);
        RigidBodyAddToWorld(rigidBody, ~0u);
    }
    screenVelocity = ape::world::kWorldZero;
    SetVelocity(ape::world::kWorldZero);
    field_1D0 = ape::world::kWorldZero;
    SetPropState(6, 0);
    if (hud::HudPowMeter* meter = PowMeter()) {
        meter->SetActive(true);
        meter->Show();
    }
}

// State 4: the ship's body is built (first time) or put back at the start,
// then the ship spawns next (state 5).
void CompoundEntity::PostUpdateStart()
{
    s_target = nullptr;
    SetPropState(5, 0);
    touchingBodies.size = 0;
    contactCounts.size = 0;
    if (hud::HudPowMeter* meter = PowMeter()) {
        meter->Hide();
        meter->SetActive(false);
    }
    if (rigidBody)
        PlaceBodyAtStart();
    else
        CreateBody();
    FinishBodySetUp();
}

// An existing body rejoins the world at the starting transform; the
// steering point starts where the ship shows on screen.
void CompoundEntity::PlaceBodyAtStart()
{
    if (!RigidBodyInWorld(rigidBody))
        RigidBodyAddToWorld(rigidBody, ~0u);
    SetTransform(startTransform);
    screenPos = WorldToScreenPoint(transform.translation);
    screenVelocity = ape::world::kWorldZero;
    field_1D0 = ape::world::kWorldZero;
    bodyCenter = startTransform.translation;
    ape::Matrix34 bodyFrame = transform;
    ape::Vec3AddInPlace(bodyFrame.translation, s_bodyOffset);
    RigidBodySetTransform(rigidBody, bodyFrame);
    RigidBodySetFilterInfo(rigidBody, physics::MakeFilterInfo(kBodyLayer, collisionGroup));
    if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this)))
        weapon->ownerGroup = collisionGroup;
    if (targetWeapon)
        targetWeapon->ownerGroup = collisionGroup;
}

// The first time: the second weapon is found, a collision group allocated
// and the ship's sphere body built (owner properties, contact listener),
// sized (field_1A0: half the diagonal of its bounds) and put into the world
// with the body action.
void CompoundEntity::CreateBody()
{
    constexpr uint32_t kBodyOwnerTypeKey = ape::NameHash("OwnerType");
    constexpr uint32_t kBodyOwnerPtrKey = ape::NameHash("OwnerPtr");
    constexpr uint32_t kBodyOwner_Entity = ape::NameHash("Entity");

    EntityComponent* skin = EntitySkin(this);
    targetWeapon = skin ? static_cast<components::WeaponComponent*>(GetComponent(kComp_Skin, skin)) : nullptr;
    if (targetWeapon)
        targetWeapon->flags &= ~kWeaponFlag_AimAlongMuzzle;
    if (collisionGroup == 0 || collisionGroup == ~0u)
        collisionGroup = PhysicsWorldNewCollisionGroup();

    rigidBody = CompoundShipCreateBody(physics::MakeFilterInfo(kBodyLayer, collisionGroup), GetDebugName());
    if (rigidBody) {
        ape::Matrix34 bodyFrame = transform;
        ape::Vec3AddInPlace(bodyFrame.translation, s_bodyOffset);
        RigidBodySetTransform(rigidBody, bodyFrame);
        RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
        RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyClearHalfA6(rigidBody);
        ape::Aabb bounds{};
        HavokShapeLocalAabb(RigidBodyShape(rigidBody), bounds);
        ape::Vec3 extent;
        ape::Vec3Sub(extent, bounds.max, bounds.min);
        const float half = ape::Vec3Length(extent) * 0.5f;
        field_1A0 = {half, half, half, field_1A0.pad};
        RigidBodyAddToWorld(rigidBody, ~0u);
        RigidBodyClearHalfA6(rigidBody);
        if (bodyAction)
            PhysicsAddAction(bodyAction);
    }
    if (auto* weapon = static_cast<components::WeaponComponent*>(EntitySkin(this)))
        weapon->ownerGroup = collisionGroup;
    if (targetWeapon)
        targetWeapon->ownerGroup = collisionGroup;
}

void CompoundEntity::FinishBodySetUp()
{
    skinLevel = 0;
    SetBombs(0);
    field_198 = 2.0f;
    FindPlayerIndex();
}

// The local player whose character this ship is.
void CompoundEntity::FindPlayerIndex()
{
    for (uint32_t i = 0; i < g_game->localPlayerCount; ++i) {
        if (g_game->Player(int(i)).character != this)
            continue;
        playerIndex = int32_t(i);
        // NOTE: the console also stores the index in the top byte of the
        // entity flags (byte +0xAC); meaning unknown.
        flags = (flags & 0x00FFFFFFu) | (i << 24);
    }
}

// State 5: full health, the health meter shows, the ship stands opaque at
// the steering point and play starts (state 6).
void CompoundEntity::PostUpdateSpawn(const ape::Vec3& onPlane)
{
    touchingBodies.size = 0;
    contactCounts.size = 0;
    SetPropState(6, 0);
    health = maxHealth;
    if (auto* healthMeter = static_cast<hud::HudMeter*>(hud::Hud().meterB))
        healthMeter->Show();
    field_198 = 0.0f;
    SetAlpha(0xFF, true, true, false);
    if (rigidBody)
        SetTransform(RotationAt(transform, onPlane));
    RefreshPowMeter();
}

// State 6: the POW meter stays up in single player, the hazard cooldown
// runs down, the death effect plays once health is gone. A body that fell
// out of the world (or the definition's play time running out, field_C0
// when not negative) sends both ships to state 8; otherwise the transform
// update is queued for later in the frame.
void CompoundEntity::PostUpdatePlay(float dt)
{
    if (g_game->localPlayerCount == 1 && health > 0.0f) {
        RefreshPowMeter();
        hud::HudPowMeter* meter = PowMeter();
        if (g_game->menu == 0 && meter && !states::HudObjectVisible(meter)) {
            meter->SetActive(true);
            meter->Show();
        }
    }
    hazardCooldown -= ape::FrameDeltaTime();
    if (hazardCooldown < 0.0f)
        hazardCooldown = 0.0f;
    if (health <= 0.0f && lastFx != kFx_Death)
        PlayPowerUpFx(kFx_Death);

    auto endPlay = [this]() {
        SetPropState(8, 0);
        if (CompoundEntity* other = OtherShip(*this))
            other->SetPropState(8, 0);
    };
    if (rigidBody && !IsFlag80Set() && !RigidBodyInWorld(rigidBody)) {
        endPlay();
    } else {
        playTime += dt;
        const float limit = static_cast<const CompoundEntityDef*>(def)->field_C0;
        if (limit >= 0.0f && playTime >= limit) {
            endPlay();
            return;
        }
    }
    GameWorldQueueCallback(0, &QueuedUpdateTransform, this, this);
}

// @func 0x00170650 CompoundEntity::UpdateTransform
// NOTE: the console also looks up bone 0x92915E04 and does not use it.
void CompoundEntity::UpdateTransform(float dt)
{
    constexpr uint32_t kBone_AimA = ape::NameHash("Arm_Upper_R");
    constexpr uint32_t kBone_AimB = ape::NameHash("Arm_Upper_L");
    constexpr float kDegToRad = 3.1415f / 180.0f;   // the console's own pi

    Entity::UpdateTransform(dt);
    ape::world::ApeSkeletonBone* boneA = GetBoneByName(kBone_AimA);
    ape::world::ApeSkeletonBone* boneB = GetBoneByName(kBone_AimB);
    if (!boneA)
        return;

    ape::Quat tilt;
    ape::QuatFromEuler(aimAngle * kDegToRad, 0.0f, 0.0f, tilt);
    const auto tiltBone = [&tilt](ape::world::ApeSkeletonBone* bone) {
        if (!bone || !bone->local)
            return;
        ape::Matrix34& local = *bone->local;
        ape::Quat current;
        ape::QuatFromMatrix34(current, local);
        ape::Quat turned;
        ape::QuatMul(turned, tilt, current);
        ape::QuatNormalizeInPlace(turned);
        ape::Matrix34 rotation;
        ape::Matrix34FromQuat(rotation, turned, ape::world::kWorldZero);
        local.xAxis = rotation.xAxis;
        local.yAxis = rotation.yAxis;
        local.zAxis = rotation.zAxis;
    };
    tiltBone(boneA);
    tiltBone(boneB);

    if (!object)
        return;
    const auto markDirty = [](ape::world::ApeObj* obj) {
        obj->MarkDirty();
        if (ape::world::ApeSkeleton* skeleton = obj->GetSkeleton())
            skeleton->flags |= ape::world::kSkelFlag_Dirty;
    };
    markDirty(object);
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling())
        markDirty(child);
    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
        skeleton->UpdateModel();
    object->UpdateWorld(false, false);
}

} // namespace entity
} // namespace sly

// openTIT - The West boss's phase and step handlers (state tables
// 0x00F64628, 0x00F64660 and 0x00F64688; code 0x000BD748-0x000C0690; see
// WestBoss.h). Layer 0 is the phase, layer 1 the step, layer 2 the step's
// own progress; the layer 1 state data holds the step's parameters.
// NOTE: the anim script state names are unknown; they are kept as hashes.
#include "sly/entity/WestBoss.h"
#include "ape/core/ApeString.h"

#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/WestBossHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/TriggerEnv.h"
#include "sly/tuning/WestBossTuning.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

void WestBossClampToArena(ape::Vec3& point, const WestBossArena& arena);
void WestBossSnapToGround(const ape::Vec3& in, ape::Vec3& out);

namespace {
constexpr uint32_t kMsg_PhaseOne[3] = {ape::NameHash("StartWestBossPhase1Round1"), ape::NameHash("StartWestBossPhase1Round2"), ape::NameHash("StartWestBossPhase1Round3")};
constexpr uint32_t kMsg_PhaseTwo[3] = {0xAD36B458u, 0xAD36B459u, 0xAD36B45Au};
constexpr uint32_t kMsg_PhaseTwoDone[3] = {0x662AFE51u, 0x662AFE52u, 0x662AFE53u};
constexpr uint32_t kMsg_Defeated = ape::NameHash("WestBossFinished");
constexpr uint32_t kEventGroup = ape::NameHash("EntityWestBossGroup");
constexpr uint32_t kScriptLibrary = 0x7719A548u;   // library of the timeline scripts
constexpr uint32_t kDef_Sly = ape::NameHash("Sly");

constexpr uint32_t kClassBitCharacter = 0x08;   // typeBits[0] bit 3
constexpr uint32_t kClassBitPlayer = 0x01;      // typeBits[0] bit 0

// The leap's state data (layer 1): the arc and the leaps left.
struct LeapData {
    ape::Vec3 start;      // +0x00
    ape::Vec3 control;    // +0x10
    ape::Vec3 target;     // +0x20
    int32_t leapsLeft;    // +0x30
};
// The timeline's state data (layer 1).
struct TimelineData {
    int32_t index;        // +0x00 current event
    float timer;          // +0x04 until the next event
    bool waiting;         // +0x08 for the awaited projectile
};
// Wait and taunt: the time and the "stop waiting" flag a valve sets.
struct WaitData {
    float time;           // +0x00
    bool skip;            // +0x04
};

Entity* PlayerCharacter()
{
    Entity* player = PlayerEntity(0);
    return (player && (player->typeBits[0] & kClassBitCharacter)) ? player : nullptr;
}

ape::Vec3 PointPosition(const ape::world::ApeObj* point, const ape::Vec3& fallback)
{
    return point ? point->GetWorld().translation : fallback;
}

// A projectile frame at `from` facing `to` on the ground plane.
void AimFrame(const ape::Vec3& from, const ape::Vec3& to, ape::Matrix34& frame, ape::Vec3& direction)
{
    direction = {to.x - from.x, 0.0f, to.z - from.z, 0.0f};
    const float lengthSq = direction.x * direction.x + direction.z * direction.z;
    if (lengthSq > 1.0e-5f) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        direction = {direction.x * inv, 0.0f, direction.z * inv, 0.0f};
    }
    frame = ape::world::kWorldIdentity;
    frame.translation = from;
    OrientAlong(direction, frame);
}
} // namespace

// -- phases -----------------------------------------------------------------------

// @func 0x000BD748 WestBossEntity::UpdateIntro
void WestBossEntity::UpdateIntro()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    auto* mines = static_cast<WestBossMinesAttack*>(attacks[kAttack_Mines]);
    switch (EntityGetState(this, 1)) {
    case 0:
        // The player waits while the boss shows the mines.
        if (Entity* player = PlayerCharacter())
            CharacterSetDefaultControl(player, false);
        Script(0x854A11A2u);
        EntitySetState(this, 1, 1);
        break;
    case 1:
        if (bossDef->introDelay < EntityStateTime(this, 1)) {
            Script(0xD72AE97Fu);
            EntitySetState(this, 1, 2);
        }
        break;
    case 2:
        if (AnimDone(false)) {
            Script(0x69B27B41u);
            mines->tutorial = true;
            mines->Throw(1, 1);
            EntitySetState(this, 1, 3);
        }
        break;
    case 3:
        if (AnimDone(false)) {
            Script(0x7A8F5098u);
            EntitySetState(this, 1, 4);
        }
        break;
    case 4:
        // The tutorial mine is gone: round 1 begins.
        if (!mines->running) {
            EntityPostScriptMessage(this, kEventGroup, kMsg_PhaseOne[round], 0);
            EntitySetState(this, 1, 5);
        }
        break;
    default:
        break;
    }
}

// @func 0x000BDAA8 WestBossEntity::UpdatePhaseOne
void WestBossEntity::UpdatePhaseOne(float dt)
{
    (void)dt;
    switch (EntityGetState(this, 1)) {
    case 0: StepWait(); break;
    case 1: StepTaunt(); break;
    case 2: StepThrow(); break;
    case 3: StepGrab(); break;
    case 4: StepMines(); break;
    default: break;
    }
}

// @func 0x000BDB70 WestBossEntity::UpdatePhaseOneCutscene
void WestBossEntity::UpdatePhaseOneCutscene()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const int step = EntityGetState(this, 1);
    if (step == 0) {
        if (g_game)
            g_game->QueueCutscene(bossDef->cutscenes[round].phase1, 0, true, nullptr, 0, 0, nullptr, false, false,
                                  false);
        EntitySetState(this, 1, 1);
    } else if (step == 1 && (!g_game || g_game->cutsceneQueue.Count() == 0)) {
        EntitySetState(this, 1, 2);
        EntityPostScriptMessage(this, kEventGroup, kMsg_PhaseTwo[round], 0);
    }
}

// @func 0x000BDCD8 WestBossEntity::UpdatePhaseTwo
void WestBossEntity::UpdatePhaseTwo(float dt)
{
    switch (EntityGetState(this, 1)) {
    case 0: StepTwoDelay(); break;
    case 1: StepLeap(); break;
    case 2: StepTimeline(dt); break;
    case 3: StepVulnerable(); break;
    case 4: StepRecover(); break;
    case 5: StepStruck(); break;
    case 6: StepPushPlayer(); break;
    default: break;
    }
}

// @func 0x000BDDA0 WestBossEntity::UpdatePhaseTwoCutscene
void WestBossEntity::UpdatePhaseTwoCutscene()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const int step = EntityGetState(this, 1);
    if (step == 0) {
        if (g_game)
            g_game->QueueCutscene(bossDef->cutscenes[round].phase2, 0, true, nullptr, 0, 0, nullptr, false, false,
                                  false);
        EntitySetState(this, 1, 1);
    } else if (step == 1 && (!g_game || g_game->cutsceneQueue.Count() == 0)) {
        EntitySetState(this, 1, 2);
        // On to the next round, or defeated after the third.
        ++round;
        EntityPostScriptMessage(this, kEventGroup, round < 3 ? kMsg_PhaseOne[round] : kMsg_Defeated, 0);
    }
}

// -- phase 1 steps ----------------------------------------------------------------

// @func 0x000BDF40 WestBossEntity::StepWait
void WestBossEntity::StepWait()
{
    const int sub = EntityGetState(this, 2);
    if (sub == 0) {
        Script(0x9AA65B78u);
        EntitySetState(this, 2, 1);
    } else if (sub == 1) {
        const auto* data = reinterpret_cast<const WaitData*>(StepData());
        if (!data || data->time <= EntityStateTime(this, 2) || data->skip)
            NextAction();
    }
}

// @func 0x000BE030 WestBossEntity::StepTaunt
void WestBossEntity::StepTaunt()
{
    const int sub = EntityGetState(this, 2);
    if (sub == 0) {
        Script(0x6D6A39BBu);
        EntitySetState(this, 2, 1);
    } else if (sub == 1) {
        // The animation loops until the time is up (or a valve cuts it short).
        const bool done = AnimDone(true);
        if (done && animComponent)
            static_cast<components::AnimComponent*>(animComponent)->ResetLoops(0);
        const auto* data = reinterpret_cast<const WaitData*>(StepData());
        if ((!data || data->time <= EntityStateTime(this, 2) || data->skip) && done)
            NextAction();
    }
}

// @func 0x000BE18C WestBossEntity::StepThrow
void WestBossEntity::StepThrow()
{
    auto* data = reinterpret_cast<WestBossAction::Param*>(StepData());
    if (!data)
        return;
    switch (EntityGetState(this, 2)) {
    case 0:
        Script(0x18FBE4D7u);
        EntitySetState(this, 2, 1);
        break;
    case 1:
        if (AnimDone(false)) {
            Script(0x7B320099u);
            static_cast<WestBossThrowAttack*>(attacks[kAttack_Throw])->Throw(data[0].i, data[1].i);
            EntitySetState(this, 2, 2);
        }
        break;
    case 2:
        if (AnimDone(false)) {
            // Repeat the throw after the pause until the repeats run out.
            if (--data[2].i < 1) {
                NextAction();
            } else {
                Script(0xCF934AECu);
                EntitySetState(this, 2, 3);
            }
        }
        break;
    case 3:
        if (data[3].f <= EntityStateTime(this, 2))
            EntitySetState(this, 2, 0);
        break;
    default:
        break;
    }
}

// @func 0x000BE3F0 WestBossEntity::StepGrab
void WestBossEntity::StepGrab()
{
    auto* grab = static_cast<WestBossGrabAttack*>(attacks[kAttack_Grab]);
    const auto* data = reinterpret_cast<const WestBossAction::Param*>(StepData());
    switch (EntityGetState(this, 2)) {
    case 0:
        Script(0xB0C47BDCu);
        EntitySetState(this, 2, 1);
        break;
    case 1:
        if (AnimDone(false)) {
            Script(0xF33ED11Bu);
            grab->Start(data ? data[1].f : 0.0f);
            EntitySetState(this, 2, 2);
        }
        break;
    case 2:
        if (grab->desc->trackDelay <= EntityStateTime(this, 2)) {
            Script(0xEF38A266u);
            EntitySetState(this, 2, 3);
        }
        break;
    case 3: {
        // Track for the action's time (with the loop finished), then swing back.
        const bool done = AnimDone(true);
        if (done && animComponent)
            static_cast<components::AnimComponent*>(animComponent)->ResetLoops(0);
        if ((!data || data[0].f <= EntityStateTime(this, 2)) && done) {
            grab->Return();
            Script(0x3200E991u);
            EntitySetState(this, 2, 4);
        }
        break;
    }
    case 4:
        if (grab->phase == WestBossGrabAttack::kDone) {
            grab->Stop();
            Script(0x654B74D6u);
            EntitySetState(this, 2, 5);
        }
        break;
    case 5:
        if (AnimDone(false))
            NextAction();
        break;
    default:
        break;
    }
}

// @func 0x000BE7F0 WestBossEntity::StepMines
void WestBossEntity::StepMines()
{
    const auto* data = reinterpret_cast<const WestBossAction::Param*>(StepData());
    switch (EntityGetState(this, 2)) {
    case 0:
        Script(0x081279EAu);
        EntitySetState(this, 2, 1);
        break;
    case 1:
        if (AnimDone(false)) {
            Script(0xFEF79CECu);
            static_cast<WestBossMinesAttack*>(attacks[kAttack_Mines])->Throw(data ? data[0].i : 0,
                                                                            data ? data[1].i : 0);
            EntitySetState(this, 2, 2);
        }
        break;
    case 2:
        // The attack moves on by itself once the mines are cleared.
        if (AnimDone(false)) {
            Script(0xB3F507F7u);
            EntitySetState(this, 2, 3);
        }
        break;
    default:
        break;
    }
}

// -- phase 2 steps ----------------------------------------------------------------

// @func 0x000BE9DC WestBossEntity::StepTwoDelay
void WestBossEntity::StepTwoDelay()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const int sub = EntityGetState(this, 2);
    if (sub == 0) {
        Script(0x8EEFCC97u);
        EntitySetState(this, 2, 1);
    } else if (sub == 1 && bossDef->phase2Delay <= EntityStateTime(this, 2)) {
        EntitySetState(this, 1, 1);
    }
}

// @func 0x000BEAF8 WestBossEntity::StepLeap
void WestBossEntity::StepLeap()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const WestBossRound& settings = bossDef->rounds[round];
    auto* leap = reinterpret_cast<LeapData*>(StepData());
    if (!leap)
        return;
    switch (EntityGetState(this, 2)) {
    case 0: {
        leap->leapsLeft = std::max(1, ape::RandomInt(ape::g_gameRandom, settings.minLeaps, settings.maxLeaps));
        Script(0x3F3A642Bu);
        // The arena camera for the leaps.
        if (GameCamera* camera = MainGameCamera()) {
            fixedCamera = new camera::FixedCameraMode(camera);
            fixedCamera->transform = cameraPoint ? cameraPoint->GetWorld() : ape::world::kWorldIdentity;
            fixedCamera->fov = bossDef->cameraFov;
            fixedCamera->target = nullptr;
            fixedCamera->dofEnabled = false;
            fixedCamera->dofIterations = 1;
            fixedCamera->dofBlendAlpha = 0.0f;
            fixedCamera->dofRange = 0.0f;
            fixedCamera->focusDistance = 0.0f;
            camera->PushMode(bossDef->cameraBlendIn, fixedCamera, false);
        }
        EntitySetState(this, 2, 1);
        break;
    }
    case 1:
        if (!AnimDone(false))
            break;
        EntitySetState(this, 2, 2);
        [[fallthrough]];
    case 2:
        Script(0x93A02FA0u);
        EntitySetState(this, 2, 3);
        break;
    case 3: {
        if (!AnimDone(false))
            break;
        // Take off: from here to the next spot (the player, led by their
        // velocity, kept in the arena and within a leap) or, for the last
        // leap, to the target point.
        const ape::Vec3 from = Position();
        leap->start = from;
        ape::Vec3 to;
        if (leap->leapsLeft < 1) {
            to = PointPosition(targetPoint, from);
            WestBossSnapToGround(to, to);
        } else {
            to = {0.0f, 0.0f, 0.0f, 0.0f};
            if (Entity* player = PlayerEntity(0))
                to = player->Position();
            if (settings.leapTime > 0.0f) {
                to.x += playerVelocity.x * settings.leapTime;
                to.y += playerVelocity.y * settings.leapTime;
                to.z += playerVelocity.z * settings.leapTime;
            }
            WestBossClampToArena(to, arena);
            ape::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z, 0.0f};
            float distance = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
            if (distance > 1.0e-5f) {
                distance = std::sqrt(distance);
                delta = {delta.x / distance, delta.y / distance, delta.z / distance, 0.0f};
            }
            distance = std::min(distance, settings.leapDistance);
            to = {from.x + delta.x * distance, from.y + delta.y * distance, from.z + delta.z * distance, 0.0f};
        }
        leap->target = to;
        const float apex = bossDef->leapApex;
        leap->control = {(to.x - from.x) * apex + from.x, (to.y - from.y) * apex + from.y + bossDef->leapHeight,
                         (to.z - from.z) * apex + from.z, 0.0f};
        Script(0x5DB27AF3u);
        EntitySetState(this, 2, 4);
        break;
    }
    case 4: {
        // In the air along the arc.
        float t = settings.leapTime > 0.0f ? EntityStateTime(this, 2) / settings.leapTime : 1.0f;
        t = std::min(std::max(t, 0.0f), 1.0f);
        const float u = 1.0f - t;
        const float a = u * u;
        const float b = 2.0f * u * t;
        const float c = t * t;
        transform.translation = {leap->start.x * a + leap->control.x * b + leap->target.x * c,
                                 leap->start.y * a + leap->control.y * b + leap->target.y * c,
                                 leap->start.z * a + leap->control.z * b + leap->target.z * c,
                                 transform.translation.pad};
        if (t >= 1.0f) {
            if (leap->leapsLeft < 1) {
                Script(0x74D295F5u);
                EntitySetState(this, 2, 5);
            } else {
                if (--leap->leapsLeft < 1) {
                    // The last leap ahead: the arena camera goes.
                    Script(0xC20DDA4Fu);
                    if (fixedCamera) {
                        if (GameCamera* camera = MainGameCamera())
                            camera->RemoveMode(bossDef->cameraBlendOut, fixedCamera);
                        delete fixedCamera;
                        fixedCamera = nullptr;
                    }
                }
                EntitySetState(this, 2, 2);
            }
            Script(0x623DC1A8u);
        }
        break;
    }
    case 5:
        if (AnimDone(false))
            EntitySetState(this, 1, 2);
        break;
    default:
        break;
    }
}

// @func 0x000BF438 WestBossEntity::StepTimeline
void WestBossEntity::StepTimeline(float dt)
{
    auto* data = reinterpret_cast<TimelineData*>(StepData());
    switch (EntityGetState(this, 2)) {
    case 0:
        // The boss hurts on touch while it runs the timeline.
        if (damageTrigger) {
            objects::TriggerVolume* volume = damageTrigger->Volume();
            if (volume && !objects::VolumeIsInWorld(volume))
                objects::VolumeAddToWorld(volume);
            damageTrigger->SetEnabled(true);
        }
        Script(0x7AAAEDE1u);
        EntitySetState(this, 2, 1);
        break;
    case 1:
        if (AnimDone(false)) {
            Script(0xDAA76D25u);
            if (data) {
                data->index = -1;
                data->timer = 0.0f;
            }
            EntitySetState(this, 2, 2);
        }
        break;
    case 2: {
        if (!data)
            break;
        data->timer = std::max(data->timer - dt, 0.0f);
        if (!((data->waiting && !awaitedProjectile) || data->timer <= 0.0f))
            break;
        data->waiting = false;
        awaitedProjectile = nullptr;
        const ape::ApeTArray<TimelineEntry>& timeline = timelines[round];
        do {
            ++data->index;
            if (data->index >= int32_t(timeline.Count())) {
                // The timeline is over.
                if (damageTrigger) {
                    damageTrigger->SetEnabled(false);
                    objects::TriggerVolume* volume = damageTrigger->Volume();
                    if (volume && objects::VolumeIsInWorld(volume))
                        objects::VolumeRemoveFromWorld(volume);
                }
                Script(0xC4FD0A1Au);
                EntitySetState(this, 2, 3);
                return;
            }
            const TimelineEntry& entry = timeline[size_t(data->index)];
            const WestBossEvent& event = *entry.event;
            data->timer = event.delay;
            if (event.delay < 0.0f && event.kind == WestBossEvent::kFireAtPlayer) {
                data->waiting = true;
                data->timer = event.timeout;
            }
            const ape::Vec3 from = PointPosition(entry.point, {0.0f, 0.0f, 0.0f, 0.0f});
            switch (event.kind) {
            case WestBossEvent::kFire: {
                ape::Matrix34 frame;
                ape::Vec3 direction;
                AimFrame(from, PointPosition(entry.target, from), frame, direction);
                SpawnBossProjectile(event.speed, projectileDef, this, frame, direction, nullptr);
                break;
            }
            case WestBossEvent::kFireAtPlayer: {
                Entity* player = PlayerEntity(0);
                ape::Matrix34 frame;
                ape::Vec3 direction;
                AimFrame(from, player ? player->Position() : from, frame, direction);
                Entity* target = (player && (player->typeBits[0] & kClassBitPlayer)) ? player : nullptr;
                if (Entity* shot = SpawnBossProjectile(event.speed, homingProjectileDef, this, frame, direction,
                                                       target)) {
                    if (data->waiting)
                        awaitedProjectile = shot;
                    ProjectileSetLifetime(shot, event.timeout);
                }
                break;
            }
            case WestBossEvent::kScript:
                if (event.script != 0) {
                    if (ape::ApeAnimScript* script =
                            ape::ApeAnimScriptLibrary::FindScriptAnywhere(event.script, kScriptLibrary, true)) {
                        auto* instance = new ape::ApeAnimScriptInstance(script);
                        instance->SetRemoveWhenFinished(true);
                        ape::ApeAnimScriptInstance::Register(instance);
                    }
                }
                break;
            default:
                break;
            }
        } while (data->timer <= 0.0f);
        break;
    }
    case 3:
        if (AnimDone(false))
            EntitySetState(this, 1, 3);
        break;
    default:
        break;
    }
}

// @func 0x000BFB78 WestBossEntity::StepVulnerable
void WestBossEntity::StepVulnerable()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const int sub = EntityGetState(this, 2);
    if (sub == 0) {
        if (damageTrigger) {
            damageTrigger->SetEnabled(false);
            objects::TriggerVolume* volume = damageTrigger->Volume();
            if (volume && objects::VolumeIsInWorld(volume))
                objects::VolumeRemoveFromWorld(volume);
        }
        if (body && !RigidBodyInWorld(body))
            RigidBodyAddToWorld(body, 1);
        Script(0x7E5B6BC5u);
        if (uint8_t* data = StepData())
            *reinterpret_cast<float*>(data) = bossDef->rounds[round].stuckTime;
        EntitySetState(this, 2, 1);
    } else if (sub == 1) {
        const auto* data = reinterpret_cast<const float*>(StepData());
        if (!data || *data <= EntityStateTime(this, 2)) {
            // Not hit in time: the player is pushed away (and the step
            // remembers that the time ran out).
            EntitySetState(this, 1, 6);
            if (uint8_t* next = StepData())
                next[0] = 1;
        }
    }
}

// @func 0x000BFD7C WestBossEntity::StepRecover
void WestBossEntity::StepRecover()
{
    const int sub = EntityGetState(this, 2);
    if (sub == 0) {
        Script(0x5BA5377Eu);
        EntitySetState(this, 2, 1);
    } else if (sub == 1 && AnimDone(false)) {
        EntitySetState(this, 1, 5);
    }
}

// @func 0x000BFEE0 WestBossEntity::StepStruck
void WestBossEntity::StepStruck()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const WestBossRound& settings = bossDef->rounds[round];
    auto dropStrafeCamera = [this]() {
        if (!strafeCamera)
            return;
        if (Entity* player = PlayerCharacter())
            static_cast<Character*>(player)->SetReference1AC(nullptr);
        if (GameCamera* camera = MainGameCamera())
            camera->RemoveMode(g_westBossStuckCameraEaseOutTime.Get(), strafeCamera);
        delete strafeCamera;
        strafeCamera = nullptr;
    };

    const int sub = EntityGetState(this, 2);
    switch (sub) {
    case 0:
        // The "stuck" camera keeps the player and the boss in view.
        if (GameCamera* camera = MainGameCamera()) {
            strafeCamera = new camera::StrafeCameraMode(transform.translation.y, camera, PlayerEntity(0), this);
            camera->PushMode(g_westBossStuckCameraEaseInTime.Get(), strafeCamera, false);
        }
        if (Entity* player = PlayerCharacter())
            static_cast<Character*>(player)->SetReference1AC(this);
        EntitySetState(this, 2, 1);
        break;
    case 1:
        Script(0x4DA0C5BDu);
        EntitySetState(this, 2, 2);
        break;
    case 2:
        if (settings.vulnerableTime <= EntityStateTime(this, 2)) {
            dropStrafeCamera();
            EntitySetState(this, 1, 6);
        }
        break;
    case 3:
    case 4:
    case 5:
        // A hit from one side or the other (or anywhere).
        Script(sub == 3 ? 0x6F017851u : sub == 4 ? 0x7183F2F2u : 0xAA314644u);
        // NOTE: the source and type registers of the console call are not
        // set up here; the port passes none.
        Damage(bossDef->hitDamage, nullptr, 0);
        if (health <= settings.healthLeft)
            EntityPostScriptMessage(this, kEventGroup, kMsg_PhaseTwoDone[round], 0);
        EntitySetState(this, 2, 6);
        break;
    case 6:
        if (AnimDone(false)) {
            if (settings.vulnerableTime <= EntityStateTime(this, 2)) {
                dropStrafeCamera();
                EntitySetState(this, 1, 6);
            } else {
                EntitySetState(this, 2, 1);
            }
        }
        break;
    default:
        break;
    }

    // While struck, the camera follows the West boss tuning.
    if (strafeCamera && EntityGetState(this, 1) == 5 && PlayerEntity(0)) {
        camera::StrafeSettings& target = strafeCamera->target;
        target.interp = g_westBossStuckCameraInterp.Get();
        target.gimbalRadius = std::max(g_westBossStuckCameraGimbalRadius.Get(), 0.1f);
        target.angleHome = std::min(std::max(g_westBossStuckCameraAngle.Get(), -89.9f), 89.9f);
        target.posAdjust = {0.0f, g_westBossStuckCameraTargetYOffset.Get(), g_westBossStuckCameraTargetZOffset.Get(),
                            0.0f};
    }
}

// @func 0x000C0690 WestBossEntity::StepPushPlayer
void WestBossEntity::StepPushPlayer()
{
    const auto* bossDef = static_cast<const WestBossDef*>(def);
    const int sub = EntityGetState(this, 2);
    if (sub == 0) {
        if (body && RigidBodyInWorld(body))
            RigidBodyRemoveFromWorld(body);
        if (Entity* player = PlayerCharacter()) {
            CharacterSwapForBossEnd(player, FindEntityDef(kDef_Sly));
            // The furnace nearest to the boss; a player close to it is thrown off.
            int nearest = -1;
            float bestDistSq = 3.4028235e38f;
            for (int i = 0; i < 3; ++i) {
                const ape::world::ApeObj* point = furnaces[i].point;
                if (!point)
                    continue;
                const ape::Vec3& p = point->GetWorld().translation;
                const float dx = p.x - transform.translation.x;
                const float dz = p.z - transform.translation.z;
                const float distSq = dz * dz + dx * dx;
                if (distSq < bestDistSq) {
                    bestDistSq = distSq;
                    nearest = i;
                }
            }
            const ape::Vec3 furnace = nearest >= 0 ? furnaces[nearest].point->GetWorld().translation
                                                   : ape::world::kWorldIdentity.translation;
            const ape::Vec3& at = player->Position();
            const float dx = at.x - furnace.x;
            const float dy = at.y - furnace.y;
            const float dz = at.z - furnace.z;
            if (dz * dz + dx * dx + dy * dy < bossDef->pushRadius * bossDef->pushRadius)
                CharacterKnockAway(player,
                                   nearest >= 0 ? furnaces[nearest].point->GetWorld() : ape::world::kWorldIdentity,
                                   bossDef->pushAngle, {bossDef->field_2F0, bossDef->field_2F4, bossDef->field_2F8});
        }
        if (animScript) {
            const uint8_t* data = StepData();
            Script((data && data[0]) ? 0xD18ADDE5u : 0xFD23BD35u);
        }
        EntitySetState(this, 2, 1);
    } else if (sub == 1 && AnimDone(false)) {
        EntitySetState(this, 1, 1);
    }
}

} // namespace entity
} // namespace sly

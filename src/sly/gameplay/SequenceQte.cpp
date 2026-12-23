// openTIT - The sequencer's QTE commands: arc QTE (face the camera) and
// actor QTE (mash a button to push actors along a clip). See
// SequenceCommands3.h.
#include "sly/gameplay/SequenceCommands3.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "crt/libc/Libc.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/Components.h"
#include "sly/components/ControlComponents.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "ape/core/ApeString.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/tuning/ParisChaseTuning.h"
#include "sly/game/FxManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace sly {
namespace gameplay {

namespace {

constexpr float kRadToDeg = 57.2957763671875f;
// Blend of the camera when it is set free / taken back.
constexpr float kCameraHandOverBlend = 0.5f;
// Component type of the player's own controls.
constexpr uint32_t kControl_Player = 5;

SlyGame* World() { return g_game; }

// The character of local player `index` (null unless it is a character).
entity::Character* PlayerCharacterOf(int32_t index)
{
    entity::Entity* entity = World()->Player(index).character;
    if (!entity || !(entity->typeBits[0] & 0x8u))
        return nullptr;
    return static_cast<entity::Character*>(entity);
}

// The player's own control component (null when another kind controls it).
components::ControlPlayerComponent* PlayerControls(entity::Character* character)
{
    entity::EntityComponent* control = character->field_17C;
    if (!control || control->type != kControl_Player)
        return nullptr;
    return static_cast<components::ControlPlayerComponent*>(control);
}

// Switches the player's controls on or off.
void SetPlayerControlsEnabled(entity::Character* character, bool enabled)
{
    if (entity::EntityComponent* controller = character->controller) {
        controller->SetOption(!enabled);
        controller->ResetState();
    }
    if (components::ControlPlayerComponent* controls = PlayerControls(character)) {
        controls->EnableAllActions(enabled);
        controls->SetInputEnabled(enabled);
    }
}

// Hands the camera over without its active blend time getting in the way.
void SetCameraActive(entity::GameCamera* camera, bool active)
{
    const float blend = camera->animBlendTime;
    camera->animBlendTime = kCameraHandOverBlend;
    camera->SetActive(active);
    camera->animBlendTime = blend;
}

float AngleBetweenDeg(float cosine)
{
    return crt::ACosF(std::min(std::max(cosine, -1.0f), 1.0f)) * kRadToDeg;
}

} // namespace

// ===========================================================================
// Arc QTE

// @func 0x00434E0C SeqArcQteCommand::SeqArcQteCommand
SeqArcQteCommand::SeqArcQteCommand(float pitchMargin, float yawLimit, float holdTime, int32_t player)
    : SequenceCommand(true), m_savedPivot(ape::world::kWorldIdentity), m_player(player),
      m_pitchMargin(pitchMargin), m_yawLimit(yawLimit), m_holdTime(holdTime)
{
}

// @func 0x00434EFC SeqArcQteCommand::Execute
void SeqArcQteCommand::Execute()
{
    if (entity::GameCamera* camera = World()->camera) {
        if (camera->object)
            m_savedPivot = *camera->object->m_pivot;
        SetCameraActive(camera, false);
        camera::CameraMode* mode = camera->TopMode();
        if (mode && mode->GetType() == camera::kCamMode_Default)
            static_cast<camera::DefaultCameraMode*>(mode)->SetField214(true);
    }
    if (entity::Character* character = PlayerCharacterOf(0))
        SetPlayerControlsEnabled(character, false);
    SequenceCommand::Execute();
}

// @func 0x00435168 SeqArcQteCommand::Update
bool SeqArcQteCommand::Update(float dt)
{
    entity::GameCamera* camera = World()->camera;
    const entity::Entity* player = World()->Player(m_player).character;
    const ape::Vec3& look = camera->transform.zAxis;
    const ape::Vec3& facing = player->transform.zAxis;
    const float facingCos = facing.x * look.x + facing.y * look.y + facing.z * look.z;
    const float yaw = AngleBetweenDeg(facingCos);
    const float upCos = look.y;   // the up axis is +y
    const float pitch = AngleBetweenDeg(upCos);

    // The view must point up and roughly along the character's facing.
    if (upCos > 0.0f && facingCos > 0.0f && pitch <= 90.0f - m_pitchMargin && yaw <= m_yawLimit)
        m_heldTime += dt;
    else
        m_heldTime = 0.0f;
    if (m_heldTime < m_holdTime)
        return false;

    if (entity::Character* character = PlayerCharacterOf(0))
        SetPlayerControlsEnabled(character, true);
    SetCameraActive(camera, true);
    if (camera->object) {
        // The camera's animated pivot is put back the way it was.
        auto& pivot = const_cast<ape::Matrix34&>(*camera->object->m_pivot);
        pivot.xAxis = {m_savedPivot.xAxis.x, m_savedPivot.xAxis.y, m_savedPivot.xAxis.z, pivot.xAxis.pad};
        pivot.yAxis = {m_savedPivot.yAxis.x, m_savedPivot.yAxis.y, m_savedPivot.yAxis.z, pivot.yAxis.pad};
        pivot.zAxis = {m_savedPivot.zAxis.x, m_savedPivot.zAxis.y, m_savedPivot.zAxis.z, pivot.zAxis.pad};
        pivot.translation = {m_savedPivot.translation.x, m_savedPivot.translation.y, m_savedPivot.translation.z,
                             pivot.translation.pad};
        camera->object->MarkDirty();
        m_savedPivot = ape::world::kWorldIdentity;
    }
    return true;
}

// ===========================================================================
// Actor QTE

// @func 0x0043554C SeqActorQteCommand::SeqActorQteCommand
SeqActorQteCommand::SeqActorQteCommand(float goal, float step, float drainScale, float timeLimit, int32_t player,
                                       uint32_t button, const Actor* actors, size_t actorCount)
    : SequenceCommand(true), m_player(player), m_button(button), m_goal(goal), m_step(step),
      m_drainScale(drainScale), m_timeLimit(timeLimit)
{
    m_actors.Init(0x10, nullptr, true);
    for (size_t i = 0; i < actorCount; ++i)
        m_actors.PushBack(actors[i]);
}

namespace {

// Plays `clip` on the actor through its animation component, or its own
// clip player; a started clip ends the actor's root motion mode.
void PlayActorClip(WorldObject* object, uint32_t clip, float speed, bool loop)
{
    auto* actor = reinterpret_cast<entity::Entity*>(object);
    bool started;
    if (auto* anim = static_cast<components::AnimComponent*>(actor->GetCharacterComponent()))
        started = anim->PlayAnim(speed, 0.25f, 0.0f, 0.0f, clip, 0, loop, 0);
    else
        started = actor->PlayClipByHash(speed, 0.25f, 0.0f, clip, 0, loop);
    if (started)
        actor->flags &= ~uint32_t(entity::kEnt_RootMotion);
}

} // namespace

// @func 0x00435708 SeqActorQteCommand::PlayRestClips
void SeqActorQteCommand::PlayRestClips()
{
    for (const Actor& actor : m_actors) {
        if (!actor.entity)
            continue;
        if (actor.restClip)
            PlayActorClip(actor.entity, actor.restClip, 1.0f, true);
        else if (actor.clip)
            PlayActorClip(actor.entity, actor.clip, 0.0f, false);
    }
}

// @func 0x00435978 SeqActorQteCommand::PlayScrubClips
void SeqActorQteCommand::PlayScrubClips()
{
    for (const Actor& actor : m_actors) {
        if (actor.entity && actor.clip)
            PlayActorClip(actor.entity, actor.clip, 0.0f, false);
    }
}

// @func 0x004358D0 SeqActorQteCommand::Execute
void SeqActorQteCommand::Execute()
{
    m_elapsed = 0.0f;
    for (Actor& actor : m_actors)
        actor.entity = FindSequenceEntity(actor.entityName);
    PlayRestClips();
    SequenceCommand::Execute();
}

// @func 0x00435B30 SeqActorQteCommand::Update
bool SeqActorQteCommand::Update(float dt)
{
    if (m_timeLimit >= 0.0f) {
        m_elapsed += dt;
        if (m_elapsed >= m_timeLimit)
            return true;
    }

    // A press this frame adds a step (up to the goal) over `step` seconds;
    // without presses a finished tween starts draining what was gained.
    bool pressed = false;
    SlyGame* world = World();
    entity::Character* character = PlayerCharacterOf(m_player);
    if (character && m_button && character->field_17C) {
        const uint32_t mask = static_cast<components::ControlComponent*>(character->field_17C)->ButtonForAction(m_button);
        if (mask) {
            const uint8_t pad = world->Player(m_player).padIndex;
            const AppPlayer& input = GetAppRuntime().players[pad < kLocalPlayerCount ? pad : 0];
            pressed = (input.inputFlags & mask & input.inputMask & mask) != 0;
        }
    }
    if (pressed) {
        timer.from = m_progress;
        timer.to = std::min(m_progress + m_step, m_goal);
        timer.elapsed = 0.0f;
        timer.SetDuration(m_step);
    } else if (timer.IsFinished() && m_progress > 0.0f) {
        timer.from = m_progress;
        timer.to = 0.0f;
        timer.elapsed = 0.0f;
        timer.SetDuration(m_progress);
    }

    const float previous = m_progress;
    if (!timer.IsFinished())
        timer.Update(dt * (timer.to < m_progress ? m_drainScale : 1.0f));
    m_progress = std::max(std::min(timer.value, m_goal), 0.0f);
    const float delta = m_progress - previous;

    if (previous == 0.0f && delta != 0.0f)
        PlayScrubClips();
    if (delta != 0.0f) {
        const float t = m_progress / m_goal;
        for (const Actor& actor : m_actors) {
            if (!actor.entity)
                continue;
            auto* entity = reinterpret_cast<entity::Entity*>(actor.entity);
            if (auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent()))
                anim->SetLayerTime(t, true, 0);
            else
                entity->SetAnimElapsed(t, true, 0);
            // The clip's root motion over the step moves the actor in its
            // own frame.
            ape::Matrix34 motion = ape::world::kWorldIdentity;
            entity->RootMotionDelta(motion, false, 0, delta);
            ape::Matrix34 moved = entity->transform;
            const ape::Vec3& d = motion.translation;
            moved.translation.x += moved.xAxis.x * d.x + moved.yAxis.x * d.y + moved.zAxis.x * d.z;
            moved.translation.y += moved.xAxis.y * d.x + moved.yAxis.y * d.y + moved.zAxis.y * d.z;
            moved.translation.z += moved.xAxis.z * d.x + moved.yAxis.z * d.y + moved.zAxis.z * d.z;
            entity->SetTransform(moved);
        }
    }
    if (delta != 0.0f && m_progress == 0.0f)
        PlayRestClips();
    return timer.to >= m_goal;
}

// ===========================================================================
// Paris chase steering QTE

namespace {
constexpr uint32_t kParisChaseListenGroup = 0x08F26945u;
constexpr uint32_t kMsg_SteeringOn = ape::NameHash("EnableInput");
constexpr uint32_t kMsg_SteeringOff = ape::NameHash("disableInput");
constexpr uint32_t kVanPhantomFilter = 4;
// The riders: name and the hashes of their moved / anchor entities.
struct RiderNames {
    const char* name;
    uint32_t moved;
    uint32_t anchor;
};
constexpr RiderNames kRiders[] = {
    {"TimeMachine", ape::NameHash("TimeMachine1"), ape::NameHash("TimeMachine2")},
    {"Sly", ape::NameHash("SlyIGC1"), ape::NameHash("SlyIGC2")},
    {"Murray", ape::NameHash("MurrayIGC1"), ape::NameHash("MurrayIGC2")},
};
// Face buttons (pad bits 4-7) and the steering script state each plays.
constexpr uint32_t kFaceButtons = 0xF0u;
constexpr struct {
    uint32_t button;
    uint32_t state;
} kButtonStates[] = {
    {0x10u, ape::NameHash("Triangle")}, {0x20u, ape::NameHash("square")}, {0x40u, ape::NameHash("circle")}, {0x80u, ape::NameHash("Cross")}};

bool IsZero(const ape::Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }

// The pad driving the first game player.
AppPlayer& ChasePad()
{
    return GetAppRuntime().players[World()->players[0].padIndex % kLocalPlayerCount];
}

void PlayRiderClip(entity::Entity* rider, const char* format, const char* name)
{
    auto* anim = static_cast<components::AnimComponent*>(rider->GetCharacterComponent());
    if (anim)
        anim->PlayAdditiveAnim(ape::HashNameNoCase(ape::TempFormat(format, name)), 0, false);
}
} // namespace

// @func 0x004360CC SeqParisChaseQteCommand::SeqParisChaseQteCommand
SeqParisChaseQteCommand::SeqParisChaseQteCommand(uint32_t scriptName, bool turnClips, bool bumpClips)
    : SequenceCommand(true), m_scriptName(scriptName), m_turnClips(turnClips), m_bumpClips(bumpClips)
{
    RegisterListener(static_cast<GameEventListener*>(this), kParisChaseListenGroup, false);
    m_phantom = new physics::Phantom(physics::Shape::MakeSphere(g_parisChaseVanColsize.Get()), physics::IdentityFrame());
    m_phantom->SetFilterInfo(kVanPhantomFilter);
    if (physics::World* world = physics::CurrentWorld())
        world->Add(m_phantom);
}

// @func 0x00436374 SeqParisChaseQteCommand::~SeqParisChaseQteCommand
// @func 0x00436528 SeqParisChaseQteCommand::~SeqParisChaseQteCommand (deleting)
// @func 0x00436570 SeqParisChaseQteCommand::~SeqParisChaseQteCommand (deleting thunk, +0x0C)
// @func 0x004365BC SeqParisChaseQteCommand::~SeqParisChaseQteCommand (thunk, +0x0C)
SeqParisChaseQteCommand::~SeqParisChaseQteCommand()
{
    UnregisterListener(static_cast<GameEventListener*>(this), false);
    if (m_phantom) {
        if (physics::World* world = m_phantom->GetWorld())
            world->Remove(m_phantom);
        delete m_phantom;
        m_phantom = nullptr;
    }
    for (Rider& rider : m_riders) {
        rider.moved->Release(false);
        rider.anchor->Release(false);
    }
    delete m_script;
    m_script = nullptr;
}

// @func 0x004365E4 SeqParisChaseQteCommand::Execute
void SeqParisChaseQteCommand::Execute()
{
    for (const RiderNames& names : kRiders) {
        Rider rider;
        rider.moved = reinterpret_cast<entity::Entity*>(FindSequenceEntity(names.moved));
        rider.anchor = reinterpret_cast<entity::Entity*>(FindSequenceEntity(names.anchor));
        if (!rider.moved || !rider.anchor)
            continue;
        ape::StrCopy(rider.name, names.name);
        rider.moved->AddRef();
        rider.anchor->AddRef();
        m_riders.PushBack(rider);
    }
    SequenceCommand::Execute();
}

// @func 0x004378DC SeqParisChaseQteCommand::HandleSteeringMessage
// NOTE: other messages only format an "unknown event" debug text on the
// console.
void SeqParisChaseQteCommand::HandleSteeringMessage(const entity::EntityMessage& msg)
{
    if (msg.id == kMsg_SteeringOn) {
        m_steering = true;
    } else if (msg.id == kMsg_SteeringOff) {
        m_steering = false;
        m_ending = true;
    }
}

// @func 0x00437978 SeqParisChaseQteCommand::OnGameMessage
void SeqParisChaseQteCommand::OnGameMessage(const entity::EntityMessage& msg)
{
    HandleSteeringMessage(msg);
}

// @func 0x00436A90 SeqParisChaseQteCommand::SweepVan
bool SeqParisChaseQteCommand::SweepVan()
{
    if (m_riders.Count() == 0 || !m_phantom)
        return false;
    if (IsZero(m_sweepFrom) || IsZero(m_sweepTo))
        return false;

    std::vector<physics::ShapeCastResult> hits;
    m_phantom->LinearCastAll(m_sweepFrom, m_sweepTo, hits);
    bool smashed = false;
    for (const physics::ShapeCastResult& hit : hits) {
        if (!hit.object || hit.object->Type() != physics::ObjectType::Body)
            continue;
        auto* owner = reinterpret_cast<entity::Entity*>(
            (uintptr_t)hit.object->GetProperty(physics::kProp_OwnerPtr, 0));
        if (!owner)
            continue;
        bool isRider = false;
        for (const Rider& rider : m_riders)
            if (rider.moved == owner)
                isRider = true;
        // NOTE: entity flag bit 1 (kEnt_Active in the port's naming) spares
        // the target, as on the console.
        if (isRider || !owner->HasTypeBit(1) || (owner->flags & entity::kEnt_Active))
            continue;
        // NOTE: the console passes an undefined source.
        static_cast<entity::ScriptedEntity*>(owner)->Damage(static_cast<entity::ScriptedEntity*>(owner)->maxHealth,
                                                            nullptr, 0);
        smashed = true;
    }
    return smashed;
}

// @func 0x00436E98 SeqParisChaseQteCommand::Update
bool SeqParisChaseQteCommand::Update(float dt)
{
    // Riders that left the world are dropped.
    for (uint32_t i = 0; i < m_riders.Count();) {
        if (m_riders[i].moved->IsAlive()) {
            ++i;
            continue;
        }
        m_riders[i].moved->Release(false);
        for (uint32_t k = i; k + 1 < m_riders.Count(); ++k)
            m_riders[k] = m_riders[k + 1];
        m_riders.PopBack();
    }

    AppPlayer& pad = ChasePad();
    const float input = std::clamp(pad.GetAnalog(0) + pad.GetAnalog(2), -1.0f, 1.0f);
    const uint32_t pressed = pad.inputFlags & pad.inputMask & kFaceButtons;

    // A face button while steering starts the steering script's matching state.
    if (pressed && m_steering && !m_script && m_scriptName) {
        if (ape::ApeAnimScript* script = ape::ApeAnimScriptLibrary::FindScriptAnywhere(m_scriptName, 0, true)) {
            m_script = new ape::ApeAnimScriptInstance(script);
            m_script->SetRemoveWhenFinished(false);
            for (const auto& entry : kButtonStates) {
                if (pressed & entry.button) {
                    m_script->SetStateAndUpdate(entry.state);
                    break;
                }
            }
        }
    }
    if (m_script) {
        m_script->Update(dt);
        if (m_script->IsFinished(false)) {
            delete m_script;
            m_script = nullptr;
        }
    }

    // Sideways offset: steered while steering is on, else eased back to the
    // lane at twice the speed.
    const float speed = g_parisChaseDeviationSpeed.Get();
    const float maxDeviation = g_parisChaseMaxVanDeviation.Get();
    const float stepScale = speed * dt;
    float delta = -(stepScale * input);
    if (!m_steering && m_deviation != 0.0f) {
        delta = speed * 2.0f * dt;
        if (m_deviation > 0.0f)
            delta = -delta;
        if (std::fabs(delta) > std::fabs(m_deviation))
            delta = -m_deviation;
    }
    const float deviation = std::clamp(m_deviation + delta, -maxDeviation, maxDeviation);
    const float change = deviation - m_deviation;
    m_deviation = deviation;

    // The camera rolls towards the offset, its rate of change and the stick.
    const float target = g_parisChaseCameraRollDeviationScale.Get() * deviation / maxDeviation +
                         g_parisChaseCameraRollDeviationRateScale.Get() * change / stepScale -
                         g_parisChaseCameraRollInputScale.Get() * input * (m_steering ? 1.0f : 0.0f);
    const float maxStep = g_parisChaseCameraRollMaxRollRate.Get() * dt;
    m_roll += std::clamp(target - m_roll, -maxStep, maxStep);
    game::FxManager* fx = game::GetFxManager();
    fx->cameraRoll = m_roll;

    // Each rider follows its anchor, pushed sideways by the offset.
    for (uint32_t i = 0; i < m_riders.Count(); ++i) {
        Rider& rider = m_riders[i];
        if (rider.moved->object) {
            rider.moved->object->MarkDirty();
            rider.moved->object->UpdateWorld(false, false);
        }
        ape::Matrix34 frame = rider.anchor->transform;
        const ape::Vec3 down{0.0f, -1.0f, 0.0f, 0.0f};   // 0x01164B90
        const ape::Vec3& forward = frame.zAxis;
        const ape::Vec3 side{forward.y * down.z - forward.z * down.y, forward.z * down.x - forward.x * down.z,
                             forward.x * down.y - forward.y * down.x, 0.0f};
        frame.translation.x += side.x * deviation;
        frame.translation.y += side.y * deviation;
        frame.translation.z += side.z * deviation;
        rider.moved->SetTransform(frame);

        if (i == 0) {
            // The van's path this frame, for the sweep.
            m_sweepFrom = m_sweepTo;
            m_sweepTo = {frame.translation.x, frame.translation.y, frame.translation.z, 0.0f};
        } else if (i == 1 && input != 0.0f) {
            // Sly turns when the stick is pushed or changes side.
            const bool turned = m_lastInput == 0.0f || (m_lastInput > 0.0f && input < 0.0f) ||
                                (m_lastInput < 0.0f && input > 0.0f);
            if (turned && m_turnClips)
                PlayRiderClip(rider.moved, input > 0.0f ? "IGC_Prologue_%s_TurnL" : "IGC_Prologue_%s_TurnR",
                              rider.name);
        }
    }
    m_lastInput = input;

    if (input == 0.0f && m_deviation == 0.0f && m_ending && !m_steering) {
        fx->cameraRoll = 0.0f;
        return true;
    }

    m_shakeCooldown -= dt;
    if (SweepVan()) {
        if (m_bumpClips) {
            for (Rider& rider : m_riders)
                PlayRiderClip(rider.moved, "IGC_Prologue_%s_Bump", rider.name);
        } else if (m_shakeCooldown <= 0.0f) {
            const float duration = g_parisChaseCameraShakeCamShakeDuration.Get();
            m_shakeCooldown = duration;
            game::CameraShake shake;
            shake.values[0] = 0.0f;
            shake.values[1] = duration;
            shake.values[2] = g_parisChaseCameraShakeCamShakeMagnitude.Get();
            shake.values[3] = g_parisChaseCameraShakeCamShakeRampUpStartMagnitude.Get();
            const uint32_t falloff = g_parisChaseCameraShakeCamShakeFOModeHash.Get();
            std::memcpy(&shake.values[4], &falloff, sizeof(falloff));
            shake.values[5] = g_parisChaseCameraShakeCamShakeFOStartTime.Get();
            shake.values[6] = g_parisChaseCameraShakeCamShakePitch.Get();
            shake.values[7] = g_parisChaseCameraShakeCamShakeYaw.Get();
            shake.values[8] = g_parisChaseCameraShakeCamShakeRoll.Get();
            shake.values[9] = g_parisChaseCameraShakeCamShakePitchFrequency.Get();
            shake.values[10] = g_parisChaseCameraShakeCamShakeYawFrequency.Get();
            shake.values[11] = g_parisChaseCameraShakeCamShakeRollFrequency.Get();
            shake.values[12] = 0.0f;
            shake.position = {0.0f, 0.0f, 0.0f, 0.0f};
            shake.radius = -1.0f;
            fx->AddCameraShake(shake);
            pad.Rumble(1.0f, duration);
        }
    }
    return false;
}

} // namespace gameplay
} // namespace sly

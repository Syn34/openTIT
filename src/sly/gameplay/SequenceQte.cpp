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

#include <algorithm>
#include <cmath>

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

// Switches the player's controls on or off. NOTE: the console also writes
// the control component's byte +0x58 (0x0027C98C, input blocked), which the
// port's component does not model.
void SetPlayerControlsEnabled(entity::Character* character, bool enabled)
{
    if (entity::EntityComponent* controller = character->controller) {
        controller->SetOption(!enabled);
        controller->ResetState();
    }
    if (components::ControlPlayerComponent* controls = PlayerControls(character))
        controls->EnableAllActions(enabled);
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

} // namespace gameplay
} // namespace sly

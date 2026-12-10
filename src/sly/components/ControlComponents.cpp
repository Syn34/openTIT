// openTIT - Control components built by code (0x0027C290-0x00280628).
#include "sly/components/ControlComponents.h"

#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"
#include "ape/world/ApeObj.h"
#include "sly/objects/WheeledVehicle.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"

#include "ape/math/ApeMath.h"

#include "sly/components/AnimComponent.h"
#include "sly/components/ComponentTuning.h"
#include "sly/game/GameMath.h"
#include <cstring>
#include <algorithm>
#include <cmath>

namespace sly {
namespace components {

namespace {

// Pad buttons (the masks of the button table 0x00AD429C).
enum PadButton : uint32_t {
    kPad_Up = 0x0001, kPad_Down = 0x0002, kPad_Left = 0x0004, kPad_Right = 0x0008,
    kPad_Triangle = 0x0010, kPad_Square = 0x0020, kPad_Circle = 0x0040, kPad_Cross = 0x0080,
    kPad_L1 = 0x0100, kPad_R1 = 0x0200, kPad_L2 = 0x0400, kPad_R2 = 0x0800,
    kPad_L3 = 0x1000, kPad_R3 = 0x2000,
};

// Player character actions (table 0x00F64A78).
constexpr ActionBinding kPlayerActions[] = {
    {0x0022EC2Eu, kPad_Cross},     // "Jump"
    {0x1AF3AD1Au, kPad_Circle},    // "ClimbAttach"
    {0x1F3ED668u, kPad_Triangle},  // "ClimbDetach"
    {0x922FF61Au, kPad_R1},        // "Sprint"
    {0x898CCF3Fu, kPad_Square},    // "AttackPri"
    {0x898CD8E9u, kPad_Triangle},  // "AttackSec"
    {0x898C9641u, kPad_Circle},    // "AttackAlt"
    {0xDAD5A4F7u, kPad_Circle},    // "Pickpocket"
    {0x57F4FA42u, kPad_Circle},    // "InteractEnter"
    {0xD98C2C54u, kPad_Circle},    // "InteractExit"
    {0xB260869Du, kPad_R3},        // "BinocEnter"
    {0x81A02899u, kPad_R3},        // "BinocExit"
    {0xB32303E4u, kPad_R1},        // "BinocShoot"
    {0xB694FD32u, kPad_R2},        // "SuperAbil1"
    {0xB694FD33u, kPad_R2},        // "SuperAbil2"
    {0x3F2950FFu, kPad_L2},        // "Disguise"
    {0x040C2B85u, kPad_R1},        // "Glide"
    {0x0000FD25u, kPad_L1},        // "Aim"
    {0x04B38BFFu, kPad_R1},        // "Shoot"
    {0x001F32A2u, kPad_Triangle},  // "Bomb"
    {0x00000A9Bu, kPad_Up},        // "Up"
    {0x00201CA2u, kPad_Down},      // "Down"
    {0x00239807u, kPad_Left},      // "Left"
    {0x04A5C9FCu, kPad_Right},     // "Right"
    {0x375599D9u, kPad_L3},        // "RadarActivate"
    {0xF91ADF94u, kPad_R2},        // "CrackShot"
    {0x0026772Eu, kPad_R2},        // "Roar"
    {0xBC885EFCu, kPad_R2},        // "BallRoll"
    {0xEE1B444Eu, kPad_R2},        // "SlowTime"
    {0x924B3E09u, kPad_R2},        // "SuperJump"
    {0x6DB2AC20u, kPad_R2},        // "Detonate"
};

// Vehicle actions (table 0x00AD46A8).
constexpr ActionBinding kVehicleActions[] = {
    {0x13A2F438u, kPad_Triangle},  // "Reorient"
    {0xCC2E66DDu, kPad_Cross},     // "Accelerate"
    {0xAD399676u, kPad_Square},    // "BrakeAndReverse"
    {0xA96387FCu, kPad_R2},        // "Handbrake"
    {0x5F69EA3Eu, kPad_Left},      // "CycleControlLeft"
    {0x8E29BEA5u, kPad_Right},     // "CycleControlRight"
    {0x04B38BFFu, kPad_R1},        // "Shoot"
    {0x3F2950FFu, kPad_L2},        // "Disguise"
    {0x04C795FEu, kPad_L1},        // "Turbo"
    {0x0021ED83u, kPad_Circle},    // "Horn"
    {0x0021ED83u, kPad_L3},        // "Radar" (the hash repeats in the table)
};

// Radar controller actions (table 0x00AD481C).
constexpr ActionBinding kRadarActions[] = {
    {0x0021ED83u, kPad_L3},        // "Radar"
};

constexpr int kPlayerActionCount = int(sizeof(kPlayerActions) / sizeof(kPlayerActions[0]));
static_assert(kPlayerActionCount == 31, "the player action table has 31 entries");

template <size_t N>
uint32_t FindButton(const ActionBinding (&table)[N], uint32_t action)
{
    for (const ActionBinding& binding : table) {
        if (binding.action == action)
            return binding.button;
    }
    return 0;
}

} // namespace

// @func 0x0027C290 ControlComponent::Update
void ControlComponent::Update(float dt)
{
    (void)dt;
    constexpr int kActionCount = 31;
    for (int i = 0; i < kActionCount; ++i) {
        if (!(pressed & (1u << i)))
            continue;
        uint32_t& word = input.actions[i >> 4];
        const int shift = (i & 15) * 2;
        // Bit 0: held; bit 1: went down this frame (only if it was not held).
        const uint32_t state = (word & (1u << shift)) ? 1u : 3u;
        word = (word & ~(3u << shift)) | (state << shift);
    }
    pressed = 0;
}

// @func 0x0074EC88 ControlComponentDesc::~ControlComponentDesc (copy, character module)
// @func 0x0074ECFC ControlComponentDesc::~ControlComponentDesc (deleting, copy, character module)
// @func 0x0075D6E8 ControlComponentDesc::~ControlComponentDesc (copy, vehicle module)
// @func 0x0075D974 ControlComponentDesc::~ControlComponentDesc (deleting, copy, vehicle module)
// @func 0x0075DA44 ControlComponentDesc::~ControlComponentDesc (copy 2, vehicle module)
// @func 0x0075DB28 ControlComponentDesc::~ControlComponentDesc (deleting, copy 2, vehicle module)
ControlComponentDesc::~ControlComponentDesc() = default;

// @func 0x0074EBBC CodeComponentDesc::~CodeComponentDesc (copy, character module)
// @func 0x0074EDCC CodeComponentDesc::~CodeComponentDesc (deleting, copy, character module)
// @func 0x0075D6A4 CodeComponentDesc::~CodeComponentDesc (copy, vehicle module)
// @func 0x0075D9DC CodeComponentDesc::~CodeComponentDesc (deleting, copy, vehicle module)
CodeComponentDesc::~CodeComponentDesc() = default;

// -- pad controllers ---------------------------------------------------------------

// The destructors only run the base destructor.
// @func 0x007633D4 ControlPlayerComponent::~ControlPlayerComponent
// @func 0x007634D0 ControlPlayerComponent::~ControlPlayerComponent (deleting)
ControlPlayerComponent::~ControlPlayerComponent() = default;
// @func 0x007635F0 ControlPassiveComponent::~ControlPassiveComponent
// @func 0x007636EC ControlPassiveComponent::~ControlPassiveComponent (deleting)
ControlPassiveComponent::~ControlPassiveComponent() = default;
// @func 0x00763850 ControlVehicleComponent::~ControlVehicleComponent
// @func 0x0076394C ControlVehicleComponent::~ControlVehicleComponent (deleting)
ControlVehicleComponent::~ControlVehicleComponent() = default;
// @func 0x00763AB0 ControlRadarComponent::~ControlRadarComponent
// @func 0x00763BAC ControlRadarComponent::~ControlRadarComponent (deleting)
ControlRadarComponent::~ControlRadarComponent() = default;

namespace {

// The ground-plane direction of a stick seen from the main view's camera
// (normalised once the stick is out of its rest position).
ape::Vec3 StickToGround(float x, float y, float magnitude)
{
    constexpr float kMinMagnitude = 1e-05f;
    ape::Vec3 move{};
    agl::AglRenderTarget* view = g_game ? g_game->mainView : nullptr;
    if (!view)
        return move;
    const ape::Matrix34& camera = view->camera;
    move = {x * camera.xAxis.x + y * camera.zAxis.x, 0.0f, x * camera.xAxis.z + y * camera.zAxis.z, 0.0f};
    if (magnitude >= kMinMagnitude) {
        const float length = std::sqrt(move.x * move.x + move.z * move.z);
        if (length > 0.0f)
            move = {move.x / length, 0.0f, move.z / length, 0.0f};
    }
    return move;
}

// The two-bit action states of a binding table from the pad's buttons:
// held while the button is, "went down" when it changed this frame too.
template <size_t N>
void ReadActions(const ActionBinding (&table)[N], const AppPlayer& player, uint32_t disabled,
                 ControlComponent::Input& input)
{
    const uint32_t held = player.inputFlags;
    const uint32_t changed = player.inputMask;
    for (size_t i = 0; i < N; ++i) {
        const uint32_t button = table[i].button;
        const bool allowed = (disabled & (1u << i)) == 0;
        const bool down = allowed && (button & held) != 0;
        const bool wentDown = down && (button & changed) != 0;
        uint32_t& word = input.actions[i >> 4];
        const int shift = int(i & 15) * 2;
        const uint32_t state = (down ? 1u : 0u) | (wentDown ? 2u : 0u);
        word = (word & ~(3u << shift)) | (state << shift);
    }
}

// The vehicle and radar controllers' update: the left stick mapped from
// the square onto the circle, its ground direction and the table's actions.
template <size_t N>
void UpdatePadController(ControlComponent& control, uint32_t pad, const ActionBinding (&table)[N])
{
    control.ResetState();
    if (!g_game || g_game->timeSource || !control.enabled || pad >= uint32_t(kLocalPlayerCount))
        return;
    const AppPlayer& player = GetAppRuntime().players[pad];
    float x = player.GetAnalog(0);
    float y = player.GetAnalog(1);
    const float angle = std::atan2(y, x);
    const float c = std::fabs(ape::FastCos(angle));
    const float s = std::fabs(ape::FastSin(angle));
    const float scale = s < c ? c : s;
    x *= scale;
    y *= scale;
    ControlComponent::Input& input = control.input;
    input.stick = {x, 0.0f, y, 0.0f};
    input.magnitude = std::min(std::sqrt(x * x + y * y), 1.0f);
    input.move = StickToGround(x, y, input.magnitude);
    ReadActions(table, player, 0, input);
}

} // namespace

// @func 0x0027E508 ControlVehicleComponent::Update
void ControlVehicleComponent::Update(float dt)
{
    (void)dt;
    UpdatePadController(*this, pad, kVehicleActions);
}

// @func 0x0027FCB8 ControlRadarComponent::Update
void ControlRadarComponent::Update(float dt)
{
    (void)dt;
    UpdatePadController(*this, pad, kRadarActions);
}

// @func 0x0027C478 ControlPlayerComponent::Update
void ControlPlayerComponent::Update(float dt)
{
    input = Input();
    if (!g_game || g_game->timeSource || !enabled)
        return;
    if (pad >= uint32_t(kLocalPlayerCount))
        return;
    const AppPlayer& player = GetAppRuntime().players[pad];

    // The left stick, and the direction it points on the ground as seen
    // from the camera.
    const float x = player.GetAnalog(0);
    const float y = player.GetAnalog(1);
    input.stick = {x, 0.0f, y, 0.0f};
    input.magnitude = std::min(std::sqrt(x * x + y * y), 1.0f);
    input.move = StickToGround(x, y, input.magnitude);
    if (inputLocked) {
        input.stick = {};
        input.magnitude = 0.0f;
        input.move = {};
    }

    // The actions the player may use.
    ReadActions(kPlayerActions, player, disabledActions, input);
    ControlComponent::Update(dt);
}

// @func 0x0027C9A0 ControlPlayerComponent::ButtonForAction
uint32_t ControlPlayerComponent::ButtonForAction(uint32_t action) const { return FindButton(kPlayerActions, action); }

// @func 0x0027E8F4 ControlVehicleComponent::ButtonForAction
uint32_t ControlVehicleComponent::ButtonForAction(uint32_t action) const { return FindButton(kVehicleActions, action); }

// @func 0x002800A4 ControlRadarComponent::ButtonForAction
uint32_t ControlRadarComponent::ButtonForAction(uint32_t action) const { return FindButton(kRadarActions, action); }

// -- scripted controllers ----------------------------------------------------------

int ControlScriptedComponent::MessageState(const Message& message, bool* ownerDead)
{
    int state = machine.GetState(0);
    if (message.type == gameplay::StateMachine::kMsg_Enter && message.layer == 0)
        state = message.newState;
    *ownerDead = false;
    if (message.type == gameplay::StateMachine::kMsg_Update) {
        input.stick = {};
        input.move = {};
        input.magnitude = 0.0f;
        input.actions[0] = input.actions[1] = 0;
        input.pad = 0;
        // NOTE: the owner is read as a scripted entity (health at +0x15C).
        const auto* scripted = static_cast<const entity::ScriptedEntity*>(owner);
        *ownerDead = scripted->health <= 0.0f;
    }
    return state;
}

// @func 0x0027CE34 ControlScriptedA::~ControlScriptedA
// @func 0x0027CF60 ControlScriptedA::~ControlScriptedA (deleting)
// @func 0x0027D200 ControlScriptedA::~ControlScriptedA (state machine thunk)
// @func 0x0027D0A8 ControlScriptedA::~ControlScriptedA (state machine thunk, deleting)
ControlScriptedA::~ControlScriptedA() = default;

// @func 0x0027E330 ControlScriptedA::OnStateMessage
// @func 0x0027E480 ControlScriptedA::OnStateMessage (state machine thunk)
bool ControlScriptedA::OnStateMessage(const Message& message)
{
    bool ownerDead = false;
    const int state = MessageState(message, &ownerDead);
    if (ownerDead)
        return true;
    switch (state) {
    case 4: return State4(message);
    case 3: return State3(message);
    case 2: return State2(message);
    case 1: return State1(message);
    default: return true;
    }
}

bool ControlScriptedComponent::FollowSpline(const Message& message)
{
    auto* follow = reinterpret_cast<SplineFollowState*>(machine.StateData(0));
    if (message.type != gameplay::StateMachine::kMsg_Update || !follow || !follow->spline || !owner)
        return true;
    ape::world::ApeSplineInstance* spline = follow->spline;
    // NOTE: on the first frame of layer 1 the console evaluates the spline
    // at the stored parameter and drops the result.

    // How far along the spline the owner gets this frame.
    const ape::Vec3 velocity = owner->GetVelocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const float step = std::sqrt(3.0f * speed * speed);   // NOTE: as on the console
    uint32_t segment = 0;
    float distance = 0.0f;
    const float here = spline->FindClosestParam(owner->transform.translation, &segment, &distance);
    if ((here == 0.0f && follow->direction >= 0) || (here == 1.0f && follow->direction < 0)) {
        machine.SetState(0, 0);
        return false;
    }
    // NOTE: the console steps against the stored direction's sign.
    const float sign = follow->direction < 0 ? 1.0f : -1.0f;
    float length = 1.0f;
    if (const ape::world::ApeSplineDef* def = spline->GetSplineDef())
        length = def->m_spline.GetLength();
    const float ahead = std::clamp(here + step * message.dt * sign / length, 0.0f, 1.0f);
    ape::Vec3 target{};
    spline->EvaluatePosition(ahead, target, false);
    ape::Vec3 move{target.x - owner->transform.translation.x, 0.0f, target.z - owner->transform.translation.z, 0.0f};
    const float inv = 1.0f / std::sqrt(move.x * move.x + move.z * move.z);
    input.move = {move.x * inv, 0.0f, move.z * inv, 0.0f};
    input.magnitude = follow->magnitude;
    return true;
}

// @func 0x0027DEA8 ControlScriptedA::State1
bool ControlScriptedA::State1(const Message& message)
{
    if (message.type != gameplay::StateMachine::kMsg_Update)
        return true;
    auto* move = reinterpret_cast<MoveToState*>(machine.StateData(0));
    auto* character = static_cast<entity::Character*>(owner);
    const ape::Vec3& from = owner->transform.translation;
    const ape::Vec3& to = move->target->GetLocal().translation;

    // Steer along the ground towards the target.
    const float dx = to.x - from.x, dz = to.z - from.z;
    const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
    input.move = {dx * inv, 0.0f, dz * inv, 0.0f};
    input.magnitude = move->magnitude;
    // Action 3 (bits 6/7) is held while running; it went down when it was
    // not held before.
    const bool wentDown = move->run && !(input.actions[0] & 0x40u);
    input.actions[0] = (input.actions[0] & ~0xC0u) | (move->run ? 0x40u : 0u) | (wentDown ? 0x80u : 0u);

    const ape::Vec3 velocity = owner->GetVelocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const float dy = to.y - from.y;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const bool arrived = distance <= 0.25f || distance <= speed * message.dt ||
                         (distance > move->lastDistance && move->lastDistance > 0.0f && distance < 1.0f);
    if (!arrived) {
        move->lastDistance = distance;
        return true;
    }

    input.magnitude = 0.0f;
    input.actions[0] &= ~0xC0u;
    move->lastDistance = 0.0f;
    if (move->restoreOwner) {
        if (entity::EntityComponent* component = character->GetComponent194())
            component->SetOption(true);
        if (entity::EntityComponent* physics = character->GetComponent00()) {
            physics->ResetState();
            physics->SetOption(true);
            static_cast<PhysicsComponent*>(physics)->SetBodyEnabled(true);
        }
        if (move->toAI)
            character->UseAIController();
        else
            character->field_17C = character->controller;
        owner->flags &= ~entity::kEnt_8000;
    }
    machine.SetState(0, 0);
    return false;
}

// @func 0x0027DB68 ControlScriptedA::State2
bool ControlScriptedA::State2(const Message& message) { return FollowSpline(message); }

namespace {
// Views of the owner's (a character's) layer 0 state data. NOTE: only the
// fields read here are known; the character state machine fills them.
constexpr size_t kOwnerJumpFlagsOffset = 0x30;   // jump state: flag word
struct OwnerSplineRide {                         // spline state (3)
    uint8_t unknown[0x30];
    ape::world::ApeSplineInstance* spline;       // +0x30
    float param;                                 // +0x38 owner's parameter on it
};

void OrOwnerJumpFlags(entity::Entity* owner, uint32_t bits)
{
    if (uint8_t* data = owner->StateData(0)) {
        uint32_t word;
        std::memcpy(&word, data + kOwnerJumpFlagsOffset, sizeof(word));
        word |= bits;
        std::memcpy(data + kOwnerJumpFlagsOffset, &word, sizeof(word));
    }
}
} // namespace

// Shared by the jump states of the A and B controllers: launches `owner`
// on a ballistic arc onto `to` (horizontal speed ControlExt.JumpVel), plays
// the jump clip and puts the owner in its jump state.
void ControlScriptedComponent::LaunchOwnerTo(const ape::Vec3& to, uint32_t extraJumpFlags)
{
    auto* physics = static_cast<PhysicsComponent*>(owner->GetComponent00());
    const ape::Vec3 from = physics->field_60.translation;
    const float scale = g_physicsGravityScalar * physics->gravityFactor;
    const ape::Vec3 gravity{physics->gravity.x * scale, physics->gravity.y * scale, physics->gravity.z * scale, 0.0f};
    const ape::Vec3& here = owner->transform.translation;
    const float dx = to.x - here.x, dz = to.z - here.z;
    const float time = std::sqrt(dx * dx + dz * dz) / g_controlExtJumpVel;
    ape::Vec3 velocity{};
    LaunchVelocity(time, velocity, from, to, gravity);
    physics->field_2A0 = velocity;
    physics->flags |= 0x00800000u;   // NOTE: meaning of the bit unknown
    physics->SetMovementMode(2);
    // Read through block A (+0x40) on the console: +0xA8 into it.
    // NOTE: bit 30 of the input flags marks a pending launch (inferred).
    physics->input.flags |= 0x40000000u;
    if (auto* anim = static_cast<AnimComponent*>(owner->GetCharacterComponent()))
        anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, 0x0022EC2Eu, 0, false, -1);
    owner->SetState(0, 1);
    owner->SetState(1, 1);
    OrOwnerJumpFlags(owner, 0x40000000u | extraJumpFlags);
}

// Clears the body's velocities and leaves the scripted state.
bool ControlScriptedComponent::FinishJump()
{
    auto* physics = static_cast<PhysicsComponent*>(owner->GetComponent00());
    physics->velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    physics->field_260 = physics->velocity;
    physics->field_250 = physics->field_260;
    machine.SetState(0, 0);
    return false;
}

// @func 0x0027D6E8 ControlScriptedA::State3
bool ControlScriptedA::State3(const Message& message)
{
    auto* jump = reinterpret_cast<JumpToState*>(machine.StateData(0));
    if (message.type != gameplay::StateMachine::kMsg_Update || !jump->target)
        return true;
    if (machine.FramesInState(1) == 0)
        LaunchOwnerTo(jump->target->GetLocal().translation, jump->jumpFlag ? 0x00100000u : 0u);
    // Done once the owner is back on its feet (or caught a spline, state 3).
    const bool landed = (owner->GetState(0) == 0 && owner->GetState(1) != 1) || owner->GetState(0) == 3;
    return landed ? FinishJump() : true;
}

// @func 0x0027EE70 ControlScriptedB::State3
bool ControlScriptedB::State3(const Message& message)
{
    auto* jump = reinterpret_cast<ControlScriptedA::JumpToState*>(machine.StateData(0));
    if (message.type != gameplay::StateMachine::kMsg_Update || !jump->target)
        return true;
    if (machine.FramesInState(1) == 0)
        LaunchOwnerTo(jump->target->GetLocal().translation, 0);
    const bool landed = owner->GetState(0) == 0 && owner->GetState(1) != 1;
    return landed ? FinishJump() : true;
}

// @func 0x0027D340 ControlScriptedA::State4
bool ControlScriptedA::State4(const Message& message)
{
    if (message.type != gameplay::StateMachine::kMsg_Update)
        return true;
    auto* climb = reinterpret_cast<JumpToState*>(machine.StateData(0));
    if (owner->GetState(0) != 3) {
        machine.SetState(0, 0);
        return false;
    }
    const auto* ride = reinterpret_cast<const OwnerSplineRide*>(owner->StateData(0));
    ape::world::ApeSplineInstance* spline = ride->spline;
    if (machine.FramesInState(1) == 0) {
        if (climb->target) {
            climb->goalParam = spline->FindClosestParam(climb->target->GetLocal().translation, nullptr, nullptr);
            // Rope / pole splines: keep half the owner's height off the ends.
            const uint8_t kind = spline->GetKind();
            if (kind >= 4 && kind <= 5) {
                const auto* physics = static_cast<const PhysicsComponent*>(owner->GetComponent00());
                float length = 1.0f;
                if (const ape::world::ApeSplineDef* def = spline->GetSplineDef())
                    length = def->m_spline.GetLength();
                const float margin = std::min(physics->CollisionSize().y / length, 0.5f);
                climb->goalParam = std::clamp(climb->goalParam, margin, 1.0f - margin);
            }
        }
        climb->startParam = ride->param;
    }
    const float start = climb->startParam, goal = climb->goalParam, now = ride->param;
    const bool passed = (goal >= start && now >= goal) || (goal <= start && now <= goal);
    if (passed) {
        machine.SetState(0, 0);
        return false;
    }
    // Stick up or down along the spline's slope towards the goal.
    const float step = goal > start ? 0.05f : -0.05f;
    ape::Vec3 a{}, b{};
    spline->EvaluatePosition(now, a, false);
    spline->EvaluatePosition(now + step, b, false);
    const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
    input.stick.z = -dy / std::sqrt(dx * dx + dy * dy + dz * dz);
    input.magnitude = 1.0f;
    return true;
}

// @func 0x0027F630 ControlScriptedB::State1
bool ControlScriptedB::State1(const Message& message)
{
    if (message.type != gameplay::StateMachine::kMsg_Update)
        return true;
    auto* move = reinterpret_cast<ControlScriptedA::MoveToState*>(machine.StateData(0));
    const ape::Vec3& from = owner->transform.translation;
    const ape::Vec3& to = move->target->GetLocal().translation;
    const ape::Vec3& forward = owner->transform.zAxis;

    const float dx = to.x - from.x, dz = to.z - from.z;
    const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
    const float dirX = dx * inv, dirZ = dz * inv;
    const float cosine = forward.x * dirX + forward.z * dirZ;
    float steer = 0.0f;
    if (cosine < 0.9999f) {
        const float side = dirZ * forward.x - dirX * forward.z;
        // Proportional while nearly facing the point.
        float limit = 1.0f;
        const float t = std::clamp((1.0f - cosine) * 0.5f, 0.0f, 1.0f);
        if (t <= 0.05f)
            limit = t * 0.6f / 0.05f + 0.4f;
        // The turn the wheelbase allows this frame at the current speed.
        auto* vehicle = owner->HasTypeBit(75) ? static_cast<objects::WheeledVehicle*>(owner) : nullptr;
        const auto* def = static_cast<const objects::WheeledVehicleDef*>(vehicle->def);
        const ape::Vec3 velocity = vehicle->GetVelocity();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
        const float angle = std::acos(std::clamp(cosine, -1.0f, 1.0f));
        const float wanted = std::asin(std::clamp(def->chassis.field_A0 * angle / (speed * message.dt), -1.0f, 1.0f));
        // Steering range shrinks above the full-steering speed.
        float maxAngle = def->settings.maxSteeringAngle;
        const float ratio = def->settings.maxSpeedFullSteeringAngle / speed;
        if (ratio < 1.0f)
            maxAngle *= ratio * ratio;
        const float base = def->settings.controls.values[2];
        const float allowed = base + (1.0f - base) * wanted / maxAngle;
        limit = std::clamp(limit, -allowed, allowed);
        steer = side < 0.0f ? -limit : limit;
    }
    input.stick.x = steer;
    // Throttle (action 1, bits 2/3) held; it went down when it was not held.
    const uint32_t throttle = (input.actions[0] & 0x4u) ? 1u : 3u;
    input.actions[0] = (input.actions[0] & ~0xCu) | (throttle << 2);

    const ape::Vec3 velocity = owner->GetVelocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const float dy = to.y - from.y;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const bool arrived = distance <= 0.25f || distance <= speed * message.dt ||
                         (distance > move->lastDistance && move->lastDistance > 0.0f && distance < 1.0f);
    if (!arrived) {
        move->lastDistance = distance;
        return true;
    }
    input.magnitude = 0.0f;
    input.actions[0] &= ~0xCu;
    move->lastDistance = 0.0f;
    if (move->restoreOwner) {
        static_cast<objects::WheeledVehicle*>(owner)->GiveControlToPlayer();
        owner->flags &= ~entity::kEnt_8000;
    }
    machine.SetState(0, 0);
    return false;
}

// @func 0x0027F2C0 ControlScriptedB::State2
bool ControlScriptedB::State2(const Message& message) { return FollowSpline(message); }

// @func 0x0027E968 ControlScriptedB::~ControlScriptedB
// @func 0x0027EA94 ControlScriptedB::~ControlScriptedB (deleting)
// @func 0x0027ED34 ControlScriptedB::~ControlScriptedB (state machine thunk)
// @func 0x0027EBDC ControlScriptedB::~ControlScriptedB (state machine thunk, deleting)
ControlScriptedB::~ControlScriptedB() = default;

// @func 0x0027FAF0 ControlScriptedB::OnStateMessage
// @func 0x0027FC30 ControlScriptedB::OnStateMessage (state machine thunk)
bool ControlScriptedB::OnStateMessage(const Message& message)
{
    bool ownerDead = false;
    const int state = MessageState(message, &ownerDead);
    if (ownerDead)
        return true;
    switch (state) {
    case 1: return State1(message);
    case 2: return State2(message);
    case 3: return State3(message);
    default: return true;
    }
}

// @func 0x00280118 ControlScriptedC::~ControlScriptedC
// @func 0x00280244 ControlScriptedC::~ControlScriptedC (deleting)
// @func 0x002804E4 ControlScriptedC::~ControlScriptedC (state machine thunk)
// @func 0x0028038C ControlScriptedC::~ControlScriptedC (state machine thunk, deleting)
ControlScriptedC::~ControlScriptedC() = default;

// @func 0x0027C8C8 ControlPlayerComponent::EnableAllActions
void ControlPlayerComponent::EnableAllActions(bool enable)
{
    disabledActions = enable ? 0u : 0xFFFFFFFFu;
}

// @func 0x0027C914 ControlPlayerComponent::EnableAction
void ControlPlayerComponent::EnableAction(uint32_t action, bool enable)
{
    for (int i = 0; i < kPlayerActionCount; ++i) {
        if (kPlayerActions[i].action == action) {
            const uint32_t bit = 1u << i;
            disabledActions &= ~bit;
            if (!enable)
                disabledActions |= bit;
            return;
        }
    }
}

// @func 0x0027C348 StickQuadrant
uint32_t StickQuadrant(const ape::Vec3& direction, float magnitude, float threshold, const ape::Matrix34& frame,
                       bool& moving)
{
    moving = magnitude >= threshold;
    if (!moving)
        return 0;
    const float side = direction.x * frame.xAxis.x + direction.y * frame.xAxis.y + direction.z * frame.xAxis.z;
    const float ahead = direction.x * frame.zAxis.x + direction.y * frame.zAxis.y + direction.z * frame.zAxis.z;
    if (std::fabs(side) > std::fabs(ahead))
        return side < 0.0f ? 3u : 1u;
    return ahead < 0.0f ? 2u : 0u;
}

} // namespace components
} // namespace sly

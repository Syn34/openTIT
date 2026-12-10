// openTIT - Character state table (0x00F64780) and the state handlers of
// the movement states that are ported (0x00131798-0x00165198).
#include "sly/entity/Character.h"
#include "ape/core/ApeString.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/BallRoll.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/game/GameEvent.h"
#include "sly/components/CombatDefs.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/WallClimb.h"
#include "sly/components/Components.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/entity/GameEntityHooks.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/math/ApeMath.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraModes.h"
#include "sly/game/GamePlayer.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/TargetingComponent.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/SlyGame.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly {
namespace entity {

namespace {

using components::CombatAttack;
using components::CombatComponent;
using components::CombatReaction;

// CombatComponent::field_28 bits.
constexpr uint32_t kCombat_Attacking = 0x80000000u;
constexpr uint32_t kCombat_Reacting = 0x40000000u;     // NOTE: name assumed
constexpr uint32_t kCombat_ClearMask = 0x01FE0000u;    // cleared with the attack
constexpr uint32_t kCombat_KeepFacing = 0x00008000u;   // NOTE: name assumed
constexpr uint32_t kCombat_KeepState = 0x00004000u;    // NOTE: name assumed
constexpr uint32_t kCombat_VelSwitch = 0x00002000u;
// Combat state word: request mode (bits 29-31) and kind (bits 26-28).
constexpr uint32_t kCombatRequest_Mask = 0xFC000000u;
constexpr uint32_t kCombatRequest_Attack = 0x24000000u;   // mode 1, kind 1

// PhysicsComponent::Input::flags bits set from the attack.
constexpr uint32_t kPhysInput_AttackVel = 0x80000000u;
constexpr uint32_t kPhysInput_AttackFlag = 0x20000000u;

constexpr uint64_t kClass_StateBusy = 0x80;   // see HandleState16
constexpr int kAbility_Attack = 15;            // NOTE: index named after its use here

constexpr uint32_t kComp_WallClimb = 0x2C;
constexpr uint32_t kReaction_Poison = 0x8CFF6308u;
constexpr uint32_t kReaction_Ice = 0x00011A6Bu;

// Data of layer 0 while attacking.
struct AttackStateData {
    ape::Vec3 direction;   // +0x00 facing on the ground plane
    uint8_t pad10[0x18];
    uint32_t field_28;     // +0x28
    uint8_t pad2C[4];
    uint32_t flags;        // +0x30
};
constexpr uint32_t kAttackState_Flags = 0x02800000u;   // NOTE: meaning unknown

CombatComponent* CombatOf(const Character* c)
{
    return static_cast<CombatComponent*>(EntityComponent03(c));
}

void ClearCombatRequest(CombatComponent* combat)
{
    combat->state &= ~kCombatRequest_Mask;
    combat->queuedAttack = nullptr;
}

using StateHandler = bool (Character::*)(const Character::StateMessage&);

// One handler per state id (the table at 0x00F64780). Null: not ported yet.
const StateHandler kStateHandlers[59] = {
    nullptr, nullptr, nullptr, nullptr, &Character::HandleState4, &Character::HandleState5, &Character::HandleState6, &Character::HandleState7,   //  0- 7
    nullptr, &Character::HandleState9, &Character::HandleState10, nullptr, nullptr, nullptr, nullptr, nullptr,   //  8-15
    &Character::HandleState16, &Character::HandleState17, nullptr, nullptr,   // 16-19
    nullptr, &Character::HandleState21, nullptr, nullptr, &Character::HandleState24, &Character::HandleState25, nullptr, nullptr,   // 20-27
    &Character::HandleState28, nullptr, nullptr, &Character::HandleState31,   // 28-31
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,            // 32-38
    &Character::HandleState39, nullptr, nullptr, nullptr, nullptr, nullptr,   // 39-44
    &Character::HandleState45, &Character::HandleState46, nullptr, nullptr, &Character::HandleState49, nullptr,   // 45-50
    nullptr, nullptr, nullptr, &Character::HandleState54,                     // 51-54
    &Character::HandleState55, &Character::HandleState56, &Character::HandleState57, &Character::HandleState58,                     // 55-58
};

components::AnimComponent* AnimOf(Character* c)
{
    return static_cast<components::AnimComponent*>(c->GetCharacterComponent());
}

// Plays a clip once from the start on the base layer.
void PlayStateClip(Character* c, uint32_t clip, bool loop)
{
    AnimOf(c)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, loop, 0);
}

constexpr int kAbility_53 = 53;   // NOTE: picks the item use variant

// The item component (type 0x12) of a carried entity: `count` items used
// so far out of `capacity`.
struct ItemComponentView {
    uint8_t pad[0x10];
    uint8_t field_10;    // +0x10 NOTE: set while the item blocks other uses
    uint8_t pad11[0x13];
    uint16_t capacity;   // +0x24
    uint8_t pad26[0x0A];
    uint32_t used;       // +0x30
};

// The carried entity's item component is an inventory: use its next item
// (0x00268300 InventoryComponent::UseItem, components area).
bool ItemComponentUse(EntityComponent* items, Character* user, bool variant)
{
    return static_cast<components::InventoryComponent*>(items)->UseItem(user, variant);
}

} // namespace

// @func 0x00139868 Character::HandleState4
bool Character::HandleState4(const StateMessage& msg)
{
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    static constexpr uint32_t kClips[5] = {0x002237D4u, 0x4457E8ECu, 0x6C59DEC2u, 0xD0AC7145u, 0x2873006Eu};
    const int sub = GetState(1);
    if (sub < 0 || sub > 4 || FramesInState(1) != 0)
        return true;
    PlayStateClip(this, kClips[sub], true);
    return true;
}

// @func 0x00145F00 Character::HandleState21
bool Character::HandleState21(const StateMessage& msg)
{
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    // Bit 31 of the layer 1 state word: the item went off.
    uint8_t* layer1 = EntityStateData(this, 1);
    uint32_t word = 0;
    std::memcpy(&word, layer1, sizeof(word));

    const int step = GetState(2);
    if (step == 0) {
        if (FramesInState(2) == 0) {
            static constexpr uint32_t kWindUp[2] = {0x04B356E6u, 0x4D86C6D5u};
            PlayStateClip(this, kWindUp[AbilityUsable(kAbility_53) ? 1 : 0], false);
        }
        if (AnimOf(this)->IsDone(0, false) || TimeInState(2) >= 0.5f) {
            SetState(2, 1);
            return false;
        }
        return true;
    }
    if (step != 1)
        return true;
    if (FramesInState(2) == 0 && carried) {
        EntityComponent* items = EntityComponent12(carried);
        const auto* view = reinterpret_cast<const ItemComponentView*>(items);
        if (items && view->used < view->capacity) {
            const bool fired = ItemComponentUse(items, this, AbilityUsable(kAbility_53));
            word = (word & 0x7FFFFFFFu) | (fired ? 0x80000000u : 0u);
            std::memcpy(layer1, &word, sizeof(word));
        }
    }
    if (!AnimOf(this)->IsDone(0, false))
        return true;
    if (word & 0x80000000u)
        SetState(2, 2);
    else
        SetState(1, 0);
    return false;
}

bool Character::DispatchStateMessage(const StateMessage& msg)
{
    // Entering a layer 0 state goes to the new state's handler.
    const bool enter = msg.type == gameplay::StateMachine::kMsg_Enter;
    const int state = (enter && msg.layer == 0) ? msg.newState : GetState(0);
    if (state < 0 || state >= int(sizeof(kStateHandlers) / sizeof(kStateHandlers[0])))
        return true;
    const StateHandler handler = kStateHandlers[state];
    return handler ? (this->*handler)(msg) : true;
}

// @func 0x0014CB70 Character::HandleState28
bool Character::HandleState28(const StateMessage& msg)
{
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    auto* data = reinterpret_cast<AttackStateData*>(EntityStateData(this, 0));
    CombatComponent* combat = CombatOf(this);
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    data->flags |= kAttackState_Flags;

    if (!combat || !(combat->field_28 & kCombat_Attacking)) {
        SetState(1, 0);
        return false;
    }

    const auto* attack = static_cast<const CombatAttack*>(combat->field_88[0]);
    ClearCombatRequest(combat);
    if (attack->flags & CombatAttack::kFlag_8996CB2C)
        physics->input.flags |= kPhysInput_AttackFlag;
    if (combat->field_28 & kCombat_VelSwitch)
        physics->input.flags |= kPhysInput_AttackVel;

    if (Entity* target = reference1AC ? reference1AC : reference1A4) {
        // Face the target on the ground plane.
        const float dx = target->Position().x - Position().x;
        const float dz = target->Position().z - Position().z;
        const float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
        data->direction.x = dx * inv;
        data->direction.y = 0.0f;
        data->direction.z = dz * inv;
    } else if (!(combat->field_28 & kCombat_KeepFacing) &&
               !(attack && (attack->flags & CombatAttack::kFlag_E481268B))) {
        const ape::Vec3& forward = transform.zAxis;
        data->direction.x = forward.x;
        data->direction.y = forward.y;
        data->direction.z = forward.z;
    }
    if (!(combat->field_28 & kCombat_KeepState))
        data->field_28 = 0;
    skinMode = kSkin_Variant2;
    classBits |= kClass_StateBusy;
    return true;
}

// @func 0x00164210 Character::HandleState54
bool Character::HandleState54(const StateMessage& msg)
{
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    CombatComponent* combat = CombatOf(this);
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    if (!climb->RefreshClimbFrame(msg.dt)) {
        EnterAirState();
        return false;
    }
    if (!combat || !AbilityUsable(kAbility_Attack)) {
        SetState(1, 1);
        return false;
    }
    climb->grabTimer = -1.0f;
    if (FramesInState(1) == 0) {
        const char* name = ape::TempFormat("%s_Attack_WallClimb", def->name);
        CombatAttack* queued = *components::CombatAttacks().Find(ape::HashNameNoCase(name));
        if (queued) {
            combat->state = (combat->state & ~kCombatRequest_Mask) | kCombatRequest_Attack;
            combat->queuedAttack = queued;
        }
        return true;
    }
    ClearCombatRequest(combat);
    if (combat->field_28 & kCombat_Attacking)
        return true;
    SetState(1, 1);
    return false;
}

// @func 0x001644C8 Character::HandleState55
bool Character::HandleState55(const StateMessage& msg)
{
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    CombatComponent* combat = CombatOf(this);
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    const uint8_t* layer1 = EntityStateData(this, 1);
    if (!climb->RefreshClimbFrame(msg.dt)) {
        EnterAirState();
        return false;
    }
    if (!combat) {
        SetState(1, 1);
        return false;
    }
    if (FramesInState(1) == 0) {
        // Cancel whatever attack was going on.
        combat->field_88[0] = nullptr;
        combat->field_28 &= ~(kCombat_Attacking | kCombat_ClearMask);
    } else if (!(combat->field_28 & kCombat_Reacting)) {
        SetState(1, 1);
        return false;
    }

    const auto* reaction = static_cast<const CombatReaction*>(combat->field_88[1]);
    uint32_t layerWord = 0;
    if (layer1)
        std::memcpy(&layerWord, layer1, sizeof(layerWord));
    // NOTE: bit 31 of the layer 1 state word marks a damaging hit (assumed).
    if (reaction && (classBits & 1) && (layerWord & 0x80000000u) &&
        TimeInState(1) < objects::g_characterOutlineDamageTime.Get()) {
        ape::xml::Color8 tint = objects::g_characterOutlineColorDamage.Get();
        if (reaction->type == kReaction_Poison)
            tint = objects::g_characterOutlineColorPoison.Get();
        else if (reaction->type == kReaction_Ice)
            tint = objects::g_characterOutlineColorIce.Get();
        const uint8_t color[4] = {tint.r, tint.g, tint.b, tint.a};
        SetTint(objects::g_characterOutlineWidthDamage.Get(), color, true);
    }
    return true;
}

// @func 0x00164D80 Character::HandleState57
bool Character::HandleState57(const StateMessage& msg)
{
    return RunWallReleaseState(msg, 0x2B663C3Du, false);
}

// @func 0x00165198 Character::HandleState58
bool Character::HandleState58(const StateMessage& msg)
{
    return RunWallReleaseState(msg, 0x26D59B26u, true);
}

bool Character::RunWallReleaseState(const StateMessage& msg, uint32_t clip, bool detachCamera)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));

    if (msg.type == gameplay::StateMachine::kMsg_Enter) {
        if (msg.layer == 1) {
            climb->climbFrame = transform;
            physics->field_60 = climb->climbFrame;
        }
        return true;
    }
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    if (FramesInState(1) == 0) {
        PlayStateClip(this, clip, false);
        const float interp = objects::g_characterWallClimbCamLookAtYAttachInterp.Get();
        cameraSettings.lookAtYDownInterp = interp;
        cameraSettings.lookAtYUpInterp = interp;
        if (detachCamera && g_game->camera)
            g_game->camera->RestartBlend(objects::g_characterWallClimbCamDetachEase.Get());
    } else if (AnimOf(this)->IsDone(0, false)) {
        EnterAirState();
        return false;
    }
    physics->field_60 = climb->climbFrame;
    ape::Matrix34 motion = ape::world::kWorldIdentity;
    AnimOf(this)->LayerRootMotion(msg.dt, motion, 0);
    ape::Matrix34PreMultiply(physics->field_60, motion);
    climb->climbFrame = physics->field_60;
    return true;
}

namespace {

// HashNameNoCase("pEntity"): the user tag world objects carry for their entity.
constexpr uint32_t kObjectTag_Entity = 0x02235C33u;

// Data of layer 0 while riding a vehicle: the seat object is at +0x30.
struct RideStateData {
    uint8_t pad[0x30];
    ape::world::ApeObj* seat;   // +0x30 object the rider is attached to (part of the vehicle)
};

// Data of layer 1 while riding: the vehicle's rider clips.
struct RideClips {
    uint32_t land;   // "Vehicle_<vehicle>_Land"
    uint32_t idle;   // "Vehicle_<vehicle>_Idle"
    uint32_t jump;   // "Vehicle_<vehicle>_Jump" (played by other states)
};

} // namespace

// @func 0x0015DF18 Character::HandleState45
bool Character::HandleState45(const StateMessage& msg)
{
    components::AnimComponent* anim = AnimOf(this);
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    auto* ride = reinterpret_cast<RideStateData*>(StateData(0));
    auto* clips = reinterpret_cast<RideClips*>(StateData(1));

    const int step = GetState(2);
    if (step == 0) {
        // Landing in the seat: look the vehicle's clips up once.
        if (FramesInState(2) == 0) {
            ape::world::ApeObj* root = ride->seat->GetRoot();
            if (auto* vehicle = static_cast<Entity*>(root->GetUserData(kObjectTag_Entity))) {
                const char* name = vehicle->def->name;
                clips->land = ape::HashNameNoCase(ape::TempFormat("Vehicle_%s_Land", name));
                clips->idle = ape::HashNameNoCase(ape::TempFormat("Vehicle_%s_Idle", name));
                clips->jump = ape::HashNameNoCase(ape::TempFormat("Vehicle_%s_Jump", name));
                PlayStateClip(this, clips->land, false);
            }
        }
        if (anim->IsDone(0, false)) {
            SetState(2, 1);
            return false;
        }
    } else if (step == 1) {
        // Seated: the rider may aim and shoot; the idle loops.
        if (shooting) {
            shooting->canAim = true;
            shooting->hideReticle = true;
            shooting->canAttack = true;
        }
        if (FramesInState(2) == 0 || anim->IsDone(0, false))
            PlayStateClip(this, clips->idle, true);
    }

    // The body keeps the seat's orientation.
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const ape::Matrix34& seat = ride->seat->GetWorld();
    physics->field_60.xAxis = seat.xAxis;
    physics->field_60.yAxis = seat.yAxis;
    physics->field_60.zAxis = seat.zAxis;
    return true;
}

namespace {

// Layer 0 state word (+0x30) bits read while falling. NOTE: names from use.
constexpr uint32_t kMove_NoJump = 0x00400000u;      // no air jump / glide now
constexpr uint32_t kMove_NoAirJump = 0x00800000u;
constexpr uint32_t kMove_CanGlide = 0x00004000u;
constexpr uint32_t kMove_ShortFall = 0x20000000u;   // the fall never turns into a long fall
constexpr uint32_t kMove_LongFall = 0x00008000u;    // set once the long fall plays

struct FallStateData {
    uint8_t pad[0x28];
    float speedMaxXZ;     // +0x28 air control limits of this frame
    float accMaxXZ;       // +0x2C
    uint32_t moveFlags;   // +0x30
    uint8_t pad34[0x20];
    uint32_t moveFlags2;  // +0x54
};

constexpr int kAbility_AirJump = 3;
constexpr int kAbility_Glide = 8;
constexpr uint32_t kAction_Jump = 0;
constexpr uint32_t kAction_Glide = 16;
constexpr uint32_t kChar_Salim = 0x04B05162u;   // shows the second glide prompt
constexpr uint32_t kClip_Fall = 0x0020CF7Bu;
constexpr uint32_t kClip_FallLong = 0x264B1CC0u;

} // namespace

namespace {

// Layer 1 data of the roar state.
struct RoarStateData {
    float meter;     // +0x00 the player's power when the roar started
    uint32_t paid;   // +0x04 the power usage was taken
};
constexpr uint64_t kClass_HasRoarCamera = 0x01;   // NOTE: class bit 0, tested before the camera is restored
constexpr int kAbility_Roar = 15;
constexpr uint32_t kCombatPhase_Active = 3;
constexpr uint32_t kRoarStopClip = 0xB36A8124u;
// CameraSettings::overrideMask bits: interp, fovInterp, fov, gimbalRadius.
constexpr uint32_t kRoarCameraFields = 0x27;

} // namespace

// @func 0x00149668 Character::HandleState24
bool Character::HandleState24(const StateMessage& msg)
{
    GamePlayer& player = g_game->players[PlayerSlot()];
    CombatComponent* combat = CombatOf(this);
    auto* data = reinterpret_cast<RoarStateData*>(StateData(1));

    if (msg.type == gameplay::StateMachine::kMsg_Enter) {
        if (msg.layer <= 1) {
            data->paid = 0;
            data->meter = player.meter;
        }
        return true;
    }
    if (msg.type == gameplay::StateMachine::kMsg_Exit) {
        // Give the default camera its settings back.
        GameCamera* camera = g_game->camera;
        if (msg.layer <= 1 && (classBits & kClass_HasRoarCamera) && camera && camera->HasMode(cameraMode)) {
            cameraMode->RemoveOverride(&cameraSettings);
            cameraMode = nullptr;
        }
        return true;
    }
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    classBits |= kClass_StateBusy;
    if (!combat || !abilities.IsUsable(kAbility_Roar)) {
        SetState(1, 0);
        return false;
    }

    if (FramesInState(1) == 0) {
        CombatAttack* roar = *components::CombatAttacks().Find(ape::HashNameNoCase(ape::TempFormat("%s_Attack_Roar", def->name)));
        if (!roar) {
            SetState(1, 0);
            return false;
        }
        // Cut short whatever attack is still running.
        if (combat->field_28 & kCombat_Attacking) {
            combat->field_28 &= ~(kCombat_Attacking | kCombat_ClearMask);
            combat->field_88[0] = nullptr;
            AnimOf(this)->StopLayer(kRoarStopClip);
        }
        combat->state = (combat->state & ~kCombatRequest_Mask) | kCombatRequest_Attack;
        combat->queuedAttack = roar;

        // Widen the default camera while roaring.
        GameCamera* camera = g_game->camera;
        camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
        if (top && top->GetType() == camera::kCamMode_Default) {
            cameraMode = static_cast<camera::DefaultCameraMode*>(top);
            cameraSettings.fov = objects::g_characterRoarFOV.Get();
            cameraSettings.fovInterp = objects::g_characterRoarInterp.Get();
            cameraSettings.interp = objects::g_characterRoarInterp.Get();
            cameraSettings.gimbalRadius = objects::g_characterRoarGimbalRadius.Get();
            cameraSettings.overrideMask = kRoarCameraFields;
            cameraMode->PushOverride(&cameraSettings, false);
        }
        return true;
    }

    // Pay for the roar once its attack is active, then keep the meter from
    // recharging for the rest of the state.
    if (!data->paid && combat->Phase() == kCombatPhase_Active) {
        data->paid = 1;
        data->meter = std::max(data->meter - objects::g_characterRoarPowerUsage.Get(), 0.0f);
    }
    player.HoldMeter(data->meter);
    ClearCombatRequest(combat);
    if (combat->field_28 & kCombat_Attacking)
        return true;
    SetState(1, 0);
    return false;
}

// @func 0x00149B08 Character::HandleState25
bool Character::HandleState25(const StateMessage& msg)
{
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    auto* fall = reinterpret_cast<FallStateData*>(StateData(0));
    uint32_t layer1Word = 0;
    std::memcpy(&layer1Word, StateData(1), sizeof(layer1Word));
    const auto* charDef = static_cast<const CharacterDef*>(def);

    if (FramesInState(1) == 0)
        PlayCharacterScript(0, true);

    // Jump again in the air, early enough in the fall.
    if (AbilityUsable(kAbility_AirJump) && !(fall->moveFlags & kMove_NoJump) && !(fall->moveFlags & kMove_NoAirJump) &&
        !(layer1Word & 0x80000000u) && TimeInState(1) < charDef->move.airJumpTimeMax) {
        if (input->WentDown(kAction_Jump)) {
            SetState(0, 0);
            SetState(1, 1);
            return false;
        }
        SetAbilityBits3(kAbility_AirJump, 1);
    }
    // Glide while the button is held.
    if (AbilityUsable(kAbility_Glide) && !(fall->moveFlags & kMove_NoJump)) {
        if (input->IsHeld(kAction_Glide) && (fall->moveFlags & kMove_CanGlide)) {
            SetState(1, 5);
            return false;
        }
        SetAbilityBits3(kAbility_Glide, charDef->characterName == kChar_Salim ? 2 : 1);
    }

    const int step = GetState(2);
    if (step == 0) {
        if (FramesInState(2) == 0)
            PlayStateClip(this, kClip_Fall, true);
        if (fall->moveFlags & kMove_ShortFall)
            return true;
        // A long or fast fall switches to the long fall clip.
        bool longFall = TimeInState(1) >= objects::g_characterMoveAirFallLongTimeMin.Get();
        if (!longFall)
            longFall = -GetVelocity().y >= objects::g_characterMoveAirFallLongVelMin.Get();
        if (!longFall)
            return true;
        SetState(2, 1);
        return false;
    }
    if (step == 1) {
        if (FramesInState(2) == 0)
            PlayStateClip(this, kClip_FallLong, true);
        fall->moveFlags |= kMove_LongFall;
    }
    return true;
}

namespace {

// Layer 1 data of the landing.
struct LandStateData {
    camera::DefaultCameraMode* camera;   // +0x00 camera whose fov the hard landing changed
    float savedFov;                      // +0x04
    uint32_t flags;                      // +0x08 kLand_*
};
constexpr uint32_t kLand_Plain = 0x80000000u;          // the plain landing clip plays (or none did)

constexpr uint32_t kMove2_LandMove = 0x10000000u;      // NOTE: names from use
constexpr uint32_t kMove2_LandHard = 0x04000000u;
constexpr uint32_t kMove2_JumpQueued = 0x20000000u;
constexpr int kAbility_Walk = 1;
constexpr int kAbility_Run = 2;
constexpr int kAbility_Jump = 3;
constexpr int kAbility_Roll = 4;
constexpr int kAbility_EdgePeer = 39;
constexpr uint32_t kComp_IK = 0x11;
constexpr uint32_t kAction_AttackA = 4;
constexpr uint32_t kAction_AttackB = 5;
constexpr uint32_t kAction_Roll = 3;
constexpr uint64_t kClass_Player = 0x1;                // NOTE: class bit 0, set for players
constexpr int kState0_LandHard = 6;
constexpr uint32_t kClip_LandRoll = 0x32D47AEEu;
constexpr uint32_t kClip_LandRun = 0xCE530A17u;
constexpr uint32_t kClip_LandWalk = 0xFC10339Du;
constexpr uint32_t kClip_Land = 0x002389EBu;
constexpr uint32_t kClip_LandHard = 0xFC0962BFu;

} // namespace

// @func 0x0013BF08 Character::HandleState10
bool Character::HandleState10(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& moveTuning = static_cast<const CharacterDef*>(def)->move;
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    auto* land = reinterpret_cast<LandStateData*>(StateData(1));
    const float stick = input->magnitude;
    components::AnimComponent* anim = AnimOf(this);

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1 && land->camera) {
            land->camera->targetSettings.fov = land->savedFov;
            land->camera = nullptr;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // Whatever the player does next may cut the landing short.
    bool interrupt = false;
    if (AbilityUsable(kAbility_Walk) && stick >= moveTuning.groundJoyMinWalk)
        interrupt = true;
    else if (AbilityUsable(kAbility_Jump) && (move->moveFlags2 & kMove2_LandMove))
        interrupt = true;
    else if (AbilityUsable(kAbility_Attack) && (input->WentDown(kAction_AttackA) || input->WentDown(kAction_AttackB)))
        interrupt = true;
    else if (objects::g_characterMoveGroundEdgePeerEnable.Get() && AbilityUsable(kAbility_EdgePeer)) {
        auto* ik = static_cast<components::IKComponent*>(GetComponent(kComp_IK));
        if (ik && !ik->CanSolve())
            interrupt = true;
    }
    const bool canLeave = interrupt || (move->moveFlags2 & kMove2_LandHard);
    const float* landTimeMin = objects::g_characterMoveGroundLandTimeMin.Get();

    const int step = GetState(2);
    if (step == 0) {
        if (FramesInState(2) == 0) {
            uint32_t clip;
            if (AbilityUsable(kAbility_Roll) &&
                (input->IsHeld(kAction_Roll) || ((classBits & kClass_Player) && stick >= moveTuning.groundJoyMinSprint)))
                clip = kClip_LandRoll;
            else if (AbilityUsable(kAbility_Run) && stick >= moveTuning.groundJoyMinRun)
                clip = kClip_LandRun;
            else if (AbilityUsable(kAbility_Walk) && stick >= moveTuning.groundJoyMinWalk)
                clip = kClip_LandWalk;
            else {
                clip = kClip_Land;
                land->flags |= kLand_Plain;
            }
            const bool played = anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, -1, 0);
            PlayCharacterScript(0, true);
            StartScriptByName(ape::TempFormat("%s_Land", static_cast<const CharacterDef*>(def)->animPrefix), 0, true);
            if (!played)
                land->flags |= kLand_Plain;
        }
        if (AbilityUsable(kAbility_Jump) && input->WentDown(kAction_Jump))
            move->moveFlags2 |= kMove2_JumpQueued;
        const bool done = anim->IsDone(0, false);
        if (!done && !(TimeInState(2) >= landTimeMin[0] && canLeave))
            return true;
        if (move->moveFlags2 & kMove2_LandHard) {
            SetState(0, kState0_LandHard);
            return false;
        }
        const bool plain = (land->flags & kLand_Plain) != 0;
        SetState(1, 0);
        // Cut short in the middle of a moving landing: the next state's
        // word says so.
        if (!anim->IsDone(0, false) && !plain)
            *reinterpret_cast<uint32_t*>(StateData(1)) |= 0x80000000u;
        return false;
    }
    if (step != 1)
        return true;

    if (FramesInState(2) == 0) {
        if (!anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_LandHard, 0, false, -1, 0)) {
            anim->StopLayer(0);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Land, 0, false, -1, 0);
        }
        // Players' default camera widens for the hard landing.
        GameCamera* camera = g_game->camera;
        camera::CameraMode* top = (classBits & kClass_Player) && camera ? camera->TopMode() : nullptr;
        if (top && top->GetType() == camera::kCamMode_Default) {
            land->camera = static_cast<camera::DefaultCameraMode*>(top);
            land->savedFov = land->camera->targetSettings.fov;
            land->camera->targetSettings.fov = objects::g_characterMoveGroundLandHardFOV.Get();
        }
    }
    if (anim->IsDone(0, false) || (TimeInState(2) >= landTimeMin[1] && canLeave)) {
        SetState(1, 0);
        return false;
    }
    return true;
}

namespace {

// Layer 1 data of the sidle attach.
struct SidleAttachData {
    ape::Matrix34 localFrame;                   // +0x00 target frame in the spline's space
    ape::Vec3 startPosition;                    // +0x40
    ape::Quat startRotation;                    // +0x50
    ape::world::ApeSplineInstance* spline;      // +0x60
    ape::world::ApeSplineInstance* facing;      // +0x64 optional spline the character faces
    float t;                                    // +0x68
    uint32_t kind;                              // +0x6C
};
// Layer 0 data of the rail state the attach ends in (see CharacterStates.cpp).
struct RailEntryData {
    uint8_t pad00[0x30];
    ape::world::ApeSplineInstance* spline;      // +0x30
    ape::world::ApeSplineInstance* facing;      // +0x34
    float t;                                    // +0x38
    uint8_t pad3C[0x18];
    uint8_t kind;                               // +0x54
};
constexpr float kPi = 3.14159265f;
constexpr uint32_t kSplineKind_FaceAway = 12;  // NOTE: the body is turned to the spline tangent
constexpr int kState0_RailAttach = 3;
constexpr int kState1_RailAttached = 10;
constexpr uint32_t kClip_SidleStart = 0x532D2DB0u;

} // namespace

// @func 0x00140C18 Character::HandleState17
bool Character::HandleState17(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* data = reinterpret_cast<SidleAttachData*>(StateData(1));
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const int step = GetState(2);
    if (step == 0) {
        // Target frame: the spline object's axes at the spline point...
        const ape::Matrix34& splineWorld = data->spline->GetWorld();
        ape::Matrix34 frame = splineWorld;
        data->spline->EvaluatePosition(data->t, frame.translation, false);
        if (data->kind == kSplineKind_FaceAway) {
            // ... or the tangent, turned to face away from the facing
            // spline (or along the spline object's z axis).
            const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
            data->spline->EvaluateTangent(data->t, frame.xAxis, false);
            ape::Vec3Cross(frame.zAxis, frame.xAxis, up);
            ape::Vec3 away = splineWorld.zAxis;
            if (data->facing) {
                ape::Vec3 point;
                data->facing->EvaluatePosition(data->t, point, false);
                away = {point.x - frame.translation.x, point.y - frame.translation.y,
                        point.z - frame.translation.z, 0.0f};
            }
            if (frame.zAxis.x * away.x + frame.zAxis.y * away.y + frame.zAxis.z * away.z < 0.0f) {
                frame.xAxis = {-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, frame.xAxis.pad};
                frame.zAxis = {-frame.zAxis.x, -frame.zAxis.y, -frame.zAxis.z, frame.zAxis.pad};
            }
            ape::Vec3Cross(frame.yAxis, frame.zAxis, frame.xAxis);
            ape::Matrix34NormalizeAxes(frame);
        }
        // Kept relative to the spline, which may move.
        ape::Matrix34 toSpline;
        ape::Matrix34InverseRigid(toSpline, splineWorld);
        ape::world::Matrix34Mul(data->localFrame, frame, toSpline);
        ape::QuatFromMatrix34(data->startRotation, transform);
        data->startPosition = transform.translation;
        AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_SidleStart, 0, false, -1, 0);
        StartScriptByName(ape::TempFormat("%s_Attach_Sidle_Start", static_cast<const CharacterDef*>(def)->animPrefix), 0,
                          true);
        SetState(2, 1);
        return false;
    }
    if (step != 1)
        return true;

    if (FramesInState(2) == 0)
        physics->SetMovementMode(components::kPhysMode_Climb);
    ape::Matrix34 target;
    ape::world::Matrix34Mul(target, data->localFrame, data->spline->GetWorld());

    const float time = objects::g_characterAttachSidleInterpTimeMax.Get();
    if (TimeInState(2) >= time) {
        // There: become the rail state on the spline.
        physics->field_60 = target;
        ape::world::ApeSplineInstance* spline = data->spline;
        ape::world::ApeSplineInstance* facing = data->facing;
        const float t = data->t;
        const uint32_t kind = data->kind;
        SetState(0, kState0_RailAttach);
        SetState(1, kState1_RailAttached);
        auto* rail = reinterpret_cast<RailEntryData*>(StateData(0));
        rail->spline = spline;
        rail->facing = facing;
        rail->t = t;
        rail->kind = uint8_t(kind);
        return false;
    }

    // Ease in and out between the start and the target.
    ape::Quat targetRotation;
    ape::QuatFromMatrix34(targetRotation, target);
    const float s = std::min(TimeInState(2) / time, 1.0f);
    const float w = (std::cos(kPi - s * kPi) + 1.0f) * 0.5f;
    ape::Quat rotation;
    ape::QuatSlerp(rotation, data->startRotation, targetRotation, w);
    const ape::Vec3& from = data->startPosition;
    const ape::Vec3 position{from.x + (target.translation.x - from.x) * w, from.y + (target.translation.y - from.y) * w,
                             from.z + (target.translation.z - from.z) * w, 0.0f};
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, position);
    physics->field_60 = frame;
    return true;
}

namespace {

// Layer 0 data of the disguise swap.
struct DisguiseSwapData {
    ape::Vec3 center;            // +0x00 body centre the character turns about
    ape::Quat startRotation;     // +0x10
    ape::Quat uprightRotation;   // +0x20
    EntityDef* newDef;           // +0x30 the disguise (or the character) to become
    uint32_t clipIn;             // +0x34
    uint32_t clipOut;            // +0x38
    float halfTime;              // +0x3C
    uint32_t flags;              // +0x40 kSwap_*, bits 22-29 the kind
};
constexpr uint32_t kSwap_LeaveRequested = 0x40000000u;
constexpr uint32_t kSwapKind_Special = 3;              // NOTE: meaning unknown
constexpr uint32_t kMove_FromSwap = 0x00400000u;       // NOTE: names from use
constexpr uint32_t kMove_SwapSpecial = 0x00100000u;
constexpr uint32_t kMove_SwapLeave = 0x00000200u;
constexpr uint32_t kClip_SwapSpecialFall = 0x3727C5ACu;
constexpr uint64_t kClass_NoSwapLeave = 0x8000;
constexpr uint64_t kClass_Disguised = 0x20;           // class bit 5
constexpr int kAbility_SwapLeave = 68;
constexpr uint32_t kAction_SwapLeave = 27;

bool IsDisguiseDef(const EntityDef* def)
{
    return static_cast<const CharacterDef*>(def)->disguise.episode != 0;
}

// The physics frame at `rotation` about the swap centre, feet below it.
// NOTE: the console lowers the stored centre by an unrelated vector times
// the collision height here; the frame is taken to stand on the feet.
void PlaceSwapFrame(components::PhysicsComponent* physics, const DisguiseSwapData& data, const ape::Quat& rotation)
{
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, data.center);
    const float height = physics->CollisionSize().y;
    frame.translation.x -= frame.yAxis.x * height;
    frame.translation.y -= frame.yAxis.y * height;
    frame.translation.z -= frame.yAxis.z * height;
    physics->field_60 = frame;
}

} // namespace

// @func 0x00139B90 Character::HandleState5
bool Character::HandleState5(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    components::AnimComponent* anim = AnimOf(this);
    auto* data = reinterpret_cast<DisguiseSwapData*>(StateData(0));

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer == 0)
            SetClassBit(kClass_Disguised, IsDisguiseDef(def));
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const int step = GetState(1);
    if (step == 0) {
        ShowHudPrompts(false);
        if (IsDisguiseDef(data->newDef))
            classBits |= kClass_Disguised;
        // Turn from the current orientation to an upright one with the same
        // heading.
        ape::QuatFromMatrix34(data->startRotation, transform);
        data->center = physics->BodyCenter();
        const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
        ape::Matrix34 upright = transform;
        upright.yAxis = up;
        ape::Vec3Cross(upright.xAxis, up, transform.zAxis);
        const float lengthSq = upright.xAxis.x * upright.xAxis.x + upright.xAxis.y * upright.xAxis.y +
                               upright.xAxis.z * upright.xAxis.z;
        if (std::sqrt(lengthSq) >= 1e-5f) {
            ape::Vec3Cross(upright.zAxis, upright.xAxis, up);
        } else {
            ape::Vec3Cross(upright.zAxis, transform.xAxis, up);
            ape::Vec3Cross(upright.xAxis, up, upright.zAxis);
        }
        ape::Matrix34NormalizeAxes(upright);
        ape::QuatFromMatrix34(data->uprightRotation, upright);
        data->halfTime = objects::g_characterDisguiseSwapTime.Get() * 0.5f;
        physics->SetMovementMode(components::kPhysMode_Climb);
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, data->clipIn, 0, false, -1, 0);
        SetState(1, step + 1);
        return false;
    }
    if (step == 1) {
        const float t = TimeInState(1);
        if (t >= data->halfTime) {
            SwapCharacter(data->newDef, false);
            SetState(1, step + 1);
            return false;
        }
        ape::Quat rotation;
        ape::QuatSlerp(rotation, data->startRotation, data->uprightRotation, t / data->halfTime);
        PlaceSwapFrame(physics, *data, rotation);
        return true;
    }
    if (step != 2)
        return true;

    if (FramesInState(1) == 0) {
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, data->clipOut, 0, false, -1, 0);
        ShowHudPrompts(true);
    }
    if (AbilityUsable(kAbility_SwapLeave) && !(classBits & kClass_NoSwapLeave) && field_17C) {
        const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
        if (input->WentDown(kAction_SwapLeave))
            data->flags |= kSwap_LeaveRequested;
    }
    if (TimeInState(1) < data->halfTime) {
        PlaceSwapFrame(physics, *data, data->uprightRotation);
        return true;
    }

    // Done: drop into the air state.
    if (!IsDisguiseDef(def))
        classBits &= ~kClass_Disguised;
    const bool leave = (data->flags & kSwap_LeaveRequested) != 0;
    const bool special = ((data->flags >> 22) & 0xFF) == kSwapKind_Special;
    physics->SetMovementMode(components::kPhysMode_Air);
    SetState(0, 1);
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    move->moveFlags |= kMove_FromSwap;
    if (special) {
        move->moveFlags |= kMove_SwapSpecial;
        std::memcpy(reinterpret_cast<uint8_t*>(move) + 0x38, &kClip_SwapSpecialFall, sizeof(uint32_t));
    } else {
        move->moveFlags = (move->moveFlags & ~kMove_SwapLeave) | (leave ? kMove_SwapLeave : 0);
    }
    return false;
}

namespace {

constexpr uint32_t kComp_BallRoll = 0x2D;
constexpr uint32_t kPhysFlag_Launch = 0x00800000u;      // PhysicsComponent::flags
// Layer 0 word of the ball state.
constexpr uint32_t kBall_Skip = 0x80000000u;          // go straight to rolling (no curl up)
constexpr uint32_t kBall_Leaving = 0x20000000u;
constexpr uint32_t kBall_NoEvent = 0x10000000u;       // leave without the game event
constexpr uint32_t kBall_NoEventToJump = 0x08000000u; // ... when the next state is 2
constexpr int kAbility_Ball = 68;
constexpr uint32_t kAction_BallLeave = 27;             // NOTE: action name from use
constexpr uint64_t kClass_HoldStill = 0x2;             // NOTE: name from use
constexpr uint32_t kClip_BallCurl = 0xD200E9B9u;
constexpr uint32_t kClip_BallRoll = 0xD537DA14u;
constexpr uint32_t kClip_BallLeave = 0x7075D28Bu;

} // namespace

// @func 0x0013A538 Character::HandleState6
bool Character::HandleState6(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    components::AnimComponent* anim = AnimOf(this);
    auto* ball = static_cast<components::BallRollComponent*>(GetComponent(kComp_BallRoll));
    auto* flags = reinterpret_cast<uint32_t*>(StateData(0));

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer != 0)
            return true;
        if (ball)
            ball->SetActive(false);
        if (physics->MovementMode() == components::kPhysMode_Climb)
            physics->SetMovementMode(components::kPhysMode_Air);
        const uint32_t word = *flags;
        if (!(word & kBall_NoEvent) && !(msg.newState == 2 && (word & kBall_NoEventToJump))) {
            GameEvent event{};
            InitEvent20(event, reinterpret_cast<WorldObject*>(this), 0, 0, 0);
            g_game->RecordEvent(0, event);
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update) {
        if (msg.layer == 0 && flags)
            *flags &= ~kBall_Skip;
        return true;
    }

    switch (GetState(1)) {
    case 0: {
        if (FramesInState(1) == 0) {
            // Too close to the ground below to curl up: give up.
            const ape::Vec3 center = physics->BodyCenter();
            const float reach = objects::g_characterMoveSpecialBallHeightMin.Get() - physics->CollisionSize().y;
            const ape::Vec3& up = transform.yAxis;
            const ape::Vec3 to{center.x + up.x * reach, center.y + up.y * reach, center.z + up.z * reach, 0.0f};
            physics::RayHit hit;
            // NOTE: the console takes only hits on bodies whose collision
            // layer is at most 4.
            if (physics::CastRayClosest(center, to, physics->filterInfo, hit) && hit.body && hit.collisionLayer <= 4) {
                SetState(0, 0);
                return true;
            }
            if (!(*flags & kBall_Skip))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_BallCurl, 0, false, -1, 0);
        }
        if (anim->IsDone(0, false) || (*flags & kBall_Skip)) {
            // Curled up: the ball takes over.
            if (ball)
                ball->SetActive(true);
            physics->SetMovementMode(components::kPhysMode_Climb);
            SetTransform(ball ? ball->RiderFrame() : transform);
            anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, kClip_BallRoll, 0, true, -1, 0);
            SetState(1, 1);
            return false;
        }
        // Hold still while curling.
        ape::Quat orientation;
        ape::QuatFromMatrix34(orientation, transform);
        physics->field_50 = {orientation.x, orientation.y, orientation.z, orientation.w};
        physics->velocity = {0.0f, 0.0f, 0.0f, physics->velocity.pad};
        break;
    }
    case 1:
        if (!AbilityUsable(kAbility_Ball) ||
            (!(*flags & kBall_Leaving) && input->WentDown(kAction_BallLeave) && FramesInState(0) != 0) ||
            !ball || !ball->active) {
            SetState(1, 2);
            *flags |= kBall_Leaving;
            return false;
        }
        physics->field_60 = ball->RiderFrame();
        break;
    case 2:
        if (ball)
            ball->SetActive(false);
        physics->SetMovementMode(components::kPhysMode_Air);
        physics->field_2A0 = {0.0f, 0.0f, 0.0f, physics->field_2A0.pad};
        physics->flags |= kPhysFlag_Launch;
        SetState(0, 1);
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_BallLeave, 0, false, -1, 0);
        return false;
    default:
        break;
    }
    classBits |= kClass_HoldStill;
    return true;
}

namespace {

// Layer 1 data of the jump.
struct JumpStateData {
    float powerMin;       // +0x00 jump power at no charge
    float powerMax;       // +0x04 and at full charge
    float charge;         // +0x08 0..1
    uint32_t flags;       // +0x0C kJump_*
};
constexpr uint32_t kJump_Super = 0x80000000u;

// Layer 0 move flags set by the launch.
constexpr uint32_t kMove_Airborne = 0x80000000u;      // NOTE: names from use
constexpr uint32_t kMove_JumpKindMask = 0x03000000u;
constexpr uint32_t kMove_JumpKindJump = 0x01000000u;
constexpr uint32_t kMove_SuperJumpA = 0x00800000u;
constexpr uint32_t kMove_SuperJumpB = 0x00020000u;
constexpr uint32_t kMove_SuperJumpC = 0x00000400u;
constexpr uint32_t kMove2_Landed = 0x20000000u;       // NOTE: cleared when a jump starts

constexpr uint64_t kClass_Poisoned = 0x40;
constexpr int kAbility_SuperJump = 7;
constexpr uint32_t kAction_SuperJumpStart = 29;        // NOTE: action names from use
constexpr uint32_t kAction_SuperJumpCharge = 14;
constexpr uint32_t kPhys_Launch = 0x00800000u;         // PhysicsComponent::flags
constexpr uint32_t kPhysInput_Jumped = 0x40000000u;    // PhysicsComponent::Input::flags
constexpr uint32_t kClip_Jump = 0x0022EC2Eu;
constexpr uint32_t kClip_SuperJump = 0x45766C0Au;
constexpr uint32_t kClip_SuperJumpCharge = 0x4D4BB7E5u;
constexpr uint32_t kClip_PoisonJump = 0x6B7375D8u;

enum JumpStep : int { kJump_Decide = 0, kJump_Launch = 1, kJump_Charge = 2, kJump_Poisoned = 3 };

} // namespace

// @func 0x0013B768 Character::HandleState9
bool Character::HandleState9(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& moveTuning = static_cast<const CharacterDef*>(def)->move;
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    auto* jump = reinterpret_cast<JumpStateData*>(StateData(1));

    if (msg.type == StateMachine::kMsg_Enter || msg.type == StateMachine::kMsg_Exit) {
        // No aiming or shooting during the jump.
        if (msg.layer <= 1) {
            if (auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this))) {
                const bool allow = msg.type == StateMachine::kMsg_Exit;
                shooting->canAim = allow;
                shooting->hideReticle = allow;
                shooting->canAttack = allow;
            }
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    switch (GetState(2)) {
    case kJump_Decide:
        move->moveFlags2 &= ~kMove2_Landed;
        if ((classBits & kClass_Poisoned) && objects::g_characterMoveGroundPoisonNoJump.Get()) {
            SetState(2, kJump_Poisoned);
            return false;
        }
        if (AbilityUsable(kAbility_SuperJump) && input->IsHeld(kAction_SuperJumpStart)) {
            jump->flags |= kJump_Super;
            jump->powerMin = objects::g_characterMoveGroundSuperJumpPowerMin.Get();
            jump->powerMax = objects::g_characterMoveGroundSuperJumpPowerMax.Get();
            SetState(2, kJump_Charge);
            return false;
        }
        jump->charge = 1.0f;
        jump->powerMax = moveTuning.jumpPowerMaxDefault;
        SetState(2, kJump_Launch);
        return false;

    case kJump_Launch: {
        const bool super = (jump->flags & kJump_Super) && jump->charge >= 1.0f;
        // Launch: the physics takes the jump power as the upward speed.
        physics->field_2A0.x = physics->field_250.x;
        physics->field_2A0.z = physics->field_250.z;
        physics->field_2A0.y = jump->powerMin + jump->charge * (jump->powerMax - jump->powerMin);
        physics->flags |= kPhys_Launch;
        physics->SetMovementMode(components::kPhysMode_Air);
        physics->input.flags |= kPhysInput_Jumped;

        AnimOf(this)->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, super ? kClip_SuperJump : kClip_Jump, 0, false, -1, 0);
        StartScriptByName(ape::TempFormat("%s_Jump", static_cast<const CharacterDef*>(def)->animPrefix), 0, true);
        if (EntityComponent* combat = CombatOf(this))
            combat->ResetState();

        SetState(0, 1);
        uint32_t flags = (move->moveFlags | kMove_Airborne) & ~kMove_JumpKindMask;
        flags |= kMove_JumpKindJump;
        if (super)
            flags |= kMove_SuperJumpA | kMove_SuperJumpB | kMove_SuperJumpC;
        move->moveFlags = flags;
        SetState(1, 1);
        return false;
    }

    case kJump_Charge:
        if (FramesInState(2) == 0)
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_SuperJumpCharge, 0, true, -1, 0);
        if (!AbilityUsable(kAbility_SuperJump) || !input->IsHeld(kAction_SuperJumpCharge)) {
            SetState(1, 0);
            return false;
        }
        jump->charge = TimeInState(2) >= objects::g_characterMoveGroundSuperJumpChargeTimeMax.Get() ? 1.0f : 0.0f;
        if (input->WentDown(kAction_Jump)) {
            SetState(2, kJump_Launch);
            return false;
        }
        return true;

    case kJump_Poisoned:
        if (FramesInState(2) == 0)
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PoisonJump, 0, false, -1, 0);
        if (AnimOf(this)->IsDone(0, false) || TimeInState(2) >= objects::g_characterMoveGroundPoisonJumpTime.Get()) {
            SetState(1, 0);
            return false;
        }
        return true;

    default:
        return true;
    }
}

namespace {

// Layer 1 word of the hover.
constexpr uint32_t kHover_Sinking = 0x80000000u;       // the character no longer rises
constexpr uint32_t kHover_AttackQueued = 0x40000000u;
constexpr uint32_t kHover_AttackRunning = 0x20000000u; // NOTE: only tested on exit
constexpr uint32_t kMove_HoverDive = 0x00000800u;      // NOTE: name from use (allows the dive to 1/4)
constexpr uint64_t kClass_Hovering = 1ull << 21;
constexpr uint64_t kClass_Bit1 = 1ull << 1;
constexpr int kAbility_HoverDive = 10;                 // NOTE: abilities named from use
constexpr int kAbility_HoverAttack = 83;
constexpr uint32_t kAction_HoverDive = 3;
constexpr uint32_t kClip_Hover = 0x2EC4F7E7u;
constexpr uint32_t kCombatRequest_Kind1 = 1u << 26;
constexpr uint32_t kCombatRequest_KindMask = 7u << 26;

} // namespace

// @func 0x0014F520 Character::HandleState31
bool Character::HandleState31(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    auto* hover = reinterpret_cast<uint32_t*>(StateData(1));
    CombatComponent* combat = CombatOf(this);
    GamePlayer& player = g_game->players[PlayerSlot()];

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1) {
            classBits &= ~kClass_Hovering;
            if (*hover & kHover_AttackRunning)
                combat->ResetState();
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    if (FramesInState(1) == 0)
        AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Hover, 0, true, -1, 0);

    // Hovering costs power while jump stays held; letting go or running dry
    // drops back to the fall.
    bool keep = input->IsHeld(kAction_Jump);
    if (keep) {
        player.meter = std::max(player.meter - objects::g_characterMoveAirHoverCost.Get() * msg.dt, 0.0f);
        player.flags |= GamePlayer::kFlag_MeterHold;
        keep = player.meter != 0.0f;
    }
    if (!keep) {
        SetState(1, 0);
        *hover |= kHover_Sinking;
        move->moveFlags &= ~kMove_CanGlide;
        return false;
    }

    if ((move->moveFlags & kMove_HoverDive) && AbilityUsable(kAbility_HoverDive) && input->IsHeld(kAction_HoverDive)) {
        SetState(1, 1);
        SetState(2, 4);
        return false;
    }

    if (AbilityUsable(kAbility_HoverAttack) && AbilityUsable(kAbility_Attack)) {
        // Attack while hovering: queue "<model>_Attack_Hover" on entry.
        if (FramesInState(1) == 0) {
            const auto* charDef = static_cast<const CharacterDef*>(def);
            CombatAttack* attack =
                *components::CombatAttacks().Find(ape::HashNameNoCase(ape::TempFormat("%s_Attack_Hover", charDef->name)));
            if (attack) {
                combat->ResetState();
                combat->state = (combat->state & 0x1FFFFFFFu) | 0x20000000u;
                combat->queuedAttack = attack;
                *hover |= kHover_AttackQueued;
            }
        }
        combat->state = (combat->state & ~kCombatRequest_KindMask) | kCombatRequest_Kind1;
    } else if (combat && (combat->field_28 & kCombat_Attacking)) {
        SetState(1, 3);
        return false;
    }

    // Once the character stops rising it floats down slowly.
    if (GetVelocity().y <= 0.0f)
        *hover |= kHover_Sinking;
    if (*hover & kHover_Sinking) {
        auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
        physics->gravityFactor = objects::g_characterMoveAirHoverGravityScalar.Get();
        physics->input.airFrictionY = objects::g_characterMoveAirHoverAirFrictionY.Get();
    }
    classBits = (classBits & ~kClass_Bit1) | kClass_Hovering;
    move->speedMaxXZ = objects::g_characterMoveAirHoverSpeedMaxXZ.Get();
    move->accMaxXZ = objects::g_characterMoveAirHoverAccMaxXZ.Get();
    return true;
}

namespace {

// Interaction flags (+0x7C) of a climbable interaction. NOTE: names from use.
constexpr uint32_t kInteract_TakesBody = 0x20000000u;     // the character's body is switched off while on it
constexpr uint32_t kInteract_LeaveOnAction9 = 0x10000000u;
constexpr uint32_t kInteract_LeaveOnMove = 0x08000000u;    // jump, actions 4/5 or a full stick push leave
constexpr uint64_t kClass_Busy80 = 0x80;

} // namespace

// @func 0x00164808 Character::HandleState56
bool Character::HandleState56(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1)
            return true;
        // Off the object: the body comes back at the character's frame and
        // the interaction ends.
        if (climb->target) {
            if (auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(climb->target))) {
                if (interaction->interactFlags & kInteract_TakesBody) {
                    physics->SetOption(true);
                    physics->SetBodyEnabled(true);
                    climb->climbFrame = transform;
                    physics->field_60 = climb->climbFrame;
                    physics->PlaceAt(physics->field_60);
                }
                interaction->End(true);
            }
        }
        climb->SetTarget(nullptr);
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const int step = GetState(2);
    if (step == 0) {
        // Getting on: the object's interaction must take the character.
        auto* interaction = climb->target ? static_cast<InteractionComponent*>(EntityInteraction(climb->target)) : nullptr;
        if (!interaction || !interaction->Offer(this)) {
            SetState(1, 1);
            return true;
        }
        if (interaction->interactFlags & kInteract_TakesBody) {
            physics->SetOption(false);
            physics->SetBodyEnabled(false);
        }
        SetState(2, 1);
        return true;
    }
    if (step != 1)
        return true;

    classBits |= kClass_Busy80;
    bool leave = true;
    if (climb->target) {
        auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(climb->target));
        if (!(interaction->interactFlags & kInteract_TakesBody))
            climb->RefreshClimbFrame(msg.dt);
        if (interaction->state == InteractionComponent::kState_Active) {
            leave = false;
            if (classBits & 1) {
                const uint32_t flagsWord = interaction->interactFlags;
                if (flagsWord & kInteract_LeaveOnAction9)
                    leave = input->WentDown(9);
                else if (flagsWord & kInteract_LeaveOnMove)
                    leave = input->WentDown(0) || input->WentDown(4) || input->WentDown(5) ||
                            std::fabs(input->magnitude) >= 1.0f;
            }
        }
    }
    if (leave)
        SetState(1, 0);
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {

constexpr int kAbility_WallClimb = 44;
constexpr int kAbility_ClimbAttack = 15;
constexpr uint32_t kAction_ClimbGrab = 8;    // NOTE: action names from use
constexpr uint32_t kAction_ClimbJump = 3;
constexpr uint32_t kTargets_Climbable = 3;

// Layer 1 sub-states of the climb.
enum ClimbStep : int {
    kClimb_Idle = 1,
    kClimb_Move = 2,
    kClimb_Corner = 3,
    kClimb_JumpOff = 5,
    kClimb_Attack = 6,
    kClimb_Interactive = 8,
    kClimb_LedgeDown = 9,
    kClimb_LedgeUp = 10,
};

// Move sub-states (layer 2 of kClimb_Move) late in a step, where a climb
// that has stopped may let go.
bool LateInClimbStep(int step)
{
    return (step > 10 && step <= 13) || (step > 18 && step <= 21) || (step > 26 && step <= 29) ||
           (step > 34 && step <= 37);
}

// WallClimbComponent::FindCornerWall (0x002CDD68).
bool FindCornerWall(components::WallClimbComponent* climb, int side, float reach, float height,
                    ape::Vec3* outPoint, ape::Vec3* outNormal)
{
    return climb->FindCornerWall(side, reach, height, outPoint, outNormal);
}

// WallClimbComponent::ProbeOpenDirections (0x002CE360).
void ProbeOpenDirections(components::WallClimbComponent* climb, bool open[4])
{
    climb->ProbeOpenDirections(open);
}

// Plays a one-shot climb clip on the base layer.
void PlayClimbClip(Character* c, uint32_t clip)
{
    AnimOf(c)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, -1, 0);
}

constexpr uint32_t kClip_ClimbGrab = 0xC0424C88u;
constexpr uint32_t kClip_ClimbGrabCornerLeft = 0xB8E15655u;    // NOTE: side names assumed
constexpr uint32_t kClip_ClimbGrabCornerRight = 0xB8E1565Bu;

} // namespace

// Layer 0 data of the climb.
struct ClimbStateData {
    ape::ApeAnimScriptInstance* script;   // +0x00 script ended with the climb
};

constexpr uint64_t kClass_Climbing = 1ull << 26;
constexpr uint32_t kAction_ClimbRegrab = 4;            // NOTE: action name from use
constexpr int kAbility_ClimbPromptA = 63;              // NOTE: abilities named from use
constexpr int kAbility_ClimbPromptB = 64;
constexpr int kAbility_ClimbPromptC = 65;
constexpr int kClimbStepBase = 48;                     // sub-table index 0 in kStateHandlers
// CameraSettings::overrideMask: posAdjust, angleHome/Min/Max, lookAt interps.
constexpr uint32_t kClimbCameraFields = 0x0001C1C8u;
constexpr uint32_t kScriptState_End = 0x00010CBBu;     // "End"

bool Character::DispatchClimbStep(const StateMessage& msg)
{
    const int step = GetState(1);
    if (step < 0 || kClimbStepBase + step >= int(sizeof(kStateHandlers) / sizeof(kStateHandlers[0])))
        return true;
    const StateHandler handler = kStateHandlers[kClimbStepBase + step];
    return handler ? (this->*handler)(msg) : true;
}

// @func 0x0013AEA0 Character::HandleState7
bool Character::HandleState7(const StateMessage& msg)
{
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    CombatComponent* combat = CombatOf(this);
    auto* data = reinterpret_cast<ClimbStateData*>(StateData(0));

    switch (msg.type) {
    case gameplay::StateMachine::kMsg_Enter:
        if (msg.layer == 0) {
            data->script = nullptr;
            classBits |= kClass_Climbing;
            GameCamera* camera = g_game->camera;
            camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
            if (top && top->GetType() == camera::kCamMode_Default) {
                cameraMode = static_cast<camera::DefaultCameraMode*>(top);
                const float* posAdjust = objects::g_characterWallClimbCamPosAdjust.Get();
                cameraSettings.posAdjust = {posAdjust[0], posAdjust[1], posAdjust[2]};
                cameraSettings.lookAtXZInterp = objects::g_characterWallClimbCamLookAtXZInterp.Get();
                cameraSettings.lookAtYUpInterp = objects::g_characterWallClimbCamLookAtYInterp.Get();
                cameraSettings.lookAtYDownInterp = objects::g_characterWallClimbCamLookAtYInterp.Get();
                cameraSettings.angleHome = objects::g_characterWallClimbCamAngleHome.Get();
                cameraSettings.angleMin = objects::g_characterWallClimbCamAngleMin.Get();
                cameraSettings.angleMax = objects::g_characterWallClimbCamAngleMax.Get();
                cameraSettings.overrideMask = kClimbCameraFields;
                cameraMode->PushOverride(&cameraSettings, false);
            }
        }
        DispatchClimbStep(msg);
        return true;

    case gameplay::StateMachine::kMsg_Exit:
        DispatchClimbStep(msg);
        if (msg.layer == 0) {
            GameCamera* camera = g_game->camera;
            if (camera && camera->HasMode(cameraMode)) {
                cameraMode->RemoveOverride(&cameraSettings);
                cameraMode = nullptr;
            }
            climb->SetListening(false);
            if (combat) {
                // Drop any queued request, then stop the attack in progress.
                combat->state &= 0x001FFFFFu;
                combat->queuedAttack = nullptr;
                combat->pendingReaction = nullptr;
                combat->field_24 = 0.0f;
                if (combat->field_28 & kCombat_Attacking)
                    combat->ResetState();
            }
            classBits &= ~kClass_Climbing;
            StartScriptByName(ape::TempFormat("%s_OnWallClimbEnd", static_cast<const CharacterDef*>(def)->animPrefix), 0, true);
        }
        if (msg.layer <= 1 && data->script) {
            data->script->SetState(kScriptState_End);
            data->script->SetRemoveWhenFinished(true);
            data->script = nullptr;
        }
        return true;

    case gameplay::StateMachine::kMsg_Update: {
        // The regrab action restarts the grab timer (holding it only while
        // the timer still runs).
        if (input->WentDown(kAction_ClimbRegrab) ||
            (climb->grabTimer > 0.0f && input->IsHeld(kAction_ClimbRegrab)))
            climb->grabTimer = climb->value60;
        if (!DispatchClimbStep(msg))
            return false;
        // Prompts for the abilities usable in this step.
        const int step = GetState(1);
        if (step == kClimb_Corner)
            SetAbilityBits3(kAbility_ClimbPromptA, 1);
        else if (step != 4 && !(step >= 8 && step <= 10)) {
            SetAbilityBits3(kAbility_ClimbPromptB, 1);
            SetAbilityBits3(kAbility_ClimbPromptC, 1);
        }
        return true;
    }
    default:
        return true;
    }
}

// @func 0x00160A80 Character::HandleState49
bool Character::HandleState49(const StateMessage& msg)
{
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;
    if (!climb->RefreshClimbFrame(msg.dt)) {
        EnterAirState();
        return false;
    }
    bool open[4] = {};
    ProbeOpenDirections(climb, open);

    if (FramesInState(2) == 0) {
        if (!open[3] && FindCornerWall(climb, 3, 2.0f, 10.0f, nullptr, nullptr))
            PlayClimbClip(this, kClip_ClimbGrabCornerLeft);
        else if (!open[1] && FindCornerWall(climb, 1, 2.0f, 10.0f, nullptr, nullptr))
            PlayClimbClip(this, kClip_ClimbGrabCornerRight);
        else
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_ClimbGrab, 0, false, 0);
    } else {
        if (UpdateClimbTransitions(open))
            return false;
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, kClimb_Idle);
            return false;
        }
    }
    ApplyClimbRootMotion(open, msg.dt);
    return true;
}

// @func 0x0015FCF8 Character::ApplyClimbRootMotion
void Character::ApplyClimbRootMotion(const bool open[4], float dt)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    ape::Matrix34& frame = physics->field_60;

    ape::Matrix34 motion = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                            {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
    AnimOf(this)->LayerRootMotion(dt, motion, 0);
    const bool* contact = climb->quadrantContacts;
    auto slide = [&frame](const ape::Vec3& axis, float amount) {
        frame.translation.x += amount * axis.x;
        frame.translation.y += amount * axis.y;
        frame.translation.z += amount * axis.z;
    };

    const float side = motion.translation.x;
    if ((side < 0.0f && open[1] && !contact[1]) || (side > 0.0f && open[3] && !contact[3]))
        slide(frame.xAxis, side);
    const float up = motion.translation.y;
    if ((up < 0.0f && open[2] && !contact[2]) || (up > 0.0f && open[0] && !contact[0]))
        slide(frame.yAxis, up);
    climb->climbFrame = frame;
}

// @func 0x00160000 Character::UpdateClimbTransitions
bool Character::UpdateClimbTransitions(const bool open[4])
{
    auto* physics = GetComponent00();
    if (!physics)
        return false;
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    if (!climb)
        return false;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    if (!input)
        return false;
    CombatComponent* combat = CombatOf(this);
    auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194());

    // Grab onto an interactive climbable object in reach.
    if (AbilityUsable(kAbility_WallClimb) && input->WentDown(kAction_ClimbGrab) && targeting &&
        GetState(1) != kClimb_Interactive) {
        ape::Matrix34 rotation = transform;
        ape::Matrix34 userFrame;
        ape::Matrix34FromRotationTranslation(userFrame, rotation, GetAimPoint());
        for (Entity* cand = targeting->NextTarget(kTargets_Climbable, nullptr); cand;
             cand = targeting->NextTarget(kTargets_Climbable, cand)) {
            // Skip an entity whose items are in use.
            if (EntityComponent* items = EntityComponent12(cand)) {
                const auto* view = reinterpret_cast<const ItemComponentView*>(items);
                if (view->used < view->capacity && view->field_10)
                    continue;
            }
            auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(cand));
            if (!interaction->CanInteract(userFrame, GetComponent00()))
                continue;
            if (classBits & 1)
                ShowCharacterHint();
            climb->SetTarget(cand);
            SetState(1, kClimb_Interactive);
            return true;
        }
    }

    float stick[2] = {input->stick.x, input->stick.z};
    const int quadrant = components::WallClimbComponent::Quadrant(stick);

    if (combat && AbilityUsable(kAbility_ClimbAttack) && climb->grabTimer > 0.0f) {
        SetState(1, kClimb_Attack);
        return true;
    }
    if (input->WentDown(kAction_ClimbJump) && open[2] && GetState(1) != kClimb_JumpOff) {
        SetState(1, kClimb_JumpOff);
        return true;
    }

    const bool* contact = climb->quadrantContacts;
    const float threshold = components::g_characterWallClimbStickThresholdLow.Get();
    bool tryMove = input->magnitude > threshold;
    if (tryMove) {
        if (climb->wallLedge) {
            if (quadrant == 4 && contact[2]) {
                SetState(1, kClimb_LedgeUp);
                return true;
            }
            if (quadrant == 0 && !contact[0] && !open[0]) {
                SetState(1, kClimb_LedgeDown);
                return true;
            }
        } else {
            // Round the corner when pushing sideways into nothing.
            if (quadrant == 2 && !open[1] && !contact[1] && FindCornerWall(climb, 1, 2.0f, 10.0f, nullptr, nullptr)) {
                SetState(1, kClimb_Corner);
                SetState(2, 3);
                return true;
            }
            if (quadrant == 6 && !open[3] && !contact[3] && FindCornerWall(climb, 3, 2.0f, 10.0f, nullptr, nullptr)) {
                SetState(1, kClimb_Corner);
                SetState(2, 0);
                return true;
            }
        }
        tryMove = GetState(1) != kClimb_Move;
    }

    if (tryMove) {
        // Drop the stick components pointing into closed directions.
        float dir[2] = {stick[0], stick[1]};
        if (!open[0] || contact[0])
            dir[1] = std::max(dir[1], 0.0f);
        if (!open[1] || contact[1])
            dir[0] = std::min(dir[0], 0.0f);
        if (!open[2] || contact[2])
            dir[1] = std::min(dir[1], 0.0f);
        if (!open[3] || contact[3])
            dir[0] = std::max(dir[0], 0.0f);
        if (dir[0] * dir[0] + dir[1] * dir[1] < threshold * threshold) {
            if (GetState(1) == kClimb_Idle)
                return false;
            SetState(1, kClimb_Idle);
            return true;
        }
        const int octant = components::WallClimbComponent::StickOctant(dir);
        SetState(1, kClimb_Move);
        SetState(2, octant & 0xFF);
        return true;
    }

    // Stopped (or mid-move): let go onto the ground below a ledge.
    const bool jumpingOff = GetState(1) == kClimb_JumpOff;
    const bool mayLetGo = (GetState(1) == kClimb_Move && LateInClimbStep(GetState(2))) || jumpingOff;
    if (!mayLetGo)
        return false;
    if (climb->wallLedge && climb->GroundBelow(objects::g_characterWallClimbDetachGroundTolerance.Get())) {
        SetState(1, kClimb_LedgeUp);
        return true;
    }
    return false;
}

} // namespace entity
} // namespace sly

// openTIT - Character state table (0x00F64780) and the state handlers of
// the movement states that are ported (0x00131798-0x00165198).
#include "sly/entity/Character.h"
#include "sly/entity/RopeEntity.h"
#include "ape/core/ApeString.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/BallRoll.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/game/GameEvent.h"
#include "sly/components/CombatDefs.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/FxComponent.h"
#include "sly/components/WallClimb.h"
#include "sly/components/Components.h"
#include "sly/components/ControlComponents.h"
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
#include "sly/levels/ai/AIProxyPoints.h"
#include "sly/levels/ai/AIController.h"
#include "sly/levels/ai/AICharacter.h"
#include "sly/components/Binocucom.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/game/GameMath.h"
#include "sly/entity/ClimbHighlights.h"
#include "sly/tuning/CameraTuning.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/components/ReceptacleComponent.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/SplineSurface.h"
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeDefTypes.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/PropObjectEntity.h"
#include "sly/entity/Awards.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/AppRuntime.h"
#include "sly/anim/AnimController.h"
#include "sly/components/WheelchairComponent.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/GameMessages.h"
#include "sly/game/GameStateHooks.h"
#include "sly/components/RadarComponent.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/physics/PhysicsWorld.h"
#include "crt/libc/Libc.h"
#include "ape/world/ApeSkeleton.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace sly {
namespace entity {

// @func 0x00146870 Character::HasGroundAtEdge
bool Character::HasGroundAtEdge(bool ahead)
{
    constexpr float kMargin = 0.2f;
    constexpr float kRayHalfLength = 0.5f;
    constexpr uint32_t kGroundFilterInfo = 8;
    ape::Vec3 halfSize{0.0f, 0.0f, 0.0f, 0.0f};
    float offsetZ = 0.0f;
    if (auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00())) {
        halfSize = physics->CollisionSize();
        offsetZ = physics->CollisionOffset().z;
    }
    const ape::Vec3& side = transform.xAxis;
    const ape::Vec3& forward = transform.zAxis;
    const ape::Vec3& origin = transform.translation;
    const float along = offsetZ + (ahead ? 1.0f : -1.0f) * (halfSize.z + kMargin);
    const ape::Vec3 middle{origin.x + forward.x * along, origin.y + forward.y * along,
                           origin.z + forward.z * along, 0.0f};
    const float across = halfSize.x + kMargin;
    const ape::Vec3 points[3] = {
        {middle.x - side.x * across, middle.y - side.y * across, middle.z - side.z * across, 0.0f},
        middle,
        {middle.x + side.x * across, middle.y + side.y * across, middle.z + side.z * across, 0.0f},
    };
    bool grounded = true;
    for (const ape::Vec3& p : points) {
        physics::RayHit hit;
        if (!physics::CastRayClosest({p.x, p.y + kRayHalfLength, p.z, 0.0f}, {p.x, p.y - kRayHalfLength, p.z, 0.0f},
                                     kGroundFilterInfo, hit))
            grounded = false;
    }
    return grounded;
}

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
    &Character::HandleState0, &Character::HandleState1, &Character::HandleState2, &Character::HandleState3, &Character::HandleState4, &Character::HandleState5, &Character::HandleState6, &Character::HandleState7,   //  0- 7
    &Character::HandleState8, &Character::HandleState9, &Character::HandleState10, &Character::HandleState11, &Character::HandleState12, &Character::HandleState13, &Character::HandleState14, &Character::HandleState15,   //  8-15
    &Character::HandleState16, &Character::HandleState17, &Character::HandleState18, &Character::HandleState19,   // 16-19
    &Character::HandleState20, &Character::HandleState21, &Character::HandleState22, &Character::HandleState23, &Character::HandleState24, &Character::HandleState25, &Character::HandleState26, &Character::HandleState27,   // 20-27
    &Character::HandleState28, &Character::HandleState29, &Character::HandleState30, &Character::HandleState31,   // 28-31
    &Character::HandleState32, &Character::HandleState33, &Character::HandleState34, &Character::HandleState35, &Character::HandleState35, &Character::HandleState37, &Character::HandleState38,   // 32-38
    &Character::HandleState39, &Character::HandleState40, &Character::HandleState41, &Character::HandleState42, &Character::HandleState43, &Character::HandleState44,   // 39-44
    &Character::HandleState45, &Character::HandleState46, &Character::HandleState47, &Character::HandleState48, &Character::HandleState49, &Character::HandleState50,   // 45-50
    &Character::HandleState51, &Character::HandleState52, &Character::HandleState53, &Character::HandleState54,   // 51-54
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

// Layer 0 data as the air states read it: the stick of this frame and the
// move flags (FallStateData has the rest).
struct AirMoveData {
    ape::Vec3 stickDir;   // +0x00 stick direction in world space
    uint8_t pad10[0x10];
    float stickMagnitude; // +0x20
};

// Layer 1 word of the jump's air phase.
constexpr uint32_t kAirJump_Kicked = 0x80000000u;     // the stick kick (or a fall/sprint exit) happened
constexpr uint32_t kAirJump_Released = 0x40000000u;   // jump was let go since the launch
constexpr uint32_t kAirJump_NoHover = 0x20000000u;    // NOTE: name from use

constexpr uint32_t kMove_AlongGuide = 0x00040000u;    // the jump follows a guide spline (NOTE: names from use)
constexpr uint32_t kMove_NoAirControl = 0x40000000u;
constexpr uint32_t kMove_NoStrafeTime = 0x00010000u;
constexpr uint32_t kMove_NoKickClip = 0x00020000u;
constexpr uint32_t kMove_AirSprint = 0x00001000u;     // one air sprint left
constexpr uint32_t kMove_ExtraJumpClear = kMove_NoAirControl | 0x00200000u | 0x00100000u | kMove_NoKickClip |
                                          kMove_NoStrafeTime;

constexpr uint64_t kClass_OnSuperSpire = 0x200;
constexpr uint64_t kClass_Carrying = 0x8000;
constexpr uint64_t kClass_StrafeJump = 0x2;
constexpr uint64_t kClass_ExtraJumped = 0x80;
constexpr uint64_t kClass_CanHover = 0x1;

constexpr int kAbility_DoubleJump = 5;
constexpr int kAbility_TripleJump = 6;
constexpr int kAbility_Hover = 9;
constexpr int kAbility_AirSprint = 10;
constexpr uint32_t kAction_Sprint = 3;
constexpr int kAirStep_Sprint = 4;
constexpr int kState1_Fall = 0;
constexpr int kState1_Glide = 5;
constexpr int kState1_Hover = 6;

constexpr uint32_t kTypeBit_JumpGuide = 37;   // NOTE: entities carrying a guide spline at +0x1AC
constexpr uint32_t kClip_DoubleJump = 0x4F6C1102u;
constexpr uint32_t kClip_AirSprint = 0x40AA463Fu;
// Stick kick clips (0x00ACAEBC): by jump (first, double) and stick quadrant
// (forward, right, back, left).
constexpr uint32_t kClip_AirKick[2][4] = {
    {0x8318A475u, 0x8318A47Bu, 0x8318A471u, 0x8318A481u},
    {0x24ABE449u, 0x24ABE44Fu, 0x24ABE445u, 0x24ABE455u},
};

// NOTE: the class of the guide entities is not identified; their spline
// instance sits at +0x1AC.
ape::world::ApeSplineInstance* GuideSpline(Entity* entity)
{
    ape::world::ApeSplineInstance* spline = nullptr;
    std::memcpy(&spline, reinterpret_cast<const uint8_t*>(entity) + 0x1AC, sizeof(spline));
    return spline;
}

} // namespace

// @func 0x00149F98 Character::HandleState26
// The air phase of a jump. A jump launched along a guide spline (an entity
// watching the character) points its stick direction along the spline's
// flattened tangent. Inside the double jump window jump again: the double
// (and from it the triple) jump sets the upward speed so the jump peaks at
// doublejumpPowerMax above the launch point (or, already falling, lands back
// at the launch height when a full double jump from the apex would have).
// Then glide, hover, air sprint (step 4, costs power while the sprint
// action is held), a one-time stick kick early in the jump that takes the
// stick's direction at the air speed, and the move to the long fall.
bool Character::HandleState26(const StateMessage& msg)
{
    using gameplay::StateMachine;
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const auto* charDef = static_cast<const CharacterDef*>(def);
    const MoveSettingsBlock& tuning = charDef->move;
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    auto* stick = reinterpret_cast<AirMoveData*>(StateData(0));
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* word = reinterpret_cast<uint32_t*>(StateData(1));

    // Along a guide spline: the stick points along it.
    if ((move->moveFlags & kMove_AlongGuide) && !(move->moveFlags & kMove_NoAirControl) && stick->stickMagnitude <= 1e-5f &&
        watchers) {
        for (uint32_t i = 0; i < watchers->Count(); ++i) {
            auto* watcher = static_cast<Entity*>((*watchers)[i]);
            if (!watcher || !watcher->HasTypeBit(kTypeBit_JumpGuide))
                continue;
            ape::world::ApeSplineInstance* spline = GuideSpline(watcher);
            if (!spline)
                continue;
            const float t = spline->FindClosestParam(transform.translation, nullptr, nullptr);
            ape::Vec3 tangent;
            spline->EvaluateTangent(t, tangent, false);
            const ape::Vec3& dir = stick->stickDir;
            if (tangent.x * dir.x + tangent.y * dir.y + tangent.z * dir.z < 0.0f)
                tangent = {-tangent.x, -tangent.y, -tangent.z, 0.0f};
            const float inv = 1.0f / std::sqrt(tangent.x * tangent.x + tangent.z * tangent.z);
            stick->stickDir = {tangent.x * inv, 0.0f, tangent.z * inv, stick->stickDir.pad};
            break;
        }
    }

    bool stickMoving = false;
    const uint32_t quadrant = components::StickQuadrant(stick->stickDir, stick->stickMagnitude,
                                                        objects::g_characterMoveAirJumpDirJoyMin.Get(), transform, stickMoving);

    // Double / triple jump.
    const float time = TimeInState(2);
    if (!(move->moveFlags & kMove_NoJump) && !(move->moveFlags & kMove_NoAirJump) && time >= tuning.doublejumpTimeMin &&
        time < tuning.doublejumpTimeMax) {
        bool offered = false;
        if (GetState(2) == 0 && AbilityUsable(kAbility_DoubleJump)) {
            const bool spireBlocks = (classBits & kClass_OnSuperSpire) && !objects::g_characterSuperSpireDoubleJumpEnable.Get();
            const bool carryBlocks = (classBits & kClass_Carrying) && !objects::g_characterCarryDoubleJumpEnable.Get();
            if (!spireBlocks && !carryBlocks) {
                SetAbilityBits3(kAbility_DoubleJump, 1);
                offered = true;
            }
        }
        if (!offered && GetState(2) == 1 && AbilityUsable(kAbility_TripleJump)) {
            SetAbilityBits3(kAbility_TripleJump, 1);
            offered = true;
        }
        if (offered && input->WentDown(kAction_Jump)) {
            if (tuning.doublejumpPowerMax > tuning.jumpPowerMaxDefault) {
                // Heights: the jump power is the jump's peak height.
                const float g = physics->gravity.y * components::g_physicsGravityScalar.Get() * physics->gravityFactor;
                const float launchSpeed = std::sqrt(-2.0f * g * tuning.jumpPowerMaxDefault);
                const float speed = std::min(physics->field_250.y, launchSpeed);
                const float apexTime = -launchSpeed / g;
                const float elapsed = (speed - launchSpeed) / g;
                float height = elapsed * (launchSpeed + 0.5f * g * elapsed);
                const float extraSpeed = std::sqrt(-2.0f * g * (tuning.doublejumpPowerMax - tuning.jumpPowerMaxDefault));
                float roots[2] = {0.0f, 0.0f};
                SolveQuadratic(0.5f * g, extraSpeed, tuning.jumpPowerMaxDefault, roots);
                float upSpeed;
                if (speed > 0.0f) {
                    upSpeed = std::sqrt(-2.0f * g * (tuning.doublejumpPowerMax - height));
                } else {
                    if (speed < -launchSpeed)
                        height = 0.0f;
                    const float remaining = roots[1] + apexTime - elapsed;
                    upSpeed = -height / remaining - 0.5f * g * remaining;
                }
                const ape::Vec3 velocity = {physics->field_250.x, upSpeed, physics->field_250.z, 0.0f};
                physics->SetVelocity(velocity, msg.dt);
            }
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_DoubleJump, 0, false, -1, 0);
            StartScriptByName(ape::TempFormat("%s_Jump_Double", charDef->animPrefix), 0, true);
            SetState(2, GetState(2) + 1);
            move->moveFlags &= ~kMove_ExtraJumpClear;
            *word &= ~(kAirJump_Kicked | kAirJump_Released);
        }
    }

    auto leaveToFall = [&](int state1) {
        SetState(1, state1);
        *word |= kAirJump_Kicked;
        return false;
    };

    const int step = GetState(2);
    if (step <= 2) {
        if (!input->IsHeld(kAction_Jump))
            *word |= kAirJump_Released;

        if (AbilityUsable(kAbility_Glide) && !(move->moveFlags & kMove_NoJump)) {
            if (input->IsHeld(kAction_Glide) && (move->moveFlags & kMove_CanGlide)) {
                SetState(1, kState1_Glide);
                return false;
            }
            SetAbilityBits3(kAbility_Glide, charDef->characterName == kChar_Salim ? 2 : 1);
        }
        if (AbilityUsable(kAbility_Hover) && GetState(2) > 0 && !(*word & kAirJump_NoHover) &&
            TimeInState(2) >= objects::g_characterMoveAirHoverTimeMin.Get() && (classBits & kClass_CanHover)) {
            SetState(1, kState1_Hover);
            return false;
        }
        if ((move->moveFlags & kMove_AirSprint) && AbilityUsable(kAbility_AirSprint) && input->IsHeld(kAction_Sprint)) {
            SetState(2, kAirStep_Sprint);
            return false;
        }

        // One stick kick early in the jump.
        if (!(*word & kAirJump_Kicked) && !(move->moveFlags & kMove_NoAirControl) && !(move->moveFlags & kMove_NoJump) &&
            stickMoving && TimeInState(2) < tuning.airJumpTimeMax) {
            const float speedMax = GetState(2) == 1 ? tuning.airSpeedMaxDoublejump : tuning.airSpeedMaxDefault;
            const float scale = stick->stickMagnitude * speedMax;
            const ape::Vec3& dir = stick->stickDir;
            const ape::Vec3 current = physics->field_250;
            physics->field_2A0.x += dir.x * scale - current.x;
            physics->field_2A0.y += dir.y * scale;
            physics->field_2A0.z += dir.z * scale - current.z;
            if ((FramesInState(2) == 0 || GetState(2) == 0) && !(move->moveFlags & kMove_NoKickClip))
                AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_AirKick[std::min(GetState(2), uint8_t(1))][quadrant & 3], 0,
                                       false, -1, 0);
            *word |= kAirJump_Kicked;
        }

        // Falling long or fast enough: the fall state.
        if (!(move->moveFlags & kMove_NoAirControl)) {
            if (TimeInState(2) >= objects::g_characterMoveAirFallLongTimeMin.Get() ||
                -GetVelocity().y >= objects::g_characterMoveAirFallLongVelMin.Get()) {
                SetState(1, kState1_Fall);
                SetState(2, 1);
                *word |= kAirJump_Kicked;
                return false;
            }
        }
        if (!(move->moveFlags & kMove_NoStrafeTime) && TimeInState(2) <= tuning.airJumpStrafeTime)
            classBits |= kClass_StrafeJump;
        components::AnimComponent* anim = AnimOf(this);
        if (anim->IsDone(0, false))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Fall, 0, true, -1, 0);
        if (GetState(2) >= 1) {
            move->speedMaxXZ = tuning.airSpeedMaxDoublejump;
            move->accMaxXZ = tuning.airAccDoublejump;
        }
    } else if (step == kAirStep_Sprint) {
        if (FramesInState(2) == 0)
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_AirSprint, 0, true, -1, 0);
        GamePlayer& player = g_game->players[PlayerSlot()];
        if (!input->IsHeld(kAction_Sprint))
            return leaveToFall(kState1_Fall);
        player.meter = std::max(player.meter - objects::g_characterMoveAirSprintCost.Get() * msg.dt, 0.0f);
        player.flags |= GamePlayer::kFlag_MeterHold;
        if (player.meter == 0.0f)
            return leaveToFall(kState1_Fall);
        move->moveFlags &= ~kMove_AirSprint;
        move->speedMaxXZ = objects::g_characterMoveAirSprintSpeedMaxXZ.Get();
        move->accMaxXZ = objects::g_characterMoveAirSprintAccMaxXZ.Get();
    }

    // Class bit 7 marks a double (or later) jump.
    if (GetState(2) > 0)
        classBits |= kClass_ExtraJumped;
    else
        classBits &= ~kClass_ExtraJumped;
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

namespace {

// Layer 0 data of the ledge sidle (shared with the other spline states).
struct SidleData {
    uint8_t pad00[0x30];
    ape::world::ApeSplineInstance* spline;   // +0x30 the ledge
    ape::world::ApeSplineInstance* facing;   // +0x34 optional spline the character faces
    float t;                                 // +0x38
    uint8_t pad3C[0x1A];
    uint16_t flags;                          // +0x56
};
constexpr uint16_t kSidle_Reversed = 0x1000;    // the ledge runs against the character's right
constexpr uint16_t kSidle_ForwardOnly = 0x2000; // NOTE: name from use
constexpr uint64_t kClass_SidleFrame = 0x2 | 0x8;   // NOTE: bit 3 cleared again when the state ends
enum SidleStep { kSidle_Idle = 0, kSidle_MoveBack = 1, kSidle_MoveForward = 2, kSidle_Leave = 3 };
// Idle clips per layer 1 state (stride 5 words, 0x00ACA64C) and the move
// clips (slow back/forward, fast back/forward; 0x00ACB1AC).
// NOTE: only the first word of each 5-word record is used here; the table
// size is inferred (entry 9 is empty).
constexpr uint32_t kSidleIdleClips[9] = {0x73F0A2E7u, 0x958E3F7Du, 0x8C78FE81u, 0x8C78FE81u, 0xC0BAB718u,
                                         0xFE5F0ACFu, 0xA93B3A07u, 0xA0790879u, 0xA0790879u};
constexpr uint32_t kSidleMoveClips[4] = {0x328BFBB5u, 0x328BFBAFu, 0x184513AEu, 0x184513A8u};

} // namespace

// Sidling along a ledge spline: the stick (its share along the ledge, see
// Climb.Sidle.InputAngleLimit) moves the character by the move clip's root
// motion; the character's frame (handed to the physics component) spans the
// ledge across its collision width. An open end of the ledge lets go.
// @func 0x0015BC18 Character::HandleState43
bool Character::HandleState43(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* data = reinterpret_cast<SidleData*>(StateData(0));
    auto* halfWidth = reinterpret_cast<float*>(StateData(1));

    if (msg.type == StateMachine::kMsg_Exit) {
        classBits &= ~uint64_t(0x8);
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    ape::world::ApeSplineInstance* spline = data->spline;
    const ape::ApeSpline& path = spline->GetSplineDef()->m_spline;
    ape::Vec3 tangent{};
    spline->EvaluateTangent(data->t, tangent, false);
    const float along = input->move.x * tangent.x + input->move.y * tangent.y + input->move.z * tangent.z;
    const float* limit = objects::g_characterMoveClimbSidleInputAngleLimit.Get();
    const float angle = std::acos(std::min(std::fabs(along), 1.0f));
    const float off = std::clamp((angle - limit[0] * 0.017453292f) / ((limit[1] - limit[0]) * 0.017453292f), 0.0f, 1.0f);
    float stick = input->magnitude * (1.0f - off);
    int forward = along >= 0.0f ? 1 : 0;
    if ((data->flags & kSidle_ForwardOnly) && !forward) {
        stick = 0.0f;
        forward = 1;
    }

    components::AnimComponent* anim = AnimOf(this);
    const int step = GetState(2);
    if (step == kSidle_Idle) {
        if (FramesInState(0) == 0) {
            *halfWidth = std::min(physics->CollisionSize().x / path.GetLength(), 1.0f);
            const ape::Vec3& right = transform.xAxis;
            const bool reversed = tangent.x * right.x + tangent.y * right.y + tangent.z * right.z < 0.0f;
            data->flags = uint16_t((data->flags & ~kSidle_Reversed) | (reversed ? kSidle_Reversed : 0));
            footstepStep = 0;
        }
        if (stick >= tuning.climbJoyMin) {
            if ((forward && data->t < 1.0f) || (!forward && data->t > 0.0f)) {
                SetState(2, forward ? kSidle_MoveForward : kSidle_MoveBack);
                return false;
            }
            // At an end: an end without its closing flag lets go.
            physics::SplineSurface surface;
            surface.value_04 = -1.0f;
            surface.value_08 = -1.0f;
            physics::ReadSplineSurface(spline, &surface);
            const uint16_t closed = forward ? physics::SplineSurface::kFlag_A8EA59B2 : physics::SplineSurface::kFlag_A8EA59B1;
            if (!(surface.flags & closed)) {
                SetState(2, kSidle_Leave);
                return false;
            }
        }
        if (FramesInState(2) == 0) {
            const int pose = GetState(1);
            if (pose < 9)
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kSidleIdleClips[pose], 0, true, -1, 0);
        }
    } else if (step == kSidle_Leave) {
        physics->SetMovementMode(1);
        SetState(0, 0);
        return false;
    } else if (step == kSidle_MoveBack || step == kSidle_MoveForward) {
        if (stick < tuning.climbJoyMin || forward != step - 1) {
            SetState(2, kSidle_Idle);
            return false;
        }
        const float speed = (stick - tuning.climbJoyMin) / (1.0f - tuning.climbJoyMin) * tuning.climbSidleSpeedMax;
        const int fast = speed >= tuning.climbSidleSpeedHiMin ? 1 : 0;

        ape::Matrix34 rootMotion = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
        anim->LayerRootMotion(msg.dt, rootMotion, 0);
        const ape::Vec3& d = rootMotion.translation;
        float delta = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) / path.GetLength();
        if (GetState(2) == kSidle_MoveBack)
            delta = -delta;
        float t = data->t + delta;
        if (path.IsClosed()) {
            t += 1.0f;
            t -= std::trunc(t);
        }
        const float clamped = std::clamp(t, 0.0f, 1.0f);
        data->t = clamped;
        if (clamped != t) {
            SetState(2, kSidle_Idle);
            return false;
        }
        // Layer 2 data: the speed class the move clip was started for.
        auto* playedFast = reinterpret_cast<int32_t*>(StateData(2));
        if (FramesInState(2) == 0 || *playedFast != fast) {
            const int side = (GetState(2) - 1) ^ ((data->flags & kSidle_Reversed) ? 1 : 0);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kSidleMoveClips[fast * 2 + side], 0, true, -1, 0);
            *playedFast = fast;
        }
        anim->SetLayerSpeed(speed / (fast ? tuning.climbSidleAnimSpeedHi : tuning.climbSidleAnimSpeedLo), 0);
    }

    // The character's frame: x along the ledge across the collision width,
    // z away from the wall (towards the facing spline or the ledge's z).
    const float t = data->t;
    const float hi = std::clamp(t + *halfWidth, 0.0f, 1.0f);
    const float lo = std::clamp(t - *halfWidth, 0.0f, 1.0f);
    ape::Matrix34 frame{};
    if (std::fabs(hi - lo) >= 1e-4f) {
        ape::Vec3 pHi{}, pLo{};
        spline->EvaluatePosition(hi, pHi, false);
        spline->EvaluatePosition(lo, pLo, false);
        frame.xAxis = {pHi.x - pLo.x, pHi.y - pLo.y, pHi.z - pLo.z, 0.0f};
        const float f = (t - lo) / (hi - lo);
        frame.translation = {pLo.x + frame.xAxis.x * f, pLo.y + frame.xAxis.y * f, pLo.z + frame.xAxis.z * f, 0.0f};
    } else {
        spline->EvaluateTangent(t, frame.xAxis, false);
        spline->EvaluatePosition(t, frame.translation, false);
    }
    // z = x cross world up
    frame.zAxis = {-frame.xAxis.z, 0.0f, frame.xAxis.x, 0.0f};
    ape::Vec3 away = spline->GetWorld().zAxis;
    if (data->facing) {
        ape::Vec3 p{};
        data->facing->EvaluatePosition(t, p, false);
        away = {p.x - frame.translation.x, p.y - frame.translation.y, p.z - frame.translation.z, 0.0f};
    }
    if (frame.zAxis.x * away.x + frame.zAxis.y * away.y + frame.zAxis.z * away.z < 0.0f) {
        frame.xAxis = {-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, 0.0f};
        frame.zAxis = {-frame.zAxis.x, -frame.zAxis.y, -frame.zAxis.z, 0.0f};
    }
    const ape::Vec3& x = frame.xAxis;
    const ape::Vec3& z = frame.zAxis;
    frame.yAxis = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x, 0.0f};
    ape::Matrix34NormalizeAxes(frame);
    physics->field_60 = frame;
    classBits |= kClass_SidleFrame;
    return true;
}

namespace {

// Layer 1 data of the attack start: the target the attack is aimed at
// (holding a reference) and how many targets may still be picked.
struct AttackTargetData {
    ScriptedEntity* target;   // +0x00
    uint32_t maxPicks;        // +0x04 set to 1 on the first frame
    uint32_t picks;           // +0x08 targets dropped so far
};
// Layer 0 movement data the ground states share.
struct GroundMoveData {
    ape::Vec3 moveDir;        // +0x00 wanted movement direction
    ape::Vec3 faceDir;        // +0x10 wanted facing
    uint8_t pad20[0x24];
    float speedMax;           // +0x44
    uint8_t pad48[0x0C];
    uint32_t moveFlags2;      // +0x54
};

constexpr int kAbility_Attack11 = 15;
constexpr int kAbility_Jump11 = 3;
constexpr uint32_t kTargets_Attack = 0;
constexpr uint32_t kType_Attackable = 3;      // targets inside the attack angle
constexpr uint32_t kType_Lockable = 1;        // the target can hold the attack lock
constexpr uint32_t kType_Physical = 13;       // physical props
constexpr uint32_t kDefFlag_AttackProp = 1u << 26;   // NOTE: name from use
constexpr uint32_t kMove2_Jump11 = 0x20000000u;
constexpr uint32_t kMove2_Face11 = 0x40000000u;
// Physics input flags while the attack drives the velocity. NOTE: names guessed.
constexpr uint32_t kPhysInput_AnimVelocity = 0x04000000u;
constexpr uint32_t kPhysInput_ClearOnAnimVel = 0x08000000u;
// Attack request actions: went down sets the kind bits 29-31, held the
// held bits 26-28 (actions 4, 5, 6).
constexpr uint32_t kAction_Attack0 = 4;

// Builds the combat request word from the attack buttons (`full`: all
// three kinds, otherwise only the first one).
uint32_t AttackRequest(uint32_t state, const components::ControlComponent::Input* input, bool full)
{
    state &= 0x1FFFFFFFu;
    if (input->WentDown(kAction_Attack0))
        state |= 1u << 29;
    if (!full)
        return state;
    if (input->WentDown(kAction_Attack0 + 1))
        state |= 1u << 30;
    if (input->WentDown(kAction_Attack0 + 2))
        state |= 1u << 31;
    state &= ~(7u << 26);
    if (input->IsHeld(kAction_Attack0))
        state |= 1u << 26;
    if (input->IsHeld(kAction_Attack0 + 1))
        state |= 1u << 27;
    if (input->IsHeld(kAction_Attack0 + 2))
        state |= 1u << 28;
    return state;
}

} // namespace

// Attack start: picks a target in front (inside Move.Ground.Attack.AngleMax
// of the stick or facing direction), turns towards it, passes the attack
// buttons to the combat component and, for attacks with animation driven
// velocity / rotation, applies the attack layer's root motion.
// @func 0x0013C8C8 Character::HandleState11
bool Character::HandleState11(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& moveTuning = static_cast<const CharacterDef*>(def)->move;
    auto* move = reinterpret_cast<GroundMoveData*>(StateData(0));
    auto* data = reinterpret_cast<AttackTargetData*>(StateData(1));
    CombatComponent* combat = CombatOf(this);
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1 && data->target) {
            data->target->Release(false);
            data->target = nullptr;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const bool held14 = (combat->field_28 & CombatComponent::kWord_14) != 0;
    const auto* attack = static_cast<const CombatAttack*>(combat->field_88[0]);
    const float stick = input->magnitude;
    if (FramesInState(1) == 0)
        data->maxPicks = 1;

    // Drop a target that died or no longer allows it.
    if (ScriptedEntity* target = data->target) {
        if (!target->IsAlive() || target->IsDead() || (target->listener && !target->listener->AllowsInteraction())) {
            target->Release(false);
            data->target = nullptr;
            data->picks++;
        }
    }

    bool picked = false;
    if (!data->target && data->picks < data->maxPicks && !held14) {
        auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194());
        Entity* cand = targeting ? targeting->NextTarget(kTargets_Attack, nullptr) : nullptr;
        float angle = 0.0f;
        if (cand) {
            const ape::Matrix34 frame = targeting->AimFrame();
            const ape::Vec3 aim = cand->GetAimPoint();
            const float dx = aim.x - frame.translation.x, dz = aim.z - frame.translation.z;
            const float len = std::sqrt(dx * dx + dz * dz);
            if (len >= 1e-5f) {
                const ape::Vec3& dir = stick >= moveTuning.groundJoyMinTurn ? input->move : transform.zAxis;
                const float c = std::clamp((dir.x * dx + dir.z * dz) / len, -1.0f, 1.0f);
                angle = std::acos(c);
            }
        }
        bool lock = false;
        if (cand && cand->HasTypeBit(kType_Attackable) &&
            angle <= objects::g_characterMoveGroundAttackAngleMax.Get() * 0.017453292f)
            lock = true;
        else if (cand && cand->HasTypeBit(kType_Physical) &&
                 (static_cast<const PhysicalEntityDef*>(cand->def)->defFlags & kDefFlag_AttackProp) && attack &&
                 (attack->flags & CombatAttack::kFlag_FAAEB4A0))
            lock = true;
        if (lock) {
            auto* target = cand->HasTypeBit(kType_Lockable) ? static_cast<ScriptedEntity*>(cand) : nullptr;
            data->target = target;
            if (target) {
                target->AddRef();
                picked = true;
            }
        }
    }

    if (held14)
        classBits &= ~uint64_t(2);

    // Turn towards a newly picked target, or along the stick while a combo
    // or a steerable attack allows it.
    if (data->target && picked) {
        const ape::Vec3 aim = data->target->GetAimPoint();
        const ape::Vec3 d = {aim.x - Position().x, aim.y - Position().y, aim.z - Position().z, 0.0f};
        move->moveDir = d;
        move->faceDir = d;
    } else if (stick >= moveTuning.groundJoyMinTurn &&
               ((combat->field_28 & CombatComponent::kWord_Combo) ||
                (attack && (attack->flags & CombatAttack::kFlag_E481268B)) || held14)) {
        move->moveDir = input->move;
        move->faceDir = input->move;
    }

    // Attack buttons become the combat request (only the first kind while
    // the shooting component holds its aim).
    if (AbilityUsable(kAbility_Attack11)) {
        uint32_t& request = *static_cast<uint32_t*>(combat->DataBlockA());
        if (!shooting)
            request = AttackRequest(request, input, true);
        else if (shooting->aim.GetState(0) != 2)
            request = AttackRequest(request, input, !shooting->aiming);
    }

    if (attack && (attack->flags & (CombatAttack::kFlag_AnimVel | CombatAttack::kFlag_AnimRot))) {
        ape::Matrix34 rootMotion = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
        AnimOf(this)->LayerRootMotion(msg.dt, rootMotion, 0);
        if (attack->flags & CombatAttack::kFlag_AnimVel) {
            physics->input.flags = (physics->input.flags & ~kPhysInput_ClearOnAnimVel) | kPhysInput_AnimVelocity;
            const ape::Vec3& t = rootMotion.translation;
            if (t.x * t.x + t.y * t.y + t.z * t.z >= 1e-5f) {
                // Local velocity of the clip, with the fall gravity will add
                // this frame taken back out, turned into world space.
                const float inv = 1.0f / msg.dt;
                const float fall = 0.5f * std::fabs(physics->ScaledGravity().y) * msg.dt;
                const float lx = t.x * inv, ly = t.y * inv - fall, lz = t.z * inv;
                const ape::Matrix34& m = transform;
                physics->field_A0 = {m.xAxis.x * lx + m.yAxis.x * ly + m.zAxis.x * lz,
                                     m.xAxis.y * lx + m.yAxis.y * ly + m.zAxis.y * lz,
                                     m.xAxis.z * lx + m.yAxis.z * ly + m.zAxis.z * lz, 0.0f};
                physics->input.field_D8 = 10000.0f;
            }
        }
        if (attack->flags & CombatAttack::kFlag_AnimRot) {
            ape::Matrix34 turned = transform;
            ape::Matrix34PreMultiply(turned, rootMotion);
            move->moveFlags2 |= kMove2_Face11;
            move->moveDir = turned.zAxis;
        }
    } else if (held14) {
        move->speedMax = stick * stick * moveTuning.groundSpeedmaxDefault;
    }

    const bool jump = AbilityUsable(kAbility_Jump11) && input->WentDown(0);
    if (jump)
        move->moveFlags2 |= kMove2_Jump11;

    // After the first frame: leave once the attack is over, or when the
    // player moves or jumps while the attack lets go.
    if (FramesInState(1) != 0) {
        const uint32_t word = combat->field_28;
        bool leave = !(word & CombatComponent::kWord_Attacking);
        if (!leave && (word & CombatComponent::kWord_Free) && (stick >= moveTuning.groundJoyMinWalk || jump))
            leave = true;
        if (!leave && attack && attack->layer != 0)   // attacks on another layer end the state
            leave = true;
        if (leave) {
            SetState(1, 0);
            return false;
        }
    }
    skinMode = kSkin_Variant2;
    classBits |= kClass_StateBusy;
    return true;
}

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

// Layer 1 data of the glide state.
struct GlideStateData {
    ape::Matrix34 frame;    // +0x00 aim frame of the glide attack: camera (or body) rotation at the body centre
    float lastHeight;       // +0x40 height of the character last frame
    uint32_t flags;         // +0x44 kGlide_*
    Entity* glider;         // +0x48 the paraglider prop attached to the character
    uint32_t gliderClips[5];   // +0x4C kGliderClipSuffixes on the glider
    float glideTime;        // +0x60 time spent gliding (for the trophy)
};
constexpr uint32_t kGlide_Descending = 0x80000000u;   // the character has started to come down
constexpr uint32_t kGlide_LoopMask = 0x60000000u;     // loop clip playing (0 straight, 1 left, 2 right)
constexpr int kGlide_LoopShift = 29;

// Layer 0 data as the glide reads it.
struct GlideMoveData {
    ape::Vec3 stickDir;     // +0x00 stick direction in world space
    uint8_t pad10[0x14];
    float turn;             // +0x24 signed turn of the stick (radians)
    uint32_t moveFlags;     // +0x30
    uint8_t pad34[0x1C];
    float launchTimer;      // +0x50 see Character::Launch
};
constexpr uint32_t kMove_Launched = 0x40000000u;   // see kLaunch_Pending in CharacterMethods.cpp
constexpr uint32_t kMove_GlideAttack = 0x00000800u;   // NOTE: name from use
constexpr uint32_t kFall_NoAirJump = 0x80000000u;     // layer 1 word of the fall

// Glide steps (layer 2).
enum GlideStep : int { kGlideStep_Start = 0, kGlideStep_Loop = 1, kGlideStep_Exit = 2 };

constexpr uint64_t kClass_Gliding = 1ull << 20;
// NOTE: never set by the ported code; while set the glide neither ends on a
// timer / rise nor counts toward the trophy.
constexpr uint64_t kClass_GlideUnlimited = 1ull << 32;
constexpr int kAbility_GlideAttack = 82;              // NOTE: named from use (next to HoverAttack)
constexpr uint32_t kAction_GlideAttack = 4;
constexpr uint32_t kTypeBit_GlideTarget = 3;          // characters
constexpr uint32_t kTypeBit_PropObjectGlider = 70;    // PropObjectEntity
constexpr uint32_t kTrophy_Glide = 0x7D79456Du;
constexpr uint32_t kGliderExitScript = 0x6BCCB3E7u;   // NOTE: passed through Entity slot 32
constexpr uint32_t kGliderSpawnState = 0x04B6FB5Bu;   // anim script state of a new glider
constexpr uint32_t kClip_GlideStart = 0x9971E308u;
// Character loop clips (0x00ACB010): straight, left, right.
constexpr uint32_t kClip_GlideLoop[3] = {0xEC29B71Eu, 0x8898736Bu, 0x88987371u};
// Clip names of the glider ("<name>Glider" + suffix, table 0x00F649E4).
const char* const kGliderClipSuffixes[5] = {"_Glide_Loop", "_Glide_Loop_L", "_Glide_Loop_R", "_Glide_Start",
                                           "_Glide_Exit"};
enum { kGliderClip_Start = 3, kGliderClip_Exit = 4 };
constexpr int kExtra_ParagliderMonkey = 0;
constexpr int kExtra_ParagliderCamo = 1;
constexpr uint8_t kExtra_On = 0x02;
// CameraSettings::overrideMask: interp, gimbalRadius and the four heading fields.
constexpr uint32_t kGlideCameraFields = 0x03C00021u;

} // namespace

// @func 0x0014DE88 Character::HandleState30
// The glide (layer 1 state 5). On entry a paraglider prop ("<name>Glider",
// for Sly the Monkey / Camo extra when switched on) is spawned and attached,
// the default camera is pulled out and the targeting component aims from the
// glide frame. Step 0 plays the start clip, step 1 loops (left / right clips
// when the stick turns) until the glide button is let go, the time limit
// runs out or the character stops sinking; step 2 hands over to the fall.
// With the glide attack ability the nearest character in range is shown an
// arc and the attack button launches the character at it.
bool Character::HandleState30(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* move = reinterpret_cast<GlideMoveData*>(StateData(0));
    auto* data = reinterpret_cast<GlideStateData*>(StateData(1));
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194());
    GameCamera* camera = g_game->camera;

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1)
            return true;
        if (Entity* glider = data->glider) {
            // Leave the glider where the character is and let it fold up.
            DetachChild(glider);
            glider->SetTransform(transform);
            glider->SetTimeScale(kGliderExitScript, true);
            glider->PlayClipByHash(1.0f, 0.25f, 0.0f, data->gliderClips[kGliderClip_Exit], 0, false);
            glider->Release(false);
            data->glider = nullptr;
        }
        if ((classBits & kClass_Player) && camera && camera->HasMode(cameraMode)) {
            cameraMode->RemoveOverride(&cameraSettings);
            cameraMode = nullptr;
        }
        if (targeting) {
            targeting->SetRange(0, nullptr, false);
            targeting->frame = nullptr;
        }
        classBits &= ~kClass_Gliding;
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // The attack aims from the camera when it follows the player, otherwise
    // along the body.
    {
        const ape::Matrix34* rotation = &transform;
        if ((classBits & kClass_Player) && camera) {
            camera::CameraMode* top = camera->TopMode();
            if (top && top->GetType() == camera::kCamMode_Default)
                rotation = &camera->transform;
        }
        ape::Matrix34FromRotationTranslation(data->frame, *rotation, physics->BodyCenter());
    }

    switch (GetState(2)) {
    case kGlideStep_Start: {
        if (FramesInState(2) == 0) {
            if (CombatComponent* combat = CombatOf(this))
                combat->ResetState();

            // The glider prop and its clips.
            const auto* charDef = static_cast<const CharacterDef*>(def);
            const char* skin = "";
            if ((classBits & kClass_Player) && ape::StrCaseCompare(charDef->animPrefix, "Sly") == 0) {
                const game::PlayerProgress& progress = game::ProfileProgress(g_game->players[PlayerSlot()].index);
                if (progress.extraStates[kExtra_ParagliderCamo] & kExtra_On)
                    skin = "Camo";
                else if (progress.extraStates[kExtra_ParagliderMonkey] & kExtra_On)
                    skin = "Monkey";
            }
            const char* defName = ape::TempFormat("%sGlider%s", charDef->animPrefix, skin);
            const char* clipPrefix = ape::TempFormat("%sGlider", charDef->animPrefix);
            if (EntityDef* gliderDef = FindEntityDef(ape::HashNameNoCase(defName))) {
                EntityPlacement placement(ape::TempFormat("%s_Glider", GetDebugName()), gliderDef, nullptr, transform,
                                          {1.0f, 1.0f, 1.0f, 0.0f}, true, false, 0);
                data->glider = SpawnFromDef(gliderDef, placement);
                if (Entity* glider = data->glider) {
                    for (int i = 0; i < 5; ++i)
                        data->gliderClips[i] = ape::HashNameNoCase(ape::TempFormat("%s%s", clipPrefix, kGliderClipSuffixes[i]));
                    EntityChildLink link;
                    link.offset = {0.0f, 0.0f, 0.0f, 0.0f};
                    link.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
                    link.child = glider;
                    AttachChild(link);
                    if (glider->animController)
                        static_cast<anim::AnimController*>(glider->animController)->flags &=
                            uint16_t(~anim::AnimController::kFlag_DistanceLod);
                    glider->PlayClipByHash(1.0f, 0.0f, 0.0f, data->gliderClips[kGliderClip_Start], 0, false);
                    ++glider->interactionCount;
                    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(glider->GetAnimScript()))
                        script->SetStateAndUpdate(kGliderSpawnState);
                }
            }
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_GlideStart, 0, false, -1, 0);

            // Pull the default camera out to the glide radius.
            if ((classBits & kClass_Player) && camera) {
                camera::CameraMode* top = camera->TopMode();
                if (top && top->GetType() == camera::kCamMode_Default) {
                    auto* mode = static_cast<camera::DefaultCameraMode*>(top);
                    const float radius = objects::g_characterMoveAirGlideCameraRadius.Get();
                    if (mode->targetSettings.gimbalRadius < radius) {
                        cameraMode = mode;
                        cameraSettings.gimbalRadius = radius;
                        cameraSettings.interp = objects::g_characterMoveAirGlideCameraInterp.Get();
                        cameraSettings.headingLowSpeed = 0.0f;
                        cameraSettings.headingHighSpeed = 1.0f;
                        cameraSettings.headingLowSpeedInterp = objects::g_characterMoveAirGlideCameraHeadingInterp.Get();
                        cameraSettings.headingHighSpeedInterp = cameraSettings.headingLowSpeedInterp;
                        cameraSettings.overrideMask = kGlideCameraFields;
                        cameraMode->PushOverride(&cameraSettings, true);
                    }
                }
            }
            classBits |= kClass_Gliding;

            // Glide attack targets: AttackTgtParams = (radius, angle, value14).
            if (targeting) {
                const float* params = objects::g_characterMoveAirGlideAttackTgtParams.Get();
                const float heights[2] = {-FLT_MAX, FLT_MAX};
                const components::TargetingRange range(1, params[0], params[1], heights, params[2]);
                targeting->frame = &data->frame;
                targeting->SetRange(0, &range, true);
            }
            data->lastHeight = transform.translation.y;
        }
        // Loop once the start clip is over (or after StartTimeMax when set).
        const float startMax = objects::g_characterMoveAirGlideStartTimeMax.Get();
        if (AnimOf(this)->IsDone(0, false) || (startMax >= 0.0f && TimeInState(2) >= startMax)) {
            SetState(2, kGlideStep_Loop);
            return false;
        }
        break;
    }

    case kGlideStep_Loop: {
        if (AbilityUsable(kAbility_GlideAttack)) {
            // First character the targeting offers.
            Entity* target = nullptr;
            if (targeting) {
                for (Entity* cand = targeting->NextTarget(0, nullptr); cand; cand = targeting->NextTarget(0, cand)) {
                    if (cand->HasTypeBit(kTypeBit_GlideTarget)) {
                        target = cand;
                        break;
                    }
                }
            }
            if (target) {
                const float speed = objects::g_characterMoveAirGlideAttackVel.Get();
                const ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};
                const LaunchAtSpeedQuery launch(physics->BodyCenter(), kZero, target->GetAimPoint(), kZero, speed,
                                                physics->ScaledGravity().y, 7, false);
                ape::Vec3 direction;
                float flightTime = 0.0f;
                if (!LaunchAtSpeed(launch, direction, flightTime)) {
                    target = nullptr;
                } else {
                    const ape::Vec3 velocity{direction.x * speed, direction.y * speed, direction.z * speed, 0.0f};
                    // Show the flight as the aim arc.
                    TrajectoryQuery trace;
                    trace.from = launch.from;
                    trace.velocity = velocity;
                    trace.gravity = {0.0f, launch.gravity, 0.0f, 0.0f};
                    trace.maxTime = flightTime;
                    trace.timeStep = 0.1f;
                    trace.preview = aimArcObject;
                    trace.skipCast = true;
                    trace.capLength = objects::g_characterSuperSpireArcNearClip.Get();
                    TrajectoryResult result;
                    TraceTrajectory(result, trace);

                    CombatComponent* combat = CombatOf(this);
                    if (input->WentDown(kAction_GlideAttack) && combat) {
                        const auto* charDef = static_cast<const CharacterDef*>(def);
                        CombatAttack* const* found = components::CombatAttacks().Find(
                            ape::HashNameNoCase(ape::TempFormat("%s_Attack_Glide", charDef->name)));
                        if (CombatAttack* attack = found ? *found : nullptr) {
                            // Throw the character at the target with the glide attack queued.
                            combat->ResetState();
                            combat->state = (combat->state & ~kCombatRequest_Mask) | kCombatRequest_Attack;
                            combat->queuedAttack = attack;
                            physics->SetSteering(velocity, true);
                            ape::Quat facing;
                            ape::QuatFromMatrix34(facing, transform);
                            physics->field_50 = facing;
                            SetState(1, 3);
                            move->launchTimer = -1.0f;
                            move->moveFlags |= kMove_Launched | kMove_GlideAttack;
                            return true;
                        }
                    }
                }
            }
            if (aimArcObject)
                aimArcObject->SetVisible(target != nullptr, false);
        }

        // Keep gliding while the button is held, the time limit is not reached
        // and the character keeps sinking faster than YVelMax.
        bool keep = input->IsHeld(kAction_Glide);
        if (keep) {
            const float timeMax = objects::g_characterMoveAirGlideTimeMax.Get();
            if (timeMax >= 0.0f && TimeInState(2) >= timeMax)
                keep = false;
        }
        if (keep && !(classBits & kClass_GlideUnlimited) && objects::g_characterMoveAirGlideGravityScalar.Get() >= 0.0f) {
            const float rise = transform.translation.y - data->lastHeight;
            if (rise > objects::g_characterMoveAirGlideYVelMax.Get() * msg.dt)
                keep = false;
        }
        if (!keep) {
            SetState(2, kGlideStep_Exit);
            return false;
        }

        // Lean into turns.
        int loop = 0;
        if (std::fabs(move->turn) >= objects::g_characterMoveAirGlideTurnAngleMin.Get() * 0.017453292f)
            loop = move->turn >= 0.0f ? 2 : 1;
        const int playing = int((data->flags & kGlide_LoopMask) >> kGlide_LoopShift);
        if (AnimOf(this)->IsDone(0, false) || loop != playing) {
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_GlideLoop[loop], 0, true, -1, 0);
            if (data->glider)
                data->glider->PlayClipByHash(1.0f, 0.25f, 0.0f, data->gliderClips[loop], 0, true);
            data->flags = (data->flags & ~kGlide_LoopMask) | (uint32_t(loop) << kGlide_LoopShift);
        }
        break;
    }

    case kGlideStep_Exit:
        SetState(1, kState1_Fall);
        *reinterpret_cast<uint32_t*>(StateData(1)) |= kFall_NoAirJump;
        move->moveFlags &= ~kMove_CanGlide;
        return false;

    default:
        break;
    }

    // Every step: the trophy timer, the slow descent once sinking and the
    // stick direction falling back to the facing without input.
    data->glideTime = (classBits & kClass_GlideUnlimited) ? 0.0f : data->glideTime + msg.dt;
    if (objects::g_characterMoveAirGlideAwardTime.Get() <= data->glideTime)
        AwardTrophyByName(kTrophy_Glide);
    if (GetVelocity().y <= 0.0f)
        data->flags |= kGlide_Descending;
    if (data->flags & kGlide_Descending) {
        physics->gravityFactor = objects::g_characterMoveAirGlideGravityScalar.Get();
        physics->input.airFrictionY = objects::g_characterMoveAirGlideAirFrictionY.Get();
    }
    classBits &= ~kClass_Bit1;
    if (data->glider && data->glider->HasTypeBit(kTypeBit_PropObjectGlider))
        static_cast<PropObjectEntity*>(data->glider)->age = 0.0f;
    if (input->magnitude < objects::g_characterMoveAirTurnJoyMin.Get()) {
        move->stickDir.x = transform.zAxis.x;
        move->stickDir.y = transform.zAxis.y;
        move->stickDir.z = transform.zAxis.z;
    }
    data->lastHeight = transform.translation.y;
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

namespace {

// Climb move sub-states (layer 2 of kClimb_Move): one block of eight per
// phase, indexed by the stick octant (WallClimbComponent::StickOctant).
constexpr int kClimbMove_Start = 0;
constexpr int kClimbMove_Loop = 8;
constexpr int kClimbMove_LoopFast = 16;
constexpr int kClimbMove_Stop = 24;
constexpr int kClimbMove_StopFast = 32;

// Clip tables (0x00ACB230 / 0x00ACB250 / 0x00ACB2D0), zero = no clip.
constexpr uint32_t kClimbStartClips[8] = {0, 0, 0x3097850Bu, 0, 0, 0, 0x3CD523BEu, 0};
constexpr uint32_t kClimbLoopClips[2][8] = {
    {0x8064F46Cu, 0x303C18AAu, 0x30924525u, 0xE0F20943u, 0x0DBF4833u, 0x217823FAu, 0x3CCFE3D8u, 0x348B0BB3u},
    {0x5AC5BC4Fu, 0xF2E4670Du, 0x48884BC8u, 0x9C9CFE66u, 0xC0403156u, 0x579F2E5Du, 0xC043ACBBu, 0xCE0494D6u},
};
constexpr uint32_t kClimbStopClips[2][8] = {
    {0x95EBF7C6u, 0x890D31C8u, 0x38DE14EDu, 0xC25D130Fu, 0xF0E8261Fu, 0x1F9CCC78u, 0xFA2516DAu, 0x1581729Fu},
    {0x76181A83u, 0xC1257E05u, 0xCB94E0EAu, 0x272DA08Cu, 0x94083F9Cu, 0xF76ADCB5u, 0x470B1897u, 0x46B4EC1Cu},
};

// Unit stick direction of each octant (x right, y = stick z).
constexpr float kDiag = 0.70710677f;
constexpr float kOctantDirs[8][2] = {
    {0.0f, -1.0f}, {kDiag, -kDiag}, {1.0f, 0.0f}, {kDiag, kDiag},
    {0.0f, 1.0f}, {-kDiag, kDiag}, {-1.0f, 0.0f}, {-kDiag, -kDiag},
};

// Drops the components of a stick direction that point into closed (or
// touching) directions, as UpdateClimbTransitions does.
void ClipClimbDirection(float dir[2], const bool open[4], const bool contact[4])
{
    if (!open[0] || contact[0])
        dir[1] = std::max(dir[1], 0.0f);
    if (!open[1] || contact[1])
        dir[0] = std::min(dir[0], 0.0f);
    if (!open[2] || contact[2])
        dir[1] = std::min(dir[1], 0.0f);
    if (!open[3] || contact[3])
        dir[0] = std::max(dir[0], 0.0f);
}

} // namespace

// @func 0x00160E98 Character::HandleState50
// Climb step "move": start clip, looping walk (slow or fast) and stop clip,
// one variant per stick octant.
bool Character::HandleState50(const StateMessage& msg)
{
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    const int sub = GetState(2);
    if (sub < 0 || sub >= kClimbMove_StopFast + 8)
        return true;
    if (!climb->RefreshClimbFrame(msg.dt)) {
        EnterAirState();
        return false;
    }
    const float low = components::g_characterWallClimbStickThresholdLow.Get();
    const float high = components::g_characterWallClimbStickThresholdHigh.Get();
    const bool* contact = climb->quadrantContacts;
    bool open[4] = {};

    if (sub < kClimbMove_Loop) {
        // Start: play the start clip if the octant has one, then loop.
        const bool fast = input->magnitude >= high;
        const int octant = sub;
        ProbeOpenDirections(climb, open);
        const int loop = (fast ? kClimbMove_LoopFast : kClimbMove_Loop) + octant;
        if (FramesInState(2) == 0) {
            if (!kClimbStartClips[octant]) {
                SetState(2, loop);
                return false;
            }
            PlayClimbClip(this, kClimbStartClips[octant]);
        } else if (AnimOf(this)->IsDone(0, false)) {
            SetState(2, loop);
            return false;
        }
        ApplyClimbRootMotion(open, msg.dt);
        return true;
    }

    if (sub >= kClimbMove_Stop) {
        // Stop: play the stop clip, idle when it ends; the stick may restart.
        const bool fastStop = sub >= kClimbMove_StopFast;
        const int octant = sub - (fastStop ? kClimbMove_StopFast : kClimbMove_Stop);
        ProbeOpenDirections(climb, open);
        if (FramesInState(2) == 0) {
            PlayClimbClip(this, kClimbStopClips[fastStop][octant]);
        } else if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, kClimb_Idle);
            return false;
        }
        if (UpdateClimbTransitions(open))
            return false;
        ApplyClimbRootMotion(open, msg.dt);
        float dir[2] = {input->stick.x, input->stick.z};
        ClipClimbDirection(dir, open, contact);
        if (dir[0] * dir[0] + dir[1] * dir[1] > low * low && FramesInState(2) != 0) {
            const bool fast = input->magnitude >= high;
            const int next = components::WallClimbComponent::StickOctant(dir);
            SetState(2, ((fast ? kClimbMove_LoopFast : kClimbMove_Loop) + next) & 0xFF);
            return false;
        }
        return true;
    }

    // Loop: keep stepping while the stick holds the step's direction.
    const bool fastLoop = sub >= kClimbMove_LoopFast;
    const int octant = sub - (fastLoop ? kClimbMove_LoopFast : kClimbMove_Loop);
    const bool fastNow = input->magnitude >= high;
    float dir[2] = {0.0f, 0.0f};
    float held[2] = {0.0f, 0.0f};   // direction that keeps the current loop
    ProbeOpenDirections(climb, open);
    if (FramesInState(2) == 0) {
        AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClimbLoopClips[fastLoop][octant], 0, true, -1, 0);
    } else if (AnimOf(this)->IsDone(0, true) || (!fastLoop && fastNow)) {
        // A cycle ended (or the stick asks for the fast loop): re-read the stick.
        dir[0] = input->stick.x;
        dir[1] = input->stick.z;
        held[0] = held[1] = 999.0f;
        AnimOf(this)->ResetLoops(0);
    } else {
        // Mid-cycle: keep going in the octant's direction unless blocked.
        dir[0] = held[0] = kOctantDirs[octant][0];
        dir[1] = held[1] = kOctantDirs[octant][1];
    }
    if (UpdateClimbTransitions(open))
        return false;
    ApplyClimbRootMotion(open, msg.dt);
    ClipClimbDirection(dir, open, contact);
    if (std::fabs(dir[0] - held[0]) < 0.1f && std::fabs(dir[1] - held[1]) < 0.1f)
        return true;
    const float lengthSq = dir[0] * dir[0] + dir[1] * dir[1];
    if (lengthSq < low * low) {
        SetState(2, ((fastLoop ? kClimbMove_StopFast : kClimbMove_Stop) + octant) & 0xFF);
        return false;
    }
    const bool fast = lengthSq >= high * high;
    const int next = ((fast ? kClimbMove_LoopFast : kClimbMove_Loop) +
                      components::WallClimbComponent::StickOctant(dir)) & 0xFF;
    if (next == GetState(2))
        return true;
    SetState(2, next);
    return false;
}

namespace {

constexpr int kClimb_RoundCorner = 4;     // layer 1 step entered from the corner lean
constexpr uint32_t kAction_ClimbRoundCorner = 0;   // NOTE: action name from use

// Corner sub-states (layer 2 of kClimb_Corner): lean in, hold, lean back;
// 0-2 for the corner on the left (stick -x), 3-5 on the right.
enum ClimbCornerPhase : int {
    kCorner_LeanLeft = 0, kCorner_HoldLeft = 1, kCorner_BackLeft = 2,
    kCorner_LeanRight = 3, kCorner_HoldRight = 4, kCorner_BackRight = 5,
};

// -1 / 0 / +1 for the stick pushed left / centred / right.
int StickSide(const components::ControlComponent::Input* input)
{
    const float low = components::g_characterWallClimbStickThresholdLow.Get();
    if (input->stick.x < -low)
        return -1;
    return input->stick.x > low ? 1 : 0;
}

} // namespace

// @func 0x00161D88 Character::HandleState51
// Climb step "corner": lean towards an outside corner while the stick pushes
// into it; the round-corner action takes it, letting go leans back.
bool Character::HandleState51(const StateMessage& msg)
{
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    const int phase = GetState(2);
    if (phase < kCorner_LeanLeft || phase > kCorner_BackRight)
        return true;
    if (!climb->RefreshClimbFrame(msg.dt)) {
        EnterAirState();
        return false;
    }
    const bool left = phase < kCorner_LeanRight;

    if (phase == kCorner_BackLeft || phase == kCorner_BackRight) {
        if (FramesInState(2) == 0) {
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, left ? 0x9D1EFB08u : 0x3FBC7613u, 0, true, -1, 0);
            return true;
        }
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, kClimb_Idle);
            return false;
        }
        bool open[4] = {};
        ProbeOpenDirections(climb, open);
        return !UpdateClimbTransitions(open);
    }

    const int side = StickSide(input);
    const bool lean = phase == kCorner_LeanLeft || phase == kCorner_LeanRight;
    if (FramesInState(2) == 0) {
        if (lean)
            PlayClimbClip(this, left ? 0xD2145B4Fu : 0x433F3F9Au);
        else
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, left ? 0xA4E4250Cu : 0xF7F6DD97u, 0, true, -1, 0);
        return true;
    }
    if (input->IsHeld(kAction_ClimbRoundCorner)) {
        SetState(1, kClimb_RoundCorner);
        SetState(2, left ? 0 : 4);
        return false;
    }
    const bool pushing = left ? side == -1 : side == 1;
    if (!pushing) {
        SetState(2, left ? kCorner_BackLeft : kCorner_BackRight);
        return false;
    }
    if (!lean || !AnimOf(this)->IsDone(0, false))
        return true;
    SetState(2, left ? kCorner_HoldLeft : kCorner_HoldRight);
    return false;
}

// @func 0x00162A80 Character::HandleState52
// Climb step "round corner": the body follows a Bezier from the wall frame
// to the wall found round the corner, then lands, settles and idles.
// Sub-states (layer 2): 0-3 round to the left (corner side 3), 4-7 to the
// right (side 1): start, travel, land, settle.
bool Character::HandleState52(const StateMessage& msg)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    const int sub = GetState(2);
    if (sub < 0 || sub > 7)
        return true;
    const bool left = sub < 4;
    const int phase = sub & 3;
    const float dt = msg.dt;

    switch (phase) {
    case 0: {
        // Start: find the wall round the corner and lay out the curve.
        if (!climb->RefreshClimbFrame(dt)) {
            EnterAirState();
            return false;
        }
        climbCornerLanding = false;
        if (!climb->FindCornerWall(left ? 3 : 1, 2.0f, 10.0f, &climb->field_130, nullptr)) {
            EnterAirState();
            return false;
        }
        climb->climbFrame = transform;
        const ape::Matrix34& frame = climb->climbFrame;
        auto offset = [](const ape::Vec3& p, const ape::Vec3& a, float sa, const ape::Vec3& b, float sb) {
            return ape::Vec3{p.x + a.x * sa + b.x * sb, p.y + a.y * sa + b.y * sb, p.z + a.z * sa + b.z * sb, 0.0f};
        };
        // Start and end half a unit off the walls, controls pulled up and out.
        climb->field_110 = offset(frame.translation, frame.zAxis, -0.5f, frame.zAxis, 0.0f);
        climb->field_130 = offset(climb->field_130, frame.zAxis, -0.5f, frame.zAxis, 0.0f);
        climb->field_120 = offset(climb->field_110, frame.yAxis, 3.0f, frame.zAxis, -1.0f);
        climb->field_140 = offset(climb->field_130, frame.yAxis, 0.2f, frame.zAxis, -1.0f);
        const float dx = climb->field_130.x - climb->field_110.x;
        const float dy = climb->field_130.y - climb->field_110.y;
        const float dz = climb->field_130.z - climb->field_110.z;
        // Travel time: distance at 10 units/s, kept within 0.8..2 s.
        const float duration = std::max(std::max(std::min(std::sqrt(dx * dx + dy * dy + dz * dz) / 10.0f, 2.0f), 0.8f), 0.01f);
        climbCornerRate = 1.0f / duration;
        climbCornerT = 0.0f;
        AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, left ? 0x996B6C32u : 0xD6D0CFB8u, 0, true, -1, 0);
        SetState(2, left ? 1 : 5);
        return false;
    }

    case 1: {
        auto landingClip = [&] {
            PlayClimbClip(this, left ? 0xDBA52BFBu : 0xE5E23FB5u);
            climbCornerLanding = true;
        };
        if (climbCornerT >= 1.0f) {
            if (!climbCornerLanding)
                landingClip();
            physics->SetVelocity(ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f}, dt);
            SetState(2, left ? 2 : 6);
            return false;
        }
        if (AnimOf(this)->IsDone(0, false)) {
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, left ? 0xDBA560B4u : 0xE5E2746Eu, 0, true, -1, 0);
        } else {
            // Close to the end (on the ground plane): start the landing.
            const float dx = climb->field_130.x - transform.translation.x;
            const float dz = climb->field_130.z - transform.translation.z;
            if (std::sqrt(dx * dx + dz * dz) <= 1.5f && !climbCornerLanding)
                landingClip();
        }
        ape::Vec3 point;
        levels::EvalBezier(climbCornerT, point, climb->field_110, climb->field_120, climb->field_130, climb->field_140);
        climb->climbFrame.translation.x = point.x;
        climb->climbFrame.translation.y = point.y;
        climb->climbFrame.translation.z = point.z;
        physics->field_60 = climb->climbFrame;
        climbCornerT = std::clamp(climbCornerT + climbCornerRate * dt, 0.0f, 1.0f);
        return true;
    }

    case 2:
        if (!climb->RefreshClimbFrame(dt)) {
            EnterAirState();
            return false;
        }
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(2, left ? 3 : 7);
            return false;
        }
        physics->velocity = {0.0f, 0.0f, 0.0f, 0.0f};
        return true;

    default: {
        if (!climb->RefreshClimbFrame(dt)) {
            EnterAirState();
            return false;
        }
        physics->velocity = {0.0f, 0.0f, 0.0f, 0.0f};
        if (FramesInState(2) == 0) {
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, left ? 0x7A17F157u : 0x112A185Du, 0, true, -1, 0);
        } else if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, kClimb_Idle);
            return false;
        }
        bool open[4] = {};
        ProbeOpenDirections(climb, open);
        return !UpdateClimbTransitions(open);
    }
    }
}

namespace {

constexpr uint32_t kFxMode_ClimbSlide = 8;          // NOTE: the FX mode played while sliding
constexpr uint32_t kScript_ClimbSlide = 0xB6AA8CF4u;
constexpr uint32_t kVar_ClimbSlideSurface = 0xBC55788Du;

// TODO(0x002CF5C0 WallClimbComponent::PushSlideContacts): shoves the bodies
// the box phantom touches below the sliding character (excluding the
// ignored list, which it extends) and rumbles. Havok phantom query, not
// ported yet (components area).
void PushSlideContacts(components::WallClimbComponent* climb, float dt)
{
    (void)climb;
    (void)dt;
}

void EndClimbScript(ape::ApeAnimScriptInstance*& script)
{
    if (!script)
        return;
    script->SetState(kScriptState_End);
    script->SetRemoveWhenFinished(true);
    script = nullptr;
}

} // namespace

// @func 0x00163950 Character::HandleState53
// Climb step "slide down": while the jump action stays held and the way
// down is open, the character slides down the wall, accelerating
// (WallClimbComponent value50 start speed, value58 acceleration, value54
// top speed); sub-states (layer 2): 0 start, 1 slide loop, 2 stop.
bool Character::HandleState53(const StateMessage& msg)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    auto* data = reinterpret_cast<ClimbStateData*>(StateData(0));

    if (msg.type == gameplay::StateMachine::kMsg_Exit) {
        if (msg.layer <= 1) {
            EntityComponent* fx = GetComponent(kComp_17);
            if (fx && FxCurrentMode(fx) == kFxMode_ClimbSlide)
                FxSetMode(fx, 0);
            EndClimbScript(data->script);
        }
        return true;
    }
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    const float dt = msg.dt;
    const int sub = GetState(2);
    if (sub < 0 || sub > 2)
        return true;
    if (!climb->RefreshClimbFrame(dt)) {
        EnterAirState();
        return false;
    }
    // Slides the body frame down the wall at the current speed.
    auto slide = [&] {
        climbSlideSpeed = std::min(climbSlideSpeed + climb->value58 * dt, climb->value54);
        ape::Matrix34& frame = physics->field_60;
        const float step = climbSlideSpeed * dt;
        frame.translation.x -= frame.yAxis.x * step;
        frame.translation.y -= frame.yAxis.y * step;
        frame.translation.z -= frame.yAxis.z * step;
    };
    const bool* contact = climb->quadrantContacts;
    bool open[4] = {};

    if (sub == 2) {
        if (FramesInState(2) == 0) {
            PlayClimbClip(this, 0x3C723353u);
            EndClimbScript(data->script);
        } else if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, kClimb_Idle);
            return false;
        }
        ProbeOpenDirections(climb, open);
        return !UpdateClimbTransitions(open);
    }

    if (sub == 1)
        PushSlideContacts(climb, dt);
    ProbeOpenDirections(climb, open);
    if (FramesInState(2) == 0) {
        if (sub == 1) {
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, 0x3C472164u, 0, true, -1, 0);
            slide();
            return true;
        }
        climbSlideSpeed = climb->value50;
        PlayClimbClip(this, 0x4D01C182u);
        if (EntityComponent* fx = GetComponent(kComp_17))
            FxSetMode(fx, kFxMode_ClimbSlide);
        if (!data->script) {
            data->script = StartScript(kScript_ClimbSlide, 0, false);
            if (ape::ApeAnimScriptInstance* script = data->script) {
                script->SetRemoveWhenFinished(false);
                ape::ApeAnimScriptVar* var = script->FindVar(kVar_ClimbSlideSurface);
                if (var && var->GetType() == ape::AnimScriptVarType::Int)
                    static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(climb->wallSurface);
                ape::ApeAnimScriptInstance::Register(script);
            }
        }
        PushSlideContacts(climb, dt);
        slide();
        return true;
    }

    // Keep sliding while the jump action is held, the way down is open and
    // the feet have not met anything below (after a moment in the step).
    const bool landed = contact[2] && TimeInState(2) > 0.1f;
    if (!input->IsHeld(kAction_ClimbJump) || !open[2] || landed) {
        SetState(2, 2);
        return false;
    }
    if (sub == 0) {
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(2, 1);
            return false;
        }
        PushSlideContacts(climb, dt);
    }
    slide();
    return true;
}

namespace {

// Layer 1 data of the pounce, filled in by whoever starts it.
struct PounceStateData {
    ape::Vec3 start;        // +0x00 where the leap started
    Entity* target;         // +0x10 the pounced entity (one reference held)
    uint32_t attackName;    // +0x14 the attack made on landing (attack registry hash)
    float t;                // +0x18 progress along the leap curve
    float rate;             // +0x1C 1 / leap time
    float meter;            // +0x20 the player's power, held through the pounce
};
constexpr uint32_t kClip_PounceLeap = 0x1ED4A889u;

} // namespace

// @func 0x0014FAD0 Character::HandleState32
// Pounce: a leap along a Bezier curve from the start point onto a target
// entity (Entity.Character.Pounce.* tunings), then the landing attack.
// Sub-states (layer 2): 0 set up, 1 leap, 2 attack.
bool Character::HandleState32(const StateMessage& msg)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* data = reinterpret_cast<PounceStateData*>(StateData(1));
    GamePlayer& player = g_game->players[PlayerSlot()];
    GameCamera* camera = g_game->camera;

    if (msg.type == gameplay::StateMachine::kMsg_Enter) {
        if (msg.layer <= 1 && camera) {
            camera::CameraMode* top = camera->TopMode();
            if (top && top->GetType() == camera::kCamMode_Default) {
                cameraMode = static_cast<camera::DefaultCameraMode*>(top);
                cameraSettings.fov = objects::g_characterPounceFOV.Get();
                cameraSettings.fovInterp = objects::g_characterPounceFOVInterp.Get();
                cameraSettings.overrideMask = 0x6;   // fovInterp, fov
                cameraMode->PushOverride(&cameraSettings, false);
            }
        }
        return true;
    }
    if (msg.type == gameplay::StateMachine::kMsg_Exit) {
        if (msg.layer <= 1) {
            if (camera && camera->HasMode(cameraMode)) {
                cameraMode->RemoveOverride(&cameraSettings);
                cameraMode = nullptr;
            }
            data->target->Release(false);
            data->target = nullptr;
        }
        return true;
    }
    if (msg.type != gameplay::StateMachine::kMsg_Update)
        return true;

    const float dt = msg.dt;
    const int sub = GetState(2);
    if (sub < 0 || sub > 2)
        return true;
    if (!(data->target->flags & kEnt_Alive)) {
        SetState(1, 0);
        return false;
    }
    classBits |= kClass_Bit1;
    player.HoldMeter(data->meter);
    const ape::Vec3 zero = {0.0f, 0.0f, 0.0f, 0.0f};

    if (sub == 0) {
        data->target->interactionCount++;
        data->start = transform.translation;
        if (physics->MovementMode() != components::PhysicsMovementMode(2))
            physics->SetMovementMode(2);
        physics->input.flags |= 0x40000000u;   // NOTE: meaning unknown
        const ape::Vec3 aim = data->target->GetAimPoint();
        const float dx = aim.x - data->start.x, dy = aim.y - data->start.y, dz = aim.z - data->start.z;
        skinMode = kSkin_Variant2;
        // Leap time: distance at the pounce speed, within TimeMin..TimeMax.
        float time = std::sqrt(dx * dx + dy * dy + dz * dz) / std::max(objects::g_characterPounceVelocity.Get(), 0.01f);
        time = std::max(std::max(std::min(time, objects::g_characterPounceTimeMax.Get()), objects::g_characterPounceTimeMin.Get()), 0.01f);
        data->rate = 1.0f / time;
        StartScriptByName(ape::TempFormat("%s_OnPounce", static_cast<const CharacterDef*>(def)->animPrefix), 0, true);
        PlayClimbClip(this, kClip_PounceLeap);
        SetState(2, 1);
        return false;
    }

    if (sub == 2) {
        // Land with the named attack, and stay while it runs.
        CombatComponent* combat = CombatOf(this);
        if (FramesInState(2) == 0) {
            CombatAttack* attack = *components::CombatAttacks().Find(data->attackName);
            if (combat && attack) {
                combat->state = (combat->state & ~kCombatRequest_Mask) | kCombatRequest_Attack;
                combat->queuedAttack = attack;
                return true;
            }
            // (The debug build reports "Character %s pounce: could not find attack '%s'.")
        } else {
            ClearCombatRequest(combat);
            if (combat->field_28 & kCombat_Attacking)
                return true;
        }
        physics->SetVelocity(zero, dt);
        SetState(1, 0);
        return false;
    }

    // Leap: follow the curve until it ends or the target is in reach.
    ape::Vec3 aim = data->target->GetAimPoint();
    aim.y += objects::g_characterPounceTargetOffsetY.Get();
    const ape::Vec3& pos = transform.translation;
    const float dx = aim.x - pos.x, dz = aim.z - pos.z;
    const float flatSq = dx * dx + dz * dz;
    const float reach = objects::g_characterPounceAttackRadius.Get();
    if (data->t >= 1.0f || flatSq <= reach * reach) {
        physics->SetVelocity(zero, dt);
        SetState(2, 2);
        return false;
    }

    // Frame facing the target on the ground plane.
    ape::Matrix34 frame = transform;
    if (flatSq > 1e-5f) {
        const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
        ape::Vec3 side = {up.y * dz, up.z * dx - up.x * dz, -up.y * dx, 0.0f};
        const float inv = 1.0f / std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
        side = {side.x * inv, side.y * inv, side.z * inv, 0.0f};
        frame.xAxis = side;
        frame.yAxis = up;
        frame.zAxis = {side.y * up.z - side.z * up.y, side.z * up.x - side.x * up.z, side.x * up.y - side.y * up.x, 0.0f};
    }
    frame.translation = zero;
    auto controlPoint = [&frame](const float* local, const ape::Vec3& base) {
        return ape::Vec3{base.x + frame.xAxis.x * local[0] + frame.yAxis.x * local[1] + frame.zAxis.x * local[2],
                         base.y + frame.xAxis.y * local[0] + frame.yAxis.y * local[1] + frame.zAxis.y * local[2],
                         base.z + frame.xAxis.z * local[0] + frame.yAxis.z * local[1] + frame.zAxis.z * local[2], 0.0f};
    };
    const ape::Vec3 c1 = controlPoint(objects::g_characterPounceSrcCtrlPt.Get(), data->start);
    const ape::Vec3 c2 = controlPoint(objects::g_characterPounceTgtCtrlPt.Get(), aim);
    ape::Vec3 point;
    levels::EvalBezier(data->t, point, data->start, c1, aim, c2);
    frame.translation = point;
    data->t = std::clamp(data->t + data->rate * dt, 0.0f, 1.0f);

    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, frame);
    physics->field_50 = rotation;
    physics->input.flags |= 0x20000000u;   // NOTE: keeps the orientation just set
    SetTransform(frame);
    if (camera) {
        camera::CameraMode* top = camera->TopMode();
        if (top && top->GetType() == camera::kCamMode_Default)
            static_cast<camera::DefaultCameraMode*>(top)->TurnToward(transform.zAxis);
    }
    if (dt > 1e-5f) {
        const float inv = 1.0f / dt;
        physics->SetVelocity(ape::Vec3{(point.x - pos.x) * inv, (point.y - pos.y) * inv, (point.z - pos.z) * inv, 0.0f}, dt);
    }
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {

// Binocucom aiming state (15). Layer 2 runs the steps, layer 3 the reload.
enum BinocucomStep : int { kBino_Raise = 0, kBino_Open = 1, kBino_Aim = 2, kBino_PutAway = 3 };
enum BinocucomShot : int { kShot_Ready = 0, kShot_Reloading = 1 };

constexpr uint32_t kClip_BinocucomRaise = 0xD1192F9Bu;
constexpr int kAbility_Binocucom = 54;
constexpr int kAbility_BinocucomShoot = 55;
constexpr int kAbility_BinocucomTracking = 98;   // shots home in on an enemy
constexpr uint32_t kAction_BinocucomCancelA = 9;    // NOTE: action names unknown
constexpr uint32_t kAction_BinocucomCancelB = 11;
constexpr uint32_t kAction_BinocucomShoot = 12;
constexpr uint64_t kClass_Player15 = 0x01;
constexpr uint32_t kMove2_FaceDirection = 0x40000000u;   // NOTE: name from use
constexpr uint32_t kShootMode_Enabled = 1u;              // Shoot.Mode bit 1: lead moving targets
constexpr uint32_t kShootMode_Lead = 2u;
constexpr float kDegToRad = 0.017453292f;

// Layer 1 data of the binocucom state.
struct BinocucomStateData {
    ape::Vec3 facing;     // +0x00 camera forward when the state began
    float reloadTime;     // +0x14 NOTE: overlaps facing.w on the console
};

// The bytes component 0x25 uses to allow its special moves.
struct SpecialMoveView {
    uint8_t pad[0xCC];
    uint8_t enableA;      // +0xCC
    uint8_t enableB;      // +0xCD
    uint8_t padCE[0x54];
    uint8_t enableC;      // +0x122
};

void SetSpecialMovesEnabled(Character* c, bool enabled)
{
    if (auto* special = reinterpret_cast<SpecialMoveView*>(EntityComponent25(c))) {
        special->enableA = enabled;
        special->enableC = enabled;
        special->enableB = enabled;
    }
}

} // namespace

// Fires the next available binocucom projectile from the camera through the
// reticle. With a locked photo target (Shoot.Mode) the shot is aimed at it
// (leading it when Shoot.Mode bit 2 is set), else at the reticle's collision
// distance. True when a projectile was spawned.
bool Character::FireBinocucomShot(components::BinocucomComponent* bino, float& reloadTime)
{
    using components::BinocucomComponent;
    BinocucomComponent::Projectile* projectile = bino->AvailableProjectile();
    if (!projectile || !projectile->def)
        return false;
    GameCamera* camera = g_game->camera;
    const ape::Matrix34& view = camera->transform;

    // Muzzle: the camera orientation, moved by Shoot.Offset in camera space.
    const float* o = objects::g_entityCompBinocucomShootOffset.Get();
    const ape::Vec3 offset = {o[0], o[1], o[2], 0.0f};
    ape::Vec3 muzzlePos = {
        view.translation.x + view.xAxis.x * offset.x + view.yAxis.x * offset.y + view.zAxis.x * offset.z,
        view.translation.y + view.xAxis.y * offset.x + view.yAxis.y * offset.y + view.zAxis.y * offset.z,
        view.translation.z + view.xAxis.z * offset.x + view.yAxis.z * offset.y + view.zAxis.z * offset.z, 0.0f};
    ape::Matrix34 muzzle;
    ape::Matrix34FromRotationTranslation(muzzle, view, muzzlePos);

    const float* reticle = components::g_binocucomReticleOffset.Get();
    const float screen[2] = {reticle[0], reticle[1]};
    const ape::Vec3 far = ScreenPointToWorld(view, camera->fov * kDegToRad, reticle[2], screen);
    ape::Vec3 dir = {far.x - muzzlePos.x, far.y - muzzlePos.y, far.z - muzzlePos.z, 0.0f};
    const float invLen = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    dir = {dir.x * invLen, dir.y * invLen, dir.z * invLen, 0.0f};

    float distance = objects::g_entityCompBinocucomShootDistDefault.Get();
    Entity* target = nullptr;
    camera::CameraMode* top = camera->TopMode();
    if (top && top->GetType() == camera::kCamMode_Binocucom) {
        const uint32_t mode = uint32_t(objects::g_entityCompBinocucomShootMode.Get());
        Entity* seen = top->GetTarget();
        if ((mode & kShootMode_Enabled) && seen && (seen->typeBits[0] & 1u))
            target = seen;
        distance = static_cast<camera::BinocucomCameraMode*>(top)->collisionDistance;
        if (distance == 0.0f)
            distance = objects::g_entityCompBinocucomShootDistDefault.Get();
    }

    ape::Vec3 aimPoint;
    if (target)
        aimPoint = target->GetAimPoint();
    else
        aimPoint = {muzzlePos.x + dir.x * distance, muzzlePos.y + dir.y * distance, muzzlePos.z + dir.z * distance, 0.0f};
    ape::Vec3 targetVelocity = ape::world::kWorldZero;
    if (target && (uint32_t(objects::g_entityCompBinocucomShootMode.Get()) & kShootMode_Lead))
        targetVelocity = target->GetVelocity();

    auto* def = static_cast<PhysicalEntityDef*>(projectile->def);
    const float speed = def->field_DC;
    LaunchAtSpeedQuery query(muzzlePos, ape::world::kWorldZero, aimPoint, targetVelocity, speed,
                                   def->FallAcceleration(), 7, false);
    float flightTime = 0.0f;
    LaunchAtSpeed(query, muzzle.zAxis, flightTime);

    // Re-square the muzzle frame around the launch direction.
    const ape::Vec3& z = muzzle.zAxis;
    ape::Vec3& x = muzzle.xAxis;
    ape::Vec3& y = muzzle.yAxis;
    x = {y.y * z.z - y.z * z.y, y.z * z.x - y.x * z.z, y.x * z.y - y.y * z.x, 0.0f};
    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x, 0.0f};
    ape::Matrix34NormalizeAxes(muzzle);

    // NOTE: the group argument is the character's virtual slot 25.
    Entity* shot = SpawnProjectile(speed, def, this, muzzle, muzzle.zAxis, GetRenderId(), nullptr, nullptr, true);
    if (!shot)
        return false;

    if (AbilityUsable(kAbility_BinocucomTracking)) {
        if (!target) {
            levels::ai::AIManager* ai = levels::ai::GetAIManager();
            Entity* enemy = ai->FindEnemyInCone(muzzlePos, objects::g_entityCompBinocucomShootTrackDistMax.Get(), dir,
                                                objects::g_entityCompBinocucomShootTrackAngleMax.Get() * kDegToRad);
            if (enemy && (enemy->typeBits[0] & 1u))
                target = enemy;
        }
        static_cast<PhysicalEntity*>(shot)->SetTarget(target);
    }
    reloadTime = projectile->reloadTime;
    return true;
}

// @func 0x0013FE78 Character::HandleState15
// Using the binocucom: raise it (clip), open the view, aim and shoot through
// it until a cancel action, the lost ability or the gadget closing puts it
// away again. The character keeps facing the camera direction.
bool Character::HandleState15(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using components::BinocucomComponent;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* bino = static_cast<BinocucomComponent*>(EntityGadget(this));
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    auto* data = reinterpret_cast<BinocucomStateData*>(StateData(1));

    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer <= 1)
            SetSpecialMovesEnabled(this, false);
        return true;
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1) {
            bino->SetLocked(false);
            bino->Close();
            if (GameCamera* camera = g_game->camera) {
                camera->SetActive(false);
                DetachChild(camera);
                camera->SetVisibilityDeferred(true, false);
            }
            SetSpecialMovesEnabled(this, true);
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    switch (GetState(2)) {
    case kBino_Raise:
        if (FramesInState(2) == 0) {
            if (!AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_BinocucomRaise, 0, false, 0, -1, 0))
                AnimOf(this)->StopLayer(0);
            if (GameCamera* camera = g_game->camera)
                data->facing = camera->transform.zAxis;
        }
        if (AnimOf(this)->IsDone(0, 0)) {
            SetState(2, kBino_Open);
            return false;
        }
        break;
    case kBino_Open:
        bino->OpenView(0);
        SetState(2, kBino_Aim);
        break;
    case kBino_Aim:
        if (!bino->IsLocked()
            && (input->WentDown(kAction_BinocucomCancelB) || input->WentDown(kAction_BinocucomCancelA)
                || !AbilityUsable(kAbility_Binocucom) || bino->IsPutAway())) {
            bino->Close();
            SetState(2, kBino_PutAway);
            return !bino->IsPutAway();
        }
        if (GetState(3) == kShot_Reloading) {
            if (TimeInState(3) >= data->reloadTime)
                SetState(3, kShot_Ready);
        } else if (GetState(3) == kShot_Ready && AbilityUsable(kAbility_BinocucomShoot)
                   && !(bino->flags & BinocucomComponent::kFlag_PhotoReady)
                   && input->WentDown(kAction_BinocucomShoot)) {
            if (FireBinocucomShot(bino, data->reloadTime)) {
                SetState(3, kShot_Reloading);
                return false;
            }
        }
        break;
    case kBino_PutAway:
        if (bino->IsPutAway()) {
            SetState(1, 0);
            return true;
        }
        break;
    default:
        break;
    }

    // The player faces where the camera looks (the saved direction while
    // raising the gadget).
    if (classBits & kClass_Player15) {
        GameCamera* camera = g_game->camera;
        const bool raising = GetState(2) == kBino_Raise;
        const ape::Vec3& facing = (!raising && camera) ? camera->transform.zAxis : data->facing;
        std::memcpy(move, &facing, sizeof(float) * 3);
        if (GetState(2) == kBino_Raise)
            move->moveFlags2 |= kMove2_FaceDirection;
    }
    return true;
}

namespace {

// Layer 0 data of the attach state (state 3) as the grind uses it.
struct AttachSplineData {
    ape::Vec3 entryVelocity;                 // +0x00 movement when the attach started (x/z used)
    ape::Vec3 position;                      // +0x10 point on the spline last frame
    ape::Vec3 offset;                        // +0x20 body position minus that point
    ape::world::ApeSplineInstance* spline;   // +0x30 the spline ridden
    ape::world::ApeSplineInstance* facing;   // +0x34 pole: spline the body faces away from (may be null)
    float t;                                 // +0x38 position along it, 0..1
    uint8_t pad3C[4];
    float turnYaw;                           // +0x40 rail turnaround spin (radians)
    float pulledTime;                        // +0x44 time the body has been pulled off the attach point
    ape::ApeAnimScriptInstance* script;      // +0x48 attach FX script (track)
    float field_4C;                          // +0x4C lowest usable t: blocked towards the start (state 3 end rays)
    float field_50;                          // +0x50 highest usable t: blocked towards the end
    uint8_t jumpKind;                        // +0x54 jump kind (2 = rail), also handed to the swing contact (field_28)
    uint8_t surfaceVar;                      // +0x55 handed to the FX script's 0xBC55788D variable
    uint16_t flags;                          // +0x56 kSidle_Reversed / kSidle_ForwardOnly
};
// Layer 1 data while grinding.
struct GrindData {
    uint32_t flags;      // +0x00 kGrind_Backward
    float speed;         // +0x04 signed speed along the spline
    float speedMax;      // +0x08 this rail's top speed (spline tag or Grind.SpeedMax)
    float speedMin;      // +0x0C the least speed (Grind.Mode 1)
    float speedLimit;    // +0x10 current limit, eased towards speedMax / SuperSpeedMax
};
constexpr uint32_t kGrind_Backward = 0x80000000u;

// Layer 1 data handed to the attach jump (layer 1 state 14).
// NOTE: only the fields the grind fills are named.
struct AttachJumpData {
    ape::Vec3 field_00;   // +0x00
    float charge;         // +0x10 jump charge
    uint8_t fromKind;     // +0x14 the attach kind jumped from
    uint8_t flags;        // +0x15 seven flag bits (top seven; bit 0 belongs to the owner)
    uint8_t pad16[2];
    ape::world::ApeSplineInstance* continuation;   // +0x18 tagged continuation spline (kJump_Continuation)
    float field_1C;       // +0x1C
    uint32_t field_20;    // +0x20
};

// Copies the jump record field by field: the padding after field_00 and the
// lowest bit of the flag byte keep the destination's value.
// @func 0x0074C814 CopyAttachJumpData
static void CopyAttachJumpData(AttachJumpData& dst, const AttachJumpData& src) {
    dst.field_00.x = src.field_00.x;
    dst.field_00.y = src.field_00.y;
    dst.field_00.z = src.field_00.z;
    dst.charge = src.charge;
    dst.fromKind = src.fromKind;
    dst.flags = static_cast<uint8_t>((dst.flags & 0x01u) | (src.flags & 0xFEu));
    dst.continuation = src.continuation;
    dst.field_1C = src.field_1C;
    dst.field_20 = src.field_20;
}
constexpr int kAttach_Jump = 14;
// AttachJumpData::flags bits.
constexpr uint8_t kJump_FromGround = 0x02;      // left at speed along the spline (field_00 = velocity)
constexpr uint8_t kJump_OffEnd = 0x08;          // ran off an open end
constexpr uint8_t kJump_Continuation = 0x20;    // field_18 holds the tagged continuation spline
constexpr uint8_t kJump_InAir = 0x40;           // was jumping when it left
constexpr uint8_t kJump_Rising = 0x80;          // ... and still going up
constexpr uint16_t kAttachFlag_0400 = 0x0400;   // NOTE: set by the track while its clips play, meaning unknown

// The attach kinds (layer 1 of state 3; 20-byte records at 0x00ACA640).
struct AttachKindInfo {
    const char* name;     // used for "<prefix>_Attach_<name>_Land"
    uint32_t flags;       // kAttachKind_*
    uint32_t landClip;
    uint32_t idleClip;
    uint32_t clip10;
};
constexpr uint32_t kAttachKind_BlendLand = 0x08000000u;   // the land clip blends in over Climb.LandBlendTime
const AttachKindInfo kAttachKinds[15] = {
    {"Rail", 0xF8000000u, 0x73F1F4FEu, 0x73F0A2E7u, 0x73F15741u},
    {"Point", 0xD0000000u, 0x958F9194u, 0x958E3F7Du, 0x958EF3D7u},
    {"Pole", 0x48000000u, 0x8C7A5098u, 0x8C78FE81u, 0x8C79B2DBu},
    {"Chain", 0x0A000000u, 0x8C7A5098u, 0x8C78FE81u, 0x8C79B2DBu},
    {"Zipline", 0x0A000000u, 0xC0BC092Fu, 0xC0BAB718u, 0xC0BB6B72u},
    {"Swing", 0x0A000000u, 0xFE605CE6u, 0xFE5F0ACFu, 0xFE5FBF29u},
    {"Hang", 0x12000000u, 0xA93C8C1Eu, 0xA93B3A07u, 0xA93BEE61u},
    {"Grind", 0x98000000u, 0xA07A5A90u, 0xA0790879u, 0xA079BCD3u},
    {"Track", 0x98000000u, 0xA07A5A90u, 0xA0790879u, 0xA079BCD3u},
    {"Spring", 0x0F000000u, 0x99130DE3u, 0x00000000u, 0x99127026u},
    {"Sidle", 0x40000000u, 0x6E0642BDu, 0x6E04F0A6u, 0x6E05A500u},
    {"Edge", 0x12000000u, 0xAE5D75B3u, 0xAE5C239Cu, 0xAE5CD7F6u},
    {"Vehicle", 0xD0000000u, 0u, 0u, 0u},
    {"Stealth", 0x50000000u, 0u, 0u, 0u},
    {"None", 0x00000000u, 0u, 0u, 0u},   // the attach jump (layer 1 state 14)
};

// Grind loop clip facing along / against the motion (0x00ACB0F4).
constexpr uint32_t kGrindLoopClips[2] = {0xA0790879u, 0x431C0FFDu};
constexpr uint32_t kClip_SuperGrindStart = 0x56D0D2A0u;
constexpr uint32_t kClip_SuperGrindLoop = 0x65E27486u;
constexpr int kAbility_SuperGrind = 32;
constexpr uint32_t kAction_SuperGrind = 13;   // NOTE: action name from use
constexpr uint64_t kClass_SuperGrind = 0x400;
constexpr uint64_t kClass_GrindFrame = 0x2;
enum GrindStep : int { kGrind_Land = 0, kGrind_Start = 1, kGrind_Loop = 2, kGrind_SuperStart = 3, kGrind_SuperLoop = 4 };

float Dot3(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

using namespace objects;
using components::g_physicsGravityScalar;

} // namespace

// Whether a spline instance's path is a closed loop (its t wraps around).
// @func 0x0074CFE8 SplineIsClosed
bool SplineIsClosed(const ape::world::ApeSplineInstance* spline)
{
    return spline->GetSplineDef()->m_spline.IsClosed();
}


// Grinding along a rail spline (attach kinds Grind / Track). Landing reads
// the rail's tags (top speed in value_08), picks the direction from the
// entry velocity and plays the kind's land clip and script. Riding: with
// Grind.Mode the speed follows gravity along the tangent (Mode 1 keeps at
// least the least speed), else it runs at the limit; the limit eases towards
// the top speed or, while super grinding (SuperGrind held), SuperSpeedMax.
// Running off an open end tops up the velocity and starts the attach jump.
// @func 0x00157958 Character::HandleState40
bool Character::HandleState40(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* grind = reinterpret_cast<GrindData*>(StateData(1));
    const float dt = msg.dt;

    if (msg.type == StateMachine::kMsg_Exit) {
        // Leaving the grind (or the super grind for a normal step) stops its script.
        if (msg.layer <= 1 || (msg.layer == 2 && uint32_t(msg.state) > 2 && uint32_t(msg.newState) <= 2))
            PlayCharacterScript(0, true);
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    components::AnimComponent* anim = AnimOf(this);
    ape::world::ApeSplineInstance* spline = data->spline;
    const bool superHeld = AbilityUsable(kAbility_SuperGrind) && input->IsHeld(kAction_SuperGrind);
    const int step = GetState(2);

    switch (step) {
    case kGrind_Land: {
        anim->StopLayer(0);
        const AttachKindInfo& kind = kAttachKinds[GetState(1)];
        const float blend = (kind.flags & kAttachKind_BlendLand) ? float(g_characterMoveClimbLandBlendTime) : 0.0f;
        anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kind.landClip, 0, false, -1, 0);
        PlayCharacterScript(0, true);
        StartScriptByName(ape::TempFormat("%s_Attach_%s_Land", static_cast<const CharacterDef*>(def)->animPrefix, kind.name), 0,
                          true);

        physics::SplineSurface surface;
        surface.value_04 = -1.0f;
        surface.value_08 = -1.0f;
        physics::ReadSplineSurface(spline, &surface);

        ape::Vec3 tangent{};
        spline->EvaluateTangent(data->t, tangent, false);
        const bool reversed = Dot3(tangent, transform.zAxis) < 0.0f && !(data->flags & kSidle_ForwardOnly);
        data->flags = uint16_t((data->flags & ~kSidle_Reversed) | (reversed ? kSidle_Reversed : 0));

        float speed = data->entryVelocity.x * tangent.x + data->entryVelocity.z * tangent.z;
        if ((data->flags & kSidle_ForwardOnly) && speed < 0.0f)
            speed = 0.0f;
        grind->flags = (grind->flags & ~kGrind_Backward) | (speed < 0.0f ? kGrind_Backward : 0);

        const float top = surface.value_08 >= 0.0f ? surface.value_08 : float(g_characterMoveClimbGrindSpeedMax);
        grind->speedMax = top;
        grind->speedMin = top + g_characterMoveClimbGrindSpeedMin - g_characterMoveClimbGrindSpeedMax;
        grind->speedLimit = (classBits & kClass_SuperGrind) ? float(g_characterMoveClimbGrindSuperSpeedMax) : top;

        const bool superGrind = (classBits & kClass_SuperGrind) != 0;
        if (g_characterMoveClimbGrindMode == 1 && !superGrind)
            speed = speed < 0.0f ? std::min(speed, -grind->speedMin) : std::max(speed, grind->speedMin);
        if (g_characterMoveClimbGrindMode == 0 || superGrind)
            speed = speed < 0.0f ? -grind->speedLimit : grind->speedLimit;
        grind->speed = speed;

        SetState(2, superGrind ? kGrind_SuperStart : kGrind_Start);
        return false;
    }
    case kGrind_Start:
    case kGrind_Loop: {
        if (superHeld) {
            SetState(2, kGrind_SuperStart);
            return false;
        }
        const bool backward = shooting ? (data->flags & kSidle_Reversed) != 0 : grind->speed < 0.0f;
        const bool wasBackward = (grind->flags & kGrind_Backward) != 0;
        if (anim->IsDone(0, false) || (step == kGrind_Loop && backward != wasBackward)) {
            const int clip = ((data->flags & kSidle_Reversed) ? 1 : 0) ^ (wasBackward ? 1 : 0);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kGrindLoopClips[clip], 0, true, -1, 0);
            SetState(2, kGrind_Loop);
            if (shooting && GetState(2) == kGrind_Loop) {
                shooting->canAim = true;
                shooting->hideReticle = true;
                shooting->canAttack = true;
            }
        }
        grind->flags = (grind->flags & ~kGrind_Backward) | (backward ? kGrind_Backward : 0);
        break;
    }
    case kGrind_SuperStart:
        if (FramesInState(2) == 0) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_SuperGrindStart, 0, false, -1, 0);
            PlayCharacterScript(kClip_SuperGrindStart, false);
        }
        if (!superHeld) {
            SetState(2, kGrind_Start);
            return false;
        }
        if (anim->IsDone(0, false)) {
            SetState(2, kGrind_SuperLoop);
            return false;
        }
        break;
    case kGrind_SuperLoop:
        if (FramesInState(2) == 0) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_SuperGrindLoop, 0, true, -1, 0);
            PlayCharacterScript(kClip_SuperGrindLoop, false);
        }
        if (!superHeld) {
            SetState(2, kGrind_Start);
            return false;
        }
        classBits |= kClass_SuperGrind;
        break;
    default:
        break;
    }

    // Riding.
    ape::Vec3 tangent{};
    spline->EvaluateTangent(data->t, tangent, false);
    const float gravityScale = g_physicsGravityScalar * physics->gravityFactor * g_characterMoveClimbGrindGravity;
    const ape::Vec3 gravity = {physics->gravity.x * gravityScale, physics->gravity.y * gravityScale,
                               physics->gravity.z * gravityScale, 0.0f};

    const float limitTarget = GetState(2) > kGrind_Loop ? float(g_characterMoveClimbGrindSuperSpeedMax) : grind->speedMax;
    grind->speedLimit = ApproachExp(grind->speedLimit, limitTarget, g_characterMoveClimbGrindSpeedInterp, dt);

    float speed;
    if (g_characterMoveClimbGrindMode != 0 && GetState(2) <= kGrind_Loop) {
        speed = grind->speed + Dot3(tangent, gravity) * dt;
        if (g_characterMoveClimbGrindMode == 1)
            speed = (grind->flags & kGrind_Backward) ? std::min(speed, -grind->speedMin) : std::max(speed, grind->speedMin);
        speed = std::clamp(speed, -grind->speedLimit, grind->speedLimit);
    } else {
        speed = grind->speed >= 0.0f ? grind->speedLimit : -grind->speedLimit;
    }
    grind->speed = speed;

    const ape::ApeSpline& path = spline->GetSplineDef()->m_spline;
    float t = data->t + speed / path.GetLength() * dt;
    if (path.IsClosed()) {
        t += 1.0f;
        t -= std::trunc(t);
    }
    const float clamped = std::clamp(t, 0.0f, 1.0f);
    data->t = clamped;
    if (clamped != t) {
        // Reached an end: an end without its closing flag throws the character off.
        physics::SplineSurface surface;
        surface.value_04 = -1.0f;
        surface.value_08 = -1.0f;
        physics::ReadSplineSurface(spline, &surface);
        const bool open = (t < 0.0f && !(surface.flags & physics::SplineSurface::kFlag_A8EA59B1)) ||
                          (t > 0.0f && !(surface.flags & physics::SplineSurface::kFlag_A8EA59B2));
        if (open) {
            if (g_characterMoveClimbGrindMode == 1) {
                // Keep at least the least speed along the rail into the jump.
                const float along = Dot3(tangent, GetVelocity());
                const float extra = (grind->flags & kGrind_Backward) ? std::min(-g_characterMoveClimbGrindSpeedMin - along, 0.0f)
                                                                     : std::max(g_characterMoveClimbGrindSpeedMin - along, 0.0f);
                physics->field_2A0.x += tangent.x * extra;
                physics->field_2A0.z += tangent.z * extra;
            }
            AttachJumpData jump{};
            jump.fromKind = GetState(1);
            jump.charge = g_characterMoveClimbGrindAutoJumpCharge;
            SetState(1, kAttach_Jump);
            CopyAttachJumpData(*reinterpret_cast<AttachJumpData*>(StateData(1)), jump);
            return false;
        }
    }

    // The character's frame: z along the motion (eased from the current
    // facing), y up.
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    spline->Evaluate(data->t, frame.translation, frame.zAxis, false);
    ape::Vec3 z = frame.zAxis;
    if (data->flags & kSidle_Reversed)
        z = {-z.x, -z.y, -z.z, 0.0f};
    const ape::Vec3& face = transform.zAxis;
    z = {face.x + (z.x - face.x) * 0.15f, face.y + (z.y - face.y) * 0.15f, face.z + (z.z - face.z) * 0.15f, 0.0f};
    const ape::Vec3 y = frame.yAxis;
    const ape::Vec3 x = {y.y * z.z - y.z * z.y, y.z * z.x - y.x * z.z, y.x * z.y - y.y * z.x, 0.0f};
    frame.xAxis = x;
    frame.zAxis = z;
    frame.yAxis = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x, 0.0f};
    ape::Matrix34NormalizeAxes(frame);
    physics->field_60 = frame;
    classBits |= kClass_GrindFrame;
    return true;
}

namespace {

ape::Vec3 Scaled(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
ape::Vec3 Cross3(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 Normalized(ape::Vec3 v)
{
    ape::Vec3Normalize(v);
    return v;
}
// Rotation part of `m` applied to `v`.
// @func 0x0074BC04 RotateByMatrix
ape::Vec3 RotateByMatrix(const ape::Vec3& v, const ape::Matrix34& m)
{
    return {m.xAxis.x * v.x + m.yAxis.x * v.y + m.zAxis.x * v.z, m.xAxis.y * v.x + m.yAxis.y * v.y + m.zAxis.y * v.z,
            m.xAxis.z * v.x + m.yAxis.z * v.y + m.zAxis.z * v.z, 0.0f};
}


// Layer 1 data while riding a zipline.
struct ZiplineData {
    uint32_t flags;      // +0x00 kZipline_Backward
    float speed;         // +0x04 signed speed along the cable
    float speedMax;      // +0x08 this cable's top speed (spline tag or Zipline.SpeedMax)
    float roll;          // +0x0C swing angle about the cable (radians)
    float rollSpeed;     // +0x10 swing angular speed
};
constexpr uint32_t kZipline_Backward = 0x80000000u;
enum ZiplineStep : int { kZipline_Land = 0, kZipline_Hang = 1 };
// Hang clip: frozen and scrubbed by the swing angle.
constexpr uint32_t kClip_ZiplineSwing = 0x838829E5u;
constexpr float kTwoPi = 6.2831855f;

} // namespace

// Sliding down a zipline (attach kind Zipline). The character hangs below
// the cable at Climb.ZiplineOffset and swings about it like a pendulum:
// sideways entry velocity and turns of the cable push the swing
// (SwingFactorIGC x / z), gravity pulls it back (y), SwingDamping bleeds it.
// The hang clip is scrubbed by the swing angle over +-SwingAnimAngleMax.
// Speed: Zipline.Mode 0 runs at the top speed, otherwise gravity along the
// cable accelerates it (Mode 1 keeps at least SpeedMin). An open end starts
// the attach jump.
// @func 0x00155C68 Character::HandleState37
bool Character::HandleState37(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* zip = reinterpret_cast<ZiplineData*>(StateData(1));
    const float dt = msg.dt;

    if (msg.type != StateMachine::kMsg_Update)
        return true;

    ape::world::ApeSplineInstance* spline = data->spline;
    const ape::Vec3& offset = tuning.climbZiplineOffset;
    const float swingRadius = offset.y * kTwoPi;
    const int step = GetState(2);

    if (step == kZipline_Land) {
        components::AnimComponent* anim = AnimOf(this);
        if (FramesInState(2) == 0) {
            anim->StopLayer(0);
            const AttachKindInfo& kind = kAttachKinds[GetState(1)];
            const float blend = (kind.flags & kAttachKind_BlendLand) ? float(g_characterMoveClimbLandBlendTime) : 0.0f;
            anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kind.landClip, 0, false, -1, 0);
            PlayCharacterScript(0, true);
            StartScriptByName(ape::TempFormat("%s_Attach_%s_Land", static_cast<const CharacterDef*>(def)->animPrefix, kind.name),
                              0, true);

            ape::Vec3 tangent{};
            spline->EvaluateTangent(data->t, tangent, false);
            const bool reversed = Dot3(tangent, transform.zAxis) < 0.0f;
            data->flags = uint16_t((data->flags & ~kSidle_Reversed) | (reversed ? kSidle_Reversed : 0));

            const ape::Vec3& v = data->entryVelocity;
            float speed = v.x * tangent.x + v.z * tangent.z;
            zip->speed = speed;
            zip->flags = (zip->flags & ~kZipline_Backward) | (speed < 0.0f ? kZipline_Backward : 0);

            physics::SplineSurface surface;
            surface.value_04 = -1.0f;
            surface.value_08 = -1.0f;
            physics::ReadSplineSurface(spline, &surface);
            const float top = surface.value_08 >= 0.0f ? surface.value_08 : float(g_characterMoveClimbZiplineSpeedMax);
            zip->speedMax = top;
            if (g_characterMoveClimbZiplineMode == 0)
                zip->speed = speed / std::fabs(speed) * top;

            // The entry velocity across the cable starts the swing.
            const float along = Dot3(tangent, v);
            const float acrossX = v.x - tangent.x * along;
            const float acrossZ = v.z - tangent.z * along;
            const float side = acrossZ * tangent.x - acrossX * tangent.z;
            const float kick = g_characterMoveClimbZiplineSwingFactorIGC.Get()[0] * side / swingRadius;
            zip->rollSpeed = reversed ? kick : -kick;
        }
        if (anim->IsDone(0, false)) {
            SetState(2, kZipline_Hang);
            return false;
        }
    } else if (step == kZipline_Hang) {
        components::AnimComponent* anim = AnimOf(this);
        if (FramesInState(2) == 0)
            anim->PlayAnim(0.0f, 0.25f, 0.0f, 0.0f, kClip_ZiplineSwing, 0, false, -1, 0);
        // Fold the angle into +-90 degrees, then map +-SwingAnimAngleMax to 0..1.
        float angle = zip->roll;
        if (std::fabs(angle) > kPi * 0.5f)
            angle = (angle >= 0.0f ? kPi : -kPi) - angle;
        const float range = 2.0f * g_characterMoveClimbZiplineSwingAnimAngleMax * kDegToRad;
        anim->SetLayerTime(std::clamp(angle / range + 0.5f, 0.0f, 1.0f), true, 0);
    }

    // Swing: pendulum about the cable.
    const float gravityScale = g_physicsGravityScalar * physics->gravityFactor * g_characterMoveClimbZiplineGravity;
    const ape::Vec3 gravity = Scaled(physics->gravity, gravityScale);
    const float* swingFactor = g_characterMoveClimbZiplineSwingFactorIGC.Get();
    zip->rollSpeed += swingFactor[1] * gravity.y * ape::FastSin(zip->roll) / swingRadius * dt;
    zip->rollSpeed *= DampFactor(1.0f - g_characterMoveClimbZiplineSwingDamping, dt);
    zip->roll += zip->rollSpeed * dt;

    // Speed along the cable.
    float speed;
    if (g_characterMoveClimbZiplineMode == 0) {
        speed = zip->speed < 0.0f ? -zip->speedMax : zip->speedMax;
    } else {
        ape::Vec3 tangent{};
        spline->EvaluateTangent(data->t, tangent, false);
        speed = zip->speed + Dot3(tangent, gravity) * dt;
        if (g_characterMoveClimbZiplineMode == 1) {
            const float least = g_characterMoveClimbZiplineSpeedMin;
            speed = (zip->flags & kZipline_Backward) ? std::min(speed, -least) : std::max(speed, least);
        }
        speed = std::clamp(speed, -zip->speedMax, zip->speedMax);
    }
    zip->speed = speed;

    const ape::ApeSpline& path = spline->GetSplineDef()->m_spline;
    float t = data->t + speed / path.GetLength() * dt;
    if (path.IsClosed()) {
        t += 1.0f;
        t -= std::trunc(t);
    }
    const float clamped = std::clamp(t, 0.0f, 1.0f);
    data->t = clamped;
    if (clamped != t) {
        physics::SplineSurface surface;
        surface.value_04 = -1.0f;
        surface.value_08 = -1.0f;
        physics::ReadSplineSurface(spline, &surface);
        const bool open = (t < 0.0f && !(surface.flags & physics::SplineSurface::kFlag_A8EA59B1)) ||
                          (t > 0.0f && !(surface.flags & physics::SplineSurface::kFlag_A8EA59B2));
        if (open) {
            AttachJumpData jump{};
            jump.fromKind = uint8_t(GetState(1));
            jump.charge = g_characterMoveClimbZiplineAutoJumpCharge;
            SetState(1, kAttach_Jump);
            CopyAttachJumpData(*reinterpret_cast<AttachJumpData*>(StateData(1)), jump);
            return false;
        }
    }

    // The hanging frame: z along the motion, rolled by the swing, with the
    // body hung below the cable at the zipline offset.
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    spline->Evaluate(data->t, frame.translation, frame.zAxis, false);
    const bool reversed = (data->flags & kSidle_Reversed) != 0;
    if (reversed)
        frame.zAxis = Scaled(frame.zAxis, -1.0f);
    frame.xAxis = Normalized(Cross3(frame.yAxis, frame.zAxis));
    frame.yAxis = Cross3(frame.zAxis, frame.xAxis);
    ape::Matrix34 roll;
    ape::Matrix34RotationZ(zip->roll, roll);
    ape::Matrix34PreMultiply(frame, roll);
    const ape::Vec3 hang = RotateByMatrix(offset, frame);
    frame.translation.x -= hang.x;
    frame.translation.y -= hang.y;
    frame.translation.z -= hang.z;

    // Turning the cable swings the body outward.
    const ape::Vec3& face = transform.zAxis;
    const float turn = face.z * frame.zAxis.x - face.x * frame.zAxis.z;
    const float push = swingFactor[2] * turn * zip->speed * ape::FastCos(zip->roll);
    zip->rollSpeed += (reversed ? push : -push) * dt;

    physics->field_60 = frame;
    return true;
}

namespace {

// Layer 1 data while swinging from a hook.
struct HookSwingData {
    ape::Vec3 direction;   // +0x00 unit vector from the hook down to the hand
    ape::Vec3 velocity;    // +0x10 swing velocity (tangential)
    float phase;           // +0x20 swing cycle phase, 0..2pi (high swing clip time)
    uint32_t flags;        // +0x24 kHookSwing_High
};
constexpr uint32_t kHookSwing_High = 0x80000000u;   // swinging with enough energy for the high loop
enum HookSwingStep : int { kHookSwing_Land = 0, kHookSwing_Swing = 1 };
constexpr uint32_t kClip_HookSwingHigh = 0xCD372D2Bu;   // scrubbed by the cycle phase
constexpr uint32_t kClip_HookSwingHang = 0xFE5F0ACFu;   // the Swing kind's hang loop
const ape::Vec3 kSwingUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60
const ape::Vec3 kZero3 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x01164B40

ape::Vec3 WithoutAlong(const ape::Vec3& v, const ape::Vec3& axis)
{
    const float d = Dot3(v, axis);
    return {v.x - axis.x * d, v.y - axis.y * d, v.z - axis.z * d, 0.0f};
}

} // namespace

// Swinging from a hook (attach kind Swing): a pendulum on a rope of length
// HookSwing.Offset.y below the hook (the spline's t = 0 point). The swing
// plane is upright, across the hook's x axis, turned to the character's side.
//  * first frame: the rope direction from the hook to the body; the entry
//    velocity keeps its speed but is laid across the rope;
//  * the velocity's part across the plane eases out (FrictionX), the rest
//    by FrictionZ; past AngleMax going up, AngleFriction slows it more;
//  * gravity (HookSwing.Gravity) and stick input along the plane (Push)
//    drive it; the rope direction moves with it and the speed is kept;
//  * the body hangs from the hook by HookSwing.Offset in the rope frame.
// Step 1 picks the clip by the swing's energy (EnergyHiMin): the high loop
// is scrubbed by the cycle phase (angle / AngleMax), advancing at most one
// cycle per CycleTimeMin, otherwise the hang loop plays.
// @func 0x00156AC8 Character::HandleState38
bool Character::HandleState38(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* swing = reinterpret_cast<HookSwingData*>(StateData(1));
    const float dt = msg.dt;

    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // The swing plane: upright, across the hook's x axis, on the character's side.
    ape::Matrix34 plane = data->spline->GetWorld();
    plane.yAxis = kSwingUp;
    plane.xAxis = Cross3(kSwingUp, plane.xAxis);
    plane.zAxis = Cross3(plane.xAxis, kSwingUp);
    ape::Matrix34NormalizeAxes(plane);
    if (Dot3(plane.xAxis, transform.xAxis) < 0.0f) {
        plane.xAxis = Scaled(plane.xAxis, -1.0f);
        plane.zAxis = Scaled(plane.zAxis, -1.0f);
    }

    ape::Vec3 hook{};
    data->spline->EvaluatePosition(0.0f, hook, false);

    if (FramesInState(1) == 0) {
        ape::Vec3 toBody = {transform.translation.x - hook.x, transform.translation.y - hook.y,
                            transform.translation.z - hook.z, 0.0f};
        swing->direction = Normalized(toBody);
        const ape::Vec3& v = data->entryVelocity;
        const float speed = std::sqrt(Dot3(v, v));
        swing->velocity = Scaled(Normalized(WithoutAlong(v, swing->direction)), speed);
    }

    const float ropeLength = tuning.climbHookSwingOffset.y;
    const ape::Vec3 rope = Scaled(swing->direction, ropeLength);
    ape::Vec3 velocity = swing->velocity;

    // Friction across and along the plane.
    const ape::Vec3 across = Scaled(plane.xAxis, Dot3(velocity, plane.xAxis));
    const ape::Vec3 inPlane = {velocity.x - across.x, velocity.y - across.y, velocity.z - across.z, 0.0f};
    ape::Vec3 acrossEased{}, inPlaneEased{};
    ApproachExp3(acrossEased, objects::g_characterMoveClimbHookSwingFrictionX, dt, across, kZero3);
    ApproachExp3(inPlaneEased, objects::g_characterMoveClimbHookSwingFrictionZ, dt, inPlane, kZero3);
    velocity = {acrossEased.x + inPlaneEased.x, acrossEased.y + inPlaneEased.y, acrossEased.z + inPlaneEased.z, 0.0f};

    // Past the highest angle on the way up the swing slows down further.
    const float ropeAngle = crt::ACosF(std::clamp(-swing->direction.y, -1.0f, 1.0f));
    if (ropeAngle >= objects::g_characterMoveClimbHookSwingAngleMax * kDegToRad && velocity.y > 0.0f) {
        ape::Vec3 eased{};
        ApproachExp3(eased, objects::g_characterMoveClimbHookSwingAngleFriction, dt, velocity, kZero3);
        velocity = eased;
    }

    // Gravity and stick push, both across the rope.
    const float gravityScale =
        g_physicsGravityScalar * physics->gravityFactor * objects::g_characterMoveClimbHookSwingGravity;
    const ape::Vec3 gravity = Scaled(physics->gravity, gravityScale);
    ape::Vec3 pull = WithoutAlong(gravity, swing->direction);
    velocity = {velocity.x + pull.x * dt, velocity.y + pull.y * dt, velocity.z + pull.z * dt, 0.0f};
    if (input->magnitude > 0.0f) {
        const ape::Vec3 push = Scaled(plane.zAxis, Dot3(input->move, plane.zAxis) *
                                                       objects::g_characterMoveClimbHookSwingPush * dt);
        pull = WithoutAlong(push, swing->direction);
        velocity = {velocity.x + pull.x, velocity.y + pull.y, velocity.z + pull.z, 0.0f};
    }

    // Move along the arc, keeping the speed.
    const float speed = std::sqrt(Dot3(velocity, velocity));
    const ape::Vec3 moved = {rope.x + velocity.x * dt, rope.y + velocity.y * dt, rope.z + velocity.z * dt, 0.0f};
    swing->direction = Normalized(moved);
    velocity = WithoutAlong(velocity, swing->direction);
    const float left = std::sqrt(Dot3(velocity, velocity));
    if (left >= 1e-5f)
        velocity = Scaled(velocity, speed / left);
    swing->velocity = velocity;

    // The body frame: y up the rope, x across the plane, hung from the hook.
    ape::Matrix34 frame = plane;
    frame.yAxis = Scaled(swing->direction, -1.0f);
    frame.zAxis = Cross3(frame.xAxis, frame.yAxis);
    frame.xAxis = Cross3(frame.yAxis, frame.zAxis);
    const ape::Vec3 hang = RotateByMatrix(tuning.climbHookSwingOffset, frame);
    frame.translation = {hook.x - hang.x, hook.y - hang.y, hook.z - hang.z, 0.0f};
    ape::Matrix34NormalizeAxes(frame);
    physics->field_60 = frame;

    const int step = GetState(2);
    if (step == kHookSwing_Land) {
        SetState(2, kHookSwing_Swing);
        return false;
    }
    if (step != kHookSwing_Swing)
        return true;

    // Energy decides between the high loop and the hang loop.
    const float mass = physics->mass;
    const float gravityY = physics->gravity.y * g_physicsGravityScalar * physics->gravityFactor *
                           objects::g_characterMoveClimbHookSwingGravity;
    const float potential = -(gravityY * mass * ropeLength * (swing->direction.y + 1.0f));
    const float energy = 0.5f * mass * Dot3(velocity, velocity) + potential;
    const bool high = energy >= objects::g_characterMoveClimbHookSwingEnergyHiMin;

    // Cycle phase from the angle in the plane: 0..pi/2 forward up, pi..
    ape::Vec3 local{};
    ape::Matrix34InvRotateVector(local, swing->direction, plane);
    const float angle = crt::ATan2F(local.z, -local.y);
    const float swingAmount = std::clamp(angle / (objects::g_characterMoveClimbHookSwingAngleMax * kDegToRad), -1.0f, 1.0f);
    const float a = swingAmount * kPi * 0.5f;
    const bool backward = Dot3(velocity, transform.zAxis) < 0.0f;
    float phase;
    if (backward)
        phase = kPi - a;
    else
        phase = a >= 0.0f ? a : a + kTwoPi;

    components::AnimComponent* anim = AnimOf(this);
    const bool wasHigh = (swing->flags & kHookSwing_High) != 0;
    if (FramesInState(2) != 0 && wasHigh == high) {
        // Advance towards the phase, at most one cycle per CycleTimeMin.
        float delta = phase - swing->phase;
        if (delta < 0.0f)
            delta += kTwoPi;
        delta = std::min(delta, kTwoPi / objects::g_characterMoveClimbHookSwingCycleTimeMin * dt);
        phase = swing->phase + delta;
    } else {
        if (high)
            anim->PlayAnim(0.0f, 0.25f, 0.0f, 0.0f, kClip_HookSwingHigh, 0, false, -1, 0);
        else
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_HookSwingHang, 0, true, -1, 0);
        swing->flags = (swing->flags & ~kHookSwing_High) | (high ? kHookSwing_High : 0);
    }
    swing->phase = phase;
    if (swing->flags & kHookSwing_High) {
        const float cycles = phase / kTwoPi;
        anim->SetLayerTime(cycles - std::trunc(cycles), true, 0);
    }
    return true;
}

namespace {

// Layer 1 data while walking a rail.
struct RailData {
    float halfLengthT;   // +0x00 half the collision depth as a fraction of the rail's length (at most 0.5)
    float speed;         // +0x04 signed speed along the rail
};
// Layer 2 data while walking a rail.
struct RailWalkData {
    camera::CameraMode* camera;   // +0x00 the orbit camera pushed while sprinting, may be null
    uint32_t flags;               // +0x04 top byte: speed class (0 walk, 1 run, 2 sprint); kRail_* bits
};
constexpr uint32_t kRail_SpeedClassShift = 24;
constexpr uint32_t kRail_Backward = 0x00800000u;       // walking towards t = 0
constexpr uint32_t kRail_Sprinting = 0x00400000u;      // sprint held, direction latched
constexpr uint32_t kRail_SprintBackward = 0x00200000u; // the latched sprint direction

// AttachSplineData::flags bits of the rail.
constexpr uint16_t kRail_CameraForward = 0x0800;  // a player walks the way the camera looks
constexpr uint16_t kRail_KeepStartEnd = 0x0080;   // the t = 0 end does not let the character off
constexpr uint16_t kRail_KeepFarEnd = 0x0100;     // the t = 1 end does not let the character off

enum RailStep : int { kRail_Land = 0, kRail_Idle = 1, kRail_Walk = 2, kRail_Turn = 5, kRail_Leave = 6 };
// Walk / run / sprint loops (0x00ACB088).
constexpr uint32_t kRailWalkClips[3] = {0x73F6F4DCu, 0x0BFFA4F8u, 0x4C0FE86Du};
constexpr uint32_t kClip_RailTurnaround = 0x43D4B15Du;
constexpr int kAbility_ClimbRailSprint = 0x1D;   // NOTE: index from use; held with action 3
constexpr uint32_t kComp_Fx = 0x17;
constexpr float kRailStickCone = 1.0471976f;     // 60 degrees

} // namespace

// Walking a rail (attach kind Rail): a narrow beam the character balances
// along. Stick input within 60 degrees of the beam drives it (squared stick
// times Rail.SpeedMaxRun, or SpeedMaxSprint while the sprint ability is
// held, which also glows the character and pushes a sprint orbit camera);
// speed changes by at most Rail.Accel per second, the loop clip and its
// speed follow the speed class. Pushing back turns around (with the
// turnaround clip or a Rail.TurnAroundTime spin). Reaching an end stops,
// and an end tagged to let go (and not locked by the attach) leaves the
// rail for the ground state.
// Steps (layer 2): 0 land, 1 idle, 2 walk, 5 turn around, 6 leave.
// @func 0x00150710 Character::HandleState33
bool Character::HandleState33(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* rail = reinterpret_cast<RailData*>(StateData(1));
    auto* walk = reinterpret_cast<RailWalkData*>(StateData(2));
    const float dt = msg.dt;
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));

    auto speedClass = [&]() { return int(walk->flags >> kRail_SpeedClassShift); };
    // Ends the sprint: the glow goes and the sprint camera is removed.
    auto endGlow = [&]() {
        auto* fx = static_cast<components::FxComponent*>(GetComponent(kComp_Fx));
        if (fx && fx->CurrentMode() == components::FxComponent::kMode_Glow)
            fx->SetMode(components::FxComponent::kMode_None);
    };
    auto dropCamera = [&]() {
        if (camera::CameraMode* mode = walk->camera) {
            mode->camera->RemoveMode(objects::g_characterMoveClimbRailSuperCamEaseTime, mode);
            delete walk->camera;
            walk->camera = nullptr;
        }
    };

    if (msg.type == StateMachine::kMsg_Exit) {
        const bool sprintEnds = msg.layer <= 2 || (GetState(2) == kRail_Walk && speedClass() == 2);
        if (sprintEnds) {
            endGlow();
            if (GetState(2) == kRail_Walk)
                dropCamera();
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    ape::world::ApeSplineInstance* spline = data->spline;
    const ape::ApeSpline& path = spline->GetSplineDef()->m_spline;
    const bool reversedNow = (data->flags & kSidle_Reversed) != 0;

    // Wanted direction: the stick, or for a player on a camera-forward rail
    // the way the camera looks.
    ape::Vec3 wish = input->move;
    bool cameraForward = false;
    if ((data->flags & kRail_CameraForward) && (classBits & kClass_Player)) {
        cameraForward = true;
        wish = g_game->camera->transform.zAxis;
        wish.y = 0.0f;
        ape::Vec3Normalize(wish);
    }
    ape::Vec3 tangent{};
    spline->EvaluateTangent(data->t, tangent, false);
    float along = Dot3(tangent, wish);
    if ((data->flags & kSidle_ForwardOnly) && along < 0.0f)
        along = 0.0f;
    float stick = 0.0f;
    bool backward = false;
    if (ape::AngleFromCosine(std::fabs(along)) <= kRailStickCone) {
        stick = input->magnitude;
        backward = along < 0.0f;
    }

    // The part of the rail the character's body fits on.
    auto lowT = [&]() { return std::max(data->field_4C, 0.0f) + rail->halfLengthT; };
    auto highT = [&]() { return std::min(data->field_50, 1.0f) - rail->halfLengthT; };
    float tLow = lowT();
    float tHigh = highT();

    if (shooting) {
        shooting->canAim = true;
        shooting->hideReticle = true;
        shooting->canAttack = true;
    }

    components::AnimComponent* anim = AnimOf(this);
    const int step = GetState(2);
    if (step == kRail_Leave) {
        physics->SetMovementMode(1);
        SetState(0, 0);
        return false;
    }

    if (step == kRail_Land) {
        if (FramesInState(2) == 0) {
            const AttachKindInfo& kind = kAttachKinds[GetState(1)];
            const float blend = (kind.flags & kAttachKind_BlendLand) ? float(g_characterMoveClimbLandBlendTime) : 0.0f;
            anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kind.landClip, 0, false, -1, 0);
            PlayCharacterScript(0, true);
            StartScriptByName(ape::TempFormat("%s_Attach_%s_Land", static_cast<const CharacterDef*>(def)->animPrefix, kind.name),
                              0, true);
            const bool reversed = Dot3(tangent, transform.zAxis) < 0.0f;
            data->flags = uint16_t((data->flags & ~kSidle_Reversed) | (reversed ? kSidle_Reversed : 0));
            rail->halfLengthT = std::min(physics->CollisionSize().z / path.GetLength(), 0.5f);
            tLow = lowT();
            tHigh = highT();
            data->t = std::max(tLow, std::min(data->t, tHigh));
        }
        if (anim->IsDone(0, false) || stick >= tuning.groundJoyMinWalk) {
            SetState(2, kRail_Idle);
            return false;
        }
    } else if (step == kRail_Idle) {
        rail->speed = 0.0f;
        if (shooting && (shooting->aiming || shooting->phase != 0)) {
            if (FramesInState(2) == 0 || anim->IsDone(0, false))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kAttachKinds[0].idleClip, 0, false, -1, 0);
        } else {
            const bool wantsMove = stick >= tuning.groundJoyMinWalk;
            if (backward != reversedNow && (wantsMove || cameraForward)) {
                SetState(2, kRail_Turn);
                return false;
            }
            if (wantsMove) {
                const bool room = reversedNow ? data->t > tLow : data->t < tHigh;
                if (room) {
                    SetState(2, kRail_Walk);
                    walk->flags = (walk->flags & ~kRail_Backward) | (backward ? kRail_Backward : 0);
                    return false;
                }
                // At the end: an end tagged to let go takes the character off.
                physics::SplineSurface surface;
                surface.value_04 = -1.0f;
                surface.value_08 = -1.0f;
                physics::ReadSplineSurface(spline, &surface);
                const bool leave = reversedNow ? (surface.flags & physics::SplineSurface::kFlag_A8EA59B1) && !(data->flags & kRail_KeepStartEnd)
                                               : (surface.flags & physics::SplineSurface::kFlag_A8EA59B2) && !(data->flags & kRail_KeepFarEnd);
                if (leave) {
                    SetState(2, kRail_Leave);
                    return false;
                }
            }
        }
        if (FramesInState(2) == 0 || anim->IsDone(0, false)) {
            const float blend = FramesInState(2) == 0 ? -1.0f : 0.0f;
            anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kAttachKinds[GetState(1)].idleClip, 0, true, -1, 0);
        }
    } else if (step == kRail_Walk) {
        const float sign = backward ? -1.0f : 1.0f;
        const float deflection = stick >= tuning.groundJoyMinWalk ? stick : 0.0f;
        float target = deflection * deflection * tuning.climbRailSpeedMaxRun;
        if (AbilityUsable(kAbility_ClimbRailSprint) && input->IsHeld(kAction_Sprint)) {
            const bool sprinting = (walk->flags & kRail_Sprinting) != 0;
            if (sprinting || stick >= tuning.groundJoyMinWalk) {
                if (!sprinting)
                    walk->flags = (walk->flags & ~kRail_SprintBackward) | (backward ? kRail_SprintBackward : 0);
                target = tuning.climbRailSpeedMaxSprint * ((walk->flags & kRail_SprintBackward) ? -1.0f : 1.0f);
            }
            walk->flags |= kRail_Sprinting;
        } else {
            target *= sign;
            walk->flags &= ~kRail_Sprinting;
        }

        const float maxChange = objects::g_characterMoveClimbRailAccel * dt;
        const float change = std::clamp(target - rail->speed, -maxChange, maxChange);
        const float newSpeed = rail->speed + change;
        const bool stopped = (walk->flags & kRail_Backward) ? newSpeed >= 0.0f : newSpeed <= 0.0f;
        if (stopped || (shooting && shooting->aiming)) {
            SetState(2, kRail_Idle);
            return false;
        }
        rail->speed = newSpeed;

        const float stepT = rail->speed / path.GetLength() * dt;
        float t = data->t + stepT;
        if (SplineIsClosed(data->spline)) {
            t += 1.0f;
            t -= std::trunc(t);
        }
        const float clamped = std::clamp(t, tLow, tHigh);
        data->t = clamped;
        if (clamped != t) {
            physics::SplineSurface surface;
            surface.value_04 = -1.0f;
            surface.value_08 = -1.0f;
            physics::ReadSplineSurface(spline, &surface);
            const bool leave = (stepT < 0.0f && (surface.flags & physics::SplineSurface::kFlag_A8EA59B1) && !(data->flags & kRail_KeepStartEnd)) ||
                               (stepT > 0.0f && (surface.flags & physics::SplineSurface::kFlag_A8EA59B2) && !(data->flags & kRail_KeepFarEnd));
            SetState(2, leave ? kRail_Leave : kRail_Idle);
            return false;
        }

        // Speed class: walk, run (above SpeedMaxWalk) or sprint (above SpeedMaxRun).
        const float absSpeed = std::fabs(rail->speed);
        const int cls = absSpeed > tuning.climbRailSpeedMaxRun ? 2 : absSpeed > tuning.climbRailSpeedMaxWalk ? 1 : 0;
        const int oldCls = speedClass();
        if (FramesInState(2) == 0 || cls != oldCls) {
            // Swap the loop, keeping the stride phase.
            float phase = 0.5f;
            if (FramesInState(2) != 0) {
                const float time = anim->LayerTime(true, 0);
                phase = time - std::trunc(time);
            }
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kRailWalkClips[cls], 0, true, -1, 0);
            anim->SetLayerTime(phase, true, 0);
        }
        if (cls != oldCls) {
            if (cls == 2) {
                if (auto* fx = static_cast<components::FxComponent*>(GetComponent(kComp_Fx)))
                    fx->SetMode(components::FxComponent::kMode_Glow);
                GameCamera* gameCamera = g_game->camera;
                if ((classBits & kClass_Player) && gameCamera) {
                    camera::CameraMode* top = gameCamera->TopMode();
                    if (top->GetType() == camera::kCamMode_Default) {
                        walk->camera = new camera::OrbitCameraMode(gameCamera, this, camera::kOrbit_Sprint);
                        gameCamera->PushMode(objects::g_characterMoveClimbRailSuperCamEaseTime, walk->camera, false);
                    }
                }
            } else {
                endGlow();
                dropCamera();
            }
        }
        walk->flags = (walk->flags & ((1u << kRail_SpeedClassShift) - 1)) | (uint32_t(cls) << kRail_SpeedClassShift);
        const float animSpeed = cls == 2 ? tuning.climbRailAnimSpeedSprint
                              : cls == 1 ? tuning.climbRailAnimSpeedRun
                                         : tuning.climbRailAnimSpeedWalk;
        anim->SetLayerSpeed(absSpeed / animSpeed, 0);
    } else if (step == kRail_Turn) {
        const float turnTime = objects::g_characterMoveClimbRailTurnAroundTime;
        if (objects::g_characterMoveClimbRailTurnaroundAnim) {
            if (FramesInState(2) == 0)
                anim->PlayAnim(1.0f, turnTime * 0.25f, 0.0f, turnTime, kClip_RailTurnaround, 0, false, -1, 0);
            if (StopAnim(0, false)) {
                data->flags ^= kSidle_Reversed;
                SetState(2, kRail_Idle);
                return false;
            }
        } else {
            // Spin half a turn over TurnAroundTime.
            const float time = TimeInState(2);
            if (time >= turnTime) {
                data->turnYaw = 0.0f;
                data->flags ^= kSidle_Reversed;
                SetState(2, kRail_Idle);
                return false;
            }
            data->turnYaw = time * kPi / turnTime;
        }
    }

    // The character's frame: z along the rail across the body's length,
    // y up, turned by the turnaround spin.
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    spline->EvaluatePosition(data->t, frame.translation, false);
    const float ahead = std::clamp(data->t + rail->halfLengthT, 0.0f, 1.0f);
    const float behind = std::clamp(data->t - rail->halfLengthT, 0.0f, 1.0f);
    if (std::fabs(ahead - behind) >= 0.0001f) {
        ape::Vec3 a{}, b{};
        spline->EvaluatePosition(ahead, a, false);
        spline->EvaluatePosition(behind, b, false);
        frame.zAxis = {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f};
    } else {
        spline->EvaluateTangent(data->t, frame.zAxis, false);
    }
    if (data->flags & kSidle_Reversed)
        frame.zAxis = Scaled(frame.zAxis, -1.0f);
    frame.xAxis = Cross3(frame.yAxis, frame.zAxis);
    frame.yAxis = Cross3(frame.zAxis, frame.xAxis);
    ape::Matrix34 spin;
    ape::Matrix34RotationY(data->turnYaw, spin);
    ape::Matrix34PreMultiply(frame, spin);
    ape::Matrix34NormalizeAxes(frame);
    physics->field_60 = frame;
    classBits |= kClass_GrindFrame;
    return true;
}

namespace {

// Layer 1 data while climbing a pole or a chain.
struct PoleData {
    float halfLengthT;                    // +0x00 half the body height as a fraction of the pole's length (at most 0.5; poles only)
    float speed;                          // +0x04 signed climbing speed along the pole (towards t = 1 is positive)
    float slipSpeed;                      // +0x08 ice: sliding speed along the pole
    float roll;                           // +0x0C turnaround spin about the facing axis (radians), eased back to 0
    float landOffset;                     // +0x10 forward offset left over from the landing, eased to 0
    audio::VoiceId superVoice;            // +0x14 sound of the super charge
    camera::DefaultCameraMode* superCamera;   // +0x18 camera whose settings the super charge changed
};

// AttachSplineData::flags bit of the pole.
constexpr uint16_t kPole_Ice = 0x4000;    // icy pole: the character slides down it

enum PoleStep : int {
    kPole_Land = 0, kPole_Idle = 1, kPole_ClimbUp = 2, kPole_ClimbDown = 3,
    kPole_SuperCharge = 4, kPole_SuperUp = 5, kPole_SuperDown = 6,
};
constexpr int kAttachKind_Chain = 3;
constexpr int kAbility_PoleSuper = 0x1F;
constexpr uint32_t kAction_PoleSuper = 13;          // the super button (same action as the super grind)
constexpr uint64_t kClass_OnPole = 0x80;            // NOTE: set every update, same bit as kClass_StateBusy
constexpr uint64_t kClass_PoleSuperSlide = 0x2000;
constexpr uint32_t kAttachKind_BlendLandPole = 0x10000000u;   // NOTE: the pole tests this bit for the land blend
constexpr uint32_t kType_PoleCarrier = 44;          // a RopeEntity: its world object orients the pole

// Idle clips facing up / hanging reversed (0x00ACB0A8 on the stack).
constexpr uint32_t kPoleIdleClips[2] = {0x8C78FE81u, 0x93101FADu};
// Climb loops up / down (0x00ACB0B0), picked by direction xor reversed.
constexpr uint32_t kPoleClimbClips[2] = {0xC64044B2u, 0x373A2CF9u};
// Super slide start / loop clips for steps 5 and 6 (records at 0x00ACB0B8).
constexpr uint32_t kPoleSuperStartClips[2] = {0x340F3861u, 0x6C38C468u};
constexpr uint32_t kPoleSuperLoopClips[2] = {0x964FD2A5u, 0x5E5129BEu};
constexpr uint32_t kClip_PoleSuperChargeStart = 0xEBF8F43Au;
constexpr uint32_t kClip_PoleSuperChargeLoop = 0xACC2B7ACu;

// Length of a spline instance's path (0x0074CFB0).
// @func 0x0074CFB0 SplineLength
float SplineLength(const ape::world::ApeSplineInstance* spline)
{
    return spline->GetSplineDef()->m_spline.GetLength();
}


ApproachProfile ProfileOf(const ape::TuningVec3& v)
{
    return {v.Get()[0], v.Get()[1], v.Get()[2]};
}

} // namespace

// Climbing a pole (state 35) or a chain (state 36). The stick moves the
// character along the pole as it looks on screen: only the part of the
// stick within Pole.InputAngleLimit of the pole's screen direction counts
// (fading out up to the limit's second angle). Steps (layer 2):
//   0 land: the land clip and script, the facing is taken from the pole;
//     after LandTimeMin stick or super input cut it short.
//   1 idle, 2/3 climb up/down at up to Climb.Pole.SpeedMax (Pole.Accel), a
//     pole bending past TurnaroundAngle turns the character over (spun back
//     in with TurnaroundParams).
//   4 super charge (super button held): Pole.SuperMode 0 shoots off as soon
//     as the stick points along the pole, mode 1 on release; the default
//     camera gets the Pole.Super* settings while charging.
//   5/6 super slide up/down at SuperSpeedMax (SuperAccel), glowing, until the
//     speed drops to the normal range (mode 1 after SuperDelay, else once
//     the button was released) and normal climbing resumes.
// Icy poles (kPole_Ice) add a slide under Ice.SlipGravity with SlipFriction;
// sliding off an end that lets go drops the character. The body hangs at
// Climb.Pole.Offset from the pole, turned towards the facing spline, the
// carrier object or (chains) kept at its facing, blended in by RotParams.
// @func 0x00153A28 Character::HandleState35
bool Character::HandleState35(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* pole = reinterpret_cast<PoleData*>(StateData(1));
    const float dt = msg.dt;
    auto* fx = static_cast<components::FxComponent*>(GetComponent(kComp_Fx));

    if (msg.type == StateMachine::kMsg_Exit) {
        const bool leavingSuper = msg.layer == 2 && uint32_t(msg.state) >= kPole_SuperCharge &&
                                  uint32_t(msg.newState) < kPole_SuperCharge;
        if (msg.layer <= 1 || leavingSuper) {
            PlayCharacterScript(0, true);
            if (fx && fx->CurrentMode() == components::FxComponent::kMode_Glow)
                fx->SetMode(components::FxComponent::kMode_None);
            audio::StopVoice(pole->superVoice, true);
            if (camera::DefaultCameraMode* cam = pole->superCamera) {
                cam->targetSettings.fov = g_cameraDefaultFOV.Get();
                cam->targetSettings.lookAheadXZ = g_cameraDefaultLookAheadXZ.Get();
                cam->targetSettings.lookAheadY = g_cameraDefaultLookAheadY.Get();
                cam->targetSettings.lookAtYUpInterp = g_cameraDefaultLookAtYUpInterp.Get();
                cam->targetSettings.lookAtYDownInterp = g_cameraDefaultLookAtYDownInterp.Get();
                pole->superCamera = nullptr;
            }
            SetClassBit(kClass_PoleSuperSlide, false);
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    SetClassBit(kClass_OnPole, true);
    ape::world::ApeSplineInstance* spline = data->spline;
    const bool isChain = GetState(1) == kAttachKind_Chain;
    ape::Vec3 tangent{};
    spline->EvaluateTangent(data->t, tangent, false);

    // Stick along the pole as seen through the camera.
    float stick = input->magnitude;
    bool backward = false;
    if (stick >= 1e-5f) {
        ape::Vec3 onScreen = tangent;
        ape::Matrix34RotateVectorInPlace(onScreen, g_game->mainView->view);
        onScreen.z = 0.0f;
        ape::Vec3Normalize(onScreen);
        const ape::Vec3 push{input->move.x, -input->move.z, 0.0f, 0.0f};
        const float along = Dot3(onScreen, push);
        const float* limit = g_characterMoveClimbPoleInputAngleLimit.Get();
        const float off = ape::AngleFromCosine(std::fabs(along));
        const float fade = std::clamp((off - limit[0] * kDegToRad) / ((limit[1] - limit[0]) * kDegToRad), 0.0f, 1.0f);
        stick *= 1.0f - fade;
        backward = along < 0.0f;
        if (backward && (data->flags & kSidle_ForwardOnly)) {
            backward = false;
            stick = 0.0f;
        }
    }

    if (!isChain)
        pole->halfLengthT = std::min(physics->CollisionSize().y / SplineLength(spline), 0.5f);

    components::AnimComponent* anim = AnimOf(this);
    const bool reversed = (data->flags & kSidle_Reversed) != 0;
    const bool superHeld = AbilityUsable(kAbility_PoleSuper) && input->IsHeld(kAction_PoleSuper);
    // Moves along the pole at `speed`; false when an end stopped it.
    auto advance = [&](float speed) {
        const float t = data->t + speed / SplineLength(spline) * dt;
        const float clamped = std::clamp(t, pole->halfLengthT, 1.0f - pole->halfLengthT);
        data->t = clamped;
        return clamped == t;
    };
    // Climbing control in 0..1 from the stick.
    auto climbControl = [&]() {
        const float k = std::min((stick - tuning.climbJoyMin) / (1.0f - tuning.climbJoyMin), 1.0f);
        return k > 0.0f ? k : 0.0f;
    };

    const int step = GetState(2);
    switch (step) {
    case kPole_Land: {
        if (FramesInState(2) == 0) {
            const AttachKindInfo& kind = kAttachKinds[GetState(1)];
            const float blend = (kind.flags & kAttachKind_BlendLandPole) ? float(g_characterMoveClimbLandBlendTime) : 0.0f;
            anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kind.landClip, 0, false, -1, 0);
            PlayCharacterScript(0, true);
            StartScriptByName(ape::TempFormat("%s_Attach_%s_Land", static_cast<const CharacterDef*>(def)->animPrefix, kind.name),
                              0, true);
            // Poles: hang reversed when the pole runs against the body's up
            // (unless it is forward only); chains are always climbed reversed.
            bool flip = true;
            if (!isChain)
                flip = Dot3(tangent, transform.yAxis) < 0.0f && !(data->flags & kSidle_ForwardOnly);
            data->flags = uint16_t((data->flags & ~kSidle_Reversed) | (flip ? kSidle_Reversed : 0));
            data->t = std::clamp(data->t, pole->halfLengthT, 1.0f - pole->halfLengthT);
            if (data->flags & kPole_Ice) {
                const ape::Vec3 flat{data->entryVelocity.x, 0.0f, data->entryVelocity.z, 0.0f};
                pole->slipSpeed = Dot3(tangent, flat);
            }
            // Start from where the body is, eased onto the pole offset.
            ape::Vec3 onPole{};
            spline->EvaluatePosition(data->t, onPole, false);
            const ape::Vec3 center = physics->BodyCenter();
            const ape::Vec3 rel{onPole.x - center.x, onPole.y - center.y, onPole.z - center.z, 0.0f};
            pole->landOffset = Dot3(transform.zAxis, rel) - tuning.climbPoleOffset.z;
        } else {
            pole->landOffset = ApproachWithProfile(pole->landOffset, 0.0f, dt,
                                                        ProfileOf(g_characterMoveClimbPoleLandInterp), nullptr);
        }
        const bool cutShort = TimeInState(2) >= g_characterMoveClimbPoleLandTimeMin &&
                              (stick >= tuning.climbJoyMin || superHeld);
        if (anim->IsDone(0, false) || cutShort) {
            pole->landOffset = 0.0f;
            SetState(2, kPole_Idle);
            return false;
        }
        break;
    }
    case kPole_Idle: {
        if (superHeld) {
            SetState(2, kPole_SuperCharge);
            return false;
        }
        PlayCharacterScript(0, true);
        audio::StopVoice(pole->superVoice, true);
        pole->speed = 0.0f;
        const float low = pole->halfLengthT;
        float high = 1.0f - pole->halfLengthT;
        if (data->flags & kPole_Ice)
            high -= g_characterMoveClimbPoleIceEndDist / SplineLength(spline);
        const bool room = backward ? data->t > low : data->t < high;
        if (stick >= tuning.climbJoyMin && room) {
            SetState(2, backward ? kPole_ClimbDown : kPole_ClimbUp);
            return false;
        }
        if (FramesInState(2) == 0)
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kPoleIdleClips[reversed ? 1 : 0], 0, true, -1, 0);
        break;
    }
    case kPole_ClimbUp:
    case kPole_ClimbDown: {
        float target = climbControl() * tuning.climbPoleSpeedMax;
        if (backward)
            target = -target;
        if (superHeld)
            target = 0.0f;
        const float maxChange = g_characterMoveClimbPoleAccel * dt;
        const float change = std::clamp(target - pole->speed, -maxChange, maxChange);
        const float newSpeed = pole->speed + change;
        if (step == kPole_ClimbUp ? newSpeed <= 0.0f : newSpeed >= 0.0f) {
            SetState(2, kPole_Idle);
            return false;
        }
        // Heading the way the body is upright: a pole bending too far from
        // vertical turns the character over.
        if ((step == kPole_ClimbDown) != reversed) {
            const float up = reversed ? -tangent.y : tangent.y;
            if (ape::AngleFromCosine(up) >= g_characterMoveClimbPoleTurnaroundAngle * kDegToRad) {
                data->flags ^= kSidle_Reversed;
                pole->roll = kPi;
                SetState(2, kPole_Idle);
                return false;
            }
        }
        pole->speed = newSpeed;
        if (!advance(pole->speed)) {
            SetState(2, kPole_Idle);
            return false;
        }
        if (FramesInState(2) == 0) {
            const int clip = (reversed ? 1 : 0) ^ (step == kPole_ClimbDown ? 1 : 0);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kPoleClimbClips[clip], 0, true, -1, 0);
        }
        anim->SetLayerSpeed(std::fabs(pole->speed) / tuning.climbPoleAnimSpeed, 0);
        break;
    }
    case kPole_SuperCharge: {
        if (FramesInState(2) == 0) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PoleSuperChargeStart, 0, false, -1, 0);
            PlayCharacterScript(kClip_PoleSuperChargeStart, false);
            pole->superVoice = audio::PlaySound(sounds[3], nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
            GameCamera* gameCamera = g_game->camera;
            camera::CameraMode* top = gameCamera ? gameCamera->TopMode() : nullptr;
            if (top && top->GetType() == camera::kCamMode_Default) {
                auto* cam = static_cast<camera::DefaultCameraMode*>(top);
                pole->superCamera = cam;
                cam->targetSettings.fov = g_characterMoveClimbPoleSuperFOV;
                cam->targetSettings.lookAheadXZ = g_characterMoveClimbPoleSuperLookAheadXZ;
                cam->targetSettings.lookAheadY = g_characterMoveClimbPoleSuperLookAheadY;
                cam->targetSettings.lookAtYUpInterp = g_characterMoveClimbPoleSuperLookAtYUpInterp;
                cam->targetSettings.lookAtYDownInterp = g_characterMoveClimbPoleSuperLookAtYDownInterp;
            }
        }
        if (!AbilityUsable(kAbility_PoleSuper)) {
            SetState(2, kPole_Idle);
            return false;
        }
        // Shoot off along the pushed direction while there is room: at once
        // in SuperMode 0, on release otherwise.
        const bool room = backward ? data->t > pole->halfLengthT : data->t < 1.0f - pole->halfLengthT;
        const bool held = input->IsHeld(kAction_PoleSuper);
        if (stick >= tuning.climbJoyMin && room && (g_characterMoveClimbPoleSuperMode == 0 || !held)) {
            SetState(2, backward ? kPole_SuperDown : kPole_SuperUp);
            return false;
        }
        if (!held) {
            SetState(2, kPole_Idle);
            return false;
        }
        if (anim->IsDone(0, false)) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PoleSuperChargeLoop, 0, true, -1, 0);
            PlayCharacterScript(kClip_PoleSuperChargeLoop, false);
        }
        break;
    }
    case kPole_SuperUp:
    case kPole_SuperDown: {
        // Layer 3 state 1 remembers that the slide was let go.
        if (!(stick >= tuning.climbJoyMin && superHeld))
            SetState(3, 1);
        const float k = climbControl();
        const int superMode = g_characterMoveClimbPoleSuperMode;
        float target;
        if (superMode == 0) {
            target = input->IsHeld(kAction_PoleSuper) ? float(g_characterMoveClimbPoleSuperSpeedMax) : k * tuning.climbPoleSpeedMax;
            if (backward)
                target = -target;
        } else if (FramesInState(2) == 0 || TimeInState(2) < g_characterMoveClimbPoleSuperDelay) {
            // Mode 1 launches at full speed and keeps it for SuperDelay.
            target = step == kPole_SuperUp ? float(g_characterMoveClimbPoleSuperSpeedMax)
                                           : -float(g_characterMoveClimbPoleSuperSpeedMax);
            pole->speed = target;
        } else {
            target = k * tuning.climbPoleSpeedMax;
            if (backward)
                target = -target;
        }
        const float maxChange = g_characterMoveClimbPoleSuperAccel * dt;
        const float change = std::clamp(target - pole->speed, -maxChange, maxChange);
        if (std::fabs(pole->speed + change) <= tuning.climbPoleSpeedMax && (superMode == 1 || GetState(3) == 1)) {
            SetState(2, step - 3);   // back to climbing the same way
            return false;
        }
        pole->speed += change;
        if (!advance(pole->speed)) {
            SetState(2, kPole_Idle);
            return false;
        }
        const int dir = step - kPole_SuperUp;
        if (FramesInState(2) == 0) {
            anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, kPoleSuperStartClips[dir], 0, false, -1, 0);
            PlayCharacterScript(ape::HashNameNoCase(ape::TempFormat("Super_Pole_%s_Start", dir == 0 ? "Up" : "Down")), false);
        } else if (anim->IsDone(0, false)) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kPoleSuperLoopClips[dir], 0, true, -1, 0);
        }
        if (fx)
            fx->SetMode(components::FxComponent::kMode_Glow);
        SetClassBit(kClass_PoleSuperSlide, true);
        break;
    }
    default:
        break;
    }

    // Ice: slide under gravity along the pole; sliding off an end that lets
    // go drops the character.
    if (data->flags & kPole_Ice) {
        const float accel = physics->ScaledGravity().y * g_characterMoveClimbPoleIceSlipGravity * tangent.y;
        const bool against = accel * pole->speed < 0.0f;
        const float friction = g_characterMoveClimbPoleIceSlipFriction.At(against ? 1 : 0);
        const float maxSlip = g_characterMoveClimbPoleIceSlipSpeedMax;
        pole->slipSpeed = std::clamp(pole->slipSpeed * (1.0f - friction * 60.0f * dt) + accel * dt, -maxSlip, maxSlip);
        const float t = data->t + pole->slipSpeed / SplineLength(spline) * dt;
        const float clamped = std::clamp(t, pole->halfLengthT, 1.0f - pole->halfLengthT);
        data->t = clamped;
        if (clamped != t) {
            physics::SplineSurface surface;
            surface.value_04 = -1.0f;
            surface.value_08 = -1.0f;
            physics::ReadSplineSurface(spline, &surface);
            const bool letGo = (t < pole->halfLengthT && (surface.flags & physics::SplineSurface::kFlag_A8EA59B1)) ||
                               (t > 1.0f - pole->halfLengthT && (surface.flags & physics::SplineSurface::kFlag_A8EA59B2));
            if (letGo) {
                physics->SetMovementMode(2);
                SetState(0, 1);
                SetState(1, 0);
                return false;
            }
            pole->slipSpeed = 0.0f;
        }
    } else {
        data->t = std::clamp(data->t, pole->halfLengthT, 1.0f - pole->halfLengthT);
    }

    // The body frame: y along the part of the pole the body covers.
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    const float half = reversed ? -pole->halfLengthT : pole->halfLengthT;
    ape::Vec3 top{}, bottom{};
    spline->EvaluatePosition(data->t + half, top, false);
    spline->EvaluatePosition(data->t - half, bottom, false);
    frame.yAxis = {top.x - bottom.x, top.y - bottom.y, top.z - bottom.z, 0.0f};
    float span = std::sqrt(Dot3(frame.yAxis, frame.yAxis));
    if (span >= 1e-5f) {
        frame.yAxis = Scaled(frame.yAxis, 1.0f / span);
    } else {
        spline->EvaluateTangent(data->t, frame.yAxis, false);
        if (reversed)
            frame.yAxis = Scaled(frame.yAxis, -1.0f);
        span = physics->CollisionSize().y * 2.0f;
    }

    if (isChain) {
        // Chains keep the body's facing.
        frame.xAxis = Cross3(frame.yAxis, transform.zAxis);
        frame.zAxis = Cross3(frame.xAxis, frame.yAxis);
        ape::Matrix34NormalizeAxes(frame);
    } else {
        if (data->facing) {
            // Face from the facing spline towards the pole.
            ape::Vec3 from{};
            data->facing->EvaluatePosition(data->t, from, false);
            frame.zAxis = {top.x - from.x, top.y - from.y, top.z - from.z, 0.0f};
            frame.xAxis = Cross3(frame.yAxis, frame.zAxis);
            frame.zAxis = Cross3(frame.xAxis, frame.yAxis);
        } else {
            // Oriented by the pole's object, or the entity carrying it.
            ape::Matrix34 ref = spline->GetWorld();
            auto* carrier = static_cast<Entity*>(spline->GetUserData(kObjectTag_Entity));
            if (carrier && carrier->HasTypeBit(kType_PoleCarrier) &&
                    static_cast<RopeEntity*>(carrier)->GetObject(false))
                ref = static_cast<RopeEntity*>(carrier)->GetObject(false)->GetWorld();
            frame.xAxis = Cross3(frame.yAxis, ref.xAxis);
            frame.zAxis = Cross3(frame.xAxis, frame.yAxis);
            frame.xAxis = Cross3(frame.yAxis, frame.zAxis);
        }
        ape::Matrix34NormalizeAxes(frame);

        // Blend from the current facing (stood up along the pole) by
        // RotParams over the time spent on the pole.
        ape::Matrix34 current = transform;
        current.yAxis = frame.yAxis;
        current.xAxis = Cross3(current.yAxis, current.zAxis);
        current.zAxis = Cross3(current.xAxis, current.yAxis);
        ape::Matrix34NormalizeAxes(current);
        ape::Quat from{}, to{}, blended{};
        ape::QuatFromMatrix34(from, current);
        ape::QuatFromMatrix34(to, frame);
        const float k = ApproachWithProfile(0.0f, 1.0f, TimeInState(1), ProfileOf(g_characterMoveClimbPoleRotParams), nullptr);
        ape::QuatSlerp(blended, from, to, k);
        ape::Matrix34 rotation;
        ape::Matrix34FromQuat(rotation, blended, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        frame.xAxis = rotation.xAxis;
        frame.yAxis = rotation.yAxis;
        frame.zAxis = rotation.zAxis;
        ape::Matrix34NormalizeAxes(frame);
    }

    // The turnaround spin eases out.
    pole->roll = ApproachWithProfile(pole->roll, 0.0f, dt, ProfileOf(g_characterMoveClimbPoleTurnaroundParams), nullptr);
    ape::Matrix34 spin;
    ape::Matrix34RotationZ(pole->roll, spin);
    ape::Matrix34PreMultiply(frame, spin);

    // Hang the body at the pole offset (plus what is left of the landing
    // offset) from the top of the covered span.
    ape::Vec3 offset = tuning.climbPoleOffset;
    offset.z += pole->landOffset;
    ape::Matrix34RotateVectorInPlace(offset, frame);
    const float reach = span * 0.5f;
    frame.translation = {(top.x + bottom.x) * 0.5f + frame.yAxis.x * reach - offset.x,
                         (top.y + bottom.y) * 0.5f + frame.yAxis.y * reach - offset.y,
                         (top.z + bottom.z) * 0.5f + frame.yAxis.z * reach - offset.z, 0.0f};
    physics->field_60 = frame;
    SetClassBit(kClass_GrindFrame, true);
    SetAbilityBits3(kAbility_PoleSuper, step >= kPole_SuperCharge ? 2 : 1);
    return true;
}

namespace {

// Layer 1 data while riding a track.
struct TrackData {
    float halfLengthT;     // +0x00 half the collision depth as a fraction of the track's length
    float speed;           // +0x04 speed along the track (never backward)
    float speedMax;        // +0x08 this track's top speed (spline tag or SpeedMinMaxJump.y)
    float speedMin;        // +0x0C least speed, scaled with the top speed
    float jumpSpeed;       // +0x10 vertical speed of a jump
    float sideSpeed;       // +0x14 sideways speed of a transfer jump
    float height;          // +0x18 height above the track
    float side;            // +0x1C sideways offset from the track
    float lean;            // +0x20 roll into the curves (radians)
    uint8_t pad24[8];
    uint32_t flags;        // +0x2C kTrack_*
    camera::CameraMode* camera;   // +0x30 the mode pushed for the ride, may be null
    float cameraRise;      // +0x34 extra camera height after a transfer, eased back to 0
};
constexpr uint32_t kTrack_LeanClipMask = 0xC0000000u;   // lean clip playing (0..2, 3 = none)
constexpr int kTrack_LeanClipShift = 30;
constexpr uint32_t kTrack_Transferred = 0x20000000u;    // jumped across to another track
constexpr uint32_t kTrack_NoFarEnd = 0x10000000u;       // NOTE: running past t = 1 does not leave; setter unknown

enum TrackStep : int { kTrack_Land = 0, kTrack_Ride = 1, kTrack_Jump = 2 };
enum TrackCamMode : int { kTrackCam_None = 0, kTrackCam_Fixed = 1, kTrackCam_Follow = 2, kTrackCam_Keep = 3 };
constexpr uint32_t kTrackCam_KeepOnTop = 4;              // CamMode bit 2
constexpr uint32_t kSplineKindMask_Track = 1u << 13;

constexpr uint32_t kClip_TrackLand = 0xA07A5A90u;
constexpr uint32_t kClip_TrackAir = 0x58750DF1u;
// Ride clips: straight, leaning one way, the other (0x00ACB134).
constexpr uint32_t kTrackLeanClips[3] = {0xA0790879u, 0xA07A68ACu, 0x6F290DF7u};
// Jump clips by jump (single / double) and transfer direction (0x00ACB140).
constexpr uint32_t kTrackJumpClips[2][3] = {{0xA079BCD3u, 0x68FDDFE0u, 0x68FDDFE6u},
                                             {0xFBBE0C64u, 0x046C8F31u, 0x046C8F37u}};
constexpr uint32_t kAction_TrackJump = 0;
constexpr uint32_t kAction_TrackHoldStraight = 17;   // NOTE: only read while a shooting component exists
constexpr uint32_t kVar_AttachSurface = 0xBC55788Du;
const ape::Vec3 kWorldUp = {0.0f, 1.0f, 0.0f, 0.0f};

float TrackJumpHeight(int jump)
{
    return jump == 0 ? float(objects::g_characterMoveClimbTrackJumpHeightSingle)
                     : float(objects::g_characterMoveClimbTrackJumpHeightDouble);
}

float TrackHalfLengthT(const components::PhysicsComponent* physics, const ape::world::ApeSplineInstance* spline)
{
    return std::min(physics->CollisionSize().z / spline->GetSplineDef()->m_spline.GetLength(), 1.0f);
}

} // namespace

// Riding a track (attach kind Track): a rail the character speeds along
// with gravity, jumping (single, then double jump) and, when the stick
// points sideways at the jump, transferring to the nearest track within
// Track.TransferRadius. The character leans into the curves, the track can
// push its own camera (Track.CamMode: 1 fixed view behind, 2 track camera,
// 3 keep the one given) and running off an open end (or jumping off a
// track tagged to throw) hands over to the attach jump.
// @func 0x00158AD0 Character::HandleState41
bool Character::HandleState41(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* track = reinterpret_cast<TrackData*>(StateData(1));
    const float dt = msg.dt;

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 2)
            track->flags &= ~kTrack_Transferred;
        if (msg.layer <= 1) {
            PlayCharacterScript(0, true);
            if (camera::CameraMode* mode = track->camera) {
                mode->camera->RemoveMode(objects::g_characterMoveClimbTrackCamEaseTime, mode);
                delete mode;
                track->camera = nullptr;
            }
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    components::AnimComponent* anim = AnimOf(this);
    const float* speeds = objects::g_characterMoveClimbTrackSpeedMinMaxJump.Get();
    const float* gravityScale = objects::g_characterMoveClimbTrackGravity.Get();
    const float* camAngle = objects::g_characterMoveClimbTrackCamAngle.Get();
    const float* camOffsetRaw = objects::g_characterMoveClimbTrackCamOffset.Get();
    const ape::Vec3 camOffset = {camOffsetRaw[0], camOffsetRaw[1], camOffsetRaw[2], 0.0f};

    // Hands over to the attach jump; `onSurface` is the track's surface record.
    auto leaveTrack = [&](AttachJumpData& jump, const physics::SplineSurface& surface) {
        jump.continuation = ape::world::ApeTInstanceList<ape::world::ApeSplineInstance>::Find(surface.value_0C);
        if (jump.continuation)
            jump.flags |= kJump_Continuation;
        // (The console formats "Rocket%d failed to find tagged continuation spline '%s'" here, unused.)
        SetState(1, kAttach_Jump);
        CopyAttachJumpData(*reinterpret_cast<AttachJumpData*>(StateData(1)), jump);
        return false;
    };
    auto clearShootingFlags = [&](bool on) {
        if (shooting) {
            shooting->canAim = on;
            shooting->hideReticle = on;
            shooting->canAttack = on;
        }
    };
    auto playAirClip = [&]() {
        if (anim->IsDone(0, false))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_TrackAir, 0, true, -1, 0);
        data->flags |= kAttachFlag_0400;
        clearShootingFlags(false);
    };

    const int step = GetState(2);
    if (step == kTrack_Land) {
        physics::SplineSurface surface;
        surface.value_04 = -1.0f;
        surface.value_08 = -1.0f;
        physics::ReadSplineSurface(data->spline, &surface);
        ape::Vec3 pos{};
        ape::Vec3 tangent{};
        data->spline->Evaluate(data->t, pos, tangent, false);
        track->halfLengthT = TrackHalfLengthT(physics, data->spline);

        // Top speed from the track's tag; the least speed keeps its ratio.
        const float top = surface.value_08 >= 0.0f ? surface.value_08 : speeds[1];
        track->speedMax = top;
        track->speedMin = top >= speeds[1] ? speeds[0] : top * speeds[0] / speeds[1];
        const ape::Vec3 entry = {data->entryVelocity.x, 0.0f, data->entryVelocity.z, 0.0f};
        track->speed = std::clamp(Dot3(tangent, entry), track->speedMin, track->speedMax);

        GameCamera* gameCamera = g_game->camera;
        const int camMode = objects::g_characterMoveClimbTrackCamMode.Get() & 3;
        if ((classBits & kClass_Player) && camMode != kTrackCam_None && gameCamera) {
            if (camMode == kTrackCam_Fixed) {
                // A fixed view at CamOffset behind the landing point, pitched by CamAngle.x.
                ape::Matrix34 view = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
                view.zAxis = tangent;
                view.xAxis = Normalized(Cross3(view.yAxis, view.zAxis));
                view.yAxis = Cross3(view.zAxis, view.xAxis);
                view.translation = pos;
                ape::Vec3 eye{};
                ape::Matrix34TransformPoint(eye, camOffset, view);
                view.translation = eye;
                ape::Matrix34 pitch;
                ape::Matrix34RotationX(camAngle[0] * kDegToRad, pitch);
                ape::Matrix34PreMultiply(view, pitch);
                track->camera = new camera::FixedCameraMode(gameCamera, view, objects::g_characterMoveClimbTrackCamFOV, nullptr);
            } else if (camMode == kTrackCam_Follow) {
                const float rotation[2] = {camAngle[0] * kDegToRad, camAngle[1] * kDegToRad};
                track->camera = new camera::TrackCameraMode(gameCamera, this, camOffset, rotation,
                                                            objects::g_characterMoveClimbTrackCamFOV, false);
            }
            if (track->camera)
                gameCamera->PushMode(objects::g_characterMoveClimbTrackCamEaseTime, track->camera,
                                     (objects::g_characterMoveClimbTrackCamMode.Get() & kTrackCam_KeepOnTop) != 0);
        }
        clearShootingFlags(false);
        SetState(2, kTrack_Ride);
        return false;
    }

    if (step == kTrack_Ride) {
        track->jumpSpeed = 0.0f;
        track->sideSpeed = 0.0f;
        track->height = 0.0f;
        track->side = 0.0f;
        if (input->WentDown(kAction_TrackJump)) {
            physics::SplineSurface surface;
            surface.value_04 = -1.0f;
            surface.value_08 = -1.0f;
            physics::ReadSplineSurface(data->spline, &surface);
            if (!(surface.flags & physics::SplineSurface::kFlag_89962D6F)) {
                if (surface.flags & physics::SplineSurface::kFlag_9B828ACA) {
                    // This track throws the character off when jumping.
                    AttachJumpData jump{};
                    jump.fromKind = uint8_t(GetState(1));
                    jump.charge = 1.0f;
                    return leaveTrack(jump, surface);
                }
                SetState(2, kTrack_Jump);
                return false;
            }
        }
        const int sub = GetState(3);
        if (sub == 0) {
            if (FramesInState(3) == 0)
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_TrackLand, 0, false, -1, 0);
            if (anim->IsDone(0, false)) {
                SetState(3, 1);
                return false;
            }
            data->flags |= kAttachFlag_0400;
        } else if (sub == 1) {
            if (FramesInState(3) == 0) {
                clearShootingFlags(true);
                track->flags |= kTrack_LeanClipMask;   // force a clip below
            }
            // Lean clip from the stick across the track.
            uint32_t clip = 0;
            if (!shooting || !input->IsHeld(kAction_TrackHoldStraight)) {
                ape::Vec3 tangent{};
                data->spline->EvaluateTangent(data->t, tangent, false);
                const float across = Cross3(tangent, input->move).y;
                if (std::fabs(across) >= 0.25f)
                    clip = across >= 0.0f ? 2 : 1;
            }
            if (anim->IsDone(0, false) || clip != (track->flags >> kTrack_LeanClipShift)) {
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kTrackLeanClips[clip], 0, true, -1, 0);
                track->flags = (track->flags & ~kTrack_LeanClipMask) | (clip << kTrack_LeanClipShift);
            }
        }
    } else if (step == kTrack_Jump) {
        const float gravity = physics->ScaledGravity().y * gravityScale[1];
        if (FramesInState(3) == 0) {
            // Jump start (also on the double jump): launch speed for the
            // jump height, sideways transfer when the stick points across.
            const int jump = GetState(3);
            float height = TrackJumpHeight(jump);
            if (input->magnitude >= 0.25f) {
                ape::Vec3 here{};
                data->spline->EvaluatePosition(data->t, here, false);
                CharacterSplineQuery query(here, objects::g_characterMoveClimbTrackTransferRadius, this,
                                           kSplineKindMask_Track, data->spline);
                ape::ApeTArray<ape::world::ApeSplineInstance*> splines;
                auto filter = [](ape::world::ApeSplineInstance* candidate, void* user) {
                    return CharacterSplineFilter(candidate, static_cast<const CharacterSplineQuery*>(user));
                };
                ape::world::CollectSplinesNear(splines, here, filter, &query, query.radius);

                // The closest track on the stick's side that does not end
                // within TransferEndMin seconds of the ride.
                const float endMax = 1.0f - track->speed * objects::g_characterMoveClimbTrackTransferEndMin /
                                                data->spline->GetSplineDef()->m_spline.GetLength();
                ape::world::ApeSplineInstance* best = nullptr;
                float bestT = 0.0f;
                float bestDistance = 3.4028235e38f;
                ape::Vec3 bestPos{};
                ape::Vec3 bestTangent{};
                for (uint32_t i = 0; i < splines.Count(); ++i) {
                    ape::world::ApeSplineInstance* candidate = splines[i];
                    uint32_t segment = 0;
                    float distance = 0.0f;
                    const float t = candidate->FindClosestParam(here, &segment, &distance);
                    ape::Vec3 pos{};
                    ape::Vec3 tangent{};
                    candidate->Evaluate(t, pos, tangent, false);
                    ape::Vec3 toward{};
                    ape::Vec3Sub(toward, pos, here);
                    if (Dot3(toward, input->move) >= 0.0f && distance < bestDistance && t <= endMax) {
                        best = candidate;
                        bestT = t;
                        bestPos = pos;
                        bestTangent = tangent;
                        bestDistance = distance;
                    }
                }
                if (best) {
                    // Keep the character where it is: the height and the
                    // sideways offset are measured from the new track.
                    track->flags |= kTrack_Transferred;
                    track->height = transform.translation.y - bestPos.y;
                    track->cameraRise = here.y - bestPos.y;
                    height += std::max(-track->height, 0.0f);
                    const ape::Vec3 side = Normalized(Cross3(kWorldUp, bestTangent));
                    ape::Vec3 offset{};
                    ape::Vec3Sub(offset, transform.translation, bestPos);
                    track->side = Dot3(side, offset);
                    if (track->camera && track->camera->GetType() == camera::kCamMode_Track) {
                        auto* trackCamera = static_cast<camera::TrackCameraMode*>(track->camera);
                        trackCamera->sideOffset = track->side;
                        trackCamera->upOffset = track->cameraRise;
                    }
                    data->spline = best;
                    data->t = bestT;
                    track->halfLengthT = TrackHalfLengthT(physics, best);
                }
            }

            track->jumpSpeed = std::sqrt(-(height * 2.0f * gravity)) + std::max(track->jumpSpeed, 0.0f);
            int clip = 0;
            if (std::fabs(track->side) >= 1e-05f) {
                // Cover the sideways offset by the time the jump comes back down.
                float roots[2];
                float airTime = 0.65f;
                const int count = SolveQuadratic(gravity * 0.5f, track->jumpSpeed, -track->height, roots);
                if (count != 0)
                    airTime = roots[count - 1];
                track->sideSpeed = -track->side / (airTime + dt);
                clip = track->sideSpeed < 0.0f ? 2 : 1;
            }
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kTrackJumpClips[std::min(jump, 1)][clip], 0, false, -1, 0);
            EndClimbScript(data->script);
            playAirClip();
        } else {
            const int jump = GetState(3);
            if (input->WentDown(kAction_TrackJump) && jump < 1 && TrackJumpHeight(jump) > 0.0f) {
                SetState(3, uint8_t(jump + 1));
                return false;
            }
            // Flight: rise / fall and slide across to the track.
            float height = track->height + track->jumpSpeed * dt;
            track->jumpSpeed += gravity * dt;
            float side = track->side + track->sideSpeed * dt;
            track->height = height;
            track->side = side;
            if ((side < 0.0f) == (track->sideSpeed < 0.0f)) {
                // Crossed the track.
                track->side = side = 0.0f;
                track->sideSpeed = 0.0f;
            }
            if (height <= 0.0f && track->jumpSpeed <= 0.0f) {
                track->height = height = 0.0f;
            }
            if (side == 0.0f && height == 0.0f) {
                // Landed: back to riding, with the kind's FX script.
                SetState(2, kTrack_Ride);
                data->script = StartScript(
                    ape::HashNameNoCase(ape::TempFormat("Climb_%s_FX", kAttachKinds[GetState(1)].name)), 0, false);
                if (ape::ApeAnimScriptInstance* script = data->script) {
                    script->SetRemoveWhenFinished(false);
                    if (data->spline) {
                        ape::ApeAnimScriptVar* var = script->FindVar(kVar_AttachSurface);
                        if (var && var->GetType() == ape::AnimScriptVarType::Int)
                            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(data->surfaceVar);
                    }
                    ape::ApeAnimScriptInstance::Register(script);
                }
                return false;
            }
            playAirClip();
        }
    }

    // Speed along the track: gravity along the tangent, within the track's
    // limits (and the jump limit in the air).
    ape::Vec3 tangent{};
    data->spline->EvaluateTangent(data->t, tangent, false);
    const ape::Vec3 gravity = Scaled(physics->ScaledGravity(), gravityScale[0]);
    float speed = std::clamp(track->speed + Dot3(tangent, gravity) * dt, track->speedMin, track->speedMax);
    if (GetState(2) == kTrack_Jump)
        speed = std::min(speed, speeds[2]);
    track->speed = speed;

    const ape::ApeSpline& path = data->spline->GetSplineDef()->m_spline;
    float t = data->t + speed / path.GetLength() * dt;
    if (SplineIsClosed(data->spline)) {
        t += 1.0f;
        t -= std::trunc(t);
    }
    if (track->flags & kTrack_NoFarEnd)
        t = std::min(t, 1.0f);
    const float clamped = std::clamp(t, 0.0f, 1.0f);
    data->t = clamped;
    if (clamped != t) {
        physics::SplineSurface surface;
        surface.value_04 = -1.0f;
        surface.value_08 = -1.0f;
        physics::ReadSplineSurface(data->spline, &surface);
        const bool open = (t < 0.0f && !(surface.flags & physics::SplineSurface::kFlag_A8EA59B1)) ||
                          (t > 0.0f && !(surface.flags & physics::SplineSurface::kFlag_A8EA59B2));
        if (open) {
            AttachJumpData jump{};
            jump.fromKind = uint8_t(GetState(1));
            jump.flags |= kJump_OffEnd;
            if (GetState(2) == kTrack_Jump) {
                jump.flags |= kJump_InAir;
                if (GetVelocity().y > 0.0f)
                    jump.flags |= kJump_Rising;
            } else {
                jump.charge = objects::g_characterMoveClimbGrindAutoJumpCharge;
                const ape::Vec3 velocity = Scaled(tangent, track->speedMin);
                jump.field_00.x = velocity.x;
                jump.field_00.y = velocity.y;
                jump.field_00.z = velocity.z;
                jump.flags |= kJump_FromGround;
            }
            return leaveTrack(jump, surface);
        }
    }

    // The frame: z along the chord across the character's length (smooths
    // tight curves), raised by the jump height and shifted sideways.
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    data->spline->Evaluate(data->t, frame.translation, frame.zAxis, false);
    const float ahead = std::clamp(data->t + track->halfLengthT, 0.0f, 1.0f);
    const float behind = std::clamp(data->t - track->halfLengthT, 0.0f, 1.0f);
    if (std::fabs(ahead - behind) >= 0.0001f) {
        ape::Vec3 a{};
        ape::Vec3 b{};
        data->spline->EvaluatePosition(ahead, a, false);
        data->spline->EvaluatePosition(behind, b, false);
        ape::Vec3 chord{};
        ape::Vec3Sub(chord, a, b);
        frame.zAxis = Normalized(chord);
    }
    frame.xAxis = Normalized(Cross3(frame.yAxis, frame.zAxis));
    frame.yAxis = Cross3(frame.zAxis, frame.xAxis);

    ape::Matrix34 body = frame;
    body.translation.y += track->height;
    const ape::Vec3 shift = Scaled(body.xAxis, track->side);
    body.translation.x += shift.x;
    body.translation.y += shift.y;
    body.translation.z += shift.z;

    // Lean into the curve (not while jumping).
    float leanTarget = 0.0f;
    if (GetState(2) != kTrack_Jump) {
        const float turn = Cross3(transform.zAxis, body.zAxis).y;
        const float leanMax = objects::g_characterMoveClimbTrackLeanAngleMax * kDegToRad;
        leanTarget = std::clamp(-(objects::g_characterMoveClimbTrackLeanFactor * turn * track->speed), -leanMax, leanMax);
    }
    track->lean = ApproachExp(track->lean, leanTarget, objects::g_characterMoveClimbTrackLeanInterp, dt);
    ape::Matrix34 roll;
    ape::Matrix34RotationZ(track->lean, roll);
    ape::Matrix34PreMultiply(body, roll);
    ape::Matrix34NormalizeAxes(body);
    physics->field_60 = body;

    // A fixed track camera follows behind.
    if (track->camera && track->camera->GetType() == camera::kCamMode_Fixed) {
        auto* fixed = static_cast<camera::FixedCameraMode*>(track->camera);
        ape::Matrix34 view = frame;
        const ape::Vec3 viewShift = Scaled(frame.xAxis, track->side);
        view.translation.x += viewShift.x;
        view.translation.y += viewShift.y + track->cameraRise;
        view.translation.z += viewShift.z;
        const ape::Vec3 offset = RotateByMatrix(camOffset, view);
        view.translation.x += offset.x;
        view.translation.y += offset.y;
        view.translation.z += offset.z;
        ape::Matrix34 pitch;
        ape::Matrix34RotationX(camAngle[0] * kDegToRad, pitch);
        ape::Matrix34PreMultiply(view, pitch);
        fixed->SetView(view);
        fixed->fov = objects::g_characterMoveClimbTrackCamFOV;
        fixed->SetDepthOfField(false, 0.0f, 0.0f, ape::Vec3Length(offset), 1);
        const float* rise = objects::g_characterMoveClimbTrackCamYOffsetParams.Get();
        const ApproachProfile profile = {rise[0], rise[1], rise[2]};
        track->cameraRise = ApproachWithProfile(track->cameraRise, 0.0f, dt, profile, nullptr);
    }
    SetClassBit(kClass_SuperGrind, true);   // NOTE: same class bit 0x400 the grind uses
    SetClassBit(kClass_GrindFrame, true);
    return true;
}

namespace {

// Layer 0 data the attach jump hands to the air state (FallStateData seen
// with the fields the launch fills).
struct AttachLaunchMove {
    uint8_t pad00[0x30];
    uint32_t moveFlags;                              // +0x30
    uint8_t pad34[4];
    float aaTime;                                    // +0x38 time before air control returns
    ape::world::ApeSplineInstance* fromSpline;       // +0x3C the spline jumped off
    ape::world::ApeSplineInstance* continuation;     // +0x40 the spline aimed at, may be null
    float continuationT;                             // +0x44 position on it
    uint8_t pad48[8];
    float preApexTime;                               // +0x50 spring: time until shortly before the apex
};
// Layer 1 data of the super spire arc (layer 1 state 2).
struct SpireArcData {
    uint8_t pad00[0x60];
    ape::world::ApeSplineInstance* target;           // +0x60 the spline flown to
    ape::world::ApeSplineInstance* targetChild;      // +0x64 its child spline
    float targetT;                                   // +0x68 position on the target
    float flightTime;                                // +0x6C
};

constexpr uint8_t kJump_DropKick = 0x04;            // NOTE: copied to kAirJump_Kicked; name from use
constexpr uint8_t kJump_Flag10 = 0x10;              // NOTE: sets move bit 0x00100000, meaning unknown
// Attach kind flags read by the jump (same bits as the land flags).
constexpr uint32_t kAttachKind_JumpDropVertical = 0x08000000u;    // NOTE: shares kAttachKind_BlendLand's bit
constexpr uint32_t kAttachKind_JumpDropHorizontal = 0x04000000u;
constexpr uint8_t kAttachFrom_Spring = 9;
constexpr uint8_t kAttachFrom_Sidle = 10;
constexpr uint8_t kAttachFrom_11 = 11;              // NOTE: kind 11 not identified (handler 44)

// Move flags of the attach launch.
constexpr uint32_t kMove_AttachKindMask = 0x30000000u;
constexpr uint32_t kMove_AttachKindJump = 0x10000000u;
constexpr uint32_t kMove_Bit00400000 = 0x00400000u;      // NOTE: names from use
constexpr uint32_t kMove_Bit00100000 = 0x00100000u;
constexpr uint32_t kMove_FromSuperSpire = 0x00080000u;
constexpr uint32_t kMove_SpireArc = 0x005F0000u;         // bits the spire arc launch sets
constexpr uint64_t kClass_0800 = 0x800;                  // NOTE: class bit 11, meaning unknown
constexpr uint32_t kSuperSpireMode_Ballistic = 4;
constexpr uint32_t kClip_SuperSpireJump = 0x68907597u;
constexpr uint32_t kClip_Jump0800 = 0xAE71B8C2u;

// Splines a character hangs below: aim two body heights lower.
bool HangsBelow(uint8_t kind) { return kind == 4 || kind == 5 || kind == 7 || kind == 8 || kind == 9 || kind == 11; }

} // namespace

// The attach jump (layer 1 state 14, handler 47): leaves whatever attach
// the character was on. Plays the kind's jump clip (or the one handed in)
// and "<prefix>_Attach_<kind>_Jump". The upward speed is the kind's
// Climb.JumpPowerMax (or, from a height tag on the spline, the speed that
// reaches it), scaled by the charge above Climb.JumpChargeMin. On a super
// spire the jump flies to the continuation spline in SuperSpire.JumpTime
// (as an arc state or, with SuperSpire.Mode bit 2, a ballistic launch); a
// spline tagged with a target object launches at it within
// BallisticLaunchTime. Otherwise the speed adds to the current (or handed
// in) velocity unless the kind or tags drop it. Then layer 0 goes airborne.
// @func 0x0015E2D8 Character::HandleState47
bool Character::HandleState47(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    const auto* attach = reinterpret_cast<const AttachSplineData*>(StateData(0));
    const auto* jump = reinterpret_cast<const AttachJumpData*>(StateData(1));
    ape::world::ApeSplineInstance* fromSpline = attach->spline;

    physics::SplineSurface surface;
    surface.value_04 = -1.0f;
    surface.value_08 = -1.0f;
    if (fromSpline)
        physics::ReadSplineSurface(fromSpline, &surface);
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const uint8_t from = jump->fromKind;
    const AttachKindInfo& kind = kAttachKinds[from];
    components::AnimComponent* anim = AnimOf(this);
    if (!(jump->flags & kJump_InAir))
        anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, jump->field_20 ? jump->field_20 : kind.clip10, 0, false, -1, 0);
    StartScriptByName(ape::TempFormat("%s_Attach_%s_Jump", static_cast<const CharacterDef*>(def)->animPrefix, kind.name), 0, true);

    ape::world::ApeSplineInstance* continuation = jump->continuation;
    const float continuationT = jump->field_1C;
    const ape::Vec3 up = from == kAttachFrom_Spring ? transform.yAxis : ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
    const float gravity = physics->gravity.y * g_physicsGravityScalar.Get() * physics->gravityFactor;

    bool noAirControl = (jump->flags & kJump_OffEnd) || from == kAttachFrom_Spring;
    const bool dropKick = (jump->flags & kJump_DropKick) != 0;
    bool flag10 = (jump->flags & kJump_Flag10) != 0;
    const bool alongGuide = from != kAttachFrom_11;
    const bool strafeTime = from != kAttachFrom_Spring && from != kAttachFrom_Sidle && from != kAttachFrom_11;
    bool dropVertical = (kind.flags & kAttachKind_JumpDropVertical) != 0;
    bool dropHorizontal = (kind.flags & kAttachKind_JumpDropHorizontal) != 0;
    bool bit400000 = false;
    float aaTime = g_characterMoveClimbJumpAATimeMin.Get();
    float preApex = 0.0f;
    ape::Vec3 launch{};   // velocity before the upward part

    float power = tuning.jumpPowerMaxDefault;
    if (fromSpline) {
        const float* powers = &tuning.climbJumpPowerMaxRail;
        power = powers[attach->jumpKind - 2];
        const float height = (from == kAttachFrom_Spring && !(classBits & kClass_0800)) ? surface.value_08 : surface.value_04;
        if (height >= 0.0f)
            power = std::sqrt(-(2.0f * height * gravity));
        flag10 = flag10 || (surface.flags & physics::SplineSurface::kFlag_1DFF78B4);
        dropVertical = dropVertical || (surface.flags & physics::SplineSurface::kFlag_29FAC943);
        noAirControl = noAirControl || (surface.flags & physics::SplineSurface::kFlag_D4069C65);
        bit400000 = (surface.flags & physics::SplineSurface::kFlag_89962D6F) && (surface.flags & physics::SplineSurface::kFlag_D4069C65);
    }
    const float chargeMin = g_characterMoveClimbJumpChargeMin.Get();
    power *= chargeMin + (1.0f - chargeMin) * jump->charge;

    // A spring jump with nowhere to go: time until shortly before the apex.
    if (from == kAttachFrom_Spring && !continuation)
        preApex = std::max(-(up.y * power) / gravity - g_characterMoveClimbSpringPreApexTime.Get(), 0.00001f);

    auto playLaunchFx = [&](uint32_t clip, float blend) {
        anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, clip, 0, false, -1, 0);
        PlayCharacterScript(kClip_SuperSpireJump, false);
        auto* fx = static_cast<components::FxComponent*>(GetComponent(kComp_Fx));
        if (fx && fx->CurrentMode() != components::FxComponent::kMode_Glow)
            fx->SetMode(components::FxComponent::kMode_Glow);
    };
    // Horizontal velocity and upward speed that reach `delta` in `time`.
    auto aimAt = [&](const ape::Vec3& delta, float distance, float time) {
        launch = {delta.x * distance / time, 0.0f, delta.z * distance / time, 0.0f};
        power = delta.y / time - 0.5f * gravity * time;
    };

    if (classBits & kClass_OnSuperSpire) {
        playLaunchFx(kClip_SuperSpireJump, 0.0f);
        ape::Vec3 target{};
        continuation->EvaluatePosition(continuationT, target, false);
        if (HangsBelow(continuation->GetKind())) {
            const float height = physics->CollisionSize().y;
            target = {target.x - 2.0f * up.x * height, target.y - 2.0f * up.y * height, target.z - 2.0f * up.z * height, 0.0f};
        }
        ape::Vec3 delta = {target.x - transform.translation.x, target.y - transform.translation.y, target.z - transform.translation.z, 0.0f};
        const float distance = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        if (distance >= 0.00001f) {
            delta.x /= distance;
            delta.z /= distance;
        }
        const float time = std::max(g_characterSuperSpireJumpTimeMin.Get(),
                                    std::min(distance / tuning.superSpirePowerMaxDefault, g_characterSuperSpireJumpTimeMax.Get()));
        aimAt(delta, distance, time);
        aaTime = time - g_characterSuperSpireJumpAATimeMin.Get();
        flag10 = true;
        noAirControl = true;

        if (!(uint32_t(g_characterSuperSpireMode.Get()) & kSuperSpireMode_Ballistic)) {
            // Fly the arc state: horizontal speed only, the arc does the rest.
            physics->SetMovementMode(components::kPhysMode_Air);
            physics->flags |= kPhys_Launch;
            physics->field_2A0 = launch;
            SetState(0, 1);
            auto* move = reinterpret_cast<AttachLaunchMove*>(StateData(0));
            move->fromSpline = fromSpline;
            move->continuation = continuation;
            move->continuationT = continuationT;
            move->moveFlags = (move->moveFlags | kMove_NoAirControl) & ~kMove_AttachKindMask;
            move->moveFlags |= kMove_AttachKindJump | kMove_SpireArc;
            SetState(1, 2);
            auto* arc = reinterpret_cast<SpireArcData*>(StateData(1));
            arc->target = continuation;
            arc->targetChild = ape::world::FindChildSpline(*continuation);
            arc->targetT = continuationT;
            arc->flightTime = time;
            return false;
        }
    } else if (classBits & kClass_0800) {
        playLaunchFx(kClip_Jump0800, 0.25f);
        flag10 = flag10 || continuation;
    } else if ((surface.flags & physics::SplineSurface::kFlag_D4069C65) && (surface.flags & physics::SplineSurface::kFlag_89962D6F) &&
               surface.value_0C) {
        // Launch at the object the spline names, at the current ground speed.
        if (ape::world::ApeObj* object = ape::world::FindObject(surface.value_0C, 0)) {
            const ape::Vec3 at = object->GetWorldPosition();
            ape::Vec3 delta = {at.x - transform.translation.x, at.y - transform.translation.y, at.z - transform.translation.z, 0.0f};
            const float distance = std::sqrt(delta.x * delta.x + delta.z * delta.z);
            if (distance >= 0.00001f) {
                delta.x /= distance;
                delta.z /= distance;
            }
            const ape::Vec3 velocity = GetVelocity();
            const float speed = std::max(std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z), 0.00001f);
            const float* window = g_characterSuperSpireBallisticLaunchTime.Get();
            const float time = std::max(window[0], std::min(distance / speed, window[1]));
            aimAt(delta, distance, time);
            dropVertical = true;
            dropHorizontal = true;
        }
        // NOTE: the console prints the missing object's name hash here.
    }

    bit400000 = bit400000 || (flag10 && continuation);

    // Launch: carry the old velocity unless dropped, then add the upward part.
    if (!(jump->flags & kJump_Rising)) {
        const ape::Vec3 carried = (jump->flags & kJump_FromGround) ? jump->field_00 : physics->field_250;
        if (!dropVertical)
            launch.y += carried.y;
        if (!dropHorizontal) {
            launch.x += carried.x;
            launch.z += carried.z;
        }
        physics->flags |= kPhys_Launch;
        physics->field_2A0 = {launch.x + up.x * power, launch.y + up.y * power, launch.z + up.z * power, 0.0f};
    }
    physics->SetMovementMode(components::kPhysMode_Air);
    SetState(0, 1);
    SetState(1, 1);

    auto* move = reinterpret_cast<AttachLaunchMove*>(StateData(0));
    move->preApexTime = preApex;
    move->aaTime = aaTime;
    uint32_t flags = move->moveFlags & ~(kMove_NoAirControl | kMove_AttachKindMask | kMove_Bit00100000 | kMove_FromSuperSpire |
                                         kMove_AlongGuide | kMove_NoStrafeTime | kMove_Bit00400000);
    flags |= kMove_AttachKindJump | kMove_NoKickClip;
    if (noAirControl) flags |= kMove_NoAirControl;
    if (flag10) flags |= kMove_Bit00100000;
    if (classBits & kClass_OnSuperSpire) flags |= kMove_FromSuperSpire;
    if (alongGuide) flags |= kMove_AlongGuide;
    if (strafeTime) flags |= kMove_NoStrafeTime;
    if (bit400000) flags |= kMove_Bit00400000;
    move->moveFlags = flags;
    move->fromSpline = fromSpline;
    move->continuation = continuation;
    move->continuationT = continuationT;

    uint32_t airWord = 0;
    std::memcpy(&airWord, StateData(1), sizeof(airWord));
    airWord = (airWord & ~kAirJump_Kicked) | (dropKick ? kAirJump_Kicked : 0);
    std::memcpy(StateData(1), &airWord, sizeof(airWord));
    return false;
}

namespace {

// Layer 1 data of the point attach (state 34).
struct PointData {
    ape::Vec3 facing;                        // +0x00 wanted facing (flat, unit; zero: keep)
    audio::VoiceId superVoice;               // +0x10 super spire aim loop sound
    camera::DefaultCameraMode* superCamera;  // +0x14 default camera whose settings the aim widened
    ape::world::ApeSplineInstance* superTarget;   // +0x18 highlighted spire the aim would reach
    float superTargetT;                      // +0x1C position on it
    float turnAngle;                         // +0x20 signed angle from the facing to `facing`
    float turnScrub;                         // +0x24 turn clip position (TurnMode 1/2), 0..1
    uint32_t flags;                          // +0x28 bits 30-31 turn clip playing, bit 29 keep script
};
constexpr uint32_t kPoint_TurnShift = 30;
constexpr uint32_t kPoint_TurnMask = 0xC0000000u;
constexpr uint32_t kPoint_KeepScript = 0x20000000u;   // NOTE: setter unknown

// Layer 2 data of the point attack step.
struct PointAttackData {
    ape::Matrix34 aimFrame;   // +0x00 frame the targeting looks along
    uint32_t attackName;      // +0x40 "<prefix>_Attack_Spire" hash
};

enum PointStep : int { kPoint_Land = 0, kPoint_Idle = 1, kPoint_SuperAim = 2, kPoint_Attack = 3 };
constexpr int kAbility_PointSuper = 0x1E;
constexpr int kAbility_PointAttack = 0x51;
constexpr int kAbility_Blocked24 = 0x24;      // NOTE: blocked while the point attack aims
constexpr uint32_t kAction_PointHold = 13;
constexpr uint32_t kAction_PointAttack = 4;
constexpr uint64_t kPointClass_Player = 0x1;
constexpr uint64_t kPointClass_KeepFacing = 0x2;
constexpr uint64_t kPointClass_SuperSpire = 0x200;
constexpr uint32_t kTypeBit_PointTarget = 3;
constexpr uint32_t kClip_PointSuperStart = 0xD96FD1DBu;
constexpr uint32_t kClip_PointSuperLoop = 0x6A1921EBu;
constexpr uint32_t kClip_PointAttackAim = 0xB269C10Bu;
constexpr uint32_t kClip_PointTurnScrub = 0xB96B91DAu;
// Idle / turn left / turn right (0x00ACB094).
constexpr uint32_t kPointTurnClips[3] = {0x958E3F7Du, 0x7EB41A73u, 0x7EB41A79u};
constexpr uint32_t kPointState_SuperOn = 0x55AA3208u;    // handed to slot 32
constexpr uint32_t kPointState_SuperOff = 0x5F9C0E46u;

// Spline kinds whose attach point sits a collision height above the spline
// (NOTE: from the arc preview; 4, 5, 7, 8, 9 and 11).
bool PointKindHangsBelow(int kind)
{
    return kind == 4 || kind == 5 || kind == 7 || kind == 8 || kind == 9 || kind == 11;
}

ape::Vec3 FlatUnit(const ape::Vec3& v)
{
    ape::Vec3 out{v.x, 0.0f, v.z, 0.0f};
    ape::Vec3Normalize(out);
    return out;
}

} // namespace

// Standing on a point (attach kind Point, a spire tip). The character turns
// on the spot towards the stick (or the camera / shooting aim), with turn
// clips (TurnMode 0) or a scrubbed turn clip (TurnMode 1/2), at the speed
// profile Climb.Point.TurnParams.
// Steps (layer 2): 0 land, 1 idle; holding action 13 enters 2, the super
// spire aim (highlighted spires in reach get an arc preview, the camera
// may widen per SuperSpire.Mode), or 3, the point attack: a type-bit-3
// target within Climb.Point.Attack.TargetParams that a launch at
// Attack.LaunchVel reaches unblocked is faced, and action 4 leaps at it
// with "<prefix>_Attack_Spire".
// @func 0x00151CA0 Character::HandleState34
bool Character::HandleState34(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* attach = reinterpret_cast<AttachSplineData*>(StateData(0));
    auto* point = reinterpret_cast<PointData*>(StateData(1));
    auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194());
    const bool isPlayer = (classBits & kPointClass_Player) != 0;
    const ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};
    const ape::Vec3 kUp{0.0f, 1.0f, 0.0f, 0.0f};

    auto defaultCamera = [&]() -> camera::DefaultCameraMode* {
        GameCamera* cam = g_game->camera;
        camera::CameraMode* mode = cam ? cam->TopMode() : nullptr;
        return mode && mode->GetType() == camera::kCamMode_Default ? static_cast<camera::DefaultCameraMode*>(mode)
                                                                   : nullptr;
    };

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 2 && GetState(2) == kPoint_SuperAim) {
            audio::StopVoice(point->superVoice, true);
            if (camera::DefaultCameraMode* cam = point->superCamera) {
                cam->targetSettings.fov = g_cameraDefaultFOV.Get();
                cam->targetSettings.angleMin = g_cameraDefaultAngleMin.Get();
                cam->targetSettings.angleMax = g_cameraDefaultAngleMax.Get();
                cam->angleInterp = g_cameraDefaultAngleInterp.Get();
                point->superCamera = nullptr;
            }
            if (!(point->flags & kPoint_KeepScript)) {
                PlayCharacterScript(0, true);
                SetTimeScale(kPointState_SuperOff, true);
            }
            SetClassBit(kPointClass_SuperSpire, false);
        }
        if (msg.layer <= 2 && GetState(2) == kPoint_Attack) {
            targeting->SetRange(0, nullptr, false);
            targeting->frame = nullptr;
            SetAbilityBlocked(kAbility_Blocked24, false);
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const float dt = msg.dt;
    components::AnimComponent* anim = AnimOf(this);

    // Turns towards point->facing and puts the character on the point.
    auto orient = [&]() -> bool {
        if ((attach->flags & kAttachFlag_0400) && isPlayer)
            point->facing = FlatUnit(g_game->camera->transform.zAxis);
        auto* aim = static_cast<components::ShootingComponent*>(EntityComponent25(this));
        if (aim && aim->aiming)
            point->facing = FlatUnit(aim->AimDirection());
        else if (!(classBits & kPointClass_KeepFacing) && input->magnitude >= tuning.groundJoyMinTurn)
            point->facing = input->move;

        ape::Quat rotation;
        ape::QuatFromMatrix34(rotation, transform);
        if (ape::Vec3NearlyEqual(1e-5f, point->facing, kZero)) {
            point->turnAngle = 0.0f;
        } else {
            float angle = ape::AngleFromCosine(ape::Vec3Dot(point->facing, transform.zAxis));
            if (ape::Vec3Dot(point->facing, transform.xAxis) < 0.0f)
                angle = -angle;
            point->turnAngle = angle;
            const float* params = objects::g_characterMoveClimbPointTurnParams.Get();
            const ApproachProfile profile{params[0] * kDegToRad, params[1], params[2]};
            const float step = ApproachWithProfile(0.0f, angle, dt, profile, nullptr);
            ape::Quat turn;
            ape::QuatFromAxisAngle(turn, kUp, step);
            ape::QuatMulInPlace(rotation, turn);
        }
        ape::Quat normalized;
        ape::QuatNormalize(normalized, rotation);
        CopyVec4(rotation, normalized);
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, rotation, kZero);
        attach->spline->EvaluatePosition(0.0f, frame.translation, false);
        ape::Matrix34NormalizeAxes(frame);
        physics->field_60 = frame;
        return true;
    };

    switch (GetState(2)) {
    case kPoint_Land: {
        point->facing = transform.zAxis;
        const AttachKindInfo& kind = kAttachKinds[GetState(1)];
        const float blend = (kind.flags & kAttachKind_BlendLand) ? objects::g_characterMoveClimbLandBlendTime.Get() : 0.0f;
        anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kind.landClip, 0, false, -1);
        PlayCharacterScript(0, true);
        StartScriptByName(ape::TempFormat("%s_Attach_%s_Land", static_cast<const CharacterDef*>(def)->animPrefix, kind.name), 0, true);
        SetState(2, kPoint_Idle);
        return false;
    }

    case kPoint_Idle: {
        if (AbilityUsable(kAbility_PointSuper) && input->IsHeld(kAction_PointHold)) {
            physics::SplineSurface surface;
            physics::ReadSplineSurface(attach->spline, &surface);
            if (!(surface.flags & physics::SplineSurface::kFlag_89962D6F)) {
                SetState(2, kPoint_SuperAim);
                return false;
            }
        }
        if (AbilityUsable(kAbility_PointAttack) && input->IsHeld(kAction_PointHold)) {
            SetState(2, kPoint_Attack);
            return false;
        }
        if (shooting && shooting->aiming) {
            if (FramesInState(2) == 0 || anim->IsDone(0, false))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kPointTurnClips[0], 0, false, -1);
        } else if (objects::g_characterMoveClimbPointTurnMode.Get() == 0) {
            // Turn clips: left / right once the angle passes TurnAngleMin.
            const float angle = point->turnAngle;
            uint32_t turn = 0;
            if (std::fabs(angle) >= objects::g_characterMoveClimbPointTurnAngleMin.Get() * kDegToRad)
                turn = angle < 0.0f ? 2 : 1;
            const uint32_t playing = point->flags >> kPoint_TurnShift;
            if (anim->IsDone(0, false) || (turn != 0 && turn != playing))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kPointTurnClips[turn], 0, turn == 0, -1);
            point->flags = (point->flags & ~kPoint_TurnMask) | (turn << kPoint_TurnShift);
        } else {
            // One turn clip scrubbed by the angle (TurnMode 2: always to an end).
            const float angle = point->turnAngle;
            const bool turning = std::fabs(angle) >= objects::g_characterMoveClimbPointTurnAngleMin.Get() * kDegToRad;
            const bool wasTurning = (point->flags >> kPoint_TurnShift) != 0;
            if (anim->IsDone(0, false) || turning != wasTurning) {
                anim->PlayAnim(turning ? 0.0f : 1.0f, 0.25f, 0.0f, 0.0f,
                               turning ? kClip_PointTurnScrub : kPointTurnClips[0], 0, !turning, -1);
                point->turnScrub = 0.5f;
            }
            point->flags = (point->flags & ~kPoint_TurnMask) | (turning ? 0x40000000u : 0u);
            if (turning) {
                float side = -angle / (objects::g_characterMoveClimbPointTurnAngleMax.Get() * kDegToRad);
                if (objects::g_characterMoveClimbPointTurnMode.Get() == 2)
                    side = angle >= 0.0f ? -1.0f : 1.0f;
                side = std::clamp(side, -1.0f, 1.0f);
                float delta = (side + 1.0f) * 0.5f - point->turnScrub;
                const float maxStep = objects::g_characterMoveClimbPointScrubMax.Get() * dt;
                if (std::fabs(delta) > maxStep)
                    delta *= maxStep / std::fabs(delta);
                point->turnScrub = std::clamp(point->turnScrub + delta, 0.0f, 1.0f);
                anim->SetLayerTime(point->turnScrub, true, 0);
            }
        }
        if (shooting) {
            shooting->canAim = true;
            shooting->hideReticle = true;
            shooting->canAttack = true;
        }
        SetAbilityBits3(kAbility_PointSuper, 1);
        SetAbilityBits3(kAbility_PointAttack, 1);
        return orient();
    }

    case kPoint_SuperAim: {
        if (FramesInState(2) == 0) {
            point->superVoice = audio::PlaySound(sounds[3], nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PointSuperStart, 0, false, -1);
            PlayCharacterScript(kClip_PointSuperStart, false);
            SetTimeScale(kPointState_SuperOn, true);
            SetClassBit(kPointClass_SuperSpire, true);
            if (isPlayer && (objects::g_characterSuperSpireMode.Get() & 1)) {
                if (camera::DefaultCameraMode* cam = defaultCamera()) {
                    point->superCamera = cam;
                    cam->targetSettings.fov = objects::g_characterSuperSpireCameraFOV.Get();
                    cam->targetSettings.angleMin = objects::g_characterSuperSpireCameraAngleMin.Get();
                    cam->angleInterp = 0.0f;
                    cam->targetSettings.angleMax = objects::g_characterSuperSpireCameraAngleMax.Get();
                }
            }
        }
        if (!AbilityUsable(kAbility_PointSuper) || !input->IsHeld(kAction_PointHold)) {
            point->superTarget = nullptr;
            anim->StopLayer(0);
            SetState(2, kPoint_Idle);
            return false;
        }
        if (anim->IsDone(0, false) && !anim->IsLoopingLayer(0)) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PointSuperLoop, 0, true, -1);
            PlayCharacterScript(kClip_PointSuperLoop, false);
        }
        // Screen aim: face where the camera looks.
        if (isPlayer && (objects::g_characterSuperSpireMode.Get() & 2)) {
            SetClassBit(kPointClass_KeepFacing, true);
            point->facing = FlatUnit(g_game->camera->transform.zAxis);
        }
        UpdateClimbHighlights(this);

        // The first highlighted spire flagged as the best target.
        point->superTarget = nullptr;
        for (int i = 0; i < 8; ++i) {
            if (highlightSplines[i] && (highlightFlags[i] & 2u)) {
                point->superTarget = highlightSplines[i];
                point->superTargetT = highlightT[i];
                break;
            }
        }
        if (point->superTarget) {
            // Arc preview: SuperSpirePowerMaxDefault horizontal speed, the
            // flight time kept within SuperSpire.ArcTime.
            TrajectoryQuery trace;
            trace.from = physics->BodyCenter();
            trace.gravity = physics->ScaledGravity();
            ape::Vec3 target;
            point->superTarget->EvaluatePosition(point->superTargetT, target, false);
            const float height = physics->CollisionSize().y;
            if (PointKindHangsBelow(point->superTarget->GetKind())) {
                target.x -= kUp.x * height;
                target.y -= kUp.y * height;
                target.z -= kUp.z * height;
            }
            const ape::Vec3 landing{target.x + kUp.x * height, target.y + kUp.y * height, target.z + kUp.z * height, 0.0f};
            const ape::Vec3 delta{landing.x - trace.from.x, landing.y - trace.from.y, landing.z - trace.from.z, 0.0f};
            ape::Vec3 horizontal{delta.x, 0.0f, delta.z, 0.0f};
            const float distance = ape::Vec3Length(horizontal);
            if (distance >= 1e-5f) {
                horizontal.x /= distance;
                horizontal.z /= distance;
            }
            const float* arcTime = objects::g_characterSuperSpireArcTime.Get();
            const float time = std::clamp(distance / tuning.superSpirePowerMaxDefault, arcTime[0], arcTime[1]);
            trace.velocity = {horizontal.x * distance / time, delta.y / time - 0.5f * trace.gravity.y * time,
                              horizontal.z * distance / time, 0.0f};
            trace.maxTime = time;
            trace.filterInfo = physics->filterInfo;
            trace.preview = aimArcObject;
            trace.capLength = objects::g_characterSuperSpireArcNearClip.Get();
            TrajectoryResult result;
            TraceTrajectory(result, trace);
            SetAbilityBits3(kAbility_PointSuper, 2);
        }
        if (aimArcObject)
            aimArcObject->SetVisible(point->superTarget != nullptr, false);
        return orient();
    }

    case kPoint_Attack: {
        auto* combat = static_cast<components::CombatComponent*>(EntityComponent03(this));
        auto* attackData = reinterpret_cast<PointAttackData*>(StateData(2));
        // Targets are looked for along the camera (player in the default
        // camera) or the character's own facing, from the body centre.
        const bool alongCamera = isPlayer && defaultCamera() != nullptr;
        ape::Matrix34 rotation;
        CopyRotation(rotation, alongCamera ? g_game->camera->transform : transform);
        ape::Matrix34FromRotationTranslation(attackData->aimFrame, rotation, physics->BodyCenter());

        if (FramesInState(2) == 0) {
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PointAttackAim, 0, true, -1);
            SetAbilityBlocked(kAbility_Blocked24, true);
            const float* params = objects::g_characterMoveClimbPointAttackTargetParams.Get();
            const float heights[2] = {-3.4028235e38f, 3.4028235e38f};
            const components::TargetingRange range(1, params[0], params[1], heights, params[2]);
            targeting->frame = &attackData->aimFrame;
            targeting->SetRange(0, &range, true);
            attackData->attackName =
                ape::HashNameNoCase(ape::TempFormat("%s_Attack_Spire", static_cast<const CharacterDef*>(def)->animPrefix));
        }
        if (!AbilityUsable(kAbility_PointAttack) || !input->IsHeld(kAction_PointHold)) {
            anim->StopLayer(0);
            SetState(2, kPoint_Idle);
            return false;
        }

        Entity* target = nullptr;
        if (targeting && targeting->NextTarget(0, nullptr) && targeting->NextTarget(0, nullptr)->HasTypeBit(kTypeBit_PointTarget))
            target = targeting->NextTarget(0, nullptr);
        if (target) {
            const float launchSpeed = objects::g_characterMoveClimbPointAttackLaunchVel.Get();
            const LaunchAtSpeedQuery launch(physics->BodyCenter(), kZero, target->GetAimPoint(), kZero, launchSpeed,
                                            physics->ScaledGravity().y, 7, false);
            ape::Vec3 direction;
            float flightTime = 0.0f;
            bool reachable = false;
            if (LaunchAtSpeed(launch, direction, flightTime)) {
                TrajectoryQuery trace;
                trace.from = launch.from;
                trace.gravity = {0.0f, launch.gravity, 0.0f, 0.0f};
                trace.velocity = {direction.x * launchSpeed, direction.y * launchSpeed, direction.z * launchSpeed, 0.0f};
                trace.maxTime = flightTime;
                trace.filterInfo = physics->filterInfo;
                trace.preview = aimArcObject;
                trace.capLength = objects::g_characterSuperSpireArcNearClip.Get();
                TrajectoryResult result;
                TraceTrajectory(result, trace);
                // Nothing in the way, or what is in the way is the target.
                reachable = !result.hitBody ||
                            physics::OwnerEntity(static_cast<const physics::WorldObject*>(result.hitBody)) == target;
            }
            if (!reachable) {
                target = nullptr;
            } else {
                const ape::Vec3& to = target->transform.translation;
                point->facing = FlatUnit({to.x - transform.translation.x, to.y - transform.translation.y,
                                          to.z - transform.translation.z, 0.0f});
                components::CombatAttack* attack =
                    input->WentDown(kAction_PointAttack) ? components::FindCombatAttack(attackData->attackName, false) : nullptr;
                if (attack) {
                    // Leap: air movement with the launch velocity, facing kept,
                    // layer 0 airborne (launched) and the attack queued.
                    combat->ResetState();
                    physics->SetMovementMode(components::kPhysMode_Air);
                    physics->SetSteering({direction.x * launchSpeed, direction.y * launchSpeed, direction.z * launchSpeed, 0.0f}, true);
                    ape::Quat facing;
                    ape::QuatFromMatrix34(facing, transform);
                    CopyVec4(physics->field_50, facing);
                    SetState(0, 1);
                    SetState(1, 3);
                    uint32_t& moveFlags = *reinterpret_cast<uint32_t*>(StateData(0) + 0x30);
                    moveFlags |= 0x40000000u | 0x800u;   // launched (see Character::Launch), NOTE: 0x800 unknown
                    combat->state = (combat->state & 0x03FFFFFFu) | 0x20000000u | 0x04000000u;
                    combat->queuedAttack = attack;
                    return true;
                }
                SetAbilityBits3(kAbility_PointAttack, 2);
            }
        }
        if (aimArcObject)
            aimArcObject->SetVisible(target != nullptr, false);
        return orient();
    }

    default:
        return orient();
    }
}

namespace {

constexpr int kAttachKindHandlerBase = 33;   // kStateHandlers index of attach kind 0

// Attach kinds (layer 1 states of state 3) the shared code singles out.
constexpr int kKind_Point = 1;
constexpr int kKind_Zipline = 4;
constexpr int kKind_Grind = 7;
constexpr int kKind_Track = 8;
constexpr int kKind_Spring = 9;
constexpr int kKind_Edge = 11;
constexpr int kKind_Vehicle = 12;

// AttachKindInfo::flags read by the shared attach code.
constexpr uint32_t kAttachKind_CombatInput = 0x40000000u;   // the attack and shoot buttons work
constexpr uint32_t kAttachKind_EndRays = 0x10000000u;       // rays along the spline find where it is blocked
constexpr uint32_t kAttachKind_LetGo = 0x02000000u;         // action 2 lets go of the spline
constexpr uint32_t kAttachKind_Ability37 = 0x01000000u;     // NOTE: sets ability 37's bits 3 while attached

// AttachSplineData::flags bits owned by state 3.
constexpr uint16_t kAttachFlag_BlockedStart = 0x0080;   // field_4C holds a blocked t
constexpr uint16_t kAttachFlag_BlockedEnd = 0x0100;     // field_50 holds a blocked t
constexpr uint16_t kAttachFlag_RaysDone = 0x0200;       // the end rays ran this frame
constexpr uint16_t kAttachFlag_Binocucom = 0x0800;      // the binocucom was opened while attached
constexpr uint16_t kAttachFlag_FxStarted = 0x8000;      // the kind's FX script was started

constexpr uint32_t kVar_AttachT = 0x1A8F0F2Du;   // float on the carrying entity's anim script: where the character is

constexpr int kAbility_AttachCombat = 36;     // NOTE: abilities named from use
constexpr int kAbility_SpringCharge = 33;
constexpr int kAbility_SpringJump = 35;
constexpr int kAbility_37 = 37;
constexpr uint32_t kAction_AttachJump = 0;
constexpr uint32_t kAction_LetGo = 2;
constexpr uint32_t kAction_AttachAttack = 4;
constexpr uint32_t kAction_Binocucom = 10;
constexpr uint32_t kAction_SpringCharge = 13;
constexpr uint32_t kAction_ShootFire = 18;    // NOTE: shooting action names from the input bits they feed
constexpr uint32_t kAction_ShootCharge = 25;
constexpr uint32_t kAction_ShootLockOn = 17;
constexpr uint64_t kClass_KeptOnAttachJump = kClass_OnSuperSpire | kClass_0800;
constexpr uint32_t kTypeBit_TargetableC = 5;

// TargetableDefC::hitFlags bits 29/30 (attributes 0x0264927C / 0xA499B8DA):
// such props do not block the climb end rays.
constexpr uint32_t kTargetableHit_NoClimbBlock = 0x60000000u;

// The definition of a TargetableC lets climb rays pass.
// @func 0x0074C79C TargetableLetsClimbRaysPass
bool TargetableLetsClimbRaysPass(const TargetableDefC* def)
{
    return (def->hitFlags & kTargetableHit_NoClimbBlock) != 0;
}

// Layer 1 data of the kinds whose fields the attach jump takes over.
struct PointJumpView {
    uint8_t pad00[0x18];
    ape::world::ApeSplineInstance* target;   // +0x18 super spire target
    float field_1C;                          // +0x1C
    uint8_t pad20[8];
    uint32_t flags;                          // +0x28
};
constexpr uint32_t kPointFlag_Jumped = 0x20000000u;
struct SpringJumpView {
    uint8_t pad00[0x28];
    float charge;                            // +0x28
    uint8_t pad2C[8];
    ape::world::ApeSplineInstance* target;   // +0x34
    float field_38;                          // +0x38
};
struct VehicleJumpView {
    uint8_t pad00[8];
    uint32_t field_08;                       // +0x08
};

// Sets the "where on the spline" variable of the anim script of the entity
// that carries the spline (rope, chain, ...).
void SetCarrierAttachT(ape::world::ApeSplineInstance* spline, float t)
{
    if (!spline)
        return;
    auto* carrier = static_cast<Entity*>(spline->GetRoot()->GetUserData(0x02235C33u));   // "pEntity"
    if (!carrier)
        return;
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(carrier->GetAnimScript());
    if (!script)
        return;
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_AttachT);
    if (var && var->GetType() == ape::AnimScriptVarType::Float)
        static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(t);
}

} // namespace

// The attach state: hanging on, riding or climbing a spline. Layer 1 holds
// the attach kind and every message goes on to that kind's handler; around
// it this state does what all kinds share:
//  * enter: the combat and shooting components are reset, the skin mode
//    goes back to the default;
//  * exit (layers 0/1): the kind's FX script ends; leaving the state stops
//    a running attack, tells the touched object (SwingContactTouch) and its
//    carrier's script that the character left, and unlocks and closes the
//    binocucom it opened;
//  * update: a spline that died, was hidden or whose kind the character may
//    no longer use drops it. The first frame pushes the object
//    (SwingContactPush), reads the spline's surface (ice, forward only) and
//    starts "Climb_<kind>_FX". The binocucom can be opened (and is closed by
//    its cancel buttons). Kinds with kAttachKind_EndRays cast two rays along
//    the spline from the body (Climb.ColRayRange) and remember where it is
//    blocked. After the kind's handler: let go (kinds with
//    kAttachKind_LetGo, with Climb.Spring / EdgeGrab.DetachImpulse), jump
//    (into the attach jump, layer 1 state 14), attack and shoot input, and
//    the point on the spline and the body's offset from it are recorded
//    (with Climb.Sync the character follows a moving spline);
//  * late update: a body pushed away from its attach point by more than
//    Climb.ColOffsetMax (per 1/60 s; vertically clamped by its y) for longer
//    than Climb.ColTimeMax is knocked off with Climb.ColImpulse (not for
//    ziplines, grinds, tracks, vehicles or splines carried by a character).
// @func 0x00137A28 Character::HandleState3
bool Character::HandleState3(const StateMessage& msg)
{
    using gameplay::StateMachine;
    if (!field_17C)
        return true;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics)
        return true;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* data = reinterpret_cast<AttachSplineData*>(StateData(0));
    CombatComponent* combat = CombatOf(this);
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));

    auto kindHandler = [&](int kind, const StateMessage& m) {
        const int index = kAttachKindHandlerBase + kind;
        if (kind < 0 || index >= int(sizeof(kStateHandlers) / sizeof(kStateHandlers[0])))
            return true;
        const StateHandler handler = kStateHandlers[index];
        return handler ? (this->*handler)(m) : true;
    };
    auto kindFlags = [&]() { return kAttachKinds[GetState(1)].flags; };
    // Off the spline into the fall.
    auto dropToAir = [&](const ape::Vec3* impulse) {
        if (impulse)
            physics->SetSteering(*impulse, true);
        physics->SetMovementMode(components::kPhysMode_Air);
        SetState(0, 1);
        SetState(1, 0);
    };

    // -- enter / exit ----------------------------------------------------------
    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer == 0) {
            if (combat)
                combat->ResetState();
            if (shooting) {
                shooting->canAim = false;
                shooting->hideReticle = false;
                shooting->canAttack = false;
            }
            skinMode = kSkin_Default;
            return true;
        }
        return kindHandler(msg.layer > 1 ? GetState(1) : msg.newState, msg);
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        const int kind = GetState(1);
        if (msg.layer <= 1 && data->script) {
            data->script->SetState(kScriptState_End);
            data->script->SetRemoveWhenFinished(true);
            data->script = nullptr;
        }
        if (msg.layer == 0) {
            if (combat && combat->IsAttacking())
                combat->ResetState();
            if (data->spline) {
                CharacterSwingContact contact;
                contact.character = this;
                contact.field_04 = physics->mass;
                contact.object = data->spline;
                contact.along = data->t;
                contact.field_28 = data->jumpKind;
                SwingContactTouch(contact);
                if (data->spline->GetRefCount() > 0)
                    SetCarrierAttachT(data->spline, 0.0f);
            }
            if (data->flags & kAttachFlag_Binocucom) {
                if (auto* bino = static_cast<components::BinocucomComponent*>(EntityGadget(this))) {
                    bino->SetLocked(false);
                    bino->Close();
                }
            }
        }
        return kindHandler(kind, msg);
    }

    // -- late update: pushed off the attach point --------------------------------
    if (msg.type == StateMachine::kMsg_LateUpdate) {
        const float dt = msg.dt;
        if (dt >= 1e-5f) {
            const float* offsetMax = objects::g_characterMoveClimbColOffsetMax.Get();
            const float maxXZ = offsetMax[0] * dt * 60.0f;
            const float maxY = offsetMax[1] * dt * 60.0f;
            const ape::Vec3 center = physics->BodyCenter();
            const float height = physics->CollisionSize().y;
            const ape::Vec3& up = transform.yAxis;
            const ape::Vec3 feet{center.x - up.x * height, center.y - up.y * height, center.z - up.z * height, 0.0f};
            const ape::Vec3 anchor{data->position.x + data->offset.x, data->position.y + data->offset.y,
                                   data->position.z + data->offset.z, 0.0f};
            ape::Vec3 pull{feet.x - anchor.x, feet.y - anchor.y, feet.z - anchor.z, 0.0f};
            const float vertical = std::clamp(Dot3(pull, up), -maxY, maxY);
            pull = {pull.x - up.x * vertical, pull.y - up.y * vertical, pull.z - up.z * vertical, 0.0f};

            float limit = maxXZ;
            const int kind = GetState(1);
            if (kind == kKind_Zipline || kind == kKind_Grind || kind == kKind_Track || kind == kKind_Vehicle)
                limit = FLT_MAX;
            if (ape::world::ApeSplineInstance* spline = data->spline; spline && spline->GetParent()) {
                auto* carrier = static_cast<Entity*>(spline->GetRoot()->GetUserData(0x02235C33u));
                if (carrier && carrier->GetCharacterComponent())
                    limit = FLT_MAX;
            }
            if (ape::Vec3Length(pull) > limit) {
                data->pulledTime += dt;
                if (data->pulledTime >= objects::g_characterMoveClimbColTimeMax) {
                    const float* k = objects::g_characterMoveClimbColImpulse.Get();
                    const ape::Vec3 impulse = RotateByMatrix({k[0], k[1], k[2], 0.0f}, transform);
                    dropToAir(&impulse);
                    return false;
                }
            } else {
                data->pulledTime = 0.0f;
            }
        }
        data->flags &= ~kAttachFlag_RaysDone;
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // -- update ----------------------------------------------------------------
    ape::world::ApeSplineInstance* spline = data->spline;
    if (spline) {
        const bool usable = spline->GetRefCount() > 0 && spline->IsVisible() &&
                            (!spline->GetParent() || spline->GetParent()->IsVisible()) &&
                            (AbilityControlMask(abilities, GetState(0)) & (1u << spline->GetKind()));
        if (!usable) {
            dropToAir(nullptr);
            return false;
        }
    }

    // First frame: push the object, read the surface, start the FX script.
    if (!(data->flags & kAttachFlag_FxStarted)) {
        if (spline) {
            CharacterSwingContact contact;
            contact.character = this;
            contact.field_04 = physics->mass;
            contact.impulse = data->entryVelocity;
            contact.object = spline;
            contact.along = data->t;
            contact.field_28 = data->jumpKind;
            SwingContactPush(contact);
            physics::SplineSurface surface;
            physics::ReadSplineSurface(spline, &surface);
            data->surfaceVar = surface.field_01;
            uint16_t flags = uint16_t(data->flags & ~(kPole_Ice | kSidle_ForwardOnly));
            if (surface.flags & physics::SplineSurface::kFlag_00011A6B)   // "Ice"
                flags |= kPole_Ice;
            if (surface.flags & physics::SplineSurface::kFlag_8B3AAEC9)
                flags |= kSidle_ForwardOnly;
            data->flags = flags;
        }
        data->script = StartScript(
            ape::HashNameNoCase(ape::TempFormat("Climb_%s_FX", kAttachKinds[GetState(1)].name)), 0, false);
        if (ape::ApeAnimScriptInstance* script = data->script) {
            script->SetRemoveWhenFinished(false);
            if (data->spline) {
                ape::ApeAnimScriptVar* var = script->FindVar(kVar_AttachSurface);
                if (var && var->GetType() == ape::AnimScriptVarType::Int)
                    static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(data->surfaceVar);
            }
            ape::ApeAnimScriptInstance::Register(script);
        }
        data->flags |= kAttachFlag_FxStarted;
    }

    // The binocucom can be used while attached.
    if (auto* bino = static_cast<components::BinocucomComponent*>(EntityGadget(this))) {
        if (!(data->flags & kAttachFlag_Binocucom) && input->WentDown(kAction_Binocucom) && CanUseBinocucom()) {
            bino->OpenView(0);
            data->flags |= kAttachFlag_Binocucom;
        } else if (!bino->IsLocked() && (data->flags & kAttachFlag_Binocucom) &&
                   (input->WentDown(kAction_BinocucomCancelB) || input->WentDown(kAction_BinocucomCancelA) ||
                    !AbilityUsable(kAbility_Binocucom))) {
            bino->Close();
        }
        if (data->flags & kAttachFlag_Binocucom) {
            if (bino->IsPutAway()) {
                bino->Close();
                data->flags &= ~kAttachFlag_Binocucom;
            }
            field_17C->ResetState();   // the controller's buttons belong to the gadget this frame
        }
    }
    if (spline)
        spline->GetRoot()->MarkDirty();

    // Once per frame: where along the spline the way is blocked.
    if (!(data->flags & kAttachFlag_RaysDone)) {
        data->field_4C = -FLT_MAX;
        data->field_50 = FLT_MAX;
        data->flags &= ~(kAttachFlag_BlockedStart | kAttachFlag_BlockedEnd);
        if ((kindFlags() & kAttachKind_EndRays) && spline) {
            ape::Vec3 tangent{};
            spline->EvaluateTangent(data->t, tangent, false);
            const float* range = objects::g_characterMoveClimbColRayRange.Get();
            const ape::Vec3 center = physics->BodyCenter();
            const float rise = physics->CollisionSize().y - range[1];
            const ape::Vec3& up = transform.yAxis;
            const ape::Vec3 from{center.x - up.x * rise, center.y - up.y * rise, center.z - up.z * rise, 0.0f};
            static constexpr float kSides[2] = {-1.0f, 1.0f};
            for (int end = 0; end < 2; ++end) {
                const float reach = kSides[end] * range[0];
                const ape::Vec3 to{from.x + tangent.x * reach, from.y + tangent.y * reach, from.z + tangent.z * reach,
                                   0.0f};
                physics::RayHit hit;
                if (!physics::CastRayClosest(from, to, physics->filterInfo, hit))
                    continue;
                Entity* blocker = hit.entity;
                if (blocker && blocker->HasTypeBit(kTypeBit_TargetableC) &&
                    TargetableLetsClimbRaysPass(static_cast<const TargetableDefC*>(blocker->def)))
                    continue;
                const ape::Vec3 point{from.x + (to.x - from.x) * hit.fraction, from.y + (to.y - from.y) * hit.fraction,
                                      from.z + (to.z - from.z) * hit.fraction, 0.0f};
                const float t = spline->FindClosestParam(point, nullptr, nullptr);
                if (end == 0) {
                    data->field_4C = t;
                    data->flags |= kAttachFlag_BlockedStart;
                } else {
                    data->field_50 = t;
                    data->flags |= kAttachFlag_BlockedEnd;
                }
            }
            // NOTE: Debug.Display.Climb draws the rays and the blocked points
            // on the console; the port has no debug drawing here.
        }
        data->flags |= kAttachFlag_RaysDone;
    }

    if (!kindHandler(GetState(1), msg))
        return false;

    // Letting go.
    if ((kindFlags() & kAttachKind_LetGo) && data->spline) {
        physics::SplineSurface surface;
        physics::ReadSplineSurface(data->spline, &surface);
        if (!(surface.flags & physics::SplineSurface::kFlag_89962D6F)) {
            if (input->WentDown(kAction_LetGo)) {
                ape::Vec3 impulse = ape::world::kWorldZero;
                if (GetState(1) == kKind_Edge) {
                    const float* k = objects::g_characterEdgeGrabDetachImpulse.Get();
                    impulse = RotateByMatrix({k[0], k[1], k[2], 0.0f}, transform);
                } else if (GetState(1) == kKind_Spring) {
                    const float* k = objects::g_characterMoveClimbSpringDetachImpulse.Get();
                    impulse = RotateByMatrix({k[0], k[1], k[2], 0.0f}, transform);
                }
                if (!(kindFlags() & kAttachKind_JumpDropHorizontal)) {
                    const ape::Vec3 v = physics->LastVelocity();
                    impulse.x += v.x;
                    impulse.z += v.z;
                }
                dropToAir(&impulse);
                auto* fall = reinterpret_cast<FallStateData*>(StateData(0));
                fall->moveFlags = (fall->moveFlags & ~(kMove_JumpKindMask | kMove_AttachKindMask | 0x0C000000u)) |
                                  kMove_JumpKindJump | kMove_AttachKindJump | 0x04000000u;   // NOTE: 0x0C000000 field unnamed
                return false;
            }
            if (kindFlags() & kAttachKind_Ability37)
                SetAbilityBits3(kAbility_37, 1);
        }
    }

    // Jumping off into the attach jump.
    const int kind = GetState(1);
    bool jumpPressed = false;
    if (input->WentDown(kAction_AttachJump) && kind != kKind_Track && kind != kKind_Edge && kind != kAttach_Jump) {
        if (!(classBits & kClass_OnSuperSpire))
            jumpPressed = true;
        else if (kind == kKind_Point && reinterpret_cast<PointJumpView*>(StateData(1))->target)
            jumpPressed = true;   // on to the super spire target
    }
    if (jumpPressed) {
        physics::SplineSurface surface;
        if (data->spline)
            physics::ReadSplineSurface(data->spline, &surface);
        const bool noJump = (surface.flags & physics::SplineSurface::kFlag_89962D6F) != 0;
        bool jump;
        if (kind != kKind_Spring)
            jump = !noJump;
        else if (!AbilityUsable(kAbility_SpringCharge))
            jump = AbilityUsable(kAbility_SpringJump);
        else
            jump = input->IsHeld(kAction_SpringCharge);
        if (jump) {
            AttachJumpData jumpData{};
            jumpData.fromKind = uint8_t(kind);
            jumpData.charge = 1.0f;
            uint8_t* layer1 = StateData(1);
            if (kind == kKind_Spring)
                jumpData.charge = reinterpret_cast<SpringJumpView*>(layer1)->charge;
            if (kind == kKind_Point) {
                auto* point = reinterpret_cast<PointJumpView*>(layer1);
                jumpData.continuation = point->target;
                jumpData.field_1C = point->field_1C;
                point->flags |= kPointFlag_Jumped;
            } else if (kind == kKind_Spring) {
                auto* spring = reinterpret_cast<SpringJumpView*>(layer1);
                jumpData.continuation = spring->target;
                jumpData.field_1C = spring->field_38;
            } else if (kind == kKind_Vehicle) {
                jumpData.field_20 = reinterpret_cast<VehicleJumpView*>(layer1)->field_08;
            }
            const uint64_t kept = classBits & kClass_KeptOnAttachJump;
            SetState(1, kAttach_Jump);
            CopyAttachJumpData(*reinterpret_cast<AttachJumpData*>(StateData(1)), jumpData);
            SetClassBit(kept, true);
            return false;
        }
    }

    // Attack and shoot buttons on kinds that allow them.
    const bool combatInput = AbilityUsable(kAbility_AttachCombat) && (kindFlags() & kAttachKind_CombatInput) &&
                             !(data->flags & kAttachFlag_0400);
    if (combat && AbilityUsable(kAbility_Attack) && combatInput) {
        uint32_t& request = *static_cast<uint32_t*>(combat->DataBlockA());
        request = (request & 0x1FFFFFFFu) | (input->WentDown(kAction_AttachAttack) ? 1u << 29 : 0u);
        request = (request & ~0x1C000000u) | (input->IsHeld(kAction_AttachAttack) ? 1u << 26 : 0u);
    }
    if (shooting && combatInput) {
        using Bits = components::ShootingComponent::Input;
        auto& pad = g_game->players[PlayerSlot()].Pad();
        auto& shot = *static_cast<components::ShootingComponent::Input*>(shooting->DataBlockA());
        uint32_t bits = 0;
        if (input->WentDown(kAction_ShootFire) && shooting->aiming)
            bits |= Bits::kInput_Fire;
        if (input->IsHeld(kAction_ShootFire) && shooting->aiming)
            bits |= Bits::kInput_Bit30;
        if (input->WentDown(kAction_ShootCharge))
            bits |= Bits::kInput_Charge;
        if (input->IsHeld(kAction_ShootCharge))
            bits |= Bits::kInput_Aim;
        if (input->WentDown(kAction_ShootLockOn))
            bits |= Bits::kInput_Bit27;
        if (input->IsHeld(kAction_ShootLockOn))
            bits |= Bits::kInput_LockOn;
        shot.flags = (shot.flags & ~uint32_t(Bits::kInput_Mask)) | bits;
        shot.stick[0] = pad.GetAnalog(2);
        shot.stick[1] = pad.GetAnalog(3);
    }
    data->flags &= ~kAttachFlag_0400;

    // Remember where on the spline the character is and its offset from it.
    if (!data->spline) {
        data->position = physics->field_60.translation;
        data->offset = ape::world::kWorldZero;
        return true;
    }
    data->spline->EvaluatePosition(data->t, data->position, false);
    const ape::Vec3& body = physics->field_60.translation;
    data->offset = {body.x - data->position.x, body.y - data->position.y, body.z - data->position.z, 0.0f};
    if (objects::g_characterMoveClimbSync)
        g_game->AddCallback(3, reinterpret_cast<void*>(&Character::FollowMovingRailCallback), this, nullptr);
    SetCarrierAttachT(data->spline, data->t);
    return true;
}

namespace {

// Spline kinds (ApeSplineInstance::GetKind; names at 0x00F65F1C).
enum SplineKind {
    kSpline_None = 0, kSpline_Path = 1, kSpline_Rail = 2, kSpline_Point = 3, kSpline_Pole = 4,
    kSpline_Chain = 5, kSpline_Rope = 6, kSpline_Zipline = 7, kSpline_Swing = 8, kSpline_Hang = 9,
    kSpline_Grind = 10, kSpline_Spring = 11, kSpline_Sidle = 12, kSpline_Track = 13,
    kSpline_Vehicle = 14, kSpline_Stealth = 15,
};
const char* const kSplineKindNames[16] = {"",      "Path",  "Rail",  "Point", "Pole",  "Chain",
                                          "Rope",  "Zipline", "Swing", "Hang", "Grind", "Spring",
                                          "Sidle", "Track", "Vehicle", "Stealth"};
// Attach kind (layer 1 state of state 3, kAttachKinds) per spline kind
// (0x00ACAF10). Path and None cannot be attached to; ropes ride as rails.
constexpr int8_t kSplineAttachKind[16] = {-1, -1, 0, 1, 2, 3, 0, 4, 5, 6, 7, 9, 10, 8, 12, 13};

// Shortest approach time per spline kind (Attach.ApproachTimeMin.*, from Rail).
float ApproachTimeMin(int kind)
{
    static ape::TuningFloat* const kTimes[14] = {
        &objects::g_characterAttachApproachTimeMinRail,    &objects::g_characterAttachApproachTimeMinPoint,
        &objects::g_characterAttachApproachTimeMinPole,    &objects::g_characterAttachApproachTimeMinChain,
        &objects::g_characterAttachApproachTimeMinRope,    &objects::g_characterAttachApproachTimeMinZipline,
        &objects::g_characterAttachApproachTimeMinSwing,   &objects::g_characterAttachApproachTimeMinHang,
        &objects::g_characterAttachApproachTimeMinGrind,   &objects::g_characterAttachApproachTimeMinSpring,
        &objects::g_characterAttachApproachTimeMinSidle,   &objects::g_characterAttachApproachTimeMinTrack,
        &objects::g_characterAttachApproachTimeMinVehicle, &objects::g_characterAttachApproachTimeMinStealth,
    };
    // NOTE: the console indexes the table with kind - 2 unchecked; kinds
    // below Rail never reach the approach.
    if (kind < kSpline_Rail || kind > kSpline_Stealth)
        return 0.0f;
    return kTimes[kind - kSpline_Rail]->Get();
}

// Layer 1 data of the approach (state 27): the character flies to the
// attach point on a ballistic arc, then snaps onto it.
struct ApproachData {
    ape::Vec3 start;                          // +0x00 body centre when the flight started
    ape::Quat rotation;                       // +0x10 orientation on arrival
    ape::Vec3 offset;                         // +0x20 feet to attach point, in the arrival frame
    ape::Vec3 velocity;                       // +0x30 launch velocity of the flight
    ape::Vec3 drift;                          // +0x40 how far the spline point has moved since
    ape::Vec3 splinePoint;                    // +0x50 attach point on the spline, last frame
    ape::world::ApeSplineInstance* spline;    // +0x60 the spline approached
    ape::world::ApeSplineInstance* facing;    // +0x64 optional spline faced (pole, sidle)
    float t;                                  // +0x68 attach position along the spline
    float duration;                           // +0x6C flight time
    float pushedTime;                         // +0x70 time the body has been held off its path
};

} // namespace

// Part of 0x0012C250 (Character::RespawnAtRestorePoint).
void Character::ResumeRestoreSpline()
{
    auto* attach = reinterpret_cast<AttachSplineData*>(StateData(0));
    attach->spline = restoreSpline;
    attach->t = restoreSplineT;
    attach->facing = ape::world::FindChildSpline(*restoreSpline);
    attach->jumpKind = uint8_t(restoreSpline->GetKind());
    static_cast<components::PhysicsComponent*>(GetComponent00())->SetMovementMode(components::kPhysMode_Climb);
}

// Part of 0x001A8268 (ChainEntity::SetLinkCount).
void Character::RetargetSplineT(float t, bool abortApproach)
{
    if (GetState(0) == 3) {
        reinterpret_cast<AttachSplineData*>(StateData(0))->t = t;
        return;
    }
    if (GetState(0) != 1 || GetState(1) != 2)
        return;
    if (!abortApproach) {
        reinterpret_cast<ApproachData*>(StateData(1))->t = t;
        return;
    }
    static_cast<components::PhysicsComponent*>(GetComponent00())->SetMovementMode(components::kPhysMode_Air);
    SetState(0, 1);
    SetState(1, 0);
    reinterpret_cast<FallStateData*>(StateData(0))->moveFlags |= kMove_NoJump;
}

namespace {

// Copies the approach record (the padding lanes keep the destination's values).
// @func 0x0074CE30 CopyApproachData
void CopyApproachData(ApproachData& dst, const ApproachData& src)
{
    auto copy3 = [](ape::Vec3& d, const ape::Vec3& v) { d.x = v.x; d.y = v.y; d.z = v.z; };
    copy3(dst.start, src.start);
    dst.rotation = src.rotation;
    copy3(dst.offset, src.offset);
    copy3(dst.velocity, src.velocity);
    copy3(dst.drift, src.drift);
    copy3(dst.splinePoint, src.splinePoint);
    dst.spline = src.spline;
    dst.facing = src.facing;
    dst.t = src.t;
    dst.duration = src.duration;
    dst.pushedTime = src.pushedTime;
}

enum ApproachStep { kApproach_Start = 0, kApproach_Fly = 1, kApproach_Snap = 2, kApproach_Attach = 3 };

ape::Vec3 Sub3(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 Add3(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Neg3(const ape::Vec3& v) { return {-v.x, -v.y, -v.z, 0.0f}; }

const ape::Vec3 kApproachZero = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B40
const ape::Vec3 kApproachUp = {0.0f, 1.0f, 0.0f, 0.0f};     // 0x01164B60

} // namespace

// @func 0x0014AEC8 Character::HandleState27
// Approach to an attach spline (rail, pole, rope, swing, ledge...). Step 0
// works out the orientation and feet offset the character will have on the
// spline (per spline kind), and a ballistic flight (velocity at the scaled
// gravity) that lands the body centre there after `duration` (shortened in
// proportion when the target is nearer than the spline point, but never
// below Attach.ApproachTimeMin.<kind>), and plays "Attach_<kind>_ApproachStart"
// plus its script. Step 1 flies (following a moving spline, the orientation
// eased by ApproachRotInterp) until ApproachSnapTimeMin is left, step 2
// snaps onto the point (ApproachSnapInterp) for at most ApproachSnapTimeMax
// or until within ApproachSnapDistMax, step 3 enters the attach state 3 with
// the matching attach kind and posts the attach event. A spline that goes
// away, or a body held off its path for ApproachColTimMax, drops to the air.
bool Character::HandleState27(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* charDef = static_cast<const CharacterDef*>(def);
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* move = reinterpret_cast<FallStateData*>(StateData(0));
    auto* data = reinterpret_cast<ApproachData*>(StateData(1));

    auto dropToAir = [&]() {
        physics->SetMovementMode(components::kPhysMode_Air);
        SetState(0, 1);
        SetState(1, 0);
        return false;
    };

    if (msg.type == StateMachine::kMsg_Enter)
        return true;
    if (msg.type == StateMachine::kMsg_Exit) {
        // Leaving the approach: the crook pose record is faded out.
        if (msg.layer <= 1 && animController) {
            const uint32_t crook = ape::HashNameNoCase(ape::TempFormat("%s_Crook", charDef->animPrefix));
            static_cast<anim::AnimController*>(animController)->SetRecordWeight(crook, 0.0f, false);
        }
        return true;
    }

    // -- late update: held off the flight path -------------------------------
    if (msg.type == StateMachine::kMsg_LateUpdate) {
        const ape::Vec3 center = physics->BodyCenter();
        const float height = physics->CollisionSize().y;
        const ape::Vec3 feet = Sub3(center, Scaled(transform.yAxis, height));
        const ape::Vec3 pushed = Sub3(physics->field_60.translation, feet);
        const float dt = msg.dt;
        if ((classBits & kClass_OnSuperSpire) || dt < 1e-5f ||
            ape::Vec3Length(pushed) <= objects::g_characterAttachApproachColOffsetMax.Get() * dt * 60.0f) {
            data->pushedTime = 0.0f;
            return true;
        }
        data->pushedTime += dt;
        if (data->pushedTime < objects::g_characterAttachApproachColTimMax.Get())
            return true;
        physics->SetMovementMode(components::kPhysMode_Air);
        physics->SetSteering(kApproachZero, true);
        SetState(0, 1);
        SetState(1, 0);
        return false;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // -- update ----------------------------------------------------------------
    ape::world::ApeSplineInstance* spline = data->spline;
    const bool usable = spline->GetRefCount() > 0 && spline->IsVisible() &&
                        (!spline->GetParent() || spline->GetParent()->IsVisible()) &&
                        (AbilityControlMask(abilities, GetState(0)) & (1u << spline->GetKind()));
    if (!usable)
        return dropToAir();

    ape::Matrix34 frame = transform;
    const float dt = msg.dt;
    const float rotKeep = 1.0f - objects::g_characterAttachApproachRotInterp.Get();

    // Eases the current orientation towards the arrival one.
    // NOTE: the console normalises the blend into a temporary it then drops,
    // so the frame is built from the unnormalised blend.
    auto easedRotation = [&]() {
        ape::Quat current{};
        ape::QuatFromMatrix34(current, frame);
        ape::Quat blended{};
        ape::QuatBlend(blended, current, data->rotation, 1.0f - DampFactor(rotKeep, dt));
        return blended;
    };
    // Physics frame from a body centre: feet below it along the frame's up.
    auto placeBody = [&](const ape::Quat& rotation, const ape::Vec3& center, bool normalize) {
        ape::Matrix34FromQuat(frame, rotation, center);
        const float height = physics->CollisionSize().y;
        frame.translation = Sub3(frame.translation, Scaled(frame.yAxis, height));
        if (normalize)
            ape::Matrix34NormalizeAxes(frame);
        physics->field_60 = frame;
    };
    // The attach point and the feet position (attach point minus offset).
    auto arrivalFeet = [&](ape::Matrix34& rotation, ape::Vec3& point) {
        spline->EvaluatePosition(data->t, point, false);
        ape::Matrix34FromQuat(rotation, data->rotation, kApproachZero);
        return Sub3(point, RotateByMatrix(data->offset, rotation));
    };

    switch (GetState(2)) {
    case kApproach_Start:
        break;

    case kApproach_Fly: {
        if (FramesInState(2) == 0)
            physics->SetMovementMode(components::kPhysMode_Climb);
        if (data->duration - TimeInState(1) <= objects::g_characterAttachApproachSnapTimeMin.Get()) {
            SetState(2, kApproach_Snap);
            return false;
        }
        const ape::Quat rotation = easedRotation();
        // Ballistic position, shifted with the spline point if it moves.
        const float t = TimeInState(1);
        const ape::Vec3 gravity = physics->ScaledGravity();
        ape::Vec3 center = Add3(Add3(data->start, Scaled(data->velocity, t)), Scaled(gravity, 0.5f * t * t));
        ape::Vec3 point{};
        spline->EvaluatePosition(data->t, point, false);
        data->drift = Add3(data->drift, Sub3(point, data->splinePoint));
        data->splinePoint = point;
        center = Add3(center, data->drift);
        placeBody(rotation, center, true);
        return true;
    }

    case kApproach_Snap: {
        const ape::Quat rotation = easedRotation();
        ape::Vec3 center = physics->BodyCenter();
        ape::Matrix34 arrival{};
        ape::Vec3 point{};
        const ape::Vec3 feet = arrivalFeet(arrival, point);
        const ape::Vec3 target = Add3(feet, Scaled(arrival.yAxis, physics->CollisionSize().y));
        ape::Vec3 eased{};
        ApproachExp3(eased, objects::g_characterAttachApproachSnapInterp.Get(), dt, center, target);
        center = eased;
        placeBody(rotation, center, false);
        if (TimeInState(2) >= objects::g_characterAttachApproachSnapTimeMax.Get() ||
            ape::Vec3Length(Sub3(target, center)) <= objects::g_characterAttachApproachSnapDistMax.Get()) {
            SetState(2, kApproach_Attach);
            return false;
        }
        return true;
    }

    case kApproach_Attach: {
        const int kind = spline->GetKind();
        // Entering state 3 replaces this layer's data: keep a copy.
        ApproachData approach{};
        CopyApproachData(approach, *data);
        SetState(0, 3);
        SetState(1, kind < 16 ? uint8_t(kSplineAttachKind[kind]) : uint8_t(0xFF));
        auto* attach = reinterpret_cast<AttachSplineData*>(StateData(0));
        attach->entryVelocity.x = approach.velocity.x;
        attach->entryVelocity.y = approach.velocity.y;
        attach->entryVelocity.z = approach.velocity.z;
        attach->spline = approach.spline;
        attach->facing = approach.facing;
        attach->t = approach.t;
        attach->jumpKind = uint8_t(kind);

        GameEvent event{};
        event.type = kEvent_AttachSpline;
        event.time = g_game->EventTime();
        event.groupId = def->nameHash;
        event.objectId = object ? object->GetNameHash() : 0;
        event.arg0 = reinterpret_cast<uintptr_t>(attach->spline);
        g_game->RecordEvent(flags >> 24, event);
        return false;
    }

    default:
        return true;
    }

    // -- step 0: plan the approach ---------------------------------------------
    physics::SplineSurface surface;
    physics::ReadSplineSurface(spline, &surface);
    const bool oneWay = (surface.flags & physics::SplineSurface::kFlag_8B3AAEC9) != 0;   // never flipped
    const int kind = spline->GetKind();
    ape::Vec3 point{};
    spline->EvaluatePosition(data->t, point, false);
    ape::Vec3 offset = kApproachZero;   // feet to attach point, in the arrival frame
    ape::Matrix34 axes = ape::world::kWorldIdentity;   // only the rotation is used
    bool blendStartClip = false;
    const ape::Matrix34& splineWorld = spline->GetWorld();
    // Points `v` the same way as `ref` unless the spline is one-way.
    auto alongWith = [&](ape::Vec3& v, const ape::Vec3& ref) {
        if (Dot3(v, ref) < 0.0f && !oneWay)
            v = Neg3(v);
    };

    switch (kind) {
    case kSpline_Rail:
    case kSpline_Rope:
        // Facing along the spline, upright.
        spline->EvaluateTangent(data->t, axes.zAxis, false);
        alongWith(axes.zAxis, frame.zAxis);
        axes.xAxis = Normalized(Cross3(axes.yAxis, axes.zAxis));
        axes.yAxis = Cross3(axes.zAxis, axes.xAxis);
        break;

    case kSpline_Pole:
    case kSpline_Chain: {
        // Hold the pole at least half a body height from either end.
        const float margin = std::min(physics->CollisionSize().y / SplineLength(spline), 0.5f);
        data->t = std::max(margin, std::min(data->t, 1.0f - margin));
        spline->Evaluate(data->t, point, axes.yAxis, false);
        if (axes.yAxis.y < 0.0f && !oneWay)
            axes.yAxis = Neg3(axes.yAxis);
        axes.zAxis = Sub3(point, frame.translation);   // facing the pole
        if (ape::Vec3LengthSq(axes.zAxis) < 1e-5f)
            axes.zAxis = frame.zAxis;
        axes.xAxis = Normalized(Cross3(axes.yAxis, axes.zAxis));
        axes.zAxis = Cross3(axes.xAxis, axes.yAxis);

        if (kind == kSpline_Pole) {
            // The pole's own facing: away from the facing spline, or from
            // the pole object (or the entity carrying it).
            ape::Matrix34 faced{};
            ape::Matrix34FromRotationTranslation(faced, axes, kApproachZero);
            if (data->facing) {
                ape::Vec3 from{};
                data->facing->EvaluatePosition(data->t, from, false);
                faced.zAxis = Sub3(point, from);
                faced.xAxis = Normalized(Cross3(faced.yAxis, faced.zAxis));
                faced.zAxis = Cross3(faced.xAxis, faced.yAxis);
            } else {
                ape::Matrix34 ref = splineWorld;
                auto* carrier = static_cast<Entity*>(spline->GetUserData(kObjectTag_Entity));
                if (carrier && carrier->HasTypeBit(kType_PoleCarrier) &&
                    static_cast<RopeEntity*>(carrier)->GetObject(false))
                    ref = static_cast<RopeEntity*>(carrier)->GetObject(false)->GetWorld();
                faced.xAxis = Cross3(faced.yAxis, ref.xAxis);
                faced.zAxis = Normalized(Cross3(faced.xAxis, faced.yAxis));
                faced.xAxis = Cross3(faced.yAxis, faced.zAxis);
            }
            // Further off than Attach.PoleAngleMax: take the pole's facing
            // turned by that angle about up.
            const float angle = ape::SafeACos(Dot3(axes.zAxis, faced.zAxis));
            float limit = objects::g_characterAttachPoleAngleMax.Get() * kDegToRad;
            if (angle > limit) {
                if (Dot3(Cross3(faced.zAxis, axes.zAxis), faced.yAxis) < 0.0f)
                    limit = -limit;
                ape::Matrix34 turn{};
                ape::Matrix34RotationY(limit, turn);
                ape::Matrix34PreMultiply(faced, turn);
                CopyRotation(axes, faced);
            }
        }
        const ape::Vec3& base = charDef->move.climbPoleOffset;
        offset = {base.x, base.y - physics->CollisionSize().y, base.z + objects::g_characterAttachPoleOffset.Get(), 0.0f};
        blendStartClip = true;
        break;
    }

    case kSpline_Zipline:
    case kSpline_Grind:
    case kSpline_Track:
        spline->EvaluateTangent(data->t, axes.zAxis, false);
        if (kind == kSpline_Grind)
            alongWith(axes.zAxis, frame.zAxis);
        axes.xAxis = Normalized(Cross3(axes.yAxis, axes.zAxis));
        if (kind == kSpline_Zipline) {
            // Hanging under the cable: stay upright.
            axes.zAxis = Normalized(Cross3(axes.xAxis, axes.yAxis));
            offset = charDef->move.climbZiplineOffset;
            blendStartClip = true;
        } else {
            axes.yAxis = Normalized(Cross3(axes.zAxis, axes.xAxis));
        }
        break;

    case kSpline_Swing: {
        // Side on to the swing bar, up towards it from the character
        // (tilted at most Attach.ApproachYAngleMax from the current up).
        axes.xAxis = splineWorld.xAxis;
        alongWith(axes.xAxis, frame.xAxis);
        axes.yAxis = Normalized(Sub3(point, frame.translation));
        const float angle = ape::SafeACos(Dot3(axes.yAxis, frame.yAxis));
        const float limit = objects::g_characterAttachApproachYAngleMax.Get() * kDegToRad;
        if (angle > limit)
            axes.yAxis = Add3(frame.yAxis, Scaled(Sub3(axes.yAxis, frame.yAxis), limit / angle));
        ape::Vec3Normalize(axes.yAxis);
        axes.zAxis = Normalized(Cross3(axes.xAxis, axes.yAxis));
        axes.xAxis = Cross3(axes.yAxis, axes.zAxis);
        offset = charDef->move.climbHookSwingOffset;
        blendStartClip = true;
        break;
    }

    case kSpline_Hang:
        // Side on to the ledge, along the spline object's x axis.
        spline->EvaluateTangent(data->t, axes.xAxis, false);
        if (Dot3(axes.xAxis, splineWorld.xAxis) < 0.0f)
            axes.xAxis = Neg3(axes.xAxis);
        axes.zAxis = Normalized(Cross3(axes.xAxis, axes.yAxis));
        axes.xAxis = Cross3(axes.yAxis, axes.zAxis);
        break;

    case kSpline_Spring: {
        // Upright along the spring, facing out of the spline object's front.
        spline->EvaluateTangent(data->t, axes.yAxis, false);
        if (axes.yAxis.y < 0.0f)
            axes.yAxis = Neg3(axes.yAxis);
        axes.xAxis = Normalized(Cross3(axes.yAxis, Neg3(splineWorld.zAxis)));
        axes.zAxis = Normalized(Cross3(axes.xAxis, axes.yAxis));
        axes.xAxis = Cross3(axes.yAxis, axes.zAxis);
        const float* springOffset = objects::g_characterMoveClimbSpringOffset.Get();
        offset = {springOffset[0], springOffset[1], springOffset[2], 0.0f};
        blendStartClip = true;
        break;
    }

    case kSpline_Sidle: {
        // Back to the wall: the spline runs along x, the face points away
        // from the facing spline (or along the object's z).
        CopyRotation(axes, splineWorld);
        spline->EvaluateTangent(data->t, axes.xAxis, false);
        axes.zAxis = Cross3(axes.xAxis, kApproachUp);
        ape::Vec3 away{};
        if (data->facing) {
            ape::Vec3 from{};
            data->facing->EvaluatePosition(data->t, from, false);
            away = Sub3(from, point);
        } else {
            away = splineWorld.zAxis;
        }
        if (Dot3(axes.zAxis, away) < 0.0f) {
            axes.xAxis = Neg3(axes.xAxis);
            axes.zAxis = Neg3(axes.zAxis);
        }
        axes.yAxis = Cross3(axes.zAxis, axes.xAxis);
        break;
    }

    case kSpline_Vehicle:
    case kSpline_Stealth:
        // Oriented as the spline object.
        CopyRotation(axes, splineWorld);
        break;

    default:
        // Keep the current orientation.
        CopyRotation(axes, frame);
        break;
    }

    // Arrival orientation and offset in world axes.
    ape::Matrix34 arrival{};
    ape::Matrix34FromRotationTranslation(arrival, axes, kApproachZero);
    ape::QuatFromMatrix34(data->rotation, arrival);
    data->offset = offset;
    ape::Vec3 worldOffset = offset;
    ape::Matrix34TransformPointInPlace(worldOffset, arrival);
    const ape::Vec3 feet = Sub3(point, worldOffset);

    // Where the body centre will be on arrival.
    const ape::Vec3 center = physics->BodyCenter();
    const ape::Vec3 localCenter = Add3(physics->CollisionOffset(), {0.0f, physics->CollisionSize().y, 0.0f, 0.0f});
    ape::Matrix34 arrivalAt{};
    ape::Matrix34FromRotationTranslation(arrivalAt, axes, feet);
    ape::Vec3 target{};
    ape::Matrix34TransformPoint(target, localCenter, arrivalAt);

    if (!(classBits & kClass_OnSuperSpire)) {
        // A target nearer than the spline point is reached sooner.
        const float pointDist = ape::Vec3Length(Sub3(frame.translation, point));
        const float targetDist = ape::Vec3Length(Sub3(target, center));
        const float scaled = data->duration * targetDist / pointDist;
        data->duration = std::max(ApproachTimeMin(kind), std::min(data->duration, scaled));
    }
    data->splinePoint = point;

    // Launch velocity: across in a straight line, up so gravity brings the
    // body down on the target at `duration`.
    data->velocity = Sub3(target, center);
    data->velocity.y = 0.0f;
    if (data->duration > 0.0f) {
        ape::Vec3DivideInPlace(data->duration, data->velocity);
        const float gravityY = physics->ScaledGravity().y;
        data->velocity.y = (target.y - center.y) / data->duration - 0.5f * gravityY * data->duration;
    }
    data->start = center;

    if (!(move->moveFlags & kMove_FromSuperSpire)) {
        const float clipTime = blendStartClip ? data->duration : 0.0f;
        const char* kindName = kind >= 0 && kind < 16 ? kSplineKindNames[kind] : "";
        AnimOf(this)->PlayAnimByName(1.0f, 0.25f, 0.0f, clipTime, ape::TempFormat("Attach_%s_ApproachStart", kindName), 0, false,
                                     -1);
        // NOTE: the console passes the kind name first and the prefix second
        // to "%s_Attach_%s_ApproachStart"; kept as is.
        StartScriptByName(ape::TempFormat("%s_Attach_%s_ApproachStart", kindName, charDef->animPrefix), 0, true);
    }
    SetState(2, kApproach_Fly);
    return false;
}

namespace {

// Layer 1 data of the spring attach (attach kind 9). The attach jump reads
// `lean` as the jump's charge and `target` / `targetT` as the super spring
// target (see SpringJumpView).
struct SpringData {
    ape::Vec3 ikOffsetL;                     // +0x00 left foot target in the spring frame (Climb.Spring.IKOffset)
    ape::Vec3 ikOffsetR;                     // +0x10 right foot target (IKOffset mirrored in x)
    uint32_t legTargetL;                     // +0x20 "<prefix>_Leg_L_Tgt" record
    uint32_t legTargetR;                     // +0x24 "<prefix>_Leg_R_Tgt" record
    float lean;                              // +0x28 how far the spring is pushed down, 0..1 (1 while charging)
    float leanAngle;                         // +0x2C roll of the spring towards the stick (radians)
    audio::VoiceId chargeVoice;              // +0x30 super spring charge sound
    ape::world::ApeSplineInstance* target;   // +0x34 highlighted target the super jump would reach
    float targetT;                           // +0x38 position on it
    ape::ApeAnimScriptInstance* script;      // +0x3C "<def>_SuperSpring_FX"
};
static_assert(offsetof(SpringData, lean) == offsetof(SpringJumpView, charge), "spring charge");
static_assert(offsetof(SpringData, target) == offsetof(SpringJumpView, target), "spring target");

enum SpringStep : int { kSpring_Land = 0, kSpring_Idle = 1, kSpring_Charge = 2 };
// NOTE: ability 25's prompt is driven by the lean; its name is unknown.
constexpr int kAbility_SpringLeanPrompt = 25;
constexpr int kAttachJumpState = 14;                       // layer 1 state of the attach jump
constexpr uint32_t kClip_SpringLean = 0x91887CACu;         // scrubbed by the lean
constexpr uint32_t kClip_SpringChargeStart = 0x2043922Eu;
constexpr uint32_t kClip_SpringChargeLoop = 0xAE710468u;
constexpr uint32_t kScript_SuperChargeStart = 0xD96FD1DBu; // character script, as on the point and pole
constexpr uint32_t kFxState_Idle = 0x002237D4u;            // "Idle"
constexpr uint32_t kFxState_End = 0x00010CBBu;             // "End"
constexpr uint32_t kFxState_Charge = 0x766A16B4u;
constexpr uint32_t kFxState_SuperJump = 0x856C17B3u;
constexpr uint32_t kFxChild_Name = 0xB449C481u;            // descendant handed to the FX script
constexpr uint32_t kFxVar_Object = 0x92915E16u;            // its object variable

} // namespace

// Standing on a spring (attach kind Spring). The body stands on the spring's
// top, along the spline tangent (kept pointing up) and facing away from the
// spline's z axis, at Climb.Spring.Offset below it; the feet are pinned to
// "<prefix>_Leg_L/R_Tgt" at Climb.Spring.IKOffset (mirrored for the right foot).
// With the spring jump usable (and no super spring), the stick leans the
// spring: the push (stick deflection) scrubs the lean clip and rolls the
// frame towards the stick, both eased by Climb.Spring.Interp; past
// Climb.Spring.AngleMax the lean fades out over another AngleMax (after a
// grace of 45 degrees).
// Steps (layer 2): 0 land (kind land clip, leg records switched to the
// targets, "<def>_SuperSpring_FX" started), 1 idle; holding action 13 with
// the super spring usable enters 2, the charge: sound, charge clips, class
// bit 0x800, and an arc preview to the best highlighted target (straight up
// to its height, the time to the apex sets the horizontal speed).
// @func 0x0015A898 Character::HandleState42
bool Character::HandleState42(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* spring = reinterpret_cast<SpringData*>(StateData(1));
    auto* controller = static_cast<anim::AnimController*>(animController);

    if (msg.type == StateMachine::kMsg_Exit) {
        const bool leaving = msg.layer <= 1;
        if (leaving) {
            // Feet back to the clip.
            const char* prefix = static_cast<const CharacterDef*>(def)->animPrefix;
            controller->SetRecordWeight(spring->legTargetL, 0.0f, true);
            controller->SetRecordWeight(spring->legTargetR, 0.0f, true);
            controller->SetRecordWeight(ape::HashNameNoCase(ape::TempFormat("%s_Leg_L", prefix)), 1.0f, true);
            controller->SetRecordWeight(ape::HashNameNoCase(ape::TempFormat("%s_Leg_R", prefix)), 1.0f, true);
        }
        if (leaving || (msg.layer == 2 && msg.state == kSpring_Charge)) {
            audio::StopVoice(spring->chargeVoice, true);
            if (spring->script)
                spring->script->SetStateAndUpdate(kFxState_Idle);
            PlayCharacterScript(0, true);
            if (spring->script) {
                uint32_t fxState = kFxState_End;
                if ((classBits & kClass_0800) && msg.layer == 1 && msg.newState == kAttachJumpState)
                    fxState = kFxState_SuperJump;   // charged and jumping
                else if (msg.layer == 2 && msg.state == kSpring_Charge)
                    fxState = kFxState_Idle;
                spring->script->SetState(fxState);
                if (leaving) {
                    spring->script->SetRemoveWhenFinished(true);
                    spring->script = nullptr;
                }
            }
            SetClassBit(kClass_0800, false);
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const float dt = msg.dt;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* attach = reinterpret_cast<AttachSplineData*>(StateData(0));
    components::AnimComponent* anim = AnimOf(this);

    // Lean wanted from the stick.
    float lean = 0.0f;
    float leanAngle = 0.0f;
    if (input->magnitude >= 1e-5f && AbilityUsable(kAbility_SpringJump) && !AbilityUsable(kAbility_SpringCharge)) {
        lean = input->magnitude;
        float angle = kPi * 0.5f - std::atan2(input->stick.z, -input->stick.x);
        if (angle > kPi)
            angle -= 2.0f * kPi;
        if (angle < -kPi)
            angle += 2.0f * kPi;
        const float limit = objects::g_characterMoveClimbSpringAngleMax.Get() * kDegToRad;
        if (std::fabs(angle) > limit) {
            const float fade = std::clamp(1.0f - (std::fabs(angle) - limit - kPi * 0.25f) / limit, 0.0f, 1.0f);
            lean *= fade;
            angle = std::clamp(angle, -limit, limit) * fade;
        }
        leanAngle = angle;
    }
    const bool chargeHeld = AbilityUsable(kAbility_SpringCharge) && input->IsHeld(kAction_SpringCharge);

    switch (GetState(2)) {
    case kSpring_Land: {
        if (FramesInState(2) == 0) {
            const AttachKindInfo& kind = kAttachKinds[GetState(1)];
            const float blend = (kind.flags & kAttachKind_BlendLand) ? objects::g_characterMoveClimbLandBlendTime.Get() : 0.0f;
            anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, kind.landClip, 0, false, -1);

            // Feet from the clip to the spring.
            const char* prefix = static_cast<const CharacterDef*>(def)->animPrefix;
            controller->SetRecordWeight(ape::HashNameNoCase(ape::TempFormat("%s_Leg_L", prefix)), 0.0f, true);
            controller->SetRecordWeight(ape::HashNameNoCase(ape::TempFormat("%s_Leg_R", prefix)), 0.0f, true);
            spring->legTargetL = ape::HashNameNoCase(ape::TempFormat("%s_Leg_L_Tgt", prefix));
            spring->legTargetR = ape::HashNameNoCase(ape::TempFormat("%s_Leg_R_Tgt", prefix));
            const float* ik = objects::g_characterMoveClimbSpringIKOffset.Get();
            spring->ikOffsetL = {ik[0], ik[1], ik[2], 0.0f};
            spring->ikOffsetR = {-ik[0], ik[1], ik[2], 0.0f};
            controller->SetRecordWeight(spring->legTargetL, 1.0f, true);
            controller->SetRecordWeight(spring->legTargetR, 1.0f, true);

            spring->script = StartScript(ape::HashNameNoCase(ape::TempFormat("%s_SuperSpring_FX", def->name)), 0, false);
            if (spring->script) {
                spring->script->SetRemoveWhenFinished(false);
                if (Entity* child = FindDescendant(kFxChild_Name)) {
                    ape::ApeAnimScriptVar* var = spring->script->FindVar(kFxVar_Object);
                    if (var && var->GetType() == ape::AnimScriptVarType::Object)
                        static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(child->object);
                }
                ape::ApeAnimScriptInstance::Register(spring->script);
            }
        }
        if (chargeHeld && FramesInState(1) != 0) {
            SetState(2, kSpring_Charge);
            return false;
        }
        if (anim->IsDone(0, false) || lean > 0.0f) {
            SetState(2, kSpring_Idle);
            return false;
        }
        break;
    }

    case kSpring_Idle: {
        if (chargeHeld) {
            SetState(2, kSpring_Charge);
            return false;
        }
        if (FramesInState(2) == 0 && spring->script)
            spring->script->SetState(kFxState_Idle);
        if (AbilityUsable(kAbility_SpringJump) && !AbilityUsable(kAbility_SpringCharge)) {
            const float rate = objects::g_characterMoveClimbSpringInterp.Get();
            spring->lean = ApproachExp(spring->lean, lean, rate, dt);
            spring->leanAngle = ApproachExp(spring->leanAngle, leanAngle, rate, dt);
        }
        if (FramesInState(2) == 0)
            anim->PlayAnim(0.0f, 0.25f, 0.0f, 0.0f, kClip_SpringLean, 0, false, -1);
        anim->SetLayerTime(spring->lean, true, 0);
        break;
    }

    case kSpring_Charge: {
        if (!chargeHeld) {
            SetState(2, kSpring_Idle);
            return false;
        }
        if (FramesInState(2) == 0) {
            spring->chargeVoice = audio::PlaySound(sounds[3], nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_SpringChargeStart, 0, false, -1);
            PlayCharacterScript(kScript_SuperChargeStart, false);
            if (spring->script)
                spring->script->SetState(kFxState_Charge);
            SetClassBit(kClass_0800, true);
        }
        if (anim->IsDone(0, false))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_SpringChargeLoop, 0, true, -1);
        spring->lean = 1.0f;
        spring->leanAngle = 0.0f;
        UpdateClimbHighlights(this);

        // The first highlighted spline flagged as the best target.
        spring->target = nullptr;
        for (int i = 0; i < 8; ++i) {
            if (highlightSplines[i] && (highlightFlags[i] & 2u)) {
                spring->target = highlightSplines[i];
                spring->targetT = highlightT[i];
                break;
            }
        }
        if (spring->target) {
            // Arc preview: straight up to the target's height in the
            // spring's plane (sideways part dropped), the time to the apex
            // spreading the rest of the way.
            const ape::Vec3 kUp{0.0f, 1.0f, 0.0f, 0.0f};
            ape::Vec3 target;
            spring->target->EvaluatePosition(spring->targetT, target, false);
            if (PointKindHangsBelow(spring->target->GetKind())) {
                const float height = physics->CollisionSize().y;
                target.x -= kUp.x * height;
                target.y -= kUp.y * height;
                target.z -= kUp.z * height;
            }
            const ape::Vec3& pos = transform.translation;
            ape::Vec3 delta{target.x - pos.x, target.y - pos.y, target.z - pos.z, 0.0f};
            const float side = ape::Vec3Dot(transform.xAxis, delta);
            delta.x -= transform.xAxis.x * side;
            delta.y -= transform.xAxis.y * side;
            delta.z -= transform.xAxis.z * side;

            TrajectoryQuery trace;
            trace.gravity = physics->ScaledGravity();
            // NOTE: a target below the spring gives no real speed (as on the console).
            const float speed = std::sqrt(-(delta.y * 2.0f * trace.gravity.y));
            const float apexTime = -speed / trace.gravity.y;
            const ape::Vec3 center = physics->BodyCenter();
            const float height = physics->CollisionSize().y;
            trace.from = {center.x + transform.yAxis.x * height, center.y + transform.yAxis.y * height,
                          center.z + transform.yAxis.z * height, 0.0f};
            trace.velocity = {delta.x / apexTime, speed, delta.z / apexTime, 0.0f};
            trace.maxTime = apexTime;
            trace.preview = aimArcObject;
            trace.skipCast = true;
            TrajectoryResult result;
            TraceTrajectory(result, trace);
        }
        if (aimArcObject)
            aimArcObject->SetVisible(spring->target != nullptr, false);
        break;
    }

    default:
        break;
    }

    // Frame on the spring: y along the spline (pointing up), facing away
    // from the spline's z axis, rolled by the lean, hung at Spring.Offset.
    ape::Matrix34 frame{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    attach->spline->Evaluate(attach->t, frame.translation, frame.yAxis, false);
    if (frame.yAxis.y < 0.0f)
        frame.yAxis = {-frame.yAxis.x, -frame.yAxis.y, -frame.yAxis.z, 0.0f};
    const ape::Vec3& splineZ = attach->spline->GetWorld().zAxis;
    const ape::Vec3 away{-splineZ.x, -splineZ.y, -splineZ.z, 0.0f};
    ape::Vec3Cross(frame.xAxis, frame.yAxis, away);
    ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
    ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
    ape::Matrix34NormalizeAxes(frame);

    ape::Vec3 footL;
    ape::Vec3 footR;
    ape::Matrix34TransformPoint(footL, spring->ikOffsetL, frame);
    ape::Matrix34TransformPoint(footR, spring->ikOffsetR, frame);

    ape::Matrix34 roll;
    ape::Matrix34RotationZ(spring->leanAngle, roll);
    ape::Matrix34PreMultiply(frame, roll);
    ape::Matrix34NormalizeAxes(frame);
    const float* offset = objects::g_characterMoveClimbSpringOffset.Get();
    ape::Vec3 body{-offset[0], -offset[1], -offset[2], 0.0f};
    ape::Matrix34TransformPointInPlace(body, frame);
    frame.translation = body;
    physics->field_60 = frame;

    controller->SetRecordPoint(spring->legTargetL, footL, frame);
    controller->SetRecordPoint(spring->legTargetR, footR, frame);

    if (AbilityUsable(kAbility_SpringCharge))
        SetAbilityBits3(kAbility_SpringCharge, GetState(2) >= kSpring_Charge ? 2 : 1);
    else
        SetAbilityBits3(kAbility_SpringLeanPrompt, spring->lean >= 0.1f ? 2 : 1);
    return true;
}

// --- throw (entry 20) ---------------------------------------------------------

namespace {

// Layer 1 data of the throw: the planned flight, shared by the steps.
struct ThrowData {
    ape::Vec3 aim;             // +0x00 point the flight is aimed at / ends
    ape::Vec3 targetVelocity;  // +0x10 the target's velocity (led by the launch)
    ape::Vec3 velocity;        // +0x20 launch velocity
    float flightTime;          // +0x30
    float lastSpeed;           // +0x34 speed of the last free aim (0: none yet), kept for the next one
    Entity* thrown;            // +0x38 entity being thrown
    Entity* target;            // +0x3C counted reference
    uint32_t flags;            // +0x40 kThrow_*
};
// Set by whoever enters the state: the thrown entity was handed over and is
// not held in the hands (it is not dropped, the character changes skin).
constexpr uint32_t kThrow_External = 0x80000000u;
// Set by whoever enters the state: no button needed to keep aiming, and the
// aim step never throws by itself; no prompt.
constexpr uint32_t kThrow_Scripted = 0x40000000u;
constexpr uint32_t kThrow_NoCamera = 0x20000000u;   // set by the caller: keep the game camera
constexpr uint32_t kThrow_Simple = 0x10000000u;     // plain throw clips (no aim abilities / limp character)
constexpr uint32_t kThrow_Receptacle = 0x08000000u; // the target is a receptacle that takes the entity
constexpr uint32_t kThrow_ArcHit = 0x04000000u;     // the aim arc hit something last frame

// Layer 2 data of the free aim step.
struct ThrowAimData {
    float yaw;                       // +0x00 radians
    float pitch;                     // +0x04 elevation, radians
    float yawVelocity;               // +0x08
    float pitchVelocity;             // +0x0C
    float gravity;                   // +0x10 vertical acceleration of the thrown entity
    uint32_t filterInfo;             // +0x14 collision filter of the arc rays
    float speed;                     // +0x18 launch speed (eased to targetSpeed)
    float targetSpeed;               // +0x1C
    GameCamera* camera;              // +0x20 camera the aim view was pushed on
    camera::FixedCameraMode* view;   // +0x24 the over-the-shoulder view
};

enum ThrowStep { kThrowStep_Plan = 0, kThrowStep_Release = 1, kThrowStep_Aim = 2 };
enum ThrowReleaseStep { kRelease_WindUp = 0, kRelease_Let = 1 };

constexpr int kAbility_ThrowAim = 48;        // both needed for the aimed clips
constexpr int kAbility_ThrowAim2 = 50;
constexpr int kAbility_ThrowKnockOut = 103;  // thrown props kill whatever they touch
constexpr uint32_t kAction_ThrowAimHold = 17;
constexpr uint32_t kAction_Throw = 4;
constexpr uint32_t kTypeBit_ThrowCharacter = 3;
constexpr uint32_t kTypeBit_ThrowProp = 5;    // TargetableCBase
constexpr uint64_t kClass_TargetingPlayer = 0x8000;
constexpr uint32_t kHud_ThrowPrompt = 0x77C531F4u;        // TOC 0xF64D0C
constexpr uint32_t kScriptState_Thrown = 0xDCE7F847u;
constexpr uint32_t kClip_ThrowAimIdle = 0x002237D4u;
// Wind-up and release clips (0x00ACAE18): aimed, simple.
constexpr uint32_t kThrowClips[2][2] = {{0xBD2E3189u, 0xD1D3C42Cu}, {0xF9892027u, 0x20D6A94Eu}};
constexpr int kImpact_Normal = 0;
constexpr int kImpact_KnockOut = 2;

// Collision filter word a non-character keeps with its render object (the
// spare word of the local transform's y row).
// @func 0x0074CE18 RenderObjectFilterWord
uint32_t RenderObjectFilterWord(const ape::world::ApeObj* object)
{
    uint32_t word = 0;
    std::memcpy(&word, &object->GetLocal().yAxis.pad, sizeof(word));
    return word;
}

// Gravity acting on an entity: its physics body's, else the world's scaled
// by the entity's gravity factor.
ape::Vec3 ThrownGravity(Entity* entity)
{
    if (auto* body = static_cast<components::PhysicsComponent*>(entity->GetComponent00()))
        return body->ScaledGravity();
    const ape::Vec3 world = objects::WorldGravityVector();
    const float factor = entity->GetGravityFactor();
    return {world.x * factor, world.y * factor, world.z * factor, 0.0f};
}

// The launch point of the free aim, in the frame `frame`: twice the
// collision half height up plus Throw.ProjOffset (or CameraOffset).
ape::Vec3 ThrowFramePoint(const ape::Matrix34& frame, float bodyHeight, const float* offset)
{
    const ape::Vec3 local{offset[0], bodyHeight * 2.0f + offset[1], offset[2], 0.0f};
    ape::Vec3 out;
    ape::Matrix34TransformPoint(out, local, frame);
    return out;
}

} // namespace

namespace {

// Layer 1 data of the air throw (air step 4).
struct AirThrowData {
    ape::Vec3 velocity;   // +0x00 launch velocity
    float flightTime;     // +0x10
    Entity* target;       // +0x14 counted reference
    uint32_t flags;       // +0x18 kAirThrow_*
};
constexpr uint32_t kAirThrow_Simple = 0x80000000u;      // no aim abilities / limp character: thrown straight down
constexpr uint32_t kAirThrow_Receptacle = 0x40000000u;  // the target is a receptacle that takes the entity
// NOTE: set by whoever enters the step; forces the simple throw and impact mode 3.
constexpr uint32_t kAirThrow_Forced = 0x10000000u;
constexpr int kImpact_Mode3 = 3;
enum AirThrowStep : int { kAirThrow_WindUp = 0, kAirThrow_Let = 1 };
// Wind-up and release clips (0x00ACAF60).
constexpr uint32_t kAirThrowClips[2] = {0x1AC6A6F8u, 0x2749FC9Du};
const ape::Vec3 kThrowForward = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70

} // namespace

// Throwing the carried entity while in the air (air step 4). The first frame
// plans the flight like the ground throw (state 20): the best target (first
// receptacle that takes the entity, else the first other target), the aim
// point (receptacle slot, target aim point led by Carry.AirThrowWindupTime
// when it is beyond AirThrowNoWindupDistMax and the arc is shown, or
// Carry.ThrowDist ahead) and the launch at Carry.ThrowVelocity (or the
// NoTgtAngle / horizontal-time fallbacks of Move.Ground.Throw.Mode).
// Steps (layer 2): 0 wind up while the entity is still alive, 1 let go: the
// entity goes into the receptacle or flies off with a random tumble (the
// simple throw just drops it at the throw speed), a carried character is
// told it was dropped. Throughout, the air facing turns to the target.
// @func 0x0014CE48 Character::HandleState29
bool Character::HandleState29(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using namespace objects;
    const MoveSettingsBlock& moveDef = static_cast<const CharacterDef*>(def)->move;
    // AirStateData::stickDir (+0x00, the air state's wanted facing; the struct is declared further down).
    auto* airStickDir = reinterpret_cast<ape::Vec3*>(StateData(0));
    auto* data = reinterpret_cast<AirThrowData*>(StateData(1));

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1 && data->target) {
            data->target->Release(false);
            data->target = nullptr;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    if (FramesInState(1) == 0) {
        if (CombatComponent* combat = CombatOf(this))
            combat->ResetState();
        Entity* thrown = carried;
        const bool simple = !AbilityUsable(kAbility_ThrowAim) || !AbilityUsable(kAbility_ThrowAim2) ||
                            (thrown && thrown->HasTypeBit(kTypeBit_ThrowCharacter) && ((thrown->flags >> 22) & 3) == 0) ||
                            (data->flags & kAirThrow_Forced);
        data->flags = (data->flags & ~kAirThrow_Simple) | (simple ? kAirThrow_Simple : 0u);

        Entity* receptacle = nullptr;
        Entity* other = nullptr;
        if (auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194())) {
            for (Entity* t = targeting->NextTarget(2, nullptr); t; t = targeting->NextTarget(2, t)) {
                if (t == thrown)
                    continue;
                auto* slots = receptacle ? nullptr : static_cast<components::ReceptacleComponent*>(EntityCarry(t));
                if (slots && slots->CanAccept(thrown))
                    receptacle = t;
                else if (!other)
                    other = t;
            }
        }
        data->target = receptacle ? receptacle : other;
        data->flags = (data->flags & ~kAirThrow_Receptacle) | (receptacle ? kAirThrow_Receptacle : 0u);

        ape::Vec3 from = RotateByMatrix(moveDef.carryThrowOffset, transform);
        from.x += thrown->transform.translation.x;
        from.y += thrown->transform.translation.y;
        from.z += thrown->transform.translation.z;

        const ape::Vec3 ahead = RotateByMatrix(Scaled(kThrowForward, moveDef.carryThrowDist), transform);
        ape::Vec3 aim = {transform.translation.x + ahead.x, transform.translation.y + ahead.y,
                         transform.translation.z + ahead.z, 0.0f};
        ape::Vec3 targetVelocity = ape::world::kWorldZero;
        if (Entity* target = data->target) {
            target->AddRef();
            auto* slots = (data->flags & kAirThrow_Receptacle)
                              ? static_cast<components::ReceptacleComponent*>(EntityCarry(target))
                              : nullptr;
            aim = (slots && slots->CanAccept(thrown)) ? slots->NextSlotPosition() : target->GetAimPoint();
            targetVelocity = target->GetVelocity();
            if (aimArcObject && aimArcObject->IsVisible()) {
                const float dx = aim.x - transform.translation.x;
                const float dz = aim.z - transform.translation.z;
                const float near = g_characterCarryAirThrowNoWindupDistMax.Get();
                if (dx * dx + dz * dz > near * near) {
                    const float lead = g_characterCarryAirThrowWindupTime.Get();
                    aim = {aim.x + targetVelocity.x * lead, aim.y + targetVelocity.y * lead,
                           aim.z + targetVelocity.z * lead, 0.0f};
                }
            }
        }

        const ape::Vec3 gravity = ThrownGravity(thrown);
        const float speed = moveDef.carryThrowVelocity;
        const LaunchAtSpeedQuery launch(from, ape::world::kWorldZero, aim, targetVelocity, speed, gravity.y, 7, false);
        const float dx = aim.x - from.x;
        const float dz = aim.z - from.z;
        if (LaunchAtSpeed(launch, data->velocity, data->flightTime)) {
            data->velocity = Scaled(data->velocity, speed);
        } else if (g_characterMoveGroundThrowMode.Get() & 2) {
            const float angle = g_characterMoveGroundThrowNoTgtAngle.Get() * kDegToRad;
            data->velocity = RotateByMatrix({0.0f, ape::FastSin(angle) * speed, ape::FastCos(angle) * speed, 0.0f},
                                            transform);
            data->flightTime = std::sqrt(dx * dx + dz * dz) / ape::Vec3Length(data->velocity);
        } else {
            data->flightTime = std::sqrt(dx * dx + dz * dz) / speed;
            LaunchVelocity(data->flightTime, data->velocity, from, aim, gravity);
        }
    }

    if (data->target && !data->target->IsAlive()) {
        data->target->Release(false);
        data->target = nullptr;
        data->flags &= ~kAirThrow_Receptacle;
    }

    const int step = GetState(2);
    if (step == kAirThrow_WindUp) {
        if (FramesInState(2) == 0)
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kAirThrowClips[0], 0, false, -1, 0);
        if (!carried || !carried->IsAlive()) {
            SetCarried(nullptr, nullptr, nullptr, nullptr, true);
            SetState(1, 0);
            return false;
        }
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(2, kAirThrow_Let);
            return false;
        }
    } else if (step == kAirThrow_Let) {
        if (FramesInState(2) == 0) {
            Entity* thrown = carried;
            SetCarried(nullptr, nullptr, nullptr, nullptr, true);
            const bool simple = (data->flags & kAirThrow_Simple) != 0;
            if (simple)
                data->velocity = Scaled(kSwingUp, -moveDef.carryThrowVelocity);
            if (thrown && thrown->HasTypeBit(kTypeBit_ThrowProp)) {
                auto* prop = static_cast<TargetableCBase*>(thrown);
                auto* slots = (data->flags & kAirThrow_Receptacle)
                                  ? static_cast<components::ReceptacleComponent*>(EntityCarry(data->target))
                                  : nullptr;
                if (slots && slots->CanAccept(thrown)) {
                    slots->Insert(thrown, data->velocity, data->flightTime, false);
                    prop->SetImpactMode(kImpact_Normal);
                } else {
                    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(thrown->GetAnimScript()))
                        script->SetStateAndUpdate(kScriptState_Thrown);
                    thrown->SetVelocity(data->velocity);
                    if (data->flags & kAirThrow_Forced)
                        prop->SetImpactMode(kImpact_Mode3);
                    else if (!simple && AbilityUsable(kAbility_ThrowKnockOut))
                        prop->SetImpactMode(kImpact_KnockOut);
                }
                const float* lo = g_characterMoveGroundThrowAVelRangeMin.Get();
                const float* hi = g_characterMoveGroundThrowAVelRangeMax.Get();
                const float sx = ape::RandomRange(lo[0], hi[0], ape::g_gameRandom);
                const float sy = ape::RandomRange(lo[1], hi[1], ape::g_gameRandom);
                const float sz = ape::RandomRange(lo[2], hi[2], ape::g_gameRandom);
                const ape::Vec3 spin{sx * kDegToRad, sy * kDegToRad, sz * kDegToRad, 0.0f};
                prop->ApplyImpulse(RotateByMatrix(spin, thrown->transform));
            } else if (thrown && thrown->HasTypeBit(kTypeBit_ThrowCharacter) && thrown->listener) {
                ListenerOnDropped(thrown->listener, data->velocity);
            }
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kAirThrowClips[1], 0, false, -1, 0);
        }
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, 0);
            return false;
        }
    }

    // Face the target.
    if (Entity* target = data->target) {
        const ape::Vec3 at = target->GetAimPoint();
        *airStickDir = Normalized({at.x - transform.translation.x, 0.0f, at.z - transform.translation.z, 0.0f});
    }
    return true;
}

// @func 0x001440C0 Character::HandleState20
bool Character::HandleState20(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using namespace objects;
    auto* data = reinterpret_cast<ThrowData*>(StateData(1));
    auto* aim = reinterpret_cast<ThrowAimData*>(StateData(2));
    auto* move = reinterpret_cast<GroundMoveData*>(StateData(0));
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const auto& moveDef = static_cast<const CharacterDef*>(def)->move;

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1 && data->target) {
            data->target->Release(false);
            data->target = nullptr;
        }
        if (msg.layer <= 2 && GetState(2) == kThrowStep_Aim && aim->camera) {
            aim->camera->RemoveMode(-1.0f, aim->view);
            delete aim->view;
            aim->view = nullptr;
            aim->camera = nullptr;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;
    const float dt = msg.dt;

    if (data->target && !data->target->IsAlive()) {
        data->target->Release(false);
        data->target = nullptr;
        data->flags &= ~kThrow_Receptacle;
    }

    switch (GetState(2)) {
    case kThrowStep_Plan: {
        if (CombatComponent* combat = CombatOf(this))
            combat->ResetState();
        if (!(data->flags & kThrow_External))
            data->thrown = carried;
        Entity* thrown = data->thrown;

        // Best target: the first receptacle that takes the entity, else the
        // first other target.
        Entity* receptacle = nullptr;
        Entity* other = nullptr;
        if (auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194())) {
            for (Entity* t = targeting->NextTarget(2, nullptr); t; t = targeting->NextTarget(2, t)) {
                if (t == thrown || receptacle)
                    continue;
                auto* slots = static_cast<components::ReceptacleComponent*>(EntityCarry(t));
                if (slots && slots->CanAccept(thrown))
                    receptacle = t;
                else if (!other)
                    other = t;
            }
        }
        data->target = receptacle ? receptacle : other;

        const bool simple = !AbilityUsable(kAbility_ThrowAim) || !AbilityUsable(kAbility_ThrowAim2) ||
                            (thrown && thrown->HasTypeBit(kTypeBit_ThrowCharacter) && ((thrown->flags >> 22) & 3) == 0);
        data->flags = (data->flags & ~(kThrow_Simple | kThrow_Receptacle)) | (simple ? kThrow_Simple : 0u) |
                      (receptacle ? kThrow_Receptacle : 0u);

        ape::Vec3 from = RotateByMatrix(moveDef.carryThrowOffset, transform);
        from.x += thrown->transform.translation.x;
        from.y += thrown->transform.translation.y;
        from.z += thrown->transform.translation.z;

        if (Entity* target = data->target) {
            target->AddRef();
            auto* slots = (data->flags & kThrow_Receptacle)
                              ? static_cast<components::ReceptacleComponent*>(EntityCarry(target))
                              : nullptr;
            if (slots && slots->CanAccept(thrown)) {
                data->aim = slots->NextSlotPosition();
            } else {
                data->aim = target->GetAimPoint();
                data->flags &= ~kThrow_Receptacle;
            }
            data->targetVelocity = target->GetVelocity();
            // With the arc shown, lead a target that is not close by the wind-up.
            if (aimArcObject && aimArcObject->IsVisible()) {
                const float dx = data->aim.x - transform.translation.x;
                const float dz = data->aim.z - transform.translation.z;
                const float near = g_characterCarryGroundThrowNoWindupDistMax.Get();
                if (dx * dx + dz * dz > near * near) {
                    const float lead = g_characterCarryGroundThrowWindupTime.Get();
                    data->aim.x += data->targetVelocity.x * lead;
                    data->aim.y += data->targetVelocity.y * lead;
                    data->aim.z += data->targetVelocity.z * lead;
                }
            }
        } else {
            // No target: straight ahead at the throw distance.
            const ape::Vec3 ahead{0.0f, 0.0f, moveDef.carryThrowDist, 0.0f};
            ape::Matrix34TransformPoint(data->aim, ahead, transform);
        }

        const ape::Vec3 gravity = ThrownGravity(thrown);
        const float speed = moveDef.carryThrowVelocity;
        const LaunchAtSpeedQuery launch(from, ape::world::kWorldZero, data->aim, data->targetVelocity, speed,
                                        gravity.y, 7, false);
        if (LaunchAtSpeed(launch, data->velocity, data->flightTime)) {
            data->velocity = {data->velocity.x * speed, data->velocity.y * speed, data->velocity.z * speed, 0.0f};
        } else if (g_characterMoveGroundThrowMode.Get() & 2) {
            // Out of reach: throw at the fixed NoTgtAngle elevation.
            const float angle = g_characterMoveGroundThrowNoTgtAngle.Get() * kDegToRad;
            data->velocity = {0.0f, ape::FastSin(angle) * speed, ape::FastCos(angle) * speed, 0.0f};
            ape::Matrix34RotateVectorInPlace(data->velocity, transform);
            const float dx = data->aim.x - from.x;
            const float dz = data->aim.z - from.z;
            data->flightTime = std::sqrt(dx * dx + dz * dz) / ape::Vec3Length(data->velocity);
        } else {
            // Out of reach: the arc that lands there at the throw speed's horizontal time.
            const float dx = data->aim.x - from.x;
            const float dz = data->aim.z - from.z;
            data->flightTime = std::sqrt(dx * dx + dz * dz) / speed;
            LaunchVelocity(data->flightTime, data->velocity, from, data->aim, gravity);
        }
        SetState(2, kThrowStep_Release);
        return false;
    }

    case kThrowStep_Release: {
        const int sub = GetState(3);
        const int variant = (data->flags & kThrow_Simple) ? 1 : 0;
        if (sub == kRelease_WindUp) {
            if (FramesInState(3) == 0)
                PlayStateClip(this, kThrowClips[variant][0], false);
            if (!data->thrown || !data->thrown->IsAlive()) {
                if (!(data->flags & kThrow_External))
                    SetCarried(nullptr, nullptr, nullptr, nullptr, true);
                SetState(1, 0);
                return false;
            }
            if (AnimOf(this)->IsDone(0, false)) {
                SetState(3, kRelease_Let);
                return false;
            }
        } else if (sub == kRelease_Let) {
            if (FramesInState(3) == 0) {
                if (!(data->flags & kThrow_External))
                    SetCarried(nullptr, nullptr, nullptr, nullptr, true);
                if (Entity* thrown = data->thrown) {
                    if (thrown->HasTypeBit(kTypeBit_ThrowProp)) {
                        auto* prop = static_cast<TargetableCBase*>(thrown);
                        if (data->flags & kThrow_Receptacle) {
                            static_cast<components::ReceptacleComponent*>(EntityCarry(data->target))
                                ->Insert(thrown, data->velocity, data->flightTime, false);
                            prop->SetImpactMode(kImpact_Normal);
                        } else {
                            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(thrown->GetAnimScript()))
                                script->SetStateAndUpdate(kScriptState_Thrown);
                            thrown->SetVelocity(data->velocity);
                            if (!(data->flags & kThrow_Simple) && AbilityUsable(kAbility_ThrowKnockOut))
                                prop->SetImpactMode(kImpact_KnockOut);
                        }
                        // A random tumble (AVelRange, degrees per second about the body axes).
                        const float* lo = g_characterMoveGroundThrowAVelRangeMin.Get();
                        const float* hi = g_characterMoveGroundThrowAVelRangeMax.Get();
                        const float sx = ape::RandomRange(lo[0], hi[0], ape::g_gameRandom);
                        const float sy = ape::RandomRange(lo[1], hi[1], ape::g_gameRandom);
                        const float sz = ape::RandomRange(lo[2], hi[2], ape::g_gameRandom);
                        const ape::Vec3 spin{sx * kDegToRad, sy * kDegToRad, sz * kDegToRad, 0.0f};
                        prop->ApplyImpulse(RotateByMatrix(spin, thrown->transform));
                    } else if (thrown->HasTypeBit(kTypeBit_ThrowCharacter) && thrown->listener) {
                        ListenerOnDropped(thrown->listener, data->velocity);
                    }
                }
                PlayStateClip(this, kThrowClips[variant][1], false);
            }
            if (AnimOf(this)->IsDone(0, false)) {
                SetState(1, 0);
                return false;
            }
        }
        // Keep facing the target (or the aimed point).
        const ape::Vec3 at = data->target ? data->target->GetAimPoint() : data->aim;
        move->moveDir = {at.x - transform.translation.x, at.y - transform.translation.y,
                         at.z - transform.translation.z, 0.0f};
        return true;
    }

    case kThrowStep_Aim:
        break;
    default:
        return true;
    }

    // --- free aim ---
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (FramesInState(2) == 0) {
        if (!(data->flags & kThrow_External))
            data->thrown = carried;
        Entity* thrown = data->thrown;
        if (!(data->flags & kThrow_Scripted))
            hud::ShowByName(kHud_ThrowPrompt, false, true, false);

        aim->gravity = objects::WorldGravityVector().y * thrown->GetGravityFactor();
        if (auto* body = static_cast<components::PhysicsComponent*>(thrown->GetComponent00()))
            aim->gravity = body->ScaledGravity().y;
        aim->yaw = std::atan2(transform.zAxis.x, transform.zAxis.z);
        aim->pitch = g_characterMoveGroundThrowAngleRangeY.Get()[2] * kDegToRad;
        const float* speedRange = g_characterMoveGroundThrowSpeedRange.Get();
        aim->targetSpeed = data->lastSpeed != 0.0f ? ape::Clamp(data->lastSpeed, speedRange[0], speedRange[1])
                                                  : (speedRange[0] + speedRange[1]) * 0.5f;

        // Start aimed at the first target when it can be reached at the aim's
        // elevation within the speed range.
        if (auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194())) {
            const bool wasTargeting = (classBits & kClass_TargetingPlayer) != 0;
            SetClassBit(kClass_TargetingPlayer, true);
            targeting->Update(0.0f);
            SetClassBit(kClass_TargetingPlayer, wasTargeting);
            if (Entity* target = targeting->NextTarget(2, nullptr)) {
                const ape::Vec3 point = target->GetAimPoint();
                ape::Matrix34 frame = transform;
                frame.zAxis = {point.x - transform.translation.x, point.y - transform.translation.y,
                               point.z - transform.translation.z, 0.0f};
                ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
                ape::Vec3Normalize(frame.xAxis);
                ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
                const ape::Vec3 from = ThrowFramePoint(frame, physics->CollisionSize().y,
                                                       g_characterMoveGroundThrowProjOffset.Get());
                const LaunchAtAngleQuery query(from, point, ape::world::kWorldZero, aim->pitch, FLT_MAX,
                                               aim->gravity, 7);
                ape::Vec3 direction;
                ape::Vec3 aimed;
                float speed = 0.0f;
                if (LaunchAtAngle(query, direction, speed, aimed) &&
                    speed == ape::Clamp(speed, speedRange[0], speedRange[1])) {
                    aim->yaw = std::atan2(frame.zAxis.x, frame.zAxis.z);
                    aim->targetSpeed = speed;
                }
            }
        }
        aim->speed = aim->targetSpeed;

        if (thrown && thrown->HasTypeBit(kTypeBit_ThrowCharacter))
            aim->filterInfo = static_cast<components::PhysicsComponent*>(thrown->GetComponent00())->filterInfo;
        else if (ape::world::ApeObj* object = thrown->GetRenderObject())
            aim->filterInfo = RenderObjectFilterWord(object);

        if ((classBits & kClass_Player) && !(data->flags & kThrow_NoCamera)) {
            aim->camera = g_game->camera;
            ape::Matrix34 view = transform;
            view.translation = ThrowFramePoint(transform, physics->CollisionSize().y,
                                               g_characterMoveGroundThrowCameraOffset.Get());
            aim->view = new camera::FixedCameraMode(aim->camera, view, g_characterMoveGroundThrowCameraFOV.Get(),
                                                    nullptr);
            aim->camera->PushMode(-1.0f, aim->view, false);
        }
        if (data->flags & kThrow_External) {
            skinMode = kSkin_Variant2;
            UpdateSkin(true);
        }
        PlayStateClip(this, kClip_ThrowAimIdle, true);
    }

    if (!(data->flags & kThrow_Scripted) && !input->IsHeld(kAction_ThrowAimHold)) {
        SetState(1, 0);
        return false;
    }

    // Stick: x turns; y raises the elevation (Throw.Mode bit 0) or changes
    // the speed.
    const bool stickPitch = (g_characterMoveGroundThrowMode.Get() & 1) != 0;
    const float turnInput = -input->stick.x;
    const float pitchInput = stickPitch ? input->stick.z : 0.0f;
    const float speedInput = stickPitch ? 0.0f : -input->stick.z;
    const float* damping = g_characterMoveGroundThrowAngleDamping.Get();
    const float* accel = g_characterMoveGroundThrowAngleAccel.Get();
    const float* velMax = g_characterMoveGroundThrowAngleVelMax.Get();

    aim->yawVelocity *= DampFactor(1.0f - damping[0], dt);
    aim->yawVelocity += turnInput * accel[0] * kDegToRad * dt;
    aim->yawVelocity = ape::Clamp(aim->yawVelocity, -velMax[0] * kDegToRad, velMax[0] * kDegToRad);
    aim->yaw += aim->yawVelocity * dt;

    aim->pitchVelocity *= DampFactor(1.0f - damping[1], dt);
    aim->pitchVelocity += pitchInput * accel[1] * kDegToRad * dt;
    aim->pitchVelocity = ape::Clamp(aim->pitchVelocity, -velMax[1] * kDegToRad, velMax[1] * kDegToRad);
    {
        const float* range = g_characterMoveGroundThrowAngleRangeY.Get();
        const float wanted = aim->pitch + aim->pitchVelocity * dt;
        aim->pitch = ape::Clamp(wanted, range[0] * kDegToRad, range[1] * kDegToRad);
        if (aim->pitch != wanted)
            aim->pitchVelocity = 0.0f;
    }
    {
        const float* speedRange = g_characterMoveGroundThrowSpeedRange.Get();
        aim->targetSpeed = ape::Clamp(aim->targetSpeed + speedInput * g_characterMoveGroundThrowSpeedAccel.Get() * dt,
                                      speedRange[0], speedRange[1]);
        aim->speed = ApproachExp(aim->speed, aim->targetSpeed, g_characterMoveGroundThrowSpeedInterp.Get(), dt);
    }

    if (aim->camera) {
        ape::Matrix34 view = transform;
        view.translation = ThrowFramePoint(transform, physics->CollisionSize().y,
                                           g_characterMoveGroundThrowCameraOffset.Get());
        aim->view->SetView(view);
    }

    // The arc of the aimed flight.
    TrajectoryQuery trace;
    trace.from = ThrowFramePoint(transform, physics->CollisionSize().y, g_characterMoveGroundThrowProjOffset.Get());
    {
        ape::Matrix34 heading;
        ape::Matrix34RotationY(aim->yaw, heading);
        trace.velocity = {0.0f, ape::FastSin(aim->pitch) * aim->speed, ape::FastCos(aim->pitch) * aim->speed, 0.0f};
        ape::Matrix34TransformPointInPlace(trace.velocity, heading);
    }
    trace.gravity = {0.0f, aim->gravity, 0.0f, 0.0f};
    trace.maxTime = g_characterMoveGroundThrowProjTimeMax.Get();
    trace.timeStep = g_characterMoveGroundThrowProjTimeStep.Get();
    trace.filterInfo = aim->filterInfo;
    trace.preview = aimArcObject;
    TrajectoryResult result;
    TraceTrajectory(result, trace);
    if (aimArcObject)
        aimArcObject->SetVisible(true, false);

    // The end marker sits on the surface hit, upright along its normal, eased
    // in while it keeps hitting.
    const bool hit = (result.flags & TrajectoryResult::kFlag_Hit) != 0;
    if (aimEndObject) {
        if (hit) {
            ape::Matrix34 frame;
            ape::Matrix34FromRotationTranslation(frame, ape::world::kWorldIdentity, result.endPoint);
            frame.yAxis = result.hitNormal;
            ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
            if (ape::Vec3LengthSq(frame.zAxis) < 1e-5f) {
                const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
                ape::Vec3Cross(frame.xAxis, frame.yAxis, up);
                ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
            }
            ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
            ape::Matrix34NormalizeAxes(frame);

            ape::Matrix34 placed = aimEndObject->GetLocal();
            if (data->flags & kThrow_ArcHit) {
                ape::Quat from;
                ape::Quat to;
                ape::Quat blended;
                ape::QuatFromMatrix34(from, placed);
                ape::QuatFromMatrix34(to, frame);
                const float t = 1.0f - DampFactor(1.0f - g_characterMoveGroundThrowEndObjInterp.Get(), dt);
                ape::QuatSlerp(blended, from, to, t);
                ape::Matrix34FromQuat(placed, blended, frame.translation);
                ape::Matrix34NormalizeAxes(placed);
            } else {
                placed = frame;
            }
            aimEndObject->SetLocalTransform(placed);
        }
        aimEndObject->SetVisible(hit, false);
    }
    data->flags = hit ? (data->flags | kThrow_ArcHit) : (data->flags & ~kThrow_ArcHit);
    data->flightTime = result.endTime;
    data->aim = result.endPoint;
    data->velocity = trace.velocity;
    data->lastSpeed = aim->speed;

    if (!(data->flags & kThrow_Scripted) && input->WentDown(kAction_Throw)) {
        SetState(2, kThrowStep_Release);
        return false;
    }
    move->moveDir = {ape::FastSin(aim->yaw), 0.0f, ape::FastCos(aim->yaw), 0.0f};
    return true;
}

// -- state 8: on foot (0x001978F0) -----------------------------------------------------
//
// The ground state of every character. Layer 1 holds GroundStateData, layer
// 2 the locomotion step. Every update the input is turned into actions in a
// fixed order of priority (combat, jump, sidle, crawl, the carried entity,
// use, pick up, smoke bomb, roar, hard landing, binocucom, sneak actions);
// the first one that starts another layer 1 state ends the update. What is
// left is the locomotion step and the frame's bookkeeping.

namespace {

using gameplay::StateMachine;

// Layer 0 movement data of the ground states (see GroundMoveData).
struct GroundLocoData {
    ape::Vec3 moveDir;        // +0x00 wanted movement direction
    ape::Vec3 faceDir;        // +0x10 wanted facing
    ape::Vec3 up;             // +0x20 smoothed up axis of the body (ground normal when aligning)
    ape::Vec3 velocity;       // +0x30 velocity requested from the physics this frame
    float animPhase;          // +0x40 normalised phase of the locomotion cycle
    float speedMax;           // +0x44 speed the step asks for (reset to 0 before every step)
    float speed;              // +0x48 current speed along the movement direction
    float turnAngle;          // +0x4C signed angle (radians) from the facing to the wanted facing
    float lean;               // +0x50 smoothed sideways lean (radians)
    uint32_t moveFlags2;      // +0x54
};
constexpr uint32_t kMove2_SuperShot = 0x10000000u;     // the shooting component is in its super shot
constexpr uint32_t kMove2_JumpDown = 0x20000000u;      // the jump button went down this frame
constexpr uint32_t kMove2_LandedHard = 0x04000000u;    // see HandleState10
constexpr uint32_t kMove2_MaterialShift = 18;          // bits 18-25: the ground material last reported
constexpr uint32_t kMove2_MaterialMask = 0xFFu << kMove2_MaterialShift;

// Layer 1 data of the ground state.
struct GroundStateData {
    uint32_t flags;           // +0x00 GroundFlags
    Entity* sneakTarget;      // +0x04 counted: the enemy the character sneaks up on
    Entity* lastTarget;       // +0x08 counted: the last sneak target
    uint32_t sprintTaps;      // +0x0C sprint presses counted for the double tap
    float sprintTapTimer;     // +0x10 time since the last sprint press
};
enum GroundFlags : uint32_t {
    kGround_KeepClip      = 0x80000000u,   // the step does not restart its clip on entry (one frame)
    kGround_TurnClip      = 0x40000000u,   // the idle turn-offset clip is playing
    kGround_SneakTarget   = 0x20000000u,   // the sneak target is in reach of an action
    kGround_NoBlend       = 0x10000000u,   // the next clip starts without blending (one frame)
    kGround_EdgePeer      = 0x08000000u,   // the edge peer clip is playing
    kGround_ArmUser       = 0x04000000u,   // registered with the wheelchair arm for the pickpocket
    kGround_SprintTap     = 0x02000000u,   // sprint was double tapped
    kGround_SuperSprint   = 0x01000000u,   // the super sprint runs
    kGround_SuperLevelShift = 22,          // bits 22-23: super sprint level (1-2)
    kGround_SuperLevelMask  = 0x00C00000u,
    kGround_SprintAttackShift = 20,        // bits 20-21: sprint attack level (1-2)
    kGround_SprintAttackMask  = 0x00300000u,
    kGround_SuperClip     = 0x00080000u,   // the super sprint clip is playing
    kGround_Pickpocket    = 0x00040000u,   // the sneak target can be pickpocketed
    kGround_Takedown      = 0x00020000u,   // the sneak target can be taken down
    kGround_ReplayIdle    = 0x00010000u,   // restart the idle clip (one frame)
};

// Layer 2 data of the sprint step: the default camera whose field of view
// the sprint attack widened, the sprint attack HUD element and the super
// sprint FX script.
struct SprintStepData {
    camera::DefaultCameraMode* camera;   // +0x00
    float savedFov;                      // +0x04
    hud::HudObject* hud;                 // +0x08
    ape::ApeAnimScriptInstance* fx;      // +0x0C
};
// Layer 2 data of the skid step / the strafing steps.
struct SkidStepData {
    uint32_t direction;       // +0x00 0 straight, 1 left, 2 right
};
struct StrafeStepData {
    float phase;              // +0x00 cycle phase carried into the next direction
};

// Layer 1 data the ground state hands to the states it starts.
struct UseTargetData {            // states 5 (item use) and 6 (interaction)
    Entity* target;               // +0x00
};
struct TakedownStartData {        // state 4
    uint8_t pad00[0x60];
    Entity* target;               // +0x60
    uint8_t pad64[8];
    uint32_t flags;               // +0x6C bit 31: the second takedown variant
};
struct PickUpStartData {          // state 11
    uint8_t pad00[0x50];
    Entity* target;               // +0x50 null: nothing in reach
};
struct CrawlStartData {           // state 10
    uint8_t pad00[0x18];
    ape::world::ApeSplineInstance* spline;   // +0x18
    float t;                                 // +0x1C
    uint8_t pad20[4];
    uint32_t kindWord;                       // +0x24 kind in the top byte, bit 23 set
};
struct SidleStartData {           // state 9 (see SidleAttachData)
    uint8_t pad00[0x60];
    ape::world::ApeSplineInstance* spline;   // +0x60
    ape::world::ApeSplineInstance* facing;   // +0x64
    float t;                                 // +0x68
    uint32_t kind;                           // +0x6C
};

// Layer 1 states the ground state starts.
enum GroundAction : int {
    kAction1_Ground = 0, kAction1_Jump = 1, kAction1_Attack = 3, kAction1_Takedown = 4,
    kAction1_ItemUse = 5, kAction1_Interact = 6, kAction1_Binocucom = 7, kAction1_Sidle = 9,
    kAction1_Crawl = 10, kAction1_PickUp = 11, kAction1_Throw = 12, kAction1_CarryB = 13,
    kAction1_CarryA = 14, kAction1_Ability70 = 15, kAction1_Roar = 16,
};
// Locomotion steps (layer 2).
enum GroundStep : int {
    kStep_Idle = 0, kStep_Walk = 1, kStep_Run = 2, kStep_Sprint = 3, kStep_Skid = 4,
    kStep_Strafe = 5,        // 5-8: forward, right, back, left (StrafeDirection)
    kStep_AimWalk = 9,       // 9-12 by MoveInputQuadrant
    kStep_AimRun = 13,       // 13-16
    kStep_AimDodge = 17,     // 17-20
};

// Abilities. NOTE: most are named from their use here.
enum GroundAbility : int {
    kGA_Turn = 0, kGA_Walk = 1, kGA_Run = 2, kGA_Jump = 3, kGA_Sprint = 4, kGA_SuperJump = 7,
    kGA_CarrySprint = 11, kGA_SprintFx = 12, kGA_Sneak = 13, kGA_Skid = 14, kGA_Attack = 15,
    kGA_Sidle = 26, kGA_EdgePeer = 39, kGA_CrawlA = 41, kGA_Crawl = 42, kGA_CrawlHint = 43,
    kGA_Interact = 44, kGA_InteractAlt = 45, kGA_Pickpocket = 46, kGA_Carry = 48,
    kGA_ThrowAim = 49, kGA_CarryB = 51, kGA_CarryA = 52, kGA_LandHard = 68, kGA_Ability70 = 70,
    kGA_Takedown = 73, kGA_TakedownB = 74, kGA_SuperSprint1 = 75, kGA_SuperSprint2 = 76,
    kGA_SprintAttack1 = 77, kGA_SprintAttack2 = 78, kGA_SmokeBomb1 = 79, kGA_SmokeBomb2 = 80,
    kGA_Roar = 85, kGA_CarryRange = 98,
};
// Control actions. NOTE: named from their use here.
enum GroundInput : uint32_t {
    kIn_Jump = 0, kIn_Attach = 1, kIn_Sprint = 3, kIn_AttackA = 4, kIn_AttackB = 5, kIn_AttackC = 6,
    kIn_Pickpocket = 7, kIn_Use = 8, kIn_Binocucom = 10, kIn_Ability70 = 13, kIn_Special = 17,
    kIn_Fire = 18, kIn_Aim = 25, kIn_Roar = 26, kIn_SuperJump = 29,
};

// Class bits. NOTE: names from use.
constexpr uint64_t kClass_IsPlayer = 0x1;
constexpr uint64_t kClass_FaceTarget = 0x2;          // walking towards a target (sneak / scripted)
constexpr uint64_t kClass_CombatStance = 0x4;        // strafing at combat speed
constexpr uint64_t kClass_Sneaking = 0x8;            // NOTE: the bit the definitions call Character
constexpr uint64_t kClass_LocoBusy = 0x80;           // see kClass_StateBusy
constexpr uint64_t kClass_CarryingEntity = 0x8000;
constexpr uint64_t kClass_AimMode = 0x80000;
constexpr uint64_t kClass_NoIdleVariant = 1ull << 36;
constexpr uint64_t kClass_IdleTimeoutBlock = kClass_CarryingEntity | kClass_Sneaking | kClass_CombatStance;

constexpr int kState0_HardLanding = 6;     // see kState0_LandHard
constexpr uint32_t kComp_Wheelchair = 0x24;
constexpr uint32_t kComp_IKGround = 0x11;
constexpr uint32_t kComp_BallRollGround = 0x2D;
constexpr uint32_t kFxMode_None = 0;
constexpr uint32_t kFxMode_Sprint = 6;
constexpr uint32_t kTypeBit_Character = 3;
constexpr uint32_t kTypeBit_Interactable = 6;
constexpr uint32_t kTypeBit_CrawlZone = 34;    // NOTE: watchers with it allow crawling
constexpr uint32_t kTargets_Sneak = 0;
constexpr uint32_t kTargets_Use = 3;
constexpr uint32_t kTargets_Carry = 4;
constexpr uint32_t kGroundMaterial_Special = 15;   // NOTE: reported to the game log
constexpr uint32_t kSplineKindWord_Attaching = 0x00800000u;
constexpr uint32_t kHud_SprintAttack = 0x2AC9ADE1u;
constexpr uint32_t kHud_Prompt = 0x77C531F4u;         // TOC 0xF64D0C
constexpr uint32_t kScriptEnd = 0x00010CBBu;           // "End"
constexpr uint32_t kAttackStopClip = 0xB36A8124u;
constexpr float kDeg = 0.0174533f;

// Clips.
constexpr uint32_t kClip_GroundIdle = 0x002237D4u;
constexpr uint32_t kClip_GroundWalk = 0x002889C9u;
constexpr uint32_t kClip_GroundRun = 0x00013E6Bu;
constexpr uint32_t kClip_TurnOffset = 0x0ECDBE08u;
constexpr uint32_t kClip_EdgePeer = 0xB539CAA4u;
constexpr uint32_t kClip_Sprint[2] = {0x922FF61Au, 0x3B8B3D35u};          // plain / super (0x00ACB444)
constexpr uint32_t kClip_Skid[3] = {0x6D198307u, 0x8CC4E914u, 0x8CC4E91Au};   // 0x00ACB468
// Per step 5-20 (0x00ACB474): strafe, aimed walk, aimed run, aim dodge.
constexpr uint32_t kClip_Steps[16] = {
    0x992F3916u, 0x992F391Cu, 0x992F3922u, 0x992F3912u,
    0xC68123AAu, 0xC68123B0u, 0xC68123B6u, 0xC68123A6u,
    0xD49D8BD8u, 0xD49D8BDEu, 0xD49D8BE4u, 0xD49D8BD4u,
    0x33FDD8A4u, 0x33FDD8AAu, 0x33FDD8B0u, 0x33FDD8A0u,
};
uint32_t StepClip(int step) { return kClip_Steps[step - kStep_Strafe]; }

using ControlInput = components::ControlComponent::Input;

// Everything the ground state's pieces share during one update.
struct GroundFrame {
    Character* self;
    const StateMachine::Message* msg;
    components::PhysicsComponent* physics;
    CombatComponent* combat;
    components::TargetingComponent* targeting;
    components::ShootingComponent* shooting;
    const ControlInput* input;
    const CharacterDef* def;
    const MoveSettingsBlock* move;
    GroundLocoData* loco;
    GroundStateData* data;
    components::WheelchairComponent* wheelchair;
    float stick;

    bool Usable(int ability) const { return self->AbilityUsable(ability); }
    bool Down(uint32_t action) const { return input->WentDown(action); }
    bool Held(uint32_t action) const { return input->IsHeld(action); }
    bool Has(uint64_t bits) const { return (self->classBits & bits) != 0; }
    bool IsPlayer() const { return Has(kClass_IsPlayer); }
    bool Carrying() const { return Has(kClass_CarryingEntity); }
    components::AnimComponent* Anim() const { return AnimOf(self); }
    // The combat component blocks movement faster than `limit`.
    bool MoveLimitBelow(CombatAttack::MoveLimit limit) const { return combat && combat->CurrentMoveLimit() < limit; }
    // An attack is running that is not yet free to be cut.
    bool CombatBusy() const { return combat && combat->IsAttacking() && !combat->IsFree(); }
    GamePlayer& Player() const { return g_game->Player(int(self->PlayerSlot())); }
    // The step clip starts again: on entering the step (unless told to keep
    // the clip) or once it is over.
    bool StepClipDue() const
    {
        if (self->FramesInState(2) == 0 && !(data->flags & kGround_KeepClip))
            return true;
        return Anim()->IsDone(0, false);
    }
    float Blend() const { return (data->flags & kGround_NoBlend) ? 0.0f : 0.25f; }
    bool Change(int layer, int state) const
    {
        self->SetState(uint32_t(layer), state);
        return true;
    }
};

ape::Vec3 Delta(const ape::Vec3& to, const ape::Vec3& from)
{
    return {to.x - from.x, to.y - from.y, to.z - from.z, 0.0f};
}
float LengthSq(const ape::Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
float Fraction(float v) { return v - float(int64_t(v)); }
uint32_t TeamOf(const Entity* e) { return (e->flags >> 22) & 3; }
levels::ai::AIController* AIOf(const Entity* e) { return static_cast<levels::ai::AIController*>(e->listener); }
camera::DefaultCameraMode* TopDefaultCamera()
{
    GameCamera* camera = g_game->camera;
    camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
    return top && top->GetType() == camera::kCamMode_Default ? static_cast<camera::DefaultCameraMode*>(top) : nullptr;
}
void ReleaseRef(Entity*& entity)
{
    if (entity)
        entity->Release(false);
    entity = nullptr;
}
void EndScript(ape::ApeAnimScriptInstance*& script)
{
    if (!script)
        return;
    script->SetState(kScriptEnd);
    script->SetRemoveWhenFinished(true);
    script = nullptr;
}
// Point under the middle of the body, where sidle and crawl splines are
// looked for.
ape::Vec3 AttachSearchPoint(const Character* self, const components::PhysicsComponent* physics)
{
    const ape::Vec3 center = physics->BodyCenter();
    const float down = physics->CollisionSize().y;
    const ape::Vec3& up = self->transform.yAxis;
    return {center.x - up.x * down, center.y - up.y * down, center.z - up.z * down, 0.0f};
}

// Ends the sprint attack: its camera and HUD go back.
void EndSprintAttackExtras(SprintStepData* sprint)
{
    if (sprint->camera) {
        sprint->camera->targetSettings.fov = sprint->savedFov;
        sprint->camera = nullptr;
    }
    if (sprint->hud) {
        sprint->hud->Show(true, false, false);
        sprint->hud = nullptr;
    }
}

// -- exit (0x00197A30) ------------------------------------------------------------------

void GroundExit(Character* self, const StateMachine::Message& msg, GroundStateData* data, CombatComponent* combat,
                components::WheelchairComponent* wheelchair)
{
    if (msg.layer == 0)
        self->footstepStep = 0;
    if (msg.layer <= 1) {
        if (data->sneakTarget) {
            if (self->classBits & kClass_IsPlayer) {
                if (camera::DefaultCameraMode* top = TopDefaultCamera())
                    top->SetSecondaryTarget(nullptr);
            }
            ReleaseRef(data->sneakTarget);
        }
        ReleaseRef(data->lastTarget);
        if (data->flags & kGround_ArmUser) {
            wheelchair->RemoveArmUser(1);
            data->flags &= ~kGround_ArmUser;
        }
    }
    // Leaving the idle step.
    if (msg.layer == 2 && msg.state == kStep_Idle) {
        data->flags &= ~(kGround_TurnClip | kGround_EdgePeer);
        if (self->skinMode == Character::kSkin_Variant1 || self->skinMode == Character::kSkin_Variant2)
            self->skinMode = Character::kSkin_Default;
    }
    if (msg.layer <= 2 && self->GetState(2) == kStep_Sprint) {
        auto* sprint = reinterpret_cast<SprintStepData*>(self->StateData(2));
        EndSprintAttackExtras(sprint);
        EndScript(sprint->fx);
        if ((data->flags & kGround_SprintAttackMask) && combat && combat->IsAttacking() &&
            static_cast<const CombatAttack*>(combat->field_88[0])->layer != 0)
            combat->ResetState();
    }
    auto* fx = static_cast<components::FxComponent*>(self->GetComponent(kComp_Fx));
    if (fx && fx->CurrentMode() == kFxMode_Sprint)
        fx->SetMode(kFxMode_None);
}

// -- combat input (0x00197D58-0x00197F88, 0x0019D054-0x0019D2D0) ------------------------

// The last sneak target, helpless after an attack, can be taken down with
// the attack buttons (0x0019D084).
bool TryTakedownAfterAttack(GroundFrame& g)
{
    Entity* target = g.data->lastTarget;
    const float reach = objects::g_characterSneakTakedownDist.Get();
    if (LengthSq(Delta(g.self->transform.translation, target->transform.translation)) > reach * reach)
        return false;
    // NOTE: the console takes down with button A only when ability 73 is
    // not usable, and with button B when ability 74 is.
    bool variantB = false;
    if (!g.Down(kIn_AttackA) || g.Usable(kGA_Takedown)) {
        if (!g.Down(kIn_AttackB) || !g.Usable(kGA_TakedownB))
            return false;
        variantB = true;
    }
    g.self->SetState(1, kAction1_Takedown);
    auto* start = reinterpret_cast<TakedownStartData*>(g.self->StateData(1));
    start->target = target;
    start->flags = (start->flags & 0x7FFFFFFFu) | (variantB ? 0x80000000u : 0u);
    return true;
}

// Attack buttons go to the combat component; a started attack moves to the
// attack state. A running attack or a busy wheelchair arm puts the model in
// its combat variant.
bool GroundCombatInput(GroundFrame& g)
{
    bool busy = false;
    if (CombatComponent* combat = g.combat) {
        if (!g.Carrying() && g.Usable(kGA_Attack)) {
            uint32_t& request = *static_cast<uint32_t*>(combat->DataBlockA());
            if (!g.shooting)
                request = AttackRequest(request, g.input, true);
            else if (!g.shooting->InSuperShot())
                request = AttackRequest(request, g.input, !g.shooting->aiming);

            Entity* last = g.data->lastTarget;
            if (last && last->listener && AIOf(last)->Slot27() && TryTakedownAfterAttack(g))
                return true;
            if (combat->IsAttacking() && static_cast<const CombatAttack*>(combat->field_88[0])->layer == 0 &&
                !combat->IsFree())
                return g.Change(1, kAction1_Attack);
        }
        busy = combat->IsAttacking();
    }
    if (!busy && g.wheelchair && (g.wheelchair->IsArmInState2(1) || g.wheelchair->IsArmInState2(0)))
        busy = true;
    if (busy) {
        g.data->flags &= ~(kGround_KeepClip | kGround_TurnClip);
        g.self->skinMode = Character::kSkin_Variant2;
        g.self->UpdateSkin(true);
    }
    return false;
}

// -- aiming (0x00197FE8-0x0019806C, 0x0019CE08, 0x0019D020) -----------------------------

// Keeps an aiming character from walking off ledges. Each frame the eight
// directions around the character (Character::aroundDirections) are probed
// for ground: the five closest to the wanted direction get a vertical ray
// 0.7 above to 0.7 below the point one unit out, and a direction without
// ground gets its block weight set to 1 (weights decay by 0.95 a frame).
// The wanted direction then loses its component along every weighted
// direction it points into, and the stick strength is scaled by what remains.
// NOTE: the original ray query uses its own filter setup; the port casts
// against everything.
// @func 0x00165DF8 Character::AimMoveAdjust
void AimMoveAdjust(Character* self, ape::Vec3& faceDir, float& stick)
{
    auto* physics = static_cast<components::PhysicsComponent*>(self->GetComponent00());
    if (!physics || std::fabs(stick) < 1e-5f)
        return;
    const float lengthSq = faceDir.x * faceDir.x + faceDir.y * faceDir.y + faceDir.z * faceDir.z;
    if (std::fabs(lengthSq) < 1e-5f)
        return;
    const float invLength = 1.0f / std::sqrt(lengthSq);
    faceDir.x *= invLength;
    faceDir.y *= invLength;
    faceDir.z *= invLength;

    // Closest of the eight directions to the wanted one, in the ground plane.
    int closest = 0;
    const float flatSq = faceDir.x * faceDir.x + faceDir.z * faceDir.z;
    if (std::fabs(flatSq) >= 1e-5f) {
        const float invFlat = 1.0f / std::sqrt(flatSq);
        float best = -3.402823e38f;
        for (int i = 0; i < 8; ++i) {
            const ape::Vec3& d = self->aroundDirections[i];
            const float dot = (faceDir.x * d.x + faceDir.z * d.z) * invFlat;
            if (dot > best) {
                best = dot;
                closest = i;
            }
        }
    }

    for (float& weight : self->edgeBlock)
        weight *= 0.95f;

    const ape::Vec3& position = physics->position;
    for (int offset = -2; offset <= 2; ++offset) {
        const int index = (closest + offset + 8) & 7;
        const ape::Vec3& d = self->aroundDirections[index];
        const ape::Vec3 from{position.x + d.x, position.y + d.y + 0.7f, position.z + d.z, 0.0f};
        const ape::Vec3 to{from.x, position.y + d.y - 0.7f, from.z, 0.0f};
        physics::RayHit hit;
        if (!physics::CastRayClosest(from, to, 0, hit))
            self->edgeBlock[index] = 1.0f;
    }

    for (int i = 0; i < 8; ++i) {
        const ape::Vec3& d = self->aroundDirections[i];
        const float w = self->edgeBlock[i];
        const ape::Vec3 blocked{d.x * w, d.y * w, d.z * w, 0.0f};
        const float into = faceDir.x * blocked.x + faceDir.y * blocked.y + faceDir.z * blocked.z;
        if (into > 0.0f) {
            faceDir.x -= into * blocked.x;
            faceDir.y -= into * blocked.y;
            faceDir.z -= into * blocked.z;
        }
    }

    const float remaining = std::sqrt(faceDir.x * faceDir.x + faceDir.y * faceDir.y + faceDir.z * faceDir.z);
    stick *= remaining;
    if (stick != 0.0f) {
        faceDir.x /= remaining;
        faceDir.y /= remaining;
        faceDir.z /= remaining;
    }
}

void GroundAimInput(GroundFrame& g)
{
    components::ShootingComponent* shooting = g.shooting;
    if (shooting->maxHeading > 0.0f && !g.Usable(kGA_Walk) && !g.Usable(kGA_Run))
        g.loco->moveDir = ClampHeadingToward(shooting->maxHeading, shooting->headingReference, g.loco->moveDir);
    if (g.Carrying()) {
        shooting->canAim = false;
        shooting->canAttack = false;
        shooting->hideReticle = false;
        return;
    }
    // The pad goes to the shooting component's input record.
    auto& record = *static_cast<components::ShootingComponent::Input*>(shooting->DataBlockA());
    using SI = components::ShootingComponent::Input;
    uint32_t flags = record.flags & ~SI::kInput_Mask;
    if (g.Down(kIn_Fire) && shooting->aiming)
        flags |= SI::kInput_Fire;
    if (g.Held(kIn_Fire) && shooting->aiming)
        flags |= SI::kInput_Bit30;
    if (g.Down(kIn_Aim))
        flags |= SI::kInput_Charge;
    if (g.Held(kIn_Aim))
        flags |= SI::kInput_Aim;
    if (g.Down(kIn_Special))
        flags |= SI::kInput_Bit27;
    if (g.Held(kIn_Special))
        flags |= SI::kInput_LockOn;
    record.flags = flags;
    AppPlayer& pad = g.Player().Pad();
    record.stick[0] = pad.GetAnalog(2);
    record.stick[1] = pad.GetAnalog(3);

    if (shooting->aimChanged && !shooting->aiming)
        g.loco->moveDir = shooting->AimDirection();
    shooting->canAim = true;
    shooting->hideReticle = true;
    shooting->canAttack = true;
    if (shooting->aiming && g.stick > 0.0f)
        AimMoveAdjust(g.self, g.loco->faceDir, g.stick);
    g.loco->moveFlags2 = (g.loco->moveFlags2 & ~kMove2_SuperShot) | (shooting->InSuperShot() ? kMove2_SuperShot : 0u);
}

// -- jump (0x0019806C-0x001980F8, 0x0019CD38) -------------------------------------------

bool GroundJump(GroundFrame& g)
{
    const bool jumpDown = g.Usable(kGA_Jump) && g.Down(kIn_Jump);
    if (jumpDown)
        g.loco->moveFlags2 |= kMove2_JumpDown;
    if (!g.Usable(kGA_Jump) || (g.loco->moveFlags2 & kMove2_SuperShot) || (g.combat && !g.combat->IsFree()))
        return false;
    if (g.self->GetState(1) == kAction1_Jump)
        return false;
    const bool superJump = g.Usable(kGA_SuperJump) && g.Held(kIn_SuperJump) && !(g.shooting && g.shooting->aiming);
    if ((g.loco->moveFlags2 & kMove2_JumpDown) || superJump)
        return g.Change(1, kAction1_Jump);
    g.self->SetAbilityBits3(kGA_Jump, 1);
    return false;
}

// -- sidle and crawl (0x001980F8-0x001981BC, 0x0019C8A8-0x0019CD34) ---------------------

// Takes the closest highlighted sidle spline within Attach.SidleRadiusMax.
bool TrySidle(GroundFrame& g)
{
    Character* self = g.self;
    const float radius = objects::g_characterAttachSidleRadiusMax.Get();
    const CharacterSidleQuery query = CharacterSidleQuery::Make(AttachSearchPoint(self, g.physics), radius,
                                                                objects::g_characterAutoSidle.Get(), g.input->move);
    ape::ApeTArray<ape::world::ApeSplineInstance*> splines;
    for (ape::world::ApeSplineInstance* spline : self->highlightSplines) {
        if (!spline)
            break;
        if (CharacterSidleSplineFilter(spline, &query))
            splines.PushBack(spline);
    }
    float t = 0.0f;
    float distance = 0.0f;
    const int index = ape::world::FindClosestSpline(splines, query.point, &t, &distance, nullptr, nullptr);
    if (index < 0 || distance > radius)
        return false;
    ape::world::ApeSplineInstance* spline = splines[size_t(index)];
    self->SetState(1, kAction1_Sidle);
    auto* start = reinterpret_cast<SidleStartData*>(self->StateData(1));
    start->spline = spline;
    start->kind = spline->GetKind();
    start->facing = ape::world::FindChildSpline(*spline);
    start->t = t;
    return true;
}

// Crawling needs a watcher marking a crawl zone and a crawl spline under
// the body within Attach.CrawlRadiusMax.
bool TryCrawl(GroundFrame& g)
{
    Character* self = g.self;
    if (self->GetState(1) == kAction1_Crawl)
        return false;
    ape::ApeTArray<void*>& watchers = self->Watchers();
    bool inZone = false;
    for (int i = int(watchers.Count()) - 1; i >= 0 && !inZone; --i) {
        const auto* watcher = static_cast<const Entity*>(watchers[size_t(i)]);
        inZone = watcher && watcher->HasTypeBit(kTypeBit_CrawlZone);
    }
    if (!inZone)
        return false;

    const float radius = objects::g_characterAttachCrawlRadiusMax.Get();
    CharacterSidleQuery query = CharacterSidleQuery::Make(AttachSearchPoint(self, g.physics), radius,
                                                          objects::g_characterAutoSidle.Get(), g.input->move);
    auto filter = [](ape::world::ApeSplineInstance* candidate, void* user) {
        return CharacterCrawlSplineFilter(candidate, static_cast<const CharacterSidleQuery*>(user));
    };
    float t = 0.0f;
    float distance = 0.0f;
    ape::world::ApeSplineInstance* spline = ape::world::FindClosestSpline(query.point, &t, &distance, filter, &query);
    if (!spline || distance > radius)
        return false;
    if (g.Usable(kGA_Crawl) && g.Down(kIn_Attach)) {
        self->SetState(1, kAction1_Crawl);
        self->SetState(2, 0);
        auto* start = reinterpret_cast<CrawlStartData*>(self->StateData(1));
        start->spline = spline;
        start->kindWord = (start->kindWord & 0x00FFFFFFu) | (uint32_t(spline->GetKind()) << 24) | kSplineKindWord_Attaching;
        start->t = t;
        return true;
    }
    // Characters that could crawl in another costume are told so.
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    if (!g.Usable(kGA_Crawl) && g.Usable(kGA_CrawlHint))
        hud::ShowTextByName(0.5f, kHud_Prompt, "$BUTTON_LTRIG2 $STR_COSTUME", false, false, nullptr, kNoTint);
    return false;
}

// -- carried entity (0x001981BC-0x00198298, 0x0019C78C-0x0019C8A4) ----------------------

bool GroundCarryActions(GroundFrame& g)
{
    Entity* carried = g.self->carried;
    if (!g.Carrying() || !carried)
        return false;
    if (!g.Usable(kGA_Carry) || g.Down(kIn_AttackA))
        return g.Change(1, kAction1_Throw);
    if (g.Usable(kGA_ThrowAim) && g.Held(kIn_Special)) {
        g.self->SetState(1, kAction1_Throw);
        return g.Change(2, 2);   // the aimed throw
    }
    if (g.Usable(kGA_CarryA) && g.Down(kIn_AttackB))
        return g.Change(1, kAction1_CarryA);
    if (g.Usable(kGA_CarryB) && g.Down(kIn_AttackC) && carried->HasTypeBit(kTypeBit_Character))
        return g.Change(1, kAction1_CarryB);
    return false;
}

// -- use (0x00198298-0x001982D0, 0x00198734-0x00198A58) ---------------------------------

// The first usable target ahead (with ability 45 alone only interactables
// whose definition allows the alternate use) is used on the use button: an
// item user takes its items, anything else starts the interaction.
bool TryInteract(GroundFrame& g)
{
    Character* self = g.self;
    const bool altOnly = g.Usable(kGA_InteractAlt) && !g.Usable(kGA_Interact);
    ape::Matrix34 rotation;
    CopyRotation(rotation, self->transform);
    ape::Matrix34 frame;
    ape::Matrix34FromRotationTranslation(frame, rotation, self->GetAimPoint());

    Entity* target = nullptr;
    for (Entity* candidate = g.targeting->NextTarget(kTargets_Use, nullptr); candidate;
         candidate = g.targeting->NextTarget(kTargets_Use, candidate)) {
        auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(candidate));
        if (!interaction)
            continue;
        if (altOnly && !(candidate->HasTypeBit(kTypeBit_Interactable) && DefAllowsAltInteraction(candidate->def)))
            continue;
        if (!interaction->CanInteract(frame, self->GetComponent00()))
            continue;
        target = candidate;
        break;
    }
    if (!target || !g.Down(kIn_Use))
        return false;

    auto* items = static_cast<components::InventoryComponent*>(EntityComponent12(target));
    if (items && items->HasItemsLeft() && items->enabled) {
        self->SetState(1, kAction1_ItemUse);
        reinterpret_cast<UseTargetData*>(self->StateData(1))->target = target;
        return true;
    }
    if (g.IsPlayer())
        ShowCharacterHint();
    if (g.combat && g.combat->IsAttacking()) {
        g.combat->ResetState();
        g.Anim()->StopLayer(kAttackStopClip);
    }
    self->SetState(1, kAction1_Interact);
    self->SetState(2, 0);
    reinterpret_cast<UseTargetData*>(self->StateData(1))->target = target;
    target->AddRef();
    return true;
}

// -- pick up (0x00198594-0x00198734) ----------------------------------------------------

// The nearest carriable target within Carry.TargetRadiusMax (the far value
// with ability 98) is picked up with button C; without one the button
// still starts the pick up (of nothing).
bool TryPickUp(GroundFrame& g)
{
    const float radius = objects::g_characterCarryTargetRadiusMax.At(g.Usable(kGA_CarryRange) ? 1 : 0);
    Entity* found = nullptr;
    if (g.targeting) {
        for (Entity* candidate = g.targeting->NextTarget(kTargets_Carry, nullptr); candidate;
             candidate = g.targeting->NextTarget(kTargets_Carry, candidate)) {
            if (LengthSq(Delta(candidate->GetAimPoint(), g.self->transform.translation)) > radius * radius)
                continue;
            if (candidate->listener && !AIOf(candidate)->CanBeTakenDown())
                continue;
            if (TeamOf(candidate) != 0) {
                found = candidate;
                break;
            }
        }
    }
    if (g.Down(kIn_AttackC)) {
        g.self->SetState(1, kAction1_PickUp);
        reinterpret_cast<PickUpStartData*>(g.self->StateData(1))->target = found;
        return true;
    }
    if (found)
        g.self->SetAbilityBits3(kGA_Carry, 1);
    return false;
}

// -- smoke bomb, roar, hard landing (0x00198318-0x00198594, 0x0019C67C-0x0019C788) ------

void GroundSmokeBomb(GroundFrame& g)
{
    const int variant = g.Usable(kGA_SmokeBomb2) ? 1 : 0;
    if (g.Carrying() || !g.IsPlayer())
        return;
    GamePlayer& player = g.Player();
    const float cost = objects::g_characterSmokeBombPowerCost.Get();
    if (player.meter < cost)
        return;
    if (!g.Down(kIn_Special)) {
        g.self->SetAbilityBits3(kGA_SmokeBomb1 + variant, 1);
        return;
    }
    if (!g.combat)
        return;
    const uint32_t name = ape::HashNameNoCase(ape::TempFormat("%s_Attack_SmokeBomb%d", g.def->name, variant + 1));
    CombatAttack* attack = components::FindCombatAttack(name, false);
    if (!attack)
        return;
    uint32_t& request = *static_cast<uint32_t*>(g.combat->DataBlockA());
    g.combat->ResetState();
    request = (request & 0x03FFFFFFu) | (1u << 29) | (1u << 26);
    g.combat->queuedAttack = attack;
    player.HoldMeter(std::max(player.meter - cost, 0.0f));
}

bool GroundPowerMoves(GroundFrame& g)
{
    if ((g.Usable(kGA_SmokeBomb1) || g.Usable(kGA_SmokeBomb2)) && !g.CombatBusy())
        GroundSmokeBomb(g);

    if (g.Usable(kGA_Roar) && !g.CombatBusy() && g.IsPlayer() && !g.Carrying() &&
        g.Player().meter >= objects::g_characterRoarPowerThreshold.Get()) {
        if (g.Down(kIn_Roar))
            return g.Change(1, kAction1_Roar);
        g.self->SetAbilityBits3(kGA_Roar, 1);
    }

    if (g.Usable(kGA_LandHard) && !g.Carrying()) {
        if ((g.loco->moveFlags2 & kMove2_LandedHard) && g.self->GetComponent(kComp_BallRollGround))
            return g.Change(0, kState0_HardLanding);
        g.self->SetAbilityBits3(kGA_LandHard, 1);
    }
    return false;
}

// -- binocucom (0x00198A88-0x00198B1C) --------------------------------------------------

bool TryBinocucom(GroundFrame& g)
{
    if (!EntityGadget(g.self) || !g.Down(kIn_Binocucom) || !g.self->CanUseBinocucom())
        return false;
    if (components::BinocucomComponent::HasPower())
        return g.Change(1, kAction1_Binocucom);
    components::BinocucomComponent::PlayNoPowerScript();
    return false;
}

// -- sneak target (0x00198B1C-0x00198F70, 0x0019903C-0x00199614) ------------------------

// The enemy can be snuck up on now.
bool Sneakable(const Entity* enemy)
{
    if (!enemy->listener)
        return false;
    levels::ai::AIController* ai = AIOf(enemy);
    return ai->CanBeSneakedUpOn() || ai->IsHelpless();
}

// Best new sneak target: the first opposing, undisguised, sneakable
// character within Sneak.RadiusMid (and Sneak.HeightDiffMax), approached
// from behind (beyond Sneak.AngleMin off its facing, unless helpless) and,
// with Sneak.RaycastMode, in sight. `currentHidden` tells whether the
// current target was among those out of sight.
Entity* FindSneakTarget(GroundFrame& g, bool& currentHidden)
{
    Character* self = g.self;
    currentHidden = false;
    const float radiusMid = objects::g_characterSneakRadiusMid.Get();
    for (Entity* candidate = g.targeting->NextTarget(kTargets_Sneak, nullptr); candidate;
         candidate = g.targeting->NextTarget(kTargets_Sneak, candidate)) {
        if (!candidate->HasTypeBit(kTypeBit_Character) || TeamOf(candidate) == TeamOf(self) ||
            static_cast<Character*>(candidate)->IsDisguised() || !Sneakable(candidate))
            continue;
        const ape::Vec3 d = Delta(candidate->transform.translation, self->transform.translation);
        const float distSq = LengthSq(d);
        if (std::fabs(d.y) > objects::g_characterSneakHeightDiffMax.Get() || distSq > radiusMid * radiusMid)
            continue;
        const float inv = 1.0f / std::sqrt(distSq);
        const ape::Vec3 dir = {d.x * inv, d.y * inv, d.z * inv, 0.0f};
        const ape::Vec3& facing = candidate->transform.zAxis;
        const float angle = ape::AngleFromCosine(facing.x * dir.x + facing.y * dir.y + facing.z * dir.z);
        if (!AIOf(candidate)->IsHelpless() && angle < objects::g_characterSneakAngleMin.Get() * kDeg)
            continue;
        if (objects::g_characterSneakRaycastMode.Get() != 0) {
            physics::RayHit hit;
            const uint32_t filter = physics::CalcFilterInfo(13, g.physics->filterInfo >> 16, 0, 0);
            if (physics::CastRayClosest(g.physics->BodyCenter(), candidate->GetAimPoint(), filter, hit)) {
                currentHidden = currentHidden || candidate == g.data->sneakTarget;
                continue;
            }
        }
        return candidate;
    }
    return nullptr;
}

// Keeps or replaces the sneak target and works out what can be done to it.
void UpdateSneakTarget(GroundFrame& g)
{
    Character* self = g.self;
    GroundStateData* data = g.data;
    Entity* best = nullptr;
    bool currentHidden = false;
    if (g.targeting && (g.Usable(kGA_Sneak) || g.Usable(kGA_Pickpocket)) && !g.Carrying() &&
        !(g.combat && g.combat->IsAttacking()) && self->GetState(2) != kStep_Sprint)
        best = FindSneakTarget(g, currentHidden);

    // Keep the current target while it stays sneakable and close enough.
    Entity* current = data->sneakTarget;
    const float distSq = current ? LengthSq(Delta(current->transform.translation, self->transform.translation)) : FLT_MAX;
    const float mid = objects::g_characterSneakRadiusMid.Get();
    const float max = objects::g_characterSneakRadiusMax.Get();
    const bool keep = current && current->IsAlive() && !static_cast<ScriptedEntity*>(current)->IsDead() &&
                      Sneakable(current) && !(best && best != current && distSq > mid * mid) &&
                      distSq <= max * max && !(!best && currentHidden) && self->GetState(2) != kStep_Sprint;
    if (!keep) {
        ReleaseRef(data->sneakTarget);
        data->sneakTarget = best;
        if (best)
            best->AddRef();
    }
    if (data->lastTarget && !data->lastTarget->IsAlive())
        ReleaseRef(data->lastTarget);
    Entity* target = data->sneakTarget;
    if (target && target != data->lastTarget) {
        ReleaseRef(data->lastTarget);
        data->lastTarget = target;
        target->AddRef();
    }

    data->flags &= ~(kGround_Pickpocket | kGround_Takedown);
    if (!target) {
        data->flags &= ~kGround_SneakTarget;
        return;
    }
    if (g.Usable(kGA_Sneak) && !(g.combat && g.combat->IsAttacking())) {
        self->SetClassBit(kClass_Sneaking, true);
        self->UpdateSkin(false);
    }
    levels::ai::AIController* ai = AIOf(target);
    const ape::Vec3 d = Delta(target->transform.translation, self->transform.translation);
    const float targetDistSq = LengthSq(d);
    const float radiusMin = objects::g_characterSneakRadiusMin.Get();
    if (targetDistSq >= radiusMin * radiusMin) {
        if (targetDistSq > mid * mid)
            data->flags &= ~kGround_SneakTarget;
    } else {
        const float detect = objects::g_characterSneakPickPocketDetectDist.Get();
        bool inReach = false;
        if (targetDistSq <= detect * detect) {
            ape::Vec3 flat = {d.x, 0.0f, d.z, 0.0f};
            ape::Vec3Normalize(flat);
            const ape::Vec3& facing = target->transform.zAxis;
            const float angle = ape::AngleFromCosine(flat.x * facing.x + flat.y * facing.y + flat.z * facing.z);
            inReach = angle <= objects::g_characterSneakPickPocketAngle.Get() * kDeg || ai->IsHelpless();
        }
        if (inReach) {
            const float takedown = objects::g_characterSneakTakedownDist.Get();
            if (targetDistSq <= takedown * takedown && !ai->IsCalm() && !ai->IsHelpless() &&
                TeamOf(target) != uint32_t(kTeam_Boss) && !ai->IsBoss() && !ai->CanPitch())
                data->flags |= kGround_Takedown;
            if (g.Usable(kGA_Pickpocket)) {
                auto* items = static_cast<components::InventoryComponent*>(EntityComponent12(target));
                if (items && items->enabled && items->HasItemsLeft())
                    data->flags |= kGround_Pickpocket;
            }
        }
        if (g.Usable(kGA_Sneak) && (data->flags & (kGround_Takedown | kGround_Pickpocket)))
            data->flags |= kGround_SneakTarget;
    }
}

// Pickpocket, takedown and the ability 70 action on the sneak target
// (0x00198F14-0x00199734).
bool GroundSneakActions(GroundFrame& g)
{
    Character* self = g.self;
    GroundStateData* data = g.data;
    if (data->flags & kGround_SneakTarget) {
        self->SetClassBit(kClass_FaceTarget, true);
        g.loco->moveDir = Delta(data->sneakTarget->transform.translation, self->transform.translation);
    }
    // The wheelchair's arm does the pickpocketing.
    if (g.wheelchair) {
        const bool want = (data->flags & kGround_Pickpocket) != 0;
        if (want != ((data->flags & kGround_ArmUser) != 0)) {
            if (want)
                g.wheelchair->AddArmUser(1);
            else
                g.wheelchair->RemoveArmUser(1);
            data->flags = want ? (data->flags | kGround_ArmUser) : (data->flags & ~kGround_ArmUser);
        }
    }
    if (data->flags & kGround_Pickpocket) {
        if (g.Down(kIn_Pickpocket)) {
            Entity* target = data->sneakTarget;
            self->SetState(1, kAction1_ItemUse);
            reinterpret_cast<UseTargetData*>(self->StateData(1))->target = target;
            return true;
        }
        self->SetAbilityBits3(kGA_Pickpocket, 1);
    }
    if ((data->flags & kGround_Takedown) && g.Usable(kGA_Takedown)) {
        if (g.Down(kIn_AttackB)) {
            Entity* target = data->sneakTarget;
            self->SetState(1, kAction1_Takedown);
            reinterpret_cast<TakedownStartData*>(self->StateData(1))->target = target;
            return true;
        }
        self->SetAbilityBits3(kGA_Takedown, 1);
        self->SetAbilityBits3(kGA_TakedownB, 1);
    }
    if (g.Usable(kGA_Ability70) && self->GetState(2) <= kStep_Sprint) {
        if (g.Held(kIn_Ability70))
            return g.Change(1, kAction1_Ability70);
        self->SetAbilityBits3(kGA_Ability70, 1);
    }
    return false;
}

// -- per-frame checks before the step (0x00199734-0x00199A70) ---------------------------

// A player stepping onto the special ground material is logged.
void RecordGroundMaterial(GroundFrame& g)
{
    if (!g.IsPlayer() || !g.self->GetComponent00())
        return;
    const uint32_t material = g.physics->groundMaterial;
    const uint32_t last = (g.loco->moveFlags2 & kMove2_MaterialMask) >> kMove2_MaterialShift;
    if (last != material && material == kGroundMaterial_Special) {
        GameEvent event;
        InitEvent03(event, nullptr, 0, 0, 0);
        g_game->RecordEvent(g.self->PlayerSlot(), event);
    }
    g.loco->moveFlags2 = (g.loco->moveFlags2 & ~kMove2_MaterialMask) | ((material & 0xFF) << kMove2_MaterialShift);
}

// While walking, running or sprinting: a player moving fast who lets go of
// the stick or turns sharply skids; others stop to turn.
bool CheckSkidOrStop(GroundFrame& g)
{
    Character* self = g.self;
    const int step = self->GetState(2);
    if (step < kStep_Walk || step > kStep_Sprint)
        return false;
    const float angleMax = g.move->groundAnglemaxDefault * kDeg;
    const bool sharpTurn = std::fabs(g.loco->turnAngle) > angleMax;
    if (objects::g_characterMoveGroundSkidEnable.Get() && g.Usable(kGA_Skid) &&
        !(g.data->flags & kGround_SuperSprint) && !g.Carrying() && g.IsPlayer() &&
        self->TimeInState(2) >= objects::g_characterMoveGroundSkidTimeMin.Get() &&
        ape::Vec3Length(g.physics->FrameVelocity()) >= g.move->groundSkidSpeedMin &&
        (g.stick < g.move->groundJoyMinWalk || sharpTurn))
        return g.Change(2, kStep_Skid);
    if (!g.Has(kClass_FaceTarget) && !(g.data->flags & kGround_SuperSprint) && sharpTurn)
        return g.Change(2, kStep_Idle);
    return false;
}

// Two sprint presses within Move.Ground.SprintDblTapTimeMax ask for the
// super sprint.
void CountSprintTaps(GroundFrame& g)
{
    GroundStateData* data = g.data;
    Character* self = g.self;
    const bool driven = self->extController && self->field_17C == self->extController;
    if (!g.Held(kIn_Sprint) || !g.IsPlayer() || driven) {
        data->flags &= ~kGround_SprintTap;
        return;
    }
    if (!g.Down(kIn_Sprint))
        return;
    if (data->sprintTapTimer > 0.0f) {
        ++data->sprintTaps;
        if (data->sprintTaps > 1 && data->sprintTapTimer <= objects::g_characterMoveGroundSprintDblTapTimeMax.Get())
            data->flags |= kGround_SprintTap;
    }
    data->sprintTapTimer = 0.0f;
}

// The sprint can start (or go on): the sprint ability (with the carry
// sprint while carrying), no attack limit, and the button held or a player's
// stick pushed all the way.
bool SprintAllowed(const GroundFrame& g)
{
    return g.Usable(kGA_Sprint) && (!g.Carrying() || g.Usable(kGA_CarrySprint));
}
bool SprintWanted(const GroundFrame& g)
{
    return !g.MoveLimitBelow(CombatAttack::kMove_Sprint) &&
           (g.Held(kIn_Sprint) || (g.stick >= g.move->groundJoyMinSprint && g.IsPlayer()));
}

// Aim dodge from the aim mode: button C with the stick pushed, once the
// cooldown is over (and not with an always-on lock).
bool TryAimDodge(GroundFrame& g)
{
    if (!g.Has(kClass_AimMode) || !g.Down(kIn_AttackC) || g.stick < 0.5f || g.self->field_3E8 > 0.0f)
        return false;
    if (g.shooting && g.shooting->lockOnAlways)
        return false;
    return g.Change(2, kStep_AimDodge + g.self->MoveInputQuadrant());
}

// Turns the locomotion clip speed to the movement speed and records its
// phase.
void FollowCycle(GroundFrame& g, float animSpeed)
{
    components::AnimComponent* anim = g.Anim();
    anim->SetLayerSpeed(g.loco->speedMax / animSpeed, 0);
    g.loco->animPhase = Fraction(anim->LayerTime(true, 0));
}
void PlayCycle(GroundFrame& g, uint32_t clip, float blend)
{
    components::AnimComponent* anim = g.Anim();
    anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, clip, 0, true, -1, 0);
    anim->SetLayerTime(g.loco->animPhase, true, 0);
}

// -- step 0: idle (0x00199ABC-0x00199CDC, 0x00199E30-0x0019A3CC) ------------------------

// Idle turn on the spot: a clip scrubbed by the turn angle (up to
// Move.Ground.TurnOffsetAngleMax either way).
void IdleTurnOffset(GroundFrame& g)
{
    const float t = g.loco->turnAngle / (objects::g_characterMoveGroundTurnOffsetAngleMax.Get() * kDeg);
    const float clamped = std::clamp(t, -1.0f, 1.0f);
    g.Anim()->SetLayerTime((clamped + 1.0f) * 0.5f, true, 0);
    g.self->SetTimeInState(2, 0.0f);
}

// Standing still for long enough leaves the combat stance, or (on level
// ground, without a look-at target) switches to the idle variant.
void IdleTimeout(GroundFrame& g, components::IKComponent* ik)
{
    Character* self = g.self;
    const float limit = self->skinMode == Character::kSkin_Variant2 ? objects::g_characterMoveGroundCombatIdleTimeMax.Get()
                                                                     : g.move->groundIdleTime;
    if (self->TimeInState(2) < limit || g.Has(kClass_IdleTimeoutBlock))
        return;
    const int32_t before = self->skinMode;
    if (before == Character::kSkin_Variant2) {
        self->skinMode = Character::kSkin_Default;
    } else if (before == Character::kSkin_Default && !g.Has(kClass_NoIdleVariant) && !(ik && ik->HasLookAtTarget())) {
        const float slope = ape::AngleFromCosine(g.physics->GroundNormal().y);
        if (slope <= objects::g_characterMoveGroundIdleAngleMax.Get() * kDeg)
            self->skinMode = Character::kSkin_Variant1;
    }
    if (before != self->skinMode) {
        self->UpdateSkin(true);
        self->SetTimeInState(2, 0.0f);
    }
}

bool StepIdle(GroundFrame& g)
{
    Character* self = g.self;
    GroundStateData* data = g.data;
    components::AnimComponent* anim = g.Anim();

    if (g.Usable(kGA_Walk) && g.stick >= g.move->groundJoyMinWalk &&
        (std::fabs(g.loco->turnAngle) <= g.move->groundAnglemaxDefault * kDeg || g.Has(kClass_FaceTarget)) &&
        !g.MoveLimitBelow(CombatAttack::kMove_Walk))
        return g.Change(2, kStep_Walk);
    if (TryAimDodge(g))
        return true;

    if (g.combat && g.combat->IsAttacking()) {
        if (self->FramesInState(2) == 0 || anim->IsDone(0, false))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_GroundIdle, 0, false, -1, 0);
        self->SetTimeInState(2, 0.0f);
        data->flags &= ~(kGround_TurnClip | kGround_EdgePeer);
    } else if (!(data->flags & kGround_KeepClip)) {
        auto* ik = static_cast<components::IKComponent*>(self->GetComponent(kComp_IKGround));
        if (g.shooting && g.shooting->aiming) {
            data->flags &= ~kGround_EdgePeer;
        } else if (objects::g_characterMoveGroundEdgePeerEnable.Get() && !g.Carrying() && g.Usable(kGA_EdgePeer) &&
                   self->TimeInState(2) >= objects::g_characterMoveGroundEdgePeerDelay.Get() && ik && !ik->CanSolve() &&
                   !(data->flags & kGround_EdgePeer)) {
            // Standing at an edge the feet cannot reach down from.
            anim->PlayAnim(1.0f, g.Blend(), 0.0f, 0.0f, kClip_EdgePeer, 0, true, -1, 0);
            data->flags |= kGround_EdgePeer;
        }
        if (!(data->flags & kGround_EdgePeer)) {
            if (g.move->groundTurnInPlace &&
                std::fabs(g.loco->turnAngle) >= objects::g_characterMoveGroundTurnOffsetAngleMin.Get() * kDeg) {
                if (!(data->flags & kGround_TurnClip) && anim->CurrentSetName() == anim->animSetName) {
                    anim->PlayAnim(0.0f, 0.25f, 0.0f, 0.0f, kClip_TurnOffset, 0, false, -1, 0);
                    data->flags |= kGround_TurnClip;
                }
            } else if (data->flags & kGround_TurnClip) {
                anim->StopLayer(0);
                data->flags &= ~kGround_TurnClip;
            }
            if (data->flags & kGround_TurnClip) {
                IdleTurnOffset(g);
            } else {
                IdleTimeout(g, ik);
                if (self->FramesInState(2) == 0 || anim->IsDone(0, false) || (data->flags & kGround_ReplayIdle))
                    anim->PlayAnim(1.0f, g.Blend(), 0.0f, 0.0f, kClip_GroundIdle, 0, false, -1, 0);
            }
        }
    }
    if (anim->CurrentSetName() == g.def->skinModels[2])   // the idle anim set
        self->SetClassBit(kClass_LocoBusy, true);
    g.loco->animPhase = 0.5f;
    return false;
}

// -- steps 1-2: walk and run (0x0019BDB4-0x0019C538) ------------------------------------

bool StepWalk(GroundFrame& g)
{
    const MoveSettingsBlock& move = *g.move;
    if (g.Has(kClass_AimMode))
        return g.Change(2, kStep_AimWalk);
    if (!g.Usable(kGA_Walk) || g.stick < move.groundJoyMinWalk || g.MoveLimitBelow(CombatAttack::kMove_Walk))
        return g.Change(2, kStep_Idle);
    if (g.Has(kClass_FaceTarget))
        return g.Change(2, kStep_Strafe);
    if (SprintAllowed(g) && !g.MoveLimitBelow(CombatAttack::kMove_Sprint)) {
        if (SprintWanted(g))
            return g.Change(2, kStep_Sprint);
        g.self->SetAbilityBits3(kGA_Sprint, 1);
    }
    if (g.Usable(kGA_Run) && g.stick >= move.groundJoyMinRun && !g.MoveLimitBelow(CombatAttack::kMove_Run))
        return g.Change(2, kStep_Run);

    if (g.StepClipDue())
        PlayCycle(g, kClip_GroundWalk, g.Blend());
    const float stick = std::min(g.stick, move.groundJoyMinRun);
    g.stick = stick;
    g.loco->speedMax = stick * stick * move.groundSpeedmaxDefault;
    FollowCycle(g, move.groundWalkAnimSpeed);
    return false;
}

bool StepRun(GroundFrame& g)
{
    const MoveSettingsBlock& move = *g.move;
    if (g.Has(kClass_AimMode))
        return g.Change(2, kStep_AimWalk);
    if (SprintAllowed(g) && g.stick >= move.groundJoyMinWalk && !g.MoveLimitBelow(CombatAttack::kMove_Sprint)) {
        if (SprintWanted(g))
            return g.Change(2, kStep_Sprint);
        g.self->SetAbilityBits3(kGA_Sprint, 1);
    }
    if (!g.Usable(kGA_Run) || g.stick < move.groundJoyMinRun || g.MoveLimitBelow(CombatAttack::kMove_Run)) {
        // Back to walking, a little further along the cycle.
        g.loco->animPhase = Fraction(g.loco->animPhase + objects::g_characterMoveGroundWalkCycleAdvance.Get());
        return g.Change(2, kStep_Walk);
    }
    if (g.Has(kClass_FaceTarget))
        return g.Change(2, kStep_Strafe);
    if (g.StepClipDue())
        PlayCycle(g, kClip_GroundRun, g.Blend());
    g.loco->speedMax = g.stick * g.stick * move.groundSpeedmaxDefault;
    FollowCycle(g, move.groundRunAnimSpeed);
    return false;
}

// -- step 3: sprint (0x0019A954-0x0019AAAC, 0x0019B3F0-0x0019BDB0) ----------------------

// A double tap on entering the sprint starts the super sprint at the
// highest level the meter pays for.
void StartSuperSprint(GroundFrame& g)
{
    GroundStateData* data = g.data;
    GamePlayer& player = g.Player();
    uint32_t level = 0;
    if (g.Usable(kGA_SuperSprint2) && player.meter >= objects::g_characterMoveGroundSprintSuper2Cost.At(0))
        level = 2;
    else if (g.Usable(kGA_SuperSprint1) && player.meter >= objects::g_characterMoveGroundSprintSuper1Cost.At(0))
        level = 1;
    data->flags = (data->flags & ~kGround_SuperLevelMask) | (level << kGround_SuperLevelShift);
    // NOTE: the console marks the super sprint only for level 1.
    data->flags = (data->flags & ~kGround_SuperSprint) | (level == 1 ? kGround_SuperSprint : 0u);
}

const ape::TuningVec2& SuperSprintCost(uint32_t level)
{
    return level == 2 ? objects::g_characterMoveGroundSprintSuper2Cost : objects::g_characterMoveGroundSprintSuper1Cost;
}
const ape::TuningVec2& SprintAttackCost(uint32_t level)
{
    return level == 2 ? objects::g_characterMoveGroundSprintAttack2Cost : objects::g_characterMoveGroundSprintAttack1Cost;
}
constexpr uint32_t kSuperSprintFlags = kGround_SprintTap | kGround_SuperSprint | kGround_SuperLevelMask;

// The sprint attack of the super sprint ("%s_Attack_Sprint<n>", 1 or 2 by
// ability 78): started with the sprint button on entering the step and paid
// from the meter, then kept up (and paid by the second) while the button is
// held (level 2: at least SprintAttackTimeMin).
void SprintAttack(GroundFrame& g, SprintStepData* sprint)
{
    Character* self = g.self;
    GroundStateData* data = g.data;
    CombatComponent* combat = g.combat;
    if (!combat)
        return;
    GamePlayer& player = g.Player();
    uint32_t& request = *static_cast<uint32_t*>(combat->DataBlockA());
    const uint32_t wanted = g.Usable(kGA_SprintAttack2) ? 2 : 1;

    if (self->FramesInState(2) == 0 && g.Down(kIn_Sprint)) {
        const uint32_t name = ape::HashNameNoCase(ape::TempFormat("%s_Attack_Sprint%d", g.def->name, int(wanted)));
        CombatAttack* attack = components::FindCombatAttack(name, false);
        const float cost = SprintAttackCost(wanted).At(0);
        if (attack && player.meter >= cost) {
            combat->ResetState();
            request = (request & 0x1FFFFFFFu) | (1u << 29);
            combat->queuedAttack = attack;
            player.HoldMeter(player.meter - cost);
            data->flags = (data->flags & ~kGround_SprintAttackMask) | (wanted << kGround_SprintAttackShift) |
                          kGround_SuperSprint;
            if (camera::DefaultCameraMode* top = TopDefaultCamera()) {
                sprint->camera = top;
                sprint->savedFov = top->targetSettings.fov;
                top->targetSettings.fov = objects::g_characterMoveGroundSprintAttackFOV.Get();
            }
            static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
            sprint->hud = hud::Find(kHud_SprintAttack);
            if (sprint->hud)
                sprint->hud->ShowText(-1.0f, nullptr, false, false, nullptr, kNoTint);
        }
    }

    const uint32_t level = (data->flags & kGround_SprintAttackMask) >> kGround_SprintAttackShift;
    const bool hold = g.Held(kIn_Sprint) ||
                      (level == 2 && self->TimeInState(2) < objects::g_characterMoveGroundSprintAttackTimeMin.Get());
    request = (request & ~(7u << 26)) | (hold ? (1u << 26) : 0u);
    if (level == 0 || self->FramesInState(2) == 0)
        return;

    const float meter = std::max(player.meter - SprintAttackCost(level).At(1) * g.msg->dt, 0.0f);
    player.HoldMeter(meter);
    if (meter > 0.0f && combat->IsAttacking() && combat->HeldKind() != 0)
        return;
    // Out of power or let go: the attack ends.
    data->flags &= ~(kGround_SprintTap | kGround_SprintAttackMask | kGround_SuperSprint);
    combat->ResetState();
    EndSprintAttackExtras(sprint);
}

bool StepSprint(GroundFrame& g)
{
    Character* self = g.self;
    GroundStateData* data = g.data;
    const MoveSettingsBlock& move = *g.move;
    auto* sprint = reinterpret_cast<SprintStepData*>(self->StateData(2));

    if (self->FramesInState(2) == 0 && (data->flags & kGround_SprintTap))
        StartSuperSprint(g);
    if (data->flags & kGround_SuperSprint)
        data->flags |= kGround_SprintTap;
    if (g.Has(kClass_AimMode))
        return g.Change(2, kStep_AimWalk);

    const bool super = (data->flags & kGround_SuperSprint) != 0;
    const bool keep = SprintAllowed(g) && g.stick >= move.groundJoyMinWalk &&
                      !g.MoveLimitBelow(CombatAttack::kMove_Sprint) &&
                      (self->TimeInState(2) < objects::g_characterMoveGroundSprintTimeMin.Get() || g.Held(kIn_Sprint) ||
                       (g.IsPlayer() && g.stick >= move.groundJoyMinSprint));
    if (!keep && !super) {
        data->flags &= ~kSuperSprintFlags;
        return g.Change(2, kStep_Run);
    }
    // A sprint press during the super sprint ends it.
    if (self->FramesInState(2) != 0 && g.Down(kIn_Sprint) && super)
        return g.Change(2, kStep_Run);
    if (super && g.Usable(kGA_Attack) && !g.Carrying() && (g.Usable(kGA_SprintAttack1) || g.Usable(kGA_SprintAttack2)))
        SprintAttack(g, sprint);

    g.loco->speedMax = move.groundSpeedmaxSprint;
    if (const uint32_t level = (data->flags & kGround_SuperLevelMask) >> kGround_SuperLevelShift) {
        // The super sprint drains the meter and ends with it.
        GamePlayer& player = g.Player();
        const float meter = std::max(player.meter - SuperSprintCost(level).At(1) * g.msg->dt, 0.0f);
        player.HoldMeter(meter);
        if (meter != 0.0f)
            g.loco->speedMax = objects::g_characterMoveGroundSprintSuperSpeed.At(int(level) - 1);
        else
            data->flags &= ~kSuperSprintFlags;
    }

    const bool superClip = (data->flags & kGround_SuperLevelMask) && !(data->flags & kGround_SprintAttackMask);
    if (g.StepClipDue() || ((data->flags & kGround_SuperClip) != 0) != superClip) {
        PlayCycle(g, kClip_Sprint[superClip ? 1 : 0], g.Blend());
        data->flags = (data->flags & ~kGround_SuperClip) | (superClip ? kGround_SuperClip : 0u);
        if (superClip || g.Usable(kGA_SprintFx)) {
            auto* fx = static_cast<components::FxComponent*>(self->GetComponent(kComp_Fx));
            if (fx && fx->CurrentMode() == kFxMode_None)
                fx->SetMode(kFxMode_Sprint);
        }
        if (superClip) {
            sprint->fx = self->StartScriptByName(ape::TempFormat("%s_SuperSprint_FX", g.def->animPrefix), 0, false);
            if (sprint->fx) {
                sprint->fx->SetRemoveWhenFinished(false);
                ape::ApeAnimScriptInstance::Register(sprint->fx);
            }
        } else {
            EndScript(sprint->fx);
        }
    }
    FollowCycle(g, move.groundSprintAnimSpeed);
    self->SetReference1A4(nullptr);
    self->SetClassBit(kClass_FaceTarget, false);
    return false;
}

// -- step 4: skid (0x0019A4D4-0x0019A5E4, 0x0019B330-0x0019B3EC) ------------------------

bool StepSkid(GroundFrame& g)
{
    Character* self = g.self;
    const MoveSettingsBlock& move = *g.move;
    auto* skid = reinterpret_cast<SkidStepData*>(self->StateData(2));
    uint32_t direction = 0;
    if (std::fabs(g.loco->turnAngle) >= move.groundAnglemaxDefault * kDeg)
        direction = g.loco->turnAngle >= 0.0f ? 2 : 1;
    components::AnimComponent* anim = g.Anim();
    if (self->FramesInState(2) == 0 || direction > skid->direction) {
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Skid[direction], 0, false, -1, 0);
        skid->direction = direction;
    }
    if (anim->IsDone(0, false) || self->TimeInState(2) >= move.groundSkidTimeMax)
        return g.Change(2, kStep_Idle);
    g.physics->input.field_D8 = move.groundSkidFrictionScalar;
    return false;
}

// -- steps 5-8: strafing (0x0019AFD0-0x0019B32C) ----------------------------------------

// Strafe direction of the stick relative to the facing, in degrees round
// from the facing (with Move.Ground.StrafeAnalogDeg either side of the
// diagonals): 5 forward, 6 left, 7 right, 8 back. A change moves the
// step there, carrying the cycle phase (0x001657A8).
// @func 0x001657A8 Character::SelectStrafeStep
bool SelectStrafeStep(Character* self, const ControlInput* input, float margin)
{
    const ape::Vec3& move = input->move;
    const ape::Vec3& ahead = self->transform.zAxis;
    const ape::Vec3& side = self->transform.xAxis;
    const float cosAhead = std::clamp(move.x * ahead.x + move.y * ahead.y + move.z * ahead.z, -1.0f, 1.0f);
    const float cosSide = std::clamp(move.x * side.x + move.y * side.y + move.z * side.z, -1.0f, 1.0f);
    const float turned = std::acos(cosAhead) * 57.2958f;
    const float angle = cosSide < 0.0f ? turned : 360.0f - turned;

    int step;
    if (angle >= 90.0f - margin && angle <= 90.0f + margin)
        step = 7;
    else if (angle > 90.0f + margin && angle <= 270.0f - margin)
        step = 8;
    else if (angle > 270.0f - margin && angle <= 270.0f + margin)
        step = 6;
    else
        step = 5;
    if (self->GetState(2) == step)
        return false;
    self->SetState(2, step);
    reinterpret_cast<StrafeStepData*>(self->StateData(2))->phase = Fraction(self->GetAnimElapsed(true, 0));
    return true;
}

bool StepStrafe(GroundFrame& g)
{
    Character* self = g.self;
    const MoveSettingsBlock& move = *g.move;
    if (g.Has(kClass_AimMode))
        return g.Change(2, kStep_AimWalk);
    if (SprintAllowed(g) && SprintWanted(g))
        return g.Change(2, kStep_Sprint);
    if (g.stick < move.groundJoyMinWalk)
        return g.Change(2, kStep_Idle);
    if (!g.Has(kClass_FaceTarget))
        return g.Change(2, kStep_Walk);

    const bool combat = g.Has(kClass_CombatStance);
    const float speedMax = combat ? move.groundCombatSpeedmax : move.groundSneakSpeedmax;
    const float animSpeed = combat ? move.groundCombatAnimSpeed : move.groundSneakAnimSpeed;
    if (g.StepClipDue())
        PlayCycle(g, StepClip(self->GetState(2)), g.Blend());
    else if (SelectStrafeStep(self, g.input, move.groundStrafeAnalogDeg))
        return true;
    g.loco->speedMax = g.stick * g.stick * speedMax;
    FollowCycle(g, animSpeed);
    return false;
}

// -- steps 9-16: aimed walk and run (0x0019A8BC-0x0019A8FC, 0x0019AC00-0x0019AFCC) ------

bool StepAim(GroundFrame& g)
{
    Character* self = g.self;
    const MoveSettingsBlock& move = *g.move;
    if (!g.Has(kClass_AimMode))
        return g.Change(2, kStep_Walk);
    if (!g.Usable(kGA_Walk) || g.stick < move.groundJoyMinWalk)
        return g.Change(2, kStep_Idle);
    if (TryAimDodge(g))
        return true;

    const bool run = g.stick >= move.groundJoyMinRun;
    const int quadrant = self->MoveInputQuadrant();
    const int step = (run ? kStep_AimRun : kStep_AimWalk) + quadrant;
    if (g.StepClipDue()) {
        PlayCycle(g, StepClip(step), 0.25f);
    } else if (self->GetState(2) != step) {
        self->SetState(2, step);
        reinterpret_cast<StrafeStepData*>(self->StateData(2))->phase = Fraction(self->GetAnimElapsed(true, 0));
        return true;
    }
    g.loco->speedMax = g.stick * g.stick * move.groundAimSpeedmaxRun;
    FollowCycle(g, run ? move.groundRunAnimSpeed : move.groundWalkAnimSpeed);
    self->SetClassBit(kClass_LocoBusy, true);
    return false;
}

// -- steps 17-20: aim dodge (0x0019A5F8-0x0019A8B8, 0x0019AB28-0x0019ABFC) --------------

// The dodge clip moves the character: its root motion becomes the body
// velocity (less the fall gravity will add this frame), like the attack
// states do.
void ApplyDodgeRootMotion(GroundFrame& g)
{
    Character* self = g.self;
    components::PhysicsComponent* physics = g.physics;
    ape::Matrix34 rootMotion = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    g.Anim()->LayerRootMotion(g.msg->dt, rootMotion, 0);
    physics->input.flags = (physics->input.flags & ~kPhysInput_ClearOnAnimVel) | kPhysInput_AnimVelocity;
    const ape::Vec3& t = rootMotion.translation;
    if (LengthSq(t) >= 1e-05f) {
        const float dt = g.msg->dt;
        const float fall = 0.5f * std::fabs(physics->ScaledGravity().y) * dt;
        ape::Vec3 velocity = {t.x / dt, t.y / dt - fall, t.z / dt, 0.0f};
        ape::Matrix34RotateVectorInPlace(velocity, self->transform);
        physics->field_A0 = velocity;
        physics->input.field_D8 = 10000.0f;
    }
    self->SetClassBit(kClass_LocoBusy, true);
}

bool StepAimDodge(GroundFrame& g)
{
    Character* self = g.self;
    // NOTE: the console reads the shooting component before checking it.
    if (!g.Has(kClass_AimMode) || !g.shooting || !g.shooting->aiming) {
        self->field_3E8 = g.move->aimDodgeCooldownTime;
        return g.Change(2, kStep_Idle);
    }
    g.shooting->canAttack = false;
    components::AnimComponent* anim = g.Anim();
    if (g.StepClipDue()) {
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, StepClip(self->GetState(2)), 0, false, -1, 0);
    } else if (self->TimeInState(2) >= g.move->groundSkidTimeMax) {
        // NOTE: the dodge is timed by Move.Ground.SkidTimeMax.
        self->field_3E8 = g.move->aimDodgeCooldownTime;
        return g.Change(2, kStep_Idle);
    }
    ApplyDodgeRootMotion(g);
    return false;
}

bool GroundStep(GroundFrame& g)
{
    const int step = g.self->GetState(2);
    if (step == kStep_Idle)
        return StepIdle(g);
    if (step == kStep_Walk)
        return StepWalk(g);
    if (step == kStep_Run)
        return StepRun(g);
    if (step == kStep_Sprint)
        return StepSprint(g);
    if (step == kStep_Skid)
        return StepSkid(g);
    if (step < kStep_AimWalk)
        return StepStrafe(g);
    if (step < kStep_AimDodge)
        return StepAim(g);
    if (step < kStep_AimDodge + 4)
        return StepAimDodge(g);
    return false;
}

// -- end of the frame (0x00199CE0-0x00199E1C) -------------------------------------------

void GroundFinishFrame(GroundFrame& g)
{
    Character* self = g.self;
    GroundStateData* data = g.data;
    // Walking towards a scripted target.
    if (g.Has(kClass_FaceTarget)) {
        if (Entity* towards = self->reference1AC ? self->reference1AC : self->reference1A4)
            g.loco->moveDir = Delta(towards->transform.translation, self->transform.translation);
    }
    Entity* target = data->sneakTarget;
    if ((data->flags & kGround_Takedown) && target && target->listener)
        AIOf(target)->Slot29();
    // The player's camera keeps the sneak target in view.
    if (g.IsPlayer()) {
        if (camera::DefaultCameraMode* top = TopDefaultCamera())
            top->SetSecondaryTarget(target && target != self->reference1A4 ? target : nullptr);
    }
    data->sprintTapTimer += g.msg->dt;
    data->flags &= ~(kGround_KeepClip | kGround_NoBlend | kGround_ReplayIdle);
}

} // namespace

// @func 0x001978F0 Character::HandleState8
bool Character::HandleState8(const StateMessage& msg)
{
    GroundFrame g{};
    g.self = this;
    g.msg = &msg;
    g.physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    g.combat = CombatOf(this);
    g.targeting = static_cast<components::TargetingComponent*>(GetComponent194());
    g.shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));
    g.input = static_cast<const ControlInput*>(field_17C->DataBlockB());
    g.def = static_cast<const CharacterDef*>(def);
    g.move = &g.def->move;
    g.loco = reinterpret_cast<GroundLocoData*>(StateData(0));
    g.data = reinterpret_cast<GroundStateData*>(StateData(1));
    g.wheelchair = static_cast<components::WheelchairComponent*>(GetComponent(kComp_Wheelchair));

    if (msg.type == StateMachine::kMsg_Exit) {
        GroundExit(this, msg, g.data, g.combat, g.wheelchair);
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    if (GroundCombatInput(g))
        return false;

    g.stick = g.input->magnitude;
    if (AbilityUsable(kGA_Turn) && g.stick > g.move->groundJoyMinTurn) {
        g.loco->moveDir = g.input->move;
        g.loco->faceDir = g.input->move;
    }
    if (g.shooting && g.IsPlayer())
        GroundAimInput(g);

    if (GroundJump(g))
        return false;
    if (AbilityUsable(kGA_Sidle) && GetState(1) != kAction1_Sidle && !g.Carrying() &&
        (g.Down(kIn_Attach) || (objects::g_characterAutoSidle.Get() && g.IsPlayer())) && TrySidle(g))
        return false;
    if ((AbilityUsable(kGA_CrawlA) || AbilityUsable(kGA_Crawl)) && TryCrawl(g))
        return false;
    if (GroundCarryActions(g))
        return false;
    if (g.targeting && (AbilityUsable(kGA_Interact) || AbilityUsable(kGA_InteractAlt)) && !g.Carrying() &&
        TryInteract(g))
        return false;
    if (AbilityUsable(kGA_Carry) && !g.CombatBusy() && !g.Carrying() && TryPickUp(g))
        return false;
    if (GroundPowerMoves(g))
        return false;
    if (TryBinocucom(g))
        return false;
    UpdateSneakTarget(g);
    if (GroundSneakActions(g))
        return false;

    RecordGroundMaterial(g);
    if (CheckSkidOrStop(g))
        return false;
    CountSprintTaps(g);
    if (GroundStep(g))
        return false;
    GroundFinishFrame(g);
    return true;
}

namespace {

// Layer 0 data of the air state (FallStateData and AirMoveData are views
// of the same block).
struct AirStateData {
    ape::Vec3 stickDir;                          // +0x00 stick direction in world space
    ape::Vec3 lastPos;                           // +0x10 position last frame (stuck check)
    float stickMagnitude;                        // +0x20
    float lean;                                  // +0x24 signed angle between the stick and the facing
    float speedMaxXZ;                            // +0x28 air control limits of this frame
    float accMaxXZ;                              // +0x2C
    uint32_t moveFlags;                          // +0x30
    float grabQueueTime;                         // +0x34 time since the queued grab press
    float regrabTime;                            // +0x38 time in state before a regrab is tried
    ape::world::ApeSplineInstance* regrabFrom;   // +0x3C spline just let go of (ProjectAttachSpline)
    ape::world::ApeSplineInstance* queuedSpline; // +0x40 spline to grab without projecting
    float queuedT;                               // +0x44
    float stuckTime;                             // +0x48
    float stuckTimeMax;                          // +0x4C
    float noAirControlTime;                      // +0x50 no air control until layer 1 has run this long (0: for good)
    uint32_t moveFlags2;                         // +0x54
};

// AirStateData::moveFlags bits (besides the kMove_* of the air handlers).
// NOTE: names from use.
constexpr uint32_t kAir_NoJumpWithControl = 0x00000100u;   // NoJump goes with NoAirControl
constexpr uint32_t kAir_Slam = 0x00000200u;                // lands hard (ability 0x44)
constexpr uint32_t kAir_OrientToVelocity = 0x00000800u;
constexpr uint32_t kAir_GrabPressed = 0x00002000u;         // the grab action went down (wall climb)
constexpr uint32_t kAir_Regrab = 0x00100000u;              // try the attach again after regrabTime
constexpr uint32_t kAir_GrabQueued = 0x00200000u;          // grab pressed less than Attach.QueueTimeMax ago
constexpr uint32_t kAir_NoAttack = 0x03000000u;
constexpr uint32_t kAir_FrameBit = 0x01000000u;            // cleared every frame
constexpr uint32_t kAir_NoGrabA = 0x04000000u;             // the two no-grab bits
constexpr uint32_t kAir_NoGrab = 0x0C000000u;
constexpr uint32_t kAir_NoEdgeGrabA = 0x10000000u;
constexpr uint32_t kAir_NoEdgeGrab = 0x30000000u;
// AirStateData::moveFlags2 bits handed to the landing.
constexpr uint32_t kAir2_NoEdgeGrab = 0x08000000u;

constexpr int kAirStepHandlerBase = 25;   // kStateHandlers index of air step 0
constexpr int kAirStep_Jump = 1;
constexpr int kAirStep_Approach = 2;
constexpr int kAirStep_Attack = 3;
constexpr int kAirStep_Throw = 4;
constexpr int kAirStep_Glide = 5;
constexpr int kAirStep_Hover = 6;
constexpr int kState0_Ground = 0;
constexpr int kState0_Attach = 3;
constexpr int kState0_WallClimb = 7;
constexpr int kLandStep = 2;              // layer 1 step of the ground state that lands
constexpr int kAttachKind_EdgeGrab = 11;

constexpr int kAbility_AirWallClimb = 0x3E;
constexpr int kAbility_AirAttack = 0x0F;
constexpr int kAbility_CarryNoThrow = 0x30;
constexpr int kAbility_CarryThrowB = 0x6A;
constexpr int kAbility_EdgeGrab = 0x26;
constexpr int kAbility_Slam = 0x44;
constexpr int kAbility_AutoAttach = 0x45;
constexpr uint32_t kAction_Grab = 1;
constexpr uint32_t kAction_Slam = 0x1B;
constexpr uint32_t kCombatAction_A = 4;
constexpr uint32_t kCombatAction_B = 5;

constexpr uint64_t kClass_AirSuperSpire = 0x200;
constexpr uint64_t kClass_AirBit10 = 0x400;
constexpr uint64_t kClass_AirBit11 = 0x800;
constexpr uint64_t kClass_AirStrafe = 0x2;
constexpr uint64_t kClass_AirCarrying = 0x8000;
constexpr uint64_t kClass_AirPushForward = 0x00100000;   // full stick along the facing
constexpr uint64_t kClass_AirFreeTurn = 0x00200000;      // no speed cut when turned away
constexpr uint64_t kClass_AirPlayer = 0x1;

constexpr uint32_t kPhysInput_NoAirControl = 0x04000000u;   // PhysicsComponent::input.flags
constexpr uint32_t kPhysInput_Player = 0x01000000u;

// Spline kinds whose approach starts at the spline's beginning (t = 0).
bool ApproachFromStart(int kind)
{
    return kind == 3 || kind == 8 || kind == 11 || kind == 14 || kind == 15;
}

// @func 0x0074BD18 SafeASin
float SafeASin(float sine)
{
    return crt::ASinF(std::clamp(sine, -1.0f, 1.0f));
}

} // namespace

// -- state 12: the stealth takedown (0x0013D618) ---------------------------------------
//
// Ground action 4. The character moves behind the sneak target (handed over
// in TakedownStartData::target) and knocks it out. Layer 2 steps: 0 line up
// (both are slid and turned into place over Takedown.InterpTime while the
// target looks the same way as the character), 1 the knock-out clip (the
// standard takedown), 2 finish, 5 the character's own "<name>_Stealth_Takedown"
// script (the takedown ability), 6 the script is over.

namespace {

// Layer 1 data of the takedown (extends TakedownStartData).
struct TakedownData {
    ape::Quat startRot;                    // +0x00 the character at the start
    ape::Vec3 startPos;                    // +0x10
    ape::Quat targetStartRot;              // +0x20 the target at the start
    ape::Vec3 targetStartPos;              // +0x30
    ape::Quat endRot;                      // +0x40 facing the target, upright
    ape::Vec3 endPos;                      // +0x50 the character stays where it is
    Entity* target;                        // +0x60
    ape::ApeAnimScriptInstance* script;    // +0x64 step 5
    ape::ApeAnimScriptIntVar* inputVar;    // +0x68 the script's "Input" variable
    uint32_t flags;                        // +0x6C bit 31: the second takedown variant
};
static_assert(offsetof(TakedownData, target) == 0x60, "layout");

enum TakedownStep : int {
    kTakedown_LineUp = 0, kTakedown_KnockOut = 1, kTakedown_Finish = 2,
    kTakedown_Script = 5, kTakedown_ScriptDone = 6,
};
constexpr uint32_t kTakedown_Variant = 0x80000000u;
constexpr uint32_t kType_TakedownTarget = 4;               // Entity::typeBits bit 4
constexpr uint64_t kClass_TakingDown = 0x20000;            // bit 17 while a takedown runs
constexpr uint32_t kTakedownLineUpClip = 0xDE167194u;
constexpr uint32_t kTakedownClips[2] = {0x88B19311u, 0xB37EC901u};   // by variant (0x00ACACC4)
constexpr uint32_t kTakedownScriptState_RootMotion = 0x7B9C8093u;    // the script state driven by the clip's root motion
constexpr uint32_t kScriptVar_Target = 0x03F0D768u;
constexpr uint32_t kScriptVar_Input = 0x04295FAAu;          // "Input"
constexpr uint32_t kAction_TakedownInput = 4;               // kAction_Attack0
constexpr uint32_t kPhysInput_ClearAnimVel = 0x08000000u;
constexpr uint32_t kPhysInput_UseAnimVel = 0x04000000u;

// Where the target ends up: Move.Ground.TakedownOffset in the character's
// final frame.
ape::Vec3 TakedownTargetPos(const Character* self, const ape::Matrix34& end)
{
    ape::Vec3 pos;
    ape::Matrix34TransformPoint(pos, static_cast<const CharacterDef*>(self->def)->move.groundTakedownOffset, end);
    return pos;
}

ape::Vec3 LerpVec(const ape::Vec3& a, const ape::Vec3& b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 0.0f};
}

// Slides and turns both into place, eased over Takedown.InterpTime.
void TakedownLineUp(Character* self, TakedownData* data, Entity* target)
{
    ape::Matrix34 end;
    ape::Matrix34FromQuat(end, data->endRot, data->endPos);
    const ape::Vec3 targetEnd = TakedownTargetPos(self, end);

    const float t = std::min(self->TimeInState(2) / objects::g_characterMoveGroundTakedownInterpTime.Get(), 1.0f);
    const float s = (1.0f + ape::FastCos(kPi - t * kPi)) * 0.5f;
    ape::Quat selfRot, targetRot;
    ape::QuatSlerp(selfRot, data->startRot, data->endRot, s);
    ape::QuatSlerp(targetRot, data->targetStartRot, data->endRot, s);

    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, selfRot, LerpVec(data->startPos, data->endPos, s));
    self->SetTransform(m);
    ape::Matrix34FromQuat(m, targetRot, LerpVec(data->targetStartPos, targetEnd, s));
    target->SetTransform(m);
}

// First frame: the target is taken out of its AI, both poses are recorded
// and the end frame faces the target.
void TakedownBegin(Character* self, TakedownData* data, Entity* target)
{
    CombatOf(self)->ResetState();
    self->classBits |= kClass_TakingDown;
    ++target->interactionCount;
    levels::ai::SignalAIControllerOff(target);

    ape::QuatFromMatrix34(data->startRot, self->transform);
    data->startPos = self->transform.translation;
    ape::QuatFromMatrix34(data->targetStartRot, target->transform);
    data->targetStartPos = target->transform.translation;

    ape::Matrix34 face;
    face.xAxis = {1.0f, 0.0f, 0.0f, 0.0f};
    face.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
    face.zAxis = {data->targetStartPos.x - data->startPos.x, data->targetStartPos.y - data->startPos.y,
                  data->targetStartPos.z - data->startPos.z, 0.0f};
    face.translation = data->startPos;
    ape::Vec3Cross(face.xAxis, face.yAxis, face.zAxis);
    ape::Vec3Cross(face.zAxis, face.xAxis, face.yAxis);
    ape::Matrix34NormalizeAxes(face);
    ape::QuatFromMatrix34(data->endRot, face);
    data->endPos = face.translation;

    auto* loco = reinterpret_cast<GroundLocoData*>(self->StateData(0));
    loco->moveDir = face.zAxis;
    loco->faceDir = face.zAxis;
}

// Step 5 first frame: the character's takedown script gets the target and
// the "Input" variable the attack button is fed into.
void TakedownStartScript(Character* self, TakedownData* data, Entity* target)
{
    data->script = self->StartScriptByName(ape::TempFormat("%s_Stealth_Takedown", static_cast<const CharacterDef*>(self->def)->animPrefix), 0, false);
    ape::ApeAnimScriptInstance* script = data->script;
    if (!script)
        return;
    if (ape::ApeAnimScriptVar* var = script->FindVar(kScriptVar_Target)) {
        if (var->GetType() == ape::AnimScriptVarType::Object) {
            auto* objectVar = static_cast<ape::ApeAnimScriptObjectVar*>(var);
            objectVar->SetSceneObject(target->object);
            // NOTE: the console also stores the target's animation controller (+0x24).
            objectVar->SetField24(0);
        }
    }
    ape::ApeAnimScriptVar* input = script->FindVar(kScriptVar_Input);
    if (input && input->GetType() == ape::AnimScriptVarType::Int)
        data->inputVar = static_cast<ape::ApeAnimScriptIntVar*>(input);
    script->SetRemoveWhenFinished(false);
    ape::ApeAnimScriptInstance::Register(script);
}

// While the script plays its root motion state the clip moves the body:
// the root motion of this frame becomes the physics' animation velocity
// (with a ballistic correction for gravity) and the facing.
void TakedownRootMotion(Character* self, float dt)
{
    auto* physics = static_cast<components::PhysicsComponent*>(self->GetComponent00());
    physics->input.flags = (physics->input.flags & ~kPhysInput_ClearAnimVel) | kPhysInput_UseAnimVel;

    ape::Matrix34 motion = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                            {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
    AnimOf(self)->LayerRootMotion(dt, motion, 0);
    const ape::Vec3& step = motion.translation;
    if (step.x * step.x + step.y * step.y + step.z * step.z >= 1e-5f) {
        const float gravity = std::fabs(physics->gravity.y * components::g_physicsGravityScalar.Get() *
                                        physics->gravityFactor);
        ape::Vec3 velocity = {step.x / dt, step.y / dt - 0.5f * gravity * dt, step.z / dt, 0.0f};
        ape::Matrix34RotateVectorInPlace(velocity, self->transform);
        // NOTE: +0x60 / +0x98 of the physics component: the animation
        // velocity and its limit.
        physics->field_60.xAxis = {velocity.x, velocity.y, velocity.z, physics->field_60.xAxis.pad};
        physics->field_60.translation.y = 10000.0f;
    }
    ape::Matrix34 facing = self->transform;
    ape::Matrix34PreMultiply(facing, motion);
    auto* loco = reinterpret_cast<GroundLocoData*>(self->StateData(0));
    loco->moveFlags2 |= kMove2_Face11;
    loco->moveDir = facing.zAxis;
}

// Step 2: the character turns round and is back on foot.
void TakedownFinish(Character* self, Entity* target)
{
    self->CountStealthTakedown();
    self->SetState(1, kAction1_Ground);
    if (target)
        self->DetachChild(target);
    ape::Matrix34 m = self->transform;
    m.zAxis = {-m.zAxis.x, -m.zAxis.y, -m.zAxis.z, m.zAxis.pad};
    m.xAxis = {-m.xAxis.x, -m.xAxis.y, -m.xAxis.z, m.xAxis.pad};
    self->SetTransform(m);
    if (ape::world::ApeObj* object = self->object) {
        object->SetLocalTransform(m);
        object->MarkDirty();
        object->UpdateWorld(false, false);
    }
    auto* loco = reinterpret_cast<GroundLocoData*>(self->StateData(0));
    loco->moveDir = m.zAxis;
    loco->faceDir = m.zAxis;
    loco->moveFlags2 |= kMove2_Face11;
    auto* ground = reinterpret_cast<GroundStateData*>(self->StateData(1));
    ground->flags |= kGround_NoBlend;
}

// Step 1 first frame: both in their final place, the knock-out clip, the
// target's body switched off (when its AI asks for it) and the item
// component told which variant hit it.
void TakedownKnockOut(Character* self, TakedownData* data, Entity* target)
{
    ape::Matrix34 end;
    ape::Matrix34FromQuat(end, data->endRot, data->endPos);
    ape::Matrix34 targetEnd = end;
    targetEnd.translation = TakedownTargetPos(self, end);
    self->SetTransform(end);
    target->SetTransform(targetEnd);

    const bool variant = (data->flags & kTakedown_Variant) != 0;
    AnimOf(self)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kTakedownClips[variant ? 1 : 0], 0, false, 0);
    if (target->listener && AIOf(target)->IsHeavy()) {
        levels::ai::SignalAIControllerOn(target);
        static_cast<components::PhysicsComponent*>(target->GetComponent00())->SetBodyEnabled(false);
    }
    if (EntityComponent* items = EntityComponent12(target)) {
        auto* view = reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(items) + 0x34);
        // NOTE: bit 30 of the item component's word +0x34: hit by the second variant.
        *view = (*view & ~0x40000000u) | (variant ? 0x40000000u : 0u);
    }
}

} // namespace

// @func 0x0013D618 Character::HandleState12
bool Character::HandleState12(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* data = reinterpret_cast<TakedownData*>(StateData(1));
    Entity* target = data->target && data->target->HasTypeBit(kType_TakedownTarget) ? data->target : nullptr;

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer <= 1) {
            if (target) {
                target->Release(false);
                data->target = nullptr;
            }
            classBits &= ~kClass_TakingDown;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    auto waitForAi = [&]() {
        // The target's AI holds the line-up until it is ready.
        if (target && target->listener && AIOf(target)->Slot28()) {
            SetState(2, kTakedown_KnockOut);
            return false;
        }
        if (target)
            TakedownLineUp(this, data, target);
        classBits |= kClass_LocoBusy;
        return true;
    };

    switch (GetState(2)) {
    case kTakedown_LineUp:
        if (FramesInState(2) != 0 || !target)
            return waitForAi();
        TakedownBegin(this, data, target);
        if (AbilityUsable(kGA_Takedown) && !(data->flags & kTakedown_Variant)) {
            SetState(2, kTakedown_Script);
            return false;
        }
        PlayStateClip(this, kTakedownLineUpClip, false);
        return waitForAi();

    case kTakedown_KnockOut:
        if (FramesInState(2) == 0 && target)
            TakedownKnockOut(this, data, target);
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(2, kTakedown_Finish);
            return false;
        }
        break;

    case kTakedown_Finish:
        TakedownFinish(this, target);
        return false;

    case kTakedown_Script: {
        if (FramesInState(2) == 0 && target)
            TakedownStartScript(this, data, target);
        if (data->inputVar && field_17C) {
            const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
            if (input->WentDown(kAction_TakedownInput))
                data->inputVar->SetInt(1);
        }
        ape::ApeAnimScriptInstance* script = data->script;
        if (!script || (FramesInState(2) != 0 && script->IsFinished(false))) {
            SetState(2, kTakedown_ScriptDone);
            return false;
        }
        if (script->StateNameHash() == kTakedownScriptState_RootMotion)
            TakedownRootMotion(this, msg.dt);
        else if (TimeInState(2) - msg.dt <= objects::g_characterMoveGroundTakedownInterpTime.Get() && target)
            TakedownLineUp(this, data, target);
        break;
    }

    case kTakedown_ScriptDone:
        CountStealthTakedown();
        if (data->script)
            data->script->SetRemoveWhenFinished(true);
        SetState(1, kAction1_Ground);
        return false;

    default:
        break;
    }
    classBits |= kClass_LocoBusy;
    return true;
}

// -- state 13: item use / pickpocket (ground action 5, 0x0013E6F8) ------------------

namespace {

// Layer 1 data of the item use state (the ground state stores the target
// first, see UseTargetData).
struct ItemUseData {
    Entity* target;                        // +0x00 counted: the robbed character
    camera::DefaultCameraMode* camera;     // +0x04 camera told to keep the target in view
    uint32_t flags;                        // +0x08 ItemUseFlags
};
enum ItemUseFlags : uint32_t {
    kItemUse_ClipPlaying = 0x80000000u,    // the item clip started
    kItemUse_OnTheMove = 0x40000000u,      // ability 47: rob while walking (clip on the upper layer)
    kItemUse_GaitMask = 0x38000000u,       // bits 27-29: locomotion clip playing (ItemUseGait)
    kItemUse_GaitShift = 27,
    kItemUse_Taken = 0x04000000u,          // UseItem handed something over
};
enum ItemUseStep : int {
    kItemUse_Reach = 0,     // line up (and wait for the wheelchair arm)
    kItemUse_Grab = 1,      // the grab clip / arm reaches for the item
    kItemUse_Take = 2,      // take the item, pull back
    kItemUse_Done = 3,      // hold still until the layer state ends
};
// Locomotion while robbing: 0 stand, 1 wheelchair roll, 2-5 strafe forward,
// right, back, left.
constexpr uint32_t kItemUseGaitClips[6] = {0x002237D4u, 0x002889C9u, 0x992F3916u,
                                           0x992F391Cu, 0x992F3912u, 0x992F3922u};
constexpr uint32_t kItemUseUpperLayer = 0xB36A8124u;   // anim layer of the grab clip on the move
constexpr int kGA_PickpocketOnTheMove = 47;            // NOTE: named from its use here
constexpr int kWheelchairPickArm = 1;
constexpr uint64_t kClass_ItemUseMoving = 0x02;       // NOTE: set while the robber walks on its own
constexpr uint32_t kBone_CaneTip = 0x03D69F9Cu;       // cane bone stretched towards the item
constexpr uint32_t kBone_Hand = 0x7E956482u;          // NOTE: the hand the cane is held in
constexpr uint32_t kCane_Wrench = 0xCBEBC6C2u;
constexpr uint32_t kCane_Amp = 0x635FB09Fu;

// Which way the world-space move input points in the character's frame, as
// strafe quadrant 0 forward, 1 right, 2 back, 3 left.
int MoveQuadrant(const Character* self, const ape::Vec3& move)
{
    const ape::Matrix34& m = self->transform;
    const float x = move.x * m.xAxis.x + move.y * m.xAxis.y + move.z * m.xAxis.z;
    const float z = move.x * m.zAxis.x + move.y * m.zAxis.y + move.z * m.zAxis.z;
    constexpr float kPi = 3.14159265f;
    const float angle = std::atan2(x, z);
    return int((angle + 2.0f * kPi + 0.25f * kPi) / (0.5f * kPi)) & 3;
}

// Stretches the cane towards the item: the cane bone is pushed along its
// own length axis by the hand-to-item distance less the cane's length
// (Sneak.PickPocket.WeapLen<Crook|Wrench|Amp> = length, min, max push).
void StretchCane(Character* self, const ape::Vec3& item)
{
    ape::world::ApeSkeleton* skeleton = self->object ? self->object->GetSkeleton() : nullptr;
    if (!skeleton)
        return;
    const int bone = skeleton->FindBone(kBone_CaneTip);
    if (bone < 0 || !self->children)
        return;
    Entity* cane = nullptr;
    for (const EntityChildLink& link : *self->children) {
        if (link.partName == kBone_CaneTip) {
            cane = link.child;
            break;
        }
    }
    if (!cane)
        return;
    const ape::Matrix34 hand = self->BoneTransformByName(kBone_Hand, true, true);
    const float reach = Vec3Length(Delta(item, hand.translation));
    const uint32_t kind = cane->def ? cane->def->nameHash : 0;
    const ape::TuningVec3& len = kind == kCane_Wrench ? objects::g_characterSneakPickPocketWeapLenWrench
                               : kind == kCane_Amp    ? objects::g_characterSneakPickPocketWeapLenAmp
                                                      : objects::g_characterSneakPickPocketWeapLenCrook;
    const float push = std::clamp(reach - len.Get()[0], len.Get()[1], len.Get()[2]);
    const ape::Vec3& axis = skeleton->bones[bone].local->yAxis;

    anim::AnimBoneOverride entry;
    entry.bone = bone;
    entry.mode = 0;   // translation
    entry.flags = 0;  // added to the animated bone
    entry.translation = {axis.x * push, axis.y * push, axis.z * push, 0.0f};
    static_cast<anim::AnimController*>(self->animController)->AddBoneOverride(entry);
}

} // namespace

// @func 0x0013E6F8 Character::HandleState13
// Ground action 5, using the item of another character: the pickpocket.
// Step 0 lines up (the player's camera keeps the target in view; Murray's
// wheelchair arm takes over the job and the step waits for it). Step 1
// plays the target's item clip (on the upper layer when ability 47 lets the
// robber keep walking) until it ends or Sneak.PickPocket.SpawnTime.x; the
// wheelchair arm reaches for the item (no further than SpawnDist from the
// body), otherwise the "<prefix>_Crook" pose record aims at it and the cane
// is stretched. Step 2 takes the item when it is within SpawnDist and pulls
// back (until the clip ends, or SpawnTime.y for the arm), then step 3
// (something taken) or back to standing. Throughout the robber faces the
// target, or walks/strafes by the stick when robbing on the move.
bool Character::HandleState13(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const auto* charDef = static_cast<const CharacterDef*>(def);
    const MoveSettingsBlock& move = charDef->move;
    auto* loco = reinterpret_cast<GroundLocoData*>(StateData(0));
    auto* data = reinterpret_cast<ItemUseData*>(StateData(1));
    auto* wheelchair = static_cast<components::WheelchairComponent*>(GetComponent(kComp_Wheelchair));
    auto* controller = static_cast<anim::AnimController*>(animController);
    auto crookRecord = [&]() { return ape::HashNameNoCase(ape::TempFormat("%s_Crook", charDef->animPrefix)); };

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1)
            return true;
        if (data->camera)
            data->camera->SetSecondaryTarget(nullptr);
        if (data->target)
            data->target->Release(false);
        data->target = nullptr;
        if (wheelchair) {
            wheelchair->SetArmValue(kWheelchairPickArm, 0.0f, false);
            wheelchair->RemoveArmUser(kWheelchairPickArm);
        } else if (controller) {
            controller->SetRecordWeight(crookRecord(), 0.0f, false);
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    Entity* target = data->target;
    auto* items = static_cast<components::InventoryComponent*>(EntityComponent12(target));
    components::AnimComponent* anim = AnimOf(this);
    const uint32_t clipLayer = (data->flags & kItemUse_OnTheMove) ? kItemUseUpperLayer : 0;
    float stick = input->magnitude;
    classBits |= kClass_Sneaking;
    UpdateSkin(false);

    switch (GetState(2)) {
    case kItemUse_Reach:
        if (FramesInState(2) == 0) {
            ++target->interactionCount;
            if (classBits & 1) {
                data->camera = TopDefaultCamera();
                if (data->camera)
                    data->camera->SetSecondaryTarget(target);
            }
            if (wheelchair)
                wheelchair->AddArmUser(kWheelchairPickArm);
            const bool onTheMove = AbilityUsable(kGA_PickpocketOnTheMove);
            data->flags = onTheMove ? (data->flags | kItemUse_OnTheMove) : (data->flags & ~kItemUse_OnTheMove);
            if (onTheMove || wheelchair)
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kItemUseGaitClips[0], 0, true, 0);
        }
        if (!wheelchair || wheelchair->IsArmInState2(kWheelchairPickArm)) {
            SetState(2, kItemUse_Grab);
            return false;
        }
        break;

    case kItemUse_Grab: {
        if (FramesInState(2) == 0) {
            if (!wheelchair) {
                const bool playing = anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, items->SelectedItemHash30(),
                                                    clipLayer, false, 0);
                data->flags = playing ? (data->flags | kItemUse_ClipPlaying) : (data->flags & ~kItemUse_ClipPlaying);
            }
            PlayEntitySound(sounds[2], &transform.translation, nullptr);
        }
        const float spawnTime = objects::g_characterSneakPickPocketSpawnTime.At(0);
        const bool grabbed = (data->flags & kItemUse_ClipPlaying)
                                 ? anim->LayerTime(true, 0) >= spawnTime || anim->IsDone(clipLayer, false)
                                 : TimeInState(2) >= spawnTime;
        if (grabbed) {
            SetState(2, kItemUse_Take);
            return false;
        }
        const ape::Vec3 item = items->FirstEntryAttachFrame().translation;
        if (wheelchair) {
            // The arm reaches no further than SpawnDist from the body.
            const ape::Vec3 center = static_cast<components::PhysicsComponent*>(GetComponent00())->BodyCenter();
            ape::Vec3 aim = item;
            const ape::Vec3 d = Delta(item, center);
            const float dist = Vec3Length(d);
            const float reach = objects::g_characterSneakPickPocketSpawnDist.Get();
            if (dist > reach) {
                const float s = reach / dist;
                aim = {center.x + d.x * s, center.y + d.y * s, center.z + d.z * s, 0.0f};
            }
            wheelchair->SetArmTarget(kWheelchairPickArm, aim, nullptr, -1);
            wheelchair->SetArmValue(kWheelchairPickArm, 1.0f, false);
        } else if (controller) {
            const uint32_t crook = crookRecord();
            controller->SetRecordPoint(crook, item, transform);
            controller->SetRecordWeight(crook, 1.0f, false);
            StretchCane(this, item);
        }
        break;
    }

    case kItemUse_Take: {
        if (FramesInState(2) == 0) {
            if (auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(target)))
                interaction->Offer(this);
            const ape::Vec3 item = items->FirstEntryAttachFrame().translation;
            const ape::Vec3 center = static_cast<components::PhysicsComponent*>(GetComponent00())->BodyCenter();
            const float reach = objects::g_characterSneakPickPocketSpawnDist.Get();
            if (LengthSq(Delta(item, center)) <= reach * reach && items->HasItemsLeft()) {
                const bool taken = items->UseItem(this, false);
                data->flags = taken ? (data->flags | kItemUse_Taken) : (data->flags & ~kItemUse_Taken);
            }
            if (wheelchair)
                wheelchair->SetArmValue(kWheelchairPickArm, 0.0f, false);
            else if (controller)
                controller->SetRecordWeight(crookRecord(), 0.0f, false);
        }
        bool done;
        if (wheelchair)
            done = TimeInState(2) >= objects::g_characterSneakPickPocketSpawnTime.At(1);
        else
            done = !(data->flags & kItemUse_ClipPlaying) || anim->IsDone(clipLayer, false);
        if (done) {
            if (data->flags & kItemUse_Taken)
                SetState(2, kItemUse_Done);
            else
                SetState(1, kAction1_Ground);
            return false;
        }
        break;
    }

    case kItemUse_Done:
        stick = 0.0f;
        break;

    default:
        break;
    }

    // Movement: face the target, or walk by the stick when robbing on the move.
    if (!(data->flags & kItemUse_OnTheMove)) {
        loco->moveDir = loco->faceDir = Delta(target->transform.translation, transform.translation);
        SetAbilityBits3(kGA_Pickpocket, 2);
        return true;
    }
    if (!wheelchair)
        loco->moveDir = Delta(target->transform.translation, transform.translation);
    if (stick > move.groundJoyMinTurn) {
        if (wheelchair)
            loco->moveDir = input->move;
        loco->faceDir = input->move;
    }
    int gait = 0;
    if (stick >= move.groundJoyMinWalk)
        gait = wheelchair ? 1 : 2 + MoveQuadrant(this, input->move);
    if (uint32_t(gait) != (data->flags & kItemUse_GaitMask) >> kItemUse_GaitShift) {
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kItemUseGaitClips[gait], 0, true, 0);
        data->flags = (data->flags & ~kItemUse_GaitMask) | (uint32_t(gait) << kItemUse_GaitShift);
    }
    if (gait != 0) {
        const float s = std::min(stick, move.groundJoyMinRun);
        loco->speedMax = s * s * move.groundSpeedmaxDefault;
        anim->SetLayerSpeed(loco->speedMax / move.groundWalkAnimSpeed, 0);
        const float t = anim->LayerTime(true, 0);
        loco->animPhase = t - std::trunc(t);
    }
    if (!wheelchair)
        classBits |= kClass_ItemUseMoving;
    SetAbilityBits3(kGA_Pickpocket, 2);
    return true;
}

// -- state 0: the ground (0x00131798) --------------------------------------------------
//
// The parent of the ground steps (kStateHandlers entries 8 and up, picked by
// layer 1). Besides passing every message on to the step it owns the body's
// orientation and velocity while standing: the step only says where to go
// (GroundLocoData::moveDir / speedMax), this state turns the facing towards
// it at a speed-dependent rate, keeps the up axis upright (or on the ground
// normal), leans into turns and accelerates the speed.

namespace {

constexpr int kGroundStepHandlerBase = 8;     // kStateHandlers index of ground step 0
constexpr int kState0_Air = 1;
// Layer 1 ground steps that keep standing when the physics starts falling.
constexpr int kGroundStep_Jump = 1;           // NOTE: names from the air state's step numbers
constexpr int kGroundStep_Land = 4;
constexpr int kGroundStep_Hop = 6;
// Layer 2 sub-steps of ground step 0 (see HandleState8).
constexpr int kFootStep_Walk = 2;
constexpr int kFootStep_Run = 3;
constexpr int kFootStep_Skid = 4;
constexpr uint32_t kFootIkName = 0x001F3381u;
constexpr uint32_t kAttackLayerClip = 0xB36A8124u;   // the attack layer stopped on exit

// GroundLocoData::moveFlags2 bits owned by this state. NOTE: names from use.
constexpr uint32_t kLoco_NoOrient = 0x80000000u;      // the step drives the body itself this frame
constexpr uint32_t kLoco_StepBit30 = 0x40000000u;     // cleared before every step
constexpr uint32_t kLoco_FaceMoveDir = 0x20000000u;   // face the movement direction at once, no lean
constexpr uint32_t kLoco_FrameBits = 0x18000000u;     // cleared after every update

constexpr uint64_t kClass_AimFacing = 0x00080000u;    // face the shooting component's aim
constexpr uint64_t kClass_AlignToSurface = 0x01000000u;
constexpr uint64_t kClass_MoveAlongFaceDir = kClass_AimFacing | kClass_AirStrafe;

constexpr uint32_t kPhys_SlideOnSlope = 0x04000000u;  // PhysicsComponent::flags: gravity pulls along the ground

const ape::Vec3 kUpAxis = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60

// Wraps an angle difference into (-pi, pi).
float WrapAngle(float angle)
{
    if (std::fabs(angle) >= kPi)
        angle += angle >= 0.0f ? -kTwoPi : kTwoPi;
    return angle;
}

// Rebuilds the x and z axes of `frame` around `up`, keeping the heading of
// its z axis.
void OrthonormaliseAroundUp(ape::Matrix34& frame, const ape::Vec3& up)
{
    frame.yAxis = up;
    ape::Vec3 x;
    ape::Vec3Cross(x, up, frame.zAxis);
    ape::Vec3Normalize(x);
    frame.xAxis = x;
    ape::Vec3Cross(frame.zAxis, x, up);
}

// Turn rate limit (degrees per second): the default rate when slow, blended
// towards the run rate up to the default top speed and towards the sprint
// rate up to the sprint speed.
float GroundTurnRate(const MoveSettingsBlock& move, float speed)
{
    float rate = move.groundTurnMaxDefault;
    if (speed >= 1e-5f) {
        if (speed <= move.groundSpeedmaxDefault) {
            const float t = speed / move.groundSpeedmaxDefault;
            rate = move.groundTurnMaxDefault * (1.0f - t) + move.groundTurnMaxRun * t;
        } else {
            const float t = (speed - move.groundSpeedmaxDefault) /
                            (move.groundSpeedmaxSprint - move.groundSpeedmaxDefault);
            rate = move.groundTurnMaxRun * (1.0f - t) + move.groundTurnMaxSprint * t;
        }
    }
    // The rates fall with speed: sprint <= rate <= default.
    return std::max(move.groundTurnMaxSprint, std::min(rate, move.groundTurnMaxDefault));
}

} // namespace

// Turns the body: the facing approaches the wanted direction at the turn
// rate, the up axis follows the ground (aligning characters) and the body
// leans into the turn. The result goes to the physics' target orientation;
// returns the new facing.
ape::Vec3 Character::GroundOrient(float dt)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* loco = reinterpret_cast<GroundLocoData*>(StateData(0));
    const MoveSettingsBlock& move = static_cast<const CharacterDef*>(def)->move;
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));

    ape::QuatFromMatrix34(physics->field_50, transform);

    // Upright frame with the current heading.
    ape::Matrix34 frame = transform;
    OrthonormaliseAroundUp(frame, kUpAxis);

    const bool align = move.groundAlignToSurface || (classBits & kClass_AlignToSurface);
    float turnAngle = 0.0f;
    if (loco->moveFlags2 & kLoco_FaceMoveDir) {
        frame.zAxis = loco->moveDir;
        loco->lean = 0.0f;
    } else {
        const ape::Vec3& want = (classBits & kClass_AimFacing) && shooting ? shooting->aimDirection : loco->moveDir;
        const float wantYaw = crt::ATan2F(want.x, want.z);
        float yaw = crt::ATan2F(frame.zAxis.x, frame.zAxis.z);
        if (std::fabs(wantYaw - yaw) >= kPi)
            yaw += wantYaw - yaw >= 0.0f ? kTwoPi : -kTwoPi;

        float rate = move.groundTurnMaxDefault;
        const int footStep = GetState(2);
        if (GetState(1) == 0 && footStep >= kFootStep_Walk && footStep <= kFootStep_Run)
            rate = GroundTurnRate(move, ape::Vec3Length(GetVelocity()));

        ApproachProfile profile;
        profile.maxSpeed = rate * kDegToRad;
        profile.arrivalSpeed = 0.0f;
        profile.rampTime = move.groundTurnAccelTime;
        const float newYaw = ApproachWithProfile(yaw, wantYaw, dt, profile, nullptr);
        turnAngle = WrapAngle(newYaw - wantYaw);

        if (align) {
            ape::Matrix34 turn;
            ape::Matrix34RotationY(newYaw - yaw, turn);
            frame = transform;
            ape::Matrix34PreMultiply(frame, turn);
        } else {
            ape::Matrix34 heading;
            ape::Matrix34RotationY(newYaw, heading);
            frame.zAxis = heading.zAxis;
        }
    }

    // The up axis eases towards the ground normal under the capsule.
    if (align) {
        const ape::Vec3 size = physics->CollisionSize();
        ape::Vec3 normal;
        if (!physics->ProbeGroundNormal(normal, size.x))
            normal = kUpAxis;
        ape::Vec3 up;
        ApproachExp3(up, objects::g_characterMoveGroundNormalInterp.Get(), dt, loco->up, normal);
        loco->up = up;
    }
    OrthonormaliseAroundUp(frame, loco->up);
    loco->turnAngle = turnAngle;

    // Lean into the turn, harder the faster the character goes.
    if (objects::g_characterMoveGroundLeanEnable.Get() && !(loco->moveFlags2 & kLoco_FaceMoveDir)) {
        const float limit = move.groundLeanAngleMax * kDegToRad;
        const float target = std::clamp(loco->turnAngle * ape::Vec3Length(GetVelocity()) * move.groundLeanFactor,
                                        -limit, limit);
        loco->lean = ApproachExp(loco->lean, target, objects::g_characterMoveGroundLeanInterp.Get(), dt);
        ape::Matrix34 roll;
        ape::Matrix34RotationZ(loco->lean, roll);
        ape::Matrix34PreMultiply(frame, roll);
    }
    ape::QuatFromMatrix34(physics->field_50, frame);
    return frame.zAxis;
}

// Moves the body: the speed rises towards the step's speedMax by at most
// Move.Ground.AccelMax per second (it drops at once) along the movement
// direction laid onto the ground. Slopes that make the character slide
// push it along the ground instead.
void Character::GroundDrive(float dt, const ape::Vec3& facing)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* loco = reinterpret_cast<GroundLocoData*>(StateData(0));

    ape::Vec3 dir = {0.0f, 0.0f, 0.0f, 0.0f};   // console global 0x01164B40
    if (physics->MovementMode() == components::kPhysMode_Ground) {
        const ape::Vec3 normal = physics->GroundNormal();
        if (physics->flags & kPhys_SlideOnSlope) {
            // Gravity's share along the ground goes into the steering.
            ape::Vec3 g = physics->gravity;
            const float scale = components::g_physicsGravityScalar.Get() * physics->gravityFactor;
            g.x *= scale;
            g.y *= scale;
            g.z *= scale;
            const float along = ape::Vec3Dot(normal, g);
            physics->field_2A0.x += (g.x - normal.x * along) * dt;
            physics->field_2A0.y += (g.y - normal.y * along) * dt;
            physics->field_2A0.z += (g.z - normal.z * along) * dt;
        } else {
            // Strafing and aiming characters move along faceDir, the others
            // where they face.
            const ape::Vec3& along = (classBits & kClass_MoveAlongFaceDir) ? loco->faceDir : facing;
            const float d = ape::Vec3Dot(normal, along);
            dir = {along.x - normal.x * d, along.y - normal.y * d, along.z - normal.z * d, 0.0f};
            const float lengthSq = ape::Vec3LengthSq(dir);
            if (lengthSq > 1e-5f) {
                const float inv = 1.0f / std::sqrt(lengthSq);
                dir.x *= inv;
                dir.y *= inv;
                dir.z *= inv;
            }
        }
    }

    float change = loco->speedMax - loco->speed;
    const float maxChange = objects::g_characterMoveGroundAccelMax.Get() * dt;
    if (change > maxChange)
        change = maxChange;
    loco->speed += change;
    loco->velocity = {dir.x * loco->speed, dir.y * loco->speed, dir.z * loco->speed, 0.0f};

    const components::PhysicsMovementMode mode = physics->MovementMode();
    if (mode != components::kPhysMode_Crawl && mode != components::kPhysMode_PlayDead) {
        physics->velocity.x = loco->velocity.x;
        physics->velocity.y = loco->velocity.y;
        physics->velocity.z = loco->velocity.z;
    }
    physics->input.flags = (physics->input.flags & ~kPhysInput_Player) |
                           ((classBits & kClass_AirPlayer) ? kPhysInput_Player : 0u);
}

// @func 0x00131798 Character::HandleState0
// Enter (layer 0) faces and moves along the current facing with the speed
// the body already has and switches the foot IK on (inactive characters);
// exit (layer 0) ends an attack (stopping an AnimVel attack's push) and
// switches the foot IK off. Each update: the physics falling starts the air
// state (unless the step is a jump, hop or landing), the edge grab from
// standing, the slam press, the step's handler, the wall climb prompt and
// then GroundOrient / GroundDrive.
bool Character::HandleState0(const StateMessage& msg)
{
    using gameplay::StateMachine;
    if (!field_17C)
        return true;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics)
        return true;
    CombatComponent* combat = CombatOf(this);
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* loco = reinterpret_cast<GroundLocoData*>(StateData(0));

    auto stepHandler = [&](const StateMessage& m) {
        const int index = kGroundStepHandlerBase + GetState(1);
        if (index < 0 || index >= int(sizeof(kStateHandlers) / sizeof(kStateHandlers[0])))
            return true;
        const StateHandler handler = kStateHandlers[index];
        return handler ? (this->*handler)(m) : true;
    };
    auto footIk = [&](bool enabled) {
        auto* anim = AnimOf(this);
        if (anim && anim->controller)
            anim->controller->SetFootIkEnabled(kFootIkName, enabled);
    };

    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer == 0) {
            loco->moveDir = transform.zAxis;
            loco->faceDir = loco->moveDir;
            loco->speed = ape::Vec3Dot(loco->faceDir, physics->FrameVelocity());
            loco->up = kUpAxis;
            field_3E8 = 0.0f;
            if (!IsActive())
                footIk(true);
        }
        return stepHandler(msg);
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer == 0) {
            if (combat && combat->IsAttacking()) {
                const auto* attack = static_cast<const CombatAttack*>(combat->field_88[0]);
                if ((attack->flags & CombatAttack::kFlag_AnimVel) && !(physics->flags & 0x00800000u))
                    physics->SetSteering({0.0f, 0.0f, 0.0f, 0.0f}, true);
                combat->ResetState();
                AnimOf(this)->StopLayer(kAttackLayerClip);
            }
            footIk(false);
        }
        return stepHandler(msg);
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // Falling.
    if (physics->MovementMode() == components::kPhysMode_Air) {
        const int step = GetState(1);
        if (step != kGroundStep_Jump && step != kGroundStep_Hop && step != kGroundStep_Land) {
            SetState(0, kState0_Air);
            return false;
        }
    }

    // Edge grab: standing at a ledge while idle, starting to walk or
    // skidding, not moving away from it too fast.
    if (objects::g_characterEdgeGrabEnabled.Get() && physics->atLedge && AbilityUsable(kAbility_EdgeGrab) &&
        !(loco->moveFlags2 & kAir2_NoEdgeGrab) && !(classBits & kClass_AirCarrying)) {
        const ape::Vec3 velocity = GetVelocity();
        if (ape::Vec3Dot(physics->field_180, velocity) <= objects::g_characterEdgeGrabVelMax.Get() && GetState(1) == 0) {
            const int footStep = GetState(2);
            if (footStep < kFootStep_Walk || footStep == kFootStep_Skid) {
                physics->SetMovementMode(components::kPhysMode_Climb);
                SetState(0, kState0_Attach);
                SetState(1, kAttachKind_EdgeGrab);
                return false;
            }
        }
    }

    if (AbilityUsable(kAbility_Slam) && !(classBits & kClass_AirCarrying) && input->WentDown(kAction_Slam))
        loco->moveFlags2 |= kMove2_LandHard;

    loco->speedMax = 0.0f;
    loco->moveFlags2 &= ~(kLoco_NoOrient | kLoco_StepBit30);
    if (!stepHandler(msg))
        return false;

    if (AbilityUsable(kAbility_AirWallClimb)) {
        auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
        if (climb && climb->WallInReach())
            SetAbilityBits3(kAbility_AirWallClimb, 1);
    }

    if (!(loco->moveFlags2 & kLoco_NoOrient)) {
        const ape::Vec3 facing = GroundOrient(msg.dt);
        GroundDrive(msg.dt, facing);
    }
    loco->moveFlags2 &= ~kLoco_FrameBits;
    return true;
}

// @func 0x00132AC0 Character::HandleState1
// The parent of the air steps. Enter (layer 0) records the position for
// the stuck check; enter/exit of layers 0-1 clear the queued grab; exit of
// layer 0 drops the glow effect and ends a super spire launch. Landing
// (physics back on the ground) enters the land step of the ground state,
// handing over the long fall, edge and slam bits. Each update: the stuck
// check, wall climb catch (grab pressed with a wall ahead), air attack and
// shoot input, the carry throw, the queued / automatic attach (a queued
// spline or ProjectAttachSpline; the approach step gets the spline, its
// child, t and the flight time), glide / air sprint / slam presses, then
// the step's handler, and finally the facing (turned towards the stick by
// Move.Air.Turn*, or along the velocity), the up axis eased upright and
// the requested horizontal velocity (stick * speedMaxXZ, the change
// limited by accMaxXZ).
bool Character::HandleState1(const StateMessage& msg)
{
    using gameplay::StateMachine;
    if (!field_17C)
        return true;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics)
        return true;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    CombatComponent* combat = CombatOf(this);
    auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this));
    const auto* charDef = static_cast<const CharacterDef*>(def);
    const MoveSettingsBlock& tuning = charDef->move;
    auto* data = reinterpret_cast<AirStateData*>(StateData(0));

    auto stepHandler = [&](const StateMessage& m) {
        const int index = kAirStepHandlerBase + GetState(1);
        if (index >= int(sizeof(kStateHandlers) / sizeof(kStateHandlers[0])))
            return true;
        const StateHandler handler = kStateHandlers[index];
        return handler ? (this->*handler)(m) : true;
    };

    // -- enter / exit / late update -----------------------------------------
    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer == 0) {
            data->stuckTimeMax = objects::g_characterMoveAirStuckTimeMax.Get()[1];
            data->lastPos = transform.translation;
        }
        if (msg.layer <= 1) {
            data->moveFlags &= ~(kAir_GrabQueued | kAir_GrabPressed);
            data->grabQueueTime = 0.0f;
            if (shooting) {
                shooting->hideReticle = false;
                shooting->canAttack = false;
            }
        }
        return stepHandler(msg);
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer == 0) {
            auto* fx = static_cast<components::FxComponent*>(GetComponent(kComp_Fx));
            if (fx && fx->CurrentMode() == components::FxComponent::kMode_Glow)
                fx->SetMode(components::FxComponent::kMode_None);
            if (classBits & kClass_AirSuperSpire) {
                EndQueuedScripts();
                SetTimeScale(kPointState_SuperOff, true);
                PlayCharacterScript(0, true);
                SetClassBit(kClass_AirSuperSpire, false);
            } else if ((classBits & kClass_AirBit10) && !(data->moveFlags & kAir_Regrab)) {
                SetClassBit(kClass_AirBit10, false);
            }
            SetClassBit(kClass_AirBit11, false);
        }
        return stepHandler(msg);
    }
    if (msg.type == StateMachine::kMsg_LateUpdate)
        return stepHandler(msg);
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const float dt = msg.dt;

    // -- landing and edge grab ---------------------------------------------
    const components::PhysicsMovementMode mode = physics->MovementMode();
    if (mode == components::kPhysMode_Ground) {
        if (combat)
            combat->state |= CombatComponent::kState_Cancel;
        const uint32_t flags = data->moveFlags;
        SetState(0, kState0_Ground);
        data->moveFlags2 = (data->moveFlags2 & ~(kAir2_NoEdgeGrab | kMove2_LandHard)) |
                           ((flags & kAir_NoEdgeGrab) ? kAir2_NoEdgeGrab : 0u) |
                           ((flags & kAir_Slam) ? kMove2_LandHard : 0u);
        SetState(1, kLandStep);
        SetState(2, (flags & kMove_LongFall) ? 1 : 0);
        return false;
    }
    if (mode == components::kPhysMode_Air) {
        const int step = GetState(1);
        if (objects::g_characterEdgeGrabEnabled.Get() && physics->atLedge && step != kAirStep_Attack &&
            step != kAirStep_Approach && AbilityUsable(kAbility_EdgeGrab) && !(data->moveFlags & kAir_NoEdgeGrab) &&
            !(classBits & kClass_AirCarrying)) {
            const ape::Vec3 velocity = GetVelocity();
            const ape::Vec3& away = physics->field_180;
            if (away.x * velocity.x + away.y * velocity.y + away.z * velocity.z <= objects::g_characterEdgeGrabVelMax.Get()) {
                SetCarried(nullptr, nullptr, nullptr, nullptr, true);
                physics->SetMovementMode(components::kPhysMode_Climb);
                SetState(0, kState0_Attach);
                SetState(1, kAttachKind_EdgeGrab);
                return false;
            }
        }
        if (physics->groundBit29 && combat)
            combat->state |= CombatComponent::kState_Cancel;
    }

    // -- stuck check ---------------------------------------------------------
    if (dt >= 1e-5f) {
        const ape::Vec3 pos = transform.translation;
        const ape::Vec3 moved = {(pos.x - data->lastPos.x) / dt, (pos.y - data->lastPos.y) / dt,
                                 (pos.z - data->lastPos.z) / dt, 0.0f};
        const int step = GetState(1);
        if (ape::Vec3Length(moved) < objects::g_characterMoveAirStuckSpeedMin.Get() && step != kAirStep_Hover &&
            step != kAirStep_Glide) {
            data->stuckTime += dt;
            if (data->stuckTime >= data->stuckTimeMax) {
                // Stuck: hurt whatever holds the body, or else kick it loose
                // in a random direction.
                if (!physics->HitTouchingEntities(dt, objects::g_characterMoveAirStuckDamage.Get())) {
                    ape::Matrix34 frame = transform;
                    ape::Matrix34 spin;
                    ape::Matrix34RotationY(ape::RandomRange(0.0f, 6.28319f, ape::g_gameRandom), spin);
                    ape::Matrix34PreMultiply(frame, spin);
                    const float* impulse = objects::g_characterMoveAirStuckImpulse.Get();
                    physics->SetSteering(RotateByMatrix({impulse[0], impulse[1], impulse[2], 0.0f}, frame), true);
                    if (GetState(1) != 0) {
                        SetState(1, 0);
                        if (combat)
                            combat->ResetState();
                    }
                }
                data->stuckTime = 0.0f;
                data->moveFlags |= kMove_NoJump;
                data->stuckTimeMax = objects::g_characterMoveAirStuckTimeMax.Get()[0];
            }
        } else {
            data->stuckTime = 0.0f;
        }
        data->lastPos = pos;
    }

    // -- wall climb catch ------------------------------------------------------
    auto* wallClimb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    if (wallClimb && AbilityUsable(kAbility_AirWallClimb) && !(data->moveFlags & kAir_NoGrab)) {
        if (input->WentDown(kAction_Grab))
            data->moveFlags |= kAir_GrabPressed;
        if ((data->moveFlags & kAir_GrabPressed) && wallClimb->FindWallAhead(true, nullptr, nullptr, nullptr, nullptr)) {
            SetState(0, kState0_WallClimb);
            return false;
        }
        if (wallClimb->WallInReach())
            SetAbilityBits3(kAbility_AirWallClimb, 1);
    }

    // -- air attack and shoot input -------------------------------------------
    if (combat && !(data->moveFlags & kMove_NoJump) && !(data->moveFlags & kAir_NoAttack) &&
        !(classBits & kClass_AirCarrying) && AbilityUsable(kAbility_AirAttack)) {
        const int step = GetState(1);
        if (step == 0 || step == kAirStep_Jump || step == kAirStep_Attack) {
            combat->state = AttackRequest(combat->state, input, true);
            if (combat->IsAttacking() && GetState(1) != kAirStep_Attack && GetState(1) != kAirStep_Hover) {
                SetState(1, kAirStep_Attack);
                return false;
            }
        }
    }
    if (shooting) {
        using Bits = components::ShootingComponent::Input;
        auto& pad = g_game->players[PlayerSlot()].Pad();
        auto& shot = *static_cast<components::ShootingComponent::Input*>(shooting->DataBlockA());
        uint32_t bits = 0;
        if (input->WentDown(kAction_ShootCharge))
            bits |= Bits::kInput_Charge;
        if (input->IsHeld(kAction_ShootCharge))
            bits |= Bits::kInput_Aim;
        if (input->WentDown(kAction_ShootLockOn))
            bits |= Bits::kInput_Bit27;
        if (input->IsHeld(kAction_ShootLockOn))
            bits |= Bits::kInput_LockOn;
        shot.flags = (shot.flags & ~uint32_t(Bits::kInput_Mask)) | bits;
        shot.stick[0] = pad.GetAnalog(2);
        shot.stick[1] = pad.GetAnalog(3);
    }

    // -- carry throw -----------------------------------------------------------
    if ((classBits & kClass_AirCarrying) && !(data->moveFlags & kMove_NoJump)) {
        bool throwB = false;
        bool throwNow = !AbilityUsable(kAbility_CarryNoThrow);
        if (!throwNow && GetState(1) == kAirStep_Jump && AbilityUsable(kAbility_AirAttack)) {
            if (input->WentDown(kCombatAction_A)) {
                throwNow = true;
            } else if (input->WentDown(kCombatAction_B) && AbilityUsable(kAbility_CarryThrowB)) {
                throwNow = true;
                throwB = true;
            }
        }
        if (throwNow) {
            SetState(1, kAirStep_Throw);
            uint32_t& word = *reinterpret_cast<uint32_t*>(StateData(1) + 0x18);
            word = (word & ~0x20000000u) | (throwB ? 0x20000000u : 0u);
            return false;
        }
    }

    // -- grab queue and attach -------------------------------------------------
    {
        const int step = GetState(1);
        bool queuedNow = false;
        if ((step == 0 || step == kAirStep_Jump) && input->WentDown(kAction_Grab) && !(data->moveFlags & kAir_NoGrab) &&
            !(data->moveFlags & kAir_GrabQueued) && !(classBits & kClass_AirCarrying)) {
            data->moveFlags |= kAir_GrabQueued;
            data->grabQueueTime = 0.0f;
            queuedNow = true;
        }
        if (!queuedNow && (data->moveFlags & kAir_GrabQueued)) {
            data->grabQueueTime += dt;
            if (data->grabQueueTime >= objects::g_characterAttachQueueTimeMax.Get())
                data->moveFlags &= ~kAir_GrabQueued;
        }
    }
    if ((GetState(1) == 0 || GetState(1) == kAirStep_Jump) && !(data->moveFlags & kAir_NoGrab)) {
        bool tryAttach = (data->moveFlags & kAir_GrabQueued) != 0;
        if (!tryAttach && (data->moveFlags & kAir_Regrab) && TimeInState(0) >= data->regrabTime)
            tryAttach = true;
        if (!tryAttach && AbilityUsable(kAbility_AutoAttach) &&
            TimeInState(0) >= std::max(data->regrabTime, objects::g_characterAttachAutoTimeMin.Get()))
            tryAttach = true;
        if (tryAttach) {
            float t = 0.0f;
            float flightTime = 0.0f;
            ape::world::ApeSplineInstance* spline = data->queuedSpline;
            if (spline) {
                t = data->queuedT;
                ape::Vec3 point;
                spline->EvaluatePosition(t, point, false);
                const ape::Vec3 center = physics->BodyCenter();
                const ape::Vec3 toPoint = {point.x - center.x, point.y - center.y, point.z - center.z, 0.0f};
                const float speed = ape::Vec3Length(GetVelocity());
                if (speed >= 1e-5f)
                    flightTime = ape::Vec3Length(toPoint) / speed;
            } else {
                spline = ProjectAttachSpline(&t, &flightTime, data->regrabFrom);
            }
            if (spline) {
                SetState(1, kAirStep_Approach);
                auto* approach = reinterpret_cast<ApproachData*>(StateData(1));
                const int kind = spline->GetKind();
                approach->spline = spline;
                approach->facing = ape::world::FindChildSpline(*spline);
                approach->t = ApproachFromStart(kind) ? 0.0f : t;
                approach->duration = std::max(flightTime, ApproachTimeMin(kind));
                return false;
            }
        }
    }

    // -- glide, air sprint and slam presses ------------------------------------
    if (AbilityUsable(kAbility_Glide) && input->WentDown(kAction_Glide) && !(data->moveFlags & kMove_NoJump))
        data->moveFlags |= kMove_CanGlide;
    if (AbilityUsable(kAbility_AirSprint) && input->WentDown(kAction_Sprint) && (classBits & kClass_AirPlayer) &&
        !(data->moveFlags & kMove_NoJump))
        data->moveFlags |= kMove_AirSprint;
    if (AbilityUsable(kAbility_Slam) && !(classBits & kClass_AirCarrying) && input->WentDown(kAction_Slam) &&
        FramesInState(0) != 0 && (GetState(1) == 0 || GetState(1) == kAirStep_Jump))
        data->moveFlags |= kAir_Slam;

    // -- air control limits and the step ---------------------------------------
    if ((data->moveFlags & kMove_NoAirControl) && data->noAirControlTime > 0.0f &&
        TimeInState(1) >= data->noAirControlTime) {
        data->moveFlags &= ~kMove_NoAirControl;
        if (data->moveFlags & kAir_NoJumpWithControl)
            data->moveFlags &= ~kMove_NoJump;
    }
    data->stickMagnitude = input->magnitude;
    if (input->magnitude >= objects::g_characterMoveAirTurnJoyMin.Get() && !(data->moveFlags & kMove_NoAirControl))
        data->stickDir = input->move;
    data->speedMaxXZ = tuning.airSpeedMaxDefault;
    data->accMaxXZ = tuning.airAccDefault;
    if (!stepHandler(msg))
        return false;

    // -- facing ----------------------------------------------------------------
    ape::Matrix34 frame = transform;
    frame.translation = ape::world::kWorldZero;
    if (GetState(1) != kAirStep_Approach) {
        // The up axis eases back upright.
        ape::Vec3 up;
        ApproachExp3(up, tuning.airVertInterp, dt, frame.yAxis, kApproachUp);
        frame.yAxis = up;
        ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
        ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
        ape::Matrix34NormalizeAxes(frame);
    }
    // Upright frame with the same heading.
    ape::Matrix34 flat = frame;
    flat.yAxis = kApproachUp;
    ape::Vec3Cross(flat.xAxis, flat.yAxis, flat.zAxis);
    ape::Vec3Normalize(flat.xAxis);
    ape::Vec3Cross(flat.zAxis, flat.xAxis, flat.yAxis);

    float stickScale = data->stickMagnitude;
    ape::Vec3 stick = data->stickDir;
    const bool freeTurn = (classBits & kClass_AirFreeTurn) != 0;
    const bool pushForward = (classBits & kClass_AirPushForward) != 0;

    if (!(classBits & kClass_AirStrafe) || GetState(1) == kAirStep_Attack) {
        // Turn towards the stick at the step's turn profile.
        ape::Vec3 dir = {stick.x, 0.0f, stick.z, 0.0f};
        ape::Vec3Normalize(dir);
        const float c = dir.x * flat.zAxis.x + dir.y * flat.zAxis.y + dir.z * flat.zAxis.z;
        const float s = dir.x * flat.xAxis.x + dir.y * flat.xAxis.y + dir.z * flat.xAxis.z;
        float angle = ape::SafeACos(std::clamp(c, -1.0f, 1.0f));
        if (s < 0.0f)
            angle = -angle;
        ape::Vec3 params = {tuning.airTurnMaxDefault, 0.0f, objects::g_characterMoveAirTurnAccelTime.Get(), 0.0f};
        const int step = GetState(1);
        const float* override = nullptr;
        if (step == kAirStep_Attack)
            override = objects::g_characterMoveAirAttackTurnParams.Get();
        else if (step == kAirStep_Glide)
            override = objects::g_characterMoveAirGlideTurnParams.Get();
        else if (step == kAirStep_Hover)
            override = objects::g_characterMoveAirHoverTurnParams.Get();
        if (override)
            params = {override[0], override[1], override[2], 0.0f};
        ApproachProfile profile;
        profile.maxSpeed = params.x * kDegToRad;
        profile.arrivalSpeed = params.y;
        profile.rampTime = params.z;
        const float turn = ApproachWithProfile(0.0f, angle, dt, profile, nullptr);
        ape::Quat q;
        ape::QuatFromMatrix34(q, frame);
        ape::Quat spin;
        ape::QuatFromAxisAngle(spin, kApproachUp, turn);
        ape::QuatMulInPlace(q, spin);
        ape::Quat normalized;
        ape::QuatNormalize(normalized, q);
        ape::Matrix34FromQuat(frame, normalized, ape::world::kWorldZero);
    }

    if (data->moveFlags & kAir_OrientToVelocity) {
        // Facing along the velocity, pitched by at most OrientToVelAngleMax,
        // eased in by OrientToVelInterp.
        const ape::Vec3 velocity = GetVelocity();
        const float speed = ape::Vec3Length(velocity);
        if (speed >= 1e-5f) {
            frame.zAxis = {velocity.x / speed, velocity.y / speed, velocity.z / speed, 0.0f};
            ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
            ape::Vec3Normalize(frame.xAxis);
            ape::Vec3Cross(frame.yAxis, frame.zAxis, frame.xAxis);
            const float pitch = ape::SafeACos(frame.yAxis.y);
            const float pitchMax = objects::g_characterMoveAirOrientToVelAngleMax.Get() * kDegToRad;
            if (pitch >= pitchMax) {
                ape::Matrix34 back;
                ape::Matrix34RotationX(pitchMax - pitch, back);
                ape::Matrix34PreMultiply(frame, back);
            }
            ape::Quat from, to, blended;
            ape::QuatFromMatrix34(from, transform);
            ape::QuatFromMatrix34(to, frame);
            const float k = 1.0f - DampFactor(1.0f - objects::g_characterMoveAirOrientToVelInterp.Get(), dt);
            ape::QuatBlend(blended, from, to, k);
            ape::Quat normalized;
            ape::QuatNormalize(normalized, blended);
            ape::Matrix34FromQuat(frame, normalized, ape::world::kWorldZero);
        }
    }

    // The body turns to the frame (the physics' target orientation); the
    // lean is the signed angle between the stick and the facing.
    ape::QuatFromMatrix34(physics->field_50, frame);
    {
        ape::Vec3 cross;
        ape::Vec3Cross(cross, stick, frame.zAxis);
        data->lean = SafeASin(ape::Vec3Length(cross));
        if (cross.x * frame.yAxis.x + cross.y * frame.yAxis.y + cross.z * frame.yAxis.z < 0.0f)
            data->lean = -data->lean;
    }

    // -- requested horizontal velocity ----------------------------------------
    ape::Vec3 request = ape::world::kWorldZero;
    if (!(data->moveFlags & kMove_NoAirControl)) {
        if (!(classBits & kClass_AirStrafe) && !freeTurn && !pushForward &&
            std::fabs(data->lean) > tuning.airAngleMaxDefault * kDegToRad)
            data->speedMaxXZ = 0.0f;
        if (pushForward) {
            stick = flat.zAxis;
            stickScale = 1.0f;
        }
        const float scale = stickScale * data->speedMaxXZ;
        const ape::Vec3 velocity = GetVelocity();
        ape::Vec3 change = {stick.x * scale - velocity.x, 0.0f, stick.z * scale - velocity.z, 0.0f};
        if (!pushForward) {
            const float length = ape::Vec3Length(change);
            if (length > data->accMaxXZ) {
                const float k = data->accMaxXZ / length;
                change = {change.x * k, 0.0f, change.z * k, 0.0f};
            }
        }
        request = {velocity.x + change.x, 0.0f, velocity.z + change.z, 0.0f};
    }
    physics->velocity = request;
    physics->input.flags = (physics->input.flags & ~(kPhysInput_NoAirControl | kPhysInput_Player)) |
                           ((data->moveFlags & kMove_NoAirControl) ? kPhysInput_NoAirControl : 0u) |
                           ((classBits & kClass_AirPlayer) ? kPhysInput_Player : 0u);

    if (TimeInState(0) >= objects::g_characterEdgeGrabResetTimeMin.Get())
        data->moveFlags &= ~(kAir_NoEdgeGrabA | kAir_NoGrabA);
    data->moveFlags &= ~kAir_FrameBit;
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

void InteractStateLeftHook();   // CharacterMethods.cpp

namespace {

// Layer 1 data of the interact step: the object being used, then flags.
struct InteractStepData {
    Entity* target;           // +0x00
};
constexpr uint32_t kGroundData_InteractRefused = 0x00010000u;   // NOTE: set in the ground data when the offer was refused

} // namespace

// @func 0x0013F828 Character::HandleState14
// Ground step 6: using an interactive object. The first update offers the
// interaction (refused: back to standing); interactions that take the
// character's body switch the body off. While the interaction is active the
// character's orientation is held (unless the body is off); the player leaves
// with action 9 or with a jump/action 4/5/full stick push (as the
// interaction's flags say) once the interaction's minimum time has passed.
// Leaving the step brings the body back, ends the interaction and lets the
// object go.
bool Character::HandleState14(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* data = reinterpret_cast<InteractStepData*>(StateData(1));
    auto footIk = [&](bool enabled) {
        auto* anim = AnimOf(this);
        if (anim && anim->controller)
            anim->controller->SetFootIkEnabled(kFootIkName, enabled);
    };
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1 || !data->target)
            return true;
        Entity* target = data->target;
        data->target = nullptr;
        if (auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(target))) {
            if (physics && (interaction->interactFlags & kInteract_TakesBody)) {
                physics->SetOption(true);
                physics->SetBodyEnabled(true);
            }
            interaction->End(true);
        }
        if (msg.layer == 1)
            footIk(true);
        target->Release(false);
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const int step = GetState(2);
    if (step == 0) {
        auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(data->target));
        if (!interaction->Offer(this)) {
            SetState(0, 0);
            SetState(1, 0);
            *reinterpret_cast<uint32_t*>(StateData(1)) |= kGroundData_InteractRefused;
            return true;
        }
        SetState(2, 1);
        if (physics) {
            if (interaction->interactFlags & kInteract_TakesBody) {
                physics->SetOption(false);
                physics->SetBodyEnabled(false);
            } else {
                physics->flags |= 0x80000000u;
                ape::QuatFromMatrix34(physics->field_50, transform);
            }
        }
        footIk(false);
    } else if (step == 1) {
        auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(data->target));
        if (!(interaction->interactFlags & kInteract_TakesBody) && physics) {
            // Hold the facing: the physics target orientation is the frame's.
            physics->flags |= 0x80000000u;
            ape::QuatFromMatrix34(physics->field_50, transform);
        }
        bool leave = interaction->state != InteractionComponent::kState_Active;
        if (!leave && (classBits & 1)) {
            const uint32_t flagsWord = interaction->interactFlags;
            if (flagsWord & kInteract_LeaveOnAction9)
                leave = input->WentDown(9);
            else if (flagsWord & kInteract_LeaveOnMove)
                leave = input->WentDown(0) || input->WentDown(4) || input->WentDown(5) ||
                        std::fabs(input->magnitude) >= 1.0f;
        }
        if (leave && TimeInState(2) >= interaction->value74) {
            interaction->End(false);
            InteractStateLeftHook();
            return true;
        }
    }
    classBits |= kClass_Busy80;
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kClip_SlamWindUp = 0x286207C8u;
constexpr uint32_t kClip_SlamRelease = 0xCD1AB5CDu;
constexpr uint32_t kTrophy_Slams = 0x0026E045u;       // NOTE: also the knock-out damage type
constexpr uint32_t kDamage_SlamKnockOut = 0x0026E045u;
constexpr int kAbility_SlamKnockOut = 106;           // slammed props kill what they touch
constexpr uint32_t kTypeBit_SlamCharacter = 3;
constexpr uint32_t kTypeBit_SlamProp = 5;            // TargetableCBase

// Counts a slammed enemy for the "slams" trophy (the profile's counter
// +0x146, capped at 255).
void CountSlam()
{
    uint8_t& count = g_game->progress.field_146;
    if (count >= 0xFF)
        return;
    ++count;
    if (int(objects::g_characterMoveGroundSlamAwardNumSlams) <= int(count))
        AwardTrophyByName(kTrophy_Slams);
}

} // namespace

// @func 0x00146230 Character::HandleState22
// The slam: the wind-up clip runs until it ends or Slam.ReleaseTime passes;
// on release the carried object is let go and thrown along the character's
// frame at Slam.ReleaseVel. A carried character is told it was dropped and
// left with one health point (enemies that count count towards the slam
// trophy); a carried prop gets the velocity, its lifetime capped by
// Slam.ItemLifetimeMax and, with the knock-out ability, kills on impact.
// The release clip then plays until it ends or the player moves, jumps or
// presses action 4/5.
bool Character::HandleState22(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const auto* charDef = static_cast<const CharacterDef*>(def);
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    const int step = GetState(2);
    if (step == 0) {
        if (FramesInState(2) == 0)
            PlayStateClip(this, kClip_SlamWindUp, false);
        if (AnimOf(this)->IsDone(0, false) || TimeInState(2) >= objects::g_characterMoveGroundSlamReleaseTime.Get()) {
            SetState(2, GetState(2) + 1);
            return false;
        }
        return true;
    }
    if (step != 1)
        return true;

    if (FramesInState(2) == 0) {
        Entity* slammed = carried;
        SetCarried(nullptr, nullptr, nullptr, nullptr, true);
        const float* local = objects::g_characterMoveGroundSlamReleaseVel.Get();
        const ape::Vec3 velocity{
            transform.xAxis.x * local[0] + transform.yAxis.x * local[1] + transform.zAxis.x * local[2],
            transform.xAxis.y * local[0] + transform.yAxis.y * local[1] + transform.zAxis.y * local[2],
            transform.xAxis.z * local[0] + transform.yAxis.z * local[1] + transform.zAxis.z * local[2], 0.0f};
        if (slammed && slammed->HasTypeBit(kTypeBit_SlamCharacter)) {
            EntityListener* listener = slammed->listener;
            if (listener)
                ListenerOnDropped(listener, velocity);
            auto* victim = static_cast<Character*>(slammed);
            victim->Damage(std::max(victim->health - 1.0f, 0.0f), this, kDamage_SlamKnockOut);
            if (listener && static_cast<levels::ai::AIController*>(listener)->IsListedActive())
                CountSlam();
        } else if (slammed && slammed->HasTypeBit(kTypeBit_SlamProp)) {
            auto* prop = static_cast<TargetableCBase*>(slammed);
            prop->SetVelocity(velocity);
            prop->ApplyImpulse(ape::world::kWorldZero);
            prop->field_1A8 = prop->stateTime + objects::g_characterMoveGroundSlamItemLifetimeMax.Get();
            if (AbilityUsable(kAbility_SlamKnockOut))
                prop->SetImpactMode(3);
        }
        skinMode = kSkin_Variant2;
        UpdateSkin(true);
        PlayStateClip(this, kClip_SlamRelease, false);
    }
    if (AnimOf(this)->IsDone(0, false) || input->magnitude >= charDef->move.groundJoyMinWalk ||
        input->WentDown(6) || input->WentDown(4) || input->WentDown(5)) {
        SetState(1, 0);
        return false;
    }
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kClip_WallAttachJump = 0x8318A475u;
constexpr uint32_t kClip_WallAttachLand = 0xAC1F99F9u;
constexpr uint32_t kClip_WallAttachIdle = 0xC0424C88u;
constexpr float kWallAttachArriveDistance = 0.1f;
constexpr float kWallAttachArriveAngle = 0.2617994f;    // 15 degrees
constexpr float kWallAttachLandDistanceSq = 12.25f;     // the landing clip starts 3.5 units out
constexpr float kWallAttachSpeed = 9.0f;                // travel time = distance / 9, within 0.5..2 s

} // namespace

// @func 0x0015F298 Character::HandleState48
// The jump onto a wall. Step 0 looks for a wall ahead (none for more than a
// frame: back to the air); found, the climb movement mode starts and the
// path is laid out: a Bezier from the character's position to the wall
// frame (facing the wall, offset30.z + 0.1 off it and offset30.y below the
// contact point), its controls raised along the character's and the wall's
// up axes. Step 1 moves along it at a fixed speed while the orientation
// slerps to the wall's at WallClimb.Attach.Interp; the landing clip starts
// 3.5 units out. Arrived (within 0.1 and 15 degrees) the climb idle starts
// with the "<prefix>_OnWallClimbStart" script; WallClimb.Attach.Timeout
// gives up into the air.
bool Character::HandleState48(const StateMessage& msg)
{
    using gameplay::StateMachine;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* climb = static_cast<components::WallClimbComponent*>(GetComponent(kComp_WallClimb));
    EntityComponent* comp03 = EntityComponent03(this);
    if (msg.type != StateMachine::kMsg_Update)
        return true;
    const float dt = msg.dt;
    ape::Matrix34& target = climbAttachFrame;

    const int step = GetState(2);
    if (step == 0) {
        if (comp03)
            comp03->ResetState();
        climb->grabTimer = -1.0f;
        climb->climbFrame = transform;
        const float below = climb->offset30.y;
        const float out = climb->offset30.z;
        AnimOf(this)->PlayAnim(1.0f, 2.0f, 0.0f, 0.0f, kClip_WallAttachJump, 0, false, -1, 0);
        const float interp = objects::g_characterWallClimbCamLookAtYAttachInterp.Get();
        cameraSettings.lookAtYUpInterp = interp;
        cameraSettings.lookAtYDownInterp = interp;

        ape::Vec3 point{};
        ape::Vec3 normal{};
        if (!climb->FindWallAhead(true, &point, &normal, nullptr, nullptr)) {
            if (FramesInState(2) > 1) {
                EnterAirState();
                return false;
            }
            return true;
        }
        physics->SetMovementMode(6);
        climb->SetListening(true);

        // The wall frame: facing into the wall, upright.
        target.zAxis = {-normal.x, -normal.y, -normal.z, 0.0f};
        ape::Vec3Cross(target.xAxis, kUpAxis, target.zAxis);
        ape::Vec3Normalize(target.xAxis);
        ape::Vec3Cross(target.yAxis, target.zAxis, target.xAxis);
        const float away = out + 0.1f;
        target.translation = {point.x + normal.x * away - kUpAxis.x * below,
                              point.y + normal.y * away - kUpAxis.y * below,
                              point.z + normal.z * away - kUpAxis.z * below, 0.0f};

        // The path: controls half the distance up from the start and one
        // unit above the end.
        const ape::Vec3& from = climb->climbFrame.translation;
        const ape::Vec3& up = climb->climbFrame.yAxis;
        climb->field_110 = from;
        climb->field_130 = target.translation;
        const float dx = target.translation.x - from.x;
        const float dy = target.translation.y - from.y;
        const float dz = target.translation.z - from.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        climb->field_120 = {from.x + up.x * distance * 0.5f, from.y + up.y * distance * 0.5f,
                            from.z + up.z * distance * 0.5f, 0.0f};
        climb->field_140 = {target.translation.x + up.x, target.translation.y + up.y,
                            target.translation.z + up.z, 0.0f};
        const float duration = std::max(std::max(std::min(distance / kWallAttachSpeed, 2.0f), 0.5f), 0.01f);
        climbCornerT = 0.0f;
        climbCornerLanding = false;
        climbCornerRate = 1.0f / duration;
        AdvanceState(2);
        return false;
    }
    if (step != 1)
        return true;

    if (g_game->camera)
        g_game->camera->RestartBlend(objects::g_characterWallClimbCamAttachEase.Get());
    const ape::Vec3& at = climb->climbFrame.translation;
    const float dx = at.x - target.translation.x;
    const float dy = at.y - target.translation.y;
    const float dz = at.z - target.translation.z;
    const float distanceSq = dx * dx + dy * dy + dz * dz;
    const float facing = ape::Vec3Dot(climb->climbFrame.zAxis, target.zAxis);
    if (facing > ape::FastCos(kWallAttachArriveAngle) && std::sqrt(distanceSq) <= kWallAttachArriveDistance &&
        FramesInState(2) > 1) {
        AnimOf(this)->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, kClip_WallAttachIdle, 0, false, -1, 0);
        const float interp = objects::g_characterWallClimbCamLookAtYInterp.Get();
        cameraSettings.lookAtYUpInterp = interp;
        cameraSettings.lookAtYDownInterp = interp;
        StartScriptByName(ape::TempFormat("%s_OnWallClimbStart", static_cast<const CharacterDef*>(def)->animPrefix),
                          0, true);
        physics->velocity = {0.0f, 0.0f, 0.0f, 0.0f};
        SetState(1, 1);
        return false;
    }
    if (TimeInState(2) >= objects::g_characterWallClimbAttachTimeout.Get()) {
        EnterAirState();
        return false;
    }
    if (!climbCornerLanding && distanceSq < kWallAttachLandDistanceSq) {
        AnimOf(this)->PlayAnim(1.0f, 2.0f, 0.0f, 0.0f, kClip_WallAttachLand, 0, false, -1, 0);
        climbCornerLanding = true;
    }

    ape::Quat from;
    ape::Quat to;
    ape::Quat rotation;
    ape::QuatFromMatrix34(from, climb->climbFrame);
    ape::QuatFromMatrix34(to, target);
    ape::QuatSlerp(rotation, from, to, objects::g_characterWallClimbAttachInterp.Get());
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, ape::world::kWorldZero);
    levels::EvalBezier(climbCornerT, frame.translation, climb->field_110, climb->field_120, climb->field_130,
                       climb->field_140);
    climbCornerT = std::clamp(climbCornerT + climbCornerRate * dt, 0.0f, 1.0f);
    physics->field_60 = frame;
    climb->climbFrame = frame;
    return true;
}

namespace {

// Layer 1 data while hanging from a ledge (attach kind Edge). The grab is
// kept in the frame of the ledge's rigid body so a moving ledge carries the
// character.
struct EdgeHangData {
    ape::Vec3 point;                        // +0x00 ledge point, body space
    ape::Vec3 along;                        // +0x10 direction along the ledge, body space
    ape::Vec3 away;                         // +0x20 direction away from the ledge, body space
    ape::Quat startRotation;                // +0x30 rotation when the hang (or a turn) started
    ape::Vec3 startPosition;                // +0x40 position then
    ape::Vec3 offset;                       // +0x50 extra offset in the hang frame (climbing up)
    void* body;                             // +0x60 the ledge's rigid body
    camera::DefaultCameraMode* camera;      // +0x64 camera given the takedown target, cleared on exit
    uint32_t flags;                         // +0x68 kEdge_*
};
constexpr uint32_t kEdge_StickReleased = 0x80000000u;   // the stick was below ExitJoyMin at some point
constexpr uint32_t kEdge_FacingOut = 0x40000000u;       // a takedown step: the body turns away from the wall
constexpr uint32_t kEdge_ArmIK = 0x20000000u;           // both wheelchair arms reach for the ledge
constexpr uint32_t kEdge_JumpPressed = 0x10000000u;     // the jump went down while hanging
enum EdgeStep : int { kEdge_Hang = 0, kEdge_ClimbUp = 1 };
// Layer 3 of the hang: 0 grab, 1 idle, 2 turn to a target below, 3 hold it, 4 turn back.
enum EdgeHangSub : int { kEdgeSub_Grab = 0, kEdgeSub_Idle = 1, kEdgeSub_TurnOut = 2, kEdgeSub_Target = 3, kEdgeSub_TurnBack = 4 };
// Clips per layer 3 sub step (0x00ACB1BC).
constexpr uint32_t kEdgeHangClips[5] = {0xAE5D75B3u, 0xAE5C239Cu, 0xA1F128D9u, 0xEA4A3A88u, 0x9C3409FAu};
constexpr uint32_t kClip_EdgeClimbUp = 0x1CD75BCDu;
constexpr int kAbility_EdgeTakedown = 40;   // NOTE: named from use (targets below the ledge)
constexpr uint32_t kAir_EdgeDrop = 0x00400000u;   // NOTE: set when the ledge drops the character
constexpr uint32_t kMove2_EdgeClimbUp = 0x08000000u;   // NOTE: set with kMove2_LandMove after climbing up

} // namespace

// Hanging from a ledge (attach kind Edge, the physics' ledge from the air
// state's edge grab).
//  * enter: the ledge point and directions are stored in the space of the
//    ledge's rigid body, with the starting rotation and position;
//  * exit: the wheelchair arms let go, the camera's secondary target is
//    cleared when the takedown sub steps end;
//  * update: the hang frame faces the wall, upright; a ledge tilted more
//    than EdgeGrab.AngleMax drops the character (DetachImpulse). Step 0
//    hangs: the stick pushed away from the wall (ExitJoyMin, within
//    ExitAngleMax; ExitMode 2 needs the stick released first) after TimeMin
//    climbs up, the jump starts the attach jump. Sub steps: grab (the arms
//    reach the ledge with EdgeGrab.IKOffset when IKEnable), idle, and with
//    the takedown ability a target below turns the character out to it
//    (players' camera gets it as secondary target) and back. Step 1 climbs
//    up along ExitOffset and stands with ExitImpulse when the clip ends or
//    after ExitTimeMax. The body eases from where it started into the hang
//    frame with EdgeGrab.InterpParams.
// @func 0x0015CB78 Character::HandleState44
bool Character::HandleState44(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using namespace objects;
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const components::PhysicsComponent* ground = physics;   // the ledge fields of the ground block (DataBlockB)
    auto* edge = reinterpret_cast<EdgeHangData*>(StateData(1));
    auto* arms = static_cast<components::WheelchairComponent*>(GetComponent(kComp_Wheelchair));

    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer > 1)
            return true;
        edge->body = ground->ledgeBody;
        ape::Matrix34 toBody;
        ape::Matrix34InverseRigid(toBody, RigidBodyTransform(edge->body));
        ape::Matrix34TransformPoint(edge->point, ground->field_160, toBody);
        edge->along = RotateByMatrix(ground->ledgeAlong, toBody);
        edge->away = RotateByMatrix(ground->field_180, toBody);
        ape::QuatFromMatrix34(edge->startRotation, transform);
        edge->startPosition = transform.translation;
        return true;
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (arms && (edge->flags & kEdge_ArmIK) &&
            (msg.layer <= 1 || (msg.layer == 2 && msg.state == kEdge_Hang))) {
            arms->SetArmValue(0, 0.0f, false);
            arms->SetArmValue(1, 0.0f, false);
            arms->RemoveArmUser(0);
            arms->RemoveArmUser(1);
            edge->flags &= ~kEdge_ArmIK;
        }
        if (edge->camera && (msg.layer < 3 || (msg.layer == 3 && msg.newState < kEdgeSub_TurnOut))) {
            edge->camera->SetSecondaryTarget(nullptr);
            edge->camera = nullptr;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // The hang frame: facing the wall, upright.
    const ape::Matrix34 bodyFrame = RigidBodyTransform(edge->body);
    ape::Matrix34 frame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    ape::Vec3 hand{};
    ape::Matrix34TransformPoint(hand, edge->point, bodyFrame);
    frame.zAxis = RotateByMatrix(Scaled(edge->away, -1.0f), bodyFrame);
    ape::Vec3Cross(frame.xAxis, frame.yAxis, frame.zAxis);
    ape::Vec3Cross(frame.zAxis, frame.xAxis, frame.yAxis);
    ape::Matrix34NormalizeAxes(frame);
    ape::Vec3 along = RotateByMatrix(edge->along, bodyFrame);
    if (Dot3(along, frame.xAxis) < 0.0f)
        along = Scaled(along, -1.0f);

    // A ledge tilted too far drops the character.
    if (crt::ASinF(std::fabs(along.y)) >= g_characterEdgeGrabAngleMax * kDegToRad) {
        const float* k = g_characterEdgeGrabDetachImpulse.Get();
        physics->SetSteering(RotateByMatrix({k[0], k[1], k[2], 0.0f}, frame), true);
        physics->SetMovementMode(components::kPhysMode_Air);
        SetState(0, 1);
        SetState(1, 0);
        auto* air = reinterpret_cast<AirStateData*>(StateData(0));
        air->moveFlags = (air->moveFlags & ~kAir_NoEdgeGrab) | kAir_EdgeDrop | kAir_NoEdgeGrabA;
        return false;
    }

    if (input->WentDown(kAction_AttachJump))
        edge->flags |= kEdge_JumpPressed;
    if (arms && (edge->flags & kEdge_ArmIK)) {
        const float* ik = g_characterEdgeGrabIKOffset.Get();
        const ape::Vec3 out = Scaled(frame.zAxis, ik[2]);
        arms->SetArmTarget(0, {hand.x + along.x * ik[0] + out.x, hand.y + along.y * ik[0] + out.y,
                               hand.z + along.z * ik[0] + out.z, 0.0f}, nullptr, -1);
        arms->SetArmTarget(1, {hand.x - along.x * ik[0] + out.x, hand.y - along.y * ik[0] + out.y,
                               hand.z - along.z * ik[0] + out.z, 0.0f}, nullptr, -1);
    }

    const int step = GetState(2);
    if (step == kEdge_Hang) {
        // A takedown target below the ledge, out from the wall.
        Entity* target = nullptr;
        if (AbilityUsable(kAbility_EdgeTakedown)) {
            if (auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194())) {
                for (Entity* t = targeting->NextTarget(kTargets_Attack, nullptr); t;
                     t = targeting->NextTarget(kTargets_Attack, t)) {
                    const ape::Vec3 p = t->GetAimPoint();
                    const ape::Vec3 d = {p.x - hand.x, p.y - hand.y, p.z - hand.z, 0.0f};
                    if (d.y < 0.0f && Dot3(frame.zAxis, d) < 0.0f) {
                        target = t;
                        break;
                    }
                }
            }
        }
        if (input->magnitude < g_characterEdgeGrabExitJoyMin)
            edge->flags |= kEdge_StickReleased;

        // Climbing up: the stick pushed towards the wall.
        if (GetState(3) < kEdgeSub_TurnOut && TimeInState(1) >= g_characterEdgeGrabTimeMin &&
            input->magnitude >= g_characterEdgeGrabExitJoyMin) {
            const float angle = crt::ACosF(std::clamp(Dot3(frame.zAxis, input->move), -1.0f, 1.0f));
            const int mode = g_characterEdgeGrabExitMode;
            if (angle <= g_characterEdgeGrabExitAngleMax * kDegToRad &&
                (mode == 1 || (mode == 2 && (edge->flags & kEdge_StickReleased)))) {
                SetState(2, kEdge_ClimbUp);
                return false;
            }
        }
        if ((edge->flags & kEdge_JumpPressed) && TimeInState(1) >= g_characterEdgeGrabTimeMin) {
            AttachJumpData jump{};
            jump.fromKind = uint8_t(kKind_Edge);
            jump.charge = 1.0f;
            SetState(1, kAttach_Jump);
            CopyAttachJumpData(*reinterpret_cast<AttachJumpData*>(StateData(1)), jump);
            return false;
        }

        components::AnimComponent* anim = AnimOf(this);
        const int sub = GetState(3);
        switch (sub) {
        case kEdgeSub_Grab:
            if (FramesInState(3) == 0) {
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kEdgeHangClips[kEdgeSub_Grab], 0, false, -1, 0);
                if (arms && g_characterEdgeGrabIKEnable) {
                    arms->AddArmUser(0);
                    arms->AddArmUser(1);
                    arms->SetArmValue(0, 1.0f, false);
                    arms->SetArmValue(1, 1.0f, false);
                    edge->flags |= kEdge_ArmIK;
                }
            }
            if (anim->IsDone(0, false)) {
                SetState(3, kEdgeSub_Idle);
                return false;
            }
            break;
        case kEdgeSub_Idle:
            if (target) {
                SetState(3, kEdgeSub_TurnOut);
                return false;
            }
            if (FramesInState(3) == 0)
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kEdgeHangClips[kEdgeSub_Idle], 0, true, -1, 0);
            break;
        case kEdgeSub_Target:
            if (FramesInState(3) == 0)
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kEdgeHangClips[kEdgeSub_Target], 0, true, -1, 0);
            if (!target) {
                SetState(3, kEdgeSub_TurnBack);
                return false;
            }
            break;
        case kEdgeSub_TurnOut:
        case kEdgeSub_TurnBack:
            if (FramesInState(3) == 0) {
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kEdgeHangClips[sub], 0, false, -1, 0);
                ape::QuatFromMatrix34(edge->startRotation, transform);
                edge->startPosition = transform.translation;
                SetTimeInState(1, 0.0f);
                if (sub == kEdgeSub_TurnOut && (classBits & kClass_Player)) {
                    GameCamera* camera = g_game->camera;
                    camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
                    if (top && top->GetType() == camera::kCamMode_Default) {
                        edge->camera = static_cast<camera::DefaultCameraMode*>(top);
                        edge->camera->SetSecondaryTarget(target);
                    }
                }
            }
            if (anim->IsDone(0, false)) {
                SetState(3, sub == kEdgeSub_TurnOut ? kEdgeSub_Target : kEdgeSub_Idle);
                return false;
            }
            break;
        default:
            break;
        }
        edge->flags = (edge->flags & ~kEdge_FacingOut) | (GetState(3) >= kEdgeSub_TurnOut ? kEdge_FacingOut : 0u);
    } else if (step == kEdge_ClimbUp) {
        components::AnimComponent* anim = AnimOf(this);
        if (FramesInState(2) == 0)
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_EdgeClimbUp, 0, false, -1, 0);
        const float timeMax = g_characterEdgeGrabExitTimeMax;
        if (anim->IsDone(0, false) || (timeMax >= 0.0f && TimeInState(2) >= timeMax)) {
            physics->SetMovementMode(components::kPhysMode_Ground);
            const float* k = g_characterEdgeGrabExitImpulse.Get();
            physics->SetSteering(RotateByMatrix({k[0], k[1], k[2], 0.0f}, frame), true);
            SetState(0, 0);
            auto* move = reinterpret_cast<GroundMoveData*>(StateData(0));
            move->moveFlags2 |= kMove2_EdgeClimbUp | kMove2_LandMove;
            return false;
        }
        const float* exit = g_characterEdgeGrabExitOffset.Get();
        ApproachWithProfile3(TimeInState(2), edge->offset, ape::world::kWorldZero, {exit[0], exit[1], exit[2], 0.0f},
                             ProfileOf(g_characterEdgeGrabInterpParams), nullptr);
    }

    // Ease from where the hang started into the hang frame.
    const ape::Vec3 shift = RotateByMatrix(edge->offset, frame);
    hand = {hand.x + shift.x, hand.y + shift.y, hand.z + shift.z, 0.0f};
    const float blend =
        ApproachWithProfile(0.0f, 1.0f, TimeInState(1), ProfileOf(g_characterEdgeGrabInterpParams), nullptr);
    if (edge->flags & kEdge_FacingOut) {
        frame.zAxis = Scaled(frame.zAxis, -1.0f);
        frame.xAxis = Scaled(frame.xAxis, -1.0f);
    }
    ape::Quat wanted, rotation;
    ape::QuatFromMatrix34(wanted, frame);
    ape::QuatSlerp(rotation, edge->startRotation, wanted, blend);
    ape::Matrix34 placed;
    ape::Matrix34FromQuat(placed, rotation, ape::world::kWorldZero);
    ape::Vec3Lerp(blend, placed.translation, edge->startPosition, hand);
    ape::Matrix34NormalizeAxes(placed);
    physics->field_60 = placed;
    return true;
}

namespace {

// Layer 1 data of the crawl space (ground step 10).
struct CrawlData {
    ape::Vec3 entryPosition;                 // +0x00 spline origin at the character's height
    float turnRate;                          // +0x10 degrees per second (eased by Crawl.Accel x)
    float speed;                             // +0x14 forward speed (eased by Crawl.Accel y)
    ape::world::ApeSplineInstance* spline;   // +0x18 entry spline
    float t;                                 // +0x1C entry point on it
    float savedRadius;                       // +0x20 the body object's bounding radius before crawling
    uint8_t mode;                            // +0x24 kCrawlMode_*
    uint8_t flags;                           // +0x25 kCrawl_*
};
constexpr uint8_t kCrawlMode_Tangent = 0x10;   // the entry frame follows the spline's tangent
constexpr uint8_t kCrawl_EntryClip = 0x80;     // the entry clip plays before crawling
enum CrawlStep : int { kCrawl_Enter = 0, kCrawl_Begin = 1, kCrawl_Move = 2, kCrawl_Leave = 3 };
// Layer 3 movement kinds; the loop clips are at 0x00ACADE4.
enum CrawlMove : int { kCrawlMove_Idle = 0, kCrawlMove_Forward = 1, kCrawlMove_TurnLeft = 2, kCrawlMove_TurnRight = 3,
                       kCrawlMove_Back = 4, kCrawlMove_Attack = 5 };
constexpr uint32_t kCrawlMoveClips[5] = {0x4E9BF10Cu, 0x67EB920Eu, 0x67EB9214u, 0x67EB921Au, 0x67EB920Au};
constexpr uint32_t kClip_CrawlEnter = 0x85763A0Au;
constexpr uint64_t kClass_Crawling = 0x10;
constexpr uint32_t kMove2_Crawl = 0x80000000u;    // NOTE: set every crawling frame
constexpr int kAbility_CrawlAttack = 15;
constexpr uint32_t kAction_CrawlAttack = 4;
constexpr uint32_t kChildPart_KeptWhileCrawling = 0x03D69F9Cu;   // NOTE: the one attached part left visible
// Materials of the body left visible by the crawl camera (TOC 0x00F649B4).
const char* const kCrawlVisibleMaterials[11] = {"Mat_%s_ArmL",  "Mat_%s_ArmR",   "Mat_%s_ArmMetalL", "Mat_%s_ArmMetalR",
                                                "Mat_%s_HandL", "Mat_%s_HandR",  "Mat_%s_Crook",     "Mat_%s_Weapon",
                                                "Mat_%s_Gun",   "Mat_%s_GunShiny", "Mat_%sWatch"};
const ape::Vec3 kCrawlUp = {0.0f, 1.0f, 0.0f, 0.0f};          // 0x01164B60
const ape::Vec3 kCrawlCameraAxis = {1.0f, 0.0f, 0.0f, 0.0f};  // 0x01164B50

// The crawl camera's view: the character's frame moved to Camera.Crawl.Offset
// and tipped by Camera.Crawl.CameraAngle about its x axis.
ape::Matrix34 CrawlCameraView(const ape::Matrix34& frame)
{
    ape::Matrix34 view = frame;
    const float* offset = objects::g_cameraCrawlCameraOffset.Get();
    ape::Matrix34TransformPoint(view.translation, {offset[0], offset[1], offset[2], 0.0f}, frame);
    ape::Matrix34 tip;
    ape::MatrixAxisAngle(objects::g_cameraCrawlCameraAngle * kDegToRad, tip, kCrawlCameraAxis);
    tip.translation = ape::world::kWorldZero;
    ape::Matrix34PreMultiply(view, tip);
    return view;
}

// Calls `fn` with every material of every LOD of a geometry instance.
template <typename Fn> void ForEachGeomMaterial(ape::world::ApeObj* object, Fn fn)
{
    auto* geom = static_cast<ape::world::ApeGeomDef*>(object->GetDef());
    for (int lod = 0; lod < geom->m_lodCount; ++lod)
        for (int i = 0; i < geom->GetLodMeshCount(lod); ++i)
            fn(geom->GetLodMaterial(lod, i));
}

// The attached children of an entity.
// @func 0x0074CAE0 EntityChildCount
uint32_t EntityChildCount(const Entity* e) { return e->children ? e->children->Count() : 0u; }
// @func 0x0074CAFC EntityChildAt
EntityChildLink& EntityChildAt(Entity* e, uint32_t index) { return (*e->children)[index]; }

} // namespace

// Crawling through a crawl space (ground step 10), entered at a point of a
// spline (layer 1 data). Steps (layer 2):
//  0 line up: the character is put at the spline point (or, in tangent mode,
//    kept where it is with the frame along the tangent), stopped, the
//    movement mode off; the entry clip may play first;
//  1 begin: the crawl body and mode go on, the crawl camera is pushed
//    (Camera.Crawl.Offset / CameraAngle), queued scripts end, attached parts
//    are hidden and only the arm/hand/weapon materials stay drawn
//    (Mat_<name>_ArmL ...); the body object gets Crawl.ObjBRadius;
//  2 crawl: interactions in reach (the climb grab), the crawl attack
//    ("<name>_Attack_Crawl"), else the stick picks the movement within
//    Crawl.MoveAngleFwd / MoveAngleBack (sideways turns on the spot); turn
//    rate and speed ease by Crawl.Accel; the loop clips play at the speed's
//    share; the camera follows;
//  3 leave: back to the ground state.
// Leaving (layers 0/1) puts everything back.
// @func 0x001415F0 Character::HandleState18
bool Character::HandleState18(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using namespace objects;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    CombatComponent* combat = CombatOf(this);
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const auto* characterDef = static_cast<const CharacterDef*>(def);
    const MoveSettingsBlock& tuning = characterDef->move;
    auto* move = reinterpret_cast<GroundMoveData*>(StateData(0));
    auto* crawl = reinterpret_cast<CrawlData*>(StateData(1));
    ape::world::ApeObj* body = object;
    const bool bodyIsGeom = body && body->GetType() == ape::world::kObjType_GeomInstance;

    auto setShooting = [&](bool on) {
        if (auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this))) {
            shooting->canAim = on;
            shooting->hideReticle = on;
            shooting->canAttack = on;
        }
    };
    auto dropCamera = [&]() {
        if (!crawlCamera)
            return;
        if (GameCamera* camera = g_game->camera) {
            camera->RemoveMode(-1.0f, reinterpret_cast<camera::CameraMode*>(crawlCamera));
            delete reinterpret_cast<camera::CameraMode*>(crawlCamera);
            crawlCamera = nullptr;
        }
    };
    // The entry frame: the spline's frame at the entry point, or along its
    // tangent through `position` in tangent mode.
    auto entryFrame = [&](const ape::Vec3& position) {
        ape::Matrix34 frame = crawl->spline->GetWorld();
        crawl->spline->EvaluatePosition(crawl->t, frame.translation, false);
        if (crawl->mode == kCrawlMode_Tangent) {
            crawl->spline->EvaluateTangent(crawl->t, frame.xAxis, false);
            ape::Vec3Cross(frame.zAxis, frame.xAxis, kCrawlUp);
            ape::Vec3Cross(frame.yAxis, frame.zAxis, frame.xAxis);
            frame.translation = position;
            ape::Matrix34NormalizeAxes(frame);
        }
        return frame;
    };

    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer <= 1)
            setShooting(false);
        return true;
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1)
            return true;
        if (bodyIsGeom)
            ForEachGeomMaterial(body, [](agl::AglMaterial* m) { m->SetFlag20(true); });
        if (crawl->savedRadius != 0.0f)
            body->SetBoundingRadius(crawl->savedRadius);
        for (uint32_t i = 0; i < EntityChildCount(this); ++i)
            if (Entity* child = EntityChildAt(this, i).child)
                child->SetVisible(true, true, true, true);
        SetClassBit(kClass_Crawling, false);
        dropCamera();
        physics->SetMovementMode(components::kPhysMode_Ground);
        if (combat && combat->IsAttacking())
            combat->ResetState();
        setShooting(true);
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;
    const float dt = msg.dt;

    SetClassBit(kClass_Crawling, true);
    const int step = GetState(2);
    if (step == kCrawl_Enter) {
        if (FramesInState(2) == 0) {
            if (combat)
                combat->ResetState();
            const ape::Matrix34& origin = crawl->spline->GetWorld();
            const ape::Matrix34 frame = entryFrame(transform.translation);
            crawl->entryPosition = {origin.translation.x, transform.translation.y, origin.translation.z, 0.0f};
            physics->SetVelocity(ape::world::kWorldZero, 0.0f);
            physics->SetMovementMode(components::kPhysMode_None);
            physics->velocity = ape::world::kWorldZero;
            SetTransform(frame);
            move->moveDir = frame.zAxis;
            move->faceDir = move->moveDir;
            if (crawl->flags & kCrawl_EntryClip)
                AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_CrawlEnter, 0, false, -1, 0);
        }
        if ((crawl->flags & kCrawl_EntryClip) && !AnimOf(this)->IsDone(0, false))
            return true;
        SetState(2, kCrawl_Begin);
        return false;
    }
    if (step == kCrawl_Begin) {
        physics->SetBodyEnabled(true);
        physics->SetMovementMode(components::kPhysMode_Crawl);
        SetTransform(entryFrame(crawl->entryPosition));
        physics->SetVelocity(ape::world::kWorldZero, 0.0f);

        if (GameCamera* camera = g_game->camera) {
            dropCamera();
            crawlCamera = new camera::CrawlCameraMode(camera, CrawlCameraView(transform), this);
            camera->PushMode(-1.0f, crawlCamera, false);
        }
        EndQueuedScripts();
        for (uint32_t i = 0; i < EntityChildCount(this); ++i) {
            EntityChildLink& link = EntityChildAt(this, i);
            if (link.child && link.partName != kChildPart_KeptWhileCrawling)
                link.child->SetVisible(false, true, true, true);
        }
        if (bodyIsGeom) {
            // Only the materials named after the body (the part after the
            // first '_' of its definition name, else the character's name)
            // stay drawn.
            const char* name = characterDef->name;
            if (const char* defName = body->GetDef()->GetName())
                if (const char* under = std::strchr(defName, '_'))
                    name = under + 1;
            uint32_t visible[11];
            for (int i = 0; i < 11; ++i)
                visible[i] = ape::HashNameNoCase(ape::TempFormat(kCrawlVisibleMaterials[i], name));
            ForEachGeomMaterial(body, [&](agl::AglMaterial* m) {
                m->SetFlag20(std::find(std::begin(visible), std::end(visible), m->nameHash) != std::end(visible));
            });
            crawl->savedRadius = body->GetWorldBounds().w;
            body->SetBoundingRadius(g_characterMoveGroundCrawlObjBRadius);
        }
        SetState(2, kCrawl_Move);
        return false;
    }
    if (step == kCrawl_Leave) {
        SetState(1, 0);
        return false;
    }
    if (step != kCrawl_Move)
        return true;

    // Interactions in reach.
    auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194());
    if (AbilityUsable(kAbility_WallClimb) && input->WentDown(kAction_ClimbGrab) && targeting) {
        ape::Matrix34 userFrame;
        ape::Matrix34FromRotationTranslation(userFrame, transform, GetAimPoint());
        for (Entity* cand = targeting->NextTarget(kTargets_Climbable, nullptr); cand;
             cand = targeting->NextTarget(kTargets_Climbable, cand)) {
            if (EntityComponent* items = EntityComponent12(cand)) {
                const auto* view = reinterpret_cast<const ItemComponentView*>(items);
                if (view->used < view->capacity && view->field_10)
                    continue;
            }
            auto* interaction = static_cast<InteractionComponent*>(EntityInteraction(cand));
            if (!interaction->CanInteract(userFrame, GetComponent00()))
                continue;
            if (classBits & kClass_Player)
                ShowCharacterHint();
            if (interaction->Offer(this))
                return true;
        }
    }

    // The crawl attack.
    float wanted[2] = {0.0f, 0.0f};   // turn rate, speed (0x01164AFC)
    if (combat) {
        uint32_t& request = *static_cast<uint32_t*>(combat->DataBlockA());
        components::CombatAttack* attack = nullptr;
        if (AbilityUsable(kAbility_CrawlAttack) && input->WentDown(kAction_CrawlAttack))
            attack = components::FindCombatAttack(
                ape::HashNameNoCase(ape::TempFormat("%s_Attack_Crawl", characterDef->name)), false);
        if (attack) {
            combat->queuedAttack = attack;
            request = (request & 0x03FFFFFFu) | (1u << 29) | (1u << 26);
        } else {
            request &= 0x03FFFFFFu;
        }
    }

    int kind = kCrawlMove_Idle;
    if (combat && combat->IsAttacking()) {
        kind = kCrawlMove_Attack;
    } else if (input->magnitude >= g_characterMoveGroundCrawlJoyMin) {
        ape::Vec3 local{};
        ape::Matrix34InvRotateVector(local, input->move, transform);
        const float angle = crt::ATan2F(local.x, local.z);
        float turn;
        if (std::fabs(angle) <= g_characterMoveGroundCrawlMoveAngleFwd * kDegToRad) {
            kind = kCrawlMove_Forward;
            wanted[1] = input->magnitude * tuning.groundCrawlSpeedmaxDefault;
            turn = angle * g_characterMoveGroundCrawlAngleScalarFwd;
        } else if (std::fabs(angle) >= kPi - g_characterMoveGroundCrawlMoveAngleBack * kDegToRad) {
            kind = kCrawlMove_Back;
            wanted[1] = input->magnitude * tuning.groundCrawlSpeedmaxDefault;
            turn = 0.0f;
        } else {
            kind = angle < 0.0f ? kCrawlMove_TurnRight : kCrawlMove_TurnLeft;
            turn = angle;
        }
        if (dt >= 1e-5f) {
            const float limit = input->magnitude * tuning.groundCrawlTurnMaxDefault;
            wanted[0] = std::clamp(turn * input->magnitude * 57.29578f / dt, -limit, limit);
        }
        move->moveDir = input->move;
        move->faceDir = input->move;
    }

    // Ease the turn rate and the speed.
    float* current[2] = {&crawl->turnRate, &crawl->speed};
    const float* accel = g_characterMoveGroundCrawlAccel.Get();
    for (int i = 0; i < 2; ++i) {
        float delta = wanted[i] - *current[i];
        const float most = accel[i] * dt;
        if (std::fabs(delta) > most)
            delta = delta * most / std::fabs(delta);
        *current[i] += delta;
    }
    physics->velocity = Scaled(input->move, crawl->speed);
    ape::Matrix34 turned = transform;
    ape::Matrix34 yaw;
    ape::Matrix34RotationY(crawl->turnRate * kDegToRad * dt, yaw);
    ape::Matrix34PreMultiply(turned, yaw);
    ape::Quat facing;
    ape::QuatFromMatrix34(facing, turned);
    physics->field_50 = {facing.x, facing.y, facing.z, facing.w};   // the target rotation
    move->moveFlags2 |= kMove2_Crawl;

    if (GetState(3) != kind)
        SetState(3, kind);
    components::AnimComponent* anim = AnimOf(this);
    const int sub = GetState(3);
    if (FramesInState(3) == 0 && sub < 5 && kCrawlMoveClips[sub])
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kCrawlMoveClips[sub], 0, true, -1, 0);
    if (sub == kCrawlMove_Forward || sub == kCrawlMove_Back)
        anim->SetLayerSpeed(crawl->speed / tuning.groundCrawlSpeedmaxDefault, 0);
    else if (sub == kCrawlMove_TurnLeft || sub == kCrawlMove_TurnRight)
        anim->SetLayerSpeed(std::fabs(crawl->turnRate) / tuning.groundCrawlTurnMaxDefault, 0);

    if (crawlCamera && reinterpret_cast<camera::CameraMode*>(crawlCamera)->GetType() == camera::kCamMode_Crawl)
        crawlCamera->transform = CrawlCameraView(transform);
    return true;
}

namespace {

// Layer 1 data of the pick up (ground step 11).
struct PickUpData {
    ape::Quat startRotation;    // +0x00 the character's (turning) or the target's (lifting) rotation at the start
    ape::Vec3 startOffset;      // +0x10 lift: offset from the arc at the start (zero)
    ape::Quat endRotation;      // +0x20 rotation turned / lifted to
    ape::Vec3 endOffset;        // +0x30 lift: offset from the hand at the end (props: centred on the hand)
    ape::Vec3 startPosition;    // +0x40 lift: where the target was
    Entity* target;             // +0x50 counted: the entity picked up
    uint32_t savedRenderId;     // +0x54 the target's render id before it was taken
    uint32_t flags;             // +0x58 kPickUp_*
};
constexpr uint32_t kPickUp_Variant = 0x80000000u;   // ability 98: the second set of clips
enum PickUpStep : int { kPickUp_Turn = 0, kPickUp_Lift = 1, kPickUp_Attach = 2 };
constexpr uint32_t kPickUpTurnClips[2] = {0xAA949B3Du, 0xEBAD470Bu};   // 0x00ACAE10
constexpr uint32_t kClip_PickUpLift = 0xBAEA4FEDu;
constexpr uint32_t kClip_PickUpAttach = 0x913A90F8u;
constexpr int kAbility_PickUpVariant = 98;
constexpr uint64_t kClass_BeingPickedUp = 0x20000;   // on the target while it is taken
constexpr uint32_t kMsg_PickedUp = 0x0E85C14Bu;      // posted to the target when it leaves the ground
constexpr uint32_t kTypeBit_PickUpProp = 5;          // TargetableCBase
constexpr uint32_t kTypeBit_PickUpCharacter = 3;
constexpr int kImpact_Carried = 1;
const ape::Vec3 kPickUpUp = {0.0f, 1.0f, 0.0f, 0.0f};     // 0x01164B60
const ape::Vec3 kPickUpOnes = {1.0f, 1.0f, 1.0f, 0.0f};   // 0x01164B30

// Ease in and out over the clip: 0.5 (1 - cos(pi p)).
float PickUpEase(float progress) { return (ape::FastCos(kPi - progress * kPi) + 1.0f) * 0.5f; }

} // namespace

// Picking up an entity (ground step 11, target in the layer 1 data).
// Steps (layer 2):
//  0 turn: the character turns to face the target over the turn clip;
//  1 lift: the target is taken from whatever held it (receptacle or
//    parent), takes the character's render id, a prop without mass gets one
//    from its volume (Throw.ItemDensity, at least 1) and the carried
//    gravity (Carry.ObjGravityScalar), it is marked carried and told it was
//    picked up; it then follows a Bezier arc (Carry.ArcHeight) from where it
//    was to the carry bone, turning into the carried rotation (props:
//    centred on the hand plus Carry.TargetOffset; characters: turned by
//    Carry.TargetRotation);
//  2 attach: it becomes the carried entity at its place relative to the
//    bone (characters at the carry offset), then the attach clip ends the
//    step.
// Leaving before the attach gives the target back (render id, holder,
// dropped with the carry damage velocity).
// @func 0x00142BA0 Character::HandleState19
bool Character::HandleState19(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using namespace objects;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const MoveSettingsBlock& tuning = static_cast<const CharacterDef*>(def)->move;
    auto* move = reinterpret_cast<GroundMoveData*>(StateData(0));
    auto* data = reinterpret_cast<PickUpData*>(StateData(1));

    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1 || !data->target)
            return true;
        Entity* target = data->target;
        target->SetClassBit(kClass_BeingPickedUp, false);
        if (GetState(2) > kPickUp_Turn) {
            target->SetRenderId(data->savedRenderId);
            if (target->HasTypeBit(kTypeBit_PickUpProp))
                static_cast<TargetableCBase*>(target)->thrower = nullptr;
            if (target->listener)
                ListenerOnDropped(target->listener, tuning.carryDamageVelocity);
        }
        target->Release(false);
        data->target = nullptr;
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    // Still running: the facing bits are left to the step.
    auto running = [&]() {
        SetClassBit(kClass_FaceTarget | kClass_CombatStance, false);
        return true;
    };

    if (data->target && !data->target->IsAlive()) {
        SetState(1, 0);
        return false;
    }
    components::AnimComponent* anim = AnimOf(this);
    const int step = GetState(2);

    if (step == kPickUp_Turn) {
        if (FramesInState(2) == 0) {
            data->flags = (data->flags & ~kPickUp_Variant) | (AbilityUsable(kAbility_PickUpVariant) ? kPickUp_Variant : 0u);
            if (CombatComponent* combat = CombatOf(this))
                combat->ResetState();
            if (Entity* target = data->target) {
                target->AddRef();
                target->SetClassBit(kClass_BeingPickedUp, true);
                ape::QuatFromMatrix34(data->startRotation, transform);
                ape::Matrix34 facing = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
                const ape::Vec3& p = target->transform.translation;
                facing.zAxis = Normalized({p.x - transform.translation.x, 0.0f, p.z - transform.translation.z, 0.0f});
                facing.xAxis = Cross3(facing.yAxis, facing.zAxis);
                ape::Matrix34NormalizeAxes(facing);
                ape::QuatFromMatrix34(data->endRotation, facing);
            }
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kPickUpTurnClips[(data->flags & kPickUp_Variant) ? 1 : 0], 0, false,
                           -1, 0);
        }
        if (data->target) {
            ape::Quat rotation;
            ape::QuatSlerp(rotation, data->startRotation, data->endRotation, PickUpEase(anim->Progress(0)));
            ape::Matrix34 frame;
            ape::Matrix34FromQuat(frame, rotation, transform.translation);
            ape::Matrix34NormalizeAxes(frame);
            physics->field_50 = {rotation.x, rotation.y, rotation.z, rotation.w};
            move->moveDir = frame.zAxis;
        }
        if (!anim->IsDone(0, false))
            return running();
        SetState(data->target ? 2 : 1, data->target ? kPickUp_Lift : 0);
        return false;
    }

    if (step == kPickUp_Lift) {
        Entity* target = data->target;
        if (FramesInState(2) == 0) {
            if (Entity* holder = target->attachParent) {
                auto* slots = static_cast<components::ReceptacleComponent*>(EntityCarry(holder));
                if (slots && slots->Holds(target))
                    slots->Remove(target);
                else
                    holder->DetachChild(target);
            }
            data->savedRenderId = target->GetRenderId();
            target->SetRenderId(GetRenderId());
            if (target->HasTypeBit(kTypeBit_PickUpProp)) {
                auto* prop = static_cast<TargetableCBase*>(target);
                if (prop->Mass() == 0.0f) {
                    const ape::Aabb box = target->GetBounds(false);
                    const float volume = (box.max.x - box.min.x) * (box.max.y - box.min.y) * (box.max.z - box.min.z);
                    prop->SetMass(std::max(volume * g_characterMoveGroundThrowItemDensity, 1.0f));
                    target->Detached(g_characterCarryObjGravityScalar);
                }
                target->SetBusyFlag(true);
                prop->SetImpactMode(kImpact_Carried);
                prop->thrower = this;
            }
            sly::PostGameMessage(this, target, kMsg_PickedUp, 0, true);
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PickUpLift, 0, false, -1, 0);

            data->startPosition = target->transform.translation;
            ape::QuatFromMatrix34(data->startRotation, target->transform);
            ape::Matrix34 carried = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
            if (target->HasTypeBit(kTypeBit_PickUpCharacter)) {
                const float* r = g_characterCarryTargetRotation.Get();
                ape::Quat q;
                ape::QuatFromEuler(r[0] * kDegToRad, r[1] * kDegToRad, r[2] * kDegToRad, q);
                ape::Matrix34FromQuat(carried, q, ape::world::kWorldZero);
            }
            ape::Matrix34 frame = transform;
            ape::Matrix34PreMultiply(frame, carried);
            ape::QuatFromMatrix34(data->endRotation, frame);
            data->startOffset = ape::world::kWorldZero;
            data->endOffset = ape::world::kWorldZero;
            if (!target->HasTypeBit(kTypeBit_PickUpCharacter)) {
                // Props are held by their centre, resting on the hand.
                ape::Aabb box;
                target->def->GetBounds(box);
                ape::world::ApeObj* object = target->object;
                ape::AabbScale(box, object ? object->GetScale() : kPickUpOnes);
                ape::Vec3 center{};
                ape::AabbCenter(box, center);
                center = RotateByMatrix(center, frame);
                ape::AabbTransformInPlace(box, frame);
                data->endOffset = {-center.x, (box.max.y - box.min.y) * 0.5f - center.y, -center.z, 0.0f};
                ape::Matrix34InvRotateVectorInPlace(data->endOffset, frame);
                const float* offset = g_characterCarryTargetOffset.Get();
                data->endOffset = {data->endOffset.x + offset[0], data->endOffset.y + offset[1],
                                   data->endOffset.z + offset[2], 0.0f};
            }
        }

        // Along the arc from where it was up to the carry bone.
        const ape::Matrix34 hand = BoneTransformByName(tuning.carryAttachBone, true, true);
        const ape::Vec3& p3 = hand.translation;
        const ape::Vec3 lift = Scaled(kPickUpUp, g_characterCarryArcHeight);
        const ape::Vec3& p0 = data->startPosition;
        const ape::Vec3 p1 = {p0.x, p3.y + lift.y, p0.z, 0.0f};
        const ape::Vec3 p2 = {p3.x + lift.x, p3.y + lift.y, p3.z + lift.z, 0.0f};
        const float u = anim->Progress(0);
        const float v = 1.0f - u;
        const float b0 = v * v * v, b1 = 3.0f * v * v * u, b2 = 3.0f * v * u * u, b3 = u * u * u;
        const ape::Vec3 arc = {b0 * p0.x + b1 * p1.x + b2 * p2.x + b3 * p3.x, b0 * p0.y + b1 * p1.y + b2 * p2.y + b3 * p3.y,
                               b0 * p0.z + b1 * p1.z + b2 * p2.z + b3 * p3.z, 0.0f};
        const float s = PickUpEase(u);
        ape::Quat rotation;
        ape::QuatSlerp(rotation, data->startRotation, data->endRotation, s);
        const ape::Vec3 local = {data->startOffset.x + (data->endOffset.x - data->startOffset.x) * s,
                                 data->startOffset.y + (data->endOffset.y - data->startOffset.y) * s,
                                 data->startOffset.z + (data->endOffset.z - data->startOffset.z) * s, 0.0f};
        const ape::Vec3 offset = RotateByMatrix(local, transform);
        ape::Matrix34 placed;
        ape::Matrix34FromQuat(placed, rotation, {arc.x + offset.x, arc.y + offset.y, arc.z + offset.z, 0.0f});
        ape::Matrix34NormalizeAxes(placed);
        target->SetTransform(placed);
        if (!anim->IsDone(0, false))
            return running();
        SetState(2, GetState(2) + 1);
        return false;
    }

    if (step == kPickUp_Attach) {
        if (FramesInState(2) == 0) {
            // Carried where it is now relative to the carry bone.
            Entity* target = data->target;
            const ape::Matrix34 hand = BoneTransformByName(tuning.carryAttachBone, true, true);
            ape::Matrix34 toHand;
            ape::Matrix34InverseRigid(toHand, hand);
            ape::Matrix34 relative = target->transform;
            ape::Matrix34PostMultiply(relative, toHand);
            ape::Quat rotation;
            ape::QuatFromMatrix34(rotation, relative);
            ape::Vec3 offset = relative.translation;
            if (target && target->HasTypeBit(kTypeBit_PickUpCharacter))
                offset = tuning.carryAttachOffset;
            const ape::Vec4 rot = {rotation.x, rotation.y, rotation.z, rotation.w};
            SetCarried(target, &tuning.carryAttachBone, &offset, &rot, true);
            target->SetClassBit(kClass_BeingPickedUp, false);
            target->Release(false);
            data->target = nullptr;
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PickUpAttach, 0, false, -1, 0);
        }
        if (!anim->IsDone(0, false))
            return running();
        SetState(1, 0);
        return false;
    }
    return running();
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {

const ape::Vec3 kPounceUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

// Rotation of `m` with its rows replaced by `frame`'s and the translation at `at`.
ape::Matrix34 FrameAt(const ape::Matrix34& frame, const ape::Vec3& at)
{
    ape::Matrix34 out;
    ape::Matrix34FromRotationTranslation(out, frame, at);
    return out;
}

// `world` expressed in the space of `parent` (rigid frames).
ape::Matrix34 LocalTo(const ape::Matrix34& parent, const ape::Matrix34& world)
{
    auto toLocal = [&](const ape::Vec3& v) {
        return ape::Vec3{Dot3(v, parent.xAxis), Dot3(v, parent.yAxis), Dot3(v, parent.zAxis), 0.0f};
    };
    ape::Matrix34 out;
    out.xAxis = toLocal(world.xAxis);
    out.yAxis = toLocal(world.yAxis);
    out.zAxis = toLocal(world.zAxis);
    out.translation = toLocal(Sub3(world.translation, parent.translation));
    return out;
}

// The four control points of the pounce arc from `from` (in `frame`) to the
// target's aim point raised by Pounce.TargetOffsetY: the controls are
// Pounce.SrcCtrlPt / TgtCtrlPt in the frame.
struct PounceArc {
    ape::Vec3 start, startControl, end, endControl;
    ape::Matrix34 frame;
};

PounceArc BuildPounceArc(const Character* c, Entity* target, const ape::Vec3& from)
{
    PounceArc arc;
    arc.frame = c->transform;
    arc.frame.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    // NOTE: the console only rebuilds an upright frame toward the target when
    // the target lies above the character; otherwise the character's frame is kept.
    const ape::Vec3 toTarget = Sub3(target->GetAimPoint(), c->transform.translation);
    if (Dot3(toTarget, kPounceUp) > 1e-05f) {
        arc.frame.xAxis = Normalized(Cross3(kPounceUp, toTarget));
        arc.frame.yAxis = kPounceUp;
        arc.frame.zAxis = Cross3(arc.frame.xAxis, kPounceUp);
    }
    ape::Vec3 aim = target->GetAimPoint();
    aim.y += objects::g_characterPounceTargetOffsetY.Get();
    const float* src = objects::g_characterPounceSrcCtrlPt.Get();
    const float* tgt = objects::g_characterPounceTgtCtrlPt.Get();
    arc.start = from;
    arc.startControl = Add3(from, RotateByMatrix({src[0], src[1], src[2], 0.0f}, arc.frame));
    arc.end = aim;
    arc.endControl = Add3(aim, RotateByMatrix({tgt[0], tgt[1], tgt[2], 0.0f}, arc.frame));
    return arc;
}

ape::Vec3 PouncePoint(const PounceArc& arc, float t)
{
    ape::Vec3 p{};
    levels::EvalBezier(t, p, arc.start, arc.startControl, arc.end, arc.endControl);
    return p;
}

// First hit of the ray that belongs to an entity other than `target`.
bool PounceRayBlocked(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, const Entity* target)
{
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(from, to, hits, 8, filterInfo);
    for (int i = 0; i < count; ++i)
        if (hits[i].entity)
            return hits[i].entity != target;   // level geometry does not block
    return false;
}

constexpr int kPounceArcChecks = 5;
constexpr float kPounceArcRaise = 0.4f;

} // namespace

// @func 0x00146B90 Character::UpdatePounceArc
// Bends the aim arc object along the pounce path to `target`: the root at
// the character, each bone at the next of numBones even steps of the Bezier,
// keeping the root's x axis, each bone relative to the one before.
void Character::UpdatePounceArc(Entity* target)
{
    if (!target || !aimArcObject)
        return;
    const PounceArc arc = BuildPounceArc(this, target, transform.translation);
    ape::world::ApeSkeleton* skeleton = aimArcObject->GetSkeleton();
    if (!skeleton || skeleton->numBones <= 1)
        return;
    const uint32_t count = skeleton->numBones;
    if (objects::g_characterPounceDebug.Get() & 1) {
        static const uint8_t kColor[4] = {0xFF, 0xFF, 0x00, 0xFF};
        levels::DebugDrawQuad(arc.start, arc.startControl, arc.end, arc.endControl, kColor, true, kColor, count);
    }
    ape::Matrix34 frame = FrameAt(arc.frame, arc.start);
    aimArcObject->SetLocal(frame);
    aimArcObject->MarkDirty();

    ape::Vec3 previous = PouncePoint(arc, 0.0f);
    for (uint32_t i = 1; i <= count; ++i) {
        const ape::Vec3 point = PouncePoint(arc, float(i) / float(count));
        const ape::Vec3 step = Sub3(point, previous);
        ape::Matrix34 next = frame;
        if (Dot3(step, step) > 1e-05f) {
            next.yAxis = Normalized(Cross3(step, frame.xAxis));
            next.zAxis = Cross3(frame.xAxis, next.yAxis);
        }
        next.translation = point;
        *skeleton->bones[i - 1].local = LocalTo(frame, next);
        frame = next;
        previous = point;
    }
    skeleton->flags |= ape::world::kSkelFlag_Dirty;
    aimArcObject->MarkDirty();
}

// @func 0x001475B8 Character::IsPounceArcClear
// Whether a pounce on `target` is unobstructed: the camera must see the
// target, and five straight pieces of the pounce arc (from 0.4 above the
// character) must not hit any other entity.
bool Character::IsPounceArcClear(Entity* target)
{
    if (!target)
        return false;
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    if (!physics || !physics->body)
        return false;
    ape::Vec3 from = transform.translation;
    from.y += kPounceArcRaise;
    const PounceArc arc = BuildPounceArc(this, target, from);
    bool blocked = false;
    if (GameCamera* camera = g_game->camera)
        blocked = PounceRayBlocked(camera->transform.translation, target->GetAimPoint(), physics->filterInfo, target);
    ape::Vec3 previous = PouncePoint(arc, 0.0f);
    for (int i = 1; i <= kPounceArcChecks && !blocked; ++i) {
        const ape::Vec3 point = PouncePoint(arc, float(i) / float(kPounceArcChecks));
        blocked = PounceRayBlocked(previous, point, physics->filterInfo, target);
        previous = point;
    }
    return !blocked;
}

namespace {

// Layer 1 data of play dead.
struct PlayDeadData {
    uint32_t field_00;          // +0x00 NOTE: cleared on entry, not read here
    uint32_t flags;             // +0x04 kPlayDead_*
    Entity* pounceTarget;       // +0x08 counted
    ape::ApeAnimScriptInstance* script;   // +0x0C "<prefix>_PlaydeadLifetime"
    float turnRate;             // +0x10 degrees per second
    float speed;                // +0x14
};
constexpr uint32_t kPlayDead_CrouchHeld = 0x80000000u;
constexpr uint32_t kPlayDead_StickHeld = 0x40000000u;   // stick held since entry
enum PlayDeadStep : int { kPD_Drop = 0, kPD_Idle = 1, kPD_Forward = 2, kPD_Right = 3, kPD_Left = 4,
                          kPD_Back = 5, kPD_GetUp = 6, kPD_Pounce = 7 };
const uint32_t kPlayDeadClips[6] = {0, 0xD702F21Bu, 0x976FC35Fu, 0x976FC365u, 0x976FC36Bu, 0x976FC35Bu};
const uint32_t kPlayDeadScriptStates[6] = {0x04296E4Cu, 0x002237D4u, 0x67EB920Eu, 0x67EB9214u, 0x67EB921Au, 0x67EB920Au};
constexpr uint32_t kClip_PlayDeadDrop = 0x09EF5ADBu;
constexpr uint32_t kClip_PlayDeadGetUp = 0x09EF5A4Fu;
constexpr uint32_t kClip_PounceStart = 0xBC251EFDu;
constexpr uint32_t kScriptState_PlayDeadStart = 0x04B6FB5Bu;
constexpr uint32_t kScriptState_PlayDeadEnd = 0x00010CBBu;
constexpr uint32_t kHud_PlayDead = 0xC291AD15u;          // console word 0x00F64D40
constexpr int kAbility_Pounce = 71;
constexpr uint64_t kClass_PlayingDead = 0x01000000u;
constexpr uint32_t kPhysFlag_DirectVelocity = 0x04000000u;   // NOTE: name from use
constexpr uint32_t kAction_GetUp = 13;
constexpr uint32_t kAction_Pounce = 0;
constexpr uint32_t kAction_Crouch = 6;
constexpr uint32_t kCameraFields_PlayDead = 0x49;   // interp, posAdjust, angleHome
constexpr uint32_t kTypeBit_NoPounce = 5;           // typeBits[0] bit 5

void PlayLoopClip(Character* c, uint32_t clip, bool loop)
{
    AnimOf(c)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, loop, -1, 0);
}

} // namespace

// The first candidate of the targeting list in pounce range: within
// Pounce.RangeXZMin..Max, elevation within AngleMin..Max, inside the
// TargetingAngle cone ahead and with a clear arc.
Entity* Character::FindPounceTarget(EntityComponent* targetingComponent)
{
    auto* targeting = static_cast<components::TargetingComponent*>(targetingComponent);
    using namespace objects;
    if (!targeting)
        return nullptr;
    for (Entity* t = targeting->NextTarget(0, nullptr); t; t = targeting->NextTarget(0, t)) {
        if (t->HasTypeBit(kTypeBit_NoPounce))
            continue;
        const ape::Vec3 d = Sub3(t->GetAimPoint(), transform.translation);
        const float xz2 = d.x * d.x + d.z * d.z;
        const float rMax = g_characterPounceRangeXZMax.Get(), rMin = g_characterPounceRangeXZMin.Get();
        if (xz2 > rMax * rMax || xz2 < rMin * rMin)
            continue;
        const float elevation = crt::ATan2F(d.y, std::sqrt(xz2)) * 57.29578f;
        if (elevation > g_characterPounceAngleMax.Get() || elevation < g_characterPounceAngleMin.Get())
            continue;
        if (xz2 > 1e-05f) {
            const ape::Vec3 dir = Normalized({d.x, 0.0f, d.z, 0.0f});
            const float cone = std::clamp(g_characterPounceTargetingAngle.Get(), 0.1f, 179.0f);
            if (Dot3(dir, transform.zAxis) < ape::FastCos(cone * kDegToRad))
                continue;
        }
        if (IsPounceArcClear(t))
            return t;
    }
    return nullptr;
}

// @func 0x00148130 Character::HandleState23
// Play dead (ground step 15). Step 0 drops (the physics goes to the play
// dead mode once the clip ends); steps 1-5 idle and crawl forward, right,
// left or back on the ground, turning with the stick (PlayDead.Move*,
// Accel), up axis on the ground normal; pressing get-up goes to step 6;
// with the pounce ability a target in range is shown with the aim arc and
// the pounce button (power permitting, PowerThreshold/PowerUsage) starts
// step 7, which jumps into the air pounce attack.
bool Character::HandleState23(const StateMessage& msg)
{
    using gameplay::StateMachine;
    using namespace objects;
    GamePlayer& player = g_game->Player(int(PlayerSlot()));
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    EntityComponent* targeting = GetComponent194();
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const auto& move = static_cast<const CharacterDef*>(def)->move;
    auto* loco = reinterpret_cast<GroundLocoData*>(StateData(0));
    auto* pd = reinterpret_cast<PlayDeadData*>(StateData(1));

    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer > 1)
            return true;
        pd->field_00 = 0;
        pd->flags = (input->IsHeld(kAction_Crouch) ? kPlayDead_CrouchHeld : 0) |
                    (input->magnitude >= move.groundJoyMinWalk ? kPlayDead_StickHeld : 0);
        pd->pounceTarget = nullptr;
        pd->script = StartScriptByName(ape::TempFormat("%s_PlaydeadLifetime", static_cast<const CharacterDef*>(def)->animPrefix), 0, true);
        if (pd->script) {
            pd->script->SetRemoveWhenFinished(false);
            pd->script->SetStateAndUpdate(kScriptState_PlayDeadStart);
        }
        GameCamera* camera = g_game->camera;
        camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
        if (top && top->GetType() == camera::kCamMode_Default) {
            cameraMode = static_cast<camera::DefaultCameraMode*>(top);
            cameraSettings.interp = g_characterPlayDeadCamInterp.Get();
            const float* adjust = g_characterPlayDeadPosAdjust.Get();
            cameraSettings.posAdjust = {adjust[0], adjust[1], adjust[2], 0.0f};
            cameraSettings.angleHome = g_characterPlayDeadAngleHome.Get();
            cameraSettings.overrideMask = kCameraFields_PlayDead;
            cameraMode->PushOverride(&cameraSettings, false);
        }
        return true;
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer > 1)
            return true;
        ReleaseCameraOverride();
        if (pd->script) {
            pd->script->SetState(kScriptState_PlayDeadEnd);
            pd->script->SetRemoveWhenFinished(true);
            pd->script = nullptr;
        }
        if (physics->MovementMode() == components::kPhysMode_PlayDead)
            physics->SetMovementMode(components::kPhysMode_Ground);
        SetClassBit(kClass_PlayingDead, false);
        loco->up = kPounceUp;
        if (aimArcObject)
            aimArcObject->SetVisible(false, false);
        hud::ShowByName(kHud_PlayDead, false, true, false);
        if (pd->pounceTarget) {
            pd->pounceTarget->Release(false);
            pd->pounceTarget = nullptr;
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;
    const float dt = msg.dt;
    if (input->magnitude < move.groundJoyMinWalk)
        pd->flags &= ~kPlayDead_StickHeld;

    const int step = GetState(2);
    if (step == kPD_Drop) {
        if (FramesInState(2) == 0) {
            PlayLoopClip(this, kClip_PlayDeadDrop, false);
            return true;
        }
        if (!AnimOf(this)->IsDone(0, false))
            return true;
        classBits |= kClass_PlayingDead;
        physics->SetMovementMode(components::kPhysMode_PlayDead);
        SetState(2, kPD_Idle);
        return false;
    }
    if (step == kPD_GetUp) {
        if (FramesInState(2) == 0) {
            AnimOf(this)->StopLayer(0);
            PlayLoopClip(this, kClip_PlayDeadGetUp, false);
            GameCamera* camera = g_game->camera;
            if (camera && cameraMode && camera->HasMode(cameraMode)) {
                cameraMode->RemoveOverride(&cameraSettings);
                cameraMode = nullptr;
            }
            return true;
        }
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(1, 0);
            return false;
        }
        return true;
    }
    if (step == kPD_Pounce) {
        if (FramesInState(2) == 0) {
            PlayLoopClip(this, kClip_PounceStart, false);
            return true;
        }
        if (!AnimOf(this)->IsDone(0, false))
            return true;
        Entity* target = pd->pounceTarget;
        physics->SetMovementMode(components::kPhysMode_Air);
        physics->input.flags |= 0x40000000u;   // NOTE: meaning unknown
        SetState(0, 1);
        SetState(1, 7);
        auto* pounce = reinterpret_cast<PounceStateData*>(StateData(1));
        pounce->target = target;
        pounce->attackName = ape::HashNameNoCase(
            ape::TempFormat("%s_Attack_AirPounce", static_cast<const CharacterDef*>(def)->animPrefix));
        pounce->meter = player.meter;
        return false;
    }
    if (step < kPD_Idle || step > kPD_Back)
        return true;

    if (FramesInState(2) != 0 && input->WentDown(kAction_GetUp)) {
        SetState(2, kPD_GetUp);
        return false;
    }

    // Pounce.
    if ((abilities.state[kAbility_Pounce] & kAbility_Available) && !(abilities.state[kAbility_Pounce] & kAbility_Blocked)) {
        Entity* target = FindPounceTarget(targeting);
        if (aimArcObject) {
            UpdatePounceArc(target);
            aimArcObject->SetVisible(target != nullptr, false);
        }
        if (target) {
            if (input->WentDown(kAction_Pounce) && player.meter >= g_characterPouncePowerThreshold.Get()) {
                player.HoldMeter(std::max(player.meter - g_characterPouncePowerUsage.Get(), 0.0f));
                pd->pounceTarget = target;
                ++target->interactionCount;
                SetState(2, kPD_Pounce);
                return false;
            }
            SetAbilityBits3(kAbility_Pounce, 1);
        }
    }

    // Crawling about.
    const float stick = input->magnitude;
    int wanted = kPD_Idle;
    float turn = 0.0f, speed = 0.0f;
    if (stick >= g_characterPlayDeadJoyMin.Get()) {
        ape::Vec3 local{};
        ape::Matrix34InvRotateVector(local, input->move, transform);
        const float angle = crt::ATan2F(local.x, local.z);
        float steer;
        if (std::fabs(angle) <= g_characterPlayDeadMoveAngleFwd.Get() * kDegToRad) {
            wanted = kPD_Forward;
            speed = stick * move.groundCrawlSpeedmaxDefault;
            steer = angle * g_characterPlayDeadAngleScalarFwd.Get();
        } else if (std::fabs(angle) >= kPi - g_characterPlayDeadMoveAngleBack.Get() * kDegToRad) {
            wanted = kPD_Back;
            speed = stick * move.groundCrawlSpeedmaxDefault;
            steer = 0.0f;
        } else {
            wanted = angle < 0.0f ? kPD_Left : kPD_Right;
            steer = angle;
        }
        if (dt >= 1e-05f) {
            const float limit = stick * move.groundCrawlTurnMaxDefault;
            turn = std::clamp(steer * stick * 57.29578f / dt, -limit, limit);
        }
        loco->moveDir = input->move;
        loco->faceDir = input->move;
    }
    if (std::fabs(speed) >= 1e-05f && (wanted == kPD_Forward || wanted == kPD_Back) &&
        !HasGroundAtEdge(wanted == kPD_Forward))
        speed = 0.0f;
    const float* accel = g_characterPlayDeadAccel.Get();
    auto approach = [dt](float cur, float target, float rate) {
        return cur + std::clamp(target - cur, -rate * dt, rate * dt);
    };
    pd->turnRate = approach(pd->turnRate, turn, accel[0]);
    pd->speed = approach(pd->speed, speed, accel[1]);

    const ape::Vec3 size = physics->CollisionSize();
    ape::Vec3 probed = kPounceUp;
    physics->ProbeGroundNormal(probed, size.x);
    ape::Vec3 normal{};
    camera::RotateTowards(0.7853982f, normal, kPounceUp, probed);
    auto flatten = [&](const ape::Vec3& v) { return Sub3(v, Scaled(normal, Dot3(normal, v))); };
    if (physics->flags & kPhysFlag_DirectVelocity) {
        ape::Vec3 v = flatten(input->move);
        if (ape::Vec3Length(v) > 1e-05f)
            v = Normalized(v);
        physics->velocity = Scaled(v, pd->speed);
    } else {
        const float g = g_physicsGravityScalar.Get() * physics->gravityFactor;
        physics->SetSteering(Scaled(flatten(Scaled(physics->gravity, g)), dt), false);
    }
    loco->moveFlags2 |= kMove2_Crawl;
    ape::Vec3 up;
    ApproachExp3(up, g_characterMoveGroundNormalInterp.Get(), dt, loco->up, normal);
    loco->up = up;

    ape::Matrix34 yaw;
    ape::Matrix34RotationY(pd->turnRate * kDegToRad * dt, yaw);
    ape::Matrix34 frame = transform;
    ape::Matrix34PreMultiply(frame, yaw);
    frame.yAxis = loco->up;
    frame.xAxis = Normalized(Cross3(frame.yAxis, frame.zAxis));
    frame.zAxis = Cross3(frame.xAxis, frame.yAxis);
    ape::QuatFromMatrix34(physics->field_50, frame);

    if (wanted != GetState(2))
        SetState(2, wanted);
    const int now = GetState(2);
    if (FramesInState(2) == 0 && kPlayDeadClips[now])
        PlayLoopClip(this, kPlayDeadClips[now], true);
    if (now == kPD_Forward || now == kPD_Back)
        AnimOf(this)->SetLayerSpeed(pd->speed / move.groundCrawlSpeedmaxDefault, 0);
    else if (now == kPD_Right || now == kPD_Left)
        AnimOf(this)->SetLayerSpeed(std::fabs(pd->turnRate) / move.groundCrawlTurnMaxDefault, 0);
    if (FramesInState(2) == 0 && pd->script)
        pd->script->SetState(kPlayDeadScriptStates[now]);
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

void Character::FallFromChain()
{
    if (auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00()))
        physics->SetMovementMode(components::kPhysMode_Air);
    SetState(0, 1);
    SetState(1, 0);
    reinterpret_cast<AirStateData*>(StateData(0))->moveFlags |= kMove_NoJump;
}

// -- state 2: hurt ---------------------------------------------------------------------------

namespace {

// Layer 0 data of the hurt state. Character::ApplyDamage fills the hit
// part; the death triggers (fall into water / off a cliff) fill the
// surface height and the trigger flags.
struct HurtStateData {
    ape::Vec3 position;                 // +0x00 where the hit was taken
    ape::Quat rotation;                 // +0x10 the character's rotation then
    ape::Quat faceRotation;             // +0x20 facing the attacker
    ape::Vec3 velocity;                 // +0x30 the velocity on entering the state
    uint32_t flags;                     // +0x40 kHurt_*
    uint8_t pad44[4];
    float surfaceHeight;                // +0x48 the water surface (death trigger)
    camera::CameraMode* deathCamera;    // +0x4C fixed camera of a cliff fall
};
// HurtStateData::flags. Bits 29, 28, 25, 24 and 22 are the death trigger's
// five flags. NOTE: their names are from use.
constexpr uint32_t kHurt_TurnToFace     = 0x80000000u;   // a hit from the front: turn to face it
constexpr uint32_t kHurt_Damaged        = 0x40000000u;   // the hit did damage (outline flash)
constexpr uint32_t kHurt_Fatal          = 0x20000000u;   // trigger: straight to death, no damage taken
constexpr uint32_t kHurt_RewindAnywhere = 0x10000000u;   // trigger: the rewind ignores Rewind.DistMax
constexpr uint32_t kHurt_Wipe           = 0x08000000u;   // hit flag bit 11: short reaction, then rewind
constexpr uint32_t kHurt_NoWipe         = 0x04000000u;   // hit flag bit 10
constexpr uint32_t kHurt_NoDeathCamera  = 0x02000000u;   // trigger: no fixed camera on a cliff fall
constexpr uint32_t kHurt_CameraNotOnTop = 0x01000000u;   // trigger: the fixed camera may be pushed under
constexpr uint32_t kHurt_HitSource      = 0x00800000u;   // the hitting entity has type bit 22
constexpr uint32_t kHurt_DeathFlag      = 0x00400000u;   // trigger: handed to the death (kDeath_Flag)

// Layer 1 data by sub-state.
struct HurtReactionData {               // 0 hit reaction
    uint32_t flags;                     // +0x00
    float duration;                     // +0x04 how long the reaction plays
};
constexpr uint32_t kReact_Dying  = 0x80000000u;   // a player hit to death: the reaction fades out
constexpr uint32_t kReact_Frozen = 0x40000000u;   // the reaction freezes the body (Freeze)

struct HurtDeathData {                  // 1 death
    uint32_t flags;
};
constexpr uint32_t kDeath_KeepBody = 0x80000000u;   // the body stays in the physics world
// NOTE: handed to the game's death state as its "no retry" byte (inverted).
constexpr uint32_t kDeath_Flag     = 0x40000000u;

struct HurtWaterData {                  // 3 fallen into water
    ape::Vec3 centre;                   // +0x00 floating point in the body's space
    ape::Vec3 velocity;                 // +0x10
    float damage;                       // +0x20 set by the trigger (> 0 replaces WaterDamage)
};

struct HurtCliffData {                  // 4 off a cliff
    float damage;                       // +0x00 set by the trigger (> 0 replaces CliffDamage)
};

struct HurtRewindData {                 // 5 rewind to the restore point
    ape::Vec3 start;                    // +0x00
    ape::Quat startRotation;            // +0x10
    ape::Vec3 target;                   // +0x20
    ape::Quat targetRotation;           // +0x30
    ape::Vec3 velocity;                 // +0x40 launch velocity of the ballistic arc
    ape::Vec3 gravity;                  // +0x50
    uint8_t pad60[0x10];
    float duration;                     // +0x70
    camera::CameraMode* camera;         // +0x74 fixed camera watching the rewind
    hud::HudObject* hud;                // +0x78 the rewind HUD text
    uint32_t flags;                     // +0x7C kRewind_*
};
constexpr uint32_t kRewind_Skip     = 0x80000000u;   // no rewind: straight to the retry
constexpr uint32_t kRewind_Anywhere = 0x20000000u;   // ignore Rewind.DistMax
constexpr uint32_t kRewind_Quick    = 0x10000000u;   // a short hop back (Rewind.QuickDist)

enum HurtKind : int {
    kHurt_Reaction = 0,
    kHurt_Death    = 1,
    kHurt_WaitClip = 2,
    kHurt_Water    = 3,
    kHurt_Cliff    = 4,
    kHurt_Rewind   = 5,
};
constexpr int kState0_InAir = 1;
constexpr int kState0_Attached = 3;
constexpr int kAbility_Rewind = 72;
constexpr uint64_t kClass_DeathFall = 0x800000;       // falling to death (water, cliff) NOTE: name from use
constexpr uint32_t kPhysInput_Frozen = 0x80000000u;   // PhysicsComponent::input.flags: the body holds still
constexpr uint32_t kHud_Rewind = 0xE4043136u;
constexpr uint32_t kMsg_CharacterDied = 0xDD92E72Bu;
constexpr uint32_t kClip_Splash = 0x3D6D440Fu;
constexpr uint32_t kClip_Drown = 0xA793BB4Cu;
constexpr uint32_t kClip_CliffFall = 0xA2A30490u;
constexpr uint32_t kClip_RewindStart = 0x0022EC2Eu;
constexpr uint32_t kClip_RewindLoop = 0x0020CF7Bu;
constexpr int kSound_Splash = 5;      // Character::sounds
constexpr int kSound_CliffFall = 6;
// Game layer 1 states the death requests. NOTE: names from use.
constexpr uint8_t kGame_Retry = 3;
constexpr uint8_t kGame_Dead = 5;
constexpr uint8_t kGame_6 = 6;
// Ability an attach kind needs (0x00ACAC50, same values as 0x00ACAB74).
constexpr int kHurtAttachAbility[14] = {17, 18, 19, 20, 21, 22, 23, 24, 24, 25, 26, 38, 27, 28};

HurtStateData* HurtData(Character* c) { return reinterpret_cast<HurtStateData*>(c->StateData(0)); }

bool InLevel() { return g_game->requestedMainState == 1; }

// The radar (targeting component) goes quiet while the character dies.
void HideRadar(Character* c, bool hide)
{
    if (auto* radar = static_cast<components::RadarComponent*>(EntityTargeting(c))) {
        radar->SetBlocked(hide);
        radar->SetVisible(!hide, true);
        if (!hide)
            radar->RequestRefresh(false);
    }
}

// What a death fall starts with: radar off, combat and FX stopped.
void BeginDeathFall(Character* c, CombatComponent* combat)
{
    HideRadar(c, true);
    c->SetClassBit(kClass_DeathFall, true);
    if (combat)
        combat->ResetState();
    auto* fx = static_cast<components::FxComponent*>(c->GetComponent(kComp_Fx));
    if (fx && fx->CurrentMode() != components::FxComponent::kMode_None)
        fx->SetMode(components::FxComponent::kMode_None);
}

void RemoveCameraMode(camera::CameraMode*& mode, float blendTime)
{
    if (!mode)
        return;
    mode->camera->RemoveMode(blendTime, mode);
    delete mode;
    mode = nullptr;
}

// Death of the character: layer 1 death with the given flags.
void EnterDeath(Character* c, uint32_t flags)
{
    c->SetState(1, kHurt_Death);
    reinterpret_cast<HurtDeathData*>(c->StateData(1))->flags = flags;
}

// The rewind with the given flags.
void EnterRewind(Character* c, uint32_t flags)
{
    c->SetState(1, kHurt_Rewind);
    reinterpret_cast<HurtRewindData*>(c->StateData(1))->flags |= flags;
}

} // namespace

// Part of 0x0021C8B8 (DeathTrigger::OnEnter).
void Character::SetDeathTriggerParams(float surfaceHeight, const bool flags[5], float damage)
{
    static constexpr uint32_t kFlagBits[5] = {kHurt_Fatal, kHurt_RewindAnywhere, kHurt_NoDeathCamera,
                                              kHurt_CameraNotOnTop, kHurt_DeathFlag};
    HurtStateData* data = HurtData(this);
    data->surfaceHeight = surfaceHeight;
    for (int i = 0; i < 5; ++i)
        data->flags = (data->flags & ~kFlagBits[i]) | (flags[i] ? kFlagBits[i] : 0u);
    if (GetState(1) == kHurt_Water)
        reinterpret_cast<HurtWaterData*>(StateData(1))->damage = damage;
    else
        reinterpret_cast<HurtCliffData*>(StateData(1))->damage = damage;
}

// @func 0x00134BB8 Character::HandleState2
bool Character::HandleState2(const StateMessage& msg)
{
    using gameplay::StateMachine;
    HurtStateData* data = HurtData(this);

    if (msg.type == StateMachine::kMsg_Enter) {
        if (msg.layer == 0)
            data->velocity = GetVelocity();
        return true;
    }
    if (msg.type == StateMachine::kMsg_Exit) {
        if (msg.layer == 0) {
            SetClassBit(kClass_DeathFall, false);
            RemoveCameraMode(data->deathCamera, objects::g_characterReactCliffCamEaseTime.Get());
        }
        if (msg.layer <= 1 && GetState(1) == kHurt_Rewind) {
            auto* rewind = reinterpret_cast<HurtRewindData*>(StateData(1));
            if (rewind->hud) {
                rewind->hud->Show(false, true, false);
                rewind->hud = nullptr;
            }
            RemoveCameraMode(rewind->camera, objects::g_characterReactRewindCamEaseTime.Get());
        }
        return true;
    }
    if (msg.type != StateMachine::kMsg_Update)
        return true;

    switch (GetState(1)) {
    case kHurt_Rewind:
        return HurtRewind();
    case kHurt_Cliff:
        return HurtCliff();
    case kHurt_Water:
        return HurtWater(msg);
    case kHurt_WaitClip:
        if (AnimOf(this)->IsDone(0, false)) {
            SetState(0, kState0_Ground);
            return false;
        }
        break;
    case kHurt_Death:
        return HurtDeath();
    case kHurt_Reaction:
        return HurtReaction(msg);
    default:
        break;
    }
    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, transform);
    return HurtEndFrame(rotation);
}

// Part of 0x00134BB8: what every frame of the hurt state ends with. The
// body stops (the physics drive works from the requests made this frame)
// and turns to `rotation`.
bool Character::HurtEndFrame(const ape::Quat& rotation)
{
    SetClassBit(kClass_StateBusy, true);
    if (auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00())) {
        physics->velocity = {0.0f, 0.0f, 0.0f, 0.0f};
        physics->field_50 = rotation;
    }
    return true;
}

// Part of 0x00134BB8, layer 1 state 0: the hit reaction. Layer 2 steps:
// 0 start, 1 the attack is dropped and the combat component picks up the
// reaction (or WipeTimeMax passes), 2 the reaction plays for its time,
// 3 over: back to the air (or the rewind for a wipe), 4 over for a dying
// player: the death screen.
bool Character::HurtReaction(const StateMessage& msg)
{
    CombatComponent* combat = CombatOf(this);
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* data = HurtData(this);
    auto* react = reinterpret_cast<HurtReactionData*>(StateData(1));
    const auto* reaction = combat && combat->IsReacting()
                               ? static_cast<const components::CombatReaction*>(combat->field_88[1])
                               : nullptr;

    switch (GetState(2)) {
    case 0:
        if (combat) {
            SetState(2, 1);
        } else {
            SetState(0, kState0_Ground);
        }
        return false;
    case 1:
        if (FramesInState(2) == 0) {
            combat->StopAttack();
            if (physics && physics->MovementMode() == components::kPhysMode_Climb)
                physics->SetMovementMode(components::kPhysMode_Ground);
        }
        if (combat->IsReacting() || TimeInState(2) >= objects::g_characterReactWipeTimeMax.Get()) {
            SetState(2, 2);
            return false;
        }
        break;
    case 2:
        if (FramesInState(2) == 0) {
            if (combat->IsReacting()) {
                react->duration = reaction->Time(0);
                if (react->duration < 0.0f) {
                    // As long as its animation.
                    components::AnimComponent* anim = AnimOf(this);
                    react->duration = anim->LayerDuration(0) / anim->LayerSpeed(0);
                }
                react->flags = (react->flags & ~kReact_Frozen) | (reaction->Freezes() ? kReact_Frozen : 0u);
            }
            const bool dying = (classBits & kClass_Player) && health <= 0.0f;
            react->flags = (react->flags & ~kReact_Dying) | (dying ? kReact_Dying : 0u);
            if (dying) {
                react->duration = std::max(0.0f, react->duration - objects::g_characterReactDeathFadeTime.Get());
            } else if ((data->flags & kHurt_Wipe) && !(data->flags & kHurt_NoWipe)) {
                react->duration = objects::g_characterReactWipeTimeMax.Get();
            }
        }
        if (TimeInState(2) >= react->duration) {
            SetState(2, (react->flags & kReact_Dying) ? 4 : 3);
            return false;
        }
        break;
    case 3:
        if (health > 0.0f) {
            if ((data->flags & kHurt_Wipe) && !(data->flags & kHurt_NoWipe)) {
                EnterRewind(this, kRewind_Skip);
                return false;
            }
            if ((data->flags & kHurt_HitSource) && (react->flags & kReact_Frozen) && !(data->flags & kHurt_NoWipe)) {
                EnterRewind(this, kRewind_Quick);
                return false;
            }
            // Back to the air state, without air control if so tuned.
            SetState(0, kState0_InAir);
            SetState(1, 0);
            auto* air = reinterpret_cast<AirStateData*>(StateData(0));
            air->moveFlags = (air->moveFlags & ~kMove_NoAirControl) |
                             (objects::g_characterReactNoAirFriction.Get() ? kMove_NoAirControl : 0u);
            air->moveFlags |= kMove_NoJump;
            return false;
        }
        EnterDeath(this, (data->flags & kHurt_DeathFlag) ? kDeath_Flag : 0u);
        return false;
    case 4:
        if (FramesInState(2) == 0) {
            if (physics && (react->flags & kReact_Frozen))
                physics->SetMovementMode(components::kPhysMode_None);
            if (InLevel() && g_game->GetState(1) != kGame_6)
                g_game->ChangeState(1, kGame_Dead);
        }
        break;
    default:
        break;
    }
    return HurtFollowReaction(msg);
}

// Part of 0x00134BB8: the frame of a hit reaction. The body turns to face
// the hit (a smoothed TurnToFaceTime turn), follows the reaction's physics
// (freeze, friction, the animation's root motion for AnimVel / AnimRot)
// and a damaged player flashes its outline for Outline.DamageTime.
bool Character::HurtFollowReaction(const StateMessage& msg)
{
    CombatComponent* combat = CombatOf(this);
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* data = HurtData(this);
    const auto* reaction = combat && combat->IsReacting()
                               ? static_cast<const components::CombatReaction*>(combat->field_88[1])
                               : nullptr;
    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, transform);
    if (!physics)
        return HurtEndFrame(rotation);

    if (data->flags & kHurt_TurnToFace) {
        const float turnTime = objects::g_characterReactTurnToFaceTime.Get();
        const float f = turnTime > 0.0f ? std::min(TimeInState(1) / turnTime, 1.0f) : 1.0f;
        const float s = (ape::FastCos(kPi - f * kPi) + 1.0f) * 0.5f;
        ape::QuatSlerp(rotation, data->rotation, data->faceRotation, s);
    }

    if (reaction) {
        // Landing ends a reaction in the air.
        if (physics->MovementMode() == components::kPhysMode_Ground)
            combat->state |= CombatComponent::kState_Cancel;
        auto& input = physics->input;
        input.flags = (input.flags & ~kPhysInput_Frozen) | (reaction->Freezes() ? kPhysInput_Frozen : 0u);
        input.field_D8 = reaction->frictionScalar;
        // An upward launch keeps air friction off as tuned (the same flag is
        // set again below for every reaction).
        if (reaction->KnockbackLaunch().y > 0.0f && objects::g_characterReactNoAirFriction.Get())
            input.flags |= kPhysInput_AnimVelocity;
        if (reaction->UsesAnimVelocity() || reaction->UsesAnimRotation()) {
            const float dt = msg.dt;
            ape::Matrix34 motion = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                                    {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
            AnimOf(this)->LayerRootMotion(dt, motion, 0);
            if (reaction->UsesAnimVelocity()) {
                // The clip's root motion as a velocity (gravity's share of
                // the step taken back out), in world space.
                ape::Vec3 velocity = {0.0f, 0.0f, 0.0f, 0.0f};
                const ape::Vec3& step = motion.translation;
                if (step.x * step.x + step.y * step.y + step.z * step.z >= 1e-05f) {
                    const ape::Vec3 g = physics->ScaledGravity();
                    velocity = {step.x / dt + g.x * 0.5f * dt, step.y / dt + g.y * 0.5f * dt,
                                step.z / dt + g.z * 0.5f * dt, 0.0f};
                    ape::Matrix34RotateVectorInPlace(velocity, transform);
                }
                physics->field_A0 = velocity;
                input.flags = (input.flags & ~kPhysInput_ClearOnAnimVel) | kPhysInput_AnimVelocity;
                input.field_D8 = 10000.0f;
            }
            if (reaction->UsesAnimRotation()) {
                ape::Matrix34 frame = transform;
                ape::Matrix34PreMultiply(frame, motion);
                ape::QuatFromMatrix34(rotation, frame);
            }
        }
    }
    if (objects::g_characterReactNoAirFriction.Get())
        physics->input.flags |= kPhysInput_AnimVelocity;

    if ((classBits & kClass_Player) && (data->flags & kHurt_Damaged) &&
        TimeInState(1) < objects::g_characterOutlineDamageTime.Get()) {
        ape::xml::Color8 tint = objects::g_characterOutlineColorDamage.Get();
        if (reaction && reaction->type == kReaction_Poison)
            tint = objects::g_characterOutlineColorPoison.Get();
        else if (reaction && reaction->type == kReaction_Ice)
            tint = objects::g_characterOutlineColorIce.Get();
        const uint8_t color[4] = {tint.r, tint.g, tint.b, tint.a};
        SetTint(objects::g_characterOutlineWidthDamage.Get(), color, true);
    }
    return HurtEndFrame(rotation);
}

// Part of 0x00134BB8, layer 1 state 1: death. Other characters just tell
// their listeners; a player's radar and combat stop, the body leaves the
// physics world (unless asked to stay), any health left goes and the game
// moves to its death state.
bool Character::HurtDeath()
{
    if (GetState(2) != 0) {
        ape::Quat rotation;
        ape::QuatFromMatrix34(rotation, transform);
        return HurtEndFrame(rotation);
    }
    if (classBits & kClass_Player) {
        const auto* death = reinterpret_cast<const HurtDeathData*>(StateData(1));
        HideRadar(this, true);
        if (CombatComponent* combat = CombatOf(this))
            combat->ResetState();
        auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
        if (physics && !(death->flags & kDeath_KeepBody))
            physics->SetMovementMode(components::kPhysMode_None);
        if (health > 0.0f)
            Kill(nullptr, 0);
        if (InLevel() && g_game->GetState(1) != kGame_Dead) {
            g_game->ChangeState(1, kGame_Dead);
            g_game->StateData(1)[0] = (death->flags & kDeath_Flag) ? 0 : 1;
        }
    }
    PostGameMessage(this, this, kMsg_CharacterDied, 0, true);
    SetState(2, 1);
    return false;
}

// Part of 0x00134BB8, layer 1 state 3: fallen into water. Layer 2 steps:
// 0 start, 1 the splash (damage, WaterTime.x), 2 the rewind (or the job's
// fail takes over), 3 drowning (WaterTime.y) then death. All along the
// body bobs on the surface: a damped spring pulls its floating point to
// the surface against the scaled gravity.
bool Character::HurtWater(const StateMessage& msg)
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    const auto* data = HurtData(this);
    auto* water = reinterpret_cast<HurtWaterData*>(StateData(1));
    const bool player = (classBits & kClass_Player) != 0;
    const uint32_t deathFlag = (data->flags & kHurt_DeathFlag) ? kDeath_Flag : 0u;

    switch (GetState(2)) {
    case 0:
        SetState(2, 1);
        return false;
    case 1:
        if (FramesInState(2) == 0) {
            BeginDeathFall(this, CombatOf(this));
            EndDisguise();
            if (physics) {
                water->centre = physics->CollisionOffset();
                water->centre.y += physics->CollisionSize().y * objects::g_characterReactWaterCOMScalar.Get();
                water->velocity = physics->LastVelocity();
                physics->SetMovementMode(components::kPhysMode_Climb);
            }
            const char* prefix = static_cast<const CharacterDef*>(def)->animPrefix;
            StartScriptByName(ape::TempFormat("%s_Splash", prefix), 0, true);
            audio::PlaySound(sounds[kSound_Splash], &Position().x, nullptr, 0, false, 0, nullptr, nullptr, nullptr,
                             nullptr);
            AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Splash, 0, true, -1);

            float damage = water->damage > 0.0f ? water->damage : objects::g_characterReactWaterDamage.Get();
            if (player && game::PlayerProfileRef{g_game->players[PlayerSlot()].index}.HasAbility(0)) {
                damage *= objects::g_characterReactWaterDamageAbilityScalar.Get();
                if (damage <= 0.0f) {
                    GameEvent event{};
                    InitEvent10(event, reinterpret_cast<WorldObject*>(this), 0, 0, 0);
                    g_game->RecordEvent(int8_t(PlayerSlot()), event);
                }
            }
            if (!Damage(damage, this, 0)) {
                SetState(2, 3);
                return false;
            }
        }
        if (TimeInState(2) >= objects::g_characterReactWaterTime.At(0)) {
            if ((data->flags & kHurt_Fatal) || !player)
                EnterDeath(this, deathFlag);
            else
                SetState(2, 2);
            return false;
        }
        break;
    case 2: {
        const game::JobManager* jobs = game::GetJobManager();
        if (jobs && jobs->failingGoal) {
            SetState(2, 4);
            return false;
        }
        EnterRewind(this, (data->flags & kHurt_RewindAnywhere) ? kRewind_Anywhere : 0u);
        return false;
    }
    case 3:
        if (FramesInState(2) == 0 &&
            !AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Drown, 0, false, -1)) {
            EnterDeath(this, deathFlag);
            return false;
        }
        if (TimeInState(2) >= objects::g_characterReactWaterTime.At(1)) {
            EnterDeath(this, deathFlag);
            return false;
        }
        break;
    default:
        break;
    }

    // Float: the body's target frame rides the spring.
    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, transform);
    if (!physics)
        return HurtEndFrame(rotation);
    const float dt = msg.dt;
    ape::Matrix34 frame = transform;
    ape::Vec3 centre;
    ape::Matrix34TransformPoint(centre, water->centre, transform);
    const float depth = data->surfaceHeight - centre.y;
    const float damping = 1.0f - objects::g_characterReactWaterDamping.Get() * dt;
    water->velocity = {water->velocity.x * damping, water->velocity.y * damping, water->velocity.z * damping, 0.0f};
    ape::Vec3 force = physics->ScaledGravity();
    const float gravityScale = objects::g_characterReactWaterGravityScalar.Get();
    force = {force.x * gravityScale, force.y * gravityScale, force.z * gravityScale, 0.0f};
    force.y += objects::g_characterReactWaterSpring.Get() * depth;
    water->velocity.x += force.x * dt;
    water->velocity.y += force.y * dt;
    water->velocity.z += force.z * dt;
    frame.translation.x += water->velocity.x * dt;
    frame.translation.y += water->velocity.y * dt;
    frame.translation.z += water->velocity.z * dt;
    physics->field_60 = frame;
    return HurtEndFrame(rotation);
}

void Character::PushHurtDeathCamera(uint32_t flags)
{
    auto* data = HurtData(this);
    GameCamera* camera = g_game->camera;
    camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
    if (!top || top->GetType() != camera::kCamMode_Default)
        return;
    // Stay where the camera is and look at the character.
    ape::Matrix34 view = camera->transform;
    const ape::Vec3 at = GetLocatorPosition(nullptr);
    ape::Vec3 z = {at.x - view.translation.x, at.y - view.translation.y, at.z - view.translation.z, 0.0f};
    ape::Vec3Normalize(z);
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    view.zAxis = z;
    ape::Vec3Cross(view.xAxis, up, view.zAxis);
    ape::Vec3Normalize(view.xAxis);
    ape::Vec3Cross(view.yAxis, view.zAxis, view.xAxis);
    data->deathCamera = new camera::FixedCameraMode(camera, view, -1.0f, this);
    camera->PushMode(objects::g_characterReactCliffCamEaseTime.Get(), data->deathCamera,
                     !(flags & kHurt_CameraNotOnTop));
}

// Part of 0x00134BB8, layer 1 state 4: off a cliff. Layer 2 steps: 0 the
// fall starts (script, clip, sound, the fixed death camera for a player,
// damage), 1 falling for CliffTime, 2 the rewind (or the job's fail takes
// over: the character resets), 3 death.
bool Character::HurtCliff()
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* data = HurtData(this);
    const auto* cliff = reinterpret_cast<const HurtCliffData*>(StateData(1));
    const int cliffMode = objects::g_characterReactCliffMode.Get();

    switch (GetState(2)) {
    case 0: {
        BeginDeathFall(this, CombatOf(this));
        if ((cliffMode & 1) && physics)
            physics->SetMovementMode(components::kPhysMode_None);
        const char* prefix = static_cast<const CharacterDef*>(def)->animPrefix;
        StartScriptByName(ape::TempFormat("%s_CliffFall", prefix), 0, true);
        AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_CliffFall, 0, true, -1);
        audio::PlaySound(sounds[kSound_CliffFall], &Position().x, nullptr, 0, false, 0, nullptr, nullptr, nullptr,
                         nullptr);
        if (!data->deathCamera && !(data->flags & kHurt_NoDeathCamera) && (classBits & kClass_Player))
            PushHurtDeathCamera(data->flags);
        const float damage = cliff->damage > 0.0f ? cliff->damage : objects::g_characterReactCliffDamage.Get();
        if (!(data->flags & kHurt_Fatal) && (classBits & kClass_Player) && Damage(damage, this, 0)) {
            SetState(2, 1);
            return false;
        }
        SetState(2, 3);
        return false;
    }
    case 1:
        if (TimeInState(2) >= objects::g_characterReactCliffTime.Get()) {
            SetState(2, 2);
            return false;
        }
        break;
    case 2: {
        const game::JobManager* jobs = game::GetJobManager();
        if (jobs && jobs->failingGoal) {
            SetState(2, 4);
            ResetState();
            return false;
        }
        // CliffMode bit 1: no rewind unless the trigger asks for one.
        const bool skip = !(data->flags & kHurt_RewindAnywhere) && (cliffMode & 2);
        EnterRewind(this, (skip ? kRewind_Skip : 0u) | kRewind_Anywhere);
        return false;
    }
    case 3:
        EnterDeath(this, kDeath_KeepBody | ((data->flags & kHurt_DeathFlag) ? kDeath_Flag : 0u));
        return false;
    default:
        break;
    }
    ape::Quat rotation;
    ape::QuatFromMatrix34(rotation, transform);
    return HurtEndFrame(rotation);
}

// Part of 0x00134BB8, layer 1 state 5: the rewind to the restore point.
// Layer 2 steps: 0 start, 1 the trip (a ballistic arc from where the body
// is to the restore point, timed by Rewind.Time, with a fixed camera and
// the rewind HUD; the quick hop moves the body through the physics frame),
// 2 no rewind possible: the game's retry state.
bool Character::HurtRewind()
{
    auto* physics = static_cast<components::PhysicsComponent*>(GetComponent00());
    auto* data = HurtData(this);
    auto* rewind = reinterpret_cast<HurtRewindData*>(StateData(1));

    switch (GetState(2)) {
    case 0:
        SetState(2, 1);
        return false;
    case 2:
        if (InLevel() && g_game->GetState(1) != kGame_Retry && g_game->GetState(1) != kGame_6 &&
            g_game->GetState(1) != kGame_Dead)
            g_game->ChangeState(1, kGame_Retry);
        return true;
    case 1:
        break;
    default:
        return true;
    }

    if (FramesInState(2) == 0) {
        rewind->start = Position();
        rewind->target = restoreTransform.translation;
        if (!AbilityUsable(kAbility_Rewind) || (rewind->flags & kRewind_Skip)) {
            SetState(2, 2);
            return false;
        }
        if (!(rewind->flags & kRewind_Anywhere)) {
            const ape::Vec3 d = {rewind->target.x - rewind->start.x, rewind->target.y - rewind->start.y,
                                 rewind->target.z - rewind->start.z, 0.0f};
            if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) >= objects::g_characterReactRewindDistMax.Get()) {
                SetState(2, 2);
                return false;
            }
        }
        // A disguise that cannot ride the restore spline is dropped.
        if ((classBits & kClass_Disguised) && restoreStates[0] == kState0_Attached &&
            !AbilityUsable(kHurtAttachAbility[restoreStates[1]]))
            EndDisguise();

        // Close enough: a quick hop, short of the point if nearer still.
        const float* quickDist = objects::g_characterReactRewindQuickDist.Get();
        const float dx = rewind->target.x - rewind->start.x;
        const float dz = rewind->target.z - rewind->start.z;
        const float distXZ = std::sqrt(dx * dx + dz * dz);
        const bool quick = distXZ <= quickDist[1];
        rewind->flags = (rewind->flags & ~kRewind_Quick) | (quick ? kRewind_Quick : 0u);
        if (quick && restoreStates[0] != kState0_Attached && distXZ < quickDist[0]) {
            // Back against the way the body came in.
            ape::Vec3 away = {-data->velocity.x, 0.0f, -data->velocity.z, 0.0f};
            const float length = std::sqrt(away.x * away.x + away.z * away.z);
            if (length >= 1e-05f) {
                away.x *= quickDist[0] / length;
                away.z *= quickDist[0] / length;
            } else {
                away = {-transform.zAxis.x * quickDist[0], -transform.zAxis.y * quickDist[0],
                        -transform.zAxis.z * quickDist[0], 0.0f};
            }
            rewind->target = {rewind->start.x + away.x, rewind->start.y + away.y, rewind->start.z + away.z, 0.0f};
        }
        ape::QuatFromMatrix34(rewind->startRotation, transform);
        ape::QuatFromMatrix34(rewind->targetRotation, restoreTransform);
        if (physics) {
            physics->SetMovementMode(quick ? components::kPhysMode_Climb : components::kPhysMode_None);
            rewind->gravity = physics->ScaledGravity();
        }

        // The arc: rise high enough to clear the target (plus Overshoot),
        // fall onto it; never shorter than Rewind.Time.z.
        rewind->duration = objects::g_characterReactRewindTime.Get()[quick ? 1 : 0];
        if (rewind->duration >= 1e-05f) {
            const ape::Vec3 d = {rewind->target.x - rewind->start.x, rewind->target.y - rewind->start.y,
                                 rewind->target.z - rewind->start.z, 0.0f};
            const float overshoot = std::max(0.0f, objects::g_characterReactRewindOvershoot.At(quick ? 1 : 0));
            const float g = rewind->gravity.y;
            rewind->velocity.y = std::sqrt(std::max(0.0f, (d.y + overshoot) * -2.0f * g));
            float roots[2];
            const int count = SolveQuadratic(0.5f * g, rewind->velocity.y, -d.y, roots);
            if (count > 0)
                rewind->duration = roots[count - 1];
            const float minTime = objects::g_characterReactRewindTime.Get()[2];
            if (rewind->duration < minTime) {
                rewind->duration = minTime;
                rewind->velocity.y = d.y / minTime - 0.5f * g * minTime;
            }
            rewind->velocity.x = d.x / rewind->duration;
            rewind->velocity.z = d.z / rewind->duration;
        }
        if (!quick)
            field_1B4 = rewind->duration + objects::g_characterReactRewindInvulnTime.Get();
        AnimOf(this)->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_RewindStart, 0, false, -1);

        if (!quick && (classBits & kClass_Player)) {
            // A fixed camera at Rewind.CamOffset from the restore point,
            // looking at the character.
            GameCamera* camera = g_game->camera;
            camera::CameraMode* top = camera ? camera->TopMode() : nullptr;
            if (top && top->GetType() == camera::kCamMode_Default) {
                const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
                ape::Matrix34 view = restoreTransform;
                ape::Vec3Cross(view.xAxis, up, view.zAxis);
                ape::Vec3Normalize(view.xAxis);
                ape::Vec3Cross(view.zAxis, view.xAxis, view.yAxis);
                const float* offset = objects::g_characterReactRewindCamOffset.Get();
                const ape::Vec3 local = {offset[0], offset[1], offset[2], 0.0f};
                ape::Vec3 eye;
                ape::Matrix34TransformPoint(eye, local, view);
                view.translation = eye;
                const ape::Vec3 at = GetLocatorPosition(nullptr);
                ape::Vec3 z = {at.x - eye.x, at.y - eye.y, at.z - eye.z, 0.0f};
                ape::Vec3Normalize(z);
                view.zAxis = z;
                ape::Vec3Cross(view.xAxis, up, view.zAxis);
                ape::Vec3Normalize(view.xAxis);
                ape::Vec3Cross(view.yAxis, view.zAxis, view.xAxis);
                rewind->camera = new camera::FixedCameraMode(camera, view, -1.0f, this);
                camera->PushMode(objects::g_characterReactRewindCamEaseTime.Get(), rewind->camera, false);
            }
        }
        // The rewind takes over from a cliff fall's camera.
        RemoveCameraMode(data->deathCamera, objects::g_characterReactCliffCamEaseTime.Get());
        if (!quick) {
            rewind->hud = hud::Find(kHud_Rewind);
            if (rewind->hud)
                {
                static const uint8_t kRewindNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
                rewind->hud->ShowText(rewind->duration, nullptr, true, false, nullptr, kRewindNoTint);
            }
        }
    }

    const float t = TimeInState(2);
    if (t >= rewind->duration) {
        // Arrived: back in the restore point's state.
        HideRadar(this, false);
        if (physics)
            physics->SetMovementMode(restoreStates[0] == kState0_Attached ? components::kPhysMode_Climb
                                                                          : components::kPhysMode_Ground);
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, rewind->targetRotation, rewind->target);
        SetTransform(frame);
        SetState(0, restoreStates[0]);
        if (restoreStates[0] == kState0_Ground) {
            SetState(1, 2);
        } else if (restoreStates[0] == kState0_Attached) {
            auto* attach = reinterpret_cast<AttachSplineData*>(StateData(0));
            attach->spline = restoreSpline;
            attach->t = restoreSplineT;
            attach->facing = ape::world::FindChildSpline(*restoreSpline);
            attach->jumpKind = uint8_t(restoreSpline->GetKind());
            SetState(1, restoreStates[1]);
        }
        return false;
    }

    ape::Quat rotation;
    ape::QuatSlerp(rotation, rewind->startRotation, rewind->targetRotation, t / rewind->duration);
    const ape::Vec3 position = {
        rewind->start.x + rewind->velocity.x * t + rewind->gravity.x * 0.5f * t * t,
        rewind->start.y + rewind->velocity.y * t + rewind->gravity.y * 0.5f * t * t,
        rewind->start.z + rewind->velocity.z * t + rewind->gravity.z * 0.5f * t * t, 0.0f};
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, position);
    if (rewind->flags & kRewind_Quick)
        physics->field_60 = frame;
    else
        SetTransform(frame);
    components::AnimComponent* anim = AnimOf(this);
    if (anim->IsDone(0, false))
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_RewindLoop, 0, true, -1);
    return true;
}

} // namespace entity
} // namespace sly

// openTIT - Per-frame updates of the smaller sound actor classes
// (0x001C0000-0x001D0000; see ActorEntities.h).
#include "sly/entity/ActorEntities.h"
#include "ape/core/ApeString.h"

#include "sly/entity/ActorDefs.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/game/GameMath.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"

#include <cstring>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kGameEvent_SlotReached = 0x0B;   // GameEvent kind 0x0B (0x0046528C)
} // namespace

// @func 0x001C111C PressSwitchActor::Update
bool PressSwitchActor::Update(float dt)
{
    if (!GadgetActor::Update(dt))
        return false;
    if (flags240 & 0x04) {
        const uint32_t name = static_cast<const PressSwitchActorDef*>(def)->activationSpln;
        if (animScript)
            if (void* fromScript = ScriptVarSplineInstance(animScript, name))
                targetSpline = fromScript;
        if (!targetSpline)
            targetSpline = FindSplineInHierarchy(object, name);
        if (!targetSpline)
            targetSpline = objects::FindSplineDef(name);
        flags240 &= ~0x04;
    }
    if (!(flags240 & 0x10) && (flags240 & 0x80) && field_234 != -1) {
        if (flags240 & 0x40)
            flags240 |= 0x10;
        GameWorldPostEntityEvent(uint8_t(field_234), kGameEvent_SlotReached, this);
        flags240 &= ~0x80;
    }
    return true;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {
// Character layer-0 state 6 (riding): bit 30 of the first word of its state
// data holds the player on the ridden body. NOTE: the meaning is inferred
// from this use (set while the actor's hold time runs).
constexpr uint8_t kCharState_Riding = 6;
constexpr uint32_t kRideData_Held = 0x40000000u;

void SetRideHeld(Entity* player, bool held)
{
    uint8_t* data = player->StateData(0);
    if (!data)
        return;
    uint32_t word;
    std::memcpy(&word, data, sizeof word);
    word = held ? (word | kRideData_Held) : (word & ~kRideData_Held);
    std::memcpy(data, &word, sizeof word);
}

bool IsActivePlayer(Entity* player)
{
    return player && player->IsAlive() && (player->typeBits[0] & 0x8);
}
} // namespace

// @func 0x001C12F8 PressSwitchActor::PostUpdate
bool PressSwitchActor::PostUpdate(float dt)
{
    constexpr uint32_t kScript_Armed = ape::NameHash("onCancelOff");
    constexpr uint32_t kScript_Disarmed = ape::NameHash("onCancelOn");
    constexpr uint32_t kVar_Busy = ape::NameHash("onCancelSuccess");  // int variable; non-zero blocks the slot change

    if (!ActorEntity::PostUpdate(dt))
        return false;

    // The hold put on the first player runs out.
    if (lockTimer > 0.0f) {
        lockTimer -= dt;
        if (lockTimer <= 0.0f) {
            Entity* player = PlayerEntity(0);
            if (IsActivePlayer(player) && EntityGetState(player, 0) == kCharState_Riding)
                SetRideHeld(player, false);
        }
    }

    if (flags240 & 0x10)
        return true;
    const bool wasArmed = (flags240 & 0x08) != 0;
    flags240 &= ~0x08;

    for (int i = 0; i < PlayerCount(); ++i) {
        Entity* player = PlayerEntity(i);
        if (!IsActivePlayer(player))
            continue;
        bool found = false;
        if (partBody) {
            const bool riding = EntityGetState(player, 0) == kCharState_Riding && EntityGetState(player, 1) == 1;
            if (riding && CharacterRiddenBody(player) == partBody) {
                if (field_238 > 0.0f) {
                    SetRideHeld(player, true);
                    lockTimer = field_238;
                }
                found = true;
            } else if (CharacterSupportBody(player) == partBody) {
                found = true;
            }
        }
        if (!found && targetSpline && EntityGetState(player, 0) == 3) {
            uint32_t kind = 0;
            found = static_cast<Character*>(player)->AttachedSpline(nullptr, nullptr, &kind) == targetSpline &&
                    kind >= 2 && kind <= 15;
        }
        if (found) {
            field_234 = i;
            flags240 |= 0x08;
            break;
        }
    }

    const bool armed = (flags240 & 0x08) != 0;
    if (armed == wasArmed)
        return true;

    const int state = EntityGetState(this, 0);
    const float time = EntityStateTime(this, 0);
    // Switches the script to `scriptState` and, unless its busy variable
    // says otherwise, to `slot` at once; otherwise (no script, no variable, or busy)
    // the sequence runs on to `fallbackSlot`, starting as far back as the
    // time already spent (or the slot's duration).
    auto respond = [&](uint32_t scriptState, int slot, int fallbackSlot, int timedState, int durationSlot) {
        if (animScript) {
            if (slotTimer)
                slotTimer->SetFloat(sounds[durationSlot].duration);
            animScript->SetStateAndUpdate(scriptState);
            ape::ApeAnimScriptVar* busy = animScript->FindVar(kVar_Busy);
            if (busy && busy->GetType() == ape::AnimScriptVarType::Int && busy->GetInt() == 0) {
                PlaySlot(slot, false);
                EntitySetStateTime(this, 0, 0.0f);
                return;
            }
        }
        const float back = EntityGetState(this, 0) == timedState ? EntityStateTime(this, 0)
                                                                 : sounds[durationSlot].duration;
        PlaySlot(fallbackSlot, false);
        EntitySetStateTime(this, 0, -back);
    };

    if (armed) {
        if ((state >= 4 && time >= 0.0f) || (state >= 1 && time < 0.0f))
            respond(kScript_Armed, 2, 4, 6, 2);
        return true;
    }
    if ((flags240 & 0x20) && ((state >= 1 && time >= 0.0f) || (state >= 4 && time < 0.0f)))
        respond(kScript_Disarmed, 6, 1, 2, 6);
    return true;
}

} // namespace entity
} // namespace sly

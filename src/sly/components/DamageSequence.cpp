// openTIT - <DamageSequence> component (0x002506A8, 0x002D31B8-0x002D4190).
#include "sly/components/DamageSequence.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMath.h"
#include "sly/entity/EntityHooks.h"

#include <algorithm>

namespace sly {
namespace components {

namespace {
constexpr uint32_t kVar_This = ape::NameHash("this");
constexpr uint32_t kMsg_Damaged = ape::NameHash("EntityDamaged");   // posted by ScriptedEntity::Damage
constexpr float kFirstUpdate = 0.0167f;          // NOTE: 0x3F9119CE as float
constexpr uint32_t kVar_Part = ape::NameHash("Child");  // NOTE: variable name unknown
constexpr uint32_t kGroup_DamageSequence = 0xBD27942Du;
// Script states. NOTE: names unknown.
constexpr uint32_t kState_PartOn = ape::NameHash("enable");
constexpr uint32_t kState_PartOff = ape::NameHash("Disable");
constexpr uint32_t kState_HighlightOn = 0x0026D2FDu;
constexpr uint32_t kState_HighlightOff = 0x0021D542u;
constexpr uint32_t kState_OwnerReset = 0x0023BF15u;
constexpr uint32_t kState_OwnerCompleted = 0x00014FBCu;
constexpr uint32_t kState_OwnerStart = ape::NameHash("preview");
// Entity type bit 45: the owner keeps a count of the steps (+0x1D4).
constexpr uint32_t kTypeBit45 = 0x2000u;

uint32_t ChildCount(const entity::Entity* owner)
{
    return owner && owner->children ? owner->children->Count() : 0;
}
} // namespace

// @func 0x002506A8 DamageSequenceComponent::DamageSequenceComponent
// The script's "this" variable refers to the owner's world object (with the
// animation controller in its extra word).
DamageSequenceComponent::DamageSequenceComponent(const DamageSequenceComponentDesc* desc)
    : EntityComponent(desc)
    , stepCount(desc->int18)
    , initTime(desc->initTime)
    , enabledTime(desc->enabledTime)
    , disabledTime(desc->disabledTime)
    , flag29(desc->flag29)
{
    listener.outer = this;
    ape::ApeAnimScriptLibrary* library = desc->script ? ape::ApeAnimScriptLibrary::Get(0) : nullptr;
    ape::ApeAnimScript* source = library ? library->FindScript(desc->script) : nullptr;
    if (source) {
        if (!owner) {
            script = new ape::ApeAnimScriptInstance(source);
            ape::ApeAnimScriptInstance::Register(script);
        } else {
            script = EntityStartScript(owner, source);
        }
        if (script) {
            ape::ApeAnimScriptVar* self = script->FindVar(kVar_This);
            if (self && self->GetType() == ape::AnimScriptVarType::Object && owner) {
                auto* objectVar = static_cast<ape::ApeAnimScriptObjectVar*>(self);
                objectVar->SetSceneObject(owner->object);
                objectVar->SetAnimController(owner->animController);
            }
            script->SetRemoveWhenFinished(false);
            script->Update(kFirstUpdate);
        }
    }
    enabled = desc->startEnabled;
}

// @func 0x002D31B8 DamageSequenceComponent::~DamageSequenceComponent
// @func 0x002D333C DamageSequenceComponent::~DamageSequenceComponent (deleting)
// @func 0x002D33D0 DamageSequenceComponent::Listener::~Listener (thunk)
// @func 0x002D3384 DamageSequenceComponent::Listener::~Listener (deleting thunk)
DamageSequenceComponent::~DamageSequenceComponent()
{
    if (script) {
        script->SetRemoveWhenFinished(true);
        script = nullptr;
    }
}

// @func 0x0025069C DamageSequenceComponent::SetOption
void DamageSequenceComponent::SetOption(bool on)
{
    enabled = on;
}

// @func 0x002D4030 DamageSequenceComponent::OnListenerMessage
// @func 0x002D4190 DamageSequenceComponent::Listener::OnMessage (thunk)
void DamageSequenceComponent::OnListenerMessage(const ListenerMessage& msg)
{
    if (msg.message != kMsg_Damaged || failed)
        return;
    if (nextStep < stepCount && nextStep < (int32_t)steps.Count() && msg.sender == steps[(size_t)nextStep].Part()) {
        ++nextStep;
        if (nextStep == stepCount)
            completed = true;
        return;
    }
    if (phase == 2 || !owner || !owner->children)
        return;
    for (const entity::EntityChildLink& link : *owner->children) {
        if (link.child == msg.sender) {
            completed = false;
            failed = true;
            return;
        }
    }
}

void DamageSequenceComponent::Listener::OnGameMessage(const entity::EntityMessage& msg)
{
    ListenerMessage message;
    message.sender = msg.sender;
    message.message = msg.id;
    message.argument = msg.argument;
    outer->OnListenerMessage(message);
}

void DamageSequenceComponent::BindPart(uint32_t index)
{
    if (!script || index >= ChildCount(owner))
        return;
    ape::ApeAnimScriptVar* var = script->FindVar(kVar_Part);
    if (var && var->GetType() == ape::AnimScriptVarType::Object) {
        entity::Entity* child = (*owner->children)[index].child;
        auto* objectVar = static_cast<ape::ApeAnimScriptObjectVar*>(var);
        objectVar->SetSceneObject(child->object);
        objectVar->SetAnimController(child->animController);
    }
}

// @func 0x002D35A8 DamageSequenceComponent::SetPartState
void DamageSequenceComponent::SetPartState(bool on, uint32_t index)
{
    BindPart(index);
    if (script)
        script->SetStateAndUpdate(on ? kState_PartOn : kState_PartOff);
}

// @func 0x002D33F8 DamageSequenceComponent::SetPartHighlight
void DamageSequenceComponent::SetPartHighlight(bool on, uint32_t index)
{
    BindPart(index);
    if (script)
        script->SetStateAndUpdate(on ? kState_HighlightOn : kState_HighlightOff);
}

// @func 0x002D375C DamageSequenceComponent::ChildUnused
bool DamageSequenceComponent::ChildUnused(uint32_t index) const
{
    const entity::Entity* child = (*owner->children)[index].child;
    for (const Step& step : steps) {
        if (step.Part() == child)
            return false;
    }
    return true;
}

// @func 0x002D3850 DamageSequenceComponent::Update
void DamageSequenceComponent::Update(float dt)
{
    const uint32_t children = ChildCount(owner);
    entity::Entity* player = entity::PlayerEntity(0);
    const bool paused = flag29 == 0 && player && PlayerComponent25State(player) == 2;
    if (!paused) {
        if (failed) {
            // A wrong part was hit: everything back off.
            failed = false;
            phase = 3;
            field_3C = 2;
            steps.Clear();
            ListenerLeaveGroups(&listener);
            for (uint32_t i = 0; i < children; ++i) {
                SetPartState(false, i);
                SetPartHighlight(false, i);
            }
            if (owner && (owner->typeBits[1] & kTypeBit45))
                owner->ResetState();
            if (auto* ownerScript = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript()))
                ownerScript->SetStateAndUpdate(kState_OwnerReset);
        } else if (completed) {
            completed = false;
            phase = 2;
            if (auto* ownerScript = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript()))
                ownerScript->SetStateAndUpdate(kState_OwnerCompleted);
        }
    }

    if (steps.Count() == 0 && children != 0) {
        // A new sequence: the parts in a random order, each once.
        if (stepCount == -1)
            stepCount = int32_t(children);
        // PC: never more steps than parts (a part may be gone by now): the
        // console looks for another unused part forever.
        stepCount = std::min(stepCount, int32_t(children));
        for (int32_t s = 0; s < stepCount; ++s) {
            uint32_t index = 0;
            do {
                index = uint32_t(ape::RandomInt(ape::g_gameRandom, 0, int(children) - 1));
            } while (!ChildUnused(index));
            Step step;
            step.childIndex = int32_t(index);
            step.link = (*owner->children)[index];
            steps.PushBack(step);
        }
        for (uint32_t i = 0; i < children; ++i)
            SetPartState(false, i);
        nextStep = 0;
        timer = initTime;
        ListenerJoinGroup(&listener, kGroup_DamageSequence);
        if (owner->typeBits[1] & kTypeBit45)
            OwnerSetStepCount(owner, stepCount);
        if (auto* ownerScript = static_cast<ape::ApeAnimScriptInstance*>(owner->GetAnimScript()))
            ownerScript->SetStateAndUpdate(kState_OwnerStart);
        phase = 0;
        field_3C = 0;
    }

    if (phase != 0)
        return;
    if (timer != 0.0f)
        timer -= dt;
    if (timer > 0.0f)
        return;
    if (field_3C == 0) {
        field_3C = 1;
        timer = disabledTime;
        if (nextStep < int32_t(steps.Count()))
            SetPartHighlight(true, uint32_t(steps[size_t(nextStep)].childIndex));
    } else if (field_3C == 1) {
        field_3C = 0;
        ++nextStep;
        timer = enabledTime;
        if (nextStep >= stepCount) {
            phase = 1;
            nextStep = 0;
            for (uint32_t i = 0; i < children; ++i) {
                SetPartState(true, i);
                SetPartHighlight(false, i);
            }
        }
    }
}

} // namespace components
} // namespace sly

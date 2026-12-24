// openTIT - Game script commands, eleventh block (RewindHub to the hash 0x881CF70D command).
#include "sly/levels/script/ScriptCommand.h"
#include "ape/core/ApeString.h"
#include "sly/levels/script/ScriptCommands.h"

#include "sly/levels/GameServices.h"
#include "sly/game/GameEvent.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ScriptServices.h"

namespace sly {
namespace levels {

namespace {
constexpr uint32_t kAttrObject = AnimHash("object");
constexpr uint32_t kAttrEntity = AnimHash("Entity");
constexpr uint32_t kAttrLayer = AnimHash("layer");
constexpr uint32_t kAttrLayerFloatVar = 0xA4871DCBu;  // NOTE: name unknown
constexpr uint32_t kAttrReset10 = ape::NameHash("ForceReset");
constexpr uint32_t kAttrReset11 = 0x399AA9F7u;        // NOTE: name unknown
constexpr uint32_t kAttrEntityNameVar = AnimHash("EntityNameVar");
constexpr uint32_t kAttrScoreSenderObject = ape::NameHash("SenderObject");
constexpr uint32_t kAttrScoreSenderEntity = ape::NameHash("SenderEntity");
constexpr uint32_t kAttrScore20 = 0x33D74B44u;        // NOTE: name unknown
constexpr uint32_t kAttrData = AnimHash("Data");
constexpr uint32_t kAttrType = AnimHash("Type");
constexpr uint32_t kAttrState = AnimHash("State");
constexpr uint32_t kAttrClip = AnimHash("clip");
constexpr uint32_t kAttrTarget = AnimHash("Target");
constexpr uint32_t kAttrTargetVar = AnimHash("TargetVar");
constexpr uint32_t kAttrValue = AnimHash("value");
constexpr uint32_t kAttrState28 = 0x9C3FA861u;        // NOTE: name unknown
constexpr uint32_t kAttrAllow = AnimHash("Allow");
constexpr uint32_t kAttrHelpTextType = ape::NameHash("HelpTextType");

// Score event types, by index (console table 0x00F65BF8; entry 0 is "none").
constexpr int kScoreEventTypeCount = 33;
constexpr uint32_t kScoreEventTypes[kScoreEventTypeCount] = {
    0x00000000u, ape::NameHash("Destroy"), ape::NameHash("Collect"), ape::NameHash("Alert"), ape::NameHash("TriggerEnter"), ape::NameHash("TriggerExit"), ape::NameHash("Timer"),
    ape::NameHash("BinocucomPhoto"), ape::NameHash("BinocucomRecord"), ape::NameHash("BinocucomShow"), ape::NameHash("BinocucomTimer"), ape::NameHash("SwitchOn"), ape::NameHash("SwitchOff"), ape::NameHash("gameMechanicComplete"),
    0xAC70D594u, ape::NameHash("rollerFinished"), ape::NameHash("EntityDamaged"), 0xFE2D0293u, 0x65631C62u, ape::NameHash("hitByPushBlock"), 0xDFEA6076u,
    ape::NameHash("pushBlockLocked"), ape::NameHash("DamageFinal"), ape::NameHash("proxyPointReached"), ape::NameHash("damageMoverComplete"), ape::NameHash("damageChainMoverComplete"), ape::NameHash("AttachSpline"), ape::NameHash("entitySleep"),
    ape::NameHash("Custom"), ape::NameHash("BombPocket"), 0xFB0005EAu, 0x5E503067u, ape::NameHash("knockedOffBall"),
};
} // namespace

// ---------------------------------------------------------------------------
// "RewindHub" (NOTE: name from a hash match): no parameters, does nothing in
// the release build.

class RewindHubCommand : public ApeAnimScriptCommand {
public:
    RewindHubCommand();
    ~RewindHubCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;
};

// @func 0x0008582C RewindHubCommand::RewindHubCommand
RewindHubCommand::RewindHubCommand() = default;

// @func 0x0073DF18 RewindHubCommand::~RewindHubCommand
// @func 0x0073DF48 RewindHubCommand::~RewindHubCommand (deleting)
RewindHubCommand::~RewindHubCommand() = default;

// @func 0x0008586C RewindHubCommand::Create
ApeAnimScriptCommand* RewindHubCommand::Create(XmlElement*) const
{
    return new RewindHubCommand();
}

// @func 0x000858EC RewindHubCommand::Execute
void RewindHubCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
}

// ---------------------------------------------------------------------------
// Hash 0x299E87A1 (name unknown): acts on an animation layer of an entity.

class AnimLayerCommand : public ApeAnimScriptCommand {
public:
    AnimLayerCommand();
    ~AnimLayerCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;    // +0x0C "object"
    uint32_t m_entity = 0;    // +0x10 "Entity"
    uint32_t m_layer = 0;     // +0x14 "layer"
    uint32_t m_floatVar = 0;  // +0x18 attribute 0xA4871DCB
};

// @func 0x000858F8 AnimLayerCommand::AnimLayerCommand
AnimLayerCommand::AnimLayerCommand() = default;

// @func 0x00085950 AnimLayerCommand::~AnimLayerCommand
// @func 0x00085980 AnimLayerCommand::~AnimLayerCommand (deleting)
AnimLayerCommand::~AnimLayerCommand() = default;

// @func 0x000859D8 AnimLayerCommand::Create
ApeAnimScriptCommand* AnimLayerCommand::Create(XmlElement* element) const
{
    auto* command = new AnimLayerCommand();
    if (element->GetHash(kAttrObject, &command->m_object, 0) != ape::xml::kQuery_Ok &&
        element->GetHash(kAttrEntity, &command->m_entity, 0) != ape::xml::kQuery_Ok)
        return command;
    element->GetHash(kAttrLayer, &command->m_layer, 0);
    element->GetHash(kAttrLayerFloatVar, &command->m_floatVar, 0);
    return command;
}

// @func 0x00085B10 AnimLayerCommand::Execute
// Reverses the playback direction of an animation layer. With the float
// variable (attribute 0xA4871DCB) the new speed is chosen so that the clip
// plays through in that many seconds. A clip that ends up playing backwards
// and does not loop is moved to its end first.
void AnimLayerCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = nullptr;
    if (m_object != 0) {
        ape::ApeRefCounted* object = instance->ResolveObject(m_object, false);
        if (!object)
            object = instance->ResolveObject(m_object, true);
        if (!object)
            return;
        entity = EntityFromObject(object);
    } else if (m_entity != 0) {
        entity = FindEntity(m_entity);
    }
    void* controller = nullptr;
    if (entity) {
        if (void* character = EntityCharacter(entity))
            controller = CharacterAnimController(character);
    }
    if (!controller)
        controller = ScriptObjectAnimController(instance, m_object);
    if (!controller)
        return;
    void* anim = AnimControllerFindLayer(controller, static_cast<int32_t>(m_layer));
    if (!anim)
        return;

    const float current = AnimSpeed(anim);
    float speed = current;
    if (m_floatVar != 0) {
        ApeAnimScriptVar* var = instance->FindVar(m_floatVar);
        if (var && var->GetType() == AnimScriptVarType::Float) {
            const float seconds = var->GetFloat();
            speed = seconds > 0.0f ? AnimLength(anim) / seconds : 1.0f;
            if (current < 0.0f)
                speed = -speed;
        }
    }
    speed = -speed;
    AnimSetSpeed(anim, speed);
    if (speed < 0.0f && !AnimIsLooping(anim))
        AnimJumpToEnd(anim);
}

// ---------------------------------------------------------------------------
// Hash 0x8D0B7E84 (name unknown): resets parts of a character's state.

class ResetCharacterCommand : public ApeAnimScriptCommand {
public:
    ResetCharacterCommand();
    ~ResetCharacterCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_entity = 0;  // +0x0C "Entity"
    bool m_reset10 = true;  // +0x10 attribute 0x25F79944
    bool m_reset11 = true;  // +0x11 attribute 0x399AA9F7
};

// @func 0x00085608 ResetCharacterCommand::ResetCharacterCommand
ResetCharacterCommand::ResetCharacterCommand() = default;

// @func 0x0073DE90 ResetCharacterCommand::~ResetCharacterCommand
// @func 0x0073DEC0 ResetCharacterCommand::~ResetCharacterCommand (deleting)
ResetCharacterCommand::~ResetCharacterCommand() = default;

// @func 0x00085660 ResetCharacterCommand::Create
ApeAnimScriptCommand* ResetCharacterCommand::Create(XmlElement* element) const
{
    auto* command = new ResetCharacterCommand();
    element->GetHash(kAttrEntity, &command->m_entity, 0);
    element->GetBool(kAttrReset10, &command->m_reset10, command->m_reset10);
    element->GetBool(kAttrReset11, &command->m_reset11, command->m_reset11);
    return command;
}

// @func 0x00085750 ResetCharacterCommand::Execute
void ResetCharacterCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    // The object lookup here checks the "Entity" user tag, not "pEntity".
    WorldObject* entity = nullptr;
    if (ape::ApeRefCounted* object = instance->ResolveObject(m_entity, false)) {
        if (WorldObjectUserTag(object) == kUserTag_EntityAlt)
            entity = static_cast<WorldObject*>(WorldObjectUserData(object));
    }
    if (!entity)
        entity = FindEntity(m_entity);
    if (!entity || !EntityHasClassFlag2(entity, kEntityClass2_Character))
        return;
    if (m_reset10)
        TargetRangePutAwayProps(entity);
    if (m_reset11)
        TargetRangeReleaseAllOwned(entity);
}

// ---------------------------------------------------------------------------
// "ScoreEvent" (NOTE: name from a hash match): reports a game statistics event.

class ScoreEventCommand : public ApeAnimScriptCommand {
public:
    ScoreEventCommand();
    ~ScoreEventCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;         // +0x0C "object"
    uint32_t m_entity = 0;         // +0x10 "Entity"
    uint32_t m_entityNameVar = 0;  // +0x14 "EntityNameVar"
    uint32_t m_hash18 = 0;         // +0x18 attribute "SenderObject"
    uint32_t m_hash1C = 0;         // +0x1C attribute "SenderEntity"
    uint32_t m_hash20 = 0;         // +0x20 attribute 0x33D74B44
    uint32_t m_data = 0;           // +0x24 "Data"
    int32_t m_type = 0;            // +0x28 index of "Type" in kScoreEventTypes
};

// @func 0x00085DB0 ScoreEventCommand::ScoreEventCommand
ScoreEventCommand::ScoreEventCommand() = default;

// @func 0x0073DFA0 ScoreEventCommand::~ScoreEventCommand
// @func 0x0073DFD0 ScoreEventCommand::~ScoreEventCommand (deleting)
ScoreEventCommand::~ScoreEventCommand() = default;

// @func 0x00085E10 ScoreEventCommand::Create
ApeAnimScriptCommand* ScoreEventCommand::Create(XmlElement* element) const
{
    auto* command = new ScoreEventCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrEntityNameVar, &command->m_entityNameVar, command->m_entityNameVar);
    element->GetHash(kAttrScoreSenderObject, &command->m_hash18, command->m_hash18);
    element->GetHash(kAttrScoreSenderEntity, &command->m_hash1C, command->m_hash1C);
    element->GetHash(kAttrScore20, &command->m_hash20, command->m_hash20);
    element->GetHash(kAttrData, &command->m_data, command->m_data);
    uint32_t type = 0;
    if (element->GetHash(kAttrType, &type, 0) == ape::xml::kQuery_Ok) {
        for (int i = 0; i < kScoreEventTypeCount; ++i) {
            if (kScoreEventTypes[i] == type) {
                command->m_type = i;
                break;
            }
        }
    }
    return command;
}

// @func 0x00086000 ScoreEventCommand::Execute
// Posts a statistics game event about an entity ("object"/"Entity", or the
// entity named by "EntityNameVar") caused by another (attribute "SenderObject"
// object, or the entity named by 0x33D74B44 / "SenderEntity"). The event type is
// the index of "Type".
void ScoreEventCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    auto entityByName = [instance](uint32_t nameVar, uint32_t name) {
        if (nameVar != 0) {
            ApeAnimScriptVar* var = instance->FindVar(nameVar);
            if (var && var->GetType() == AnimScriptVarType::Hash && var->GetHash() != 0)
                name = var->GetHash();
        }
        return FindEntity(name);
    };
    WorldObject* entity = EntityFromVar(instance, m_object);
    if (!entity)
        entity = entityByName(m_entityNameVar, m_entity);
    WorldObject* source = EntityFromVar(instance, m_hash18);
    if (!source)
        source = entityByName(m_hash20, m_hash1C);

    if (m_type == 0)
        return;
    auto ownerName = [](const WorldObject* e) {
        const WorldObject* parent = EntityAttachParent(e);
        return parent ? EntityName(parent) : 0u;
    };
    GameEvent event;
    uint8_t player = 0;
    if (m_type == kEvent_1C) {
        if (entity)
            InitEvent1C(event, m_data, EntityDefName(entity), EntityName(entity));
        else
            InitEvent1C(event, m_data, 0, 0);
    } else {
        if (!entity)
            return;
        if (EntityClassBits(entity) & 1)
            player = EntityPlayerByte(entity);
        switch (m_type) {
        case kEvent_10:
            InitEvent10(event, source, EntityDefName(entity), EntityName(entity), ownerName(entity));
            break;
        case kEvent_0B:
            InitEvent0B(event, source, EntityName(entity), ownerName(entity));
            break;
        case kEvent_04:
            InitEvent04(event, source, EntityName(entity), ownerName(entity));
            break;
        case kEvent_03:
            InitEvent03(event, source, EntityDefName(entity), EntityName(entity), ownerName(entity));
            break;
        case kEvent_01:
            InitEvent01(event, source, EntityDefName(entity), EntityName(entity), ownerName(entity), 0, 0);
            break;
        default:
            return;
        }
    }
    GameWorldPostEvent(player, event);
}

// ---------------------------------------------------------------------------
// Hash 0x2FE3EEC7 (name unknown): state/clip query on an entity with a target.

class EntityStateTargetCommand : public ApeAnimScriptCommand {
public:
    EntityStateTargetCommand();
    ~EntityStateTargetCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_entity = 0;     // +0x0C "Entity"
    uint32_t m_object = 0;     // +0x10 "object"
    uint32_t m_state = 0;      // +0x14 "State"
    uint32_t m_clip = 0;       // +0x18 "clip"
    uint32_t m_target = 0;     // +0x1C "Target"
    uint32_t m_targetVar = 0;  // +0x20 "TargetVar"
    float m_value = 0.0f;      // +0x24 "value"
    bool m_flag28 = false;     // +0x28 attribute 0x9C3FA861
};

// @func 0x000864C8 EntityStateTargetCommand::EntityStateTargetCommand
EntityStateTargetCommand::EntityStateTargetCommand() = default;

// @func 0x0073E028 EntityStateTargetCommand::~EntityStateTargetCommand
// @func 0x0073E058 EntityStateTargetCommand::~EntityStateTargetCommand (deleting)
EntityStateTargetCommand::~EntityStateTargetCommand() = default;

// @func 0x00086528 EntityStateTargetCommand::Create
ApeAnimScriptCommand* EntityStateTargetCommand::Create(XmlElement* element) const
{
    auto* command = new EntityStateTargetCommand();
    element->GetHash(kAttrEntity, &command->m_entity, 0);
    element->GetHash(kAttrObject, &command->m_object, command->m_object);
    element->GetHash(kAttrState, &command->m_state, command->m_state);
    element->GetHash(kAttrClip, &command->m_clip, command->m_clip);
    element->GetHash(kAttrTarget, &command->m_target, command->m_target);
    element->GetHash(kAttrTargetVar, &command->m_targetVar, command->m_targetVar);
    element->GetFloat(kAttrValue, &command->m_value, command->m_value);
    element->GetBool(kAttrState28, &command->m_flag28, command->m_flag28);
    return command;
}

// @func 0x000866D4 EntityStateTargetCommand::Execute
// Tells an entity's listener to enter a state with a clip and a target
// (the int variable "TargetVar" overrides "Target" when non-zero).
void EntityStateTargetCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = m_entity != 0 ? ResolveEventEntity(instance, m_entity) : nullptr;
    if (!entity && m_object != 0)
        entity = EntityFromObject(instance->ResolveObject(m_object, false));

    uint32_t target = m_target;
    if (m_targetVar != 0) {
        ApeAnimScriptVar* var = instance->FindVar(m_targetVar);
        if (var && var->GetType() == AnimScriptVarType::Int && var->GetInt() != 0)
            target = static_cast<uint32_t>(var->GetInt());
    }
    if (!entity) {
        if (!m_flag28)
            ScriptWarning("EntityStateTarget: no entity %s", m_entity != 0 ? m_entity : m_object);
        return;
    }
    EntityListenerSetState(entity, m_state, m_clip, target, m_value);
}

// ---------------------------------------------------------------------------
// Hash 0xCB0BC14E (name unknown): sets bit 3 of the game world option byte +0x2D.

class AllowWorldOptionCommand : public ApeAnimScriptCommand {
public:
    AllowWorldOptionCommand();
    ~AllowWorldOptionCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    bool m_allow = true;  // +0x0C "Allow"
};

// @func 0x000868A0 AllowWorldOptionCommand::AllowWorldOptionCommand
AllowWorldOptionCommand::AllowWorldOptionCommand() = default;

// @func 0x000868E8 AllowWorldOptionCommand::~AllowWorldOptionCommand
// @func 0x00086918 AllowWorldOptionCommand::~AllowWorldOptionCommand (deleting)
AllowWorldOptionCommand::~AllowWorldOptionCommand() = default;

// @func 0x00086970 AllowWorldOptionCommand::Create
ApeAnimScriptCommand* AllowWorldOptionCommand::Create(XmlElement* element) const
{
    auto* command = new AllowWorldOptionCommand();
    element->GetBool(kAttrAllow, &command->m_allow, true);
    return command;
}

// @func 0x00086A18 AllowWorldOptionCommand::Execute
void AllowWorldOptionCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    SetGameWorldFlag2D(0x08, m_allow);
}

// ---------------------------------------------------------------------------
// Hash 0x881CF70D (name unknown): sets a mode of an entity's binocucom.

class BinocucomModeCommand : public ApeAnimScriptCommand {
public:
    BinocucomModeCommand();
    ~BinocucomModeCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;  // +0x0C "object"
    uint32_t m_entity = 0;  // +0x10 "Entity"
    uint32_t m_mode = 0;    // +0x14 attribute "HelpTextType"
};

// @func 0x00086DD8 BinocucomModeCommand::BinocucomModeCommand
BinocucomModeCommand::BinocucomModeCommand() = default;

// @func 0x0073E0B0 BinocucomModeCommand::~BinocucomModeCommand
// @func 0x0073E0E0 BinocucomModeCommand::~BinocucomModeCommand (deleting)
BinocucomModeCommand::~BinocucomModeCommand() = default;

// @func 0x00086E28 BinocucomModeCommand::Create
ApeAnimScriptCommand* BinocucomModeCommand::Create(XmlElement* element) const
{
    auto* command = new BinocucomModeCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, 0);
    element->GetHash(kAttrHelpTextType, &command->m_mode, 0);
    return command;
}

// @func 0x00086F18 BinocucomModeCommand::Execute
void BinocucomModeCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (m_mode == 0)
        return;
    WorldObject* entity = ResolveEntity(instance, m_object, m_entity);
    if (!entity)
        return;
    if (void* binocucom = PlayerBinocucom(entity))
        BinocucomSetMode(binocucom, m_mode);
}

// ---------------------------------------------------------------------------

void RegisterScriptCommandsM()
{
    auto& prototypes = ape::CommandPrototypes();
    prototypes.Add(AnimHash("RewindHub"), new RewindHubCommand());
    prototypes.Add(0x299E87A1u, new AnimLayerCommand());
    prototypes.Add(0x8D0B7E84u, new ResetCharacterCommand());
    prototypes.Add(AnimHash("ScoreEvent"), new ScoreEventCommand());
    // #105 (hash 0xA80527F2, "SendEvent") is registered by RegisterScriptCommandsEvent().
    prototypes.Add(0x2FE3EEC7u, new EntityStateTargetCommand());
    prototypes.Add(0xCB0BC14Eu, new AllowWorldOptionCommand());
    prototypes.Add(0x881CF70Du, new BinocucomModeCommand());
}

} // namespace levels
} // namespace sly

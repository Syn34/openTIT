// openTIT - FX and push-block trigger volumes.
#include "sly/objects/TriggerFx.h"
#include "sly/objects/EntityPlacements.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/levels/script/ScriptCommand.h"
#include "sly/objects/TriggerTuning.h"
#include "sly/objects/TriggerTypes.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/FxComponent.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"

#include <algorithm>

namespace sly {
namespace objects {

namespace {
constexpr uint32_t kAttr_ScriptLifetimeName = ape::NameHash("ScriptLifetime");
constexpr size_t kFxTextCapacity = 16;
// Script variable / states of the lifetime script. NOTE: names unknown.
constexpr uint32_t kScriptVarStaying = ape::NameHash("LastEntityEntered");
constexpr uint32_t kScriptStateStay = ape::NameHash("OnCostumeChange");
constexpr uint32_t kScriptStateDisabled = ape::NameHash("onDisable");
constexpr uint32_t kScriptStateEnabled = ape::NameHash("onEnable");
// Collision filter of push-block volumes.
constexpr uint32_t kPushBlockFilter = 0x15;
// Entity type bit (+0xC4) of push blocks.

// One "X" value sets min and max; otherwise "XMin"/"XMax" are read.
void ReadRange(ape::xml::XmlElement* elem, uint32_t single, uint32_t minAttr, uint32_t maxAttr,
               float& minValue, float& maxValue)
{
    float value = 0.0f;
    if (elem->GetFloat(single, &value, 0.0f) == ape::xml::kQuery_Ok) {
        minValue = value;
        maxValue = value;
        return;
    }
    elem->GetFloat(minAttr, &minValue, minValue);
    elem->GetFloat(maxAttr, &maxValue, maxValue);
}

void ClampRange(float& minValue, float& maxValue)
{
    minValue = std::max(minValue, 0.0f);
    maxValue = std::max(maxValue, 0.0f);
    if (maxValue < minValue)
        maxValue = minValue;
}
} // namespace

void ParseFxTriggerParams(ape::xml::XmlElement* elem, FxTriggerParams& params, const uint32_t (&flagAttrs)[3])
{
    elem->GetHash(kAttr_ScriptLifetimeName, &params.script, params.script);
    for (uint32_t i = 0; i < 3; ++i) {
        bool value = (params.flags & (1u << i)) != 0;
        elem->GetBool(flagAttrs[i], &value, value);
        if (value)
            params.flags |= 1u << i;
    }
    ReadRange(elem, kAttr_FxDelay, kAttr_FxDelayMin, kAttr_FxDelayMax, params.delayMin, params.delayMax);
    ReadRange(elem, kAttr_FxDelay2, kAttr_FxDelay2Min, kAttr_FxDelay2Max, params.delay2Min, params.delay2Max);
    elem->GetHash(kAttr_FxMessage, &params.message, params.message);
    ClampRange(params.delayMin, params.delayMax);
    ClampRange(params.delay2Min, params.delay2Max);
}

// ---------------------------------------------------------------------------
// Definition

FxTriggerDefDesc::FxTriggerDefDesc(const EntityDefDesc& loader, const char* prefix)
    : TriggerDefDesc(kDefClass_FxTrigger | kDefClass_Trigger, loader, prefix)
{
}

// @func 0x0021DEE0 FxTriggerDefDesc::Parse
void FxTriggerDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                             const EntityDefDesc& loader, const EntityDef* parent)
{
    TriggerDefDesc::Parse(root, elem, loader, parent);
    field_20 = 1;
    // An FX parent supplies the defaults (a non-FX parent only drew a warning).
    if (parent && parent->IsClass(kDefClass_FxTrigger))
        params = static_cast<const FxTriggerDef*>(parent)->params;
    ParseFxTriggerParams(elem, params, kFxFlagAttrs);
}

// @func 0x0021E23C CreateFxTriggerDef
EntityDef* CreateFxTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                              const EntityDefDesc& loader, const EntityDef* parent)
{
    FxTriggerDefDesc desc(loader, "TriggerFX_");
    desc.Parse(root, elem, loader, parent);
    return new FxTriggerDef(desc);
}

FxTriggerInstanceDesc::FxTriggerInstanceDesc(const char* instanceName, FxTriggerDef* ownerDef)
    : TriggerInstanceDesc(instanceName, ownerDef)
{
    // NOTE: the console relies on the placement to fill these; the
    // definition's values are used when it does not.
    if (ownerDef)
        params = ownerDef->params;
    texts.reserve(kFxTextCapacity);
}

// @func 0x0021E620 FxTriggerDef::Spawn
Entity* FxTriggerDef::Spawn(EntityPlacement* placement)
{
    if (TriggerPlacementSkips(placement, (placement->flags & kDefClass_FxTrigger) != 0))
        return nullptr;
    FxTriggerInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x80400000u;
    placement->FillInstanceDesc(desc);
    FxTrigger* trigger = new ScriptedFxTrigger(desc);
    trigger->OnSpawn();
    return trigger;
}

// ---------------------------------------------------------------------------
// Placement

FxTriggerPlacement::FxTriggerPlacement(const char* placementName)
    : TriggerPlacement(placementName, nullptr, nullptr, true, false, true, false, false, false)
{
    flags |= kDefClass_FxTrigger;
    texts.reserve(kFxTextCapacity);
}

// @func 0x0021E978 ReadFxTriggerPlacement
static void ReadFxTriggerPlacement(ape::xml::XmlElement* elem, FxTriggerPlacement& placement)
{
    ParseTriggerPlacementFlags(elem, placement);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (child->GetNameHash() == kElem_FxTexts)
            levels::ParseTextFieldList(child, placement.texts, kFxTextCapacity);
    }
    ParseFxTriggerParams(elem, placement.params, kFxFlagAttrs);
}

// @func 0x0021ED78 ParseFxTriggerPlacement
EntityPlacement* ParseFxTriggerPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                         const char* name)
{
    (void)root;
    FxTriggerPlacement* placement = new FxTriggerPlacement(name);
    ReadFxTriggerPlacement(elem, *placement);
    return placement;
}

// @func 0x0021EEA4 FxTriggerPlacement::FillInstanceDesc
void FxTriggerPlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    TriggerPlacement::FillInstanceDesc(baseDesc);
    auto* typed = TypedDesc<FxTriggerInstanceDesc>(baseDesc, name);
    if (!typed)
        return;
    FxTriggerInstanceDesc& desc = *typed;
    desc.params = params;
    for (const TextField& text : texts)
        desc.texts.push_back(text);
}

// ---------------------------------------------------------------------------
// Entity

// @func 0x0021E3F8 FxTrigger::FxTrigger
// @func 0x0021E5F4 FxTrigger::FxTrigger (thunk)
FxTrigger::FxTrigger(const FxTriggerInstanceDesc& desc)
    : TriggerBase(desc, 0x20, true), m_params(desc.params)
{
    m_hasTexts = !desc.texts.empty();
    // A message the player has already read is not shown again.
    if (m_params.message != 0 && TextDisplayHasSeen(m_params.message)) {
        m_messageShown = true;
        m_messageSeen = true;
    }
    m_scriptDef = ape::ApeAnimScriptLibrary::FindScriptAnywhere(m_params.script, 0, true);
    if (m_scriptDef) {
        m_script = EntityStartScript(this, m_scriptDef);
        if (m_script) {
            ScriptInstanceSetPaused(m_script, false);
            m_scriptRunning = true;
            ScriptSetTriggerVar(m_script, this);
        }
    }
}

// @func 0x0075B7EC ScriptedFxTrigger::~ScriptedFxTrigger
// @func 0x0075B818 ScriptedFxTrigger::~ScriptedFxTrigger (deleting)
ScriptedFxTrigger::~ScriptedFxTrigger() = default;

// @func 0x0021F088 FxTrigger::~FxTrigger
// @func 0x0021F1EC FxTrigger::~FxTrigger (deleting)
FxTrigger::~FxTrigger()
{
    if (m_script)
        ScriptInstanceSetPaused(m_script, true);
}

namespace {
// Script variables / states of the lifetime script. NOTE: names unknown.
constexpr uint32_t kScriptVarLeaving = 0x1ABD6576;
constexpr uint32_t kScriptVarPlayer = ape::NameHash("PlayerIndex");  // 1 / 2 for the two players, 0 otherwise
constexpr uint32_t kScriptVarOccupants = 0x1BE4F82D;
constexpr uint32_t kScriptStateStarted = ape::NameHash("Spawn");
constexpr uint32_t kScriptStateFirstEnter = 0xD126CD47;
constexpr uint32_t kScriptStateEnter = ape::NameHash("OnEnter");
constexpr uint32_t kScriptStateFirstExit = 0x0F0164AF;
constexpr uint32_t kScriptStateExit = ape::NameHash("OnExit");
constexpr uint32_t kScriptStateRepeatEmpty = ape::NameHash("OnExitRepeat");
constexpr uint32_t kScriptStateRepeatOccupied = ape::NameHash("onEnterRepeat");
// Entity flag bit 18: the entity can be decloaked by FX triggers. NOTE: name from use.
constexpr uint32_t kEntFlag_Decloakable = 0x40000;

int32_t PlayerNumber(const Entity* entity)
{
    if (!g_game || !g_game->pausedEntities[1])
        return 0;
    // NOTE: the two words at game +0x1280F0 serve as the players' characters.
    if (entity == g_game->pausedEntities[0])
        return 1;
    if (entity == g_game->pausedEntities[1])
        return 2;
    return 0;
}
} // namespace

bool FxTrigger::MessageAlreadyShown() const
{
    if (m_params.flags & kFxOpt_ShowOnce)
        return true;
    return m_params.message != 0 && TextDisplayHasSeen(m_params.message);
}

// @func 0x0021F4E8 FxTrigger::BeginEffect
void FxTrigger::BeginEffect(Entity* entity)
{
    if (m_params.message != 0)
        TextDisplayMarkSeen(m_params.message);
    if (m_script) {
        if (ScriptGetEntityVar(m_script, kScriptVarLeaving) == entity)
            ScriptSetEntityVar(m_script, kScriptVarLeaving, nullptr);
        ScriptSetEntityVar(m_script, kScriptVarStaying, entity);
        ScriptSetIntVar(m_script, kScriptVarPlayer, PlayerNumber(entity));
        ScriptSetIntVar(m_script, kScriptVarOccupants, OccupantCount());
        if (!m_messageShown)
            ScriptSetState(m_script, kScriptStateFirstEnter);
        ScriptSetState(m_script, kScriptStateEnter);
    }
    m_repeatTimer = ape::RandomRange(m_params.delayMin, m_params.delayMax, ape::g_gameRandom);
    // Cloaked entities are uncloaked (FX mode 1 -> 2).
    if ((m_params.flags & kFxOpt_Decloak) && entity && (entity->flags & kEntFlag_Decloakable)) {
        for (entity::EntityComponent* c = entity->GetComponent(components::kCompDesc_FX); c;
             c = entity->GetComponent(components::kCompDesc_FX, c)) {
            auto* fx = static_cast<components::FxComponent*>(c);
            if (fx->CurrentMode() == components::FxComponent::kMode_Cloak)
                fx->SetMode(components::FxComponent::kMode_Electricity);
        }
    }
    m_messageShown = true;
}

// @func 0x0021FB38 FxTrigger::EndEffect
void FxTrigger::EndEffect(Entity* entity)
{
    if (m_script) {
        if (ScriptGetEntityVar(m_script, kScriptVarStaying) == entity)
            ScriptSetEntityVar(m_script, kScriptVarStaying, nullptr);
        ScriptSetEntityVar(m_script, kScriptVarLeaving, entity);
        ScriptSetIntVar(m_script, kScriptVarPlayer, PlayerNumber(entity));
        ScriptSetIntVar(m_script, kScriptVarOccupants, OccupantCount());
        if (!m_messageSeen)
            ScriptSetState(m_script, kScriptStateFirstExit);
        ScriptSetState(m_script, kScriptStateExit);
    }
    m_messageSeen = true;
    m_repeatTimer = ape::RandomRange(m_params.delay2Min, m_params.delay2Max, ape::g_gameRandom);
}

// @func 0x0021F240 FxTrigger::Update
bool FxTrigger::Update(float dt)
{
    if (m_scriptRunning) {
        if (m_script) {
            if (m_hasTexts && Volume())
                ScriptApplyNamedPlacement(m_script, ape::HashNameNoCase(GetDebugName()));
            ScriptSetState(m_script, kScriptStateStarted);
        }
        m_scriptRunning = false;
    }
    if (IsEnabled() && m_repeatTimer > 0.0f) {
        m_repeatTimer -= dt;
        if (m_repeatTimer <= 0.0f) {
            m_repeatTimer = 0.0f;
            const bool empty = OccupantCount() == 0;
            if (m_script)
                ScriptSetState(m_script, empty ? kScriptStateRepeatEmpty : kScriptStateRepeatOccupied);
            m_repeatTimer = empty ? ape::RandomRange(m_params.delay2Min, m_params.delay2Max, ape::g_gameRandom)
                                  : ape::RandomRange(m_params.delayMin, m_params.delayMax, ape::g_gameRandom);
        }
    }
    return TriggerBase::Update(dt);
}

// @func 0x0021F9E8 FxTrigger::OnEnter
void FxTrigger::OnEnter(Entity* entity)
{
    if (m_params.flags & kFxOpt_AskEntity) {
        // NOTE: the console hands the trigger to the entity's slot 56.
        const bool accepted = entity->Slot56() != 0;
        if (((m_params.flags & kFxOpt_ShowOnce) && m_messageShown) || !accepted)
            return;
    }
    TriggerBase::OnEnter(entity);
    if (MessageAlreadyShown() && m_messageShown)
        return;
    BeginEffect(entity);
}

// @func 0x0021FF58 FxTrigger::OnExit
void FxTrigger::OnExit(Entity* entity)
{
    if (!(MessageAlreadyShown() && m_messageSeen))
        EndEffect(entity);
    TriggerBase::OnExit(entity);
}

// NOTE: PC only. The console leaves the trigger silently (0x0020EF60) when the
// player's character is exchanged inside it: Entity::Release takes it off the
// triggers before its body goes, and the body's leave report is dropped because
// the character is dead by then (0x0020F400). A hint the trigger's script had put
// up without an end time ("O Interact" of the first roofs) then stayed on the
// screen for the next character. The exit states are not run: they may do more.
void FxTrigger::RemoveOccupant(Entity* entity)
{
    const bool player = entity && EntityIsPlayer(entity);
    TriggerBase::RemoveOccupant(entity);
    if (!player || !m_script)
        return;
    for (const Entity* occupant : m_occupants)
        if (EntityIsPlayer(occupant))
            return;
    hud::TakeBackScriptTexts(m_script);
}

// @func 0x00220024 FxTrigger::OnStay
void FxTrigger::OnStay(Entity* entity)
{
    if (!m_script)
        return;
    ScriptSetEntityVar(m_script, kScriptVarStaying, entity);
    ScriptSetState(m_script, kScriptStateStay);
}

// @func 0x00220190 FxTrigger::SetEnabled
void FxTrigger::SetEnabled(bool enabled)
{
    if (enabled != IsEnabled() && m_script)
        ScriptSetState(m_script, enabled ? kScriptStateEnabled : kScriptStateDisabled);
    ChangeEnabled(enabled);
}

// @func 0x00220158 FxTrigger::IsDebugDisplayed
bool FxTrigger::IsDebugDisplayed() const
{
    return TriggerDebugSwitch(g_debugDisplayTriggerFX.Get());
}

// @func 0x002202BC FxTrigger::RestartScript
void FxTrigger::RestartScript()
{
    if (m_params.script == 0 || (m_scriptDef && m_script))
        return;
    if (m_script) {
        ScriptInstanceSetPaused(m_script, true);
        m_script = nullptr;
    }
    m_scriptDef = ape::ApeAnimScriptLibrary::FindScriptAnywhere(m_params.script, 0, true);
    if (!m_scriptDef)
        return;
    m_script = EntityStartScript(this, m_scriptDef);
    if (m_script) {
        ScriptInstanceSetPaused(m_script, false);
        m_scriptRunning = true;
        ScriptSetTriggerVar(m_script, this);
    }
}

// ---------------------------------------------------------------------------
// Push block

// @func 0x00221760 PushBlockTriggerDefDesc::Parse
static void ParsePushBlockDefDesc(FxTriggerDefDesc& desc, ape::xml::XmlElement* root,
                                  ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                  const EntityDef* parent)
{
    desc.Parse(root, elem, loader, parent);
    desc.field_20 = 1;
    // (A parent that is not a push-block trigger only drew a warning.)
}

// @func 0x002217E0 CreatePushBlockTriggerDef
EntityDef* CreatePushBlockTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                     const EntityDefDesc& loader, const EntityDef* parent)
{
    FxTriggerDefDesc desc(loader, "TriggerPushBlock_");
    desc.typeBits = kTrigType_PushBlock;
    ParsePushBlockDefDesc(desc, root, elem, loader, parent);
    return new PushBlockTriggerDef(desc);
}

// @func 0x002219A8 PushBlockTriggerDef::Spawn
Entity* PushBlockTriggerDef::Spawn(EntityPlacement* placement)
{
    if (TriggerPlacementSkips(placement, (placement->typeBits & kTrigType_PushBlock) != 0))
        return nullptr;
    FxTriggerInstanceDesc desc(InstanceName(placement), this);
    desc.typeBits[0] |= 0x80400000u;
    desc.typeBits[1] |= 0x1u;
    placement->FillInstanceDesc(desc);
    PushBlockTrigger* trigger = new PushBlockTrigger(desc);
    trigger->OnSpawn();
    return trigger;
}

PushBlockTrigger::PushBlockTrigger(const FxTriggerInstanceDesc& desc) : FxTrigger(desc)
{
    if (m_volume)
        VolumeSetCollisionFilter(m_volume, kPushBlockFilter);
}

// @func 0x00221D44 PushBlockTrigger::~PushBlockTrigger
// @func 0x00221D70 PushBlockTrigger::~PushBlockTrigger (deleting)
PushBlockTrigger::~PushBlockTrigger() = default;

// @func 0x00221DD0 PushBlockTrigger::OnEnter
void PushBlockTrigger::OnEnter(Entity* entity)
{
    if (entity && (entity->HasTypeBit(kType_Pushable)))
        FxTrigger::OnEnter(entity);
}

// @func 0x00221E44 PushBlockTrigger::OnExit
void PushBlockTrigger::OnExit(Entity* entity)
{
    if (!entity || !(entity->HasTypeBit(kType_Pushable)))
        return;
    // The console inlines FxTrigger::OnExit here (end the effect unless the
    // message was already seen, then the base leave).
    FxTrigger::OnExit(entity);
}

} // namespace objects
} // namespace sly

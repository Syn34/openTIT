// openTIT - The placement loader: one placement per entity element of a
// level file, built by the loader of the element's class.
#include "sly/objects/EntityPlacements.h"
#include "sly/objects/Trigger.h"
#include "sly/objects/TriggerCamera.h"
#include "sly/objects/TriggerEnv.h"
#include "sly/objects/TriggerFx.h"
#include "sly/objects/TriggerTypes.h"
#include "sly/game/ObjectHelpers.h"

#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"

namespace sly {
namespace objects {

// TriggerDeath.h and TriggerEnv.h cannot both be included (their attribute
// constants clash); the death trigger loader is declared here.
EntityPlacement* ParseDeathTriggerPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                            const char* name);

namespace {

// The common attributes every placement element may carry.
constexpr uint32_t kAttr_Field7C   = ape::NameHash("CullDist");
constexpr uint32_t kAttr_Field80   = 0x01B6B516u;
constexpr uint32_t kAttr_Bit29     = 0x1E0C8C0Cu;
constexpr uint32_t kElem_Attachments = ape::NameHash("EntityChildren");
constexpr uint32_t kElem_Bindings  = ape::NameHash("ScriptLifetimeVars");

// ParseInputMoverActorPlacement (0x001D7D98) lives in EntityPlacements.cpp.

// Inline in the loader (element "EntitySimple").
EntityPlacement* ParseEntitySimplePlacement(ape::xml::XmlElement* elem, const char* name, EntityDef* def)
{
    auto* placement = new EntitySimplePlacement(name, def, nullptr, ape::world::kWorldIdentity,
                                          ape::world::kWorldUnitScale, true, false);
    elem->GetHash(ape::NameHash("ScriptLifetime"), &placement->scriptLifetime, placement->scriptLifetime);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (child->GetNameHash() != kElem_Bindings)
            continue;
        for (ape::xml::XmlElement* item = child->FirstChildElement(); item; item = item->NextSiblingElement()) {
            ScriptPropertyOverride binding;
            if (!ParseScriptBinding(item, &binding))
                continue;
            if (placement->bindings.Count() >= placement->bindings.Capacity())
                break;
            placement->bindings.PushBack(binding);
        }
    }
    return placement;
}

using ClassLoader = EntityPlacement* (*)(ape::xml::XmlElement*, ape::xml::XmlElement*, const char*, EntityDef*);
using TriggerLoader = EntityPlacement* (*)(ape::xml::XmlElement*, ape::xml::XmlElement*, const char*);

// Which definition word a loader checks before taking the associated
// definition as its own (EntityDef classBits / typeBits / registryFlags).
enum DefWord { kWord_Class, kWord_Type, kWord_Registry };

struct ClassEntry {
    uint32_t element;
    ClassLoader load;
    DefWord word;
    uint32_t mask;
};

// Loaders of the entity classes, by element name hash.
const ClassEntry kClassLoaders[] = {
    {ape::NameHash("Turret"), ParseTurretActorPlacement, kWord_Type, 0x2000000},
    {0x93DEF0C4u, ParseActorPlacement, kWord_Class, 0x4},
    {ape::NameHash("Dispenser"), ParseActorPlacement, kWord_Class, 0x4},
    {0x044344C9u, ParseActorPlacement, kWord_Class, 0x4},
    {ape::NameHash("Receptacle"), ParseActorPlacement, kWord_Class, 0x4},
    {ape::NameHash("Spotlight"), ParseActorPlacement, kWord_Class, 0x4},
    {ape::NameHash("Roller"), ParseRollerActorPlacement, kWord_Type, 0x40000},
    {ape::NameHash("PullHook"), ParsePullHookActorPlacement, kWord_Type, 0x10000},
    {ape::NameHash("DamageMover"), ParseDamageMoverActorPlacement, kWord_Type, 0x4000},
    {ape::NameHash("BreakableChain"), ParseBreakableChainPlacement, kWord_Type, 0x400},
    {ape::NameHash("AlterEgo"), ParseCompoundEntityPlacement, kWord_Class, 0x400},
    {ape::NameHash("Projectile"), ParsePhysicalEntityPlacement, kWord_Class, 0x2000},
    {ape::NameHash("ProjectileMissile"), ParsePhysicalEntityPlacement, kWord_Class, 0x2000},
    {ape::NameHash("SystemCrackerDrone"), ParseSystemCrackerDronePlacement, kWord_Class, 0x200},
    {ape::NameHash("GadgetTriggerDamage"), ParseDamageVolumeActorPlacement, kWord_Type, 0x400000},
    {ape::NameHash("PlayerTurret"), ParsePlayerTurretPlacement, kWord_Type, 0x40000000},
    {ape::NameHash("Damageable"), ParseScriptedEntityPlacement, kWord_Class, 0x2},
    {ape::NameHash("Item"), ParseItemPlacement, kWord_Class, 0x20},
    {ape::NameHash("ItemCollect"), ParseItemPlacement, kWord_Class, 0x20},
    {ape::NameHash("SentryLight"), ParseGadgetActorPlacement, kWord_Type, 0x80000},
    {ape::NameHash("Gadget"), ParseGadgetActorPlacement, kWord_Type, 0x80000},
    {ape::NameHash("DmgSwitch"), ParseDamageSwitchActorPlacement, kWord_Type, 0x100000},
    {ape::NameHash("BentleyRemote"), ParseBentleyRemotePlacement, kWord_Class, 0x1000},
    {ape::NameHash("Spark"), ParseRigidPropPlacement, kWord_Class, 0x80},
    {ape::NameHash("Chain"), ParseChainPlacement, kWord_Type, 0x800},
    {ape::NameHash("Safe"), ParseSafePlacement, kWord_Type, 0x10000000},
    {ape::NameHash("Rope"), ParseRopePlacement, kWord_Type, 0x1000},
    {ape::NameHash("TgtRange"), ParseTargetRangeActorPlacement, kWord_Registry, 0x8},
    {ape::NameHash("Springboard"), ParseSpringboardActorPlacement, kWord_Type, 0x200},
    {ape::NameHash("AlterEgoEnemy"), ParseAlterEgoPlacement, kWord_Class, 0x800},
    {ape::NameHash("PressSwitch"), ParsePressSwitchActorPlacement, kWord_Type, 0x200000},
    {ape::NameHash("PressDeactivate"), ParsePressDeactivateActorPlacement, kWord_Type, 0x1000000},
    {0x201FA54Fu, ParseActorGroupPlacement, kWord_Type, 0x2000},
    {ape::NameHash("InputMover"), ParseInputMoverActorPlacement, kWord_Registry, 0x1},
    {ape::NameHash("TimedSteal"), ParseTimedStealPropPlacement, kWord_Registry, 0x10},
    {ape::NameHash("RadiusActivate"), ParseRadiusActivateActorPlacement, kWord_Type, 0x4000000},
    {ape::NameHash("PushBlock"), ParsePushBlockPlacement, kWord_Type, 0x20000},
    {ape::NameHash("SystemCrackerShip"), ParseSystemCrackerShipPlacement, kWord_Class, 0x100},
};

struct TriggerEntry {
    uint32_t element;
    TriggerLoader load;
};

// Trigger volumes: their loaders take no definition.
const TriggerEntry kTriggerLoaders[] = {
    {ape::NameHash("TriggerFiltered"), ParseFilteredTriggerPlacement},
    {ape::NameHash("TriggerDeath"), ParseDeathTriggerPlacement},
    {ape::NameHash("TriggerJob"), ParseJobTriggerPlacement},
    {ape::NameHash("TriggerFx"), ParseFxTriggerPlacement},
    {ape::NameHash("TriggerDamage"), ParseDamageTriggerPlacement},
    {ape::NameHash("TriggerCamera"), ParseCameraTriggerPlacement},
    // The plain trigger loader serves every other trigger element.
    {ape::NameHash("TriggerAlert"), ParseTriggerPlacement},
    {0x8782E7E5u, ParseTriggerPlacement},
    {ape::NameHash("TriggerUpdateEnable"), ParseTriggerPlacement},
    {ape::NameHash("TriggerCrawl"), ParseTriggerPlacement},
    {ape::NameHash("TriggerJumpDir"), ParseTriggerPlacement},
    {ape::NameHash("TriggerCameraBehavior"), ParseTriggerPlacement},
    {ape::NameHash("Trigger"), ParseTriggerPlacement},
    {ape::NameHash("TriggerAmbientSound"), ParseTriggerPlacement},
    {ape::NameHash("TriggerSoundZone"), ParseTriggerPlacement},
    {ape::NameHash("TriggerWind"), ParseTriggerPlacement},
    {ape::NameHash("TriggerPushBlock"), ParseTriggerPlacement},
    {ape::NameHash("TriggerWeather"), ParseTriggerPlacement},
};

uint32_t DefWordOf(const EntityDef* def, DefWord word)
{
    switch (word) {
    case kWord_Class: return def->classBits;
    case kWord_Type: return def->typeBits;
    case kWord_Registry: return def->registryFlags;
    }
    return 0;
}

} // namespace

// @func 0x000CC920 LoadEntityPlacement
EntityPlacement* LoadEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    // A warning with the document path is printed for each failure (stripped).
    const char* name = elem->GetString("name");
    if (!name)
        return nullptr;
    const uint32_t nameHash = ape::HashNameNoCase(name);
    if (entity::FindEntityPlacement(nameHash))
        return nullptr;

    EntityDef* associated = nullptr;
    const char* defName = elem->GetString("associatedDef");
    if (defName && defName[0] != '\0')
        associated = entity::FindEntityDef(ape::HashNameNoCase(defName));
    if (defName && *defName && !associated)
        LogMissing("entity definition", defName, 0, elem->GetString("name"));

    const uint32_t element = elem->GetNameHash();
    EntityPlacement* placement = nullptr;
    bool known = false;
    for (const ClassEntry& entry : kClassLoaders) {
        if (entry.element != element)
            continue;
        EntityDef* def = (associated && (DefWordOf(associated, entry.word) & entry.mask)) ? associated : nullptr;
        placement = entry.load(root, elem, name, def);
        known = true;
        break;
    }
    if (!known) {
        for (const TriggerEntry& entry : kTriggerLoaders) {
            if (entry.element != element)
                continue;
            placement = entry.load(root, elem, name);
            known = true;
            break;
        }
    }
    if (!known && element == ape::NameHash("EntitySimple")) {
        EntityDef* def = (associated && (associated->registryFlags & 0x40)) ? associated : nullptr;
        placement = ParseEntitySimplePlacement(elem, name, def);
        known = true;
    }
    if (!known)
        return nullptr;   // unknown element (warning stripped)

    if (placement) {
        elem->GetFloat(kAttr_Field7C, &placement->cullDist, placement->cullDist);
        elem->GetFloat(kAttr_Field80, &placement->field_80, placement->field_80);
        bool bit29 = (placement->bits84 & 0x20000000u) != 0;
        elem->GetBool(kAttr_Bit29, &bit29, bit29);
        placement->bits84 = (placement->bits84 & ~0x20000000u) | (bit29 ? 0x20000000u : 0u);
        entity::RegisterEntityPlacement(nameHash, placement);
        if (ape::xml::XmlElement* attachments = elem->FirstChildElement(kElem_Attachments))
            entity::ParseEntityAttachments(root, attachments, placement->attachments);
    }
    return placement;
}

} // namespace objects
} // namespace sly

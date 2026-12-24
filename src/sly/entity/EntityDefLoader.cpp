// openTIT - The entity definition loader: one child element of an entity
// file's definition list becomes one EntityDef of the class the element
// names.
//
// The loader reads the attributes every definition shares into an
// EntityDefDesc (taking the defaults from a "from" parent definition) and
// hands it to the factory of the element's class. Each factory builds its own
// description from it, parses its own attributes and constructs the
// definition.
#include "sly/entity/ActorDefLoaders.h"
#include "sly/objects/TriggerCameraBehavior.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/Character.h"
#include "sly/entity/LaserFieldEntity.h"
#include "sly/entity/MiscEntities.h"
#include "sly/entity/WestBoss.h"
#include "sly/gameplay/DragonSequence.h"
#include "sly/gameplay/MegaKnightBehavior.h"
#include "sly/levels/ai/AICharacter.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/PropObjectEntity.h"

#include "ape/core/ApeString.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "ape/xml/ApeXml.h"

#include <cstdio>

namespace sly {

// The trigger factories (sly/objects; their headers define overlapping
// attribute constants, so they are declared here).
namespace objects {
#define DECLARE_DEF_FACTORY(name)                                                                                 \
    entity::EntityDef* name(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,                               \
                            const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
DECLARE_DEF_FACTORY(CreateTriggerDef);
DECLARE_DEF_FACTORY(CreateCrawlTriggerDef);
DECLARE_DEF_FACTORY(CreateAlertTriggerDef);
DECLARE_DEF_FACTORY(CreateFilteredTriggerDef);
DECLARE_DEF_FACTORY(CreateUpdateEnableTriggerDef);
DECLARE_DEF_FACTORY(CreateJumpDirTriggerDef);
DECLARE_DEF_FACTORY(CreateJobTriggerDef);
DECLARE_DEF_FACTORY(CreateDeathTriggerDef);
DECLARE_DEF_FACTORY(CreateAmbientSoundTriggerDef);
DECLARE_DEF_FACTORY(CreateSoundZoneTriggerDef);
DECLARE_DEF_FACTORY(CreateWindTriggerDef);
DECLARE_DEF_FACTORY(CreateDamageTriggerDef);
DECLARE_DEF_FACTORY(CreatePushBlockTriggerDef);
DECLARE_DEF_FACTORY(CreateFxTriggerDef);
DECLARE_DEF_FACTORY(CreateCameraTriggerDef);
DECLARE_DEF_FACTORY(CreateWeatherTriggerDef);
DECLARE_DEF_FACTORY(CreateWheeledVehicleDef);   // sly/objects/WheeledVehicle.h
DECLARE_DEF_FACTORY(CreateHoverVehicleDef);     // sly/objects/HoverVehicle.h
DECLARE_DEF_FACTORY(CreateSimpleWheeledVehicleDef);   // sly/objects/SimpleWheeledVehicle.h
#undef DECLARE_DEF_FACTORY
} // namespace objects

namespace entity {

namespace {

using DefFactory = EntityDef* (*)(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                  const EntityDef* parent);

// Child elements of a definition element.
constexpr uint32_t kElem_Components  = ape::NameHash("Components");  // component template list
constexpr uint32_t kElem_Component   = ape::NameHash("Component");  // one template (attribute kAttr_Template)
constexpr uint32_t kAttr_Template    = ape::NameHash("Name");
constexpr uint32_t kElem_Attachments = ape::NameHash("EntityChildren");

// Shared attributes.
constexpr uint32_t kAttr_Flags[8] = {0xCA8DBA6Bu, ape::NameHash("NoClone"), 0x71362F02u, 0x6611E802u,
                                     0x3395D35Bu, 0x1E0C8C0Cu, 0xE90F4FE5u, 0xC8CB4F86u};
constexpr uint32_t kAttr_Field24        = ape::NameHash("CullDist");
constexpr uint32_t kAttr_Field28        = 0x01B6B516u;
constexpr uint32_t kAttr_PropertyType   = 0x161EABC1u;
constexpr uint32_t kAttr_Field34        = 0xFB89446Eu;
constexpr uint32_t kAttr_HavokSkeleton  = 0x46F408DBu;
constexpr uint32_t kAttr_Field3C        = 0xDD1DC180u;
constexpr uint32_t kAttr_BoundingRadius = 0xE2EA9FD0u;

// Classes built by the loader itself.
constexpr uint32_t kClass_Actor      = 0x93DEF0C4u;   // ActorDef
constexpr uint32_t kClass_Projectile = ape::NameHash("projectile");  // "projectile": PhysicalEntityDef
constexpr uint32_t kClass_Clone      = ape::NameHash("clone");  // "clone": nothing to build, no warning

EntityDef* CreateActorDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                          const EntityDef* parent)
{
    ActorDefDesc desc(loader);
    desc.Parse(root, elem, loader, parent);
    EntityDef* def = new ActorDef(desc);
    delete desc.parts;
    return def;
}

EntityDef* CreatePhysicalEntityDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                   const EntityDefDesc& loader, const EntityDef* parent)
{
    PhysicalEntityDefDesc desc(loader);
    desc.Parse(root, elem, loader, parent);
    return new PhysicalEntityDef(desc);
}

struct DefClass {
    uint32_t elementHash;
    DefFactory factory;
};

// The definition classes by element name hash (the console dispatches with a
// binary search over the same hashes).
const DefClass kDefClasses[] = {
    {kClass_Actor, CreateActorDef},
    {kClass_Projectile, CreatePhysicalEntityDef},
    {ape::NameHash("Roller"), CreateRollerActorDef},
    {ape::NameHash("PullHook"), CreatePullHookActorDef},
    {ape::NameHash("Marker"), CreateGuideMarkerDef},  // the radar path guide
    {ape::NameHash("TriggerCrawl"), objects::CreateCrawlTriggerDef},
    {ape::NameHash("TriggerAlert"), objects::CreateAlertTriggerDef},
    {ape::NameHash("TriggerFiltered"), objects::CreateFilteredTriggerDef},
    {ape::NameHash("Turret"), CreateTurretActorDef},
    {ape::NameHash("TriggerUpdateEnable"), objects::CreateUpdateEnableTriggerDef},
    {ape::NameHash("SimpleWheeledVehicle"), objects::CreateSimpleWheeledVehicleDef},
    {ape::NameHash("TriggerDeath"), objects::CreateDeathTriggerDef},
    {ape::NameHash("MegaKnightBoss"), gameplay::CreateMegaKnightDef},
    {ape::NameHash("DamageMover"), CreateDamageMoverActorDef},
    {ape::NameHash("BreakableChain"), CreateBreakableChainDef},
    {ape::NameHash("HoverVehicle"), objects::CreateHoverVehicleDef},
    {ape::NameHash("AlterEgo"), CreateAlterEgoBentleyDef},
    {ape::NameHash("ProjectileMine"), CreateProjectileMineDef},
    {ape::NameHash("ProjectileMissile"), CreateProjectileDef},
    {ape::NameHash("Dispenser"), CreateDispenserActorDef},
    {ape::NameHash("PlayerTurret"), CreatePlayerTurretDef},  // the player turret prop
    {ape::NameHash("TriggerJumpDir"), objects::CreateJumpDirTriggerDef},
    {ape::NameHash("SystemCrackerDrone"), CreateSystemCrackerDroneDef},
    {ape::NameHash("Teleporter"), CreateTeleporterActorDef},
    {ape::NameHash("GadgetTriggerDamage"), CreateDamageVolumeActorDef},
    {ape::NameHash("SentryLight"), CreateSentryLightActorDef},
    {ape::NameHash("EntitySimple"), CreatePropObjectDef},
    {ape::NameHash("Trigger"), objects::CreateTriggerDef},
    {ape::NameHash("TriggerAmbientSound"), objects::CreateAmbientSoundTriggerDef},
    {ape::NameHash("DmgSwitch"), CreateDamageSwitchActorDef},
    {ape::NameHash("Item"), CreateItemDef},
    {ape::NameHash("TriggerCameraBehavior"), objects::CreateCameraBehaviorTriggerDef},
    {ape::NameHash("DragonBoss"), gameplay::CreateDragonBossDef},
    {ape::NameHash("AIEntity"), levels::ai::CreateAICharacterDef},     // the AI character
    {ape::NameHash("Chain"), CreateChainDef},
    {ape::NameHash("Character"), CreateCharacterDef},
    {ape::NameHash("Safe"), CreateSafeDef},
    {ape::NameHash("Rope"), CreateRopeDef},
    {ape::NameHash("ProjectileSpline"), CreateSplineProjectileDef},
    {ape::NameHash("BentleyRemote"), CreateBentleyRemoteDef},
    {ape::NameHash("Spark"), CreateRigidPropDef},
    {0x044344C9u, CreateInteractivePropDef},
    {ape::NameHash("PressDeactivate"), CreatePressDeactivateActorDef},
    {0x201FA54Fu, CreateActorGroupDef},
    {0x1B733030u, CreateLaserFieldDef},                 // laser field
    {ape::NameHash("TriggerSoundZone"), objects::CreateSoundZoneTriggerDef},
    {ape::NameHash("GadgetTriggerWind"), CreateWindVolumeActorDef},
    {ape::NameHash("AlterEgoEnemy"), CreateAlterEgoDef},
    {ape::NameHash("ItemCollect"), CreateCollectItemDef},
    {ape::NameHash("PressSwitch"), CreatePressSwitchActorDef},
    {ape::NameHash("WestBoss"), CreateWestBossDef},
    {ape::NameHash("TriggerWind"), objects::CreateWindTriggerDef},
    {ape::NameHash("TriggerPushBlock"), objects::CreatePushBlockTriggerDef},
    {ape::NameHash("TgtRange"), CreateTargetRangeActorDef},
    {ape::NameHash("Springboard"), CreateSpringboardActorDef},
    {ape::NameHash("TriggerJob"), objects::CreateJobTriggerDef},
    {ape::NameHash("TimedSteal"), CreateTimedStealPropDef},
    {ape::NameHash("RadiusActivate"), CreateRadiusActivateActorDef},
    {ape::NameHash("WheeledVehicle"), objects::CreateWheeledVehicleDef},
    {ape::NameHash("TriggerCamera"), objects::CreateCameraTriggerDef},
    {ape::NameHash("SystemCrackerShip"), CreateSystemCrackerShipDef},
    {ape::NameHash("TriggerWeather"), objects::CreateWeatherTriggerDef},
    {ape::NameHash("InputMover"), CreateInputMoverActorDef},  // the input mover
    {ape::NameHash("Spotlight"), CreateSearchlightDef},
    {ape::NameHash("TriggerFx"), objects::CreateFxTriggerDef},
    {ape::NameHash("Gadget"), CreateGadgetActorDef},
    {ape::NameHash("PushBlock"), CreatePushBlockDef},
    {ape::NameHash("TriggerDamage"), objects::CreateDamageTriggerDef},
};

} // namespace

// @func 0x000CA038 LoadEntityDef
EntityDef* LoadEntityDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, uint8_t scope)
{
    (void)root;   // only the warnings (stripped) quote the document path
    const uint32_t classHash = elem->IsValid() ? elem->GetNameHash() : 0;

    // A unique name is required.
    const char* name = elem->GetString("name");
    if (!name || FindEntityDef(ape::HashNameNoCase(name)))
        return nullptr;

    // The parent ("from") gives the defaults of the shared fields.
    EntityDefDesc loader;
    loader.name = name;
    loader.loadScope = scope;
    const EntityDef* parent = nullptr;
    const char* parentGeom = "";
    const char* parentTemplate = "";
    bool flagDefaults[8] = {};
    float field24Default = -1.0f;
    float field28Default = -1.0f;
    uint32_t field34Default = 0;
    uint32_t skeletonDefault = 0;
    const char* from = elem->GetString("from");
    if (from && *from) {
        const uint32_t fromHash = ape::HashNameNoCase(from);
        parent = fromHash ? FindEntityDef(fromHash) : nullptr;
        if (!parent)
            return nullptr;
        if (parent->geomDef)
            parentGeom = parent->geomDef->GetName();
        if (parent->templateObject)
            parentTemplate = parent->templateObject->GetName();
        for (int i = 0; i < 8; ++i)
            flagDefaults[i] = (parent->flags >> (31 - i)) & 1;
        field24Default = parent->cullDist;
        field28Default = parent->field_28;
        field34Default = parent->field_78;
        skeletonDefault = parent->havokSkeleton;
    }

    loader.geomName = elem->GetString("objDefName");
    if (!loader.geomName)
        loader.geomName = parentGeom;
    loader.templateName = elem->GetString("objInstName");
    if (!loader.templateName)
        loader.templateName = parentTemplate;
    for (int i = 0; i < 8; ++i)
        elem->GetBool(kAttr_Flags[i], &loader.flags[i], flagDefaults[i]);
    elem->GetFloat(kAttr_Field24, &loader.cullDist, field24Default);
    elem->GetFloat(kAttr_Field28, &loader.field_28, field28Default);
    elem->GetHash(kAttr_PropertyType, &loader.propertyType, 0);
    int32_t field34 = 0;
    elem->GetInt(kAttr_Field34, &field34, int32_t(field34Default));
    loader.field_34 = uint32_t(field34);
    elem->GetHash(kAttr_HavokSkeleton, &loader.havokSkeleton, skeletonDefault);
    elem->GetFloat(kAttr_Field3C, &loader.field_3C, 0.0f);
    elem->GetFloat(kAttr_BoundingRadius, &loader.boundingRadius, -1.0f);

    // Component templates by name.
    ape::ApeTArray<uint32_t>* componentNames = nullptr;
    if (ape::xml::XmlElement* list = elem->FirstChildElement(kElem_Components)) {
        for (ape::xml::XmlElement* child = list->FirstChildElement(kElem_Component); child;
             child = child->NextSiblingElement(kElem_Component)) {
            uint32_t templateName = 0;
            child->GetHash(kAttr_Template, &templateName, 0);
            if (!componentNames)
                componentNames = new ape::ApeTArray<uint32_t>(4);
            componentNames->PushBack(templateName);
        }
    }
    if (componentNames && componentNames->Count() != 0)
        loader.componentNames = &componentNames;

    // Attachment records.
    EntityAttachmentList* attachments = nullptr;
    if (ape::xml::XmlElement* list = elem->FirstChildElement(kElem_Attachments))
        ParseEntityAttachments(root, list, attachments);
    if (attachments && attachments->Count() != 0)
        loader.attachments = &attachments;

    EntityDef* def = nullptr;
    if (classHash != kClass_Clone) {
        DefFactory factory = nullptr;
        for (const DefClass& entry : kDefClasses) {
            if (entry.elementHash == classHash) {
                factory = entry.factory;
                break;
            }
        }
        // Unknown classes only earn a warning (stripped).
        if (factory)
            def = factory(root, elem, loader, parent);
    }

    // The new definition keeps a copy of every attachment record.
    if (def && loader.attachments) {
        for (const EntityAttachmentDesc& record : *attachments) {
            if (!def->attachments)
                def->attachments = new EntityAttachmentList();
            def->attachments->PushBack(record);
        }
    }

    delete attachments;
    delete componentNames;
    return def;
}

// @func 0x00745D88 ActorDefDesc::ActorDefDesc
// @func 0x0074FD80 ActorDefDesc::ActorDefDesc
// NOTE: the console initialiser takes every field as an argument; its callers
// all pass the constants folded in here. 0x0074FD80 is a second out-of-line
// copy (same code, different register allocation) used by the actor class
// loaders.
ActorDefDesc::ActorDefDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_Actor, loader)
{
    geomName = loader.geomName;
    templateName = loader.templateName;
    damageFlags = 0x8200;
    for (int i = 0; i < 5; ++i)
        stageHealth[i] = float(((damageFlags >> 4) & 0xF) - i);
    field_88 = -1.0f;
    navMode = ape::NameHash("Static");
    navObstacleSize = {};
    // Impact .. projectile scales, the four attacker scales and the
    // interaction priority (ActorDef::impactScale onwards).
    static const float kDamageDefaults[15] = {1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.3f, -1.0f, 1.0f,
                                              1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    for (int i = 0; i < 15; ++i)
        damage[i] = kDamageDefaults[i];
    defFlags = 1u << 26;
    for (uint8_t& need : interactionNeeds)
        need = 1;
}

namespace {

// Actor attributes.
constexpr uint32_t kAttr_ActorField88       = ape::NameHash("LifetimeMax");
constexpr uint32_t kAttr_NavMode            = ape::NameHash("ObstacleType");   // also per part
constexpr uint32_t kAttr_NavObstacleSize    = ape::NameHash("NavObstacleSize");
constexpr uint32_t kAttr_InheritParts       = 0xFE139BBCu;
constexpr uint32_t kElem_Part               = ape::NameHash("ColPart");
// Damage scales in ActorDefDesc::damage order (impact .. interaction
// priority). The fourth is only read while the third is positive.
constexpr uint32_t kAttr_Damage[15] = {0x824F3B6Fu, 0x6B5A442Du, 0xAD6099F3u, 0xA274B629u, ape::NameHash("ImpactDamageScalar"),
                                       0x9FF13A0Au, ape::NameHash("ImpactDamageMax"), 0x825857B0u, 0x6C74B00Cu, 0x86D97BF8u,
                                       0x30003446u, 0x3E44F9F5u, 0xFDA86B42u, 0x0D5F7C08u, 0x55B0EB25u};
// Definition flags 31 down to 22.
constexpr uint32_t kAttr_DefFlags[10] = {ape::NameHash("IsAnimated"), ape::NameHash("AnimateOffscreen"), 0xB0D191A7u, 0xF03E41A4u, 0xBD23F15Du,
                                         ape::NameHash("NoTarget"), ape::NameHash("NoRespawn"), ape::NameHash("ObstacleRadar"), ape::NameHash("NoThrowAt"), 0xB2B78B0Fu};
// Part attributes.
constexpr uint32_t kAttr_PartOffset         = ape::NameHash("ColSize");
constexpr uint32_t kAttr_PartField10        = ape::NameHash("ColOffset");
constexpr uint32_t kAttr_PartField24        = ape::NameHash("PartName");
constexpr uint32_t kAttr_PartField30        = 0x07A80994u;
constexpr uint32_t kAttr_PartField40[7] = {ape::NameHash("NaturalFrequency"), ape::NameHash("dampingRatio"), ape::NameHash("maxAngle"), ape::NameHash("maxAngleSoft"),
                                           ape::NameHash("maxAngleHard"), ape::NameHash("ImpulseScale"), ape::NameHash("RotSpeedMax")};
constexpr uint32_t kAttr_PartField60[6] = {ape::NameHash("maxLinearVelocity"), ape::NameHash("linearDamping"), ape::NameHash("maxAngularVelocity"), ape::NameHash("angularDamping"),
                                           ape::NameHash("Mass"), ape::NameHash("gravityFactor")};
constexpr uint32_t kAttr_PartField78        = 0x725B9AF2u;
constexpr uint32_t kAttr_PartFlags[4] = {ape::NameHash("IsKeyframed"), 0xBC07DCA3u, 0x47C04D53u, 0x306B6E24u};  // bits 31..28
constexpr uint32_t kAttr_PartAimOffset      = ape::NameHash("TargetingOffset");
// A definition keeps at most this many parts.
constexpr uint16_t kMaxActorParts = 0x20;

// Reads boolean attribute `attr` into bit `bit` of `word` (default: the bit of `defaults`).
void ReadBit(ape::xml::XmlElement* elem, uint32_t attr, uint32_t& word, uint32_t defaults, int bit)
{
    bool on = false;
    elem->GetBool(attr, &on, ((defaults >> bit) & 1) != 0);
    word = (word & ~(1u << bit)) | (uint32_t(on) << bit);
}

void AddPart(ape::ApeTArray<ActorPartDesc>*& parts, const ActorPartDesc& part)
{
    if (!parts)
        parts = new ape::ApeTArray<ActorPartDesc>();
    parts->Add(part);
}

// One part element.
ActorPartDesc ParsePart(ape::xml::XmlElement* elem)
{
    ActorPartDesc part;
    elem->GetVec3(kAttr_PartOffset, &part.offset.x, &part.offset.x);
    part.bodyName = elem->GetString("colObjName");
    if (!part.IsDescribed())
        return part;
    elem->GetVec3(kAttr_PartField10, &part.colOffset.x, &part.colOffset.x);
    elem->GetHash(kAttr_PartField24, &part.partName, part.partName);
    for (int i = 0; i < 6; ++i)
        elem->GetFloat(kAttr_PartField60[i], &part.field_60[i], part.field_60[i]);
    elem->GetHash(kAttr_PartField78, &part.field_78, part.field_78);
    for (int i = 0; i < 4; ++i)
        ReadBit(elem, kAttr_PartFlags[i], part.partFlags, part.partFlags, 31 - i);
    if (part.partFlags & (1u << 28)) {
        elem->GetVec3(kAttr_PartField30, &part.field_30.x, &part.field_30.x);
        for (int i = 0; i < 7; ++i)
            elem->GetFloat(kAttr_PartField40[i], &part.field_40[i], part.field_40[i]);
    }
    elem->GetVec3(kAttr_PartAimOffset, &part.aimOffset.x, &part.aimOffset.x);
    elem->GetHash(kAttr_NavMode, &part.navMode, part.navMode);
    return part;
}

} // namespace

bool ActorPartDesc::IsDescribed() const
{
    return (bodyName && *bodyName) || offset.x != 0.0f || offset.y != 0.0f || offset.z != 0.0f;
}

// @func 0x000C85A8 ActorDefDesc::Parse
void ActorDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                         const EntityDef* parent)
{
    (void)root;   // only the warnings (stripped) quote the document path
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    // Defaults: the class defaults, or an actor parent's values and parts.
    ActorDefDesc defaults(loader);
    defaults.geomName = "";
    defaults.templateName = "";
    ape::ApeTArray<ActorPartDesc>* parentParts = nullptr;
    if (parent && parent->IsClass(kDefClass_Actor)) {
        const auto* actor = static_cast<const ActorDef*>(parent);
        defaults.defFlags = (defaults.defFlags & 0x003FFFFFu) | (actor->defFlags & 0xFFC00000u);
        defaults.field_88 = actor->field_CC;
        defaults.navMode = actor->navMode;
        defaults.navObstacleSize = actor->navObstacleSize;
        const float damage[15] = {actor->impactScale, actor->field_F4, actor->blastScale, actor->field_FC,
                                  actor->collisionScale, actor->collisionThreshold, actor->collisionMax,
                                  actor->meleeScale, actor->field_110, actor->projectileScale,
                                  actor->attackerScale[0], actor->attackerScale[1], actor->attackerScale[2],
                                  actor->attackerScale[3], actor->interactionPriority};
        for (int i = 0; i < 15; ++i)
            defaults.damage[i] = damage[i];
        for (int i = 0; i < 6; ++i)
            defaults.interactionNeeds[i] = actor->interactionNeeds[i];
        if (actor->parts) {
            for (const ActorDef::Part& part : *actor->parts) {
                ActorPartDesc desc;
                static_cast<ActorPartFields&>(desc) = part;
                desc.partFlags &= 0xF0000000u;
                desc.bodyName = part.havokObject ? HavokBodyName(part.havokObject) : nullptr;
                AddPart(parentParts, desc);
            }
        }
    }

    if (!geomName || !*geomName)
        geomName = defaults.geomName;
    if (!templateName || !*templateName)
        templateName = defaults.templateName;

    elem->GetFloat(kAttr_ActorField88, &field_88, defaults.field_88);
    elem->GetHash(kAttr_NavMode, &navMode, defaults.navMode);
    elem->GetVec3(kAttr_NavObstacleSize, &navObstacleSize.x, &defaults.navObstacleSize.x);
    for (int i = 0; i < 15; ++i) {
        if (i == 3 && !(damage[2] > 0.0f)) {
            damage[3] = 0.0f;
            continue;
        }
        elem->GetFloat(kAttr_Damage[i], &damage[i], defaults.damage[i]);
    }
    for (int i = 0; i < 10; ++i)
        ReadBit(elem, kAttr_DefFlags[i], defFlags, defaults.defFlags, 31 - i);

    // Interaction needs per kind: the defaults, or six numbers.
    for (int i = 0; i < 6; ++i)
        interactionNeeds[i] = defaults.interactionNeeds[i];
    if (const char* targeting = elem->GetString("targetingFlags")) {
        int values[6];
        if (std::sscanf(targeting, "%d,%d,%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3],
                        &values[4], &values[5]) == 6) {
            for (int i = 0; i < 6; ++i)
                interactionNeeds[i] = uint8_t(values[i]);
        }
    }

    // The definition's own parts.
    for (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Part); child;
         child = child->NextSiblingElement(kElem_Part)) {
        if (parts && parts->Count() >= kMaxActorParts)
            continue;   // too many parts (warning stripped)
        const ActorPartDesc part = ParsePart(child);
        if (part.IsDescribed())
            AddPart(parts, part);
    }

    // The parent's parts when asked for or when there are none of our own.
    bool inheritParts = false;
    elem->GetBool(kAttr_InheritParts, &inheritParts, false);
    if (parentParts && parentParts->Count() != 0 && (inheritParts || !parts || parts->Count() == 0)) {
        for (const ActorPartDesc& part : *parentParts) {
            if (parts && parts->Count() >= kMaxActorParts)
                continue;
            if (part.IsDescribed())
                AddPart(parts, part);
        }
    }
    delete parentParts;
}

} // namespace entity
} // namespace sly

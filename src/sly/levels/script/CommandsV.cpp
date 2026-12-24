// openTIT - Game script commands, twentieth block (StopMusic to the hash 0x8A36758E command).
#include "sly/levels/script/ScriptCommand.h"
#include "sly/levels/script/ScriptCommands.h"

#include "ape/core/ApeString.h"
#include "sly/levels/GameServices.h"
#include "sly/levels/LevelServices.h"
#include "sly/levels/ScriptServices.h"

namespace sly {
namespace levels {

namespace {
constexpr uint32_t kAttrStopMusicFade = ape::NameHash("KeyOff");  // NOTE: name unknown, default true
constexpr uint32_t kAttrSoundVar = 0x3404783Cu;       // NOTE: name unknown (sound variable)
constexpr uint32_t kAttrStopSound10 = ape::NameHash("stopImmediately");  // NOTE: name unknown; inverted when passed on
constexpr uint32_t kAttrRefObject = AnimHash("RefObject");
constexpr uint32_t kAttrEntity = AnimHash("Entity");
constexpr uint32_t kAttrObject = AnimHash("object");
constexpr uint32_t kAttrDef = AnimHash("def");
constexpr uint32_t kAttrBinocucomComp = AnimHash("BinocucomComp");
constexpr uint32_t kAttrInventoryComp = AnimHash("InventoryComp");
constexpr uint32_t kAttrMarkerComp = AnimHash("MarkerComp");
constexpr uint32_t kAttrReceptacleComp = AnimHash("ReceptacleComp");
constexpr uint32_t kAttrWeaponComp = ape::NameHash("WeaponComp");  // NOTE: name unknown (weapon component def)
constexpr uint32_t kAttrSpeedOverride = AnimHash("SpeedOverride");
constexpr uint32_t kAttrRateBoth = 0x690E3A7Du;       // NOTE: name unknown; per-second rate for both slots
constexpr uint32_t kAttrRate1C = 0x6EC98295u;         // NOTE: name unknown
constexpr uint32_t kAttrRate20 = 0x6EC981A7u;         // NOTE: name unknown
constexpr uint32_t kAttrLaunchAngleOverride = ape::NameHash("LaunchAngleOverride");        // degrees, stored in radians
constexpr uint32_t kAttrForceReset = AnimHash("ForceReset");
constexpr uint32_t kAttrDef10 = ape::NameHash("noTransition");
constexpr uint32_t kAttrDef11 = 0xA18DAB9Fu;          // NOTE: name unknown
constexpr uint32_t kAttrDef12 = 0xB555B755u;          // NOTE: name unknown

constexpr float kDegToRad = 0.017453292f;
} // namespace

// ---------------------------------------------------------------------------
// "StopMusic" (NOTE: name from a hash match)

class StopMusicCommand : public ApeAnimScriptCommand {
public:
    StopMusicCommand();
    ~StopMusicCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    bool m_flag = true;  // +0x0C attribute 0x83F172B0
};

// @func 0x00096858 StopMusicCommand::StopMusicCommand
StopMusicCommand::StopMusicCommand() = default;

// @func 0x0073B860 StopMusicCommand::~StopMusicCommand
// @func 0x0073FA18 StopMusicCommand::~StopMusicCommand (deleting)
StopMusicCommand::~StopMusicCommand() = default;

// @func 0x000968A8 StopMusicCommand::Create
ApeAnimScriptCommand* StopMusicCommand::Create(XmlElement* element) const
{
    auto* command = new StopMusicCommand();
    element->GetBool(kAttrStopMusicFade, &command->m_flag, true);
    return command;
}

// @func 0x00096954 StopMusicCommand::Execute
void StopMusicCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    MusicStop(m_flag);
}

// ---------------------------------------------------------------------------
// "StopSound" (NOTE: name from a hash match): stops the voice held by a sound
// variable.

class StopSoundCommand : public ApeAnimScriptCommand {
public:
    StopSoundCommand();
    ~StopSoundCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_soundVar = 0;  // +0x0C attribute 0x3404783C
    bool m_flag10 = false;    // +0x10 attribute 0x55E57B9C
};

// @func 0x0009697C StopSoundCommand::StopSoundCommand
StopSoundCommand::StopSoundCommand() = default;

// @func 0x000969C4 StopSoundCommand::~StopSoundCommand
// @func 0x000969F4 StopSoundCommand::~StopSoundCommand (deleting)
StopSoundCommand::~StopSoundCommand() = default;

// @func 0x00096A4C StopSoundCommand::Create
ApeAnimScriptCommand* StopSoundCommand::Create(XmlElement* element) const
{
    auto* command = new StopSoundCommand();
    element->GetHash(kAttrSoundVar, &command->m_soundVar, 0);
    element->GetBool(kAttrStopSound10, &command->m_flag10, false);
    return command;
}

// @func 0x00096B14 StopSoundCommand::Execute
void StopSoundCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (m_soundVar == 0)
        return;
    ApeAnimScriptVar* var = instance->FindVar(m_soundVar);
    if (var && static_cast<int>(var->GetType()) == kAnimScriptVarType_Sound)
        SoundVarStop(var, !m_flag10);
}

// ---------------------------------------------------------------------------
// Swap commands: replace one component of an entity with another definition.
// They share the operand lookup: an object variable, else the entity name.

namespace {
WorldObject* SwapTarget(ApeAnimScriptInstance* instance, uint32_t refObject, uint32_t entityName)
{
    if (WorldObject* entity = EntityFromVar(instance, refObject))
        return entity;
    WorldObject* entity = FindEntity(entityName);
    if (!entity)
        ape::TempHexString(entityName);  // the release build's warning prints nothing
    return entity;
}
} // namespace

// "SwapBinocucom" (NOTE: name from a hash match)
class SwapBinocucomCommand : public ApeAnimScriptCommand {
public:
    SwapBinocucomCommand();
    ~SwapBinocucomCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_refObject = 0;  // +0x0C "RefObject"
    uint32_t m_entity = 0;     // +0x10 "Entity"
    uint32_t m_comp = 0;       // +0x14 "BinocucomComp"
};

// @func 0x00096BD4 SwapBinocucomCommand::SwapBinocucomCommand
SwapBinocucomCommand::SwapBinocucomCommand() = default;

// @func 0x0073FA70 SwapBinocucomCommand::~SwapBinocucomCommand
// @func 0x0073FAA0 SwapBinocucomCommand::~SwapBinocucomCommand (deleting)
SwapBinocucomCommand::~SwapBinocucomCommand() = default;

// @func 0x00096C2C SwapBinocucomCommand::Create
ApeAnimScriptCommand* SwapBinocucomCommand::Create(XmlElement* element) const
{
    auto* command = new SwapBinocucomCommand();
    element->GetHash(kAttrRefObject, &command->m_refObject, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrBinocucomComp, &command->m_comp, command->m_comp);
    return command;
}

// @func 0x00096D18 SwapBinocucomCommand::Execute
void SwapBinocucomCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = EntityFromVar(instance, m_refObject);
    if (!entity)
        entity = FindEntity(m_entity);
    if (entity && EntityIsCharacter(entity))
        CharacterSwapBinocucom(entity, m_comp);
}

// Hash 0x52FDEC56 (name unknown): swaps an entity definition-level component.
class SwapDefCommand : public ApeAnimScriptCommand {
public:
    SwapDefCommand();
    ~SwapDefCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_object = 0;  // +0x0C "object"
    uint32_t m_entity = 0;  // +0x10 "Entity"
    uint32_t m_def = 0;     // +0x14 "def"
};

// @func 0x00096E00 SwapDefCommand::SwapDefCommand
SwapDefCommand::SwapDefCommand() = default;

// @func 0x0073FAF8 SwapDefCommand::~SwapDefCommand
// @func 0x0073FB28 SwapDefCommand::~SwapDefCommand (deleting)
SwapDefCommand::~SwapDefCommand() = default;

// @func 0x00096E50 SwapDefCommand::Create
ApeAnimScriptCommand* SwapDefCommand::Create(XmlElement* element) const
{
    auto* command = new SwapDefCommand();
    element->GetHash(kAttrObject, &command->m_object, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrDef, &command->m_def, command->m_def);
    return command;
}

// @func 0x00096F40 SwapDefCommand::Execute
// Gives an entity's world object another definition: the definition of a
// world object named "def", else the level definition of that name. The new
// definition must be of the same object kind.
void SwapDefCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (m_def == 0)
        return;
    WorldObject* entity = ResolveEntity(instance, m_object, m_entity);
    if (!entity)
        return;
    ape::ApeRefCounted* object = EntityWorldObject(entity);
    if (!object)
        return;

    void* def = nullptr;
    if (ape::ApeRefCounted* model = instance->ResolveObject(m_def, false))
        def = ObjectDef(model);
    else
        def = FindLevelDef(m_def);
    if (!def || DefKind(ObjectDef(object)) != DefKind(def))
        return;
    ObjectSetDef(object, def);
    EntityRefreshRenderComponents(entity);
}

// "SwapInventory" (NOTE: name from a hash match)
class SwapInventoryCommand : public ApeAnimScriptCommand {
public:
    SwapInventoryCommand();
    ~SwapInventoryCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_refObject = 0;  // +0x0C "RefObject"
    uint32_t m_entity = 0;     // +0x10 "Entity"
    uint32_t m_comp = 0;       // +0x14 "InventoryComp"
};

// @func 0x00097188 SwapInventoryCommand::SwapInventoryCommand
SwapInventoryCommand::SwapInventoryCommand() = default;

// @func 0x0073FB80 SwapInventoryCommand::~SwapInventoryCommand
// @func 0x0073FBB0 SwapInventoryCommand::~SwapInventoryCommand (deleting)
SwapInventoryCommand::~SwapInventoryCommand() = default;

// @func 0x000971E0 SwapInventoryCommand::Create
ApeAnimScriptCommand* SwapInventoryCommand::Create(XmlElement* element) const
{
    auto* command = new SwapInventoryCommand();
    element->GetHash(kAttrRefObject, &command->m_refObject, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrInventoryComp, &command->m_comp, command->m_comp);
    return command;
}

// @func 0x000972CC SwapInventoryCommand::Execute
void SwapInventoryCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (WorldObject* entity = SwapTarget(instance, m_refObject, m_entity))
        EntitySwapInventory(entity, m_comp);
}

// Hash 0x7B192C82 (name unknown): swaps the marker component.
class SwapMarkerCommand : public ApeAnimScriptCommand {
public:
    SwapMarkerCommand();
    ~SwapMarkerCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_refObject = 0;  // +0x0C "RefObject"
    uint32_t m_entity = 0;     // +0x10 "Entity"
    uint32_t m_comp = 0;       // +0x14 "MarkerComp"
};

// @func 0x000973A8 SwapMarkerCommand::SwapMarkerCommand
SwapMarkerCommand::SwapMarkerCommand() = default;

// @func 0x0073FC08 SwapMarkerCommand::~SwapMarkerCommand
// @func 0x0073FC38 SwapMarkerCommand::~SwapMarkerCommand (deleting)
SwapMarkerCommand::~SwapMarkerCommand() = default;

// @func 0x00097400 SwapMarkerCommand::Create
ApeAnimScriptCommand* SwapMarkerCommand::Create(XmlElement* element) const
{
    auto* command = new SwapMarkerCommand();
    element->GetHash(kAttrRefObject, &command->m_refObject, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrMarkerComp, &command->m_comp, command->m_comp);
    return command;
}

// @func 0x000974EC SwapMarkerCommand::Execute
void SwapMarkerCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (WorldObject* entity = SwapTarget(instance, m_refObject, m_entity))
        EntitySwapMarker(entity, m_comp);
}

// "SwapReceptacle" (NOTE: name from a hash match)
class SwapReceptacleCommand : public ApeAnimScriptCommand {
public:
    SwapReceptacleCommand();
    ~SwapReceptacleCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_refObject = 0;  // +0x0C "RefObject"
    uint32_t m_entity = 0;     // +0x10 "Entity"
    uint32_t m_comp = 0;       // +0x14 "ReceptacleComp"
};

// @func 0x000975C8 SwapReceptacleCommand::SwapReceptacleCommand
SwapReceptacleCommand::SwapReceptacleCommand() = default;

// @func 0x0073FC90 SwapReceptacleCommand::~SwapReceptacleCommand
// @func 0x0073FCC0 SwapReceptacleCommand::~SwapReceptacleCommand (deleting)
SwapReceptacleCommand::~SwapReceptacleCommand() = default;

// @func 0x00097618 SwapReceptacleCommand::Create
ApeAnimScriptCommand* SwapReceptacleCommand::Create(XmlElement* element) const
{
    auto* command = new SwapReceptacleCommand();
    element->GetHash(kAttrRefObject, &command->m_refObject, 0);
    element->GetHash(kAttrEntity, &command->m_entity, command->m_entity);
    element->GetHash(kAttrReceptacleComp, &command->m_comp, command->m_comp);
    return command;
}

// @func 0x00097708 SwapReceptacleCommand::Execute
void SwapReceptacleCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    if (WorldObject* entity = SwapTarget(instance, m_refObject, m_entity))
        EntitySwapReceptacle(entity, m_comp);
}

// ---------------------------------------------------------------------------
// "SwapWeapon" (NOTE: name from a hash match)

class SwapWeaponCommand : public ApeAnimScriptCommand {
public:
    SwapWeaponCommand();
    explicit SwapWeaponCommand(XmlElement* element);
    ~SwapWeaponCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_refObject = 0;     // +0x0C "RefObject"
    uint32_t m_entity = 0;        // +0x10 "Entity"
    uint32_t m_weaponComp = 0;    // +0x14 attribute 0x6EBFEF2B
    float m_speedOverride = 0.0f; // +0x18 "SpeedOverride"
    float m_interval1C = 0.0f;    // +0x1C 1 / rate (attributes 0x690E3A7D, 0x6EC98295)
    float m_interval20 = 0.0f;    // +0x20 1 / rate (attributes 0x690E3A7D, 0x6EC981A7)
    float m_angle = 0.0f;         // +0x24 attribute "LaunchAngleOverride" (radians)
    bool m_forceReset = false;    // +0x28 "ForceReset"
};

// @func 0x000977E4 SwapWeaponCommand::SwapWeaponCommand
SwapWeaponCommand::SwapWeaponCommand() = default;

// @func 0x0073FD18 SwapWeaponCommand::~SwapWeaponCommand
// @func 0x0073FD48 SwapWeaponCommand::~SwapWeaponCommand (deleting)
SwapWeaponCommand::~SwapWeaponCommand() = default;

// @func 0x00097850 SwapWeaponCommand::SwapWeaponCommand
SwapWeaponCommand::SwapWeaponCommand(XmlElement* element)
{
    element->GetHash(kAttrRefObject, &m_refObject, 0);
    element->GetHash(kAttrEntity, &m_entity, m_entity);
    element->GetHash(kAttrWeaponComp, &m_weaponComp, m_weaponComp);
    element->GetFloat(kAttrSpeedOverride, &m_speedOverride, m_speedOverride);

    // Rates are given per second and stored as intervals; only positive
    // values count.
    float rate = 0.0f;
    if (element->GetFloat(kAttrRateBoth, &rate, 0.0f) == ape::xml::kQuery_Ok && rate > 0.0f)
        m_interval1C = m_interval20 = 1.0f / rate;
    if (element->GetFloat(kAttrRate1C, &rate, 0.0f) == ape::xml::kQuery_Ok && rate > 0.0f)
        m_interval1C = 1.0f / rate;
    if (element->GetFloat(kAttrRate20, &rate, 0.0f) == ape::xml::kQuery_Ok && rate > 0.0f)
        m_interval20 = 1.0f / rate;
    if (element->GetFloat(kAttrLaunchAngleOverride, &m_angle, 0.0f) == ape::xml::kQuery_Ok)
        m_angle *= kDegToRad;
    element->GetBool(kAttrForceReset, &m_forceReset, false);
}

// @func 0x00097AB4 SwapWeaponCommand::Create
ApeAnimScriptCommand* SwapWeaponCommand::Create(XmlElement* element) const
{
    return new SwapWeaponCommand(element);
}

// @func 0x00097B24 SwapWeaponCommand::Execute
void SwapWeaponCommand::Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState*)
{
    WorldObject* entity = EntityFromVar(instance, m_refObject);
    if (!entity)
        entity = FindEntity(m_entity);
    if (!entity)
        return;
    EntitySwapWeapon(entity, m_weaponComp, m_speedOverride, m_interval1C, m_interval20, m_angle, m_forceReset);
    if (EntityIsGadgetTurret(entity))
        TurretResetAim(entity);
}

// ---------------------------------------------------------------------------
// Hash 0x8A36758E (name unknown): definition switch with three flags.

class DefFlagsCommand : public ApeAnimScriptCommand {
public:
    DefFlagsCommand();
    ~DefFlagsCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(XmlElement* element) const override;

private:
    uint32_t m_def = 0;     // +0x0C "def"
    bool m_flag10 = false;  // +0x10 attribute 0x00D8E5D6
    bool m_flag11 = false;  // +0x11 attribute 0xA18DAB9F
    bool m_flag12 = false;  // +0x12 attribute 0xB555B755
};

// @func 0x00097C58 DefFlagsCommand::DefFlagsCommand
DefFlagsCommand::DefFlagsCommand() = default;

// @func 0x00097CB0 DefFlagsCommand::~DefFlagsCommand
// @func 0x00097CE0 DefFlagsCommand::~DefFlagsCommand (deleting)
DefFlagsCommand::~DefFlagsCommand() = default;

// @func 0x00097D38 DefFlagsCommand::Create
ApeAnimScriptCommand* DefFlagsCommand::Create(XmlElement* element) const
{
    auto* command = new DefFlagsCommand();
    element->GetHash(kAttrDef, &command->m_def, 0);
    element->GetBool(kAttrDef10, &command->m_flag10, command->m_flag10);
    element->GetBool(kAttrDef11, &command->m_flag11, command->m_flag11);
    element->GetBool(kAttrDef12, &command->m_flag12, command->m_flag12);
    return command;
}

// @func 0x00097E50 DefFlagsCommand::Execute
// Switches the player to another definition: characters (optionally only
// when the definition differs, attribute 0xB555B755), and the two vehicle
// classes (class2 flags 0x800 and 0x2000). Attribute 0x00D8E5D6 chooses the
// immediate form; with 0xA18DAB9F the character is also reset.
void DefFlagsCommand::Execute(ApeAnimScriptInstance*, ApeAnimScriptState*)
{
    if (m_def == 0)
        return;
    WorldObject* player = PlayerEntity();
    if (!player)
        return;
    const bool deferred = !m_flag10;
    if (EntityIsCharacter(player)) {
        void* def = FindEntityDefByName(m_def);
        if (!def)
            return;
        if (m_flag12 && EntityDefName(player) == EntityDefNameOf(def))
            return;
        CharacterSwapDef(player, def, deferred);
        if (m_flag10 && m_flag11)
            CharacterResetAfterSwap(player);
    } else if (EntityHasClass2Flag(player, kEntityClass2_Vehicle800)) {
        if (void* def = FindEntityDefByName(m_def))
            VehicleSwapDef800(player, def, deferred);
    } else if (EntityHasClass2Flag(player, kEntityClass2_Vehicle2000)) {
        if (void* def = FindEntityDefByName(m_def))
            VehicleSwapDef2000(player, def, deferred);
    }
}

// ---------------------------------------------------------------------------

void RegisterScriptCommandsV()
{
    auto& prototypes = ape::CommandPrototypes();
    prototypes.Add(AnimHash("StopMusic"), new StopMusicCommand());
    prototypes.Add(AnimHash("StopSound"), new StopSoundCommand());
    prototypes.Add(AnimHash("SwapBinocucom"), new SwapBinocucomCommand());
    prototypes.Add(0x52FDEC56u, new SwapDefCommand());
    prototypes.Add(AnimHash("SwapInventory"), new SwapInventoryCommand());
    prototypes.Add(0x7B192C82u, new SwapMarkerCommand());
    prototypes.Add(AnimHash("SwapReceptacle"), new SwapReceptacleCommand());
    prototypes.Add(AnimHash("SwapWeapon"), new SwapWeaponCommand());
    prototypes.Add(0x8A36758Eu, new DefFlagsCommand());
}

} // namespace levels
} // namespace sly

// openTIT - The placement ("settings") classes of the scripted entity
// definitions: one per definition class, each built by its definition's
// parser. The scripted entity placement adds two arrays to the base
// placement; the others add nothing their destructors see. The destructors
// (0x00739C5C-0x00758F1C) and the constructors of the three placements built
// straight on the base are ported; the placement copies (slot 2, 0x000DFBFC
// and the classes' own) are not.
#pragma once

#include "sly/entity/InputMoverControl.h"
#include "sly/objects/ObjectsBase.h"
#include "ape/memory/ApeTArray.h"
#include "sly/game/Upgrades.h"
#include "sly/entity/PropEntities.h"
#include "ape/world/ApeBase.h"

namespace sly {
namespace entity { class BreakableChainDef; }
namespace objects {

// `desc` as the class a placement of class T's kind fills in. PC: a level (or
// a script) that spawns a definition through a placement of another class gets
// only the shared values (null here, with a warning); the console writes past
// the description.
void WarnPlacementClass(const char* placementName);
template <class T>
T* TypedDesc(EntityInstanceDesc& desc, const char* placementName)
{
    auto* typed = dynamic_cast<T*>(&desc);
    if (!typed)
        WarnPlacementClass(placementName);
    return typed;
}

// One script variable binding of a scripted placement (0x4C-byte records,
// read by 0x0049EF40 from the placement's binding elements): the value the
// entity's anim script variable starts with.
using ScriptPropertyOverride = TextField;

// Instance description of scripted entities (base description + 0x38
// bytes); the classes' own parts follow from +0xC8.
struct ScriptedInstanceDesc : EntityInstanceDesc {
    // 0x000DFDF8: the base description (no own placement defaults), type
    // bits 0 and 1, and the scripted defaults from the (scripted) definition.
    ScriptedInstanceDesc(uint32_t layerCount, uint32_t stateDataSize, const char* instanceName, EntityDef* ownerDef,
                         ape::world::ApeObj* source, const void* field28, const ape::Matrix34& initialTransform,
                         const ape::Vec3& initialScale, bool bit16, bool bit15, bool bit14, bool startVisible,
                         bool bit12, bool bit9, bool bit8, bool notListed, void* field80, uint8_t player,
                         uint32_t field8C);
    ScriptedInstanceDesc(const char* instanceName, EntityDef* ownerDef);
    ape::ApeTArray<ScriptPropertyOverride> overridesA{16, nullptr, true};   // 0x90
    ape::ApeTArray<ScriptPropertyOverride> overridesB{16, nullptr, true};   // 0xA4
    float healthMax = 0.0f;             // 0xB8
    uint32_t scriptLifetime = 0;        // 0xBC
    uint32_t field_C0 = 0;              // 0xC0
    bool field_C4 = false;              // 0xC4
};

// Instance description of actors (scripted description + 8 bytes); the
// classes' own parts follow from +0xD0.
struct ActorInstanceDesc : ScriptedInstanceDesc {
    // 0x000E40E0 (thunk 0x000E44E0): four state layers with 0x80 bytes of
    // state, flags 16/15 of the description from the actor definition's
    // flags 31/29, type bits 0-2.
    ActorInstanceDesc(const char* instanceName, EntityDef* ownerDef, ape::world::ApeObj* source,
                      const ape::Matrix34& initialTransform, const ape::Vec3& initialScale, bool startVisible,
                      bool bit12, bool notListed = false, void* field80 = nullptr, uint32_t collisionGroup = 0,
                      entity::Entity* field_CC = nullptr);
    // What the actor spawns pass: no source object, identity transform,
    // unit scale, visible.
    ActorInstanceDesc(const char* instanceName, EntityDef* ownerDef);
    uint32_t collisionGroup = 0;        // 0xC8 ActorEntity::collisionGroup
    entity::Entity* field_CC = nullptr; // 0xCC ActorEntity::field_190
};

// Instance description of the teleporter actor (TeleporterActor), built from a
// "Sly_Teleporter" setting.
struct TeleporterActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    const char* destControllable = nullptr;   // 0xD0 name of the character to become
    uint32_t destObj = 0;               // 0xD4 object to arrive at
    uint32_t destLevel = 0;             // 0xD8 level to go to (0: this one)
    uint32_t destSpawnPoint = 0;        // 0xDC respawn point there
    bool noTeleport = false;            // 0xE0
    bool destControllableCurrentPlayer = false;   // 0xE1
};

// Placement of scripted entities (vtable 0x00B12868). NOTE: the class names
// follow the definitions whose parsers build them; the two base names are
// guesses.
class ScriptedEntityPlacement : public EntityPlacement {
public:
    // 0x000CC188 (thunk 0x000CC4D4): the base placement, then the scripted
    // defaults from the definition (`defaultField_DC` without one).
    ScriptedEntityPlacement(float defaultField_DC, const char* placementName, EntityDef* ownerDef,
                            ape::world::ApeObj* source, const ape::Matrix34& placementTransform,
                            const ape::Vec3& scale, bool bit31, bool bit30, void* field74 = 0);
    // The placement the loaders build: identity transform, unit scale.
    ScriptedEntityPlacement(const char* placementName, EntityDef* ownerDef)
        : ScriptedEntityPlacement(100.0f, placementName, ownerDef, nullptr, ape::world::kWorldIdentity,
                                  ape::world::kWorldUnitScale, true, false)
    {
    }
    ~ScriptedEntityPlacement() override;
    // Reads the scripted attributes and the two binding lists (0x000CBE10).
    void Parse(ape::xml::XmlElement* elem);
    // Slot 2 (0x000DFBFC): the base fields, the four scalars and both
    // override lists (appended).
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    ape::ApeTArray<ScriptPropertyOverride> overridesA{16, nullptr, true};   // +0xB4 (child element 0xC3B709C0)
    ape::ApeTArray<ScriptPropertyOverride> overridesB{16, nullptr, true};   // +0xC8 (child element 0xB921AB51)
    float healthMax = 100.0f;           // +0xDC attribute "HealthMax"
    uint32_t scriptLifetime = 0;        // +0xE0 attribute "ScriptLifetime" (hash)
    uint32_t field_E4 = 0;              // +0xE4 attribute 0x7973EFA5 (hash)
    bool field_E8 = false;              // +0xE8 attribute 0x2243757F
};

// Actor placements share the scripted copy (0x000E44C0 forwards to it).
class ActorPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~ActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;
    uint32_t field_EC = 0;              // +0xEC
};

// The scripted descriptions of the classes below. Field names keep the
// description offsets; each placement field sits 0x20 bytes further on.

// Physical entity: two vectors and two words (also the rigid-body classes'
// common block).
struct PhysicalSettings {
    ape::Vec3 velocity{};               // placement +0xF0, description +0xD0 (attribute "Velocity")
    ape::Vec3 rotation{};               // +0x100 / +0xE0 radians (attribute "AngVelocity", in degrees)
    float gravityScalar = 0.0f;         // +0x110 / +0xF0
};

class PhysicalEntityPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~PhysicalEntityPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x000EB080
    // The scripted attributes, then the two vectors (the second given in
    // degrees) (0x000CBF88).
    void Parse(ape::xml::XmlElement* elem);
    // +0x110 (settings.gravityScalar) is the spawner's word: SpawnProjectile
    // (0x000EDE30) copies the definition's +0x148 there.
    PhysicalSettings settings;          // +0xF0
    // +0x114 set by whoever launches the entity (SpawnProjectile stores the
    // shooter here; FillInstanceDesc copies it to the description's +0xF4).
    // NOTE: the -1.0 / FLT_MAX / byte block at +0x114/+0x118/+0x11C seen in
    // the economy spawner 0x004AE498 belongs to ItemPlacement (vtable
    // 0x00B18B30, built at sp+0x150 there), not to this class (vtable
    // 0x00B12CB8, 0x114 bytes + owner); both layouts are right as they are.
    entity::Entity* owner = nullptr;
};
struct PhysicalInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    // What PhysicalEntityDef::Spawn builds (inline in 0x000EAC88): no state
    // layers, no source object, identity transform, unit scale, visible,
    // flags 16/15 from the definition's flags 31/29; entity type bit 0 only.
    // NOTE: the console leaves the scripted fields (+0xB8..) to the
    // placement; the port starts from the scripted defaults.
    PhysicalInstanceDesc(const char* instanceName, EntityDef* ownerDef);
    PhysicalSettings settings;          // 0xD0
    entity::Entity* owner = nullptr;    // 0xF4 PhysicalEntityPlacement::owner
    float lifetime = 0.0f;              // 0xF8 seconds, the definition's LifetimeMax (0 or less: unlimited)
    float speed = 0.0f;                 // 0xFC the definition's SpawnSpeed
};

// Rigid props and the Bentley alter ego hand one word to +0xC8.
class RigidPropPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~RigidPropPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x00168114
    PhysicalSettings settings;          // +0xF0
    entity::Entity* user = nullptr;            // +0x114
};
struct RigidPropInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    entity::Entity* user = nullptr;             // 0xC8
    PhysicalSettings settings;          // 0xD0
};

// Placement of the Bentley alter ego definition (vtable 0x00B145C0).
class CompoundEntityPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~CompoundEntityPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x0016CCD8
    uint32_t field_EC = 0;              // +0xEC
};
struct CompoundEntityInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    uint32_t field_C8 = 0;              // 0xC8
};

class AlterEgoPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~AlterEgoPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x00177FB4
    PhysicalSettings settings;          // +0xF0
    entity::Entity* user = nullptr;            // +0x114
    float mass = -1.0f;                 // +0x118 attribute "Mass"
    float gravityScalar = 3.4028235e38f;  // +0x11C attribute "GravityScalar"
    uint32_t field_120[2] = {};         // +0x120, +0x124
};
struct AlterEgoInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    PhysicalSettings settings;          // 0xD0
    entity::Entity* user = nullptr;             // 0xF4
    float mass = -1.0f;                 // 0xF8
    float gravityScalar = 3.4028235e38f;  // 0xFC
    uint32_t field_100[2] = {};         // 0x100, 0x104
};

// Placement of SystemCrackerShip's definition (vtable 0x00B14B80).
class SystemCrackerShipPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~SystemCrackerShipPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x0017F318
    // The physical attributes and the target's own (0x0017EF48).
    void Parse(ape::xml::XmlElement* elem);
    PhysicalSettings settings{{}, {}, 1.0f};   // +0xF0 (gravityScalar: attribute "GravityScalar")
    float speed = 0.0f;                 // +0x114 attribute "Speed"
    float field_118 = 0.5f;             // +0x118 attribute 0x001FE6E0
    float stopDamp = 0.5f;              // +0x11C attribute "StopDamp"
    float rotDamp = 0.0f;               // +0x120 attribute "RotDamp"
    float rotStrength = 0.0f;           // +0x124 attribute "RotStrength"
    uint32_t reticle = 0;               // +0x128 attribute "Reticle" (hash)
    float reticleDistance = 0.0f;       // +0x12C attribute "ReticleDistance"
    bool field_130 = false;             // +0x130 attribute 0x07248538
    uint32_t gunObj = 0;                // +0x134 attribute "GunObj" (hash)
    uint32_t field_138 = 0;             // +0x138 attribute 0xD49CCAAE (hash)
    bool field_13C = false;             // +0x13C attribute 0xB8A0F299
    uint32_t field_140 = 0;             // +0x140
    entity::Entity* user = nullptr;            // +0x144
};
struct SystemCrackerShipInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    // 0x0017EAD4: five state layers with 0x20 bytes of state; the scripted
    // description (flag 14 when built from a source object, flag 9 set) and
    // the target's values. A collision group of 0 or -1 takes a fresh group
    // of the physics world.
    SystemCrackerShipInstanceDesc(const char* instanceName, EntityDef* ownerDef, ape::world::ApeObj* source,
                            const ape::Matrix34& initialTransform, const ape::Vec3& initialScale,
                            const ape::Vec3& settings0, const ape::Vec3& rotation, float settings20, float f4,
                            float f8, float fc, float f100, float f104, uint32_t v108, float f10c, bool b110,
                            uint32_t v114, uint32_t v118, bool b11c, int32_t group, entity::Entity* thrower,
                            bool startVisible, bool bit12, bool notListed, void* field80, uint8_t player);
    entity::Entity* user = nullptr;             // 0xC8
    PhysicalSettings settings;          // 0xD0
    float speed = 0.0f;                 // 0xF4
    float field_F8 = 0.0f;              // 0xF8
    float stopDamp = 0.0f;              // 0xFC
    float rotDamp = 0.0f;               // 0x100
    float rotStrength = 0.0f;           // 0x104
    uint32_t reticle = 0;               // 0x108
    float reticleDistance = 0.0f;       // 0x10C
    bool field_110 = false;             // 0x110
    uint32_t gunObj = 0;                // 0x114
    uint32_t field_118 = 0;             // 0x118
    bool field_11C = false;             // 0x11C
    uint32_t field_120 = 0;             // 0x120
};

class SystemCrackerDronePlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~SystemCrackerDronePlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x00191024
    // The physical attributes and the target's own (0x00190C28).
    void Parse(ape::xml::XmlElement* elem);
    PhysicalSettings settings{{}, {}, 1.0f};   // +0xF0 (gravityScalar: attribute "GravityScalar")
    float speed = 10.0f;                // +0x114 attribute "Speed"
    float turnSpeed = 1.0f;             // +0x118 attribute "turnSpeed"
    float shootRadius = 40.0f;          // +0x11C attribute "ShootRadius"
    bool field_120 = false;             // +0x120 attribute 0x7883C439
    uint32_t gunObject = 0;             // +0x124 attribute "gunObject" (hash)
    uint32_t field_128 = 0;             // +0x128 attribute 0x00241C53 (hash)
    float field_12C = 0.0f;             // +0x12C attribute 0x5161B474
    float radius = 1.0f;                // +0x130 attribute "Radius"
    float field_134 = 0.0f;             // +0x134 attribute 0x7ECB8527
    float field_138 = 0.0f;             // +0x138 attribute 0xDBAF7E49
    float field_13C = 0.0f;             // +0x13C attribute 0x00DE534E
    bool field_140 = true;              // +0x140 attribute 0x641217B3
    uint32_t field_144 = 0;             // +0x144
    entity::Entity* user = nullptr;            // +0x148
};
struct SystemCrackerDroneInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    entity::Entity* user = nullptr;             // 0xC8
    PhysicalSettings settings;          // 0xD0
    float speed = 0.0f;                 // 0xF4
    float turnSpeed = 0.0f;             // 0xF8
    float shootRadius = 0.0f;           // 0xFC
    bool field_100 = false;             // 0x100
    uint32_t gunObject = 0;             // 0x104
    uint32_t field_108 = 0;             // 0x108
    float field_10C = 0.0f;             // 0x10C
    float radius = 0.0f;                // 0x110
    float field_114 = 0.0f;             // 0x114
    float field_118 = 0.0f;             // 0x118
    float field_11C = 0.0f;             // 0x11C
    bool field_120 = false;             // 0x120
    uint32_t field_124 = 0;             // 0x124
};

#define SLY_PLACEMENT(Name, Base)                 \
    class Name : public Base {                    \
    public:                                       \
        using Base::Base;                         \
        ~Name() override;                         \
    }

// Instance description of ItemDef entities.
struct ItemInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    PhysicalSettings settings;          // 0xD0
    float mass = 0.0f;                  // 0xF4
    float gravityScalar = 0.0f;         // 0xF8
    bool field_FC = false;              // 0xFC
};

// Vtable 0x00B18B30.
class ItemPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~ItemPlacement() override;
    // Slot 2 (0x001FAD7C): the scripted copy, the physical settings and the
    // two limits; placement bit 30 decides description flag 12 again.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;
    PhysicalSettings settings;          // +0xF0
    float mass = -1.0f;                 // +0x114 attribute "Mass"
    float gravityScalar = 3.4028235e38f;  // +0x118 attribute "GravityScalar"
    bool field_11C = false;             // +0x11C
};
// Vtable 0x00B18F48: the Item placement with one more flag.
class CollectItemPlacement : public ItemPlacement {
public:
    using ItemPlacement::ItemPlacement;
    ~CollectItemPlacement() override;
    // Slot 2 (0x001FF404): the Item copy and the flag.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;
    bool field_11D = false;             // +0x11D (bit 7 of the word at +0x11C)
};
struct CollectItemInstanceDesc : ItemInstanceDesc {
    using ItemInstanceDesc::ItemInstanceDesc;
    bool field_FD = false;              // 0xFD (bit 7 of the word at 0xFC)
};
// Instance description of the rigid entity of vtable 0x00B19198.
struct BentleyRemoteInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    PhysicalSettings settings;          // 0xD0
    entity::Entity* field_F4 = nullptr; // 0xF4 the remote's user (set by the spawner, not the XML)
    bool field_F8[3] = {};              // 0xF8..0xFA
};
// Vtable 0x00B19178.
class BentleyRemotePlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    // The run-time placement of a spawned remote: the scripted placement
    // (default healthMax 100), the physical settings, its user and the three
    // flags; flag 0x1000 marks the class (0x00761590).
    BentleyRemotePlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                               const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31,
                               bool bit30, void* field74, const PhysicalSettings& physical,
                               entity::Entity* user, bool flag0, bool flag1, bool flag2);
    ~BentleyRemotePlacement() override;
    // Slot 2 (0x00204AE0): the scripted copy, the physical settings and the
    // three flags.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;
    PhysicalSettings settings;          // +0xF0
    entity::Entity* field_114 = nullptr;   // +0x114 the remote's user (set at run time)
    // Attributes 0x926425E9, 0x7F6CE437, 0x918F1125 ("SEEKER").
    bool field_118[3] = {};             // +0x118..+0x11A
};

#undef SLY_PLACEMENT

// Actor placements and their descriptions (vtables in the comments).

class ActorGroupPlacement : public ActorPlacement {   // 0x00B152F8
public:
    using ActorPlacement::ActorPlacement;
    ~ActorGroupPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001AA57C
    // Attributes "FinishedTime", 0x6A96C7DB, 0xEAEDFCE1, 0x0A924DA2.
    float field_F0[4] = {};             // +0xF0..+0xFC
    bool field_100 = false;             // +0x100 attribute 0x317F6BB4
};
struct ActorGroupInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[4] = {};             // 0xD0..0xDC
    bool field_E0 = false;              // 0xE0
};

class DamageMoverActorPlacement : public ActorPlacement {   // 0x00B15538
public:
    using ActorPlacement::ActorPlacement;
    ~DamageMoverActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001ABA70
    // Attributes 0x8722570B, 0x1E6104E5, "InterpSpeed", "DecaySpeed", "FinishedTime".
    float field_F0[5] = {};             // +0xF0..+0x100
    // +0x104 bits 30/31 are handed on (attributes 0x994327AD / 0x609A61B6).
    uint32_t flags_104 = 0;
};
struct DamageMoverActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[5] = {};             // 0xD0..0xE0
    uint32_t flags_E4 = 0;              // 0xE4
};

// Sound actors: seven sound names and a word.
class GadgetActorPlacement : public ActorPlacement {   // 0x00B159A0
public:
    using ActorPlacement::ActorPlacement;
    ~GadgetActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001AE3B4
    // The scripted attributes and the sound actor's own (inlined in every
    // sound actor placement loader).
    void Parse(ape::xml::XmlElement* elem);
    // One value per sound slot (-FLT_MAX: unset). NOTE: role assumed to be
    // the slot's time; attributes "TimeStartup", 0xEABE8E36, "TimeRampup",
    // 0xF9217A56, 0x7BA17740, 0xA9262FCF, "TimeRampdown".
    float slotTimes[7] = {-3.4028235e38f, -3.4028235e38f, -3.4028235e38f, -3.4028235e38f, -3.4028235e38f,
                          -3.4028235e38f, -3.4028235e38f};   // +0xF0..+0x108
    float timeOffset = 0.0f;            // +0x10C attribute "TimeOffset"
};
struct GadgetActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float slotTimes[7] = {};            // 0xD0..0xE8
    float timeOffset = 0.0f;            // 0xEC
};

class RollerActorPlacement : public ActorPlacement {   // 0x00B15C08
public:
    using ActorPlacement::ActorPlacement;
    ~RollerActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001B0654
    // Attributes 0x26903F9C, 0xC3017FF2 (degrees) and 0xAA8C2237.
    float field_F0[3] = {};             // +0xF0..+0xF8
    // +0xFC bits 30/31 are handed on (attributes 0x3AF62E9E / 0x4D97C801).
    uint32_t flags_FC = 0;
};
struct RollerActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[3] = {};             // 0xD0..0xD8
    uint32_t flags_DC = 0;              // 0xDC
};

class PullHookActorPlacement : public ActorPlacement {   // 0x00B15E48
public:
    using ActorPlacement::ActorPlacement;
    ~PullHookActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001B29B8
    // Attributes 0xCEA8E637, 0x06CD2139, 0x0DE78502, 0x0B0BD5E6, 0x285C1380.
    float field_F0[5] = {};             // +0xF0..+0x100
};
struct PullHookActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[5] = {};             // 0xD0..0xE0
};

// SpringboardActor uses the scripted copy directly.
class SpringboardActorPlacement : public ActorPlacement {   // 0x00B16420
public:
    using ActorPlacement::ActorPlacement;
    ~SpringboardActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001BDFE8
    float launchRot[3] = {};            // +0xF0..+0xF8 attribute "LaunchRot"
    float launchVel = 0.0f;             // +0x100 attribute "LaunchVel"
    float ballisticHeight = -1.0f;      // +0x104 attribute "BallisticHeight" (not handed on)
    // Attributes "IsBallistic", 0xE019565D, "NoInterrupt".
    bool field_108[3] = {};             // +0x108..+0x10A
};
struct SpringboardActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[3] = {};             // 0xD0..0xD8
    float launchVel = -1.0f;            // 0xE0 negative: the definition's value
    float field_E4 = -1.0f;             // 0xE4
    bool field_E8[3] = {};              // 0xE8..0xEA
};

class DamageSwitchActorPlacement : public GadgetActorPlacement {   // 0x00B16660
public:
    using GadgetActorPlacement::GadgetActorPlacement;
    ~DamageSwitchActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001BF6C0
    // The sound actor attributes and the switch's own (0x001BF2A0).
    void Parse(ape::xml::XmlElement* elem);
    uint32_t switchState = 0;           // +0x110 0 "off", 1 "on" (attribute "StartState")
    float field_114 = -1.0f;            // +0x114 attribute 0xA6710C18
    bool field_118[2] = {};             // +0x118, +0x119 attributes 0xD28465E5, 0xF0169515
};
struct DamageSwitchActorInstanceDesc : GadgetActorInstanceDesc {
    using GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    uint32_t switchState = 0;           // 0xF0
    float field_F4 = -1.0f;             // 0xF4
    bool field_F8[2] = {};              // 0xF8, 0xF9
};

class PressSwitchActorPlacement : public GadgetActorPlacement {   // 0x00B168C8
public:
    using GadgetActorPlacement::GadgetActorPlacement;
    ~PressSwitchActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001C103C
    // The sound actor attributes and its own (0x001C0C64).
    void Parse(ape::xml::XmlElement* elem);
    float field_110 = 0.0f;             // +0x110 attribute 0x08C08CA8
    // +0x114 bits 30/31 are handed on (attributes 0xD02B978A / 0xD28465E5).
    uint32_t flags_114 = 0;
};
struct PressSwitchActorInstanceDesc : GadgetActorInstanceDesc {
    using GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    float field_F0 = 0.0f;              // 0xF0
    uint32_t flags_F4 = 0;              // 0xF4
};

class PressDeactivateActorPlacement : public GadgetActorPlacement {   // 0x00B16B30
public:
    using GadgetActorPlacement::GadgetActorPlacement;
    ~PressDeactivateActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001C3308
    float activationTime = 0.0f;        // +0x110 attribute "ActivationTime"
};
struct PressDeactivateActorInstanceDesc : GadgetActorInstanceDesc {
    using GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    float activationTime = 0.0f;        // 0xF0
};

// One of the six tracked triggers of DamageVolumeActor (0x50 bytes; child
// elements 0xEB9EE198).
struct DamageVolumeActorRecord {
    uint32_t name = 0;                  // +0x00 attribute 0x75849CFE
    ape::Vec3 halfSize{};               // +0x10 attribute "halfSize"
    ape::Vec3 offsetPos{};              // +0x20 attribute "OffsetPos"
    // +0x30 orientation (attribute 0x313AB844, Euler angles in degrees).
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t reactType = 0;             // +0x40 attribute "ReactType"
    bool isAabb = true;                 // +0x44 attribute "isAabb"
    bool isKeyframed = false;           // +0x45 attribute "IsKeyframed"
};
struct DamageVolumeActorRecords {
    DamageVolumeActorRecord records[6];
};
class DamageVolumeActorPlacement : public GadgetActorPlacement {   // 0x00B16D98
public:
    using GadgetActorPlacement::GadgetActorPlacement;
    ~DamageVolumeActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001C6FB0
    // The sound actor attributes and the tracked triggers (0x001C6838).
    void Parse(ape::xml::XmlElement* elem);
    uint32_t activationSpln = 0;        // +0x110 attribute "ActivationSpln" (hash)
    uint32_t activationTrigger = 0;     // +0x114 attribute "ActivationTrigger" (hash)
    float detectRadius = -1.0f;         // +0x118 attribute "DetectRadius"
    float activationRadius = -1.0f;     // +0x11C attribute "ActivationRadius"
    DamageVolumeActorRecords records{};  // +0x120
    // +0x300 bits 30/31 are handed on: 31 set when records were given, 30
    // attribute 0xA8DB95B1.
    uint32_t flags_300 = 0;
};
struct DamageVolumeActorInstanceDesc : GadgetActorInstanceDesc {
    using GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    uint32_t activationSpln = 0;        // 0xF0
    uint32_t activationTrigger = 0;     // 0xF4
    float detectRadius = -1.0f;         // 0xF8
    float activationRadius = -1.0f;     // 0xFC
    DamageVolumeActorRecords records{};  // 0x100
    uint32_t flags_2E0 = 0;             // 0x2E0
};

class TurretActorPlacement : public GadgetActorPlacement {   // 0x00B17258
public:
    using GadgetActorPlacement::GadgetActorPlacement;
    ~TurretActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001CBD04
    // The sound actor attributes and the turret's own (0x001CB740).
    void Parse(ape::xml::XmlElement* elem);
    uint32_t activationTrigger = 0;     // +0x110 attribute "ActivationTrigger" (hash)
    // +0x114..+0x12C attributes 0x09198A77, "AttackDelay", 0x0B109E97,
    // 0x0B10795B, 0x0B13D227 (those three not negative), "DetectRadius", 0xDBA26CDA.
    float field_114[7] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f};
    int32_t field_130 = -1;             // +0x130 attribute 0x9F5A4080
    bool field_134[2] = {true, true};   // +0x134, +0x135 attributes 0x3EFBF433, 0x4128CDCD
};
struct TurretActorInstanceDesc : GadgetActorInstanceDesc {
    using GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    uint32_t activationTrigger = 0;     // 0xF0
    float field_F4[7] = {};             // 0xF4..0x10C
    int32_t field_110 = -1;             // 0x110
    bool field_114[2] = {};             // 0x114, 0x115
};

class RadiusActivateActorPlacement : public GadgetActorPlacement {   // 0x00B17710
public:
    using GadgetActorPlacement::GadgetActorPlacement;
    ~RadiusActivateActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001D4620
    uint32_t activationTrigger = 0;     // +0x110 attribute "ActivationTrigger" (hash)
    float detectRadius = 0.0f;          // +0x114 attribute "DetectRadius"
};
struct RadiusActivateActorInstanceDesc : GadgetActorInstanceDesc {
    using GadgetActorInstanceDesc::GadgetActorInstanceDesc;
    uint32_t activationTrigger = 0;     // 0xF0
    float detectRadius = 0.0f;          // 0xF4
};

// Input mover: two vectors, four values and the control block.
using InputMoverActorBlock = entity::InputMoverControl;
class InputMoverActorPlacement : public ActorPlacement {   // 0x00B17978
public:
    using ActorPlacement::ActorPlacement;
    ~InputMoverActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001D80C4
    // The actor attributes, the vectors and values, the kind (bits 30-31)
    // and the control block from the last control child element; unlike the
    // definition the third mode keeps its flag bits unless the file names
    // them (0x001D7470).
    void Parse(ape::xml::XmlElement* elem);
    ape::Vec3 camOffset{};              // +0xF0
    ape::Vec3 field_100{};              // +0x100
    float field_110[4] = {};            // +0x110..+0x11C (InputMoverActorDef +0x190..+0x19C)
    InputMoverActorBlock block{};           // +0x120
    uint32_t flags_164 = 0;             // +0x164 bits 30/31 are handed on
};
struct InputMoverActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    ape::Vec3 field_D0{};               // 0xD0
    ape::Vec3 field_E0{};               // 0xE0
    float field_F0[4] = {};             // 0xF0..0xFC
    InputMoverActorBlock block{};           // 0x100
    uint32_t flags_144 = 0;             // 0x144
};

class PlayerTurretPlacement : public ActorPlacement {   // 0x00B17DE0
public:
    using ActorPlacement::ActorPlacement;
    ~PlayerTurretPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001DEB58
    float field_F0[2] = {};             // +0xF0, +0xF4 radians (attribute 0xBF3F0DB1, in degrees)
};
struct PlayerTurretInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[2] = {};             // 0xD0, 0xD4
};

class SafePlacement : public ActorPlacement {   // 0x00B18020
public:
    using ActorPlacement::ActorPlacement;
    ~SafePlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001E6F3C
    uint32_t rewardDefName = 0;         // +0xF0 attribute 0x06556689 (SafeDef::rewardDefName)
    float rewardOffset[3] = {};         // +0x100..+0x108 attribute 0xC88E4511
    uint32_t openScript = 0;            // +0x110 attribute 0x675C8395 (hash)
};
struct SafeInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    uint32_t rewardDefName = 0;         // 0xD0
    float rewardOffset[3] = {};         // 0xE0..0xE8
    uint32_t openScript = 0;            // 0xF0
};

class TargetRangeActorPlacement : public ActorPlacement {   // 0x00B186B0
public:
    using ActorPlacement::ActorPlacement;
    ~TargetRangeActorPlacement() override;
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;   // 0x001ED4F0
    // The scripted attributes and the tween's own (0x001ED004).
    void Parse(ape::xml::XmlElement* elem);
    float field_F0[2] = {};             // +0xF0 attribute 0x64231FD8
    float field_F8[2] = {};             // +0xF8 attribute 0x64231EEA
    // +0x100..+0x120 attributes 0x161851F3, 0xEFE3F2BE, 0x80F96352, 0x93116591,
    // 0x3F7939FE, 0x04623C7C, 0xDEC8B85D, "EmbedArrow", 0x6350BDB4 (hashes).
    uint32_t names[9] = {};
    float projectileSpeed = 0.0f;       // +0x124 attribute "ProjectileSpeed"
    float chargeSpeed = 0.0f;           // +0x128 attribute "ChargeSpeed"
    float field_12C = 0.0f;             // +0x12C attribute 0x48CDF4C0
    float field_130 = 0.0f;             // +0x130 attribute 0x81B5B597
    // +0x134..+0x13B attributes 0x6C2C79EC, "RopeEnabled", 0xF9C0C1B5,
    // 0x1E85A989, 0xD6F80AE3, 0x850F9FE3, "RayCastSpline", "HoldCam".
    bool field_134[8] = {false, true, false, true, true, false, false, false};
};
struct TargetRangeActorInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    float field_D0[2] = {};             // 0xD0
    float field_D8[2] = {};             // 0xD8
    uint32_t names[9] = {};             // 0xE0..0x100
    float projectileSpeed = 0.0f;       // 0x104
    float chargeSpeed = 0.0f;           // 0x108
    float field_10C = 0.0f;             // 0x10C
    float field_110 = 0.0f;             // 0x110
    bool field_114[8] = {};             // 0x114..0x11B
};

#define SLY_PLACEMENT(Name, Base)                 \
    class Name : public Base {                    \
    public:                                       \
        using Base::Base;                         \
        ~Name() override;                         \
    }

// Instance description of TimedStealProp (the placement's fields 0x20
// bytes lower).
struct TimedStealPropInstanceDesc : ActorInstanceDesc {
    using ActorInstanceDesc::ActorInstanceDesc;
    uint32_t field_D0 = 0;              // 0xD0
    ape::Vec3 field_E0{};               // 0xE0
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // 0xF0
    float stealTime = 0.0f;             // 0x100
    float failDamage = 0.0f;            // 0x104
    float field_108 = 0.0f;             // 0x108
    uint32_t field_10C = 0;             // 0x10C
    bool field_110 = false;             // 0x110
};

// Vtable 0x00B188F0.
class TimedStealPropPlacement : public ActorPlacement {
public:
    using ActorPlacement::ActorPlacement;
    ~TimedStealPropPlacement() override;
    // Slot 2 (0x001F6238).
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;
    // The scripted attributes and the prop's own (0x001F5E50).
    void Parse(ape::xml::XmlElement* elem);
    uint32_t field_F0 = 0;              // +0xF0 attribute 0x2899600F (hash)
    ape::Vec3 field_100{};              // +0x100 attribute 0xEF4DDD13
    // +0x110 orientation (attribute 0xC7400937, Euler angles in degrees).
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    float stealTime = 0.0f;             // +0x120 attribute "StealTime"
    float failDamage = 0.0f;            // +0x124 attribute "FailDamage"
    float field_128 = 0.0f;             // +0x128 attribute 0x6AA47C5A
    uint32_t field_12C = 0;             // +0x12C attribute 0x6AA4B8C7 (hash)
    bool field_130 = false;             // +0x130 attribute 0xEA3BBF97
};

#undef SLY_PLACEMENT

// Placement of the push blocks (definitions with type bit 0x20000; vtable
// 0x00B16088, 0x110 bytes; element "PushBlock"). NOTE: the meaning of the
// points is unknown.
class PushBlockPlacement : public ScriptedEntityPlacement {
public:
    using ScriptedEntityPlacement::ScriptedEntityPlacement;
    ~PushBlockPlacement() override;
    // The scripted attributes, the word and up to four points (children
    // 0x65AF9A49, attribute "OffsetXY") (0x001B5438).
    void Parse(ape::xml::XmlElement* elem);

    using Entry = entity::PushBlockDef::Point;
    // Slot 2 (0x001B57A4): the scripted copy, then the entries (appended)
    // and the word.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    ape::ApeTArray<Entry> field_EC{4, nullptr, true};   // +0xEC copied from the definition (+0xC0)
    float moveSpeed = 0.0f;            // +0x100 from the definition (+0xE8); attribute "MoveSpeed"
};
struct PushBlockInstanceDesc : ScriptedInstanceDesc {
    using ScriptedInstanceDesc::ScriptedInstanceDesc;
    ape::ApeTArray<PushBlockPlacement::Entry> field_C8;   // 0xC8
    float moveSpeed = 0.0f;            // 0xDC
};

// Placement of the definitions with registry flag 0x40 (vtable 0x00B138E8,
// 0xD0 bytes; element "EntitySimple"): a binding list and a script name.
// NOTE: the entity class is not identified.
class EntitySimplePlacement : public EntityPlacement {
public:
    // 0x000CBB40: the base placement, the script name from the (scripted)
    // definition's field_B4.
    EntitySimplePlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                    const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31, bool bit30,
                    void* field74 = 0);
    ~EntitySimplePlacement() override;
    // Slot 2 (0x000DE454): the base copy, the word and the bindings (appended).
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    ape::ApeTArray<ScriptPropertyOverride> bindings{16, nullptr, true};   // +0xB4 (child element 0xC3B709C0)
    uint32_t scriptLifetime = 0;       // +0xC8 attribute "ScriptLifetime" (hash)
};
struct EntitySimpleInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    ape::ApeTArray<ScriptPropertyOverride> bindings;   // 0x90
    uint32_t scriptLifetime = 0;       // 0xA4
};

// Placements built straight on the base placement. NOTE: the meanings of
// their own fields are not known.

// One piece of a breakable chain definition (12 bytes). NOTE: three floats
// of unknown meaning.
struct BreakableChainPiece {
    float values[3];
};

// Placement of a breakable chain (vtable 0x00B15008, 0xD0 bytes; type bit
// 0x400): its own copy of the definition's pieces.
class BreakableChainPlacement : public EntityPlacement {
public:
    BreakableChainPlacement(const char* placementName, entity::BreakableChainDef* ownerDef, ape::world::ApeObj* source,
                            const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31,
                            bool bit30, void* field74);
    ~BreakableChainPlacement() override;
    // Slot 2 (0x001A5FF4): the base copy and the pieces (appended).
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    ape::ApeTArray<BreakableChainPiece> pieces{16, nullptr, true};   // +0xB4
};
struct BreakableChainInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    ape::ApeTArray<BreakableChainPiece> pieces;   // 0x90
};

// Vtable 0x00B15180; type bit 0x800.
class ChainPlacement : public EntityPlacement {
public:
    ChainPlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                   const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31, bool bit30,
                   void* field74, uint32_t valueB4);
    ~ChainPlacement() override;
    // Slot 2 (0x001A7D48): the base copy and the word.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    uint32_t field_B4 = 0;             // +0xB4
};
struct ChainInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    uint32_t field_90 = 0;             // 0x90
};

// Vtable 0x00B162B0; type bit 0x1000.
class RopePlacement : public EntityPlacement {
public:
    RopePlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                  const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31, bool bit30,
                  void* field74, ape::world::ApeObj* valueE0, const ape::Vec3& pointC0, const ape::Vec3& pointD0,
                  uint32_t valueE4, bool flagE8);
    ~RopePlacement() override;
    // Slot 2 (0x001BB920): the base copy, the two points and words, and the
    // flag when it is set.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;

    ape::Vec3 field_C0{};              // +0xC0 start offset on the source object
    ape::Vec3 field_D0{};              // +0xD0 end offset on the end object
    ape::world::ApeObj* field_E0 = nullptr;   // +0xE0 end object
    uint32_t field_E4 = 0;             // +0xE4 segment count ("NumSegments")
    bool field_E8 = false;             // +0xE8
};
struct RopeInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    ape::Vec3 field_90{};              // 0x90 start offset on the source object
    ape::Vec3 field_A0{};              // 0xA0 end offset on the end object
    ape::world::ApeObj* field_B0 = nullptr;   // 0xB0 end object (null for a free end)
    uint32_t field_B4 = 0xFFFFFFFFu;   // 0xB4 segment count (<= 0: from the definition / length)
    uint8_t field_B8 = 0;              // 0xB8 bit 0: rope flag 0x1000
    uint8_t field_B9 = 0;              // 0xB9 spline tag 0x89962D6F
    uint8_t field_BA = 0;              // 0xBA spline tag 0xA78B0427
    uint8_t field_BB = 0;              // 0xBB spline tag 0x8B3AAEC9
    bool field_BC = false;             // 0xBC spline tag "Raycast" (0x65AF9A49)
};

// Instance description of GuideMarkerPlacement.
struct GuideMarkerInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    void* label = nullptr;             // 0x90 see GuideMarkerPlacement::label
    bool field_94 = false;             // 0x94
};
// Vtable 0x00B193A8; sets bit 7 of the word at +0x0C. The radar spawns its
// path guides (marker entities) with it.
class GuideMarkerPlacement : public EntityPlacement {
public:
    // Slot 2 (0x0020AB8C): the base copy and the two values.
    void FillInstanceDesc(EntityInstanceDesc& desc) const override;
    GuideMarkerPlacement(const char* placementName, EntityDef* ownerDef, const ape::Matrix34& placementTransform,
                    bool bit31, void* labelObject, bool flagB8);
    ~GuideMarkerPlacement() override;

    // +0xB4 the GUI text instance naming the marked job / hideout
    // ("MarkerName_Inst"), or null.
    void* label = nullptr;
    bool field_B8 = false;             // +0xB8
};

} // namespace objects
} // namespace sly

namespace sly {
namespace objects {
// The placement loader (0x000CC920): builds the placement of a level file's
// entity element by its element name (with the "name" attribute and the
// definition named by "associatedDef" when it is of the right class), reads
// the common attributes and attachment records and registers it by name.
// Null for unnamed or already registered placements and unknown elements.
EntityPlacement* LoadEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

// Placement loaders of the plain scripted / actor / physical entity elements
// (0x000CC728, 0x000CC510, and inline in 0x000CC920).
EntityPlacement* ParseScriptedEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def);
EntityPlacement* ParseActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                     EntityDef* def);
EntityPlacement* ParsePhysicalEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def);
// Placement loaders of the actor group / hit counter, chain and rope
// elements (0x001AA360, 0x001AB7A0, 0x001A7C70, 0x001BB830).
EntityPlacement* ParseActorGroupPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const char* name, EntityDef* def);
EntityPlacement* ParseDamageMoverActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                               const char* name, EntityDef* def);
EntityPlacement* ParseChainPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                     EntityDef* def);
EntityPlacement* ParseRopePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                    EntityDef* def);
// Sound, signal and 0x00B15E48 actor placement loaders (0x001AE130,
// 0x001B0398, 0x001B2718).
EntityPlacement* ParseGadgetActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const char* name, EntityDef* def);
EntityPlacement* ParseRollerActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def);
EntityPlacement* ParsePullHookActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def);
// Script object actor and two sound actor placement loaders (0x001BDDC0,
// 0x001BF4E0, 0x001C0E70).
EntityPlacement* ParseSpringboardActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                 const char* name, EntityDef* def);
EntityPlacement* ParseDamageSwitchActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
EntityPlacement* ParsePressSwitchActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
// Light, tracked-trigger and turret sound actor placement loaders
// (0x001C3040, 0x001C6D30, 0x001CBA90).
EntityPlacement* ParsePressDeactivateActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
EntityPlacement* ParseDamageVolumeActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
EntityPlacement* ParseTurretActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
// Door sound actor and interactive prop placement loaders (0x001D4328,
// 0x001DE9D8).
EntityPlacement* ParseInputMoverActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def);
EntityPlacement* ParseRadiusActivateActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
EntityPlacement* ParsePlayerTurretPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
// Safe placement loader (0x001E6D78).
EntityPlacement* ParseSafePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                    EntityDef* def);
// Tween actor and TimedStealProp placement loaders (0x001ED358, 0x001F60D8).
EntityPlacement* ParseTargetRangeActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const char* name, EntityDef* def);
EntityPlacement* ParseTimedStealPropPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def);
// Item and 0x00B19178 rigid entity placement loaders (0x001FAB38,
// 0x002048A0).
EntityPlacement* ParseItemPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def);
EntityPlacement* ParseBentleyRemotePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                 const char* name, EntityDef* def);
// Breakable chain placement loader (0x001A5C90).
EntityPlacement* ParseBreakableChainPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def);
// Push block placement loader (0x001B55C8).
EntityPlacement* ParsePushBlockPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                         const char* name, EntityDef* def);
// Placement loaders of the rigid-body scripted classes (0x00167F58,
// 0x0016CBE0, 0x00177D78, 0x0017F1A0, 0x00190EA0).
EntityPlacement* ParseRigidPropPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                         EntityDef* def);
EntityPlacement* ParseCompoundEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def);
EntityPlacement* ParseAlterEgoPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                        EntityDef* def);
EntityPlacement* ParseSystemCrackerShipPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def);
EntityPlacement* ParseSystemCrackerDronePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def);
} // namespace objects
} // namespace sly

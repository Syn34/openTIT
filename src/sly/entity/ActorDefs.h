// openTIT - Definitions of the actor variants and a few other entity classes
// that add nothing the ported code reads (0x00750EAC-0x00759358).
//
// Only their destructors (and TeleporterActorDef's Spawn) are console functions
// of their own; each class names its console vtable and the entity class its
// Spawn builds. Names follow the entity classes in ActorVariants.h /
// ActorEntities.h.
#pragma once

#include "sly/entity/InputMoverControl.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/PropEntities.h"

namespace sly {
namespace entity {

#define SLY_ACTOR_DEF(Name, Base)       \
    class Name : public Base {          \
    public:                             \
        ~Name() override;               \
    }

// Plain actor definitions (base ActorDef).
// 0x00B152C8, spawns ActorGroup. The fields are the defaults of its
// placements.
class ActorGroupDef : public ActorDef {
public:
    explicit ActorGroupDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~ActorGroupDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    float field_130[4] = {};            // 0x130
    bool field_140 = false;             // 0x140
};
// 0x00B15508, spawns DamageMoverActor. NOTE: as above.
class DamageMoverActorDef : public ActorDef {
public:
    explicit DamageMoverActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~DamageMoverActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    float field_130[5] = {};            // 0x130
    int32_t field_144 = -1;             // 0x144 zero-based index (-1: none)
    uint32_t flags_148 = 0x80000000u;   // 0x148 bits 30/31: placement defaults
};
// 0x00B15748, spawns DispenserActor. NOTE: the fields are placement defaults.
class DispenserActorDef : public ActorDef {
public:
    explicit DispenserActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~DispenserActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    uint32_t field_130 = 0;             // 0x130 hash
    uint32_t field_134 = 0;             // 0x134 hash
    float field_138 = 0.0f;             // 0x138
    uint32_t flags_13C = 0;             // 0x13C bits 30/31
};
// 0x00B15BD8, spawns RollerActor (0x180 bytes). NOTE: the fields are
// placement defaults; names unknown.
class RollerActorDef : public ActorDef {
public:
    // Copies the class fields of the description (0x001AF598).
    explicit RollerActorDef(const struct RollerActorDefDesc& desc);
    ~RollerActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    ape::Vec3 direction{0.0f, 0.0f, 1.0f, 0.0f};   // 0x130 unit vector
    float field_140[7] = {1.0f, 6.0f, 3.5f, 2.0f, 0.5f, 6.0f, 3.5f};   // 0x140..0x158
    float field_15C = 18.849556f;       // 0x15C radians
    float field_160 = 0.08726646f;      // 0x160 radians
    float field_164 = 0.1f;             // 0x164
    float field_168 = 0.0f;             // 0x168
    float field_16C = 0.0f;             // 0x16C
    float field_170 = 0.0f;             // 0x170
    // 0x174 top byte: zero-based index (0xFF none); bits 20-23 placement
    // default flags.
    uint32_t flags_174 = 0xFF900000u;
};
// 0x00B15E18, spawns PullHookActor. NOTE: only the placement defaults.
class PullHookActorDef : public ActorDef {
public:
    explicit PullHookActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~PullHookActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    uint32_t field_130[3] = {};         // 0x130 hashes
    float field_13C[5] = {1.0f, 2.0f, 1.0f, 1.0f, 0.0f};   // 0x13C..0x14C
};
// 0x00B163F0, spawns SpringboardActor. NOTE: only the placement defaults.
class SpringboardActorDef : public ActorDef {
public:
    explicit SpringboardActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~SpringboardActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    float launchVel = 0.0f;             // 0x130 attribute "LaunchVel"
    ape::Vec3 field_140{};              // 0x140 attribute "LaunchRot"
};
// Button bits of a button name hash (0x001D6164); 0x40 for unknown names.
uint32_t InputButtonMask(uint32_t buttonName);

// Input mover definition (vtable 0x00B17948; spawns InputMoverActor).
class InputMoverActorDef : public ActorDef {
public:
    // The actor fields, then its own (0x001D5A40).
    explicit InputMoverActorDef(const struct InputMoverActorDefDesc& desc);
    ~InputMoverActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7: an InputMoverActor (0x001D5DC8)
    char hudPrompt[0x20] = {};          // 0x12E "hudPromptMsg" (packed into the definition flags' low half)
    ape::Vec3 field_150{};              // 0x150 attribute "InputterOffset"
    ape::Vec3 field_160{};              // 0x160 attribute "InputterRot" (radians; degrees in the file)
    ape::Vec3 field_170{};              // 0x170 attribute 0xA21F9D02
    ape::Vec3 field_180{};              // 0x180 attribute "CamRot" (radians; degrees in the file)
    float field_190 = 50.0f;            // 0x190 attribute 0x760CBA9E
    float field_194 = 0.0f;             // 0x194 attribute 0x176EDFCF
    float field_198 = 0.5f;             // 0x198 attribute 0x440242A6
    float field_19C = 0.5f;             // 0x19C attribute 0x7D51873B
    float field_1A0 = -1.0f;            // 0x1A0 attribute "MoveToInputTime"
    InputMoverControl control;          // 0x1A4
    uint32_t field_1E8 = 0;             // 0x1E8 hash 0xCC4EF294
    // 0x1EC bits 31/30/29: attributes 0x65AFACDF, 0x59C5087E, 0xB9AB0DC3;
    // bits 27-28: hash 0xA50A23DF (0x03FCEF54 1, 0xFF4019A3 2, else 0);
    // bit 26: 0x73D6C6F2; bit 25: 0x57DA11C3.
    uint32_t moverFlags = 0;
};
// 0x00B18680, spawns TargetRangeActor (0x1B0 bytes). NOTE: field names unknown;
// several are placement defaults.
class TargetRangeActorDef : public ActorDef {
public:
    explicit TargetRangeActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~TargetRangeActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    uint32_t field_130 = 0;             // 0x130 index of the "type" value
    uint32_t projDefName = 0;           // 0x134 attribute "ProjDefName"
    ape::Vec3 projOffset{};             // 0x140 attribute "ProjOffset"
    uint32_t field_150 = 0;             // 0x150 hash 0xEFE3F2BE
    uint32_t field_154 = 0;             // 0x154 hash 0x80F96352
    ape::Vec3 ropeOffset{};             // 0x160 attribute "RopeOffset"
    ape::Vec3 field_170{};              // 0x170 attribute 0xE7590BDA
    ape::Vec3 attachOffsetPos{};        // 0x180 attribute "AttachOffsetPos"
    ape::Vec3 attachOffsetRot{};        // 0x190 attribute "AttachOffsetRot" (angles; degrees in the file)
    uint32_t field_1A0 = 0;             // 0x1A0 hash 0x6350BDB4
    uint32_t field_1A4 = 0;             // 0x1A4 hash 0x04623C7C
    float field_1A8 = 0.0f;             // 0x1A8 attribute 0x81B5B597
};
// 0x00B188C0, spawns TimedStealProp (0x170 bytes). NOTE: field names unknown.
class TimedStealPropDef : public ActorDef {
public:
    explicit TimedStealPropDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~TimedStealPropDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
    uint32_t field_130 = 0;                         // 0x130 hash 0x2899600F
    ape::Vec3 field_140{};                          // 0x140 attribute 0xEF4DDD13
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};     // 0x150 from attribute 0xC7400937 (degrees)
    float field_160[3] = {};                        // 0x160 attributes "StealTime", "FailDamage", 0x6AA47C5A
    uint32_t field_16C = 0;                         // 0x16C hash 0x6AA4B8C7
};

// Sound actor definitions (base GadgetActorDef).
// 0x00B16630. NOTE: only the placement defaults.
class DamageSwitchActorDef : public GadgetActorDef {
public:
    // The sound actor fields, then its own (0x001BE8CC).
    explicit DamageSwitchActorDef(const struct DamageSwitchActorDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001BEFE8)
    ~DamageSwitchActorDef() override;
    uint32_t field_190 = 0;             // 0x190 starting switch position: 0 "OFF", 1 "ON" (attribute "StartState")
    float field_194 = -1.0f;            // 0x194 attribute 0xA6710C18
    bool field_198 = false;             // 0x198 attribute 0xD28465E5
    bool field_199 = false;             // 0x199 attribute 0xF0169515
};
// 0x00B16898. NOTE: only the placement defaults.
class PressSwitchActorDef : public GadgetActorDef {
public:
    // The sound actor fields, then its own (0x001C011C).
    explicit PressSwitchActorDef(const struct PressSwitchActorDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001C0A10)
    ~PressSwitchActorDef() override;
    int32_t field_190 = -1;             // 0x190 zero-based index (attribute 0xCBC57F7D, one-based)
    uint32_t activationSpln = 0;        // 0x194 hash "ActivationSpln"
    float field_198 = 0.0f;             // 0x198 attribute 0x08C08CA8
    // 0x19C bits 31 (0xD28465E5) and 30 (0xD02B978A): placement defaults.
    uint32_t flags_19C = 0x40000000u;
};
// 0x00B16FD0: six trigger volumes ("Trigger" children of the definition).
class WindVolumeActorDef : public GadgetActorDef {
public:
    // One trigger volume (0x60 bytes). NOTE: field meanings unknown; the
    // attribute hashes are given.
    struct Volume {
        uint32_t partName = 0;                      // +0x00 attribute "PartName"
        ape::Vec3 halfSize{};                       // +0x10 attribute "halfSize"
        ape::Vec3 offsetPos{};                      // +0x20 attribute "OffsetPos"
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f}; // +0x30 from attribute 0x313AB844 (degrees)
        bool isAabb = true;                         // +0x40 attribute "isAabb"
        bool isKeyframed = false;                   // +0x41 attribute "IsKeyframed"
        uint32_t field_44 = 0;                      // +0x44 NOTE: the parser reads "WindType" and drops it
        float rampUp = 0.0f;                        // +0x48 attribute "RampUp"
        float rampDown = 0.0f;                      // +0x4C attribute "RampDown"
        float field_50 = 0.0f;                      // +0x50 attribute 0x7C8F6049
        float resistance = 0.0f;                    // +0x54 attribute "resistance"
    };
    static constexpr int kVolumeCount = 6;
    // The sound actor fields, then the volumes (0x001C7F28).
    explicit WindVolumeActorDef(const struct WindVolumeActorDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001C96B8)
    ~WindVolumeActorDef() override;
    int32_t field_190 = 0x16;                       // 0x190 NOTE: always 22
    Volume volumes[kVolumeCount];                   // 0x1A0
};
// 0x00B17228: the gadget turret's definition.
class TurretActorDef : public GadgetActorDef {
public:
    // The sound actor fields, then its own (0x001C9E34).
    explicit TurretActorDef(const struct TurretActorDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001CB448)
    ~TurretActorDef() override;
    uint32_t aimPartName = 0;           // 0x190 hash "GunPart": bone (or object) the turret aims from
    uint32_t field_194 = 0;             // 0x194 hash 0x7997D9A2 (an object)
    uint32_t field_198 = 0;             // 0x198 hash 0xC72945F3 (an object)
    ape::Vec3 aimOffset{};              // 0x1A0 attribute 0xCC0D6864
    uint32_t field_1B0 = 0;             // 0x1B0 hash 0x7242FC8F
    // Placement defaults (TurretActorPlacement +0x110..+0x135).
    uint32_t activationTrigger = 0;     // 0x1B4 attribute "ActivationTrigger"
    float field_1B8[7] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f};   // 0x1B8..0x1D0
    float field_1D4 = 0.34906584f;      // 0x1D4 attribute 0x2D3AC4D0 (radians; degrees in the file)
    float field_1D8 = 0.08726646f;      // 0x1D8 attribute 0x2C30B0AF (radians; degrees in the file)
    uint32_t mode = 0;                  // 0x1DC index of hash "TargetOrder" in {0x13234CFF, 0x8FA5D8C3}
    int32_t field_1E0 = -1;             // 0x1E0
    bool field_1E4 = true;              // 0x1E4
    bool field_1E5 = true;              // 0x1E5
    bool field_1E6 = true;              // 0x1E6 attribute 0xAD4866C3
    bool field_1E7 = false;             // 0x1E7 attribute 0xC4F817C0
};
// 0x00B17490: the sentry light definition ("SentryLight" element).
class SentryLightActorDef : public GadgetActorDef {
public:
    // The sound actor fields, then its own (0x001CFE00).
    explicit SentryLightActorDef(const struct SentryLightActorDefDesc& desc);
    ~SentryLightActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001D1B18)
    uint32_t field_190 = 0;             // 0x190 hash 0x503616D9: bone or object of the second part
    uint32_t field_194 = 0;             // 0x194 hash 0x5B85769D: bone or object that aims
};
// 0x00B176E0
class RadiusActivateActorDef : public GadgetActorDef {
public:
    // The sound actor fields, then its own (0x001D3A24).
    explicit RadiusActivateActorDef(const struct RadiusActivateActorDefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001D40A8)
    ~RadiusActivateActorDef() override;
    uint32_t activationTrigger = 0;     // 0x190 placement default (attribute "ActivationTrigger")
    float detectRadius = 0.0f;          // 0x194 placement default (attribute "DetectRadius")
    // 0x198 hash 0xCD839910: character (CharacterDef::characterName) a near player must be to
    // open the actor; 0 for anyone.
    uint32_t requiredCharacter = 0;
};

// Plain entity definitions.
// Rope definitions ("EntityDefRope", element "Rope", vtable 0x00B16280, type
// bit 0x1000; spawns RopeEntity 0x00B162C8). The rope is a chain of segment
// geometry instances (up to eight prototypes, picked per segment by a
// pattern) along a spline the rope solver bends.
class EntityDefRope : public EntityDef {
public:
    // Segment prototype patterns ("Pattern" attribute).
    enum Pattern : uint8_t {
        kPattern_Loop = 0,      // 0 1 2 0 1 2 ...
        kPattern_Hold,          // 0 1 2 2 2 ...
        kPattern_PingPong,      // 0 1 2 1 0 1 ...
        kPattern_Stretch,       // spread evenly over the rope
        kPattern_EndCap,        // first and last prototypes at the ends, the rest between
        kPattern_Tile,          // NOTE: name from a hash match; counts up from both ends
        kPattern_Random,
    };
    static constexpr int kMaxSegmentDefs = 8;

    explicit EntityDefRope(const struct RopeDefDesc& desc);   // 0x001B9B70
    ~EntityDefRope() override;
    Entity* Spawn(EntityPlacement* placement) override;      // slot 7 (0x001BADD8)

    uint8_t Pattern() const { return uint8_t(packed & 7); }
    int SegmentDefCount() const { return (packed >> 3) & 7; }
    uint8_t SurfaceType() const { return uint8_t((packed >> 6) & 0x1F); }
    uint8_t SplineType() const { return uint8_t(packed >> 11); }

    uint32_t segmentDefNames[kMaxSegmentDefs] = {};          // 0x8C "segment" elements' "Def"
    // 0xAC the prototypes found, packed from the front (SegmentDefCount()).
    ape::world::ApeDef* segmentDefs[kMaxSegmentDefs] = {};
    ape::Vec3 segmentScale{1.0f, 1.0f, 1.0f, 0.0f};          // 0xD0 "SegmentScale"
    int16_t numSegments = -1;                                // 0xE0 "NumSegments" (<= 0: tuning default)
    // 0xE2 bits 0-2 pattern, 3-5 prototype count, 6-10 surface type, 11-15
    // spline type (index into the spline type names, 6 = "Rope").
    uint16_t packed = 0;
    float segmentLength = 0.0f;                              // 0xE4 prototype height scaled, plus spacing
    float spacingHalf = 0.0f;                                // 0xE8 half the gap between segments
    float tension = 0.0f;                                    // 0xEC "Tension"
    float segmentMass = 0.0f;                                // 0xF0 "SegmentMass"
    float dampingWorld = 0.0f;                               // 0xF4 "DampingWorld"
    float dampingLocal = 0.0f;                               // 0xF8 "DampingLocal"
    float springRetract = 0.0f;                              // 0xFC "SpringRetract"
    float springExtend = 0.0f;                               // 0x100 "SpringExtend"
    float thickness = 0.0f;                                  // 0x104 "Thickness"
    float spacing = 0.0f;                                    // 0x108 "Spacing" (fraction of the height)
};

// Description of rope definitions (EntityDefDesc + 0x5C bytes).
struct RopeDefDesc : EntityDefDesc {
    explicit RopeDefDesc(const EntityDefDesc& loader);
    // Values over the parent's (another rope): "segment" child elements
    // (their "Def"), the segment scale and count, the solver values, the
    // spline type, surface type and pattern (0x001BAFFC).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    uint32_t segmentDefNames[EntityDefRope::kMaxSegmentDefs] = {};   // 0x4C
    ape::Vec3 segmentScale{1.0f, 1.0f, 1.0f, 0.0f};                  // 0x70
    // 0x80 tension, segment mass, world / local damping, retract / extend
    // spring (negative: the Entity.Rope tuning value), thickness, spacing.
    float tension = -1.0f;
    float segmentMass = -1.0f;
    float dampingWorld = -1.0f;
    float dampingLocal = -1.0f;
    float springRetract = -1.0f;
    float springExtend = -1.0f;
    float thickness = 0.0f;
    float spacing = 0.0f;
    int32_t numSegments = -1;                                         // 0xA0
    uint8_t splineType = 6;                                           // 0xA4 "Rope"
    uint8_t surfaceType = 0;                                          // 0xA5
    uint8_t pattern = 0;                                              // 0xA6
};
// 0x001BB6C4.
EntityDef* CreateRopeDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                         const EntityDef* parent);
// GuideMarkerDef (the radar guide definition) lives in MiscEntities.h.

// CollectItemDef (vtable 0x00B18F18) is declared in PropEntities.h.

#undef SLY_ACTOR_DEF

// Definition of TeleporterActor (vtable 0x00B18458): it spawns nothing itself.
class TeleporterActorDef : public ActorDef {
public:
    explicit TeleporterActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~TeleporterActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7
};

// Definition of breakable chains (element "BreakableChain", vtable
// 0x00B14FD8, type bit 0x400; spawn 0x001A51E8): one record per piece.
class BreakableChainDef : public EntityDef {
public:
    // Three per-piece values (attributes "TimeRampup", 0xEABE8E36, "TimeRampdown"
    // of a piece element; 3 each by default, never negative).
    struct Record {
        float timeRampUp = 3.0f;
        float field_04 = 3.0f;
        float timeRampDown = 3.0f;
    };
    explicit BreakableChainDef(const struct BreakableChainDefDesc& desc);   // 0x001A44E0
    ~BreakableChainDef() override;
    // Slot 7: a breakable chain (BreakableChain) with the definition's pieces
    // followed by the placement's (0x001A51E8).
    Entity* Spawn(EntityPlacement* placement) override;
    ape::ApeTArray<Record> records{16, nullptr, true};   // 0x8C
    uint32_t field_A0 = 0;            // 0xA0 hash attribute 0x0593DA57
    uint32_t field_A4 = 0;            // 0xA4 hash attribute 0x93257D06
    ape::Vec3 angles{};               // 0xB0 radians (attribute 0x04BF2E44, degrees)
    ape::Vec3 field_C0{};             // 0xC0 attribute 0x5E4680E6
    uint32_t field_D0 = 0;            // 0xD0 hash attribute 0x3918A366
};

// Description of breakable chains (EntityDefDesc + 0x48 bytes).
struct BreakableChainDefDesc : EntityDefDesc {
    BreakableChainDefDesc() = default;
    // Values over the parent's (another breakable chain) (0x001A54A8). A
    // piece count (attribute "NumPieces") makes that many default pieces;
    // piece elements (0x048992CE, 1-based "index" 0x042930B2) set their values.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    ape::ApeTArray<BreakableChainDef::Record> records{16, nullptr, true};   // 0x4C
    uint32_t field_60 = 0;            // 0x60
    uint32_t field_64 = 0;            // 0x64
    ape::Vec3 angles{};               // 0x70
    ape::Vec3 field_80{};             // 0x80
    uint32_t field_90 = 0;            // 0x90
};
// 0x001A5AD8.
EntityDef* CreateBreakableChainDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                   const EntityDefDesc& loader, const EntityDef* parent);

} // namespace entity
} // namespace sly

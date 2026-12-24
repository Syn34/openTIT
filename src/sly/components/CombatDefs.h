// openTIT - The <Combat> element of the entity files (0x00272588-0x00274E00):
// named attacks (<Attack>, records of vtable 0x00B1C020 in the map
// 0x0105752C) and hit reactions (<Reaction>, records of vtable 0x00B1C030 in
// the map 0x01057544) that combat components refer to by name.
#pragma once

#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"

#include <cstdint>

namespace ape { class ApeAnimScript; }
namespace sly { namespace audio { struct SoundName; } namespace entity { class Entity; } }
namespace ape { namespace xml { class XmlElement; } }

namespace sly {
namespace components {

class CombatComponent;

// A hit reaction (0x80 bytes). Attribute names in quotes are recovered, the
// others keep their hash.
class CombatReaction {
public:
    // The parsed attributes (filled by ParseCombatReaction).
    struct Desc {
        const char* name = nullptr;     // +0x00 "name"
        uint32_t type = 0;              // +0x04 "Type"
        bool freeze = false;            // +0x08 "Freeze"
        bool animVel = false;           // +0x09 "AnimVel"
        bool animRot = false;           // +0x0A "AnimRot"
        uint32_t animGnd = 0;           // +0x0C "AnimGnd"
        uint32_t animAir = 0;           // +0x10 "AnimAir"
        uint32_t animWall = 0;          // +0x14 "AnimWall"
        uint32_t animLoop = 0;          // +0x18 "AnimLoop"
        float timeMin = 3.4028235e38f;  // +0x1C "TimeMin"
        float timeMax = -1.0f;          // +0x20 "TimeMax"
        float field_24 = 0.0f;          // +0x24 attribute 0x716A8C33
        float field_28 = 0.0f;          // +0x28 attribute "TimeStun"
        float knockback = 0.0f;         // +0x2C "Knockback"
        float field_30 = 0.0f;          // +0x30 attribute "KnockUp"
        float frictionScalar = 1.0f;    // +0x34 "FrictionScalar"
        uint32_t script = 0;            // +0x38 "Script"
        uint32_t field_3C = 0;          // +0x3C attribute "LayerCancel"
        uint32_t reactionNext = 0;      // +0x40 "ReactionNext"
        uint32_t reactionDeath = 0;     // +0x44 "ReactionDeath"
        uint32_t reactionLand = 0;      // +0x48 "ReactionLand"
    };

    // Builds the reaction and registers it by name.
    explicit CombatReaction(const Desc& desc);
    // Leaves the registry.
    virtual ~CombatReaction();

    // Flags (+0x60).
    enum Flags : uint32_t {
        kReact_Freeze  = 0x80000000u,
        kReact_AnimVel = 0x40000000u,
        kReact_AnimRot = 0x20000000u,
    };
    // @func 0x0074C010 CombatReaction::Freezes
    bool Freezes() const { return (flags & kReact_Freeze) != 0; }
    // @func 0x0074C364 CombatReaction::UsesAnimVelocity
    bool UsesAnimVelocity() const { return (flags & kReact_AnimVel) != 0; }
    // The knockback launch (field_50, field_54, knockbackSpeed) as a vector.
    // @func 0x0074C348 CombatReaction::KnockbackLaunch
    ape::Vec3 KnockbackLaunch() const { return {field_50, field_54, knockbackSpeed, 0.0f}; }
    // @func 0x0074C37C CombatReaction::UsesAnimRotation
    bool UsesAnimRotation() const { return (flags & kReact_AnimRot) != 0; }

    // Times of the reaction (0x0074BFF8): 0 how long it lasts ("TimeMax";
    // negative: the length of its animation), 1 when it may be left early
    // ("TimeMin"), 2 how long it ignores a new hit (field_40).
    float Time(int index) const;
    // Animation `index`: 0 on the ground, 1 in the air, 2 on a wall, 3 the
    // loop played once the reaction is over. NOTE: the console reads these
    // with CombatAttack::Anim (0x00760840; same offsets).
    uint32_t Anim(int index) const
    {
        const uint32_t anims[] = {animGnd, animAir, animWall, animLoop};
        return anims[index];
    }

    char name[0x20] = {};               // +0x04
    uint32_t nameHash = 0;              // +0x24
    uint32_t animGnd = 0;               // +0x28
    uint32_t animAir = 0;               // +0x2C (AnimGnd when not given)
    uint32_t animWall = 0;              // +0x30 (AnimGnd when not given)
    uint32_t animLoop = 0;              // +0x34
    float timeMax = -1.0f;              // +0x38
    float timeMin = 0.0f;               // +0x3C
    float field_40 = 0.0f;              // +0x40
    float field_44 = 0.0f;              // +0x44
    uint32_t type = 0;                  // +0x48
    float field_50 = 0.0f;              // +0x50 with field_54 and knockbackSpeed: the knockback launch (local x, y, z)
    float field_54 = 0.0f;              // +0x54
    float knockbackSpeed = 0.0f;        // +0x58 the negated "Knockback"
    uint32_t flags = 0;                 // +0x60 Flags
    float frictionScalar = 1.0f;        // +0x64
    ape::ApeAnimScript* script = nullptr;   // +0x68 resolved in the global library
    uint32_t field_6C = 0;              // +0x6C NOTE: an animation layer, stopped when the reaction starts
    uint32_t reactionNext = 0;          // +0x70
    uint32_t reactionDeath = 0;         // +0x74
    uint32_t reactionLand = 0;          // +0x78
};

// A melee attack (vtable 0x00B1C020, 0x170 bytes), an <Attack> element of
// the <Combat> block. Attribute names in quotes are recovered, the others
// keep their hash.
class CombatAttack {
public:
    // Kinds of attack ("Type"; table 0x00AD4D70). NOTE: the first six names
    // are not recovered.
    enum Type : uint32_t {
        kType_Charge = 6,   // "Charge"
        kType_Land   = 7,   // "Land"
        kType_Sneak  = 8,   // "Sneak"
        kType_Crawl  = 9,   // "Crawl"
    };
    // Shape of the hit volume (attribute 0xC0503CDB; table 0x00AD4D98).
    enum Shape : uint32_t { kShape_Sphere = 0, kShape_Capsule = 1, kShape_Box = 2 };
    // Fastest movement allowed during the attack ("MoveLimit"; table
    // 0x00AD4DA4: "Stand", "Walk", "Run", "Sprint").
    enum MoveLimit : uint32_t { kMove_Stand = 0, kMove_Walk = 1, kMove_Run = 2, kMove_Sprint = 3 };
    // Side the hit comes from ("HitDirection"; table 0x00AD4D64).
    enum HitDirection : uint32_t { kHit_Front = 0, kHit_Left = 1, kHit_Right = 2 };
    static constexpr int kDamageTypeCount = 13;
    static constexpr int kMaxUpgrades = 4;

    // An <Upgrade> child: the attack is replaced by `attack` once upgrade
    // `upgrade` (stored as the "FLAG" value + 0x5A) is bought.
    struct Upgrade {
        uint32_t attack = 0;
        int32_t upgrade = 0;
    };

    // The parsed attributes (filled by ParseCombatAttack).
    struct Desc {
        const char* name = nullptr;          // "name"
        uint32_t animCS = 0;                 // "AnimCS"
        uint32_t animCL = 0;                 // "AnimCL"
        uint32_t animW = 0;                  // "AnimW"
        uint32_t animA = 0;                  // "AnimA"
        uint32_t animF = 0;                  // "AnimF"
        uint32_t layer = 0;                  // "Layer"
        uint32_t field_1C = 0xFFFFFFFFu;     // attribute "LayerCancel"
        uint32_t type = 0;                   // "Type"
        Shape shape = kShape_Sphere;         // attribute 0xC0503CDB
        MoveLimit moveLimit = kMove_Sprint;  // "MoveLimit"
        uint32_t autoNext = 0;               // "autoNext" (2 bits)
        // Plain switches, in the order of CombatAttack::Flags.
        bool switches[19] = {};
        uint32_t damageTypes = 0;            // <DamageTypes>: bit per damage type
        float timeAuto = 3.4028235e38f;      // "TimeAuto"
        float timeA[2] = {0.0f, 0.0f};       // attributes 0x7963D934 / 0x7963D846 (min, max)
        float timeWindup = -1.0f;            // "TimeWindup"
        float timeActive = -1.0f;            // "TimeActive"
        float timeB[2] = {3.4028235e38f, -1.0f};   // attributes 0xCCD66CAB / 0xCCD66BBD (min, max)
        float timeCombo = 0.0f;              // "TimeCombo"
        uint32_t script = 0;                 // "Script"
        uint32_t sound = 0;                  // attribute "SoundCL"
        uint32_t nextAttacks[3] = {};        // attributes 0xCD04676C / 0xCD047116 / 0xCD042E6E
        uint32_t attackCharge = 0;           // "AttackCharge"
        uint32_t attackLand = 0;             // "AttackLand"
        uint32_t attackSneak = 0;            // "AttackSneak"
        uint32_t hitDirection = 0;           // "HitDirection" (name hash)
        float damage[2] = {0.0f, 0.0f};      // "DamageMin", "DamageMax"
        float impulse[2] = {0.0f, 0.0f};     // "ImpulseMin", "ImpulseMax"
        uint32_t reactType = 0;              // "ReactType"
        ape::Vec3 colSizeStart = {0.0f, 0.0f, 0.0f, 0.0f};    // "ColSizeStart"
        ape::Vec3 colSizeEnd = {-1.0f, -1.0f, -1.0f, 0.0f};   // "ColSizeEnd" (negative: the start size)
        uint32_t colBoneName = 0;            // "ColBoneName"
        ape::Vec3 colOffset = {0.0f, 0.0f, 0.0f, 0.0f};       // "ColOffset"
        ape::Vec3 colOffsetEnd = {3.4028235e38f, 3.4028235e38f, 3.4028235e38f, 0.0f};   // "ColOffsetEnd" (unset: ColOffset)
        ape::Vec3 colAngles = {0.0f, 0.0f, 0.0f, 0.0f};       // "ColAngles" (degrees)
        uint32_t hitScript = 0;              // "HitScript"
        float powerCost = 0.0f;              // "PowerCost"
        Upgrade upgrades[kMaxUpgrades] = {{0, -1}};
    };

    // Switch bits of `flags` (+0x44); the attribute hash names each.
    // NOTE: the console keeps the type (bits 26-29), the shape (24-25),
    // autoNext (3-4) and the move limit (1-2) in the same word.
    enum Flags : uint32_t {
        kFlag_AnimVel  = 1u << 31,   // "AnimVel"
        kFlag_AnimRot  = 1u << 30,   // "AnimRot"
        kFlag_4A1B522D = 1u << 21,
        kFlag_EFF0622E = 1u << 20,
        kFlag_501DA6AA = 1u << 19,
        kFlag_D305ED47 = 1u << 18,
        kFlag_D305ED40 = 1u << 17,
        kFlag_08207E72 = 1u << 16,
        kFlag_EC86D714 = 1u << 15,
        kFlag_621926AD = 1u << 14,
        kFlag_54AA21EA = 1u << 13,
        kFlag_FAAEB4A0 = 1u << 12,
        kFlag_E481268B = 1u << 11,
        kFlag_74E91E4E = 1u << 10,
        kFlag_D679B744 = 1u << 9,
        kFlag_559E77BA = 1u << 8,
        kFlag_8996CB2C = 1u << 7,
        kFlag_408701E0 = 1u << 6,
        kFlag_A1064568 = 1u << 5,
    };
    static const uint32_t kSwitchFlags[19];

    // Builds the attack (the script names are looked up in the global
    // library) and registers it by name (0x00271DA8).
    explicit CombatAttack(const Desc& desc);
    // Leaves the registry and lets the sound go.
    virtual ~CombatAttack();

    // The attack `attacker` really performs: the first upgrade whose ability
    // the attacker has (and whose power cost a player can pay) replaces this
    // one, and that one may be upgraded again (0x00272660).
    const CombatAttack* ResolveUpgrade(const entity::Entity* attacker) const;
    // Whether a sphere of `radius` at `point` touches the hit volume (in the
    // space of `frame`): -1 while the volume's bounds are not measured yet
    // (0x00272F5C).
    int HitVolumeTouches(float radius, const ape::Matrix34& frame, const ape::Vec3& point) const;

    // Accessors the combat update uses.
    // Clip `index` of the attack: 0 AnimCS, 1 AnimCL, 2 AnimW, 3 AnimA, 4 AnimF.
    uint32_t Anim(int index) const;
    // The registered attack named by follow-up `index` (0x00760858): 0-5
    // the follow-up for attack slot 0-5 (only 0-2 can be given; 3-5, the
    // movement mode 2 slots, stay empty), 6 AttackCharge, 7 AttackLand,
    // 8 AttackSneak.
    static constexpr int kNext_Charge = 6;
    static constexpr int kNext_Land = 7;
    static constexpr int kNext_Sneak = 8;
    CombatAttack* NextAttack(int index) const;
    // Phase times (0x00760AE0), `bound` 0 / 1 of `phase`: 0 TimeAuto,
    // 1 the start window (max / min), 2 TimeWindup, 3 TimeActive, 4 the
    // recovery window (max / min), 5 TimeCombo. NOTE: the second value of
    // phases 0 and 5 is never set by the parser (0).
    float PhaseTime(int phase, int bound) const;
    // Damage / impulse: 0 the maximum, 1 the minimum (0x00760B18 / 0x00760B30).
    // @func 0x00760B18 CombatAttack::Damage
    float Damage(int index) const { return index ? damageMin : damageMax; }
    // @func 0x00760B30 CombatAttack::Impulse
    float Impulse(int index) const { return index ? impulseMin : impulseMax; }
    // Switch tests the combat update uses.
    // @func 0x00760B00 CombatAttack::Flag4A1B522D
    bool Flag4A1B522D() const { return (flags & kFlag_4A1B522D) != 0; }
    // @func 0x00760B48 CombatAttack::Flag621926AD
    bool Flag621926AD() const { return (flags & kFlag_621926AD) != 0; }
    // @func 0x00760B60 CombatAttack::Flag74E91E4E
    bool Flag74E91E4E() const { return (flags & kFlag_74E91E4E) != 0; }
    // Hit volume size / offset at the start (0) or the end (1) of the attack.
    ape::Vec3 ColSize(int index) const;
    ape::Vec3 ColOffset(int index) const;
    // Rotation of the hit volume (quaternion from ColAngles) (0x0076097C).
    ape::Vec4 ColRotation() const;

    // Shape description of a hit volume (16 bytes): the shape and its
    // extents (sphere and box: the three size components; capsule: the
    // first two) (0x007608C4).
    struct VolumeShape {
        int32_t shape = 0;
        float extent[3] = {};
    };
    static VolumeShape MakeVolumeShape(int32_t shape, const ape::Vec3& size);
    // Grows the hit volume bounds (in the owner's space) by where `combat`'s
    // hit volumes of `shape` are now: a sphere by its radius, a capsule by
    // both end spheres, a box by its eight corners. Does nothing once the
    // bounds were measured over EntityComp.Combat.RangeBBoxCache attacks
    // (boundsState, raised by the combat update) (0x002727E0).
    void MeasureBounds(const CombatComponent& combat, const VolumeShape& shape);

    char name[0x20] = {};                // +0x04
    uint32_t nameHash = 0;               // +0x24
    uint32_t animCS = 0;                 // +0x28
    uint32_t animCL = 0;                 // +0x2C
    uint32_t animW = 0;                  // +0x30
    uint32_t animA = 0;                  // +0x34
    uint32_t animF = 0;                  // +0x38
    uint32_t layer = 0;                  // +0x3C
    uint32_t field_40 = 0;               // +0x40
    uint32_t flags = 0;                  // +0x44 Flags
    uint32_t type = 0;                   // +0x44 bits 26-29
    Shape shape = kShape_Sphere;         // +0x44 bits 24-25
    uint32_t autoNext = 0;               // +0x44 bits 3-4
    MoveLimit moveLimit = kMove_Sprint;  // +0x44 bits 1-2
    HitDirection hitDirection = kHit_Front;   // +0x48 bits 30-31
    uint32_t damageTypes = 0;            // +0x4C
    float timeAuto = 0.0f;               // +0x50
    float timeAMax = 0.0f;               // +0x58
    float timeAMin = 0.0f;               // +0x5C
    float timeWindup[2] = {};            // +0x60 (the same value twice)
    float timeActive[2] = {};            // +0x68 (the same value twice)
    float timeBMax = 0.0f;               // +0x70
    float timeBMin = 0.0f;               // +0x74
    float timeCombo = 0.0f;              // +0x78
    uint32_t nextAttacks[3] = {};        // +0x80
    uint32_t attackCharge = 0;           // +0x98
    uint32_t attackLand = 0;             // +0x9C
    uint32_t attackSneak = 0;            // +0xA0
    uint32_t colBoneName = 0;            // +0xA8
    ape::Vec4 colRotation = {0.0f, 0.0f, 0.0f, 1.0f};    // +0xB0 from ColAngles
    ape::Vec3 colOffset = {0.0f, 0.0f, 0.0f, 0.0f};      // +0xC0
    ape::Vec3 colOffsetEnd = {0.0f, 0.0f, 0.0f, 0.0f};   // +0xD0
    ape::Vec3 colSizeStart = {0.0f, 0.0f, 0.0f, 0.0f};   // +0xE0
    ape::Vec3 colSizeEnd = {0.0f, 0.0f, 0.0f, 0.0f};     // +0xF0
    float damageMax = 0.0f;              // +0x100
    float damageMin = 0.0f;              // +0x104
    float impulseMax = 0.0f;             // +0x108
    float impulseMin = 0.0f;             // +0x10C
    uint32_t reactType = 0;              // +0x110
    ape::ApeAnimScript* script = nullptr;     // +0x114
    audio::SoundName* sound = nullptr;        // +0x118 (holds a reference)
    // +0x120 / +0x130 bounds of the hit volume, empty until measured.
    ape::Vec3 boundsMin = {1e7f, 1e7f, 1e7f, 0.0f};
    ape::Vec3 boundsMax = {-1e7f, -1e7f, -1e7f, 0.0f};
    ape::ApeAnimScript* hitScript = nullptr;  // +0x140
    float powerCost = 0.0f;              // +0x144
    Upgrade upgrades[kMaxUpgrades] = {}; // +0x148
    // +0x44 bits 22-23: attacks the bounds were measured over (up to 3).
    // Raised by the combat update each time an active phase ends.
    uint8_t boundsState = 0;
};

// A shooting attack of the <Shooting> element (0x50 bytes, vtable
// 0x00B1D020, map 0x0105ABB8).
class ShootingAttack {
public:
    // Stances an attack can be used in (attribute "Type"; index into the
    // table 0x00AD5534 of nine hashes). NOTE: only three names are known.
    enum Stance : uint32_t {
        kStance_Ground = 0,   // "ground"
        kStance_Air = 3,      // "AIR"
        kStance_Climb = 6,    // "CLIMB"
    };

    explicit ShootingAttack(const char* attackName);
    // Leaves the registry.
    virtual ~ShootingAttack();

    char name[0x20] = {};          // +0x04
    uint32_t nameHash = 0;         // +0x24
    uint32_t animW = 0;            // +0x28 "AnimW"
    uint32_t animA = 0;            // +0x2C "AnimA"
    uint32_t animF = 0;            // +0x30 "AnimF"
    uint32_t layer = 0;            // +0x34 "Layer"
    bool additive = false;         // +0x38 "Additive"
    uint32_t stance = 0;           // +0x3C Stance
    float timeWindup = -1.0f;      // +0x40 "TimeWindup"
    float timeActive = -1.0f;      // +0x44 "TimeActive"
    float field_48 = 3.4028235e38f;   // +0x48 attribute 0xED297827
    uint32_t attackNext = 0;       // +0x4C "AttackNext"
};

ape::ApeTSortedMap<ShootingAttack*>& ShootingAttacks();
// Deletes every shooting attack (level unload, 0x002C9DA4).
void ClearShootingAttacks();
// One <Attack> element of a <Shooting> block: a new attack unless the name is
// missing or already taken (null then).
ShootingAttack* ParseShootingAttack(ape::xml::XmlElement* root, ape::xml::XmlElement* element);

// Deletes every melee attack and every reaction (each leaves its registry in
// its destructor) (0x00274DD4, entity module level start).
void ClearCombatDefs();

// Registries of the named records.
ape::ApeTSortedMap<CombatReaction*>& CombatReactions();
ape::ApeTSortedMap<CombatAttack*>& CombatAttacks();
// The registered melee attack `nameHash`, null when there is none; with
// `warn` a missing (non-zero) name prints "Combat Attack def '%s' not found.".
CombatAttack* FindCombatAttack(uint32_t nameHash, bool warn);

// One <Reaction> element: a new reaction unless the name is missing or
// already taken (null then).
CombatReaction* ParseCombatReaction(ape::xml::XmlElement* root, ape::xml::XmlElement* element);
// One <Attack> element: a new attack unless the name is missing or already
// taken (null then).
CombatAttack* ParseCombatAttack(ape::xml::XmlElement* root, ape::xml::XmlElement* element, uint8_t scope);

} // namespace components
} // namespace sly

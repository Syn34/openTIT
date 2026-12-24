// openTIT - Scripted actors: the entity base of most interactive world
// objects (console vtable 0x00B12898, destructor 0x007476B0 in the entity
// helper range) and the actor classes of 0x001A0000-0x00200000 whose
// teardown is ported. Class names are descriptive (the original names are
// not known); the console vtable is given for each.
#pragma once

#include "ape/core/ApeString.h"
#include "ape/memory/ApeTArray.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/Tween.h"

namespace ape::world { class ApeObj; class ApeSplineInstance; struct ApeSkeletonBone; }
namespace ape::setting { class Setting; }
namespace sly::camera { class CameraMode; }
namespace sly::objects { struct ActorInstanceDesc; struct InteractivePropBInstanceDesc; struct ObjectActorInstanceDesc; struct SafeInstanceDesc; struct InteractivePropAInstanceDesc; struct SoundActorInstanceDesc; struct SoundActorB16678InstanceDesc; struct SoundActorB168E0InstanceDesc;
                         struct SoundActorB16B48InstanceDesc; struct SoundActorB17728InstanceDesc;
                         struct SoundActorB17270InstanceDesc; struct SoundActorB16DB0InstanceDesc;
                         struct TweenActorInstanceDesc;
                         struct TriggerVolume; }
namespace sly::hud { class HudObject; }
namespace sly { struct GamePlayer; }
namespace sly::components { class AnimComponent; }
namespace agl { class AglMaterial; }
namespace ape { class ApeAnimScriptInstance; class ApeAnimScriptFloatVar; }

namespace sly {
namespace entity {
class PhysicalEntity;
class GameCamera;

// The fields an actor definition part shares with its description (the
// 0xA0-byte records of ActorDef::Part / ActorPartDesc around the word at
// +0x20). NOTE: names follow use where known; the attribute names of the
// rest are not in the executable.
struct ActorPartFields {
    ape::Vec3 offset{};             // +0x00 attribute 0x63662D61
    ape::Vec3 field_10{};           // +0x10 attribute 0x1B89D5F3
    uint32_t field_24 = 0;          // +0x24 hash 0x75849CFE
    ape::Vec3 field_30{};           // +0x30 hinge pivot in the part body's frame (partFlags bit 28)
    // Hinge settings (partFlags bit 28): [0] motor frequency, [1] damping
    // ratio, [2] swing angle (deg; limit = 1.25x when [4] < 0), [3] push
    // angle (deg; else [2]), [4] limit angle (deg), [5] push impulse scale,
    // [6] push angular speed cap. Negative = unset.
    // +0x40 with partFlags bit 28: attributes "NaturalFrequency", 0xE3E14C49,
    // 0x471281EF, 0x9538DE99, 0x9533AB5A, "ImpulseScale", "RotSpeedMax".
    float field_40[7] = {1.0f, 0.0f, -1.0f, -1.0f, -1.0f, 1.0f, -1.0f};
    // +0x60 attributes 0x29F45D46, 0xA1FDE21D, 0xE2154ADB, 0x8933D0E0,
    // 0x0023FEF4 (default: a global set at start-up), 0xB89310FD.
    float field_60[6] = {-1.0f, -1.0f, -1.0f, -1.0f, 0.0f, 1.0f};
    uint32_t field_78 = 0;          // +0x78 hash 0x725B9AF2
    uint32_t partFlags = 0;         // +0x7C bits 28-31 (ActorDef::PartFlags)
    ape::Vec3 aimOffset{};          // +0x80 attribute 0xCC0D6864
    uint32_t navMode = 0;           // +0x90 hash "ObstacleType" (0 = the definition's mode)
};

// One part of an actor definition as the loader describes it (0xA0 bytes):
// the part's fields with the name of the Havok body template where the
// part keeps its body.
struct ActorPartDesc : ActorPartFields {
    const char* bodyName = nullptr; // +0x20 "colObjName": rigid body of the level's physics data
    // A part is described by a body name or an offset.
    bool IsDescribed() const;
};

// Description of actor definitions (ScriptedEntityDefDesc + 0x64 bytes).
struct ActorDefDesc : ScriptedEntityDefDesc {
    ActorDefDesc() = default;
    // The defaults every actor description starts from: scripted and actor
    // class bits, the loader's name, 100 health, static nav mode, unit damage
    // scales (a collision threshold of 0.3, no collision maximum), every
    // interaction kind needed and definition flag 26 (the console
    // initialiser 0x00745D88, called with constant arguments by its users).
    explicit ActorDefDesc(const EntityDefDesc& loader);
    // Scripted attributes, then the actor's: damage scales, flags,
    // targeting flags and the parts (0x000C85A8).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    ape::ApeTArray<ActorPartDesc>* parts = nullptr;   // 0x7C
    uint8_t interactionNeeds[6] = {};       // 0x80
    float field_88 = -1.0f;                 // 0x88 attribute 0x43B894DB
    uint32_t navMode = 0;                   // 0x8C
    ape::Vec3 navObstacleSize{};            // 0x90
    float damage[15] = {};                  // 0xA0 ActorDef::impactScale .. interactionPriority
    uint32_t defFlags = 0;                  // 0xDC bits 22-31
};

// Actor definition base (vtable 0x00B12838). Owns a table of 0xA0-byte part
// records, each holding a Havok rigid body at +0x20.
class ActorDef : public ScriptedEntityDef {
public:
    struct Part : ActorPartFields {
        void* havokObject = nullptr;    // +0x20 Havok rigid body
    };
    // Copies the description and builds a Havok body for every part
    // (0x000C79C0, thunk 0x000E27FC).
    explicit ActorDef(const ActorDefDesc& desc);
    // Slot 7: a PlainActor for the placement (0x000E4314).
    Entity* Spawn(EntityPlacement* placement) override;
    enum PartFlags : uint32_t {
        // The part's body is held at its bone by a constraint (0x000E2AB0).
        kPartFlag_BoneConstraint = 0x10000000,
        // The body is keyframed to follow its part while the actor is active.
        kPartFlag_Keyframed      = 0x80000000,
    };
    // Parts and definitions with this nav mode block navigation.
    static constexpr uint32_t kNavMode_Obstacle = ape::NameHash("Dynamic");
    static constexpr uint32_t kNavMode_None = ape::NameHash("None");
    // Definition flags (+0x12C).
    enum Flags : uint32_t {
        kDefFlag_FollowObject   = 1u << 22,  // NOTE: actors always follow their object
        kDefFlag_CarryOnly      = 1u << 23,  // kind 2 only while a carry slot is free
        kDefFlag_FullNavMask    = 1u << 24,  // obstacles block every agent (mask 0xFFFF)
        kDefFlag_NoRespawnPoint = 1u << 25,  // characters standing on the actor record no respawn point
        kDefFlag_Field26        = 1u << 26,  // new actors refuse interactions (ActorEntity::kActorFlag_NoInteraction)
        kDefFlag_KeepListeners  = 1u << 27,  // NOTE: deleted bodies keep the actor as contact listener
        kDefFlag_HitByCharacters = 1u << 28, // contacts with characters count as hits
    };
    ~ActorDef() override;

protected:
    // For subclasses that set every field themselves.
    ActorDef() = default;

public:
    // Slot 6: the nav mode is one of the four modes that make the actor's
    // parts static obstacles (0x9260C26E "Static", 0x41EB0AA3, 0x29846DDA and
    // 0x4438A28F "Obstacle"). NOTE: two of the names are unknown.
    uint32_t DefSlot6() const override;
    ape::ApeTArray<Part>* parts = nullptr;   // 0xC0 allocated on demand
    // Answers to InteractionNeeds by interaction kind. NOTE: the number of
    // kinds is not known (at most 12: the nav mode follows at 0xD0).
    uint8_t interactionNeeds[6] = {};        // 0xC4
    float field_CC = -1.0f;                  // 0xCC ActorDefDesc::field_88
    uint32_t navMode = 0;                    // 0xD0
    // Size of the nav obstacle box (zero: shaped like each part's body).
    ape::Vec3 navObstacleSize{};             // 0xE0
    // Damage taken per hit category (0 = immune).
    float impactScale = 0.0f;                // 0xF0 category 1
    float field_F4 = 0.0f;                   // 0xF4
    float blastScale = 0.0f;                 // 0xF8 category 2
    float field_FC = 0.0f;                   // 0xFC
    float collisionScale = 0.0f;             // 0x100 category 0, per unit of speed
    float collisionThreshold = 0.0f;         // 0x104 speed below which nothing happens
    float collisionMax = 0.0f;               // 0x108 (negative: the scripted default field_8C)
    float meleeScale = 0.0f;                 // 0x10C category 3
    float field_110 = 0.0f;                  // 0x110
    float projectileScale = 0.0f;            // 0x114 category 4
    float attackerScale[4] = {};             // 0x118 by the attacker's flag bits 22-23
    float interactionPriority = 0.0f;        // 0x128 scales the priority of kinds 0 and 2
    uint32_t defFlags = 0;                   // 0x12C Flags
};

// Definition of SoundActor and base of its subclasses' definitions
// (vtable 0x00B15970; constructor 0x001AD7F0).
class SoundActorDef : public ActorDef {
public:
    explicit SoundActorDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~SoundActorDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7: a SoundActor (0x001ADF30)
    // Per slot: a sound to play when it starts (non-zero name) and the
    // slot's default duration (negative: none).
    struct SlotSound {
        uint32_t name = 0;
        float duration = -1.0f;
    };
    SlotSound slotSounds[7];        // 0x130
    ape::Vec3 soundOffset{};        // 0x170 where the sounds play, local to the actor
    uint32_t soundBank = 0;         // 0x180 hash 0x3A15BFAB: bank of the slot sounds
    uint32_t startSlot = 0;         // 0x184 hash "StartState": name of the slot to start in
    float durationScale = 1.0f;     // 0x188 applied with SoundActor::kSeq_Scaled
    uint8_t soundFlags = 0;         // 0x18C bit 7: attribute 0xBD75D672

protected:
    // For subclasses that set every field themselves.
    SoundActorDef() = default;
};

// Definition of InteractivePropC, the player turret prop (vtable 0x00B17DB0,
// 0x280 bytes). NOTE: the C++ name is historical. The attribute hash of each
// field is given; the meanings are mostly unknown.
class InteractivePropADef : public ActorDef {
public:
    // The actor fields, then its own (0x001DC5F8).
    explicit InteractivePropADef(const struct InteractivePropADefDesc& desc);
    ~InteractivePropADef() override;
    uint32_t frameObjectName = 0;       // 0x130 hash 0x0A2E921E: object giving the turret's base frame
    ape::Vec3 field_140{};              // 0x140 attribute 0x81785FF8
    uint32_t field_150 = 0;             // 0x150 hash 0x7242FC8F (an object)
    ape::Vec3 aimOffset{};              // 0x160 (12 bytes used) aim point, local to the prop's frame (0xCC0D6864)
    uint8_t interactionFlags[6] = {};   // 0x170 per interaction kind (InteractivePropC)
    uint32_t field_178 = 0;             // 0x178 hash 0xFC8AFCD5
    uint32_t field_17C = 0;             // 0x17C hash 0xA7E293B8 (a bone or object)
    ape::Vec3 field_180{};              // 0x180 attribute 0x3818B318
    ape::Vec4 rotation190{0.0f, 0.0f, 0.0f, 1.0f};   // 0x190 from Euler degrees 0x898B7952
    bool field_1A0 = false;             // 0x1A0 attribute 0x2A654FC3 (turret: script mounts enter mode 1 / state 8)
    bool field_1A1 = false;             // 0x1A1 attribute 0xDA165A53
    uint32_t field_1A4 = 0;             // 0x1A4 hash 0x753EE781
    ape::Vec3 field_1B0{};              // 0x1B0 attribute 0x1FAF38A1
    ape::Vec4 rotation1C0{0.0f, 0.0f, 0.0f, 1.0f};   // 0x1C0 from Euler degrees 0x66E10869
    float floats1D0[4] = {};            // 0x1D0 (see InteractivePropADefDesc)
    uint32_t field_1E0 = 0;             // 0x1E0 hash 0x4205E7F3
    float floats1E4[7] = {};            // 0x1E4
    bool field_200 = true;              // 0x200 attribute 0xEC4A7369
    bool field_201 = false;             // 0x201 attribute 0x6661DA37
    float floats204[19] = {};           // 0x204..0x24C (yaw/pitch limits and rates among them)
    uint32_t mode = 0;                  // 0x250 index of hash "DeactivateMethod" in {"None", 0xE01ED3CB}
    uint32_t bufferSize = 0;            // 0x254 "playerName" (with its terminator)
    char* buffer = nullptr;             // 0x258 owned
    uint32_t hudNames[3] = {};          // 0x25C hashes 0x6350BDB4, 0xA2E0E877, 0x6A024DD2 (HUD elements)
    bool bools268[3] = {};              // 0x268 attributes 0x8F16DBE7, 0x3FF0E768, 0xF29E7002
    float floats26C[3] = {-1.0f, -1.0f, -1.0f};   // 0x26C phantom sizes (attributes 0x1F8A5F77, 0x17C27FD0, 0x81A11BFE)
    float field_278[2] = {};            // 0x278 placement default (radians)
    // Slot 7: an InteractivePropC (the turret) aimed at the placement's
    // pitch and yaw (the definition's defaults otherwise) (0x001DD20C).
    Entity* Spawn(EntityPlacement* placement) override;
};

// The definition InteractivePropA actually uses (vtable 0x00B17B88).
// NOTE: only the flag its overrides read is modelled.
class InteractivePropAUseDef : public ActorDef {
public:
    explicit InteractivePropAUseDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    ~InteractivePropAUseDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7: an InteractivePropA
    uint32_t sharedUse = 0;         // 0x130 non-zero: several users at once
};

// Safe definition (vtable 0x00B17FF0, 0x1E0 bytes): a combination safe with
// three dials the player turns in turn, each with its own control.
class SafeDef : public ActorDef {
public:
    explicit SafeDef(const struct SafeDefDesc& desc);
    ~SafeDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7: a Safe (0x001E60E0)
    // Object names (attribute hashes in SafeDefDesc). NOTE: entry k names the
    // object of dial 2 - k.
    uint32_t dialNames[3] = {};         // 0x130 the dials (rotated about +Z)
    uint32_t highlightNames[3] = {};    // 0x13C shown while the dial is turned
    uint32_t solvedNames[3] = {};       // 0x148 shown once the dial is solved
    uint32_t openObjectName = 0;        // 0x154 NOTE: only ever hidden
    float tolerance = 0.0f;             // 0x158 degrees around 0 that solve a dial
    ape::Vec3 cameraOffset{};           // 0x160 safe camera position in the safe's frame (x and z mirrored)
    float cameraFov = 55.0f;            // 0x170 field of view of the safe camera
    float cameraBlend = 0.5f;           // 0x174 seconds the camera blends in
    float timeLimit = 0.0f;             // 0x178 seconds to crack the safe
    float openDelay = 0.0f;             // 0x17C seconds of the opening state before the reward
    float dialSmoothing[3] = {};        // 0x180 share of the remaining turn each dial makes per frame
    uint32_t soundBank = 0;             // 0x18C
    uint32_t tickSounds[3] = {};        // 0x190 every 5 degrees of turn, per dial
    uint32_t solvedSounds[3] = {};      // 0x19C per dial
    uint32_t failSound = 0;             // 0x1A8 the time ran out
    uint32_t openSound = 0;             // 0x1AC
    // Placement defaults.
    uint32_t rewardDefName = 0;         // 0x1B0 definition spawned when the safe opens
    float rewardOffset[3] = {};         // 0x1C0 where, in the safe object's frame
    uint32_t openScript = 0;            // 0x1D0 anim script of the instance
    uint32_t timerHudName = 0;          // 0x1D4 HUD element showing the time left
    uint32_t promptHudName = 0;         // 0x1D8 HUD element with the stick prompt
    float turnSpeed = 4.0f;             // 0x1DC degrees per unit of input
};

// Actor base (0x00B12898 + 0x00B12A44/0x00B12A6C at +0x17C/+0x180).
struct CharacterSwingContact;
class ActorEntity : public ScriptedEntity, public EntityInterface17C, public EntityInterface180 {
public:
    // A character pushes one of the actor's parts (0x000E8E48).
    void OnSwingPush(const CharacterSwingContact& contact);
    // A character touches a part: nothing happens.
    // @func 0x000E969C ActorEntity::OnSwingTouch
    void OnSwingTouch(const CharacterSwingContact& contact) { (void)contact; }
    // Builds the actor and a copy of every definition part's rigid body,
    // placed at its bone, locator or offset (0x000E38F0, thunk 0x000E40B4).
    explicit ActorEntity(const objects::ActorInstanceDesc& desc);
    ActorEntity() = default;
    // Derived classes inline it.
    // @func 0x007476B0 ActorEntity::~ActorEntity
    // @func 0x00747764 ActorEntity::~ActorEntity (deleting)
    // @func 0x00747A88 ActorEntity::~ActorEntity (thunk, +0x17C)
    // @func 0x00747900 ActorEntity::~ActorEntity (deleting thunk, +0x17C)
    // @func 0x007479D0 ActorEntity::~ActorEntity (thunk, +0x180)
    // @func 0x00747830 ActorEntity::~ActorEntity (deleting thunk, +0x180)
    ~ActorEntity() override { delete parts; }
    // Replaces the low half (layer and sub-system bits) of every part
    // body's collision filter word (0x000E9728).
    void SetCollisionFilterLow(uint32_t low);
    // Collision layer of the first part that has a body (false without a
    // physics world or a body) (0x000E96A0).
    bool FirstBodyCollisionLayer(uint32_t& layer) const;
    // Slot 5: simulated part bodies pose the bones and locators they stand
    // for; then the physics state timers.
    bool PostUpdate(float dt) override;
    // Slot 4: while active, keyframed part bodies are driven to their parts.
    bool Update(float dt) override;
    // Slot 13: root motion moves only the world object (the actor's
    // transform follows it through the object).
    void ApplyRootMotion(float dt) override;
    bool Release(bool kill) override;                                  // slot 10
    void SetActive(bool active) override;
    ape::Vec3 GetCenter() override;                                    // slot 20
    // Slot 23: hides (on) or shows the actor's bodies, all of them or only
    // part `part`; nav obstacles are rebuilt around it.
    void SetFlag80(bool on, int part = -1) override;
    // Slot 55: hidden bodies become fixed, shown ones get their motion back.
    void ApplyVisibility(bool visible) override;
    void SetTransform(const ape::Matrix34& m) override;                // slot 21
    // Slot 37: a part body stands for its locator object, or for the
    // actor's object at the part's bone.
    ape::world::ApeObj* ObjectForCollidable(const void* collidable, int32_t* bone) override;
    uint32_t GetRenderId() override;                                   // slot 25
    void SetRenderId(uint32_t id) override;                            // slot 26
    float GetGravityFactor() override;                                 // slot 27
    void Detached(float gravityFactor) override;                       // slot 28
    void HandleMessage(const EntityMessage& msg) override;             // slot 43
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    // Slots 94-96: nav obstacles of the parts with bodies (definition nav
    // mode kNavMode_Obstacle): rebuilt, removed, added.
    virtual void RefreshNavObstacles();
    virtual void RemoveNavObstacles();
    virtual void AddNavObstacles();
    // Physics states (+0x188 bits 1-31). NOTE: names from what SetPhysState
    // does with them; 2 is only compared against.
    enum ActorPhysState : int {
        kActorPhys_Enter   = 1,   // bodies into the world, interactive
        kActorPhys_InWorld = 2,
        kActorPhys_Remove  = 3,   // stored as kActorPhys_Removed
        kActorPhys_Dead    = 4,   // set when the actor is released
        kActorPhys_Removed = 5,
        kActorPhys_Gone    = 6,   // PostUpdate stops here
        kActorPhys_Active  = 7,   // like kActorPhys_Enter; 7 and up are interactive
    };
    int PhysState() const { return static_cast<int>(physWord >> 1); }
    // Slot 104.
    virtual void SetPhysState(int state, uint32_t arg = 0);
    enum ActorFlags : uint32_t {
        kActorFlag_NoInteraction = 0x40000000,
        kActorFlag_Dead          = 0x80000000,
    };

    // One physical part of the actor (0x30-byte records at +0x184).
    struct Part {
        ape::Vec3 offset{};                  // +0x00 in the part's frame
        ape::world::ApeObj* locator = nullptr; // +0x10 object the part follows, or null
        int32_t bone = -1;                   // +0x14 bone of the actor's object, -1 for none
        uint32_t field_18 = 0;
        void* body = nullptr;                // +0x1C Havok rigid body, or null
        void* navObstacle = nullptr;         // +0x20 nav obstacle handle
        uint32_t motionType = 0;             // +0x24 Havok motion type while visible
        uint8_t field_28[0x8] = {};
    };
    // World transform of part `index` placed from `frame` (the actor's
    // transform unless the part follows a bone or locator), or `frame`
    // itself when the actor has no parts.
    void PartTransform(ape::Matrix34& out, int index, const ape::Matrix34& frame) const;

    // Slot 71: an interactive actor is aimed at at its position; any other
    // at its first definition part's offset from its first part (or from
    // its object).
    ape::Vec3 GetAimPoint() override;
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    bool Damage(float amount, Entity* source, uint32_t type) override;
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    // Slot 82: some hit category and some attacker can hurt the actor.
    bool CanBeDamaged() const override;
    // Slot 89: damage scale of projectiles.
    float ProjectileDamageScale() const override;
    // Slots 98-103: the Havok listener callbacks the actor overrides (each
    // also has a this-adjusting thunk in the interface's vtable) and two
    // empty slots of its own. NOTE: the meanings of 99/103 are unknown.
    // Primary slot 98 / +0x17C slot 5.
    // @func 0x00747C18 ActorEntity::Interface17CSlot5
    // @func 0x00747C1C ActorEntity::Interface17CSlot5 (thunk, +0x17C)
    void Interface17CSlot5(const void* event) override { (void)event; }
    // @func 0x00747C20 ActorEntity::ActorSlot99
    virtual void ActorSlot99() {}
    // Primary slot 100 / +0x17C slot 7.
    // @func 0x00747C24 ActorEntity::Interface17CSlot7
    // @func 0x00747C28 ActorEntity::Interface17CSlot7 (thunk, +0x17C)
    void Interface17CSlot7() override {}
    // Primary slot 101 / +0x17C slot 6.
    // @func 0x00747C2C ActorEntity::Interface17CSlot6
    // @func 0x00747C30 ActorEntity::Interface17CSlot6 (thunk, +0x17C)
    void Interface17CSlot6(const void*) override {}
    // Primary slot 102 / +0x180 slot 6: stops listening to the contacts of a
    // body being deleted, unless the definition keeps its listeners (flag 27).
    void Interface180Slot6(void* body) override;
    // Slot 103: a part body touches `otherBody` (before the hit goes to
    // slot 83); nothing by default.
    // @func 0x00747CD0 ActorEntity::OnPartContact
    virtual void OnPartContact(void* otherBody) { (void)otherBody; }
    // Primary slot 97 / +0x17C slot 0: contact of a part body. Contacts on
    // layer 5 are ignored; an entity that is hit gets a physics impact hit
    // (its share of the speed by mass), and so does the actor; a fatal hit
    // disables the contact. Without parts the contact is disabled.
    void OnStep(const void* contactEvent) override;
    // Slot 36: the body of a single-part actor, null otherwise. NOTE: see
    // NOTES on slot 36.
    void* GetRigidBody() override;
    // Slots 41/42: the definition's nav mode is not "None" / is the
    // obstacle mode.
    int Slot41() override;
    int Slot42() override;

    // Filter consulted before projectile damage (+0x1A0); false ignores the hit.
    using HitFilter = bool (*)(ActorEntity* actor, EntityHitRecord& hit);

    ape::ApeTArray<Part>* parts = nullptr;        // 0x184 allocated on demand
    // 0x188 bits 1-31 physics state; bit 0: the actor follows its world
    // object (the transform is taken from it while active).
    uint32_t physWord = 0;
    int32_t field_18C = 0;                        // 0x18C negative: keyframed bodies are left alone
    Entity* field_190 = nullptr;                  // 0x190 NOTE: refused as an interaction partner
    // Seconds the actor may stay in the world once it entered (negative:
    // forever) and the time spent there (reset on entering).
    float lifetime = -1.0f;                       // 0x194
    float stateTime = 0.0f;                       // 0x198
    uint32_t collisionGroup = 0;                  // 0x19C
    HitFilter projectileFilter = nullptr;         // 0x1A0
    uint32_t actorFlags = 0;                      // 0x1A4 bit 30: no interactions, bit 31: health ran out

private:
    const ActorDef* Def() const { return static_cast<const ActorDef*>(def); }
    // World transform of `part` from `frame`.
    void PlacePart(ape::Matrix34& out, const Part& part, const ape::Matrix34& frame) const;
    // Obstacle of one part; whether a part blocks navigation at all.
    void AddPartNavObstacle(size_t index);
    bool PartBlocksNavigation(size_t index) const;
    void ConstrainPartToBone(int index, const ape::Vec3& axis);
    // Applies `amount` through slot 88 and marks the hit fatal if it killed.
    void ApplyHitDamage(EntityHitRecord& hit, float amount, uint32_t type);
};

// Interactive prop that refuses player interaction while its definition says
// so (vtable 0x00B17BB8, 0x1B0 bytes; slot 76 0x001DC3A8).
class InteractivePropA : public ActorEntity {
public:
    using ActorEntity::ActorEntity;
    ~InteractivePropA() override;
    bool Update(float dt) override;
    // A player may not use the prop while one user holds it and the player
    // is busy (player block +0x10DC positive, unless the driver is idle).
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    // Stops a playing scripted animation of the user.
    bool InteractionBegin(Entity* user) override;              // slot 62
};

// Definition of SearchlightActor (vtable 0x00B18230; stand-in).
class SearchlightDef : public ActorDef {
public:
    explicit SearchlightDef(const ActorDefDesc& desc) : ActorDef(desc) {}
    // @func 0x00757308 SearchlightDef::~SearchlightDef
    // @func 0x00757338 SearchlightDef::~SearchlightDef (deleting)
    ~SearchlightDef() override = default;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7: a SearchlightActor
    uint8_t interactionNeeds[6] = {};   // 0x12E per interaction kind
    ape::Vec3 cameraOffset{};           // 0x140 camera position relative to the light
    // 0x150 rotation (quaternion) from the Euler angles of attribute
    // "CameraRot". NOTE: read by the spotlight camera constructor.
    ape::Vec4 field_150{0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t field_160[4] = {};         // 0x160 hashes 0xC8168A44, 0x942EEC95, 0x7D68F822, 0x4C4DB3D0
    float field_170 = 1.0f;             // 0x170 attribute 0x35F1E76E
};

// Player-steered searchlight (vtable 0x00B18260, 0x1D0 bytes); the spotlight
// camera mode rides on it.
class SearchlightActor : public ActorEntity {
public:
    // Looks up the four objects the definition names; the light object
    // starts hidden (0x001E9C90).
    explicit SearchlightActor(const objects::ActorInstanceDesc& desc);
    ~SearchlightActor() override;
    // Slot 71: the actor's own copy of the actor aim point.
    ape::Vec3 GetAimPoint() override;
    bool Release(bool kill) override;
    // Offers interaction kind 4 (bit value 0x10) to everyone.
    uint32_t InteractionOffer(int kind, Entity* other) override;
    // Per-kind byte of the definition (+0x12E).
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    // 0x001EB0BC / 0x001EB0DC
    ape::Vec3 CameraOffset() const;
    ape::Vec4 Field150() const;
    // The user takes the light: the spotlight camera rides on it and the user
    // is hidden while the light model shows.
    bool InteractionBegin(Entity* user) override;     // slot 62
    // Gives the light back: the camera leaves at once, the user shows again,
    // the light object hides and the other objects are opaque (slot 63).
    void InteractionCancel() override;
    // Slot 4: while in use the light model fades in over 0.7 s (the other
    // objects out), and a user who asks to leave from the light's camera
    // ends the use.
    bool Update(float dt) override;

    const SearchlightDef* Def() const { return static_cast<const SearchlightDef*>(def); }

    camera::CameraMode* cameraMode = nullptr;   // 0x1A8 spotlight camera mode
    Entity* user = nullptr;                     // 0x1AC
    ape::world::ApeObj* object_1B0 = nullptr;   // 0x1B0 SearchlightDef::field_160[0]
    ape::world::ApeObj* object_1B4 = nullptr;   // 0x1B4 field_160[1]
    ape::world::ApeObj* lightObject = nullptr;  // 0x1B8 field_160[2]
    ape::world::ApeObj* object_1BC = nullptr;   // 0x1BC field_160[3]
    float useTime = 0.0f;                       // 0x1C0 seconds in use
};

// The actor ActorDef itself spawns (vtable 0x00B12A90 + 0x00B12C3C/0x00B12C64;
// built by ActorDef's Spawn 0x000E4314): adds nothing to the base.
class PlainActor : public ActorEntity {
public:
    using ActorEntity::ActorEntity;
    ~PlainActor() override;
};

// Interactive prop driven by an anim script variable (vtable 0x00B18908,
// 0x240 bytes; slot 76 0x001F6808).
class InteractivePropB : public ActorEntity {
public:
    // Placement values; spawns the attached entity at once when the
    // placement asks for it (0x001F54E8).
    explicit InteractivePropB(const objects::InteractivePropBInstanceDesc& desc);
    ~InteractivePropB() override;
    void SetVisible(bool visible, bool immediate, bool children, bool components) override;
    bool Release(bool kill) override;                 // slot 10
    // Takes over the interacting entity's transform and starts state 1.
    bool InteractionBegin(Entity* user) override;                 // slot 62
    // NOTE: both only look the interaction component up.
    void InteractionCancel() override;                // slot 63
    void InteractionEnd(bool completed) override;     // slot 64
    // Showing spawns the attached entity (state 0); hiding detaches and
    // kills it (state 3).
    void ApplyVisibility(bool visible) override;      // slot 55
    // Slot 76: in state 0 with the attached entity, while the time (+0x1FC)
    // runs or the script's int 0xDD61613C is set.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;
    // Spawns the entity of definition `attachedDef` and attaches it (0x001F50E4).
    void SpawnAttached();
    // State machine messages: only updates do anything (0x001F70B4).
    bool OnMessage(const Message& message) override;
    // Update of the use states (0x001F69B0). State 1: on its first frame
    // the user turns to face the prop and plays 0xBDBF4061; once the clip
    // passes field_1F8 the attached entity is let go of when the script
    // allows it (state 3), else a timed prop knocks the user away (state 2);
    // a finished clip ends the use (state 0). State 2 waits field_200
    // seconds. False when the state changed.
    bool UpdateUseState();

    ape::Matrix34 userTransform{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                                {0.0f, 0.0f, 0.0f, 1.0f}};   // 0x1B0 (identity)
    Entity* attached = nullptr;               // 0x1F0
    uint32_t field_1F4 = 0;                   // 0x1F4
    float field_1F8 = 0.0f;                   // 0x1F8 placement value
    float useTime = 0.0f;                     // 0x1FC NOTE: name guessed
    float field_200 = 0.0f;                   // 0x200 placement value
    uint32_t field_204 = 0;                   // 0x204 placement value (hash)
    ape::Vec3 field_210{};                    // 0x210 placement offset
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // 0x220 placement rotation
    uint32_t attachedDef = 0;                 // 0x230 definition name of the attached entity
};

// The player turret ("Entity.PlayerTurret.*" tuning): an interactive prop
// with two phantoms (vtable 0x00B17DF8; destructor
// 0x00756758). NOTE: its definition is the class at
// 0x00B17DB0, which ActorEntities.h calls InteractivePropADef.
class InteractivePropC : public ActorEntity {
public:
    // Finds the gun, seat and frame objects of the definition, takes the
    // base frame and aim angles, hooks the shot callback into the weapon,
    // builds the two range phantoms (definition floats204[12..14] and
    // floats26C) and finds the HUD elements (0x001DCBA0).
    explicit InteractivePropC(const objects::InteractivePropAInstanceDesc& desc);
    // @func 0x00756758 InteractivePropC::~InteractivePropC
    // @func 0x00756810 InteractivePropC::~InteractivePropC (deleting)
    // @func 0x00756B44 InteractivePropC::~InteractivePropC (thunk, +0x17C)
    // @func 0x007569B4 InteractivePropC::~InteractivePropC (deleting thunk, +0x17C)
    // @func 0x00756A88 InteractivePropC::~InteractivePropC (thunk, +0x180)
    // @func 0x007568E0 InteractivePropC::~InteractivePropC (deleting thunk, +0x180)
    ~InteractivePropC() override = default;
    bool Release(bool kill) override;                 // slot 10
    // Slot 62: a character takes the turret: carrying the key object (it
    // is dropped and the turret opens, state 2) or with the turret open
    // (state 3 from the idle states); the user's health is kept (+0x2DC)
    // and set to the turret's, the HUD prompts show, the aim frame is set
    // and the overheat state starts from the definition (0x001E3A90).
    bool InteractionBegin(Entity* user) override;
    // Slot 63: the user leaves: the turret goes back to state 1 (unless
    // in state 12), the camera goes, the prompts replay; the user becomes
    // visible again (unless the definition's +0x1A1) and is detached (with
    // +0x1A0) or loses flag 0x80, the HUD screen of its character comes
    // back, the turret's collision filter is restored and the user gets
    // its own health back, clamped to its maximum (0x001E3D40).
    void InteractionCancel() override;
    void InteractionEnd(bool completed) override;     // slot 64: cancels
    // Offers interaction kind 0 to everyone.
    uint32_t InteractionOffer(int kind, Entity* other) override;
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    // Player interaction is refused while a single user holds the prop and
    // the asking character does not carry its key object.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;
    // Slot 71: the definition's aim offset in the frame of `frameObject`
    // (or of the prop).
    ape::Vec3 GetAimPoint() override;
    // Slot 87: projectiles hurt the player using the turret (unless its
    // holder component guards it): a hit that leaves the player alive takes
    // the actor reaction and plays the hit clip on the player; otherwise the
    // turret enters state 10 (0x001E43A0).
    void OnHitCategory4(EntityHitRecord& hit) override;

    // Takes the turret camera off the game camera (over
    // Entity.PlayerTurret.Camera.EaseOutTime) and deletes it (0x001DEC60).
    void ReleaseCamera();

    // 0x1A8 object the crosshair is projected from (the prop's object
    // without one). Set by the constructor from the definition's frameObjectName.
    ape::world::ApeObj* gunObject = nullptr;
    ape::world::ApeObj* frameObject = nullptr; // 0x1AC
    Entity* keyObject = nullptr;              // 0x1B0
    uint8_t propFlags = 0;                    // 0x1B4 bit 7: anyone may interact
    // The definition's vector 0x81785FF8 of `prop` (zero without a
    // definition) (0x001E1EE4).
    static ape::Vec3 DefField140(const Entity* prop);
    // First live, damageable entity (type bit 1; with `skipBit13` not of
    // type bit 13) whose collision lies in the box spanned by the points
    // `near` and `far` along the aim frame's z axis, other than the turret
    // and anything sharing its render id; null if none (0x001E1090).
    // NOTE: the console takes the physics world as an argument and gives
    // up without one; the PC query uses the active world.
    Entity* FindTargetAlong(const ape::Matrix34& aim, float near, float far, bool skipBit13);
    // The aim frame: the base frame turned by the yaw about the world's y
    // axis (translation included), then pitched about its own x axis, with
    // normalised axes (0x001DC988).
    void UpdateAimFrame();
    ape::Matrix34 baseFrame{};                // 0x1C0 the frame object's (or the prop's) transform at spawn
    ape::Matrix34 aimFrame{};                 // 0x200
    float pitch = 0.0f;                       // 0x240 radians
    float yaw = 0.0f;                         // 0x244 radians
    float pitchSpeed = 0.0f;                  // 0x250 aim turn rates of AimStep (radians/s)
    float yawSpeed = 0.0f;                    // 0x254
    camera::CameraMode* cameraMode = nullptr; // 0x26C the turret camera
    void* phantomA = nullptr;                 // 0x270
    void* phantomB = nullptr;                 // 0x274
    int32_t seatBone = -1;                    // 0x264 bone the user sits at (-1: seatObject)
    ape::world::ApeObj* seatObject = nullptr; // 0x268 object the user sits at
    int32_t turretMode = -1;                  // 0x2C0 NOTE: modes 4 and 5 ignore projectiles
    uint32_t savedCollisionFilter = 0;        // 0x2C8 low filter word restored when the user leaves
    hud::HudObject* hudPrompt = nullptr;      // 0x2CC
    hud::HudObject* hudTextA = nullptr;       // 0x2D0
    hud::HudObject* hudTextB = nullptr;       // 0x2D4
    float savedUserHealth = 0.0f;             // 0x2DC the user's health before taking the turret
    // Shot callback of the turret's weapon (0x001E4E14): the weapon aims at
    // the current target, each shot heats the barrel, and the overheat
    // state steps on (1 -> 2, else 1) once the heat is under the
    // definition's limit. NOTE: names from the definition's two values.
    static void OnWeaponShot(Entity* owner);
    float heat = 0.0f;                        // 0x260
    Entity* target = nullptr;                 // 0x2D8
    float shotTimer = 0.0f;                   // 0x2E0 cleared by each shot
    int32_t overheatState = 0;                // 0x2E4
    // 0x2E8 bit 7: a user is to be put off the turret (set by OnMessage
    // when the hit clip of state 11 ends).
    uint8_t turretFlags = 0;
    enum TurretFlags : uint8_t {
        kTurret_Comp0DWasOn = 0x20,   // bit 5: the user's component 0x0D was on before mode 4
        // bit 6: the camera stays after a hit. NOTE: no writer is known.
        kTurret_KeepCamera  = 0x40,
        kTurret_EjectUser   = 0x80,
    };

    // Enters turret mode `mode` (-1..5, turretMode) and plays its clips on
    // the user and on the turret; modes 1-4 pick them by the overheat state
    // (0-2). Mode 4 also switches the user's component 0x0D off, keeping
    // whether it was on (0x001DEE48).
    void SetTurretMode(int mode);
    // Aim input of player 0's pad: out[0] pitch (d-pad down/up, both
    // sticks' y), out[1] yaw (d-pad right/left, both sticks' x). The sticks
    // get the definition's dead zone, the d-pad replaces the left stick,
    // each term has its own definition scale; the sums are clamped to
    // [-1, 1], squared keeping their sign and follow the camera inversion
    // options (0x001DFFB8).
    void ReadAimInput(float out[2]) const;
    // Script mount command (PlayerMountCommand, "attach"): when `player`
    // is the interaction's user, the prompts play their intro and, with the
    // definition's +0x1A0, mode 1 and state 8 follow; without it the
    // interaction is withdrawn (0x001E0F4C).
    void ScriptMount(Entity* player);
    // Script mount command ("detach" form): `user` takes the turret at
    // once. Health is swapped as in InteractionBegin, the interaction is
    // started without asking, the turret camera is pushed (default blend),
    // the user is hidden (unless the definition's +0x1A1) and seated
    // (+0x1A0) or flagged, the player HUD shows the heat meter and the
    // turret goes straight to state 6 (0x001E4688).
    void ScriptSeat(Entity* user);

    // The three HUD prompts (the button prompt and the two timed texts):
    // with `withTexts` shown with their texts (as on InteractionBegin),
    // else just shown again (HudObject::Show) (0x001DED18).
    void ShowPrompts(bool withTexts);
    // With kTurret_EjectUser set: the interaction is withdrawn, a character
    // user goes back to its states 2 / 1 and the turret enters state 12;
    // the flag is cleared (0x001E1F20).
    void EjectUser();
    // World point 200 units ahead of the active fire point of the skin's
    // weapon, in the frame of gunObject (zero without a skin) (0x001DFC58).
    ape::Vec3 CrosshairPoint() const;
    // Picks the turret's target and where its weapon aims. With phantom B
    // the target is the first one in the definition's range along the
    // camera's (or the turret's) frame. Otherwise a ray runs down the
    // camera's view from level with the gun to 200 units ahead: a damageable
    // entity it hits becomes the target, and the weapon aims at the hit (or
    // at the crosshair point when nothing is hit) (0x001E1628).
    void UpdateTarget();
    // Moves the prompt element's object to the crosshair point projected
    // into the HUD's 3D view (0x001DFEA0).
    void UpdateCrosshair();
    // Puts the aim frame on the gun object (or the turret itself), updates
    // the world object and moves the turret camera (a fixed mode) to the
    // frame, at the definition's camera offset (0x001E4EDC).
    void SyncAimFrame();
    // Where the user sits: the seat bone's frame (or the seat object's, or
    // `fallback`) turned by the definition's seat rotation (+0x190) and moved
    // to its seat offset (+0x180) (0x001E1B70).
    ape::Matrix34 SeatFrame(const ape::Matrix34& fallback) const;
    // Game world callback running SyncAimFrame on `entity` (0x001E514C).
    static void SyncAimFrameCallback(void* owner, Entity* entity);

    // The turret's state machine (layer 0, update messages only):
    //  0 setup (finds the key object), 1 idle (gun at rest, the key object
    //  sits in the seat once opened), 2 the key object slides into the seat,
    //  3 the user takes the turret (camera pushed, user hidden), 4/5 the user
    //  is blended into the seat and attached, 6 operating (aim, targets,
    //  firing and heat), 7 overheated (cooling down), 8/9 leaving (the gun
    //  swings back, the user is let go), 10/11 the user was hit (thrown off),
    //  12 ejected (0x001E2088).
    bool OnMessage(const Message& message) override;
    // Turns the aim frame for `dt` seconds. With no aim input, a camera and
    // a live `target`, the frame turns towards the target (yaw and pitch at
    // the definition's rates, past its dead angles) and the turn rates stop.
    // Otherwise the input accelerates the pitch/yaw rates
    // (Entity.PlayerTurret.RotAccel/RotDamping/RotMax), which are cut at the
    // definition's pitch/yaw limits (degrees, relative to the base frame)
    // and turn the frame (0x001E0468).
    void AimStep(float dt, Entity* target);
    // The seat blend of states 4/5: the user's rotation and position at the
    // start and in the seat. NOTE: the console keeps it in the state data of
    // layer 0.
    struct SeatBlend {
        ape::Vec4 fromRotation{0.0f, 0.0f, 0.0f, 1.0f};
        ape::Vec4 toRotation{0.0f, 0.0f, 0.0f, 1.0f};
        ape::Vec3 fromPosition{};
        ape::Vec3 toPosition{};
    };
    SeatBlend seatBlend;
    ape::Matrix34 userStartFrame{};           // 0x280 the user's transform when it took the turret
    float fireHoldTime = 0.0f;                // 0x2C4 time the fire button has been held
};

// HUD time and texts of the turret prompts (see InteractivePropC).
extern float g_turretPromptTime;
extern const char* g_turretPromptTextA;
extern const char* g_turretPromptTextB;

// Actor with seven per-instance sounds (vtable 0x00B159B8); base of the
// three classes below.
class SoundActor : public ActorEntity {
public:
    // Slot names (0x00AD139C); they double as the anim script's state names.
    // NOTE: the strings are not known.
    static constexpr uint32_t kSlotNames[7] = {ape::NameHash("Startup"), ape::NameHash("OffIdle"), ape::NameHash("RampUp"), ape::NameHash("OnStart"),
                                               ape::NameHash("OnIdle"), ape::NameHash("OnEnd"), ape::NameHash("RampDown")};
    // The seven slot sounds of the definition with the instance's durations
    // (unset ones from the definition), the slot states, the starting slot
    // and the held flag (0x001ADD08).
    explicit SoundActor(const objects::SoundActorInstanceDesc& desc);
    SoundActor() = default;
    ~SoundActor() override;
    // Finds each slot's state in the anim script and the slot timer, the
    // script's float variable 0xBBBC16FF (0x001ADB14).
    void ResolveSlotStates();
    // The anim script is paused while the actor is inactive.
    void SetActive(bool active) override;

    bool Release(bool kill) override;                 // slot 10 (0x001AE6AC)
    void OnSuspend() override;                        // slot 60 (0x001AE768)
    // Slot 61: the current slot's sound starts again at the actor.
    void OnResume() override;
    // Runs the slot timer of the current state until one keeps waiting
    // (slot 4, 0x001AEA50).
    bool Update(float dt) override;

    // Slot 105: plays sound slot `index` and switches to its state. Durations
    // are scaled while the player runs a script animation (driver state 7).
    virtual void PlaySlot(int index, bool force);
    // Slots 106-112: timers of the slot sequence. Unless the sequence is held
    // (flag bit 29) each moves on to its next slot once `elapsed` reaches
    // `duration` (a negative duration: at once) and returns false; true
    // keeps waiting. Slot 110 never moves on with a negative duration.
    virtual bool AdvanceTo1(float elapsed, float duration);    // slot 106
    virtual bool AdvanceTo2(float elapsed, float duration);    // slot 107
    virtual bool AdvanceTo3(float elapsed, float duration);    // slot 108
    virtual bool AdvanceTo4(float elapsed, float duration);    // slot 109 (forced)
    virtual bool AdvanceTo5(float elapsed, float duration);    // slot 110
    virtual bool AdvanceTo6(float elapsed, float duration);    // slot 111
    virtual bool AdvanceWrap(float elapsed, float duration);   // slot 112 (back to 1)
    // Switches the anim script to the state of slot `index`, running it at
    // once when `immediate` (slot 113, 0x001AF40C).
    virtual void SetSlotState(int index, bool immediate);
    // Slot 114: resumes the sequence at the saved slot and time (0x001AF56C).
    virtual void ResumeSequence();

    // Plays the slot whose name is `name` (0x001AE9C8).
    void PlaySlotByName(uint32_t name);
    // Starts the sequence at `slot`, skipping whole slots `time` covers;
    // the rest becomes the state time (0x001AF470).
    void PlayFrom(float time, int slot, bool force);
    // Duration of a slot, scaled by the definition when flag bit 30 is set.
    float SlotDuration(int index) const;

    // Sequence flags (+0x228).
    enum SequenceFlags : uint32_t {
        kSeq_ResumePending = 1u << 31, // resume the saved sequence on the next update
        kSeq_Held = 1u << 29,          // the timers do not advance
        kSeq_Scaled = 1u << 30,        // durations scaled by the definition (+0x188)
    };

    struct SoundSlot {
        audio::SoundName* sound = nullptr;
        audio::VoiceId voice = 0;                   // +0x04
        ape::ApeAnimScriptState* state = nullptr;   // +0x08
        float duration = 0.0f;                      // +0x0C
    };
    SoundSlot sounds[7];                      // 0x1A8
    // The script's float variable that receives the current slot's duration.
    ape::ApeAnimScriptFloatVar* slotTimer = nullptr;   // 0x218
    int32_t currentSlot = -1;                 // 0x21C
    float savedTime = 0.0f;                   // 0x220
    int32_t savedSlot = 0;                    // 0x224
    uint32_t sequenceFlags = 0;               // 0x228 SequenceFlags
};

// vtable 0x00B16B48 (0x260 bytes).
class SoundActorB16B48 : public SoundActor {
public:
    // Collects the bodies of the definition's light parts (0x001C2BE0).
    explicit SoundActorB16B48(const objects::SoundActorB16B48InstanceDesc& desc);
    ~SoundActorB16B48() override;
    // Slot 65: only while layer 0 is in state 1.
    bool Slot65() override;
    // Slot 105: slot 1 also clears the lit flag and switches the light on.
    void PlaySlot(int index, bool force) override;
    bool AdvanceTo2(float elapsed, float duration) override;   // only while lit
    bool AdvanceTo3(float elapsed, float duration) override;
    bool AdvanceTo4(float elapsed, float duration) override;
    bool AdvanceWrap(float elapsed, float duration) override;
    // Shows or hides the light objects and, when the definition says so,
    // puts the light's bodies into the world at their parts (or takes them
    // out). NOTE: name from the flag it pairs with; the lit flag itself is
    // not changed here.
    void SetLight(bool on);
    // Slot 4: resolves the definition's light names once (lightFlags bit 6)
    // and then runs UpdateTouch.
    bool Update(float dt) override;
    // A player character rails along one of the light splines or stands on
    // (or rides) one of the light bodies: lights up and hands the player's
    // object to the script. Unlights through slot 1 once nobody touches it,
    // unless it was held for longer than field_258.
    void UpdateTouch(float dt);

    ape::ApeTArray<ape::world::ApeObj*> lightObjects{4, nullptr, true};   // 0x22C
    ape::ApeTArray<void*> lightBodies{4, nullptr, true};   // 0x240 Havok rigid bodies
    float touchTime = 0.0f;                   // 0x254 time touched since lit
    float field_258 = 0.0f;                   // 0x258 placement value (attribute "ActivationTime")
    // Bit 7 lit, bit 6 the definition names light objects, bit 5 held.
    uint8_t lightFlags = 0;                   // 0x25C
};

// Definition of SoundActorB16B48. NOTE: only the options its timers read.
class SoundActorB16B48Def : public SoundActorDef {
public:
    // The sound actor fields, then the two lists and the options (0x001C1D4C).
    explicit SoundActorB16B48Def(const struct SoundActorB16B48DefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001C2E20)
    ~SoundActorB16B48Def() override;
    ape::ApeTArray<uint32_t> lightNames; // 0x190 names of the light objects
    ape::ApeTArray<int32_t> bodyParts; // 0x1A4 part index of each light body
    float field_1B8 = -1.0f;           // 0x1B8 placement default (attribute "ActivationTime")
    bool restartWhenWaiting = false;   // 0x1BC attribute "RampUpDeactivate"
    bool unlightOnSlot3 = true;        // 0x1BD attribute 0xB10A3CDE
    bool unlightOnSlot4 = false;       // 0x1BE attribute 0x89D243B8
    bool lightHasBodies = true;        // 0x1BF attribute 0x428E4540
};

// Sound actor with a two-way switch (vtable 0x00B16678; destructor
// 0x0075420C).
class SoundActorB16678 : public SoundActor {
public:
    // The switch position, reset time and options of the placement (inlined
    // in the definition's Spawn 0x001BEFE8).
    explicit SoundActorB16678(const objects::SoundActorB16678InstanceDesc& desc);
    // @func 0x0075420C SoundActorB16678::~SoundActorB16678
    // @func 0x0075424C SoundActorB16678::~SoundActorB16678 (deleting)
    // Slot 75: the switch always takes part in interactions.
    // @func 0x00754428 SoundActorB16678::InteractionNeeds
    uint32_t InteractionNeeds(int kind, Entity* other) override { (void)kind; (void)other; return 1; }
    // @func 0x007543E0 SoundActorB16678::~SoundActorB16678 (thunk, +0x17C)
    // @func 0x00754328 SoundActorB16678::~SoundActorB16678 (deleting thunk, +0x17C)
    // @func 0x00754398 SoundActorB16678::~SoundActorB16678 (thunk, +0x180)
    // @func 0x007542B8 SoundActorB16678::~SoundActorB16678 (deleting thunk, +0x180)
    ~SoundActorB16678() override = default;
    // The class carries its own copy of SoundActor::Release (0x001BF794).
    bool Release(bool kill) override;
    bool AdvanceTo2(float elapsed, float duration) override;   // only while armed
    bool AdvanceTo5(float elapsed, float duration) override;
    // Slots 1 and 4 use the states of the switch position.
    void SetSlotState(int index, bool immediate) override;
    // Also runs a pending refresh and counts the delay down.
    bool Update(float dt) override;                   // slot 4
    // Flips the switch (or, with a non-negative reset time, turns it on and
    // starts the time) and reports it for the player that flipped it.
    void Refresh();
    // Messages 0x4DA1B5C3 / 0x59676D2A unlock / lock the switch.
    void HandleMessage(const EntityMessage& msg) override;    // slot 43
    // Collisions above the threshold, and melee and projectile hits from
    // players, flip the switch (on the next update).
    void OnHitCategory0(EntityHitRecord& hit) override;       // slot 83
    void OnHitCategory1(EntityHitRecord& hit) override;       // slot 84
    void OnHitCategory4(EntityHitRecord& hit) override;       // slot 87
    // A hit is taken and the switch may flip now.
    bool AcceptsFlip(EntityHitRecord& hit);
    // Queues a flip credited to `player`.
    void QueueFlip(int player) { switchFlags |= 0x40; flipPlayer = player; }

    int32_t position = 0;          // 0x22C 0 or 1 (indexes the state tables)
    int32_t flipPlayer = 0;        // 0x230 player slot credited with the flip
    float resetTime = 0.0f;        // 0x234 non-negative: flips only turn on, for this long
    float delay = 0.0f;            // 0x238 slot 5 waits while positive
    // Bit 3 used, bit 4 NOTE: unknown (skips the checks), bit 5 locked,
    // bit 6 flip pending, bit 7 locks after one flip.
    uint8_t switchFlags = 0;       // 0x23C
};

// vtable 0x00B168E0 (destructor 0x0075458C).
class SoundActorB168E0 : public SoundActor {
public:
    // The placement value and flags, and the body of the definition's part
    // (0x001C08AC).
    explicit SoundActorB168E0(const objects::SoundActorB168E0InstanceDesc& desc);
    // @func 0x0075458C SoundActorB168E0::~SoundActorB168E0
    // @func 0x007545CC SoundActorB168E0::~SoundActorB168E0 (deleting)
    // @func 0x00754760 SoundActorB168E0::~SoundActorB168E0 (thunk, +0x17C)
    // @func 0x007546A8 SoundActorB168E0::~SoundActorB168E0 (deleting thunk, +0x17C)
    // @func 0x00754718 SoundActorB168E0::~SoundActorB168E0 (thunk, +0x180)
    // @func 0x00754638 SoundActorB168E0::~SoundActorB168E0 (deleting thunk, +0x180)
    ~SoundActorB168E0() override = default;
    // Slot 4: the target spline is looked up once (script variable, the
    // object's hierarchy, the level splines); after slot 3 is reached the
    // event goes out to field_234 (once only with flag bit 6) (0x001C111C).
    bool Update(float dt) override;
    bool AdvanceTo2(float elapsed, float duration) override;   // only while armed
    bool AdvanceTo3(float elapsed, float duration) override;
    bool AdvanceTo5(float elapsed, float duration) override;   // not while armed
    // Slot 5: arms while a player rides or stands on the part body or rails
    // along the target spline, and plays slot 2 (armed) or slot 6 (disarmed)
    // in response (0x001C12F8).
    bool PostUpdate(float dt) override;

    void* partBody = nullptr;      // 0x22C body of SoundActorB168E0Def::field_190's part, or null
    void* targetSpline = nullptr;  // 0x230 spline named by SoundActorB168E0Def::field_194
    int32_t field_234 = -1;        // 0x234
    float field_238 = 0.0f;        // 0x238 placement value (attribute 0x08C08CA8)
    float lockTimer = 0.0f;        // 0x23C counts down the player's held flag (field_238)
    // Bit 7 reached slot 3, bits 6/5 the placement's flag bits 31/30, bit 4
    // the slot 3 event went out, bit 3 armed, bit 2 the definition names a
    // target (field_194) still to be looked up.
    uint8_t flags240 = 0;          // 0x240
};

// Sound actor with up to six damage trigger volumes that move with it
// (vtable 0x00B16DB0; destructor 0x00754B74).
class SoundActorB16DB0 : public SoundActor {
public:
    // The placement's settings and, for every volume with a size, a damage
    // trigger named "<name>_trgNN" (0x001C5A80).
    explicit SoundActorB16DB0(const objects::SoundActorB16DB0InstanceDesc& desc);
    // @func 0x00754B74 SoundActorB16DB0::~SoundActorB16DB0
    // @func 0x00754BB4 SoundActorB16DB0::~SoundActorB16DB0 (deleting)
    // @func 0x00754D48 SoundActorB16DB0::~SoundActorB16DB0 (thunk, +0x17C)
    // @func 0x00754C90 SoundActorB16DB0::~SoundActorB16DB0 (deleting thunk, +0x17C)
    // @func 0x00754D00 SoundActorB16DB0::~SoundActorB16DB0 (thunk, +0x180)
    // @func 0x00754C20 SoundActorB16DB0::~SoundActorB16DB0 (deleting thunk, +0x180)
    ~SoundActorB16DB0() override = default;
    bool Release(bool kill) override;
    // Slot 4: first-update lookups (spline variable, attached entity), the
    // volumes that follow a bone or object, then the occupancy update.
    bool Update(float dt) override;
    // Slot 21: also moves every trigger whose definition volume follows the actor.
    void SetTransform(const ape::Matrix34& m) override;
    // Both wait while something occupies the actor, depending on flag bit 29.
    bool AdvanceTo2(float elapsed, float duration) override;
    bool AdvanceTo5(float elapsed, float duration) override;
    // Slot 5: the tracked triggers report while the actor is in state 4
    // past the definition's delay, or (flag bit 26) in state 6.
    bool PostUpdate(float dt) override;
    bool IsOccupied() const;
    // World transform of trigger volume `index` (its attach point, offset
    // and orientation from the definition's volume).
    ape::Matrix34 VolumeTransform(int index) const;
    // Sets kOccupancy_Bit29 when a player stands within the second range.
    void UpdatePlayerRange();
    // Players near the actor drive bits 28/29 and the script states (0x001C7348).
    void UpdateOccupancy();

    static constexpr uint32_t kOccupancy_Bit26 = 1u << 26;
    static constexpr uint32_t kOccupancy_LookupPending = 1u << 27;
    static constexpr uint32_t kOccupancy_Bit28 = 1u << 28;
    static constexpr uint32_t kOccupancy_Bit29 = 1u << 29;
    static constexpr uint32_t kOccupancy_AttachedLookedUp = 1u << 30;

    struct Tracked {               // 0x14-byte records
        objects::TriggerVolume* phantom = nullptr;   // +0x00
        Entity* entity = nullptr;  // +0x04 the damage trigger
        ape::world::ApeObj* attachObject = nullptr;  // +0x08 object the volume sits on
        int32_t attachBone = -1;   // +0x0C bone the volume sits on
        bool followAttach = false; // +0x10 moved every update (volume +0x45)
    };
    Entity* attached = nullptr;    // 0x22C counted; looked up by name on the first update
    uint32_t attachedName = 0;     // 0x230 (placement +0x114)
    void* spline = nullptr;        // 0x234 NOTE: spline object (script variable type 0xD or level spline)
    uint32_t splineName = 0;       // 0x238 (placement +0x110)
    float rangeSqA = -1.0f;        // 0x23C squared player range (bit 28), -1 for none
    float holdTime = -1.0f;        // 0x240 squared player range (bit 29), -1 for none
    uint32_t occupancyFlags = 0;   // 0x244
    Tracked tracked[6];            // 0x248
};

// Definition of SoundActorB16DB0. NOTE: only the flag its timer reads.
class SoundActorB16DB0Def : public SoundActorDef {
public:
    // One tracked trigger volume (0x50 bytes; "Trigger" children).
    struct Volume {
        uint32_t field_00 = 0;                      // +0x00 hash 0x75849CFE
        ape::Vec3 field_10{};                       // +0x10 attribute 0x2B7B3EB4
        ape::Vec3 field_20{};                       // +0x20 attribute 0x313AB0C1
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f}; // +0x30 from attribute 0x313AB844 (degrees)
        uint32_t field_40 = 0;                      // +0x40 hash 0x632DA119
        bool field_44 = true;                       // +0x44 attribute 0x8141EC8A
        bool field_45 = false;                      // +0x45 attribute 0xF8E455AC
    };
    static constexpr int kVolumeCount = 6;
    // The sound actor fields, then its own (0x001C463C).
    explicit SoundActorB16DB0Def(const struct SoundActorB16DB0DefDesc& desc);
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x001C6528)
    ~SoundActorB16DB0Def() override;
    ape::Vec3 angles{};            // 0x190 attribute 0x3C6AE50B (degrees in the file)
    float field_1A0 = 0.0f;        // 0x1A0 attribute 0x7D873487 (not negative)
    float triggerDelay = -1.0f;    // 0x1A4 time in state 4 before the triggers report (0x7BC2B446)
    float field_1A8 = 0.0f;        // 0x1A8 attribute 0x1B75F0DA (not negative)
    // Placement defaults (SoundActorB16DB0Placement +0x110..+0x11C).
    uint32_t field_1AC = 0;        // 0x1AC hash "ActivationSpln"
    uint32_t field_1B0 = 0;        // 0x1B0 hash 0x53FFAFC2
    float field_1B4 = -1.0f;       // 0x1B4 attribute "DetectRadius"
    float field_1B8 = -1.0f;       // 0x1B8 attribute "ActivationRadius"
    // 0x1BC bits 30-22 from nine attributes (bit 28: close even when
    // occupied; bit 27: keep the default volumes; bit 22: placement
    // default); bits 16-21: 5 or 3 from the attributes "AllowItems" /
    // 0xBC50985B.
    uint32_t options = 0;
    Volume volumes[kVolumeCount];  // 0x1C0
};

// Sound actor with up to six wind trigger volumes that move with it
// (vtable 0x00B17008; destructor 0x00754E18).
class SoundActorB17008 : public SoundActor {
public:
    // The attach points and wind triggers of the definition's volumes (0x001C8DB8).
    explicit SoundActorB17008(const objects::SoundActorInstanceDesc& desc);
    // @func 0x00754E18 SoundActorB17008::~SoundActorB17008
    // @func 0x00754E58 SoundActorB17008::~SoundActorB17008 (deleting)
    // @func 0x00754FEC SoundActorB17008::~SoundActorB17008 (thunk, +0x17C)
    // @func 0x00754F34 SoundActorB17008::~SoundActorB17008 (deleting thunk, +0x17C)
    // @func 0x00754FA4 SoundActorB17008::~SoundActorB17008 (thunk, +0x180)
    // @func 0x00754EC4 SoundActorB17008::~SoundActorB17008 (deleting thunk, +0x180)
    ~SoundActorB17008() override = default;
    bool Release(bool kill) override;
    // Slot 4: the volumes follow their attach points while the actor moves
    // with its world object.
    bool Update(float dt) override;
    // Slot 21: also moves every trigger whose volume follows the actor.
    void SetTransform(const ape::Matrix34& m) override;
    bool AdvanceTo2(float elapsed, float duration) override;
    bool AdvanceTo5(float elapsed, float duration) override;
    // Slot 5: the tracked triggers report while the actor is in state 4.
    bool PostUpdate(float dt) override;
    // World transform of trigger volume `index`.
    ape::Matrix34 VolumeTransform(int index) const;

    struct Tracked {               // 0x10-byte records
        objects::TriggerVolume* phantom = nullptr;   // +0x00
        Entity* entity = nullptr;  // +0x04 the wind trigger
        ape::world::ApeObj* attachObject = nullptr;  // +0x08
        int32_t attachBone = -1;   // +0x0C
    };
    Tracked tracked[6];            // 0x22C
};

// vtable 0x00B17728 (destructor 0x00755374): the
// sequence only advances from slot 6 back to 1.
class SoundActorB17728 : public SoundActor {
public:
    // The attached entity's name and the squared range of the placement
    // (inlined in the definition's Spawn 0x001D40A8).
    explicit SoundActorB17728(const objects::SoundActorB17728InstanceDesc& desc);
    // @func 0x00755374 SoundActorB17728::~SoundActorB17728
    // @func 0x007553B4 SoundActorB17728::~SoundActorB17728 (deleting)
    // @func 0x00755548 SoundActorB17728::~SoundActorB17728 (thunk, +0x17C)
    // @func 0x00755490 SoundActorB17728::~SoundActorB17728 (deleting thunk, +0x17C)
    // @func 0x00755500 SoundActorB17728::~SoundActorB17728 (thunk, +0x180)
    // @func 0x00755420 SoundActorB17728::~SoundActorB17728 (deleting thunk, +0x180)
    ~SoundActorB17728() override = default;
    bool Release(bool kill) override;
    // The first update looks the attached entity up by name.
    bool Update(float dt) override;                   // slot 4
    // @func 0x001D4B6C SoundActorB17728::AdvanceTo2
    bool AdvanceTo2(float, float) override { return true; }
    // @func 0x001D4B74 SoundActorB17728::AdvanceTo4
    bool AdvanceTo4(float, float) override { return true; }
    // @func 0x001D4B7C SoundActorB17728::AdvanceTo5
    bool AdvanceTo5(float, float) override { return true; }
    // @func 0x001D4B84 SoundActorB17728::AdvanceTo6
    bool AdvanceTo6(float, float) override { return true; }
    bool AdvanceWrap(float elapsed, float duration) override;
    // Slot 5: opens (slot 2) or closes (slot 6) when holdWrap changes, except
    // in state 5.
    bool PostUpdate(float dt) override;
    // Whether the actor stands open: its attached entity's +0x160 is set,
    // or a player is within range (and, when the definition asks for one,
    // is the right character) (0x001D48B8).
    void UpdateOpen(bool& open);

    Entity* attached = nullptr;    // 0x22C counted
    uint32_t attachedName = 0;     // 0x230
    float rangeSq = 0.0f;          // 0x234 squared player distance (<= 0: open without one)
    uint8_t lookupFlags = 0;       // 0x238 bit 7: looked up
    bool holdWrap = false;         // 0x239 open
};

// Gadget turret (vtable 0x00B17270, 0x360 bytes; entity type bit 57).
// NOTE: identified from the turret hooks of the level scripts.
class SoundActorB17270 : public SoundActor {
public:
    // Identity frames, aim straight ahead, the placement's values, the aim
    // parts; the rest aim follows the aim frame's z axis (level when the
    // placement says so) and the weapon learns the turret's collision group
    // and shot callback (0x001CB000).
    explicit SoundActorB17270(const objects::SoundActorB17270InstanceDesc& desc);
    ~SoundActorB17270() override;
    // The weapon's shot callback (descriptor 0x00F33568): a shot of the
    // turret's weapon sets flags357 bit 6 (0x001CF5E0).
    static void OnWeaponShot(Entity* owner);
    // Offers interaction kind 2 (bit value 4).
    // @func 0x001CEC84 SoundActorB17270::InteractionOffer
    uint32_t InteractionOffer(int kind, Entity* other) override { (void)kind; (void)other; return 4; }
    // The sequence only moves while layer 1 is idle and the actor is engaged
    // (+0x356); slot 2 never advances on its own.
    // @func 0x001CF700 SoundActorB17270::AdvanceTo2
    bool AdvanceTo2(float, float) override { return true; }
    bool AdvanceTo3(float elapsed, float duration) override;
    bool AdvanceTo4(float elapsed, float duration) override;
    bool AdvanceTo5(float elapsed, float duration) override;
    bool AdvanceTo6(float elapsed, float duration) override;
    bool AdvanceWrap(float elapsed, float duration) override;
    // Slots 2 and 6 have alternative states while engaged.
    void SetSlotState(int index, bool immediate) override;
    // Also disengages.
    void ResumeSequence() override;
    // Also lets go of the linked entity.
    bool Release(bool kill) override;                          // slot 10
    // Only interaction kind 0. NOTE: the console also scales the caller's score by 0.3.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    // Melee hits from others strike the engaged actor (definition impact scale > 0).
    void OnHitCategory1(EntityHitRecord& hit) override;       // slot 84
    // Projectiles (definition projectile scale > 0) take the actor reaction,
    // or with definition field_1E7 strike the actor while field_355 is set.
    void OnHitCategory4(EntityHitRecord& hit) override;       // slot 87
    // Layer 1 in state 2 plays the struck state 0x803E1667 (unless
    // invulnerable); otherwise layer 1 goes to state 2 and layer 2 to 0.
    void OnStruck();
    // Wanted aim direction towards `point` from the aim origin.
    void AimAt(const ape::Vec3& point);
    // The current aim has reached the wanted direction.
    bool IsAimed() const;
    // Shots past the first wait the weapon's interval each (+0x1F4).
    void ResetAim();
    // Slot 21: the aim frame follows; the aim resets to its z axis (kept
    // level with turretFlags bit 7).
    void SetTransform(const ape::Matrix34& m) override;
    // Slot 18: the base weapon swap, then the new weapon is remembered.
    bool SwapWeapon(uint32_t componentName, float speed, float intervalMin, float intervalMax, float field4D4,
                    bool forceReset) override;
    // Slot 4: the sound actor update; the linked trigger is looked up once
    // and players among the first target kind hear about the turret.
    bool Update(float dt) override;
    // Whether someone is in the outer (`inRange`) and inner (`close`) range:
    // always with targets; else the linked trigger's occupancy, or a player
    // within the two placement distances of the aim origin. No range
    // counts as in range (0x001CCF40).
    void CheckRanges(bool* inRange, bool* close) const;
    // Follows the ranges while not busy firing: entering or leaving the
    // outer range plays slot 2 / slot 6 and restarts the layers, the inner
    // range does the same while in the outer one (0x001CE094).
    void UpdateEngagement();
    // Makes `direction` (level with turretFlags bit 7; the aim frame's z
    // axis when zero) the current aim: the aim frame turns to it and the
    // base transform follows its heading (0x001CD8C0).
    void SetCurrentAim(const ape::Vec3& direction);
    // Layer 2 while layer 1 is turning (state 1), for layer 0 states 2
    // (towards the wanted aim) and 6 (back to the rest aim): notes the turn
    // side, waits until the aim is within SoundActorB17270Def::field_1D8 and
    // plays the matching script state, then hands back to layer 1 (state 2
    // also starts the cool-down) (0x001CD510).
    void UpdateTurning();
    // Layer 2 while layer 1 fires (state 2): the wind-up, the shots (the
    // placement's three phase times) and the wind-down, which either stops
    // or, with someone close, starts the next cool-down (0x001CD0A8).
    void UpdateFiring(float dt);
    // Drops targets that are gone (entity flag 18 clear), then picks the
    // one to aim at: the only target, the next one after a shot (in order
    // or at random, SoundActorB17270Def::mode), or without targets the
    // nearest player in the linked trigger (or anywhere, with field_1E6).
    // The weapon aims at it and the wanted aim points at its aim point (or
    // along the weapon's launch direction) (0x001CDB20).
    void ChooseTarget();
    // Slot 71: where shots leave from: the aim bone, the aim object, or the
    // definition's aim offset on the first part's body (its centre of mass
    // added) or on the turret (0x001CE92C).
    ape::Vec3 GetAimPoint() override;
    // Slot 5: follows the ranges, picks a target, turns the current aim
    // towards the wanted aim (at SoundActorB17270Def::field_1D4 radians a
    // second, snapping once it would pass it), runs the turning/firing
    // layers, poses the parts and keeps the weapon and the combat component
    // firing only while engaged.
    bool PostUpdate(float dt) override;
    // Puts the turret's parts where the frames say: the two frame objects
    // (the entity itself where one is missing; NOTE: without the second
    // object the first is left alone), else the aim bone or aim object later
    // in the frame (game world callback), else the entity (0x001CC860).
    void PoseAimParts();
    // The deferred part: the aim bone (relative to the object and its
    // parent bone) or the aim object takes the aim frame (0x001CEF00).
    void PoseAimPart();
    // Game world callback running PoseAimPart (0x001CF5BC).
    static void PoseAimPartCallback(void* owner, Entity* turret);
    // Adds a target (counted reference).
    void AddTarget(Entity* target);
    // Lets go of every target and keeps only `target` (if any).
    void SetOnlyTarget(Entity* target);

    float shotDelay = 0.0f;                   // 0x1F4 NOTE: set by ResetAim
    ape::Matrix34 aimFrame{};                 // 0x230 z axis = rest aim, translation = aim origin
    ape::Matrix34 baseTransform{};            // 0x270 last transform set
    ape::Vec3 restAim{};                      // 0x2B0
    ape::Vec3 wantedAim{};                    // 0x2C0 unit direction
    ape::Vec3 currentAim{};                   // 0x2D0 unit direction
    EntityComponent* weapon = nullptr;        // 0x2E0 skin component; its +0x4D0 is the shot interval
    EntityComponent* component03 = nullptr;   // 0x2E4 component of type 3
    int32_t aimBoneIndex = -1;                // 0x2E8 bone of SoundActorB17270Def::aimPartName
    ape::world::ApeObj* aimBoneObject = nullptr;   // 0x2EC the object of that name when no bone
    Entity* linked = nullptr;                 // 0x2F0 released on kill
    uint32_t field_2F4 = 0;                   // 0x2F4 placement hash (attribute 0x53FFAFC2)
    float field_2F8 = 0.0f;                   // 0x2F8 placement value
    float field_2FC = 0.0f;                   // 0x2FC copied into the cool-down by slot 4
    float rangeSq = 0.0f;                     // 0x300 square of a placement distance
    float rangeSq2 = -1.0f;                   // 0x304 square of another (negative: none)
    float targetDistanceSq = 0.0f;            // 0x308 of the player chosen as target (FLT_MAX otherwise)
    float coolDown = 0.0f;                    // 0x314 slots 3 and 6 wait while positive
    float phaseTimer = 0.0f;                  // 0x318 time left in the firing phase
    float field_31C = 0.0f;                   // 0x31C placement value: wind-up time
    float field_320 = 0.0f;                   // 0x320 placement value: firing phase time
    float field_324 = 0.0f;                   // 0x324 placement value: wind-down time
    int32_t shotCount = 0;                    // 0x30C
    uint8_t turretFlags = 0;                  // 0x310 bit 7: aims level, bit 6 placement flag
    int32_t field_328 = -1;                   // 0x328 index of the current target (cleared by SetOnlyTarget)
    ape::ApeTArray<Entity*> targets;          // 0x32C counted references
    // Looks up the definition's aim bone (or, without such a bone, the aim
    // object) and its two other objects (0x001CAF1C).
    void FindAimParts();
    // The aim frame from the turret's parts: with the two frame objects (or
    // the entity where one is missing) the first gives the base transform
    // and the second the aim frame; otherwise the aim bone (in world space),
    // the aim object or the entity gives the aim frame (0x001CAAEC).
    void UpdateAimFrames();
    ape::world::ApeObj* aimObject = nullptr;  // 0x340 SoundActorB17270Def::aimPartName when not a bone
    ape::world::ApeObj* object_344 = nullptr; // 0x344 SoundActorB17270Def::field_194
    ape::world::ApeObj* object_348 = nullptr; // 0x348 SoundActorB17270Def::field_198
    ape::world::ApeSkeletonBone* aimParentBone = nullptr;   // 0x34C parent of the aim bone
    ape::world::ApeSkeletonBone* aimBone = nullptr;         // 0x350
    uint8_t flags354 = 0;                     // 0x354 bit 7: the linked trigger was looked up
    bool field_355 = false;                   // 0x355 someone is in the outer range (selects the alternative states)
    bool engaged = false;                     // 0x356 someone is in the inner range
    uint8_t flags357 = 0;                     // 0x357 bit 7 set by slot 4, cleared by slot 5
};

// Sentry light (vtable 0x00B174C0, 0x3D0 bytes; entity type bit 27 of
// +0xC4). NOTE: identified from the sentry light hooks of the level scripts.
class SoundActorB174C0 : public SoundActor {
public:
    // The patrol stops and settings of the description, the light and gun
    // components, the aim and second parts (bones or objects of the
    // definition's two names) and their frames, then Reset (0x001D1170).
    explicit SoundActorB174C0(const struct SoundActorB174C0InstanceDesc& desc);
    ~SoundActorB174C0() override;
    // Slot 4: the activation trigger switches the light on and off; while on,
    // the light moves along its spline between the patrol stops (pausing
    // at them) and its parts follow (0x001D2370).
    bool Update(float dt) override;
    // Slot 5: the alert: a visible, undisguised player 0 in the light's cone
    // is locked on and followed (at most Entity.SentryLight.AlertFollowDistMax
    // from where it was spotted, at AlertOnTgtSpeed) with the gun firing;
    // losing it eases the aim back (AlertCooldownTgtSpeed) (0x001D2728).
    bool PostUpdate(float dt) override;
    // Back to the start: the home aim frame, the start stop of the patrol
    // (reached at once), no alert (0x001D0F68).
    void Reset();
    // Switches the light on or off (state scripts 0xA6CB0022 / 0xF6239C09;
    // switching off drops the alert); the light component (or the whole
    // actor, with lightFlags bit 29) shows it (0x001D218C).
    void SetOn(bool on);
    // Follows another spline with the same number of points (restarting);
    // null only forgets the spline (0x001D3968).
    void SetSpline(ape::world::ApeSplineInstance* newSpline);
    // The class carries its own copy of SoundActor::Release (0x001D20D0).
    bool Release(bool kill) override;
    // Turns the patrol around: bits 30 and 31 both become the inverse of bit 31.
    // @func 0x001D3A00 SoundActorB174C0::ReversePatrol
    void ReversePatrol()
    {
        const bool wasReversed = (lightFlags & 0x80000000u) != 0;
        lightFlags = (lightFlags & 0x3FFFFFFFu) | (wasReversed ? 0u : 0xC0000000u);
    }

    // One stop of the patrol along the spline (0x1C bytes).
    struct PatrolPoint {
        uint32_t id = 0;            // +0x00
        uint32_t index = 0;         // +0x04 spline point (zero-based)
        float param = 0.0f;         // +0x08 spline parameter of the point
        float field_0C = 0.0f;      // +0x0C
        float field_10 = 0.0f;      // +0x10
        float waitForward = 0.0f;   // +0x14 pause there going forward
        float waitBackward = 0.0f;  // +0x18 pause there going backward
    };
    // Appends the stop at point `pointNumber` (one-based) of `spline` with
    // the absolute values of the four floats; false when there is no list,
    // no spline or no such point (0x001D2D50).
    static bool AddPatrolPoint(ape::ApeTArray<PatrolPoint>* list, ape::world::ApeSplineInstance* spline, uint32_t id,
                               int pointNumber, float v0C, float v10, float waitFwd, float waitBack);
    // Moves on to the next stop (bouncing at the ends, or with mode 1
    // stopping there): the time to wait (unless `noWait`), the parameter to
    // head for and the direction of travel along the spline. True when the
    // patrol stopped at an end (0x001D0450).
    bool AdvancePatrol(bool noWait);
    // The light's aim frame turned to look at `target` (or at the locked
    // target point): kept level and on the same side as before; it becomes
    // the new aim frame (0x001D0B40).
    ape::Matrix34 AimAt(const ape::Vec3& target);
    // Frame of a part that takes the aim's heading and `offset`'s pitch,
    // up axis and position (0x001D09B8).
    ape::Matrix34 LinkedFrame(const ape::Matrix34& aim, const ape::Matrix34& offset) const;

    // Poses the light's moving parts at the aim frame (looking at
    // aimTarget): placed objects directly, skeleton bones later in the
    // frame through a world callback (0x001D0E58).
    void PoseLight();
    // The bone form, run from the world callback (0x001D3810, callback
    // 0x001D3944).
    void PoseLightBones();
    static void PoseLightBonesCallback(void* owner, Entity* light);
    // Moves a placed object so that its world transform is `world` (its
    // local transform taken relative to the parent) (0x001D0640).
    static void PlaceObjectAt(ape::world::ApeObj* object, const ape::Matrix34& world);
    // The same for a skeleton bone of the light's object: model matrix
    // relative to the object, local matrix relative to `parent` (0x001D3520).
    void PoseBoneAt(ape::world::ApeSkeletonBone* bone, const ape::world::ApeSkeletonBone* parent,
                    const ape::Matrix34& world) const;

    ape::ApeTArray<PatrolPoint> patrol{16, nullptr, true};   // 0x22C
    ape::Matrix34 homeFrame{};                // 0x240 aim frame at construction
    ape::Matrix34 aimFrame{};                 // 0x280
    ape::world::ApeSplineInstance* spline = nullptr;   // 0x2C0 patrol spline
    Entity* activationTrigger = nullptr;      // 0x2C4 trigger whose occupancy switches the light
    ape::Matrix34 linkOffset{};               // 0x2D0 frame of the second part (LinkedFrame)
    ape::world::ApeObj* linkObject = nullptr; // 0x310 placed object of the second part
    ape::world::ApeSkeletonBone* linkParentBone = nullptr;   // 0x314
    ape::world::ApeSkeletonBone* linkBone = nullptr;         // 0x318 bone of the second part
    ape::world::ApeObj* aimObject = nullptr;  // 0x31C placed object that aims
    ape::world::ApeSkeletonBone* aimParentBone = nullptr;    // 0x320
    ape::world::ApeSkeletonBone* aimBone = nullptr;          // 0x324 bone that aims
    EntityComponent* light = nullptr;         // 0x330 light component (type 0x14)
    EntityComponent* gun = nullptr;           // 0x334 weapon component
    ape::Vec3 alertOrigin{};                  // 0x340 aim point when the alert started
    ape::Vec3 aimTarget{};                    // 0x390 point the light looks at
    ape::Vec3 lockedTarget{};                 // 0x350 aimed at instead while targetLocked
    ape::Vec3 alertGoal{};                    // 0x360 where the locked aim heads
    Entity* alertTarget = nullptr;            // 0x370 the player locked on
    // 0x374 alert state: 0 watching, 1 following the target, 2 easing back.
    uint32_t targetLocked = 0;
    float speed = 0.0f;                       // 0x378 signed speed along the spline this frame
    uint32_t patrolIndex = 0;                 // 0x37C current stop
    float patrolWait = 0.0f;                  // 0x380 pause at the stop
    float splineParam = 0.0f;                 // 0x384 current parameter along the spline
    float targetParam = 0.0f;                 // 0x388 parameter heading for
    ape::Vec3 tangent{0.0f, 0.0f, 1.0f, 0.0f};   // 0x3A0 spline direction at aimTarget
    float patrolDirection = 1.0f;             // 0x3B0 +1/-1 along the spline, 0 when staying
    float speedOverrideForward = 0.0f;        // 0x3B4 used instead of the stop's when positive
    float speedOverrideBackward = 0.0f;       // 0x3B8
    float waitOverrideForward = 0.0f;         // 0x3BC used instead of the stop's when positive
    float waitOverrideBackward = 0.0f;        // 0x3C0
    int32_t patrolMode = 0;                   // 0x3C4 0 bounce at the ends, 1 stop there
    int32_t startStop = 0;                    // 0x3C8 patrol stop the light starts at
    // Bit 25 set up, bit 26 locked, bit 27 on, bit 28 the activation trigger
    // is occupied, bit 29 the whole actor hides when off, bits 30-31 patrol
    // direction (bit 31 the start direction).
    uint32_t lightFlags = 0;                  // 0x3CC
};

// Actor holding a world object reference (vtable 0x00B18488, 0x200 bytes).
// NOTE: this is the teleporter ("Sly_Teleporter" settings, "Teleporter"
// definition element).
class ObjectActor : public ActorEntity {
public:
    // Keeps the destination; a destination object in this level is looked
    // up and referenced (0x001EB478).
    explicit ObjectActor(const objects::ObjectActorInstanceDesc& desc);
    ~ObjectActor() override;
    // Slot 62: asks the game for the trip (game state layer 1 state 7) with
    // the destination; refused while the teleporter does not teleport.
    bool InteractionBegin(Entity* user) override;
    // Shows or hides the teleporter and switches its interaction (0x001EB814).
    void SetEnabled(bool enabled);

    char destControllable[0x40] = {};         // 0x1A5
    uint32_t destObj = 0;                     // 0x1E8
    uint32_t destLevel = 0;                   // 0x1EC
    uint32_t destSpawnPoint = 0;              // 0x1F0
    ape::world::ApeObj* object_1F4 = nullptr; // 0x1F4 counted reference: the destination object
    bool noTeleport = false;                  // 0x1F8
    bool destControllableCurrentPlayer = false;   // 0x1F9
};

// Association callback of the "Sly_Teleporter" setting (0x001EB9CC): the
// teleporter is built for the object `objectName` once the level runs.
void AssociateTeleporter(ape::setting::Setting* setting, const char* objectName, bool reload);

// Actor with two tweens and two arrays (vtable 0x00B186C8). NOTE: it is the
// target range ("Entity.TgtRange.*" tuning: its camera leaves over
// CamPopTime).
class TweenActor : public ActorEntity {
public:
    // The aim limits, flight time and camera FOV from the description (the
    // Entity.TgtRange tunables where it leaves them at zero), the two
    // definitions it fires and offers, the reticle HUD with its four parts
    // (hidden) and material, the lock-on HUD, and the lock-on phantom
    // (0x001EBDF0).
    explicit TweenActor(const objects::TweenActorInstanceDesc& desc);
    ~TweenActor() override;
    bool Update(float dt) override;
    bool PostUpdate(float dt) override;
    // The actor places itself; the base transform update is skipped.
    void UpdateTransform(float dt) override;
    // Hiding the actor also triggers its reset while one is pending.
    void ApplyVisibility(bool visible) override;
    // 0x001EE680
    void Reset(bool completed);
    // Shows or hides the user's script object 0x03BA7BE9 (0x001EE5A4).
    void SetUserObjectVisible(bool visible);
    // Sets bit 28 of the interaction component's flags; turning it on only
    // takes while tweenFlags bit 24 is set (0x001EF800). NOTE: the meaning of
    // both bits is unknown.
    void SetInteractionFlag28(bool on);
    // The rope entity (field_334) is shown and its rope object visible, with
    // tweenFlags bit 28 set (0x001F465C).
    bool RopeShown() const;
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    void SetVisible(bool visible, bool immediate, bool children, bool components) override;   // slot 22
    bool InteractionBegin(Entity* user) override;                 // slot 62
    void InteractionCancel() override;                // slot 63: Reset(false)
    void InteractionEnd(bool completed) override;     // slot 64: Reset(completed)
    // Takes the interacting entity (a character; anything else counts as
    // none) and lets go of the previous one: the user is kept from being
    // culled, counted as interacting and posed by the actor through its
    // animation controller's pose hook (0x001EDD84).
    void TakeUser(Entity* user);
    // The pose hook (0x001F4440): poses three bones of the user.
    static void UserPoseHook(void* actor);
    void PoseUser();
    bool Release(bool kill) override;                 // slot 10
    // Slot 76: only while visible and set up (field_1F8, field_324), never
    // during a treasure return; characters only once the "SlyRobin" job
    // value is flagged. In state 0, for kind 3, Sly in the Robin costume may
    // use the range (dropping a pending prompt); plain Sly is shown the
    // costume prompt and kept as field_368 (0x001EEB40).
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;

    GameCamera* camera = nullptr;             // 0x1F0 game camera the mode was pushed on
    // 0x1F8 physical entity definition (names[0], else the definition's
    // field_134); must be set for interactions. NOTE: read as what is fired.
    EntityDef* field_1F8 = nullptr;
    camera::CameraMode* cameraMode = nullptr; // 0x1F4
    Entity* field_358 = nullptr;              // 0x358 entity using the actor (non-null while a reset is pending)
    // 0x1FC aim angle the user's bones are turned by (radians, cleared when
    // an interaction begins). NOTE: name from PoseUser.
    float field_1FC = 0.0f;
    Entity* field_368 = nullptr;              // 0x368 counted, dropped when hidden
    int32_t userBones[3] = {-1, -1, -1};      // 0x35C bones 0xB3521F35..37 of the user
    uint32_t field_3C8 = 0;                   // 0x3C8 player block value (+0x10D8) of the user
    float savedFieldD0 = 0.0f;                // 0x3CC Entity::field_D0 while a user is held
    void* phantom = nullptr;                  // 0x354 Havok phantom (released with the actor)
    uint32_t tweenFlags = 0;                  // 0x3D4 bit 17 user damaged, bit 21, bit 29
    // Entities the actor spawned and owns: a pair per record (the second is
    // released first).
    struct OwnedPair {
        Entity* first;
        Entity* second;
    };
    // Lets go of an owned entity: off its parent object when its definition
    // says so (flag 21), released, and killed while still alive (0x001ED85C).
    void ReleaseOwned(Entity* entity);
    void ReleaseOwnedPair(const OwnedPair& pair);     // 0x001ED964
    void ReleaseAllOwned();                           // 0x001ED9D4
    void ReleaseEntity330();                          // 0x001EDA8C
    void ReleaseEntities33C();                        // 0x001EDB90
    void ReleaseEntities334();                        // 0x001EDC2C
    // Hides and kills the user's descendant 0x366FD481 (0x001EDCD4).
    void ReleaseUserProp();
    // Drops field_368 once it is no longer flagged (entity flag 18) or,
    // while tweenFlags bit 29 holds it, once it is out of its targeting
    // range (kind 3) of the actor; HUD element 0x77C531F4 is told
    // (0x001EE990).
    void DropField368();
    // A failed shot: the user's pad rumbles (Entity.TgtRange.FailRumble*)
    // and script message "TargetMiss" goes to the tween actor listeners
    // (0x001EFD4C).
    void SignalFail();
    // Puts the props away (0x001F4460): the two entities of field_33C are
    // released, the rope entity (field_334) hidden with its rope object, the
    // owned field_32C and field_330 let go of, and the interaction ended.
    void PutAwayProps();
    // Sends time scale 0x7B2728A1 to the user's descendant 0x366FD481
    // (its children too) (0x001F01A8). NOTE: slot 32 with that value.
    void ScaleUserPropTime();
    // Takes the actor's camera mode off its game camera (at once with
    // tweenFlags bit 20, else over Entity.TgtRange.CamPopTime) and deletes
    // it (0x001EE4D8).
    void ReleaseCamera();

    // Restarts the aim acceleration ramp (tween_220) when aiming starts
    // (tweenFlags bit 22 rises) or `immediate` asks: at once the aim and
    // its speed stop, otherwise the speed stops and the ramp runs from 0 to
    // 1 over Entity.TgtRange.AimRot.AccelRampTime (0x001EF878).
    void SetAiming(bool aiming, bool immediate);
    // True while the user (a character with entity flag bit 18) idles on
    // layer 0 in layer-1 state 6, unless it was just hurt, which is
    // acknowledged instead (0x001EF728). NOTE: names from use.
    bool UserReady();
    // The aim pitch: asin of field_304 plus Entity.TgtRange.AimOffsetVisual
    // degrees (0x001F0218).
    float AimPitch() const;
    float aimSpeed[2] = {};                   // 0x200
    float aimAngles[2] = {};                  // 0x208
    FloatTween tween_220;                     // 0x220 the aim acceleration ramp
    float aimAngleMin[2] = {};                // 0x210 yaw/pitch limits in degrees
    float aimAngleMax[2] = {};                // 0x218
    ape::Vec4 rotation_250{0.0f, 0.0f, 0.0f, 1.0f};   // 0x250
    // Flight steering (state 9): bend speed of the arrow (side, up), this
    // frame's change, and the flight clock (starts at flightDuration).
    float flightAimVelocity[2] = {};          // 0x260
    float flightAimAccel[2] = {};             // 0x268
    uint32_t field_270[2] = {};               // 0x270 cleared at launch
    float flightTimeLeft = 0.0f;              // 0x278
    float flightDuration = 0.0f;              // 0x27C
    ape::Matrix34 homeFrame{};                // 0x2A0 the placement transform
    // 0x2E0 the aim frame (starts as the placement transform); its forward
    // axis' y (0x304) is the sine of the aim pitch.
    ape::Matrix34 aimFrame{};
    float cameraFov = 0.0f;                   // 0x320 CamFOVAim or CamFOVDefault (field_114[5])
    // 0x324 / 0x328 definitions with type bit 12 (names[1] or the
    // definition's field_150; names[2] when the definition's field_154 is
    // set); 0x324 must be set for interactions. NOTE: roles unknown.
    EntityDef* field_324 = nullptr;
    EntityDef* field_328 = nullptr;
    // 0x344 segments of the rope (field_334): enough to reach the stuck
    // arrow (set by StringRopeToArrow).
    uint32_t ropeSegmentCount = 0;
    // Spawns a rope from definition field_324 (named "<actor>_Rope", cull
    // distance 4 x Entity.CullDistDefault): `segments` segments laid from
    // `startOffset` (on `source`) to `endOffset` on `endObject`, placed at
    // `frame`; tweenFlags bit 18 is handed on as its flag (0x001EFDE8).
    // NOTE: the console fills the placement from `def` but spawns through
    // field_324; every caller passes field_324 for both.
    Entity* SpawnRopePiece(EntityDef* def, uint32_t segments, const ape::Matrix34& frame,
                           ape::world::ApeObj* endObject, ape::world::ApeObj* source,
                           const ape::Vec3& startOffset, const ape::Vec3& endOffset);
    // Cuts the rope at `segment` (kept two segments from either end): the
    // rope is hidden, two pieces are spawned in field_33C taking over the
    // segments on each side, the cut script 0x88F3C164 gets the cut frame,
    // the fade tween restarts and field_32C / field_330 are let go of; the
    // interaction ends (0x001F46D4).
    void CutRope(uint32_t segment);
    // Cuts the shown rope at the first segment that comes within
    // sqrt(maxDistSq) of the segment [from, to]; true when it was cut
    // (0x001F4DC0).
    bool CutRopeIfHit(float maxDistSq, const ape::Vec3& from, const ape::Vec3& to);
    // The same with Entity.TgtRange.CutRope.ColSizeSqr (0x001F4F38).
    // NOTE: reached through a function pointer; the caller is not known.
    void CutRopeAlong(const ape::Vec3& from, const ape::Vec3& to);
    // 0x1B0 where the user stands: the definition's offset (field_180) and
    // angles (field_190, radians) in the actor's frame, dropped onto the
    // ground below. NOTE: name from use.
    ape::Matrix34 userFrame{};
    // The frame shots leave from: the camera's forward axis with the world
    // up and their cross product, at the user's position raised by
    // Entity.TgtRange.FireOffset.y and moved by its x/z in the user's frame
    // pitched by the aim (0x001F02A8). Needs a user and the camera mode.
    ape::Matrix34 FireFrame() const;
    // Recomputes userFrame: placed in the actor's frame, then a ray from 2
    // units above it to 2 units below (collision filter 13) puts it on the
    // ground when it hits (0x001EF330).
    void UpdateUserFrame();
    // Sweeps the lock-on phantom (field 0x354) from `origin` along the unit
    // vector `direction` for Entity.TgtRange.RangeMax. The distance from
    // `origin` to the first contact not on the actor itself goes to
    // `distance`, and `hitTarget` is set once the sweep touches an entity
    // whose world object carries the target name field_348. Returns true when
    // anything was touched; the outputs are left alone otherwise (the caller
    // presets RangeMax and false) (0x001EEF20).
    bool SweepLockOn(const ape::Vec3& origin, const ape::Vec3& direction, float& distance, bool& hitTarget);
    // Starts script field_390[2] for the user (its "this"), unless the
    // user's prop 0x366FD481 already exists (0x001F0694).
    void StartUserPropScript();
    // The rope segment closest to [from, to] within sqrt(maxDistSq), or -1
    // (the shared loop of the two above).
    int FindRopeSegmentNear(float maxDistSq, const ape::Vec3& from, const ape::Vec3& to);
    // 0x348 names[3]: the instance name (world object +0xCC) of the target
    // the lock-on test reports; the mega knight fight sets it on its ropes.
    uint32_t field_348 = 0;
    // @func 0x001EBDE4 TweenActor::SetTargetName
    void SetTargetName(uint32_t name) { field_348 = name; }
    hud::HudObject* reticleHud = nullptr;     // 0x34C HUD element names[8]
    uint32_t field_390[4] = {};               // 0x390 names[4..7] (0x398 defaults to 0xF0223814)
    // 0x3B4 material 0x9F2A3C90 of the first reticle part (its UV offsets
    // are reset to Entity.TgtRange.MatOffset when the parts are shown).
    agl::AglMaterial* reticleMaterial = nullptr;
    float field_3B8 = 0.0f;                   // 0x3B8 time into the draw when it was let go
    float chargeTime = 0.0f;                  // 0x3BC description field_108
    float field_3C0 = 0.0f;                   // 0x3C0 rumble strength when the draw was let go (fades in state 4)
    float field_3C4 = 0.0f;                   // 0x3C4 field of view to ease back from
    float field_3D0 = 0.0f;                   // 0x3D0 description field_110
    // Shows or hides the four reticle parts; shown, the material's UV
    // offsets restart at Entity.TgtRange.MatOffset (0x001EFA5C).
    void SetReticlePartsVisible(bool visible);
    // Plays the reticle HUD's intro (show) or outro, at a speed matching the
    // charge time, with its intro/outro scripts when tweenFlags bit 26 is
    // set; tweenFlags bit 19 records it. Without `force` nothing is played
    // when it is already in that state. The reticle parts are hidden either
    // way (0x001EFB30).
    void ShowReticleHud(bool show, bool force);
    // Shows the HUD element (timed or not, `flag` handed on) or hides it
    // (its outro; `hideObject` also hides its scene object at once), unless
    // tweenFlags bit 26 keeps it away (0x001EF980).
    void ShowHud(bool show, bool timedOrHideObject, bool flag);
    hud::HudObject* hudElement = nullptr;     // 0x350
    ape::ApeTArray<OwnedPair> field_280;      // 0x280
    Entity* field_32C = nullptr;              // 0x32C an owned entity (also listed in field_280)
    Entity* field_330 = nullptr;              // 0x330
    Entity* field_334 = nullptr;              // 0x334
    Entity* field_338 = nullptr;              // 0x338
    Entity* field_33C[2] = {};                // 0x33C
    IntTween tween_36C;                       // 0x36C
    ape::ApeTArray<ape::world::ApeObj*> reticleParts;   // 0x3A0 parts 0x2C33A9C1..C4 of the reticle HUD

    // -- the range's state machine (layer 0; sly/entity/TweenActorStates.cpp) --
    enum RangeState : int {
        kTween_Idle = 0,         // waiting for a user
        kTween_Attach = 1,       // the user steps up, the camera comes in
        kTween_Aim = 2,
        kTween_Draw = 3,         // fire held: drawing
        kTween_Rearm = 4,        // back to aiming (draw relaxed, shot done or failed)
        kTween_Hold = 5,         // full draw held
        kTween_Shoot = 6,
        kTween_CameraPause = 8,  // after a missed flight
        kTween_Flight = 9,       // the player steers the arrow
        kTween_Finish = 10,      // the session ends
    };
    // Slot 9: enter/exit and update messages of the states (0x001F08C0).
    bool OnMessage(const Message& message) override;
    // Per-state data (the console's layer-0 state data block).
    struct RangeStateData {
        ApproachFloat aimPitch;          // +0x00 states 3-5: eased pitch of the user's bones
        float savedMeter = 0.0f;         // +0x0C state 3: the user's power meter when drawing began
        float savedMeterRate = 0.0f;     // +0x10 state 3: its recharge rate (zero while drawing)
        bool propShown = false;          // +0x00 state 1 (byte): the arrow prop script started
    } stateData;
    void OnStateChange();
    void UpdateRangeHousekeeping(float dt);
    bool UpdateRangeState(float dt);
    bool UpdateRangeCommon(float dt);
    bool UpdateAttach();
    bool UpdateDraw(float dt);
    bool UpdateRearm(float dt);
    bool UpdateHold(float dt);
    bool UpdateShoot();
    bool UpdateCameraPause(float dt);
    void LaunchFlightArrow();
    bool UpdateFlight(float dt);
    bool LandArrow();
    bool UpdateFinish();
    void StringRopeToArrow(PhysicalEntity& arrow);
    void FailShot();
    void ResetFov();
    float RestingFov() const;
    bool FireHeld() const;
    void PlayUserClip(uint32_t clip, float speed, float blend, bool loop);
    bool UserClipDone() const;
    components::AnimComponent* UserAnim() const;
    GamePlayer& UserPlayer() const;
    static void SetScriptMatrix(ape::ApeAnimScriptInstance* script, uint32_t var, const ape::Matrix34& value);
};

// Safe (vtable 0x00B18038, 0x270 bytes; destructor 0x00756CD4; the
// "SafeA_*" animations): a combination safe. The user turns its three dials
// one after another, each with a control drawn at random (left stick, right
// stick, tilt), to 0 within the definition's tolerance before the time runs
// out. The safe then opens (state 2) and spawns its reward.
class Safe : public ActorEntity {
public:
    // Random dial positions, the parts and sounds of the definition, closed,
    // and the instance's anim script started (0x001E5CD8).
    explicit Safe(const objects::SafeInstanceDesc& desc);
    ~Safe() override;
    bool Release(bool kill) override;                 // slot 10
    // The user starts cracking: the safe camera (a fixed view behind the
    // definition's camera offset) takes over, the user hides, the timer
    // starts and the first dial's control is drawn (state 1).
    bool InteractionBegin(Entity* user) override;     // slot 62
    // Leaves the safe camera and shows the user again.
    void InteractionCancel() override;                // slot 63
    // Offers interaction kind 1 again.
    void InteractionEnd(bool completed) override;     // slot 64

    // The controls a dial can be turned with.
    enum Control : int32_t {
        kControl_LeftStick  = 0,
        kControl_RightStick = 1,
        kControl_Tilt       = 2,
    };
    // Back to state 0, closed, with a new combination; the marks and the HUD
    // go away. `failed` (the time ran out) also plays the fail sound and
    // lets the user go (0x001E5398).
    void Reset(bool failed);
    // Picks the definition's dial, highlight and solved objects out of the
    // tree under `object` (0x001E57E8).
    void FindParts(ape::world::ApeObj* object);
    // New random dial positions, shown at once (0x001E70D0).
    void Scramble();
    // The HUD prompt of the current control (0x001E77C8).
    void UpdatePrompt();
    // Turns dial `index` to `angle` degrees about +Z, keeping its position.
    void PoseDial(int index, float angle);
    // Slot 4: while a user cracks the safe (interaction state 2): state 0
    // keeps the dials spinning, state 1 runs the timer and the active dial,
    // state 2 opens the safe after SafeDef::openDelay. The shown dial angles
    // always ease toward their targets.
    bool Update(float dt) override;
    // Turns `target` by the input of the user's pad for the current control
    // (0x001E7588).
    void ReadInput(float& target);
    // Spawns the definition's reward at the reward offset of the safe object.
    void SpawnReward();
    // Draws the next dial's control out of the bag (-1 once it is empty).
    int32_t DrawControl();
    // The cracking state (1) of Update; false once the time ran out.
    bool UpdateCracking(float dt);
    // Per-frame callback queued by Update while a user cracks the safe: the
    // safe camera follows the safe and the on-screen pad follows the tilt.
    void UpdateViewAndTilt();

    ape::ApeTArray<int32_t> controlBag{3, nullptr, true};   // 0x1A8 controls not drawn yet
    ape::world::ApeObj* dials[3] = {};        // 0x1BC
    ape::world::ApeObj* highlights[3] = {};   // 0x1C8 shown while the dial is turned
    ape::world::ApeObj* solvedMarks[3] = {};  // 0x1D4 shown once the dial is solved
    ape::world::ApeObj* openObject = nullptr; // 0x1E0
    float dialAngle[3] = {};                  // 0x1E4 shown angle (eases to dialTarget)
    float dialTarget[3] = {};                 // 0x1F0 angle the input turned the dial to
    float dialStart[3] = {};                  // 0x1FC angle the dial was scrambled to
    float rewardOffset[3] = {};               // 0x210 placement value
    uint32_t rewardDefName = 0;               // 0x220 placement value
    float timeLeft = 0.0f;                    // 0x224
    ape::ApeAnimScriptInstance* script = nullptr;   // 0x228 owned
    int32_t activeDial = -1;                  // 0x22C dial being turned, -1 for none
    int32_t control = kControl_LeftStick;     // 0x230 Control of the active dial
    bool promptPending = false;               // 0x234 the prompt text must be set
    bool promptShown = false;                 // 0x235
    camera::CameraMode* cameraMode = nullptr; // 0x238
    hud::HudObject* timerHud = nullptr;       // 0x23C SafeDef::timerHudName
    hud::HudObject* promptHud = nullptr;      // 0x240 SafeDef::promptHudName
    hud::HudObject* tiltHud = nullptr;        // 0x244 HUD element 0x569F957F
    audio::SoundName* failSound = nullptr;    // 0x248
    audio::SoundName* openSound = nullptr;    // 0x24C
    audio::SoundName* tickSounds[3] = {};     // 0x250
    audio::SoundName* solvedSounds[3] = {};   // 0x25C

private:
    const SafeDef* Def() const { return static_cast<const SafeDef*>(def); }
};

} // namespace entity
} // namespace sly

// openTIT - Entity classes built from a definition's collision object.
//
// The definitions here all parse a "colObjName" and "targetingFlags"
// attribute and keep a reference to the collision shape they build from it;
// their entities create a rigid body from that shape. Class names are
// descriptive (the original names are not known).
#pragma once

#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/AudioSystem.h"
#include "ape/memory/ApeTArray.h"

#include <vector>

namespace ape::world { class ApeObj; class ApeSplineDef; }

namespace ape::xml { class XmlElement; }
namespace agl { class AglMaterial; }
namespace sly::hud { class HudObject; }
namespace sly::components { class WeaponComponent; }
namespace sly::objects { struct RigidPropInstanceDesc; struct AlterEgoInstanceDesc; struct TargetableCInstanceDesc; struct TargetableBInstanceDesc; struct TargetableCLinkedInstanceDesc; struct TargetableAInstanceDesc; struct CompoundEntityInstanceDesc; struct ChainInstanceDesc; struct InstanceDescB16088; }

namespace sly {
namespace entity {

// Releases a Havok shape reference held by a definition (0x007D4EA8).
void ReleaseCollisionShape(void* shape);

// Damage taken and push applied per hit category (0 = none) by the rigid
// body entities (block of 0x28 bytes in their definitions, at +0xC4 or
// +0xC8). NOTE: filled by the definition parsers (not ported).
struct PropDamageSettings {
    float impactScale = 0.0f;          // +0x00 category 1 damage
    float impactPush = 0.0f;           // +0x04 category 1 push
    float blastScale = 0.0f;           // +0x08 category 2 damage
    float blastPush = 0.0f;            // +0x0C category 2 push
    float collisionScale = 0.0f;       // +0x10 category 0, per unit of speed
    float collisionThreshold = 0.0f;   // +0x14 speed below which nothing happens
    float collisionMax = 0.0f;         // +0x18
    float environmentScale = 0.0f;     // +0x1C category 3 damage
    float environmentPush = 0.0f;      // +0x20 category 3 push
    float projectileScale = 0.0f;      // +0x24 category 4 damage

    // Some hit category can hurt.
    bool CanHurt() const
    {
        return collisionScale != 0.0f || impactScale != 0.0f || blastScale != 0.0f ||
               environmentScale != 0.0f || projectileScale != 0.0f;
    }
};

// Hit reactions shared by the rigid body entities: the hit is taken
// (ScriptedEntity::ReceiveHit), `body` (may be null) is pushed and `self`
// hurt by the category's settings.
namespace propdamage {
void Collision(ScriptedEntity& self, const PropDamageSettings& settings, EntityHitRecord& hit);
void Impact(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit);
// The reactions of Impact and Blast without the ReceiveHit check.
void ApplyImpact(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit);
void ApplyBlast(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit,
                bool positiveOnly);
// `positiveOnly`: hurt only when the computed damage is positive
// (otherwise whenever the scale is).
void Blast(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit,
           bool positiveOnly);
void Environment(ScriptedEntity& self, void* body, const PropDamageSettings& settings, EntityHitRecord& hit);
void Projectile(ScriptedEntity& self, const PropDamageSettings& settings, EntityHitRecord& hit, uint32_t type);
// Records whether a hit killed the entity in its flags.
void SetFatal(EntityHitRecord& hit, bool alive);
} // namespace propdamage

// The running minigame hears that one of its figures was hit (0x001882F8).
void MinigameFlagFigureHit();

// Base of the scripted entities that own one Havok rigid body built from
// their definition's collision object (RigidProp, CompoundEntity,
// AlterEgoEntity, TargetableA/B). Each class has its own copy of the
// virtual overrides on the console; the shared parts are the helpers here.
class RigidBodyEntity : public ScriptedEntity, public EntityInterface17C, public EntityInterface180 {
public:
    using ScriptedEntity::ScriptedEntity;
    // Moves a body to `transform`; when its position changed the bodies
    // linked to it wake up.
    static void MoveBody(void* body, const ape::Matrix34& transform);
    // Interaction kinds 0 and 4 of the props that can be picked up: kind 0
    // needs some damage reaction and refuses `refused`; other kinds fail.
    // NOTE: the console also multiplies the caller's score by 5 for kind 0.
    bool CanBePickedUp(Entity* other, int kind, const PropDamageSettings& settings, const Entity* refused,
                       float* priority = nullptr);
    // Sets a body's linear velocity unless it is keyframed or fixed or out of the world.
    static void SetBodyVelocity(void* body, const ape::Vec3& velocity);
    // Slot 35: linear velocity of the body (zero without one).
    ape::Vec3 GetVelocity() override { return { 0.0f, 0.0f, 0.0f, 0.0f }; }
    // Slot 71: centre of mass of the body.
    ape::Vec3 GetAimPoint() override { return Position(); }
    // Slot 82: some hit category can hurt the entity.
    bool CanBeDamaged() const override { return false; }
    // Slot 89: damage scale of projectiles.
    float ProjectileDamageScale() const override { return 0.0f; }

    void* rigidBody = nullptr;           // 0x184 Havok rigid body

protected:
    // A body is being deleted: the entity stops listening to its contacts.
    void StopListeningTo(void* body);
    // Takes the body out of the world and drops it (and `action`, if any).
    void ReleaseBody(void* action);
    ape::Vec3 BodyVelocity() const;

    ape::Vec3 BodyMassCenter() const;
    // The hit reactions with this entity's body (see propdamage).
    void HitCollision(const PropDamageSettings& settings, EntityHitRecord& hit)
    { propdamage::Collision(*this, settings, hit); }
    void HitImpact(const PropDamageSettings& settings, EntityHitRecord& hit)
    { propdamage::Impact(*this, rigidBody, settings, hit); }
    void HitBlast(const PropDamageSettings& settings, EntityHitRecord& hit, bool positiveOnly)
    { propdamage::Blast(*this, rigidBody, settings, hit, positiveOnly); }
    void HitEnvironment(const PropDamageSettings& settings, EntityHitRecord& hit)
    { propdamage::Environment(*this, rigidBody, settings, hit); }
    void HitProjectile(const PropDamageSettings& settings, EntityHitRecord& hit, uint32_t type)
    { propdamage::Projectile(*this, settings, hit, type); }
};

// Description of RigidPropDef (scripted description + 0x60 bytes).
struct RigidPropDefDesc : ScriptedEntityDefDesc {
    using ScriptedEntityDefDesc::ScriptedEntityDefDesc;
    // The scripted attributes, then the prop's own; another rigid prop
    // definition as `parent` supplies the defaults (0x001668B4).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    const char* bodyName = "";        // +0x7C "colObjName"
    float mass = -1.0f;               // +0x80 attribute 0x0023FEF4 (0: fixed)
    float friction = -1.0f;           // +0x84 attribute 0xD9BA76FA
    float restitution = -1.0f;        // +0x88 attribute 0x5AF2884A
    float field_8C = -1.0f;           // +0x8C attribute 0x43B894DB
    PropDamageSettings damage;        // +0x90 attributes 0x824F3B6F .. 0x86D97BF8
    uint32_t field_B8[5] = {};        // +0xB8 hash attributes 0x3A1D39EC, 0x184052F5, 0x3A19AD9D, 0x08F05365, 0x098591A0
    uint8_t targetingFlags[6] = { 1, 1, 1, 1, 1, 1 };   // +0xD0 "targetingFlags"
    uint32_t partnerDefName = 0;      // +0xD8 attribute 0x7571DC63
};

// Definition of RigidProp (vtable 0x00B14360, 0x120 bytes, class bit 0x80).
class RigidPropDef : public ScriptedEntityDef {
public:
    // Copies the description and takes the level body named by it as the
    // template of its props' bodies (0x001664C8).
    explicit RigidPropDef(const RigidPropDefDesc& desc);
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    // Slot 7 (0x00167D18).
    Entity* Spawn(EntityPlacement* placement) override;
    ~RigidPropDef() override;
    float field_C0 = -1.0f;            // 0xC0
    PropDamageSettings damage;         // 0xC4
    uint32_t field_EC[5] = {};         // 0xEC NOTE: hashes, meaning unknown
    uint8_t targetingFlags[6] = {};    // 0x104 ("targetingFlags", one per interaction kind)
    void* collisionShape = nullptr;    // 0x10C
    // 0x110 definition of the props this one reacts to when they bump
    // into each other (see RigidProp::partner).
    uint32_t partnerDefName = 0;
};
// Definition factory of the rigid props (0x00167080).
EntityDef* CreateRigidPropDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent);

// A physics prop (vtable 0x00B143A8 + 0x00B14540/0x00B14568, 0x1E0 bytes;
// constructor 0x001676F8 builds its rigid body from the definition's shape).
class RigidProp : public RigidBodyEntity {
public:
    // Prop states (+0x18C, slot 99). NOTE: names from the transitions.
    enum PropState : int32_t {
        kProp_None = 0,
        kProp_Dynamic = 1,      // the body is in the physics world
        kProp_Removed = 4,      // states 2-4: the body left the world
        kProp_Destroyed = 7,    // health ran out
    };

    // 0x001676F8: the body is cloned from the definition's template and made
    // dynamic, the props join listener groups 0xABB250AE and 0x8A4EAD63.
    explicit RigidProp(const objects::RigidPropInstanceDesc& desc);
    ~RigidProp() override;
    bool Release(bool kill) override;                         // slot 10
    // +0x17C slot 5 (primary slot 94): a new contact. A prop of the partner
    // definition is remembered; a hard sideways hit against something that is
    // not an entity counts as a bump.
    void Interface17CSlot5(const void* event) override;
    void SetFlag80(bool on, int part = -1) override;                         // slot 23
    void HandleMessage(const EntityMessage& msg) override;    // slot 43
    // Slot 12: also turns the pivot of the world object 0x45A6A51A by `spin`.
    // NOTE: the object's name is unknown.
    void UpdateTransform(float dt) override;
    // Slot 21: the body follows the new transform.
    void SetTransform(const ape::Matrix34& m) override;
    void SetVelocity(const ape::Vec3& velocity) override;    // slot 34
    ape::Vec3 GetVelocity() override;
    ape::Vec3 GetAimPoint() override;
    bool CanBeDamaged() const override;
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    bool Damage(float amount, Entity* source, uint32_t type) override;   // slot 88
    float ProjectileDamageScale() const override;
    // Slot 76: only in the dynamic or destroyed states.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    // Slot 99: moves the body in or out of the physics world (0x00167570).
    virtual void SetPropState(int32_t state, uint32_t arg);
    // Slot 5: keeps the body awake, then by prop state: dynamic props play
    // the bump script, pay out a partner bump (the partner's score, the
    // prop pushed 80 away from it), leave after RigidPropDef::field_C0
    // seconds or when the body fell out of the world, and follow the body;
    // the removal states step 2 -> 1 and 3 -> 2, 5 -> 6 ends the update,
    // a destroyed prop with no health left goes to 3 (0x001693D0).
    bool PostUpdate(float dt) override;

    void* bodyAction = nullptr;          // 0x188 NOTE: added to the world with the body
    int32_t propState = kProp_None;      // 0x18C PropState
    float stateTime = 0.0f;              // 0x190 seconds of post-updates (cleared when the body enters the world)
    float dynamicTime = 0.0f;            // 0x194 seconds in the dynamic state (against RigidPropDef::field_C0)
    Entity* interactor = nullptr;        // 0x198 NOTE: refused as interaction partner of kind 0
    uint32_t collisionGroup = 0;         // 0x19C
    ape::Vec4 spin{ 0.0f, 0.0f, 0.0f, 1.0f };   // 0x1B0 quaternion applied to the 0x45A6A51A object's pivot
    uint8_t field_1C0 = 0;               // 0x1C0 bumped (cleared when the body leaves the world)
    uint8_t field_1C1 = 0;               // 0x1C1 met a partner
    uint32_t pickups = 0;                // 0x1C4 NOTE: pick-ups collected (Spark Runner bonus at 4)
    Entity* partner = nullptr;           // 0x1C8 prop of the partner definition it bumped into
    float field_1CC = 0.0f;              // 0x1CC counts down at 2 per second
    uint32_t score = 0;                  // 0x1D0 points (Spark Runner ball)
    // Both answer with the definition's targeting flag for the kind.
    uint32_t InteractionOffer(int kind, Entity* other) override;
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    const RigidPropDef* Def() const { return static_cast<const RigidPropDef*>(def); }
    // Slot 36: the rigid body (see NOTES: the slot hands out the physics body).
    ape::world::ApeObj* GetRenderObject() override;
    // Slot 72: field_1A0. NOTE: the slot name comes from the characters.
    ape::Vec3 GetUpVector() override;
    // Slot 95: empty. NOTE: no caller known.
    virtual void Slot95();
    // Empty overrides of the +0x17C interface's slots 6/7 (primary slots 97/96).
    void Interface17CSlot6(const void*) override;
    void Interface17CSlot7() override;
    // Primary slot 98 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;

    ape::Vec3 field_1A0{};               // 0x1A0 returned by slot 72
};

// Description of AlterEgoDef (scripted description + 0x64 bytes; class
// defaults of the inline constructor 0x0074DC64).
struct AlterEgoDefDesc : ScriptedEntityDefDesc {
    AlterEgoDefDesc(uint32_t bits, const EntityDefDesc& loader);
    // The scripted attributes, then the alter ego's own; another alter ego
    // definition as `parent` supplies the defaults (0x001763F0).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    const char* bodyName = "";        // +0x7C "colObjName"
    float mass = -1.0f;               // +0x80 attribute 0x0023FEF4 (0 or less: fixed)
    float friction = -1.0f;           // +0x84 attribute 0xD9BA76FA
    float restitution = -1.0f;        // +0x88 attribute 0x5AF2884A
    float linearDamping = -1.0f;      // +0x8C attribute 0xA1FDE21D
    float angularDamping = -1.0f;     // +0x90 attribute 0x8933D0E0
    float field_94 = 1.0f;            // +0x94 attribute 0xCEDD379A
    float field_98 = -1.0f;           // +0x98 attribute 0x43B894DB
    PropDamageSettings damage;        // +0x9C attributes 0x824F3B6F .. 0x86D97BF8
    float field_C4 = 0.0f;            // +0xC4 attribute 0x07EC64FF
    uint8_t targetingFlags[6] = { 1, 1, 1, 1, 1, 1 };   // +0xC8 "targetingFlags"
    // +0xCC bits 10-15: flags 0xBA6158CD, 0xB0D191A7, 0x7A3FBFFB, 0xAB0BE3ED,
    // 0xB5D9033C, 0x9EB9A73D (AlterEgoDef::deathFlags bits 26-31).
    uint32_t flagBits = 0;
    uint32_t scriptB = 0;             // +0xD0 attribute 0xDD79D113 (script of +0x1A4)
    uint32_t scriptA = 0;             // +0xD4 attribute 0x8D14DBDF (script of +0x1A0)
    float angleMin = -45.0f;          // +0xD8 attribute 0x28672FC6, radians (degrees in the file)
    float angleMax = 45.0f;           // +0xDC attribute 0xBBC90058, radians (degrees in the file)
};

// Definition of AlterEgoEntity (vtable 0x00B14918, 0x120 bytes, class bit 0x800).
class AlterEgoDef : public ScriptedEntityDef {
public:
    // Copies the description and clones the level body it names as the
    // template of its entities' bodies (0x00175DB0).
    explicit AlterEgoDef(const AlterEgoDefDesc& desc);
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    // Slot 7 (0x00177AD0).
    Entity* Spawn(EntityPlacement* placement) override;
    ~AlterEgoDef() override;
    float field_C0 = 1.0f;             // 0xC0
    float field_C4 = 0.0f;             // 0xC4 NOTE: positive values refuse interactions of kind 4
    PropDamageSettings damage;         // 0xC8
    float field_F0 = 0.0f;             // 0xF0
    uint8_t targetingFlags[6] = {};    // 0xF4
    void* collisionShape = nullptr;    // 0xFC
    // Bit 29: dies landing hard on static geometry; bit 30: dies touching a
    // player-side entity (type bits 3 or 74); bit 31: cannot be picked up.
    uint32_t deathFlags = 0;           // 0x100
    uint32_t scriptB = 0;              // 0x104 played into +0x1A4 when an entity is built
    uint32_t scriptA = 0;              // 0x108 played into +0x1A0
    float angleMin = 0.0f;             // 0x10C radians
    float angleMax = 0.0f;             // 0x110 radians
};
// Definition factory of the alter egos (0x00176CC0).
EntityDef* CreateAlterEgoDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent);
// Factory of the Bentley alter ego definition (element 0xA7CFB837, 0x0016ADC4).
EntityDef* CreateAlterEgoBentleyDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                    const EntityDefDesc& loader, const EntityDef* parent);

// Entity of AlterEgoDef (vtable 0x00B14968 + 0x00B14B00/0x00B14B28, 0x1C0 bytes;
// constructor 0x001774D8). Registered in entity list B while alive.
// NOTE: named after the "AlterEgoBit"/"AlterEgoMegabit" names its methods use.
class AlterEgoEntity : public RigidBodyEntity {
public:
    // 0x001774D8: the body is cloned from the definition's template; a
    // placement mass makes it dynamic (positive) or fixed (zero) and a
    // placement gravity factor below the float maximum applies.
    explicit AlterEgoEntity(const objects::AlterEgoInstanceDesc& desc);
    // Slot 37: a contact on the entity's own body names its object (no bone).
    ape::world::ApeObj* ObjectForCollidable(const void* collidable, int32_t* bone) override;
    ~AlterEgoEntity() override;
    // Sends an event to both anim scripts (0x0017A178).
    void SendScriptEvent(uint32_t event);
    // Replace the anim script in +0x1A0 / +0x1A4 with the director script
    // `scriptName` of the default library (none when it does not exist); the
    // scripts stay when they finish (0x00177078 / 0x001771DC).
    void PlayScript1A0(uint32_t scriptName);
    void PlayScript1A4(uint32_t scriptName);
    // Whether the script of the running instance `script` handles the
    // event `eventName` (0x0017A2C8).
    bool ScriptHasEvent(uint32_t eventName, const void* script) const;
    bool Release(bool kill) override;                 // slot 10
    void SetFlag80(bool on, int part = -1) override;                 // slot 23
    // Slot 99: 1 puts the body into the world, 4 takes it out (0x0017734C).
    virtual void SetAlterState(int32_t state);
    // Slots 27/28: gravity factor of the body while the physics world runs.
    float GetGravityFactor() override;
    void Detached(float gravityFactor) override;
    // Slot 21: the body follows the new transform while in the world.
    void SetTransform(const ape::Matrix34& m) override;
    void SetVelocity(const ape::Vec3& velocity) override;    // slot 34
    ape::Vec3 GetVelocity() override;                 // slot 35
    ape::Vec3 GetAimPoint() override;                 // slot 71
    // Physics impacts can kill outright (see AlterEgoDef::deathFlags).
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    // Slot 88 (0x00179460): the scripted damage. An alter ego of definition
    // 0xAA3315A3 killed by the Bentley ship (type bit 10) drops a pickup at
    // a free spot near it that the camera sees ("AlterEgoBit" for ship part
    // levels 2-6, "AlterEgoMegabit" below); any other death fades it out
    // (alterFlags bit 15). True while health is left.
    bool Damage(float amount, Entity* source, uint32_t type) override;
    float ProjectileDamageScale() const override;     // slot 89
    // Slot 76: only in alter state 1; kind 4 needs a body with mass.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    const AlterEgoDef* Def() const { return static_cast<const AlterEgoDef*>(def); }

    // Slot 5: the flash clock, then by alter state: 1/2 (alive) run the
    // screen events and the lifetime (state 2 keeps the body still), 3
    // fades out, 4 stops the update. The body's transform becomes the
    // entity's.
    bool PostUpdate(float dt) override;
    // Sends the anim scripts the events of the alter ego's place relative
    // to the nearer player (0x0017A3F0).
    void UpdateScreenEvents();
    // The nearer player is in sight of the alter ego (0x0017A1E0).
    bool CanSeeNearerPlayer();
    int32_t alterState = 0;              // 0x188
    float stateTime = 0.0f;              // 0x18C seconds since states 1 and 3 began
    float flashTime = 0.0f;              // 0x190
    Entity* refusedPartner = nullptr;    // 0x194 NOTE: refused for interactions of kind 0
    uint32_t collisionGroup = 0;         // 0x198
    uint32_t field_19C = 0;              // 0x19C bit 31 cleared by the constructor
    void* animScript1A0 = nullptr;       // 0x1A0
    void* animScript1A4 = nullptr;       // 0x1A4
    uint32_t field_1A8 = 0;              // 0x1A8 description +0x100
    uint32_t field_1AC = 0;              // 0x1AC description +0x104
    bool flashVisible = false;           // 0x1B0 object visibility before the flash pass
    bool flashing = false;               // 0x1B1
    uint8_t flashFade[4] = {};           // 0x1B2 fade record
    uint32_t alterFlags = 0;             // 0x1B4 bit 15: fade out on the next update
    // Slot 14: while alive and flashing, blinks four times a second.
    void UpdateFade() override;
    // Slot 36: the rigid body.
    ape::world::ApeObj* GetRenderObject() override;
    // Slot 95: empty. NOTE: no caller known.
    virtual void Slot95();
    // +0x17C slot 5 (primary slot 94): a new contact of the body. Against
    // another collision group (and neither side on layer 5) it becomes
    // physics impact hits (category 0) for this entity and for the other
    // body's entity (unless that is a character; type bit 7 refuses the
    // contact); deathFlags bit 28 marks a landing on fixed or keyframed
    // ground within 60 degrees of up (field_19C bit 31) (0x0017C088).
    void Interface17CSlot5(const void* event) override;
    // Empty overrides of the +0x17C interface's slots 6/7 (primary slots 97/96).
    void Interface17CSlot6(const void*) override;
    void Interface17CSlot7() override;
    // Primary slot 98 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;

private:
    // Parts of Update.
    void UpdateParts(float dt);
    void ShowHitIndicator();
    void TakeDamageLevelLoss();
    void EnsureAnimController();
    // State 6 with the body off screen: hurt, rewind (false: the update ends here).
    bool HandleOffScreen(float dt, bool& result);
    void RamTouchedBodies();
    // Right stick: aim (and face) left or right; true while aiming.
    bool UpdateAim(const ape::Vec3& aim);
    void PlayMoveAnim(const ape::Vec3& stick, bool aiming);
    void MoveScreenPos(const ape::Vec3& stick, float dt);
    void ClampScreenPos();
    void FlyToScreenPos(float dt);
    // Where screenPos meets the z = 0 plane seen from the game camera; false
    // while the camera is below kMinCameraHeight.
    bool ProjectScreenPos(ape::Vec3& out) const;
    // PostUpdate parts.
    void AimFirePoint(components::WeaponComponent& weapon);
    void PostUpdateFinished();
    void PostUpdateRewind();
    void PostUpdateStart();
    void PostUpdateSpawn(const ape::Vec3& onPlane);
    void PostUpdatePlay(float dt);
    void PlaceBodyAtStart();
    void CreateBody();
    void FinishBodySetUp();
    void FindPlayerIndex();
};

// Definition of the Bentley alter ego entity (vtable 0x00B14590, 0x110
// bytes; spawns 0x0016BF00, whose code uses "AlterEgo_Bentley").
// Description of AlterEgoBentleyDef (class bit 0x400).
struct AlterEgoBentleyDefDesc : ScriptedEntityDefDesc {
    explicit AlterEgoBentleyDefDesc(const EntityDefDesc& loader);
    // The scripted attributes, then the Bentley's own; another Bentley
    // definition as `parent` supplies the defaults. Definition flag 0 is
    // always set (0x0016A828).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    const char* bodyName = "";        // +0x7C "colObjName"
    float mass = -1.0f;               // +0x80 attribute 0x0023FEF4 (not used by the constructor)
    float friction = -1.0f;           // +0x84 attribute 0xD9BA76FA
    float restitution = -1.0f;        // +0x88 attribute 0x5AF2884A
    float field_8C = -1.0f;           // +0x8C attribute 0x43B894DB
    PropDamageSettings damage;        // +0x90 attributes 0x824F3B6F .. 0x86D97BF8
    float field_B8 = 100.0f;          // +0xB8 NOTE: not parsed
    uint32_t field_BC = 0;            // +0xBC attribute 0x3A15BFAB (hash)
};

class AlterEgoBentleyDef : public ScriptedEntityDef {
public:
    // Copies the description and builds the template body (0x0016A448).
    explicit AlterEgoBentleyDef(const AlterEgoBentleyDefDesc& desc);
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    ~AlterEgoBentleyDef() override;
    // Slot 8 (0x0016C9EC): a CompoundEntity (type bit 0x400) from the
    // placement, spawned with its skin component at level 0.
    Entity* Spawn(EntityPlacement* placement) override;
    float field_C0 = -1.0f;            // 0xC0 attribute 0x43B894DB
    PropDamageSettings damage;         // 0xC4
    uint32_t field_F0 = 0;             // 0xF0 attribute 0x3A15BFAB (hash)
    void* collisionShape = nullptr;    // 0xF4
    ape::Vec3 field_100{};             // 0x100 zero
};

// Definitions with a collision object and targeting flags whose entities are
// not identified yet (vtables 0x00B14B50 / 0x00B14D98 / 0x00B18B00).
// Description of TargetableDefA (class bit 0x100).
struct TargetableDefADesc : ScriptedEntityDefDesc {
    explicit TargetableDefADesc(const EntityDefDesc& loader);
    // The scripted attributes, then the target's own; another TargetableDefA
    // as `parent` supplies the defaults. Definition flag 0 is always set
    // (0x0017CD54).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    const char* bodyName = "";        // +0x7C "colObjName"
    float mass = -1.0f;               // +0x80 attribute 0x0023FEF4 (0: fixed)
    float friction = -1.0f;           // +0x84 attribute 0xD9BA76FA
    float restitution = -1.0f;        // +0x88 attribute 0x5AF2884A
    float field_8C = -1.0f;           // +0x8C attribute 0x43B894DB
    PropDamageSettings damage;        // +0x90 attributes 0x824F3B6F .. 0x86D97BF8
    float field_B8 = 1.0f;            // +0xB8 attribute 0xCEDD379A
    float field_BC = 0.0f;            // +0xBC attribute 0x04B70827
    float field_C0 = 0.5f;            // +0xC0 attribute 0x001FE6E0
    float field_C4 = 0.5f;            // +0xC4 attribute 0x94E315E2
    float field_C8 = 0.0f;            // +0xC8 attribute 0x7D4D7117
    float field_CC = 0.0f;            // +0xCC attribute 0x53CAD6F8
    uint32_t field_D0 = 0;            // +0xD0 attribute 0x6C3F4814 (hash)
    float field_D4 = 0.0f;            // +0xD4 attribute 0xD1A77009
    bool field_D8 = false;            // +0xD8 attribute 0x07248538
    uint32_t field_DC = 0;            // +0xDC attribute 0x7DFA87B7 (hash)
    uint32_t field_E0 = 0;            // +0xE0 attribute 0xD49CCAAE (hash)
    bool field_E4 = false;            // +0xE4 attribute 0xB8A0F299
    uint8_t targetingFlags[6] = { 1, 0, 0, 0, 0, 0 };   // +0xE5 "targetingFlags"
};

class TargetableDefA : public ScriptedEntityDef {
public:
    // Copies the description and builds the template body (0x0017C918).
    explicit TargetableDefA(const TargetableDefADesc& desc);
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    ~TargetableDefA() override;
    // Slot 7: a TargetableA for the placement (0x0017ED58).
    Entity* Spawn(EntityPlacement* placement) override;
    float field_C0 = -1.0f;            // 0xC0
    PropDamageSettings damage;         // 0xC4
    float field_EC = 1.0f;             // 0xEC
    float field_F0 = 0.0f;             // 0xF0
    float field_F4 = 0.5f;             // 0xF4
    float field_F8 = 0.5f;             // 0xF8
    float field_FC = 0.0f;             // 0xFC
    float field_100 = 0.0f;            // 0x100
    uint32_t field_104 = 0;            // 0x104 (hash)
    float field_108 = 0.0f;            // 0x108
    bool field_10C = false;            // 0x10C
    uint32_t field_110 = 0;            // 0x110 (hash)
    uint32_t field_114 = 0;            // 0x114 (hash)
    bool field_118 = false;            // 0x118
    uint8_t targetingFlags[6] = {};    // 0x119
    void* collisionShape = nullptr;    // 0x120
};
// Factory of TargetableDefA (element 0x71FE40F4, 0x0017D640).
EntityDef* CreateTargetableDefA(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent);

// One child element 0x523827DF of a TargetableDefB: how a target of the
// named template stacks on this one. Stacked targets point at theirs
// (+0x26C).
struct TargetStackInfo {
    char name[32] = {};      // +0x00 the template attribute as text
    uint32_t templateName = 0;   // +0x20 attribute 0x0024728B
    uint32_t field_24 = 0;   // +0x24 attribute 0x00255BF3 (hash)
    uint32_t field_28 = 0;   // +0x28 attribute 0x7A30D7E3 (hash)
    float spinRate = 0.0f;   // +0x2C attribute 0x5B9EF532 NOTE: advances TargetableB +0x290 per second
    uint32_t field_30 = 0;   // +0x30 attribute 0xF08EF516 (hash)
    bool field_34 = false;   // +0x34 attribute 0x716F7D47
    bool shieldsParent = false;  // +0x35 attribute 0x1B3959CB: a child pointing here keeps its parent from harm
    bool field_36 = false;   // +0x36 attribute 0x8A0781F4
    bool field_37 = false;   // +0x37 attribute 0xE757CAA1
    int32_t field_38 = 0;    // +0x38 attribute 0x04B8CADE
};

// Description of TargetableDefB (class bit 0x200).
struct TargetableDefBDesc : ScriptedEntityDefDesc {
    explicit TargetableDefBDesc(const EntityDefDesc& loader);
    // The scripted attributes, then the target's own; another TargetableDefB
    // as `parent` supplies the defaults. Definition flag 0 is always
    // cleared (0x0018EFB0).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    const char* bodyName = "";        // +0x7C "colObjName"
    float mass = -1.0f;               // +0x80 attribute 0x0023FEF4 (0: fixed)
    float friction = -1.0f;           // +0x84 attribute 0xD9BA76FA
    float restitution = -1.0f;        // +0x88 attribute 0x5AF2884A
    float field_8C = -1.0f;           // +0x8C attribute 0x43B894DB
    PropDamageSettings damage;        // +0x90 attributes 0x824F3B6F .. 0x86D97BF8
    float field_B8 = 1.0f;            // +0xB8 attribute 0xCEDD379A
    float field_BC = 10.0f;           // +0xBC attribute 0x04B70827
    float field_C0 = 1.0f;            // +0xC0 attribute 0x9FC855CA
    float field_C4 = 40.0f;           // +0xC4 attribute 0xB595B151
    bool field_C8 = false;            // +0xC8 attribute 0x7883C439
    uint32_t field_CC = 0;            // +0xCC attribute 0x4578545F (hash)
    uint32_t field_D0 = 0;            // +0xD0 attribute 0x00241C53 (hash)
    float field_D4 = 0.0f;            // +0xD4 attribute 0x5161B474
    float field_D8 = 1.0f;            // +0xD8 attribute 0x8FA16092
    float field_DC = 0.0f;            // +0xDC attribute 0x7ECB8527
    float field_E0 = 0.0f;            // +0xE0 attribute 0xDBAF7E49
    float field_E4 = 5.0f;            // +0xE4 attribute 0x00DE534E
    bool field_E8 = true;             // +0xE8 attribute 0x641217B3
    uint8_t targetingFlags[6] = { 1, 0, 0, 0, 0, 0 };   // +0xE9 "targetingFlags"
};

class TargetableDefB : public ScriptedEntityDef {
public:
    // Copies the description and builds the template body (0x0018EA50).
    explicit TargetableDefB(const TargetableDefBDesc& desc);
    // Slot 7: spawns a TargetableB (0x001909CC).
    Entity* Spawn(EntityPlacement* placement) override;
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    float field_C0 = -1.0f;            // 0xC0
    PropDamageSettings damage;         // 0xC4
    float field_EC = 1.0f;             // 0xEC
    float field_F0 = 10.0f;            // 0xF0
    float field_F4 = 1.0f;             // 0xF4
    float field_F8 = 40.0f;            // 0xF8
    bool field_FC = false;             // 0xFC
    uint32_t field_100 = 0;            // 0x100 (hash)
    uint32_t field_104 = 0;            // 0x104 (hash)
    float field_108 = 0.0f;            // 0x108
    float field_10C = 1.0f;            // 0x10C
    float field_110 = 0.0f;            // 0x110
    float field_114 = 0.0f;            // 0x114
    float field_118 = 5.0f;            // 0x118
    bool field_11C = true;             // 0x11C
    uint8_t targetingFlags[6] = {};    // 0x11D
    using Entry = TargetStackInfo;
    ~TargetableDefB() override;
    void* collisionShape = nullptr;    // 0x124
    ape::ApeTArray<Entry*> entries;    // 0x128 owned
};
// Factory of TargetableDefB (element 0xCCFB1F40, 0x0018F8E8): also reads
// the stacking records.
EntityDef* CreateTargetableDefB(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent);

// Description of TargetableDefC (class bit 0x20; the description of
// TargetableDefCLinked extends it). The class defaults (0x007576D8).
struct TargetableDefCDesc : ScriptedEntityDefDesc {
    explicit TargetableDefCDesc(const EntityDefDesc& loader);
    // The scripted attributes, then the target's own; another TargetableDefC
    // as `parent` supplies the defaults (0x001F9078).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    ape::Vec3 bodyOffset{};           // +0x80 attribute 0x63662D61
    ape::Vec3 aimOffset{};            // +0x90 attribute 0x1B89D5F3
    const char* bodyName = "";        // +0xA0 "colObjName"
    float mass = -1.0f;               // +0xA4 attribute 0x0023FEF4
    float friction = -1.0f;           // +0xA8 attribute 0xD9BA76FA
    float restitution = -1.0f;        // +0xAC attribute 0x5AF2884A
    float linearDamping = -1.0f;      // +0xB0 attribute 0xA1FDE21D
    float angularDamping = -1.0f;     // +0xB4 attribute 0x8933D0E0
    float field_B8 = 1.0f;            // +0xB8 attribute 0xCEDD379A
    float field_BC = -1.0f;           // +0xBC attribute 0x43B894DB
    PropDamageSettings damage;        // +0xC0 attributes 0x824F3B6F .. 0x86D97BF8
    float field_E8 = 0.0f;            // +0xE8 attribute 0x07EC64FF
    float field_EC = 1.0f;            // +0xEC attribute 0xBC97EF2B
    float field_F0 = 1.0f;            // +0xF0 attribute 0x55B0EB25
    uint32_t navType = 0x0024A738u;   // +0xF4 attribute 0x5B1E4A49 ("None")
    uint8_t targetingFlags[6] = { 1, 1, 1, 1, 1, 1 };   // +0xF8 "targetingFlags"
    // +0xFC bits 3-15 (the console packs them under targetingFlags[4/5]):
    // see TargetableDefCDesc::kFlagAttrs. They become hitFlags bits 19-31.
    uint32_t flagBits = 0;
};

class TargetableDefC : public ScriptedEntityDef {
public:
    // Copies the description and builds the template body (0x001F85F0).
    explicit TargetableDefC(const TargetableDefCDesc& desc);
    // Slot 7: spawns a TargetableCVariant (0x001FA8C4).
    Entity* Spawn(EntityPlacement* placement) override;
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    ~TargetableDefC() override;
    ape::Vec3 bodyOffset{};            // 0xC0 (12 bytes used)
    ape::Vec3 aimOffset{};             // 0xD0 (12 bytes used) NOTE: name from GetAimPoint
    float field_E0 = 1.0f;             // 0xE0
    float field_E4 = -1.0f;            // 0xE4
    PropDamageSettings damage;         // 0xE8
    float field_110 = 0.0f;            // 0x110
    float field_114 = 1.0f;            // 0x114
    float field_118 = 1.0f;            // 0x118
    // NOTE: navigation type hash: 0x0024A738 "None", 0x4438A28F "Obstacle",
    // 0x29846DDA and 0xA970EC1F (names unknown).
    uint32_t navType = 0;              // 0x11C
    // Slot 6: the navigation type makes the target a static obstacle (same
    // four types as ActorDef::DefSlot6).
    uint32_t DefSlot6() const override;
    uint8_t targetingFlags[6] = {};    // 0x120
    void* collisionShape = nullptr;    // 0x128
    // Bit 24: the body collides with layer 0 too; bit 28: dies landing hard on
    // static geometry; bits 29/30: dies touching a player-side entity other
    // than the one that threw it (29 only when the entity has class bit 0).
    uint32_t hitFlags = 0;             // 0x12C
};
// Description of TargetableCLinkedDef (class bit 0x40 on top of the
// TargetableDefC description).
struct TargetableCLinkedDefDesc : TargetableDefCDesc {
    explicit TargetableCLinkedDefDesc(const EntityDefDesc& loader);
    ape::Vec3 field_100{};            // +0x100 attribute 0xAABBF852 (degrees in the file)
    ape::Vec3 field_110{};            // +0x110 attribute 0xAA4FC800 (degrees in the file)
    ape::Vec4 rotation{ 0.0f, 0.0f, 0.0f, 1.0f };   // +0x120 quaternion from attribute 0x8651350F (Euler degrees)
    ape::Vec3 field_130{};            // +0x130 attribute 0x9E8B023B
    ape::Vec3 field_140{ 1.0f, 1.0f, 1.0f, 0.0f };  // +0x140 attribute 0xBCCEA0F7
    ape::Vec3 field_150{};            // +0x150 attribute 0xAE155669
    uint32_t field_160 = 0;           // +0x160 attribute 0x43D44F9B (hash)
    float field_164 = 2.0f;           // +0x164 attribute 0x35E2F220
    float field_168 = 40.0f;          // +0x168 attribute 0x84B98EBB
    float field_16C = 2.0f;           // +0x16C attribute 0xA12FA1B9
    float field_170 = 0.125f;         // +0x170 attribute 0x506B0524
    float field_174 = 0.5f;           // +0x174 attribute 0x149D1641
    float field_178 = 0.5f;           // +0x178 attribute 0xFA96A676
    // +0x17C reward kind (attribute 0xEED8DF44): "Health" / "Time" (float
    // value), "Bomb", 0x1AD44BCD, 0x8D057FB5 (int value), "ability" (hash).
    uint32_t rewardKind = 0;
    uint32_t rewardValue = 0;         // +0x180 attribute 0xEC544287 (bits of a float, int or hash)
    uint32_t field_184 = 0;           // +0x184 attribute 0xEFE5DFE7 (hash)
    float field_188 = 0.0f;           // +0x188 attribute 0xCF1529C8
    float field_18C = 0.0f;           // +0x18C attribute 0x346D1DEA
    uint32_t field_190 = 0;           // +0x190 attribute 0xB0E03CC1 (hash)
    // +0x194 bits 31-22: attributes 0x0A2882D4, 0x0453E88E, 0xCC917892,
    // 0x834B9881, 0x3C3C51D9, 0x4D058766, 0x49EEE8B3, 0x4C05A62B, 0xEBF777CE,
    // 0xF08E2C6E.
    uint32_t linkFlags = 0;
};

// Definition of TargetableCLinked (vtable 0x00B18F18, 0x1D0 bytes).
class TargetableCLinkedDef : public TargetableDefC {
public:
    // The TargetableDefC part, then the linked fields (0x001FDF7C).
    explicit TargetableCLinkedDef(const TargetableCLinkedDefDesc& desc);
    // Slot 7: spawns a TargetableCLinked (0x001FF16C).
    Entity* Spawn(EntityPlacement* placement) override;
    ~TargetableCLinkedDef() override;
    ape::Vec3 field_130{};             // 0x130
    ape::Vec3 field_140{};             // 0x140
    ape::Vec4 rotation{};              // 0x150
    ape::Vec3 field_160{};             // 0x160
    ape::Vec3 field_170{};             // 0x170
    ape::Vec3 field_180{};             // 0x180
    uint32_t field_190 = 0;            // 0x190
    float field_194 = 0.0f;            // 0x194
    float field_198 = 0.0f;            // 0x198
    float field_19C = 0.0f;            // 0x19C
    float field_1A0 = 0.0f;            // 0x1A0
    float field_1A4 = 0.0f;            // 0x1A4
    float field_1A8 = 0.0f;            // 0x1A8
    uint32_t rewardKind = 0;           // 0x1AC
    uint32_t rewardValue = 0;          // 0x1B0
    uint32_t field_1B4 = 0;            // 0x1B4
    float field_1B8 = 0.0f;            // 0x1B8
    float field_1BC = 0.0f;            // 0x1BC
    uint32_t field_1C0 = 0;            // 0x1C0
    uint32_t linkFlags = 0;            // 0x1C4 bits 22-31 (bit 22: own collision layer 0x1D; bit 28: linked to the player)
};
// Factory of TargetableCLinkedDef (element 0x35DF6E97, 0x001FE170).
EntityDef* CreateTargetableCLinkedDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                      const EntityDefDesc& loader, const EntityDef* parent);

// Factory of TargetableDefC ("Item", element 0x00227313, 0x001F9BA0).
EntityDef* CreateTargetableDefC(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent);

// A 2D point of a push block definition (copied into its placements).
struct PushBlockPoint {
    float xy[2];
};

// Description of PushBlockDef (type bit 0x20000).
struct PushBlockDefDesc : ScriptedEntityDefDesc {
    explicit PushBlockDefDesc(const EntityDefDesc& loader);
    // The scripted attributes, then the block's own; another push block
    // definition as `parent` supplies the defaults and its points; child
    // elements 0x65AF9A49 add points (at most four) (0x001B3BDC).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    ape::ApeTArray<PushBlockPoint> points;   // +0x7C
    uint32_t field_90[4] = {};        // +0x90 attributes 0x5FF50739, 0x9F02410A, 0x9E5D5D17, 0x5FF06C19 (hashes)
    const char* bodyName = "";        // +0xA0 "colObjName"
    float field_A4 = 0.0f;            // +0xA4 attribute 0xE6DF8EF6
    float field_A8 = 1.0f;            // +0xA8 attribute 0xA05FDB29
    uint32_t navMode = 0xA970EC1Fu;   // +0xAC attribute 0x5B1E4A49
    // +0xB0 bits 31/30/29: attributes 0xBA6158CD, 0xA499B8DA, 0x8CB95A92.
    uint32_t blockFlags = 0;
};

// Push block definition (vtable 0x00B16058, 0x100 bytes; spawns 0x001B4A10).
class PushBlockDef : public ScriptedEntityDef {
public:
    // Copies the description and builds the template body (0x001B37E8).
    explicit PushBlockDef(const PushBlockDefDesc& desc);
    // Slot 3: local bounds of the collision shape, the entity default
    // without one.
    void GetBounds(ape::Aabb& out) const override;
    // Slot 7 (0x001B5120): a PushBlock for the placement (type bit 0x20000
    // of word 1), with the definition's points and push speed.
    Entity* Spawn(EntityPlacement* placement) override;
    ~PushBlockDef() override;
    using Point = PushBlockPoint;
    ape::ApeTArray<Point> points;      // 0xC0
    uint32_t field_D4[4] = {};         // 0xD4 (hashes)
    void* collisionShape = nullptr;    // 0xE4
    float field_E8 = 0.0f;             // 0xE8 placement default
    float field_EC = 1.0f;             // 0xEC
    uint32_t navMode = 0;              // 0xF0
    uint32_t blockFlags = 0;           // 0xF4 bits 29-31 from the description
};
// Factory of PushBlockDef (element "PushBlock" 0x786E8593, 0x001B4394).
EntityDef* CreatePushBlockDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent);

// Push block (vtable 0x00B160A8; spawned by PushBlockDef, destructor
// 0x00753258 outside this range): a rigid body the player pushes around.
class PushBlock : public ScriptedEntity, public EntityInterface17C, public EntityInterface180 {
public:
    // 0x001B4A10: probe points from the description (plus one raised by
    // Entity.PushBlock.RaycastForwardYOffset), the push speed, the locked
    // bit from the definition (bit 29), a body cloned from the template in
    // the world, the definition's pieces looked up in the hierarchy, the nav
    // obstacle and state 0.
    explicit PushBlock(const objects::InstanceDescB16088& desc);
    // Slot 35: linear velocity of the body.
    ape::Vec3 GetVelocity() override;
    // Suspending freezes the body and keeps its velocity for the resume.
    void OnSuspend() override;                        // slot 60
    void OnResume() override;                         // slot 61
    // Kind 0 is refused while the block is locked (+0x248 bit 15), kind 4 always.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    // Killing drops the nav obstacle and the body.
    bool Release(bool kill) override;                 // slot 10
    // Slot 21: the body (in the world) follows, without waking its neighbours.
    void SetTransform(const ape::Matrix34& m) override;
    // Unless broken (state 4), goes back to state 0 with the lock request in
    // bits 30 (flag) and 31 (locked) of the state data. NOTE: PostUpdate
    // breaks a settled block whose bit 31 is set (with feedback for bit 30). NOTE: the class is
    // inferred from the code address (scripts call it on "lockable" entities).
    void SetLocked(bool flag, bool locked);
    // Breaks the block for good (state 4): its nav obstacle goes, and with
    // `feedback` a break event is recorded and the camera shakes
    // (Entity.PushBlock.CamShake*). The "break" animation state plays and the
    // attached pieces are told (0x001B76DC).
    void Break(bool feedback);
    // The nav obstacle handle (+0x24C) removes its obstacle when the block goes.
    ~PushBlock() override;
    // Slot 36: the rigid body.
    ape::world::ApeObj* GetRenderObject() override;
    // Hits of categories 0 and 2-4 are ignored; damage is always accepted
    // and ignored.
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    bool Damage(float amount, Entity* source, uint32_t type) override;   // slot 88
    // Primary slot 95 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;

    // Slot 4: the scripted update, then, with the body in the world: when
    // a push starts (state 2, layer 1 state 0) rays of
    // Entity.PushBlock.RaycastForwardDist beyond the half size along the
    // push go out from each probe point (turned to face the push); any
    // obstacle cancels the push (state 1). Otherwise the block notes
    // itself, plays "push" and the side's script state, drops its nav
    // obstacle and moves (layer 1 state 1); the second pushed frame tells
    // the pieces and goes to layer 1 state 2. Pushed blocks are driven at
    // pushSpeed along the push; falling ones (state 3) play "fall" first
    // (layer 1 state 0 -> 1), then drop at twice the gravity.
    bool Update(float dt) override;
    // Slot 5: the scripted post-update, then a recorded impact is handled
    // (HandleImpact). A block in state 0 (settling) casts down from its
    // middle by half its height plus Entity.PushBlock.RaycastFallDist:
    // without ground it falls (state 3, keeping the state-0 request bits)
    // and tells the pieces; with ground it snaps onto it, stops, and then
    // breaks (request bit 31, with feedback for bit 30) or goes idle
    // (state 1, noting itself). The body never spins and the entity
    // follows it; noted blocks update their neighbours (UpdateNeighbours).
    bool PostUpdate(float dt) override;
    // The impact recorded by OnStep: rays from the impact place (down by
    // Entity.PushBlock.RaycastDownwardDist when falling, else forward from
    // each probe point) find where the block rests; it snaps there, stops,
    // gets its nav obstacle back, plays "stop" and "land"/"hit", and
    // settles again (state 0; a fallen block then breaks: at once when its
    // request asked for it). Events 14 (and 13 for the entity hit) are
    // recorded and the camera shakes.
    void HandleImpact();
    // Probes the four sides of the block (-x, +x, -z, +z of its transform):
    // from each probe point, turned to face the side, a ray of
    // Entity.PushBlock.RaycastForwardDist beyond the half size goes out
    // until one hits. Push blocks found are told about this one (it goes into
    // their records unless they are in ours). Each piece then learns whether
    // its side is free: pieces[0..3] for -x, +x, -z, +z (0x001B6C98).
    void UpdateNeighbours();
    // 0x184 compact array of (name hash, entity) records; Update adds the
    // block itself when a push starts. NOTE: reader not ported.
    std::vector<std::pair<uint32_t, Entity*>> pushRecords;
    // 0x19C points (block space) the forward rays of a push start from.
    // Filled by the constructor.
    ape::ApeTArray<ape::Vec3> probePoints;
    // NOTE: class unknown; Break calls their virtual slot 10 with (0, 1),
    // modelled as OnOwnerBroken.
    struct Piece { virtual ~Piece() = default; virtual void OnOwnerBroken(int a, int b) = 0; };
    Piece* pieces[4] = {};              // 0x1B0
    // Layer 0 state data while pushed (state 2): the push direction in the
    // world and the same direction as a local axis (+-x or +-z).
    struct PushStateData {
        ape::Vec3 direction;            // +0x00
        ape::Vec3 localDirection;       // +0x10
    };
    // Slot 84: a category 1 hit taken while idle (state 1) starts a push
    // (state 2, layer 1 state 0) away from the hitter along the block's
    // local x axis when the hitter is within 50 degrees of it, else along
    // its z axis; hitters above the block's top do nothing.
    void OnHitCategory1(EntityHitRecord& hit) override;
    // Contact listener (slot 94; thunk at +0x17C). Only while pushed
    // (state 2) or in state 3 with layer 1 in state 1 (moving down there):
    // a contact with world-like layers (1, 3, 27, 28) facing the movement
    // within Entity.PushBlock.ImpactAngleThreshold records an impact
    // (transform, directions, the other entity; kImpact_Pending). Another
    // scripted, non-player entity of another collision group that can be
    // hurt (flags bits 22-23) is crushed: the contact is dropped and it
    // gets a category 1 hit of its full health.
    void OnStep(const void* event) override;
    static constexpr uint32_t kImpact_Pending = 0x80000000u;
    ape::Matrix34 impactTransform{};    // 0x1C0 the block's transform at the impact
    ape::Vec3 impactDirection{};        // 0x200 movement direction at the impact
    ape::Vec3 impactLocalDirection{};   // 0x210
    Entity* impactEntity = nullptr;     // 0x220 owner of the body hit (null: level geometry)
    uint32_t impactFlags = 0;           // 0x224
    ape::Vec3 savedVelocity{};          // 0x230
    float pushSpeed = 0.0f;             // 0x244 from the description
    // Casts a ray of `length` from `from` along `direction` against filter
    // layer 28 and looks at the bodies hit other than the block's own: hits
    // on layers 1, 3, 27 and 28 count unless the owning entity (one of type
    // 49) is in state 2, or in state 3 with layer 1 in state 1. Reports the
    // smallest and largest fraction counted and the owner of the nearest
    // one; true when something counted (0x001B5EB0).
    // NOTE: the console also takes the physics world to cast in; the port
    // casts in the level's world.
    bool CastRay(const ape::Vec3& direction, const ape::Vec3& from, float length, float* minFraction,
                 float* maxFraction, Entity** nearestEntity) const;
    void* rigidBody = nullptr;          // 0x240
    int16_t blockFlags = 0;             // 0x248 bit 15: locked
    // Blocks of nav mode 0xA970EC1F get a nav obstacle box of their bounds'
    // size around their position (raised by half the height), once.
    // NOTE: the console keeps the obstacle in a reference-counted handle.
    void AddNavObstacle();
    // Key-frames the body `dt` seconds along `direction` (unit), keeping its
    // rotation: it covers speed*dt + accel*dt*dt/2, where the speed is the
    // body's current speed, or `speed` while at rest (0x001B5AA0).
    void DriveBody(float dt, float speed, float accel, const ape::Vec3& direction);
    void* navObstacle = nullptr;        // 0x24C levels::NavObstacleHandle
    bool hasNavObstacle = false;        // 0x250
};

// Chain definition (vtable 0x00B15150, 0xC0 bytes; derives from the plain
// definition base; spawns 0x001A7180, which builds "Spline_Chain_%s").
// Description of chain definitions (EntityDefDesc + 0x20 bytes).
struct ChainDefDesc : EntityDefDesc {
    uint32_t field_4C = 0;          // 0x4C attribute 0x3559A5AB (hash)
    int32_t linkCount = 4;          // 0x50 attribute 0xBEC3D7F3
    float field_54 = -1.0f;         // 0x54 attribute 0x75DF19EE
    float field_58 = -1.0f;         // 0x58 attribute 0x807548E2
    float field_5C = 0.0f;          // 0x5C attribute 0x9E18283E
    float field_60 = 3.0f;          // 0x60 attribute 0x9E2E88C2
    float field_64 = 1.0f;          // 0x64 attribute 0x05F9141F
    uint32_t field_68 = 0;          // 0x68 attribute 0x10E70B4D (hash)

    // Reads the chain attributes; the defaults come from a "from" chain
    // definition when there is one (0x001A7878).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
};

// Definition of chains (vtable 0x00B15150, 0xC0 bytes; type bit 0x800).
class ChainDef : public EntityDef {
public:
    explicit ChainDef(const ChainDefDesc& desc);
    ~ChainDef() override;
    // Slot 7 (0x001A76B0): builds a ChainEntity for the placement (type bit
    // 0x800 of word 1, link count from the placement or the definition).
    Entity* Spawn(EntityPlacement* placement) override;
    uint32_t field_8C = 0;             // 0x8C
    int32_t linkCount = 4;             // 0x90
    float field_94 = -1.0f;            // 0x94 link mass (< 0: Entity.Chain.LinkMass)
    float field_98 = -1.0f;            // 0x98 damping (< 0: Entity.Chain.Damping)
    float field_9C = 0.0f;             // 0x9C time a hanging character takes to break a link (0: never)
    float field_A0 = 3.0f;             // 0xA0 delay before a broken chain grows back
    float field_A4 = 1.0f;             // 0xA4 speed links slide out of the anchor when growing
    uint32_t field_A8 = 0;             // 0xA8 script run on each link that falls off
    audio::SoundName* sounds[5] = {};  // 0xAC
};
// Definition loader entry of chains (0x001A7AB0).
EntityDef* CreateChainDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                          const EntityDef* parent);

// A physics chain built from ChainDef (vtable 0x00B151A0, 0x780 bytes;
// constructor 0x001A7180 builds the "Spline_Chain_%s" spline and one world
// object per link).
class ChainEntity : public Entity {
public:
    static constexpr int kMaxLinks = 15;
    // A link (0x60 bytes; the same layout as a rope segment).
    struct Link {
        // +0x00 frame of the link: y points back to the previous spline
        // point, the translation is the link's start.
        ape::Matrix34 frame{};
        // +0x40 velocity of the link's end (pushes add to it; the
        // simulation in Update keeps it between frames)
        ape::Vec3 push{};
        ape::world::ApeObj* object = nullptr;     // +0x50 counted reference
        // +0x54 time left before the chain breaks here (counts down while a
        // character hangs from the link; 0: not breaking)
        float breakTimer = 0.0f;
        uint8_t pad_58[8] = {};
    };
    // 0x001A7180: the chain hangs straight down from the placement's
    // position: one link object ("<name>_L<nn>", the definition's geometry)
    // per link and the spline "Spline_Chain_<name>" through the link ends.
    explicit ChainEntity(const objects::ChainInstanceDesc& desc);
    ~ChainEntity() override;
    // Slot 4 (0x001A8678): the chain simulation (see PropEntities.cpp).
    bool Update(float dt) override;
    bool PostUpdate(float dt) override;
    bool Release(bool kill) override;
    // 0x001A97D8: something touching the chain at `along` (0 start .. 1
    // end) pushes the link there by `impulse`; `source` plays the chain's
    // first sound.
    void PushLink(Entity* source, const ape::Vec3& impulse, float along);
    // 0x001A98B4: `source` plays the chain's second sound (the other kind
    // of contact message; NOTE: the message kinds are not ported).
    void PlayTouchSound(Entity* source);
    // 0x001A8010: lays the links along the spline's control points (one
    // link per pair) and moves their objects there.
    void PlaceLinksOnSpline();
    // 0x001A8268: the chain now has `newCount` links instead of `oldCount`
    // (0: none): characters riding or approaching it keep their place (a
    // shorter chain scales their position, a longer one shifts it by the
    // links added at the start, an approach to a shortened chain is
    // dropped), the spline gets newCount + 1 points and is hidden without
    // links.
    void SetLinkCount(uint32_t oldCount, uint32_t newCount);

    Link links[kMaxLinks];                       // 0x160 (objects from 0x1B0)
    uint16_t linkCount = 0;                      // 0x760
    uint16_t pushLinkCount = 0;                  // 0x762 NOTE: links a push can reach
    float linkLength = 0.0f;                     // 0x764 height of the link geometry (below its origin)
    ape::world::ApeSplineDef* spline = nullptr;  // 0x768 the chain's spline (counted)
    ape::world::ApeObj* field_76C = nullptr;     // 0x76C
    float retractTimer = 0.0f;                   // 0x770 after a break: time before the chain grows back
    float extension = 0.0f;                      // 0x774 the newest link still sliding out of the anchor
    uint32_t growVoice = 0;                      // 0x778 sound while the chain grows back
};

// Common base of the entities of TargetableDefC (vtables 0x00B18B48,
// 0x00B18D30 and 0x00B18F60 share its methods; their destructors are not in
// this range).
class TargetableCBase : public ScriptedEntity, public EntityInterface17C, public EntityInterface180 {
public:
    // Clones the definition's template body and sets it up from the
    // placement (mass, gravity factor, velocities, quality), then enters
    // target state 1 (0x001FA238).
    explicit TargetableCBase(const objects::TargetableCInstanceDesc& desc);
    // The nav obstacle handle (+0x1B4) removes its obstacle.
    ~TargetableCBase() override;
    bool Release(bool kill) override;                 // slot 10
    // Slot 36: the rigid body.
    // Slot 37: the rigid body stands for the world object (no bone).
    ape::world::ApeObj* ObjectForCollidable(const void* collidable, int32_t* bone) override;
    ape::world::ApeObj* GetRenderObject() override;
    // Slots 41/42: the definition's navigation type is not "None" / is
    // 0xA970EC1F (AddNavObstacle asks slot 42).
    int Slot41() override;
    int Slot42() override;
    // Slot 95: empty. NOTE: no caller known.
    virtual void Slot95();
    // Empty overrides of the +0x17C interface's slots 6/7 (primary slots 97/96).
    // +0x17C slot 5 (primary slot 94): a new contact of the body. Turns it
    // into physics impact hits (category 0) for this entity and, when the
    // other body belongs to an entity that takes them, for that one too;
    // also settles the target on static ground (0x001FD7D8).
    void Interface17CSlot5(const void* event) override;
    void Interface17CSlot6(const void*) override;
    void Interface17CSlot7() override;
    // Primary slot 98 / +0x180 slot 6: stops listening to the body's contacts.
    void Interface180Slot6(void* body) override;
    // Slot 27/28: gravity factor of the body (the parent's link's while attached).
    float GetGravityFactor() override;
    void Detached(float gravityFactor) override;
    // Slot 35: linear velocity of the body.
    // Slot 21: the body follows the new transform while in the world.
    void SetTransform(const ape::Matrix34& m) override;
    void SetVelocity(const ape::Vec3& velocity) override;    // slot 34
    ape::Vec3 GetVelocity() override;
    // Mass of the body (0 without one or when it does not move); a zero
    // mass makes the body fixed, a positive one dynamic (0x001FB178 /
    // 0x001FB1C8).
    float Mass() const;
    void SetMass(float mass);
    // Impulses on a dynamic body: through the centre of mass (only while it
    // is in the world) or at a world point (0x001FB510 / 0x001FB640).
    void ApplyImpulse(const ape::Vec3& impulse);
    // Bits 8-9 of targetFlags: what an impact of the entity does (0 normal;
    // a throw with the knock-out ability sets 2: any touch kills).
    // @func 0x0074CE20 TargetableCBase::SetImpactMode
    void SetImpactMode(uint32_t mode) { targetFlags = uint16_t((targetFlags & ~0x300u) | ((mode << 8) & 0x300u)); }
    void ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point);
    // Slot 20: the definition's aim offset placed by the entity transform
    // (the entity default without one).
    ape::Vec3 GetCenter() override;
    // Slot 71: centre of mass of the body unless the definition moves the
    // aim point, then the entity centre.
    ape::Vec3 GetAimPoint() override;
    // Slot 82: some hit category can hurt the entity.
    virtual bool CanBeDamaged() const;
    // Physics impacts can kill outright (see TargetableDefC::hitFlags).
    void OnHitCategory0(EntityHitRecord& hit) override;
    // Impacts; with definition flag 29 those carrying damage bit 12 are ignored.
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    bool Damage(float amount, Entity* source, uint32_t type) override;   // slot 88
    // Slot 89: damage scale of projectiles.
    virtual float ProjectileDamageScale() const;
    // The flag takes the body (and its nav obstacle) out of the world;
    // clearing it puts the body of an active target back in place.
    void SetFlag80(bool on, int part = -1) override;                 // slot 23
    // Nav obstacle for the body when slot 42 asks for one.
    void AddNavObstacle();
    // Slot 99: target state (bits 12-15 of targetFlags). 1 shows the entity
    // and puts the body into the world (with a nav obstacle when slot 42
    // says so); 0 and 4 take it out.
    virtual void SetTargetState(int32_t state, uint32_t arg);
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    // Slot 76: only while active (target state 1) and not refused by the
    // definition (hitFlags bit 31). Kind 0 (targeting) skips the thrower
    // and scales the priority by Entity.Item.TargetingScoreBias and
    // field_118; kind 2 (throwing at it) needs hitFlags bit 20 clear, no
    // invulnerability, the entity not on its last damage stage and a free
    // receptacle slot when it has one, else the priority scales by
    // ...BiasThrow and field_114; kind 4 (carrying) needs hitFlags bits 21,
    // 28 and 29 and class bit 16 clear, no lifetime, a dynamic body (or
    // Entity.Item.CarryStatic), no render node on its object and the other
    // not standing on its body; kind 3 is the default; other kinds fail.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;
    // Slot 5: the scripted post-update, then the target states: 1/2 count
    // the time in state (a body knocked out of the world takes the target
    // to state 4; after the definition's lifetime field_E4 the target fades
    // (state 3, over field_110) or goes (state 4); a resting state 2 body
    // has its drift stopped) and follow the body; 3 fades out and follows
    // the body; a destroyed target plays its impact script and goes
    // (state 4). State 4 returns false (0x001FCAB8).
    bool PostUpdate(float dt) override;
    const TargetableDefC* Def() const { return static_cast<const TargetableDefC*>(def); }

    void* rigidBody = nullptr;           // 0x1A0
    ape::Vec3 field_190{};               // 0x190 zero
    float stateTime = 0.0f;              // 0x1A4 time in target states 1-3 (cleared by states 1 and 3)
    float field_1A8 = -1.0f;             // 0x1A8 the definition's field_E4
    Entity* thrower = nullptr;           // 0x1AC NOTE: its touch does not kill
    uint16_t targetFlags = 0;            // 0x1B0 bits 8-9: NOTE unknown, any kills on impact; bit 10: destroyed; bits 12-15: state
    void* navObstacle = nullptr;         // 0x1B4 levels::NavObstacleHandle
};

// Entity of TargetableDefC with a linked entity and a game world update
// callback (vtable 0x00B18F60; most of its own methods are at 0x00200000+).
// Entity of TargetableDefC that adds nothing to the base (vtable 0x00B18D30).
// NOTE: the class is only known by its vtable.
class TargetableCVariant : public TargetableCBase {
public:
    using TargetableCBase::TargetableCBase;
    ~TargetableCVariant() override;
};

class TargetableCLinked : public TargetableCBase {
public:
    // The base target, the definition's own collision layer and link to the
    // player when it asks for them (0x001FEF38).
    explicit TargetableCLinked(const objects::TargetableCLinkedInstanceDesc& desc);
    ~TargetableCLinked() override;
    // Also drops the update callback (list 3) and lets go of the linked entity.
    bool Release(bool kill) override;                 // slot 10
    const TargetableCLinkedDef* LinkedDef() const { return static_cast<const TargetableCLinkedDef*>(def); }

    // Bits of linkedFlags.
    enum LinkedFlags : uint32_t {
        kLinked_Dropped   = 0x08000000u,   // bit 27: an interactive prop let go of it. NOTE: name from use
        kLinked_Placement = 0x10000000u,   // bit 28: the placement's flag
        kLinked_OnProp    = 0x20000000u,   // bit 29: hangs from an interactive prop
        kLinked_Collected = 0x40000000u,   // bit 30: a player took it
        kLinked_Active    = 0x80000000u,   // bit 31: can be taken
    };
    // Slot 62: a player using a treasure (definition linkFlags bit 27)
    // that is not collected automatically gets the "return the treasure?"
    // prompt (no prompt while a goal is failing) (0x00201EA4).
    bool InteractionBegin(Entity* user) override;
    // Slot 76: never thrown at (kind 2); a treasure without auto collect
    // is never carried and, while the return-treasure game runs, offers no
    // player interaction. Kind 5 (pick-up reach) on an active item (target
    // state 1 or 2, not hanging from a prop, nothing linked) by a player
    // character: within ItemCollect.AutoCollect.SafetyCollectDist the item
    // is collected (unless forced auto collect applies), or with forced
    // auto collect / the placement flag / a dropped item / ability 3 /
    // within InitialCollectDist it links to the collector (the hold bone or
    // object of definition field_190). Other kinds use the base rules
    // while nothing is linked and the target state is below 5.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;
    // Slots 83/84: a player character bumping into (or hitting) the item
    // collects it: it becomes linked to the player (0x00201FC8 / 0x00202098).
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    // Starts the return-treasure microgame with `carrier` holding the
    // treasure at its definition's carry point (0x002025B0).
    void BeginReturnTreasure(Entity* carrier);
    // Slot 99 (0x00202810): the item's own target states, then the base.
    // 5 (fly to the holder): the body leaves the world, field_240 keeps the
    // squared distance to the holder's carry point and field_244 the square
    // of the holder's smallest slot 72 extent (the collect radius); the
    // flight starts towards the carry point, lifted by the definition's
    // field_1A4 and turned by random Euler angles between field_130 and
    // field_140. 7 (blend onto the holder): the item is attached to the
    // holder (bone or object of definition field_190) where it is now, and
    // the link then blends to the definition's rotation and carry point
    // along a Bezier lifted by field_180. 6: the body leaves the world.
    // States below 5 let go of the linked entity.
    void SetTargetState(int32_t state, uint32_t arg) override;
    // "Yes" answer of the prompt (0x002027B0).
    static void OnReturnPromptYes(void* treasure);

private:
    // The common part of the two hit slots.
    void CollectBy(Entity* source);
public:

    int32_t holdBone = -1;               // 0x1B8 bone of the linked entity the item flies to
    ape::world::ApeObj* holdObject = nullptr;   // 0x1BC object it flies to instead (writer not ported)
    // World position of the definition's carry point (field_160) on the
    // linked entity: in holdObject's frame, else in holdBone's; zero without
    // a linked entity (0x002008C0).
    ape::Vec3 HoldPoint() const;
    ape::Vec3 field_1C0{};               // 0x1C0 flight direction
    ape::Vec4 field_1D0{ 0.0f, 0.0f, 0.0f, 1.0f };   // 0x1D0 quaternion
    ape::Vec4 field_1E0{ 0.0f, 0.0f, 0.0f, 1.0f };   // 0x1E0 quaternion
    // 0x00202180 (world callback thunk 0x00202588): the collected item's
    // flight to its HUD counter. The time runs up to HudCollectLifetimeMax;
    // the item eases along a 2D cubic Bezier from hudPath[0] to the screen
    // point of `hudTarget` (re-projected each frame through the HUD view),
    // placed in front of the game camera and scaled from
    // HudCollectStartScale to HudCollectEndScale. At the end the collector's
    // HUD counter shows the pickup, the script goes to state 0x097E31C5 and
    // the item is taken out (target state 4).
    void UpdateHudFlight(float dt);
    static void HudFlightCallback(void* owner, Entity* entity);
    // 0x001FFA00: sets the flight up: hudPath[0] is the item's screen
    // point, hudPath[3] the screen point of the HUD counter object of the
    // reward kind (coins / masks: the counter's object named by the
    // definition's field_1C0) or the kind's ItemCollect.*EndHudPos; the
    // middle points lie HudCollectSplinePt1/2Percent along the way, raised
    // by HudCollectMoveYOffset. The item is drawn over everything (lod
    // field 13), enters target state 6 and the flight time restarts.
    void BeginHudFlight();
    // `collector` takes the item (0x001FFF58). Without a player collector,
    // or while a goal is failing, the item just goes (target state 4).
    // Otherwise it tells its listeners, plays its collect script state and,
    // with a definition cutscene (field_1B4), the cutscene runs with the
    // collector, the thrower and the item bound (and the coin amount); a
    // treasure is scaled to ItemCollect.Treasure.CollectScale, a player
    // character is first put on the ground below (definition bit 24, up to
    // its walkable slope) or back at its restore point, drops what it
    // carries, and the item enters target state 8. Without a cutscene the
    // pickup is collected at once (target state 4) or, with definition bit
    // 23, flies to its HUD counter, which shows the new count.
    void Collect(Entity* collector);

    // Slot 5 (0x00200D98): the base post-update, then the item's own
    // states: 1/2 wait for the activation delay, then fly to (state 5) or
    // blend onto (state 7) the linked entity, or settle on the ground; 5
    // flies to the holder's carry point and collects; 6 queues the HUD
    // flight; 7 blends the child link along linkPath; 8 the collected
    // treasure prompt; 9 kills the item.
    bool PostUpdate(float dt) override;

    ape::Vec3 hudPath[4]{};              // 0x1F0 screen-space Bezier points (0x220: the end)
    float hudFlightTime = 0.0f;          // 0x230
    Entity* linked = nullptr;            // 0x234
    float approachTime = 0.0f;           // 0x238 time of the state 5 flight
    float approachSpeed = 0.0f;          // 0x23C
    float field_240 = 2.0f;              // 0x240
    float field_244 = 1.0f;              // 0x244
    ape::world::ApeObj* hudTarget = nullptr;   // 0x248 HUD object the item flies to
    float field_24C = 0.0f;              // 0x24C the definition's field_1A8
    uint32_t linkedFlags = 0;            // 0x250 bit 28: the placement's flag (description +0xFD)
};

class TargetableA;

// Entity of TargetableDefB (vtable 0x00B14DE0 + 0x00B14F88/0x00B14FB0, 0x2C0
// bytes; constructor 0x00190158). Instances link into parent/child stacks and
// can be held by a TargetableA; the links only matter while the active
// minigame has its bit 30 set.

class TargetableB : public RigidBodyEntity {
public:
    // The definition's tuning, a dynamic copy of its template body, target
    // state 0 and the turret object (0x00190158).
    explicit TargetableB(const objects::TargetableBInstanceDesc& desc);
    ~TargetableB() override;
    bool Release(bool kill) override;                 // slot 10
    // Slot 21: the body (or, without one, the AI controller) follows the new transform.
    void SetTransform(const ape::Matrix34& m) override;
    void SetVelocity(const ape::Vec3& velocity) override;    // slot 34
    ape::Vec3 GetVelocity() override;                 // slot 35
    ape::Vec3 GetAimPoint() override;                 // slot 71
    bool CanBeDamaged() const override;               // slot 82
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    // Slot 88: shielded while a stacked child says so; on death the body is
    // dropped, the entity takes its object's local transform and enters state 8.
    bool Damage(float amount, Entity* source, uint32_t type) override;
    float ProjectileDamageScale() const override;     // slot 89
    // Slot 94: enters a state of layer 0 and records it.
    virtual void SetTargetState(int state);
    // Slot 95: the state of layer 0; slot 97 asks slot 95.
    virtual int GetTargetState();
    virtual int GetTargetState97();
    // Slot 96: called after a state change (0x001947B0). Entering state 1
    // without a body builds the target's capsule (see TargetableBCreateBody;
    // radius field_208, bottom field_208 - field_20C + 0.3, keyframed when
    // field_1EC is zero) in its own collision group on layer 9, owned by
    // this entity, lifts the world object by field_20C, places entity and
    // body there at rest, puts the body into the world, tells the skin's
    // shots the group and layer, and remembers the spot in field_230. State
    // 3 puts the body back on the restore transform and turns the heading
    // (and the wanted heading) to the entity's facing, then state 2 follows
    // (at once without a body). States 1 and 3 clear the state history.
    virtual void OnTargetStateChanged();
    // Slot 4: a target flagged to blow up kills itself (credited to the
    // player); dead targets in state 2 move on to 6. While the race HUD is
    // not holding everyone, states 0 -> 1, 3 -> 2, and state 2 drives (with
    // the grow-in scale running); then the scripted entity update.
    bool Update(float dt) override;
    // Slot 5 (0x001936E8): the scripted post-update, then (unless the race
    // HUD holds everyone, which only counts pausedTime) by target state:
    // 3 -> 2, 4 -> 3, 7 ends the update. State 2: a stacked target shows up
    // 0.1 s after entering the state; one that fell 50 units below its
    // spawn height for over a second dies (credited to player 0); after 4 s
    // a body that fell below -200 or (unstacked) rose a unit above the
    // camera stops updating, hidden; the body leaves the world beyond 15
    // units from the minigame's height and comes back within; the pending
    // "active" script state (0x80F43146) plays; after the definition's
    // lifetime (field_C0) state 4 follows, else the target sits on its
    // stack, aims its turret (unless a child forbids it, record field_34)
    // and keeps full health while a child shields it. State 8 (dead): the
    // entity takes its object's local transform, enters state 6 and tells
    // its AI (command 0x001FF464). State 6 stays hidden while the script's
    // "Destroy" state (0x879F2BDA) plays, then state 7.
    bool PostUpdate(float dt) override;
    float pausedTime = 0.0f;                 // 0x190 time the race HUD held the target
    float aliveTime = 0.0f;                  // 0x194 time in state 2 (against the definition's lifetime)
    bool activeScriptPending = false;        // 0x1B0 the script still has to enter 0x80F43146
    // State 2: drives the body toward the wanted heading at the throttle
    // (0x00195440).
    void UpdateDriving(float dt);
    // The body leaves the world with the flag and returns in state 2.
    void SetFlag80(bool on, int part = -1) override;                 // slot 23
    // Slots 25/26: the collision group of the body (kept at +0x19C).
    uint32_t GetRenderId() override;
    void SetRenderId(uint32_t id) override;
    // A kill order (message 0xD77F98D6 with argument 0x14FBC) destroys the entity.
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    // Slot 57: while stacking, a watcher whose script state 0xDC175839 has
    // the event named after this entity knocks it off its holder and
    // destroys it.
    bool AddWatcher(void* watcher) override;
    // @func 0x001946F0 TargetableB::RemoveWatcher
    void RemoveWatcher(void* watcher) override { Entity::RemoveWatcher(watcher); }
    // Turns the turret object toward the aim heading (about the up axis, on
    // top of the entity's rotation) and shows the firing flag on the skin
    // while it fires; dead or turret-less targets stop firing. Nothing
    // happens more than 15 units from the minigame's height (0x001933F0).
    void UpdateTurret();
    // 0x001893C0: a free target (not stacking, not on a parent, not driven
    // by its spawner) is sent off along `direction` (x/z) at 20 units/s.
    void Knock(const ape::Vec3& direction);
    ape::world::ApeObj* turretObject = nullptr;   // 0x1C8
    ape::Vec3 field_1D0{ 0.0f, 1.0f, 0.0f, 0.0f };   // 0x1D0 starts as the up axis
    bool field_1C4 = false;                  // 0x1C4 field_240 is collecting wall normals this frame (renormalised by the driving code)
    float turretHeading = 0.0f;              // 0x1E0 radians about the up axis
    float field_1E8 = 0.0f;                  // 0x1E8
    // 0x1EC..0x220: the definition's tuning (TargetableDefB +0xF0..+0x11C, +0xEC).
    float field_1EC = 0.0f;
    float field_1F0 = 0.0f;
    bool field_1F8 = false;
    float field_208 = 0.0f;
    float field_20C = 0.0f;
    float field_210 = 0.0f;                  // 0x210 leash radius around the spawn point (0: none)
    float field_214 = 0.0f;
    bool field_218 = false;
    float field_21C = 2.0f;                  // 0x21C
    float field_220 = 0.0f;                  // 0x220 the definition's field_EC: gravity factor of the body while driving
    ape::Vec3 field_230{};                   // 0x230
    ape::Vec3 field_240{};                   // 0x240 sum of the push directions of the contacts (walls, neighbours)
    // Steering set by the racer AI (sly/levels/ai/AIRacer.cpp): heading to
    // drive towards (radians about the up axis) and throttle (0..1).
    float wantedHeading = 0.0f;              // 0x1E4
    float throttle = 0.0f;                   // 0x224
    float aimRange = 0.0f;                   // 0x1F4 the turret aims at players closer than this
    uint32_t turretModel = 0;                // 0x1FC model name of the turret object (0: none)
    uint32_t shotDefName = 0;                // 0x200 definition spawned for each shot
    float fireRate = 0.0f;                   // 0x204 shots per second (0: never)
    float turretHeadingOffset = 0.0f;        // 0x290 added to the body heading by mounted racers; a stacked child spins it by its record's spinRate
    bool turretFiring = false;               // 0x250
    bool field_29D = true;                   // 0x29D NOTE: cleared by racer state 0x00241C53
    bool field_29E = false;                  // 0x29E NOTE: set by racer state 0x00241C53
    void* bodyAction = nullptr;              // 0x188
    uint8_t stateHistory[4] = {};            // 0x1B8 indexed by historyIndex
    uint32_t historyIndex = 0;               // 0x1BC
    Entity* refusedPartner = nullptr;        // 0x198 NOTE: refused for interactions of kind 0
    uint32_t collisionGroup = 0;             // 0x19C
    uint32_t field_1B4 = 0;                  // 0x1B4 NOTE: counts down once per update while alive
    hud::HudObject* raceHud = nullptr;       // 0x1C0 HUD element 0x2508CAD1, looked up on the first update
    bool killPending = false;                // 0x251 NOTE: the next update kills the target
    float growTime = 0.0f;                   // 0x2A4 scale grows from 0 to 1 over growDuration
    float growDuration = 0.0f;               // 0x2A8 0: no grow-in running
    // Slot 76: only in state 2 or from state 8 on.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    uint32_t InteractionOffer(int kind, Entity* other) override;
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    // Empty override of the +0x17C interface's slot 5.
    void Interface17CSlot5(const void* event) override;
    // +0x17C slot 0 (0x00196790, thunk 0x00197128): contacts of the body.
    // A stacking target ignores figures and the target holding it; young
    // targets do not bounce. Racing AI drives over low steps only. Walls
    // add their flat normal to field_240 and turn the wanted heading (or
    // hand a bounce to the racer AI); other targets of a different stack
    // and figures of kind 0x9472876D push it away; kind 0xE55F3BB2 marks it
    // for a kill.
    void OnStep(const void* event) override;
    // Turns field_1E8 toward wantedHeading the short way by `factor` of the
    // gap, kept in [0, 2pi] (inline in 0x00195440 / 0x00196790).
    void TurnHeading(float factor);
    // field_240 += the flat direction from `other` (when not too close)
    // plus `normal`; the wanted heading follows it and the heading turns.
    void PushAwayFrom(const Entity* other, const ape::Vec3& normal);
    const TargetableDefB* Def() const { return static_cast<const TargetableDefB*>(def); }
    // Slot 36: the rigid body.
    ape::world::ApeObj* GetRenderObject() override;
    // @func 0x0074F670 TargetableB::Slot56
    int Slot56() override { return 1; }
    // Slot 72: field_1A0; slot 73: straight down, 7 units (NOTE: slot names
    // come from the characters).
    ape::Vec3 GetUpVector() override;
    ape::Vec3 GetSideVector() override;
    // Slot 99: empty. NOTE: no caller known.
    virtual void Slot99();
    // Empty overrides of the +0x17C interface's slots 6/7 (primary slots 101/100).
    void Interface17CSlot6(const void*) override;
    void Interface17CSlot7() override;
    // Primary slot 103 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;
    ape::Vec3 field_1A0{};                   // 0x1A0 returned by slot 72
    // Predicate the minigame uses: not a stackable target (type bit 9), or
    // neither held nor (when stacking) on a parent (0x0018E9FC).
    static bool IsFreeTarget(Entity* entity);
    // Descendant of `object` (or itself) whose definition's model name is
    // `model` (0x001918B0).
    static ape::world::ApeObj* FindObjectByModel(ape::world::ApeObj* object, uint32_t model);
    // Takes `child` off this entity's child list; once the last one has
    // gone the stacking records of the next level are spawned (0x00191944).
    void DetachChild(TargetableB* child);
    // Spawns a stacked target for every stacking record of `level` (its
    // field_38), on the object of its model below this one.
    void SpawnStackLevel(int32_t level);
    // Slot 2: spawns a stacked target for every stacking record of the
    // definition that asks for one (field_38 zero), on the object of its
    // model below this one (0x001962F0).
    void OnSpawn() override;
    // Places a stacked target on its holder (0x00191128).
    void PlaceOnStack();
    // The point farthest from `origin` among `start`, the position of
    // `target` and (recursively) those of its stacked children (0x0019521C).
    static ape::Vec3 FarthestPoint(const TargetableB* target, const ape::Vec3& origin, const ape::Vec3& start);
    // Whether the target's body should collide with `other` (0x00197430):
    // stacked targets collide only with targets of another stack (and only
    // while field_29D is set and neither is stacking); entities of
    // definition 0x02D45643 never collide; those of definition 0x961B6157
    // are let through for a while near the target's spawn point.
    bool CollidesWith(const Entity* other);

    ape::ApeTArray<TargetableB*> children;   // 0x254
    TargetableB* parent = nullptr;           // 0x268
    const TargetStackInfo* stackInfo = nullptr;   // 0x26C
    ape::world::ApeObj* stackObject = nullptr;   // 0x270 object the stacked target sits on (the holder's parent, else the holder)
    ape::Vec3 stackOffset{};                 // 0x280 the holder's local translation (zero without a parent)
    float field_294 = 0.0f;                  // 0x294 the stacking record's spin rate
    TargetableA* holder = nullptr;           // 0x298
    bool stacking = false;                   // 0x29C
    bool placedByHolder = false;             // 0x29F set each frame the holding figure places it
    bool freezeWhenOrphaned = false;         // 0x2A0 NOTE: stops updating when its parent goes away
    int32_t stackLevel = 0;                  // 0x2AC level of the stacking records spawned last
    bool flashVisible = false;               // 0x2B0 visibility before the flash pass
    bool flashing = false;                   // 0x2B1
    float flashTime = 0.0f;                  // 0x2B4
    uint8_t flashFade[4] = {};               // 0x2B8 fade record
    // Slot 14: blinks five times a second while flashing; dead targets are
    // hidden and at once shown again (as on the console).
    void UpdateFade() override;
};

// Entity of TargetableDefA (vtable 0x00B14B98 + 0x00B14D48/0x00B14D70,
// 0x6C0 bytes; constructor 0x0017DD90): the minigame figure that can hold a
// TargetableB. Six world objects (0x00F6498C..0x00F649A0) are shared by all
// instances.
class TargetableA : public RigidBodyEntity {
public:
    // Casts a ray of `length` from `from` along `direction` and keeps the
    // nearest hit closer than `*distance` (set to 10000 here) on a body that
    // is not this entity's own and whose layer is not 5, 6 or 16. Hits on
    // entity bodies count only with `includeEntities`. Fills the hit point,
    // normal, distance and (optionally) the hit entity; true when a hit was
    // kept (0x0017F430).
    bool CastRay(const ape::Vec3& from, const ape::Vec3& direction, ape::Vec3& hitPoint, ape::Vec3& hitNormal,
                 float* distance, bool includeEntities, float length, Entity** hitEntity = nullptr) const;
    // Slot 57: a watcher with an anim script is sent to its "figure" state
    // (0x2DA34781 unless the figure looks for a model, else 0x047034DE)
    // while nothing is held; refused when such a state exists.
    bool AddWatcher(void* watcher) override;
    static constexpr int kSharedObjects = 6;
    // Shared materials, counted by every instance; cleared when the last
    // instance goes: 0-3 the path ribbon (one per pulse frame), 4 the
    // captured area, 5 the figure's tail.
    static agl::AglMaterial* s_sharedObjects[kSharedObjects];

    // 0x0017DD90: the description's and then the definition's tuning, the
    // body (a dynamic copy of the definition's template), target state 0,
    // the model child and the aim beam, the shared materials (created by
    // the first figure, counted by every one), the listener groups and the
    // health the System Cracker remembered for this model.
    explicit TargetableA(const objects::TargetableAInstanceDesc& desc);
    ~TargetableA() override;
    bool Release(bool kill) override;                 // slot 10
    // Slot 21: the body follows the new transform.
    void SetTransform(const ape::Matrix34& m) override;
    void SetVelocity(const ape::Vec3& velocity) override;    // slot 34
    ape::Vec3 GetVelocity() override;                 // slot 35
    ape::Vec3 GetAimPoint() override;                 // slot 71
    bool CanBeDamaged() const override;               // slot 82
    // Slot 88: shares the first player's health; nothing hurts in states 2
    // and 11 (destroyed) or from type-8 sources and what they fired.
    bool Damage(float amount, Entity* source, uint32_t type) override;
    // Slot 43: state changes by message; kills by the figure (or by what it
    // fired) raise the combo and pay out the victim's score.
    void HandleMessage(const EntityMessage& msg) override;
    void OnHitCategory0(EntityHitRecord& hit) override;
    // Impacts and environment hits count at most once per 0.25 s each.
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    float ProjectileDamageScale() const override;     // slot 89
    // Slot 94: enters a state of layer 0 and records it.
    virtual void SetTargetState(int state);
    // Slot 96: entry work of the new state (0x00188388).
    virtual void OnTargetStateChanged();
    // The body leaves the world with the flag and returns in state 3.
    void SetFlag80(bool on, int part = -1) override;                 // slot 23
    // Slot 25: the collision group of the body (kept at +0x19C).
    uint32_t GetRenderId() override;
    void* bodyAction = nullptr;              // 0x188
    uint8_t stateHistory[7] = {};            // 0x1B1 indexed by historyIndex
    uint32_t historyIndex = 0;               // 0x1B8
    Entity* refusedPartner = nullptr;        // 0x198 NOTE: refused for interactions of kind 0
    uint32_t collisionGroup = 0;             // 0x19C
    // Slot 95: the state of layer 0; slot 97 asks slot 95.
    virtual int GetTargetState();
    virtual int GetTargetState97();
    // Slots 104/105: empty.
    // @func 0x0018E0BC TargetableA::Slot104
    virtual void Slot104() {}
    // @func 0x0018E380 TargetableA::Slot105
    virtual void Slot105() {}
    // Slot 76: only in state 3 or from state 11 on.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;   // slot 76
    // Both answer with the definition's targeting flag for the kind.
    uint32_t InteractionOffer(int kind, Entity* other) override;
    uint32_t InteractionNeeds(int kind, Entity* other) override;
    const TargetableDefA* Def() const { return static_cast<const TargetableDefA*>(def); }

    // Child object of the figure's model whose model is `modelName` (+0x624),
    // or null (0x00185C9C).
    ape::world::ApeObj* FindModelPart() const;

    // A point that springs after an anchor on the figure (0x90 bytes; five
    // at +0x1C0 and one at +0x490, stepped at 1/60 s by UpdateFollowFrame):
    // the anchor is a fixed offset in the figure's frame snapped
    // down onto walkable ground.
    struct FollowPoint {
        // 0x0017F8E8: one step. The point stays within 3 units of the
        // anchor and is pulled to it by a damped spring (in `flat` mode only
        // in height: it keeps the anchor's x/z); its speed stays below 20.
        // A ray from 1 unit above the anchor down to 1 unit below it snaps
        // the anchor onto ground whose normal points up enough (y >= 0.6).
        void Step(const TargetableA& owner, const ape::Matrix34& frame, float dt);

        ape::Vec3 force{};          // +0x00 spring force of the last step
        ape::Vec3 anchor{};         // +0x10
        ape::Vec3 rest{};           // +0x20 where the spring pulls from
        ape::Vec3 position{};       // +0x30
        ape::Vec3 velocity{};       // +0x40
        ape::Vec3 offset{};         // +0x50 the anchor in the figure's frame
        float stiffness = 0.0f;     // +0x60
        float damping = 0.0f;       // +0x64
        float mass = 1.0f;          // +0x68
        int32_t flat = 0;           // +0x6C
        ape::Vec3 groundNormal{};   // +0x70
        bool grounded = false;      // +0x80
    };
    FollowPoint followPoints[5];             // 0x1C0
    FollowPoint followTail;                  // 0x490

    // A path the player draws with the figure (0x54-byte records listed at
    // +0x678). NOTE: the record's role is read from the figure's draw-mode
    // update (0x0018A570, not ported).
    struct Trail {
        ape::ApeTArray<ape::Vec3> points{16, nullptr, true};   // +0x00
        ape::ApeTArray<ape::Vec3> field_14{16, nullptr, true}; // +0x14
        float holdTime = 0.0f;               // +0x28 counts down in kTrail_Holding
        float field_2C = 0.0f;               // +0x2C cleared with every step; 1 - hitFraction after CastAlong
        float field_30 = 0.0f;               // +0x30 cleared with every step; hitFraction after CastAlong
        int32_t state = 0;                   // +0x34 TrailState
        uint32_t stepsLeft = 0;              // +0x38
        uint32_t step = 0;                   // +0x3C
        bool blink = false;                  // +0x44 toggled every frame in kTrail_Holding
        float pulseTime = 0.0f;              // +0x48
        int32_t pulseFrame = 0;              // +0x4C 0-3-0 over 1.2 seconds
        float elapsed = 0.0f;                // +0x50 time in kTrail_Growing

        enum TrailState : int32_t {
            kTrail_Growing = 1, kTrail_Stepping = 2, kTrail_Holding = 3, kTrail_Stepping4 = 4, kTrail_Done = 5,
        };
        // The last point follows `position`; a new one starts when it is more
        // than a unit from the one before, and points that sit on their
        // predecessor are dropped (0x0017FCE8).
        void AddPoint(const ape::Vec3& position);
        // Steps and timers of the trail, and the pulse frame (0x0017FF98).
        void Update(float dt);
        // The first segment that crosses a later one (in the horizontal
        // plane) becomes the step (and steps left); false when the path does
        // not cross itself (0x00182B68).
        bool FindCrossing();
        // 0x001825B8: casts along each segment of the path (from `owner`,
        // entities included) until something is hit. A scripted entity
        // hit goes to its anim script state 0xDC7411DB; one without that
        // state is killed (damage = its maximum health; stack blocks only
        // when their field_218 is set). The hit segment becomes the step
        // and the steps left, and the hit's fraction along it is recorded.
        // False when the path hits nothing.
        bool CastAlong(TargetableA* owner);
        // 0x00183F58: the path is cut back to the loop it closed at the
        // step's crossing: it starts at the point field_2C of the way from
        // the point after the step back to the step's point and goes on with
        // the points after the step; then CaptureInside.
        void CutAtStep(TargetableA* owner);
        // 0x00182D70: the path is closed into a loop held for a second
        // (fewer than 5 points: kTrail_Growing instead), triangulated in the
        // ground plane (field_14) and turned into a thin mesh shape; the
        // entities whose bodies it touches are caught: a scripted entity
        // with anim script state 0xDC7411DB goes there and bumps the int var
        // 0x63E2E1DC of the entity named by its var 0x92F6B529 (which then
        // goes to state 0xB700D707); others are killed as in CastAlong.
        void CaptureInside(TargetableA* owner);
        // 0x00181DDC: draws the path by state: whole (0 and 3, the loop
        // also fills the captured area while blinking on), or split at the
        // step into the part before and the part after it (2 and 4 as
        // electric bands, 1 with flared ends).
        void Draw() const;
        float hitFraction = 0.0f;            // +0x40 fraction along the step where CastAlong hit
    };

    TargetableB* held = nullptr;             // 0x520
    ape::world::ApeObj* model = nullptr;     // 0x52C
    // Aiming (written by code not ported yet; names from use).
    ape::Matrix34 aimFrame{};                // 0x540 frame the aim angle turns in
    ape::Vec3 smoothedUp{0.0f, 1.0f, 0.0f, 0.0f};   // 0x580 ground normal under the feet, eased
    bool aiming = false;                     // 0x590
    float facingAngle = 0.0f;                // 0x5A0 while aiming: radians from aimFrame's z axis towards its x axis
    // 0x00185D18: places the figure from its follow points. The base frame
    // is upright at the body's position (while aiming, facing aimFrame's z
    // axis, or y when z is near vertical, turned by facingAngle); the five
    // follow points and the tail (behind the model part, see
    // FindModelPart) step at 1/60 s. The figure stands at the first point,
    // tilted towards the eased average ground normal of the grounded points
    // and then towards the average direction from the first point to the
    // others (each kept within 0.5 of its anchor and raised by 4).
    void UpdateFollowFrame();
    float aimAngle = 0.0f;                   // 0x594 radians from aimFrame's z axis towards its x axis
    bool fireWhileAiming = false;            // 0x640 the weapon fires at the next chance
    // 0x00187178: once per frame: dead figures stop firing; while aiming the
    // model turns about the vertical towards aimFrame's z axis (its y axis
    // when z is near vertical) turned by aimAngle towards its x axis, in
    // its parent's space; the weapon fires at the next chance while
    // fireWhileAiming is set.
    void UpdateAim();
    uint32_t modelName = 0;                  // 0x624
    void* animScript524 = nullptr;           // 0x524
    ape::world::ApeObj* object_530 = nullptr; // 0x530 counted
    ape::ApeTArray<Trail*> trails;           // 0x678 paths drawn by the figure
    bool drawMode = false;                   // 0x628 the player draws paths with the figure
    bool drawing = false;                    // 0x641 a path is being drawn (the last of `trails`)
    // Clock of the path ribbons' wobble (0x00F649A4): every ribbon drawn
    // advances it by about 1/30 s; cleared when the last path is gone.
    static float s_trailClock;
    // Slot 14 (0x0018D200): the hit fade (unless blinking off), then the
    // paths and the glowing tail from the model through the model part to
    // the tail follow point while a target is held.
    void UpdateFade() override;
    // The tail ribbon (part of 0x0018D200).
    void DrawTail();
    // Ribbons along a list of path points (0x00180150 the electric band,
    // 0x00180E50 the same with flared ends); `flashStart`/`flashEnd` flash
    // the first/last segments in random colours.
    static void DrawPathRibbon(const Trail& trail, const ape::ApeTArray<ape::Vec3>& points, bool flashStart,
                               bool flashEnd, bool flared);
    // 0x0018A570: draw-mode update. Starts the figure's script 0x058837CF
    // once. In draw mode, pressing R1 or R2 (of the player controlling the
    // figure) starts a new path at the figure; while held, the path follows
    // the figure and costs 0.2 of player 0's power a frame (both players'
    // meters show it); the path ends when the button is let go or the power
    // runs out (state kTrail_Stepping back from its end), when it hits
    // something (kTrail_Growing), or when it closes on itself (near its
    // start after 3 points, or crossing itself: CaptureInside / CutAtStep).
    // Then every path steps, and finished ones (kTrail_Done) are dropped.
    void UpdateDrawing(float dt);
    HkArray<void*> field_68C;                // 0x68C
    ape::Vec3 teleportTarget{};              // 0x630 sender position of the "teleport" message
    uint32_t combo = 0;                      // 0x670 kills in a row, cleared by damage
    int32_t comboScore = 0;                  // 0x674 NOTE: read on the player 0 entity
    bool field_6A4 = false;                  // 0x6A4 set and cleared by messages
    bool startScriptPlayed = false;          // 0x6A5 the player-slot start state (0x63F / 0x65E / 0x26E3B129) went to the script
    // NOTE: written by code not ported yet (constructor / definition); read as
    // the gravity factor of the body built in state 1.
    float bodyGravityFactor = 1.0f;          // 0x5A4
    // Slot 96 pieces (0x00188388): each state's entry work.
    void CreateFigureBody();                 // state 1
    void ResetFollowPoints();                // state 3
    void StartPlay();                        // state 4
    void SnapTailToModelPart();
    Entity* lastThrown = nullptr;            // 0x6B0 entity of type bit 13 this figure fired
    float impactCooldown = 0.0f;             // 0x64C
    float environmentCooldown = 0.0f;        // 0x650
    ScriptedEntity* healthSource = nullptr;  // 0x6A8 NOTE: health is mirrored from it in mode 1
    int32_t healthMode = 0;                  // 0x6AC
    // Slot 79: in mode 1 the health goes to the source entity and is copied back.
    void AddHealth(float amount) override;
    // Slot 36: the rigid body.
    ape::world::ApeObj* GetRenderObject() override;
    // @func 0x0074F4E4 TargetableA::Slot56
    int Slot56() override { return 1; }
    // Slot 72: field_1A0; slot 73: straight down, 7 units.
    ape::Vec3 GetUpVector() override;
    ape::Vec3 GetSideVector() override;
    // Slot 99: empty. NOTE: no caller known.
    virtual void Slot99();
    // Empty overrides of the +0x17C interface's slots 5/6/7 (primary slots
    // 98/101/100).
    void Interface17CSlot5(const void* event) override;
    void Interface17CSlot6(const void*) override;
    void Interface17CSlot7() override;
    // Primary slot 102 / +0x17C slot 0: walls (bodies without an owner, flat
    // normals) push the figure away and lose their friction; figure kind
    // 0x9472876D slides too; stackable targets are remembered as touched
    // (the held one does not collide at all).
    void OnStep(const void* event) override;
    // Primary slot 103 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;
    ape::Vec3 field_1A0{};                   // 0x1A0 returned by slot 72
    ape::Vec3 wallPush{};                    // 0x5F0 sum of the horizontal wall normals touched
    float aliveTime = 0.0f;                  // 0x190 time in the per-frame update (every state but 10)
    float playTime = 0.0f;                   // 0x194 time in state 3 (the definition's field_C0 limits it)
    bool playStartPending = false;           // 0x1B0 the script goes to 0x80F43146 at the next state-3 update
    // The aim beam (object_530): it starts 1 above the figure and runs
    // beamLength along the aim (bending along walkable slopes); its end is
    // eased into beamPosition.
    ape::Vec3 beamPosition{};                // 0x600
    float beamShowTime = 0.0f;               // 0x610 the beam stays shown while positive (1 s after firing)
    uint32_t beamGeometry = 0;               // 0x614 geometry instance cloned as the beam
    float beamLength = 0.0f;                 // 0x618
    uint32_t field_620 = 0;                  // 0x620 the description's field_114
    bool beamOnGround = false;               // 0x61C the beam end drops onto the ground and tilts with it
    // 0x001867D8: places and shows the aim beam (see above).
    void UpdateBeam(float dt);
    // Slot 5 (0x00187690): per-frame state handling. State 200 hides the
    // figure, 9 -> 10, 5 -> 4, 4 -> 3; in state 3 the figure plays (until it
    // falls out of the world or the definition's play time runs out: state
    // 5): follow points, aim, beam, and the held target sits on the model
    // part (or its stack object); state 2 only follows. State 10 ends the
    // entity (false).
    bool PostUpdate(float dt) override;
    // The held target placed on the figure (part of PostUpdate).
    void PlaceHeld();

    // Movement (System Cracker figure): the body is pushed by forces in the
    // ground plane and the facing turns on a damped spring towards
    // wantedAngle.
    float engineLevel = 0.0f;                // 0x528 eased stick strength; drives the engine sound's rate
    float wantedAngle = 0.0f;                // 0x598 radians, atan2(x, z) of the wanted direction
    float turnRate = 0.0f;                   // 0x59C radians per second (within +-2 pi)
    float moveForce = 0.0f;                  // 0x5A8
    float moveDamping = 0.0f;                // 0x5AC
    float brakeDamping = 0.0f;               // 0x5B0 used without stick input
    float turnDamping = 0.0f;                // 0x5B4
    float turnStiffness = 0.0f;              // 0x5B8
    ape::Vec3 groundPoint{};                 // 0x5C0 1 above the ground under the figure
    bool onGround = false;                   // 0x5D0
    // The point under the figure while it stands on the ground, else its position.
    // @func 0x0077CDC0 TargetableA::GroundOrPosition
    ape::Vec3 GroundOrPosition() const
    {
        const ape::Vec3& p = onGround ? groundPoint : transform.translation;
        return {p.x, p.y, p.z, 0.0f};
    }
    ape::Vec3 smoothedMove{};                // 0x5E0 eased move direction
    float appearTime = 0.0f;                 // 0x644 state 200: time left before play (state 3)
    float introTime = 0.0f;                  // 0x648 state 7: runs at twice the frame time
    ape::Vec3 introStart{};                  // 0x660 state 7: where the flight towards the camera starts
    bool flashVisible = false;               // 0x698 visibility before the flash pass
    bool flashing = false;                   // 0x699 while set (and alive) flashTime runs
    float flashTime = 0.0f;                  // 0x69C
    uint8_t flashFade[4] = {};               // 0x6A0 fade record
    // Slot 4 (0x0018BC90): per-frame state handling before the scripted
    // update: 0 -> 1 -> 4 -> 3; state 2 walks to teleportTarget; state 3
    // plays while the System Cracker game runs (control, drawing,
    // cooldowns, touched targets); state 7 flies the figure in front of the
    // camera, 8 spins the model, 200 pushes it for appearTime and then plays.
    bool Update(float dt) override;
    // 0x0018ADA0: player control: the left stick (kept from pushing the
    // figure off the screen) moves and turns it, with the engine sound
    // following the stick; the figure snaps 1 above the ground, slides along
    // walls, and the right stick aims (firing while it is pushed).
    void UpdateControl(float dt);
    // 0x00189F48: walks towards teleportTarget (x/z).
    void MoveTo(float dt);
    // 0x00189B20: pushes the figure along the x/z of teleportTarget (used as
    // a direction here) with a thousandth of moveForce.
    void Push(float dt);
    // 0x00189590: the stackable targets touched this frame (field_68C): a
    // free stack base is picked up onto the model part (when nothing is
    // held); anything else hits the figure (category 1, while it plays) and
    // is killed (field_29E) or knocked away; the list is emptied.
    void ProcessTouched(float dt);
    // facingAngle advances by turnRate and wraps into [0, 2 pi).
    void AdvanceFacing(float dt);
    // The turn spring (shared by MoveTo and UpdateControl): `strength` of the
    // input, its direction (x/z), the body's speed.
    void SteerFacing(float strength, float dirX, float dirZ, float speed, float dt);
    // State 7 (part of Update).
    void UpdateIntro(float dt);
    // The model turns half a turn a second about the vertical (states 7/8).
    void SpinModel(float dt);
};

// Definition of CompoundEntity (the Bentley alter ego).
using CompoundEntityDef = AlterEgoBentleyDef;

class AlterEgoBentleyState;

// The Bentley alter ego entity (built by AlterEgoBentleyDef's spawn
// 0x0016BF00, "AlterEgo_Bentley"): owns its eleven power-up states and two
// Havok pointer arrays
// (vtable 0x00B14730 + 0x00B148CC/0x00B148F4). Registered in entity list B
// and on the world's transform callback list while alive.
// NOTE: the class keeps the descriptive name it was given first.
class CompoundEntity : public RigidBodyEntity {
public:
    // 0x0016BF00: the eleven power-up states, a dynamic clone of the
    // definition's template body (own collision group, layer 8, mass 100,
    // owner properties, contact listener), level 0 shown on the HUD, the
    // two prop listener groups and the running minigame's score.
    explicit CompoundEntity(const objects::CompoundEntityInstanceDesc& desc);
    // Sub-objects deleted with the entity (virtual deleting destructor).
    // The power-up states (AlterEgoBentley.h) are the entity's parts.
    using Part = AlterEgoBentleyState;
    // Enters power-ups 0..`level` and records the level (0x00175B60).
    void SetPartLevel(uint32_t level);
    // The minigame is over (prop state 16, once): a minigame with flags1C
    // bit 5 grants trophy 0xB2308356 while its byte +0x105 is clear
    // (0x00175CF0). NOTE: name from the state; the caller sets buffFlags
    // bit 24 first.
    void FinishMinigame();
    // Sets buffFlags bit 24; setting it finishes the minigame.
    // NOTE: name from use (a minigame calls it).
    // @func 0x0077D09C CompoundEntity::SetMinigameOver
    void SetMinigameOver(bool over)
    {
        buffFlags = (buffFlags & ~0x01000000u) | (over ? 0x01000000u : 0u);
        if (over)
            FinishMinigame();
    }
    // buffFlags bit 24 (see SetMinigameOver).
    // @func 0x0077D0FC CompoundEntity::IsMinigameOver
    bool IsMinigameOver() const { return (buffFlags & 0x01000000u) != 0; }
    // Clears `object` from the first Havok pointer array (0x0016DCF0).
    void ForgetHavokObject(void* object);
    // Runs the scale pulse (+0x2B8 timer of +0x2BC seconds): the entity
    // swells and wobbles back to its size (0x00173208).
    void UpdateScalePulse(float dt);
    // Sets a bomb off around the Bentley (0x00172BD0).
    void DropBomb();
    // Plays a power-up effect on the character component unless the entity
    // is dead with its death effect showing; remembers the effect (0x0016CDE8).
    void PlayPowerUpFx(uint32_t fx);
    // Slot 12: the entity transform, then the two turret bones 0x5039FCD2
    // and 0x5039FCCC are tilted about their X axis by aimAngle; the world
    // object and its children are refreshed (0x00170650).
    void UpdateTransform(float dt) override;

    ~CompoundEntity() override;
    // Slot 4 (0x00173390): the per-frame update of the hacking shooter ship
    // (see CompoundUpdate.cpp).
    bool Update(float dt) override;
    // Slot 5 (0x00170E90): the weapon's firing point follows aimAngle, then
    // the ship's state machine (see CompoundUpdate.cpp).
    bool PostUpdate(float dt) override;
    bool Release(bool kill) override;                 // slot 10
    void SetFlag80(bool on, int part = -1) override;                 // slot 23
    void SetVelocity(const ape::Vec3& velocity) override;    // slot 34
    ape::Vec3 GetVelocity() override;                 // slot 35
    // Slot 21: also moves a body that is in the world (shifted by
    // s_bodyOffset), puts it on layer 8 of the Bentley's collision group and
    // marks the entity as a player.
    void SetTransform(const ape::Matrix34& m) override;
    // Offset of the body from the entity (0x010419A0). NOTE: a static
    // initialised to zero and never written; probably a debug tweak.
    static ape::Vec3 s_bodyOffset;
    bool CanBeDamaged() const override;               // slot 82
    // Collisions and projectiles also record the direction they came from.
    void OnHitCategory0(EntityHitRecord& hit) override;
    // Impacts (without the ReceiveHit check) also mark hits from the
    // 0x659234F5 definition in the buff flags (bit 23).
    void OnHitCategory1(EntityHitRecord& hit) override;
    // Blasts, without the ReceiveHit check.
    void OnHitCategory2(EntityHitRecord& hit) override;
    // Environment hits (category 3, 0x0016FD78) mark the buff flags (bit 23)
    // and push the body (dynamic bodies only) along the hit direction. One
    // without a source (a level hazard) rewinds a running shooter camera at
    // least a unit back along its spline and then hurts at most once until
    // a sourced hit clears hazardCooldown; that also drops the hacking
    // shooter's checkpoint.
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    // Slot 88: the Bentleys of both players share the first player's health;
    // nothing hurts while a timed buff runs or from type-10 sources.
    bool Damage(float amount, Entity* source, uint32_t type) override;
    // Slot 43: a dying entity is forgotten by both Bentleys; its score
    // (times the part level) goes to player 0 when this Bentley killed it.
    void HandleMessage(const EntityMessage& msg) override;
    // Slot 14: while alive and flashing, blinks twice a second.
    void UpdateFade() override;
    // Slot 69: the shared target (see s_target).
    // @func 0x0017574C CompoundEntity::GetTrackedTarget
    Entity* GetTrackedTarget() override { return s_target; }
    // @func 0x00175740 CompoundEntity::SetTarget
    static void SetTarget(Entity* target) { s_target = target; }
    // Nearest entity of definition 0x659234F5 the Bentleys go for (0x00F64988).
    static Entity* s_target;
    float ProjectileDamageScale() const override;     // slot 89
    // Heading (degrees, 0..360) from the entity to a hit position.
    float HeadingTo(const ape::Vec3& point) const;
    // Slot 99: 6 puts the body into the world, 4 takes it out (forgetting
    // its contacts), 3 rewinds a shooter camera to the Bentley.
    virtual void SetPropState(int32_t state, uint32_t arg);
    // Slot 100: sets the velocity that brings the body to `target` in `dt`.
    virtual void DriveTowards(const ape::Vec3& target, float dt);
    void* bodyAction = nullptr;              // 0x188
    int32_t propState = 0;                   // 0x18C 6: body active
    float stateTime = 0.0f;                  // 0x190 seconds of PostUpdate (cleared by state 6)
    float playTime = 0.0f;                   // 0x194 seconds played in state 6 (limit: the definition's field_C0)
    float field_198 = 0.0f;                  // 0x198 2 once the body exists, 0 from state 5. NOTE: not read here
    // 0x2E0 heading (degrees) of the last hit, -1 once the hit indicator
    // showed it.
    float hitHeading = -1.0f;
    const PropDamageSettings& DamageSettings() const;
    // Empty overrides of the +0x17C interface's slots 5 and 6.
    void Interface17CSlot5(const void* event) override;
    void Interface17CSlot6(const void*) override;
    // +0x17C slot 0 (primary slot 96): counts contacts per touching body;
    // bodies of type bit 10 entities do not collide with the Bentley.
    void OnStep(const void* event) override;

    // Tuning record the minigame hands over (0x003F2BA0).
    struct Tuning {
        uint8_t field_00[0x0C];
        // +0x0C/+0x10 speed of the shooter camera with the ship at the
        // left / right screen bound (interpolated between).
        float cameraSpeedLeft;
        float cameraSpeedRight;
        float screenMin;           // +0x14 bounds of screenPos (x and y)
        float screenMax;           // +0x18
        float speedScale;          // +0x1C
    };
    // @func 0x00172B78 CompoundEntity::SetTuning
    void SetTuning(const Tuning* record) { tuning = record; speedScale = record->speedScale; }
    const Tuning* tuning = nullptr;  // 0x1F0
    uint32_t collisionGroup = 0;   // 0x1F4 system group of the body (allocated by the spawn)
    HkArray<void*> touchingBodies; // 0x1FC bodies the Bentley's body touched
    HkArray<int32_t> contactCounts; // 0x208 contact points seen per touching body
    Part* parts[11] = {};          // 0x214
    // 0x250: set by the hacking shooter's start (0x003F2BA0) to the ship's
    // starting transform. NOTE: not read in the port.
    ape::Matrix34 startTransform{};
    // Fields the constructor sets whose use is not ported yet.
    ape::Vec3 field_1A0{};         // 0x1A0
    // 0x1B0 the steered point on screen (x/y in 0..1, kept within the
    // tuning's screen bounds); the ship flies to where it projects onto the
    // z = 0 play plane.
    ape::Vec3 screenPos{0.2f, 0.5f, 0.0f, 0.0f};
    ape::Vec3 screenVelocity{};    // 0x1C0 screen units per second from the stick
    ape::Vec3 field_1D0{};         // 0x1D0 zeroed with screenVelocity. NOTE: not read here
    ape::Vec3 bodyCenter{};        // 0x1E0 centre of mass of the body (state 6)
    // 0x240 the second skin-kind component (a weapon) aimed at s_target
    // while the ship fires; found by PostUpdate state 4.
    components::WeaponComponent* targetWeapon = nullptr;
    uint32_t pipsPerLevel = 5;     // 0x298 POW pips that make a level
    float aimAngle = 0.0f;         // 0x2E4 degrees of the right stick above the horizontal
    float hitIndicatorTime = 0.0f; // 0x2E8 the hit indicator shows again once this ran out
    uint32_t field_19C = 0;        // 0x19C the instance description's field_C8
    // Bits of buffFlags.
    enum BuffFlags : uint32_t {
        kBuff_HitLastFrame = 1u << 22,  // copy of kBuff_Hit from the previous update
        kBuff_Hit          = 1u << 23,  // impacts / environment hits this frame
        kBuff_MinigameOver = 1u << 24,  // see SetMinigameOver
        kBuff_Shield       = 1u << 25,  // the charge buff (AlterEgoBentleyScriptStateB) runs
        kBuff_Damaged      = 1u << 26,  // Damage took health since the last update
    };
    uint32_t buffFlags = 0;        // 0x290
    uint32_t powPips = 0;          // 0x294 pips shown on the POW meter
    uint32_t partLevel = 0;        // 0x29C also counts the timed buff's charges used
    // Plays the POW script of the part level (0x1F247ABD + level) and shows
    // the pips on the POW meter; a hidden meter is switched on for the
    // script and off again (and off in a pause menu) (0x0016BA60).
    void RefreshPowMeter();
    // Sets the POW pips (0x001753C0): a full meter (or the level-up cheat)
    // raises the part level by one (intro script, level script of the
    // player's row, the new power-up entered, the leftover pips kept;
    // at level 10 the meter stays full). The newly gained pips play their
    // pip scripts and a gain starts the scale pulse.
    void SetPower(uint32_t pips);
    int32_t hudLevel = 0;          // 0x2A0 level the HUD scripts last showed
    int32_t lastLevel = 0;         // 0x2A4 level passed last time
    // Runs the HUD level scripts: 0x71BDF629 with the new and old level
    // (and `force`) when the shown level changes or `force`, then the
    // level-up (0xCFEA51A0) or level-down (0xB95487FE) script. While goal
    // 0x0978863C is tracked the shown level is 11 (0x0016B248).
    void ShowLevel(int32_t level, bool force);
    uint32_t scriptLevel = 0;      // 0x2A8
    float speedScale = 1.0f;       // 0x2AC
    float buffRate = 0.0f;         // 0x2B0
    uint32_t lastFx = 0;           // 0x2B4 effect last played (0x03DE9A54 = the death effect)
    float pulseTimer = 0.0f;       // 0x2B8
    float pulseTime = 0.0f;        // 0x2BC
    float pulseBase = 1.0f;        // 0x2C0 eases toward 1
    float pulseScale = 1.0f;       // 0x2C4
    float pulseAmplitude = 0.0f;   // 0x2C8
    float pulseFrequency = 0.0f;   // 0x2CC
    uint32_t skinLevel = 0;        // 0x2D0
    uint32_t bombs = 0;            // 0x2D4 bombs carried (at most three)
    // Sets the bombs carried (clamped to three), shows that many bomb icons
    // of each player's HUD row, and in two-player games gives the other
    // player's Bentley the same count (0x0016B5F0).
    void SetBombs(uint32_t count);
    uint32_t skinCount = 0;        // 0x2D8
    uint32_t killCount = 0;        // 0x2EC kills since the last damage
    bool flashVisible = false;     // 0x2F8 visibility before the flash pass
    bool flashing = false;         // 0x2F9
    // Alive and flashing (the blink after a hit).
    // @func 0x0074DA78 CompoundEntity::IsFlashing
    bool IsFlashing() const { return health > 0.0f && flashing; }
    float hazardCooldown = 0.0f;   // 0x308 1 after a hazard hurt, 0 after a sourced hit (OnHitCategory3)
    float flashTime = 0.0f;        // 0x2FC
    uint8_t flashFade[4] = {};     // 0x300 fade record
    uint8_t field_30C = 0;         // 0x30C cleared by state 6
    uint32_t field_310 = 0;        // 0x310 cleared by state 6
    int32_t score = 0;             // 0x2F0 NOTE: read on the player 0 entity
    int32_t shipIndex = 0;         // 0x2F4 local player the hacking shooter gave the ship to
    int32_t playerIndex = 0;       // 0x304 player this Bentley belongs to
    // Slot 79: the second player's Bentley shares the first player's health.
    void AddHealth(float amount) override;
    // Slot 36: the rigid body.
    ape::world::ApeObj* GetRenderObject() override;
    // Slot 72: (0.5, 0.5, 0.5). NOTE: the slot name comes from the characters.
    ape::Vec3 GetUpVector() override;
    // Slot 95: empty. NOTE: no caller known.
    virtual void Slot95();
    // Primary slot 98 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;

private:
    // Parts of Update.
    void UpdateParts(float dt);
    void ShowHitIndicator();
    void TakeDamageLevelLoss();
    void EnsureAnimController();
    // State 6 with the body off screen: hurt, rewind (false: the update ends here).
    bool HandleOffScreen(float dt, bool& result);
    void RamTouchedBodies();
    // Right stick: aim (and face) left or right; true while aiming.
    bool UpdateAim(const ape::Vec3& aim);
    void PlayMoveAnim(const ape::Vec3& stick, bool aiming);
    void MoveScreenPos(const ape::Vec3& stick, float dt);
    void ClampScreenPos();
    void FlyToScreenPos(float dt);
    // Where screenPos meets the z = 0 plane seen from the game camera; false
    // while the camera is below kMinCameraHeight.
    bool ProjectScreenPos(ape::Vec3& out) const;
    // PostUpdate parts.
    void AimFirePoint(components::WeaponComponent& weapon);
    void PostUpdateFinished();
    void PostUpdateRewind();
    void PostUpdateStart();
    void PostUpdateSpawn(const ape::Vec3& onPlane);
    void PostUpdatePlay(float dt);
    void PlaceBodyAtStart();
    void CreateBody();
    void FinishBodySetUp();
    void FindPlayerIndex();
};

// Copies a matrix with the w lanes of its four rows cleared. The prop and
// target modules each carry an out-of-line copy of this assignment.
void CopyMatrixClearW(ape::Matrix34& out, const ape::Matrix34& in);

} // namespace entity
} // namespace sly

// openTIT - The physical entity base and its definition base.
//
// Projectiles and other free-moving objects derive from a physical entity
// (console vtable 0x00B12CD8 + 0x00B12E78/0x00B12EA0, code 0x000E9BA0-
// 0x000EE000) that owns a Havok rigid body, optionally a second body on the
// trigger layer and two Havok actions, and can carry another entity spawned
// from its definition. Its definition (vtable 0x00B12C88, destructor
// 0x000E9820) owns the collision shape and the damage scales.
//
#pragma once

#include "sly/entity/Entity.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/game/AudioSystem.h"

namespace sly {
namespace components { class OffscreenMarkerComponent; }
namespace objects { struct PhysicalInstanceDesc; }
namespace entity {

// The fields a physical definition shares with its description (description
// +0xA8..+0x157 = definition +0xC0..+0x177). Unnamed ones carry the
// attribute hash they are read from.
struct PhysicalDefFields {
    float gravityScale = 1.0f;               // 0xC0 attribute 0xCEDD379A
    float field_C4 = -1.0f;                  // 0xC4 attribute 0x43B894DB
    float field_C8 = 1.0f;                   // 0xC8 attribute 0xFA012435 (not negative)
    // Damage taken per hit category (0 = immune).
    float impactScale = 0.0f;                // 0xCC category 1 (attribute 0x824F3B6F)
    float blastScale = 0.0f;                 // 0xD0 category 2 (attribute 0xAD6099F3)
    float meleeScale = 1.0f;                 // 0xD4 category 3 (attribute 0x825857B0)
    float projectileScale = 1.0f;            // 0xD8 category 4 (attribute 0x86D97BF8)
    float field_DC = 1.0f;                   // 0xDC attribute 0x6D6DEDAC
    float field_E0 = -1.0f;                  // 0xE0 attribute 0x48110963
    ape::Vec3 angles{};                      // 0xF0 attribute 0xBCEEA49F (degrees in the file)
    float rollRate = 0.0f;                   // 0x100 radians per second about the forward axis (flag 22; 0x0026F042, degrees)
    float field_104 = 0.0f;                  // 0x104 attribute 0x287EDCD7 (degrees in the file)
    float field_108 = 0.0f;                  // 0x108 attribute 0xE6233EB6
    float field_10C[2] = {};                 // 0x10C attribute 0x0D13FD3F (second: degrees, halved)
    float field_114 = 0.0f;                  // 0x114 attribute 0x38D66ECB
    float field_118 = 0.0f;                  // 0x118 attribute 0x6C01B0DC
    float field_11C = 0.0f;                  // 0x11C cosine of attribute 0x7DEAD86B (degrees; -1 outside 0..360)
    float field_120 = 0.0f;                  // 0x120 attribute 0x717526C2
    float field_124 = 0.0f;                  // 0x124 attribute 0x56C86E35 (degrees in the file)
    float field_128 = 0.0f;                  // 0x128 attribute 0xDD16AC83
    float launchValue = 0.0f;                // 0x12C handed to the anim script on launch (0x263F3CA1)
    float field_130 = 0.0f;                  // 0x130 attribute 0xF4521F7F, squared
    float field_134 = 0.0f;                  // 0x134 attribute 0xA11783B1, squared
    float field_138 = 0.0f;                  // 0x138 attribute 0xF58DBE1F
    uint32_t impactSoundName = 0;            // 0x13C hash 0x2D9FE345
    uint32_t field_140 = 0;                  // 0x140 hash 0xC8E6EA68
    uint32_t carriedDefName = 0;             // 0x144 definition of the carried entity (0x51D7D9E6), 0 for none
    uint32_t field_148 = 0;                  // 0x148 hash 0x64129428
    uint32_t field_14C = 0;                  // 0x14C hash 0x632DA119
    // 0x150 child element 0x03C599D8: four floats and a bool; +0x161 marks
    // that the element was given.
    float field_150[4] = {};                 // 0x150 attributes 0x77C17F6F, 0x9D9B30D5, 0x6CA62860, 0x6CA62772
    bool field_160 = false;                  // 0x160 attribute 0xB38E5179
    bool hasField150 = false;                // 0x161
    // 0x164 child element 0x1DD0B478 (sets flag 18): attributes 0xC40CA429,
    // 0x17D91276, 0x52EB1B8F.
    float field_164[3] = {};
    uint32_t damageTypes = 0;                // 0x170 bit per damage type (child element 0x7C28C95E)
    uint32_t defFlags = 0;                   // 0x174 PhysicalEntityDef::Flags (bits 9-31)
};

// Description of physical definitions (ScriptedEntityDefDesc + 0x124 bytes).
struct PhysicalEntityDefDesc : ScriptedEntityDefDesc, PhysicalDefFields {
    // The defaults the loader's "projectile" class starts from (the console
    // initialiser 0x0074596C with constant arguments; NOTE: the values it
    // takes from the stack are not recovered and stay at their defaults).
    explicit PhysicalEntityDefDesc(const EntityDefDesc& loader);
    // Scripted attributes, then the physical ones; the description's
    // current values (or a physical parent's) are the defaults (0x000C4020).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);

    ape::Vec3 offset{};                      // 0x80 attribute 0x63662D61
    const char* bodyName = "";               // 0x90 "colObjName": rigid body of the level's physics data
    float mass = -1.0f;                      // 0x94 attribute 0x0023FEF4
    float friction = -1.0f;                  // 0x98 attribute 0xD9BA76FA (negative: the body's)
    float restitution = -1.0f;               // 0x9C attribute 0x5AF2884A
    float linearDamping = -1.0f;             // 0xA0 attribute 0xA1FDE21D
    float angularDamping = -1.0f;            // 0xA4 attribute 0x8933D0E0
};

class PhysicalEntityDef : public ScriptedEntityDef, public PhysicalDefFields {
public:
    // Copies the description and builds the rigid body the entities clone
    // (0x000C30E8).
    explicit PhysicalEntityDef(const PhysicalEntityDefDesc& desc);
    ~PhysicalEntityDef() override;

    // Fall acceleration of the entity's body: the physics world's gravity
    // scaled by the definition, nothing without a collision shape.
    float FallAcceleration() const;
    // Slot 3: the collision shape's box at the identity transform, or the
    // entity default without a shape.
    void GetBounds(ape::Aabb& out) const override;
    // Slot 7: a PlainPhysicalEntity from the placement (0x000EAC88).
    Entity* Spawn(EntityPlacement* placement) override;

    // Definition flags (+0x174).
    enum Flags : uint32_t {
        kDefFlag_NoKind2Interaction = 1u << 9,
        kDefFlag_DieOnHit           = 1u << 10,   // NOTE: name from use (SweepTo)
        kDefFlag_HighQuality        = 1u << 11,   // the body gets Havok quality type 6
        kDefFlag_NoInteraction      = 1u << 15,
        kDefFlag_Field164           = 1u << 18,   // child element 0x1DD0B478 given
        kDefFlag_SecondAction       = 1u << 28,   // the body gets the second action (vtable 0x00B138B8); it steers to the target
        kDefFlag_TurnFlat           = 1u << 27,   // steering only turns in the ground plane
        kDefFlag_KeepTarget         = 1u << 19,   // an unsteered entity keeps its target outside the cone
        kDefFlag_DestroyFarFromOwner = 1u << 20,  // too far from the owner: destroyed (else removed)
        kDefFlag_FaceMotion         = 1u << 22,   // NOTE: name from use (SweepTo)
        // Contact handling of the main body (HandleBodyContact).
        kDefFlag_HitFlag3C          = 1u << 12,   // copied to byte +0x3C of the projectile hit. NOTE: meaning unknown
        kDefFlag_DropTargetOnHit    = 1u << 13,   // hitting an entity forgets the target
        kDefFlag_IgnoreOwner        = 1u << 14,   // passes through the entity that launched it
        kDefFlag_DestroyOnPhysical  = 1u << 16,   // touching another physical entity destroys it outright
        kDefFlag_PassTypeBit6       = 1u << 17,   // passes through entities of type bit 6
        kDefFlag_StickToHit         = 1u << 21,   // attaches its object to the object (bone) it hit
        kDefFlag_KeepOnScreen       = 1u << 23,   // an undamaging contact only ends it off screen
        kDefFlag_SurviveContact     = 1u << 24,   // contacts never end it
        kDefFlag_Bounce             = 1u << 25,   // bounces off the first surface it meets
        kDefFlag_Reflectable        = 1u << 26,   // entities that reflect projectiles (slot 90) send it back
    };

    ape::Vec3 offset{};                      // 0x180 PhysicalEntityDefDesc::offset
    void* collisionShape = nullptr;          // 0x190 the template rigid body (Havok)

protected:
    // NOTE: for subclasses whose console constructors are not ported yet.
    PhysicalEntityDef() = default;
};

class PhysicalEntity : public ScriptedEntity, public EntityInterface17C, public EntityInterface180 {
public:
    // Physics states (+0x190). Asking for kPhys_Enter puts the body into the
    // world and lands in kPhys_InWorld; kPhys_Removed takes the bodies out.
    // NOTE: 3-5 are only recorded here; their names follow the callers
    // (4 is entered when the entity runs out of health).
    enum PhysState : int32_t {
        kPhys_None    = 0,
        kPhys_Enter   = 1,
        kPhys_InWorld = 2,
        kPhys_Deflected = 3,   // bounced or reflected: field_210 is the new velocity
        kPhys_Dead    = 4,
        kPhys_Removed = 6,
    };

    // Builds the entity from its instance description (0x000E9DD8): the
    // owner and launch values, the rigid body cloned from the definition's
    // template (moved to the entity, with the description's velocities, its
    // actions and, with a definition field_108, a trigger body of that radius
    // on layer 7) entering the world, the impact sound, the owner handed to
    // the anim script, the carried entity spawned from the definition and
    // the offscreen marker component.
    explicit PhysicalEntity(const objects::PhysicalInstanceDesc& desc);
    ~PhysicalEntity() override;
    // Slot 5 (0x000EC5B8): the flight. In the world: lifetime, distance
    // from the owner, off-screen loss and the proximity fuse end it; a
    // renewed speed after a bounce, ground following, the body's frame,
    // spin, the fly-by sound, the trigger body, homing and the arrival
    // state run. Deflected: the stored velocity is applied and it re-enters
    // the world. Dying: the definition's blast goes off.
    bool PostUpdate(float dt) override;
    // 0x000EB978: acquires a target in the definition's cone (field_10C:
    // range, angle) and drops a dead one; with flag 28 the velocity turns
    // towards it (flag 27: only in the ground plane) at field_124 rad/s,
    // otherwise the target is dropped once it leaves the field_11C cone
    // (unless flag 19).
    void UpdateHoming(float dt);
    // 0x000EBEF8: definitions with flag 18 hug the ground: a ray cast down
    // ahead of the entity (field_164: lead, depth, max slope in degrees)
    // finds level geometry, and the velocity is turned along that surface
    // when that makes it climb. Not while the target is in sight.
    void FollowGround();
    bool Release(bool kill) override;                                   // slot 10
    void SetTransform(const ape::Matrix34& m) override;                 // slot 21
    void SetVelocity(const ape::Vec3& velocity) override;              // slot 34
    ape::Vec3 GetVelocity() override;                                   // slot 35
    void HandleMessage(const EntityMessage& msg) override;              // slot 43
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;            // slot 76
    void OnHitCategory1(EntityHitRecord& hit) override;                 // slot 84
    void OnHitCategory2(EntityHitRecord& hit) override;                 // slot 85
    void OnHitCategory3(EntityHitRecord& hit) override;                 // slot 86
    void OnHitCategory4(EntityHitRecord& hit) override;                 // slot 87
    bool Damage(float amount, Entity* source, uint32_t type) override;  // slot 88
    float ProjectileDamageScale() const override;                       // slot 89

    // Slot 36: the rigid body (see NOTES on slot 36).
    ape::world::ApeObj* GetRenderObject() override;
    // Physics impacts are handled by the contact callbacks instead.
    void OnHitCategory0(EntityHitRecord& hit) override;                 // slot 83
    // Empty overrides of the +0x17C interface's slots 7/6 (primary slots 97/98).
    void Interface17CSlot7() override;
    void Interface17CSlot6(const void*) override;
    // Slot 94: aims at `target` (its aim point, the origin without one): the
    // aim frame (carriedTransform) moves there, with the carried entity.
    virtual void AimAt(Entity* target);
    // Slot 95: the entity was launched: works out the flight time to the aim
    // point and hands the aim frame, whether there is a target and the
    // definition's launch value to the anim script, which enters "Start".
    virtual void OnLaunched();
    // 0x000EFE28: pushes the body with `force` for one 0.01 s step and has
    // the anim script enter state 0x86E4250F (unless it is already there).
    // NOTE: the state name is not known; the boss of AIPatternBoss uses it.
    void Shove(const ape::Vec3& force);
    // Seconds until the entity reaches the aim point: over the ground at the
    // current horizontal speed, else (straight up or down) along the fall
    // under the body's gravity (0x000EF3C8).
    void UpdateFlightTime();
    // Frame for moving from `from` to `to`: the body is swept through the
    // world when it is in one (definitions with flag 10 die when it hits
    // something); with `orient` and definition flag 22 the forward axis is
    // eased towards the direction of motion (Entity.Projectile.OrientDampening)
    // (0x000EB420).
    void SweepTo(const ape::Matrix34& from, const ape::Vec3& to, ape::Matrix34& out, bool orient);
    // Slot 101: takes the body's frame over: as it is, or (definition flag
    // 22) facing along the body's velocity and rolled by the definition's
    // roll rate.
    virtual void UpdateFromBody(float dt);
    // Slot 99: empty. NOTE: no caller known.
    virtual void Slot99();
    // Primary slot 100 / +0x180 slot 6: stops listening to the body's contacts.
    void Interface180Slot6(void* body) override;

    void SetPhysState(int state, uint32_t arg = 0);
    // The definition rules out every interaction (0x000EFFC8).
    bool InteractionDisabled() const;
    // Slot 96 / contact listener slot 0: a contact point of the main body or
    // the trigger body, while in the world; otherwise contacts are disabled.
    void OnStep(const void* event) override;
    // Main body contact (impacts, reflection, sticking) and trigger body contact:
    // two physical entities touching with their trigger bodies destroy each
    // other. False when the event is not about `ownBody`.
    bool HandleBodyContact(const void* event, void* ownBody);
    // Hands a contact to the anim script variables: 0x28314D16 (int) whether
    // there is another entity, 0xC493B59D (int) its definition name,
    // 0xE00B1920 (float) the slope of `normal` in degrees from straight up,
    // 0x76CA7662 (float) the angle measured by ProbeSurfaceAngle from just
    // off the contact (360 when it finds nothing) (0x000F0B48).
    void SetContactScriptVars(Entity* other, const ape::Vec3& normal, const ape::Vec3& position);
    // Rays cast down around `from` find the ground under the contact; the
    // steepest of its four wedges against `normal`, in degrees, goes to
    // `angle`. False (angle untouched) unless all five rays hit level geometry.
    bool ProbeSurfaceAngle(float& angle, const ape::Vec3& from, const ape::Vec3& normal);
    bool HandleTriggerContact(const void* event, void* ownBody);
    bool HandleScriptedContact(const void* event, ScriptedEntity* other, void* otherBody, const ape::Vec3& normal,
                               const ape::Vec3& contactPos, float closingSpeed);
    void StickTo(Entity* other, void* otherBody);
    // Entity the object is aimed at (counted reference, shared with the
    // offscreen marker when there is one).
    void SetTarget(Entity* target);
    // Force the steering action (kDefFlag_SecondAction) applies to the body
    // this step (0x000EF750).
    ape::Vec3 SteeringForce();
    // Where the carried entity sits; it is moved there at once.
    void SetCarriedTransform(const ape::Matrix34& m);

    const PhysicalEntityDef* Def() const { return static_cast<const PhysicalEntityDef*>(def); }

    void* body = nullptr;                    // 0x184 Havok rigid body
    void* action = nullptr;                  // 0x188 Havok actions added with the body
    void* action2 = nullptr;                 // 0x18C
    int32_t physState = kPhys_None;          // 0x190 PhysState
    float age = 0.0f;                        // 0x194 seconds in the world
    ape::Vec3 field_1A0{};                   // 0x1A0 the description's second physical vector
    // NOTE: entities with type bit 13 keep the one that threw or fired them
    // here (the figures and targets compare it with themselves).
    Entity* owner = nullptr;                 // 0x1B0 counted reference
    Entity* target = nullptr;                // 0x1B4 counted reference
    Entity* carried = nullptr;               // 0x1B8 spawned from the definition
    // 0x1C0 aim frame: identity at the aim point (slot 94); the carried
    // entity (e.g. a marker) sits there.
    ape::Matrix34 carriedTransform{};
    ape::Vec3 launchPoint{};                 // 0x200 where the entity was launched from
    ape::Vec3 field_210{};                   // 0x210
    uint32_t field_220 = 0;                  // 0x220 the description's render id
    void* triggerBody = nullptr;             // 0x224 second body, on collision layer 7
    float flightTime = -1.0f;                // 0x228 seconds to the aim point (UpdateFlightTime)
    float flightClock = 0.0f;                // 0x22C seconds since launch (compared with flightTime)
    audio::SoundName* impactSound = nullptr; // 0x230 NOTE: name from use
    // Contact stages (+0x254).
    enum ContactStage : int32_t {
        kContact_None      = 0,
        kContact_Touching  = 1,   // the main body touched something this step
        kContact_Destroyed = 2,   // the contact destroyed it
        kContact_HitEntity = 3,   // a scripted entity took the projectile hit
    };
    uint32_t impactReaction = 0;             // 0x250 hash of the last impact's outcome
    int32_t contactStage = kContact_None;    // 0x254 ContactStage
    Entity* hitEntity = nullptr;             // 0x258 scripted entity hit last (not referenced)
    // Name hash of the entity hit last (0 when none).
    uint32_t HitEntityName() const;
    uint32_t ignoredTypeBit = 0;             // 0x25C entities of this type bit are passed through (0: none)
    float fuseTime = 0.0f;                   // 0x260 proximity fuse running time (0: not armed)
    float lifetime = 0.0f;                   // 0x264 description +0xF8; 0: unlimited
    float field_268 = 0.0f;                  // 0x268 description +0xFC
    // 0x270 PhysFlags270 (bit 20 cleared on construction; the top byte
    // makes contacts ignored).
    uint32_t field_270 = 0;
    enum PhysFlags270 : uint32_t {
        kPhys270_Reflected   = 0x00040000u,   // bit 18: bounced back; the speed is renewed next update
        kPhys270_NoGroundFollow = 0x00080000u, // bit 19
        kPhys270_FlybySound  = 0x00100000u,   // bit 20: the fly-by sound has played
        kPhys270_Arriving    = 0x00400000u,   // bit 22: the script entered the arrival state
        kPhys270_HitFlag9    = 0x00800000u,   // bit 23: its hits carry damage bit 9 (set when deflected)
    };
    components::OffscreenMarkerComponent* marker = nullptr;  // 0x26C first component of type 0x1E
};

// The physical entity PhysicalEntityDef itself spawns (vtable 0x00B12EC8 +
// 0x00B13068/0x00B13090; built by the definition's Spawn 0x000EAC88): adds
// nothing to the base.
class PlainPhysicalEntity : public PhysicalEntity {
public:
    using PhysicalEntity::PhysicalEntity;
    ~PlainPhysicalEntity() override;
};

// Spawns a projectile (a physical entity) of `def` and launches it
// (0x000EDE30; see PhysicalEntity.cpp).
Entity* SpawnProjectile(float speed, EntityDef* def, Entity* owner, const ape::Matrix34& transform,
                        const ape::Vec3& direction, uint32_t group, Entity* target, const ape::Matrix34* aim,
                        bool keepSpeed);

// A weapon's request to launch a projectile at a target (built by the
// weapon component, 0x00296910 / 0x00296D48). The aim point is the target's
// aim point moved by `targetOffset`, given in a frame whose z axis points
// from the target back to the muzzle and whose y axis is the world up.
struct ProjectileLaunch {
    EntityDef* def = nullptr;          // +0x00 projectile definition
    Entity* owner = nullptr;           // +0x04 the one firing
    uint32_t field_08[2] = {};
    ape::Matrix34 muzzle{};            // +0x10 launch frame (position at +0x40)
    Entity* target = nullptr;          // +0x50
    ape::Vec3 targetOffset{};          // +0x60
    uint32_t group = 0;                // +0x70 collision group of the projectile
    bool leadTarget = false;           // +0x74 aim ahead of a moving target
    // +0x78: the elevation angle (radians) of an aimed launch, or the speed
    // of a direct one.
    float angleOrSpeed = 0.0f;
    // +0x7C: the horizontal reach of an aimed launch (0: unlimited), or for
    // a direct launch (first byte) whether it takes the high arc.
    union {
        float maxRange = 0.0f;
        bool highArc;
    };
};

// Velocity of an aimed launch: unit direction and speed.
struct LaunchSolution {
    ape::Vec3 direction{};             // +0x00
    float speed = 0.0f;                // +0x10
};

// The point a launch aims at: the target's aim point moved by the launch's
// offset.
ape::Vec3 LaunchAimPoint(const ProjectileLaunch& launch);
// Launch at the request's elevation angle that lands on the aim point under
// the projectile's fall acceleration, leading the target with `leadTarget`.
// False without gravity or without a solution (0x000EEB08).
bool SolveAimedLaunch(LaunchSolution& out, const ProjectileLaunch& launch);
// Fires the projectile of an aimed launch ("launch type 1"): a projectile
// without definition or target just leaves the muzzle; otherwise it flies
// the solved arc, aimed at the aim point (shown by the carried marker).
// Null when nothing was spawned or there was no solution (0x000EEE80).
Entity* LaunchAimedProjectile(const ProjectileLaunch& launch);
// Direction of a direct launch ("launch type 2") at the request's speed
// (angleOrSpeed) that meets the aim point under the projectile's fall
// acceleration; with `leadTarget` both the target's and the owner's
// velocities are taken into account. False without gravity or when the aim
// point is out of reach (0x000EE310).
bool SolveDirectLaunch(ape::Vec3& direction, const ProjectileLaunch& launch);
// Fires the projectile of a direct launch: without owner, definition or
// target it just leaves the muzzle; otherwise it flies the solved direction
// at the definition's speed (field_DC), its marker on the aim point (with
// `leadTarget`, twice as far along the shot). Null when nothing was spawned
// or there was no solution (0x000EE710).
Entity* LaunchDirectProjectile(const ProjectileLaunch& launch);

} // namespace entity
} // namespace sly

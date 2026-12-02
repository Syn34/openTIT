// openTIT - Entity classes known only by their vtables whose small virtual
// overrides and destructors sit in 0x00758FF0-0x007594C4. Names are
// descriptive (vtable based); their constructors and updates are not
// ported.
#pragma once

#include "sly/entity/PropEntities.h"

namespace ape { class ApeRefCounted; }
namespace sly::objects { struct RigidEntityB19198InstanceDesc; }
namespace sly::audio { struct SoundName; }

namespace sly {
namespace entity {

// Description of a Bentley remote definition (XML class "BentleyRemote",
// element 0x0E5B671D; class bit 0x1000).
struct BentleyRemoteDefDesc : ScriptedEntityDefDesc {
    explicit BentleyRemoteDefDesc(const EntityDefDesc& loader);
    // The scripted attributes, then the remote's own; another Bentley remote
    // as `parent` supplies the defaults (0x00203718).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    uint32_t remoteType = 6;          // +0x7C "Type" (one of six remote kinds, 6: none)
    int32_t maxInstances = 1;         // +0x80 attribute 0xBF93119A (read as "MaxInstances")
    float lifetime = -1.0f;           // +0x84 attribute 0x43B894DB
    float radius = 0.15f;             // +0x88 "ColRadius"
    float mass = 5.0f;                // +0x8C attribute 0x0023FEF4
    float restitution = 0.9f;         // +0x90 attribute 0x5AF2884A
    float friction = 0.5f;            // +0x94 attribute 0xD9BA76FA
    float gravityFactor = 1.0f;       // +0x98 attribute 0xCEDD379A
    float linearDamping = 0.0f;       // +0x9C "linearDamping"
    float angularDamping = 0.0f;      // +0xA0 "angularDamping"
    uint32_t sound = 0;               // +0xA4 attribute 0x5D1A6CBA (sound name hash)
    uint32_t projectile = 0;          // +0xA8 "projectile" (definition name hash)
};

// The definition of Bentley's remote gadgets (vtable 0x00B19148, 0xE0 bytes):
// the kind of remote, how many may exist, the template body (a sphere) and
// a sound.
class BentleyRemoteDef : public ScriptedEntityDef {
public:
    static constexpr uint32_t kClassBit = 0x1000;
    // Copies the description, builds the template body and resolves the
    // sound (0x00203380).
    explicit BentleyRemoteDef(const BentleyRemoteDefDesc& desc);
    ~BentleyRemoteDef() override;
    // Slot 3: bounds of the template body, the entity default without one.
    void GetBounds(ape::Aabb& out) const override;
    // Slot 7: a remote for the placement (four state layers with 0x20 bytes
    // of state each, entity type bit 12) (0x00204660).
    Entity* Spawn(EntityPlacement* placement) override;

    uint8_t remoteType = 6;           // 0xC0
    uint16_t maxInstances = 1;        // 0xC2
    float lifetime = -1.0f;           // 0xC4
    void* body = nullptr;             // 0xC8 template rigid body (one reference)
    audio::SoundName* sound = nullptr;   // 0xCC (one reference)
    uint32_t projectile = 0;          // 0xD0
};
// Factory of BentleyRemoteDef (0x00203BE4).
EntityDef* CreateBentleyRemoteDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                  const EntityDef* parent);

// Bentley's remote gadget (XML class "BentleyRemote"): a scripted entity with
// one rigid body built from its definition's sphere (vtable 0x00B19198 +
// 0x00B1932C/0x00B19354; constructor 0x002040A0; spawned by
// BentleyRemoteDef, spawn 0x00204660).
class RigidEntityB19198 : public RigidBodyEntity {
public:
    // Flag bits of `groupBits` above the collision group (from the
    // placement's three flags).
    enum RemoteFlags : uint32_t {
        kRemote_GroupMask = 0x00FFFFFFu,
        kRemote_NoPush    = 1u << 28,   // blasts do not push the body. NOTE: name from its use
        kRemote_Flag29    = 1u << 29,   // the script's "SEEKER" variable. NOTE: meaning from the name
        kRemote_Flag30    = 1u << 30,
        kRemote_Flag31    = 1u << 31,
    };
    // The body cloned from the definition's template at the description's
    // transform and velocities, owned by the entity and listened to, the
    // linked entity (`linkedA`, the user), the script's "SEEKER" and
    // "POWER" variables, and the body enters the physics world (0x002040A0).
    explicit RigidEntityB19198(const objects::RigidEntityB19198InstanceDesc& desc);
    ~RigidEntityB19198() override;
    // Slot 10: with `kill` the two linked entities are let go and the body
    // leaves the world with its constraints.
    bool Release(bool kill) override;
    // Slots 25/26: collision group of the body (kept in `groupBits` while
    // the body is out of the world).
    uint32_t GetRenderId() override;
    void SetRenderId(uint32_t id) override;
    // Slots 27/28: gravity factor of the body (the attach link's while attached).
    float GetGravityFactor() override;
    void Detached(float gravityFactor) override;
    // Slot 21: the entity and its body are placed at `m`.
    void SetTransform(const ape::Matrix34& m) override;
    // Slot 34: sets the body's linear velocity (bodies in the world that
    // are neither fixed nor keyframed).
    void SetVelocity(const ape::Vec3& velocity) override;
    // Slot 35: linear velocity of the body.
    ape::Vec3 GetVelocity() override;
    // Slot 37: the entity's world object answers for its own body.
    ape::world::ApeObj* ObjectForCollidable(const void* collidable, int32_t* bone) override;
    // Slot 36: the rigid body (see NOTES on slot 36).
    ape::world::ApeObj* GetRenderObject() override;
    // Slot 76: interaction kinds 0 (not with an entity without team bits)
    // and 4 only, then the base checks.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;
    // Slots 85-87: blasts, environment knocks and projectiles, scaled by
    // the "Entity.BRemote.Damage.*" tuning; a knock of reaction 0x04E8CCF7
    // from an entity of type bit 28 puts layer 0 in state 4 instead.
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;
    // Sets the body's angular velocity (bodies in the world that are neither
    // fixed nor keyframed) (0x00206FF0).
    void SetBodyAngularVelocity(const ape::Vec3& velocity);
    // Slot 88: damage only while there is health left; true while some is.
    bool Damage(float amount, Entity* source, uint32_t type) override;
    // Slot 95: empty. NOTE: no caller known.
    virtual void Slot95();
    // Empty overrides of the +0x17C interface's slots 6/7 (primary slots 97/96).
    void Interface17CSlot6(const void*) override;
    void Interface17CSlot7() override;
    // Primary slot 98 / +0x180 slot 6.
    void Interface180Slot6(void* body) override;

    Entity* linkedA = nullptr;   // +0x188 NOTE: entities held by the object (roles unknown)
    Entity* linkedB = nullptr;   // +0x18C
    uint32_t groupBits = 0;   // +0x190 bits 0-23: collision group, 29-31 RemoteFlags
    ape::Vec3 field_1A0{};    // +0x1A0
    ape::Vec4 field_1B0{0.0f, 0.0f, 0.0f, 1.0f};   // +0x1B0 NOTE: initialised from a constant read as the identity rotation
    uint32_t field_1C0 = 0;   // +0x1C0
    uint32_t field_1C4 = 0;   // +0x1C4
    uint32_t field_1C8 = 0;   // +0x1C8
    int16_t field_1CC = -1;   // +0x1CC
};

// Entity spawned by EntityDefB19378 (vtable 0x00B193C8, 0x1C0 bytes; plain
// entity base) that runs an anim script of its own.
class ScriptedObjectB193C8 : public Entity {
public:
    ~ScriptedObjectB193C8() override;
    // Slot 10: with `kill` the entity leaves the per-frame lists, its script
    // finishes its "End" state and its helper objects go.
    bool Release(bool kill) override;
    // Slot 32: the script is told the new time scale first.
    void SetTimeScale(uint32_t value, bool children) override;
    // Slots 60/61: the script pauses (state 0xE69B8987) and resumes (0xD5E4206F).
    void OnSuspend() override;
    void OnResume() override;
    // @func 0x007594C0 ScriptedObjectB193C8::GetAnimScript
    void* GetAnimScript() override { return animScript; }   // slot 68

    // NOTE: types of the helper objects unknown; +0x1A0 is released, +0x1B0
    // deleted with the entity.
    ape::ApeRefCounted* field_1A0 = nullptr;   // 0x1A0
    void* animScript = nullptr;   // 0x1AC
    ape::ApeRefCounted* field_1B0 = nullptr;   // 0x1B0
};

// Entity spawned by EntityDefB14FD8 (vtable 0x00B15028, constructor
// 0x001A4680; plain entity base) with one array (+0x158).
class EntityB15028 : public Entity {
public:
    ~EntityB15028() override;
    // Slot 10: a kill drops the two referenced objects first.
    bool Release(bool kill) override;
    ape::ApeTArray<void*> field_158;   // +0x158 NOTE: element type unknown
    ape::world::ApeObj* object_170 = nullptr;   // +0x170 counted reference
    ape::world::ApeObj* object_174 = nullptr;   // +0x174 counted reference
};

} // namespace entity
} // namespace sly

// openTIT - Entity classes known only by their vtables whose small virtual
// overrides and destructors sit in 0x00758FF0-0x007594C4. Names are
// descriptive (vtable based); their constructors and updates are not
// ported.
#pragma once

#include "sly/entity/PropEntities.h"

namespace ape { class ApeRefCounted; class ApeAnimScript; class ApeGuiObject; }
namespace sly::objects { struct InstanceDescB193A8; struct BreakableChainInstanceDesc; }
namespace ape::world { class ApeSplineDef; class ApeSplineInstance; }
namespace ape { class ApeAnimScriptVar; }
namespace sly::objects { struct RigidEntityB19198InstanceDesc; }
namespace sly::audio { struct SoundName; }

namespace sly {
namespace entity {

class Character;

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

// Layer-0 state data of a remote (BentleyRemoteDef.cpp).
struct RemoteStateData;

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
        kRemote_Kicked    = 1u << 24,   // kicked by its user: it sticks to any enemy it hits
        kRemote_Flag25    = 1u << 25,   // the script plays state 0x00233246 once (cleared by the update); set by a kick
        kRemote_StickPending = 1u << 27,   // hit something to stick to (see stick); PostUpdate attaches it
        kRemote_Stuck     = 1u << 28,   // attached: follows `stick`; blasts do not push it
        kRemote_Seeker    = 1u << 29,   // the script's "SEEKER" variable: pulled towards the nearest enemy
        kRemote_NoLifetime = 1u << 30,  // never goes off at the end of its lifetime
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
    // Slot 83: a physics collision. An armed remote sticks to the enemy it
    // hits (when that one can be stuck to) or to a fixed / keyframed surface
    // steep enough (Entity.BRemote.StickySlopeMin); hard enough collisions
    // hurt it (Entity.BRemote.Damage.Impact*) (0x00207290).
    void OnHitCategory0(EntityHitRecord& hit) override;
    // Slot 84: a melee hit. Its user with the kick upgrade kicks it away
    // (towards the next target with the second upgrade); anyone else pushes
    // and hurts it (Entity.BRemote.Damage.Melee*) (0x00207C58).
    void OnHitCategory1(EntityHitRecord& hit) override;
    // Sets the body's angular velocity (bodies in the world that are neither
    // fixed nor keyframed) (0x00206FF0).
    void SetBodyAngularVelocity(const ape::Vec3& velocity);
    // Slot 88: damage only while there is health left; true while some is.
    bool Damage(float amount, Entity* source, uint32_t type) override;
    // Slot 94 (and contact listener slot 5): a new contact of the body is
    // a physics impact hit (contacts with layers 5, 16 and 24 are disabled,
    // fatal hits disable theirs); hard enough ones play the definition's
    // sound at the contact (0x00208DE0).
    virtual void OnContact(const void* event);
    void Interface17CSlot5(const void* event) override { OnContact(event); }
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
    // Where the remote stuck to something (0x30-byte record at +0x1A0).
    struct StickInfo {
        // Nothing stuck: zero point, identity rotation, no entity, no bone.
        // @func 0x007614B4 RigidEntityB19198::StickInfo::StickInfo
        StickInfo() = default;
        ape::Vec3 point{};                         // +0x00 stick point in the frame of the bone, object or body below
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x10
        Entity* entity = nullptr;                  // +0x20 entity the remote stuck to
        void* body = nullptr;                      // +0x24 fixed / keyframed body stuck to (point and rotation in its frame)
        ape::world::ApeObj* object = nullptr;      // +0x28 world object of the entity stuck to (point and rotation in its frame)
        int16_t bone = -1;                         // +0x2C bone of the stuck entity (point and rotation then in its frame), -1: none
    };
    // Slot 9: state 0 enters play their script state; updates of state 1
    // (lifetime, seeking, pods), 2 (trigger), 3 (blast) and 4 (gone)
    // (0x00204DD0).
    bool OnMessage(const Message& message) override;
    // Slot 5: a remote that just stuck to something takes the collision
    // group of what it stuck to, plays its "stuck" script state and tells
    // the entity; a stuck remote then rides along with the body, the bone
    // or the world object (0x00206580). False once it has no health left
    // (unless kState_Killed is set), the entity it stuck to is gone or its
    // body has left the world.
    bool PostUpdate(float dt) override;
    // Copies the stick record; true while the remote is stuck
    // (kRemote_Stuck) (0x00761518).
    bool GetStick(StickInfo& out) const;
    // Replaces the user / the target entity, holding a reference to the
    // new one and dropping the old one (0x00757B58 / 0x00757C9C).
    void SetLinkedA(Entity* entity);
    void SetLinkedB(Entity* entity);

    StickInfo stick;          // +0x1A0

private:
    // Parts of OnMessage (inline on the console).
    bool UpdateArmed(float dt);
    // Parts of OnHitCategory0 / OnHitCategory1 (inline on the console).
    bool CanStickTo(Entity* enemy) const;
    void StickToEntity(Entity* enemy);
    void StickToBody(void* body, const ape::Vec3& normal);
    void Kick(Character* user);
    bool UpdatePod(float dt, RemoteStateData& data);
    void Explode(uint8_t type);
};

// Description of the radar guide definition (registry word 0x80).
struct EntityDefB19378Desc : EntityDefDesc {
    explicit EntityDefB19378Desc(const EntityDefDesc& loader);
    // The loader's shared fields, then the guide's attributes; another guide
    // definition as `parent` supplies the defaults (inline in 0x0020A298).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    uint32_t field_4C = 0;            // +0x4C attribute 0x3D6A1C6C (read, not kept by the definition)
    uint32_t attachName = 0;          // +0x50 attribute 0xBD10D20C: object or bone the label follows
    uint32_t labelColor = 0;          // +0x54 attribute 0xC9796122: HUD colour name of the label
    uint32_t script = 0;              // +0x58 attribute 0xF89FDD94 (read as "ScriptLifetime")
    float scaleDistMin = 15.0f;       // +0x5C "ScaleDistMin"
    float scaleDistMax = 300.0f;      // +0x60 "ScaleDistMax"
    float scaleMin = 1.0f;            // +0x64 "ScaleMin"
    float scaleMax = 25.0f;           // +0x68 "ScaleMax"
    float spinRate = 10.0f;           // +0x6C attribute 0x291411AE: degrees per second about the up axis
    bool noScale = false;             // +0x70 "noScale"
    bool inheritRot = false;          // +0x71 "inheritRot"
    bool field_72 = false;            // +0x72 attribute 0xD41AD6F9
};

// The radar's path guide definition (vtable 0x00B19378, 0xC0 bytes; XML
// factory 0x0020A298): the marker entity standing at a goal, with its
// projector, a spin rate, an optional script and a label colour.
class EntityDefB19378 : public EntityDef {
public:
    static constexpr uint32_t kRegistryWord = 0x80;   // NOTE: tells guide definitions apart (parent check)
    // Copies the description and looks the script up in the default library
    // (0x0020A0F0).
    explicit EntityDefB19378(const EntityDefB19378Desc& desc);
    ~EntityDefB19378() override;
    // Slot 7: a guide for the placement (a PlacementB193A8) (0x0020A9C8).
    Entity* Spawn(EntityPlacement* placement) override;

    uint32_t field_8C = 0;                  // 0x8C
    uint32_t attachName = 0;                // 0x90
    uint32_t labelColor = 0;                // 0x94
    ape::ApeAnimScript* script = nullptr;   // 0x98
    float scaleDistMin = 15.0f;             // 0x9C
    float scaleDistMax = 300.0f;            // 0xA0
    float scaleMin = 1.0f;                  // 0xA4
    float scaleMax = 25.0f;                 // 0xA8
    float spinRate = 10.0f;                 // 0xAC degrees per second
    bool noScale = false;                   // 0xB0
    bool inheritRot = false;                // 0xB1
    bool field_B2 = false;                  // 0xB2
};
// Factory of EntityDefB19378 (0x0020A298).
EntityDef* CreateEntityDefB19378(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                 const EntityDef* parent);

// The radar's path guide (spawned by EntityDefB19378; vtable 0x00B193C8,
// 0x1C0 bytes; plain entity base): a marker at the goal with a spinning
// projector (component 0x14), its definition's script and an optional
// screen label (the job / hideout name) that follows it.
class ScriptedObjectB193C8 : public Entity {
public:
    // Identity frame, the projector, the label of the description (shown
    // unless the description says otherwise), the script with the
    // description's transform and the label's colour and anchor (0x0020A688).
    explicit ScriptedObjectB193C8(const objects::InstanceDescB193A8& desc);
    ~ScriptedObjectB193C8() override;
    // Slot 4: the base update, then the projector stands at its offset from
    // the guide, turned by its angles plus the spin, which advances at the
    // definition's rate (0x0020AD00).
    bool Update(float dt) override;
    // Slot 22: showing the guide brings the projector to full opacity; the
    // projector is shown too while the guide is shown (0x0020B9D0).
    void SetVisible(bool visible, bool immediate, bool children, bool components) override;
    // Slot 14: the projector shows with the guide (and fades out when it is
    // not to be shown); the marker object sits at the anchor moved by
    // Entity.Marker.Offset (TriggerJobOffset for field_B2 guides), turned by
    // its procedural animation and, unless noScale, scaled with the camera
    // distance between the definition's limits; in gameplay the label is
    // placed on screen over the label object, bone or entity (hidden behind
    // the camera, and taken down again by a frame callback) (0x0020B060).
    void UpdateFade() override;
    // Console slot 71 (0x0020B8DC): the entity's opacity (Entity::SetAlpha)
    // and the projector's. NOTE: the port's Entity slot 71 is GetAimPoint;
    // this class gives the slot a setter of its own.
    void SetGuideAlpha(uint8_t alpha, bool children);
    // Callback list 10 entry: the label goes away again (0x0020BB9C).
    static void HideLabelCallback(void* unused, ScriptedObjectB193C8* guide);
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

    // The radar sets the frame of the marker's anchor each update.
    // @func 0x00760DBC ScriptedObjectB193C8::SetAnchor
    void SetAnchor(const ape::Matrix34& frame)
    {
        field_160.xAxis = {frame.xAxis.x, frame.xAxis.y, frame.xAxis.z, field_160.xAxis.pad};
        field_160.yAxis = {frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, field_160.yAxis.pad};
        field_160.zAxis = {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, field_160.zAxis.pad};
        field_160.translation = {frame.translation.x, frame.translation.y, frame.translation.z,
                                 field_160.translation.pad};
    }

    enum GuideFlags : uint8_t {
        kGuide_Shown = 0x80,   // the projector is shown (the description's field_94 clear)
    };

    ape::Matrix34 field_160{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                            {0.0f, 0.0f, 0.0f, 1.0f}};   // 0x160 NOTE: frame used by the fade pass
    // NOTE: type of the helper object unknown; released with the entity.
    ape::ApeRefCounted* field_1A0 = nullptr;   // 0x1A0
    EntityComponent* projector = nullptr;      // 0x1A4 component 0x14
    float spin = 0.0f;                         // 0x1A8 degrees
    void* animScript = nullptr;                // 0x1AC
    ape::ApeGuiObject* field_1B0 = nullptr;    // 0x1B0 the label (owned; deleted with the entity)
    ape::world::ApeObj* labelObject = nullptr; // 0x1B4 object the label follows
    int32_t labelBone = 0;                     // 0x1B8 or bone
    uint8_t guideFlags = 0;                    // 0x1BC GuideFlags
};

// Breakable chain (spawned by EntityDefB14FD8, vtable 0x00B15028; plain
// entity base): a column of piece entities hanging down from the placement,
// each attached to the one above it, and a run-time spline running through
// them (one point per piece joint, piece length apart along the placement's
// down axis).
class EntityB15028 : public Entity {
public:
    // One piece (0x20 bytes on the console).
    struct Piece {
        Entity* entity = nullptr;                          // +0x00 the spawned piece
        ape::world::ApeSplineInstance* spline = nullptr;   // +0x04 the piece's own spline (hidden)
        ape::ApeAnimScriptVar* var = nullptr;              // +0x08 float script variable 0xBBBC16FF
        float field_0C = 3.0f;                             // +0x0C
        float values[3] = {3.0f, 3.0f, 3.0f};              // +0x10 the placement's piece values
        uint32_t flags = 0;                                // +0x1C NOTE: bit 31 cleared, meaning unknown
    };

    // Spawns the pieces of the definition's piece definition (hash +0xA0),
    // one per description piece, and builds the chain spline (0x001A4680).
    explicit EntityB15028(const objects::BreakableChainInstanceDesc& desc);
    ~EntityB15028() override;
    // Slot 10: a kill drops the spline definition and instance first.
    bool Release(bool kill) override;
    // Slot 4: runs the pieces' break cycle. Each piece goes intact (0) ->
    // cracking (1) -> broken (2) -> regrowing (3) -> intact, each state
    // lasting the piece's value for it (`values`). A piece that breaks cuts
    // the chain spline above it and drops the characters riding below the
    // cut; a broken piece under an intact one comes back (the spline grows
    // by one link) (0x001A61BC).
    bool Update(float dt) override;
    // Slot 7: a character riding the chain cracks the piece it holds and
    // the pieces below it; one marked piece at a time regrows once the top
    // piece's animation can be stopped (0x001A6B48).
    bool PostUpdate(float dt) override;

    // Piece states (layer 0).
    enum PieceState : int {
        kPiece_Intact   = 0,
        kPiece_Cracking = 1,
        kPiece_Broken   = 2,
        kPiece_Regrow   = 3,
    };
    static constexpr uint32_t kPiece_Marked = 0x80000000u;   // Piece::flags: waiting to regrow

    ape::ApeTArray<Piece> pieces{16, nullptr, true};       // +0x158
    float pieceLength = 0.0f;                              // +0x16C height of the first piece's bounds
    ape::world::ApeSplineDef* splineDef = nullptr;         // +0x170 counted reference
    ape::world::ApeSplineInstance* spline = nullptr;       // +0x174 counted reference
    uint32_t splinePieceCount = 0;                         // +0x178

private:
    // Piece `index` enters `state`: the script float variable takes `value`
    // and the anim script the state's script state.
    void EnterPieceState(Piece& piece, int state, float value);
    // Lays the chain spline out with `links` links (points past the last
    // link sit at its end) and scales the riders' positions to match.
    void ResizeSpline(uint32_t links);
};

} // namespace entity
} // namespace sly

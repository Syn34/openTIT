// openTIT - Projectiles (physical entities, 0x000F0000-0x000F6000).
//
// Three projectile classes share a common (abstract, inlined) projectile base
// on top of the physical entity: the plain projectile (vtable 0x00B130E8),
// a second kind (0x00B13308) and EntityProjectileMine (0x00B13528, named in
// its spline error message). Each has its own definition class.
#pragma once

#include "sly/entity/PhysicalEntity.h"
#include "sly/game/Tween.h"

namespace sly {
namespace entity {

// Definition of Projectile (vtable 0x00B130B8, 0x1C0 bytes).
class ProjectileDef : public PhysicalEntityDef {
public:
    explicit ProjectileDef(const PhysicalEntityDefDesc& desc) : PhysicalEntityDef(desc) {}
    ~ProjectileDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x000F27D0)
    float field_194 = 0.0f;       // 0x194 attribute 0xB81F0E21
    float field_198 = 0.0f;       // 0x198 attribute 0xB81F0D33
    float field_19C = -1.0f;      // 0x19C attribute 0x4BC4DED1
    float field_1A0 = 0.0f;       // 0x1A0 attribute 0x4BA728F9
    // 0x1A4 how much of the launch speed is turned upwards into an arc
    // (attribute 0x04F32F5C). NOTE: name from use.
    float arcFactor = 0.0f;
    uint32_t field_1A8 = 0;       // 0x1A8 index of the value of attribute 0xE8DB4898 (two known)
    float field_1AC = 0.0f;       // 0x1AC attribute 0x39F5434C (degrees in the file)
    float field_1B0 = 0.0f;       // 0x1B0 attribute 0xA3D3DF7A (degrees in the file)
    bool field_1B4 = false;       // 0x1B4 attribute 0x99A462A8
};

// Definition of SplineProjectile (vtable 0x00B132D8, 0x1B0 bytes).
class SplineProjectileDef : public PhysicalEntityDef {
public:
    explicit SplineProjectileDef(const PhysicalEntityDefDesc& desc) : PhysicalEntityDef(desc) {}
    ~SplineProjectileDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x000F39D0)
    float field_194 = 1.0f;       // 0x194 attribute 0x7ECB8527
    float field_198 = 0.5f;       // 0x198 attribute 0xCCF74C48
    float field_19C = 1.0f;       // 0x19C attribute 0x9E8B1865
    float field_1A0 = 0.0f;       // 0x1A0 attribute 0x21684859
    float field_1A4 = 1.0f;       // 0x1A4 attribute 0x7D9DFBE4
};

// Definition of EntityProjectileMine (vtable 0x00B134F8, 0x1C0 bytes).
class ProjectileMineDef : public PhysicalEntityDef {
public:
    explicit ProjectileMineDef(const PhysicalEntityDefDesc& desc) : PhysicalEntityDef(desc) {}
    ~ProjectileMineDef() override;
    Entity* Spawn(EntityPlacement* placement) override;   // slot 7 (0x000F4B40)
    uint32_t splinePath = 0;      // 0x194 hash "SplinePath"
    float splineSpeed = 1.0f;     // 0x198 attribute "SplineSpeed"
    bool field_19C = false;       // 0x19C attribute 0xFBCDDB3B
    float aggroRadius = 1.0f;     // 0x1A0 attribute "AggroRadius"
    float field_1A4 = 0.0f;       // 0x1A4 attribute 0x35FE9ECF
    float field_1A8 = 1.0f;       // 0x1A8 attribute 0x37CC9D25
    float field_1AC = 0.0f;       // 0x1AC attribute 0xB289BA5E
    float field_1B0 = 0.0f;       // 0x1B0 attribute 0x9EB4518A
    bool armOnApproach = false;   // 0x1B4 attribute 0x0927884E. NOTE: name from use (arms the mine in state 1)
    bool aggroEnabled = true;     // 0x1B5 attribute "AggroEnabled"
    bool field_1B6 = false;       // 0x1B6 attribute 0x644AB625
};

// Plain projectile (0x2F0 bytes; constructor 0x000F2488).
class Projectile : public PhysicalEntity {
public:
    // The launch frame (the description's transform) and, while the body is
    // in the world, the description's velocity; a random side (+1/-1), the
    // matching roll (0 or -pi) with definition field_1B4, and a random value
    // between the definition's field_194 and field_198 (0x000F2488).
    explicit Projectile(const objects::PhysicalInstanceDesc& desc);
    ~Projectile() override;
    // Slot 95: lobs the projectile (an upward share of the launch speed and
    // the matching arc value) before the base launch.
    void OnLaunched() override;
    // Slot 94: the aim frame takes the target's orientation at its aim
    // point; without a target it is level, 150 units ahead of the
    // projectile.
    void AimAt(Entity* target) override;
    // Slot 101: flies the launch frame along the launch velocity (bent down
    // by the arc), spins `roll` at the definition's rate (times `side`) and
    // places the body off the flight line: field_2C8 (eased towards
    // field_2C4) scaled by the share of the way still to go, along the x
    // axis turned by the roll (definition mode 0), by a weave between
    // field_1AC and field_1B0 (mode 1) or not at all. The entity takes the
    // body's frame (0x000F30B8).
    void UpdateFromBody(float dt) override;
    const ProjectileDef* Def() const { return static_cast<const ProjectileDef*>(def); }

    ape::Matrix34 launchTransform{};  // 0x280
    float roll = 0.0f;        // 0x2C0 NOTE: name from its values (0 or -pi)
    float field_2C4 = 0.0f;   // 0x2C4 random between ProjectileDef::field_194 and field_198
    float field_2C8 = 0.0f;   // 0x2C8
    float side = 1.0f;        // 0x2CC +1 or -1
    ape::Vec3 launchVelocity{};   // 0x2D0
    float arc = 0.0f;         // 0x2E0 NOTE: name from use
};

// A projectile that flies along a spline (0x2B0 bytes; definition element
// "ProjectileSpline").
class SplineProjectile : public PhysicalEntity {
public:
    // The curve values of the definition (inline in SplineProjectileDef::Spawn).
    explicit SplineProjectile(const objects::PhysicalInstanceDesc& desc);
    ~SplineProjectile() override;
    // Slot 4: drops an owner that died, runs the scripted update and
    // advances the flight time, faster while the boost lasts.
    bool Update(float dt) override;
    bool PostUpdate(float dt) override;
    bool Release(bool kill) override;
    // Slot 94: aims only while field_290 is below field_2A0.
    void AimAt(Entity* target) override;
    // Slot 95: the base launch.
    void OnLaunched() override;
    // Slot 101: flies along the curve from the launch point to the aim point
    // (past the end it keeps the last step), facing along it with
    // definition flag 22.
    void UpdateFromBody(float dt) override;
    // Point of the flight curve at `t` (0..1): a quadratic Bezier from the
    // launch point to the aim point whose control point lies sideScale along
    // `side` and forwardScale of the distance towards the aim (0x000F4448).
    ape::Vec3 FlightPoint(float t) const;
    // @func 0x000F43FC SplineProjectile::SetField280
    void SetField280(const ape::Vec3& value) { field_280 = { value.x, value.y, value.z, field_280.pad }; }

    ape::Vec3 field_280{};    // 0x280 side direction of the flight curve
    float field_290 = 0.0f;   // 0x290 flight time so far
    float boostTime = 0.0f;   // 0x294 NOTE: time into the boost (names from the update)
    float sideScale = 0.0f;   // 0x298
    float forwardScale = 0.0f;   // 0x29C
    float field_2A0 = 0.0f;   // 0x2A0 flight duration
    float boostDuration = 0.0f;   // 0x2A4 the extra speed fades out over this time
    float boostScale = 0.0f;      // 0x2A8 extra flight time per second at the start
};

// Mine that drifts along a spline path (0x2F0 bytes; constructor 0x000F4A08).
class EntityProjectileMine : public PhysicalEntity {
public:
    // Looks up the definition's spline path; with one the mine starts in
    // state 2 (0x000F4A08).
    explicit EntityProjectileMine(const objects::PhysicalInstanceDesc& desc);
    ~EntityProjectileMine() override;
    bool Release(bool kill) override;
    // Slot 4: the script update, then the mine's state: 0 waits for a
    // player, 1 heads for targetPoint, 2 travels its spline path back and
    // forth (or round), 3 chases its target, turning by at most the second
    // tween's degrees per update (0x000F5518). In every state it keeps
    // looking for a player within reach.
    bool Update(float dt) override;
    // Mine states (0x000F498C); state 1 arms it when the definition says so.
    void SetState(int newState);
    // Heads for `point` and switches to state 1 (0x000F5E28).
    void SetTargetPoint(const ape::Vec3& point);
    // When the definition lets the mine chase (aggroEnabled) and the first
    // player is within aggroRadius of it, takes the player as its target (the
    // offscreen marker follows it), restarts its two tweens and heads for
    // the player in state 3 (0x000F5200).
    void AcquireTarget();
    // Blasts hurt the mine; without health left it enters physics state 4.
    void OnHitCategory2(EntityHitRecord& hit) override;
    const ProjectileMineDef* Def() const { return static_cast<const ProjectileMineDef*>(def); }

    bool armed = false;       // 0x270
    int32_t state = 0;        // 0x274
    void* spline = nullptr;   // 0x278 spline path (ProjectileMineDef::splinePath)
    float splineDistance = 0.0f;   // 0x27C distance travelled along the spline path
    bool forward = true;           // 0x280 travelling the spline forwards
    ape::Vec3 field_2D0{};    // 0x2D0
    ape::Vec3 targetPoint{};  // 0x2E0

    FloatTween tween_284;     // 0x284
    FloatTween tween_2A8;     // 0x2A8
};

} // namespace entity
} // namespace sly

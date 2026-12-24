// openTIT - <Weapon> component (type 0x13, vtable 0x00B1C838, 0x520 bytes;
// constructor 0x0025DE10, members 0x00294540-0x002973B8). Other modules call
// it the "skin" component (entity::kComp_Skin).
//
// Up to six firing points, each with a projectile definition, two scripts
// (played on the point when firing) and the owner's bone or object it fires
// from. Shots are spaced by a random interval between the description's
// (or an override's) bounds and taken in order, at random or all at once;
// the live projectiles are counted against a limit. An optional entity (the
// gun model) follows the weapon's frame.
#pragma once

#include "sly/components/ComponentDescs2.h"
#include "sly/entity/Entity.h"

#include "ape/memory/ApeTArray.h"

namespace ape { class ApeAnimScript; }
namespace ape::world { class ApeObj; }

namespace sly {
namespace components {

class WeaponComponent : public entity::EntityComponent {
public:
    explicit WeaponComponent(const WeaponComponentDesc* desc);
    ~WeaponComponent() override;

    // Slot 5: the shots ignore the owner's collision group (its render id)
    // unless one was set before.
    void OnOwnerSpawned(entity::Entity* owner) override;
    // Slot 6: drops finished shots, fires when due and places the attached
    // entity.
    void Update(float dt) override;

    // Fire order (description +0x400).
    enum FireOrder : uint32_t { kOrder_Sequential = 0, kOrder_Random = 1, kOrder_All = 2 };
    // Flag word (+0x4F4).
    enum Flags : uint32_t {
        kFlag_AimAtTarget  = 1u << 27,   // plain shots fly at the target, not straight out of the muzzle
        kFlag_Firing       = 1u << 28,   // fire continuously
        kFlag_FireAlways   = 1u << 29,   // NOTE: launch by type even without a live target
        kFlag_FireOnce     = 1u << 30,   // fire at the next chance
        kFlag_KeepTarget   = 1u << 31,   // the target stays after a shot
        kLevelShift        = 19,         // bits 19-26: level shown by the scripts
    };

    // The entity the shots aim at (one reference held; 0x00296758).
    void SetTarget(entity::Entity* target, bool keep);
    // Asks for a shot at the next chance (kFlag_FireOnce) or withdraws the
    // request.
    // @func 0x0074DC24 WeaponComponent::SetFireOnce
    void SetFireOnce(bool on) { flags = on ? (flags | kFlag_FireOnce) : (flags & ~uint32_t(kFlag_FireOnce)); }
    // Sets firing point `point`'s offset and local rotation (radians).
    // @func 0x0074DA18 WeaponComponent::SetFirePoint
    void SetFirePoint(uint32_t point, const ape::Vec3& rotation, const ape::Vec3& offset)
    {
        WeaponFirePoint& p = points[point];
        p.rot10.x = rotation.x;
        p.rot10.y = rotation.y;
        p.rot10.z = rotation.z;
        p.offset.x = offset.x;
        p.offset.y = offset.y;
        p.offset.z = offset.z;
    }
    // Aims at a fixed point (kFlag_FireAlways with aimPoint) or, with null,
    // goes back to aiming at the target (0x00755890).
    void SetAimPoint(const ape::Vec3* point);
    // Frame the next point (nextWeapon) fires from, without an origin
    // override (0x007558E0).
    ape::Matrix34 NextMuzzleFrame() const;
    // A new random shot interval between the bounds (0x0025DD60).
    float ComputeInterval();
    // Level shown through the first point's script (states 0x5611CBE0 + level,
    // 0x002971BC).
    void SetLevel(uint32_t level);
    // Variant word of the ranged firing points (0x00296898 / 0x00296840).
    int32_t Variant() const;
    void SetVariant(int32_t variant);
    // Points without a bone or object fire from the owner's attach point of
    // their name (entity slot 70; 0x002972C0).
    void RefreshAttachPoints();
    // The second script of point `point` (default library, then the gadget
    // library; 0x002973B8).
    void SetPointScript(uint32_t scriptName, uint32_t point);
    // Fires point `point` at `target` (0x00296810 swaps its arguments).
    void FireAt(entity::Entity* target, uint32_t point);

    struct Weapon {                              // 0x1C bytes
        entity::EntityDef* projectile = nullptr; // +0x00 projectile definition (def flag 0x2000)
        ape::ApeAnimScript* scriptA = nullptr;   // +0x04
        ape::ApeAnimScript* scriptB = nullptr;   // +0x08
        ape::world::ApeObj* object = nullptr;    // +0x0C object of the owner it fires from
        int32_t bone = -1;                       // +0x10 or bone (-1: none)
        void* attachPoint = nullptr;             // +0x14 entity slot 70 result
        float speedOverride = 0.0f;              // +0x18 projectile speed set by Entity::SwapWeapon
    };

    Weapon weapons[WeaponComponentDesc::kMaxFirePoints];       // 0x20
    uint32_t weaponCount = 0;                                  // 0xC8
    WeaponFirePoint points[WeaponComponentDesc::kMaxFirePoints] = {};   // 0xD0
    uint32_t pointCount = 0;                     // 0x490
    float intervalMin = 0.0f;                    // 0x494
    float intervalMax = 0.0f;                    // 0x498
    ape::Vec3 scatterRange{};                    // 0x4A0
    uint32_t fireOrder = kOrder_Sequential;      // 0x4B0
    uint32_t attachedDef = 0;                    // 0x4B4 entity definition following the weapon
    uint32_t maxShots = 0;                       // 0x4B8 live projectiles allowed (0: any)
    bool onlyWhenDrawn = false;                  // 0x4BC
    ape::world::ApeObj* ownerObject = nullptr;   // 0x4C0
    float timer = 0.0f;                          // 0x4C4 since the last shot (at most interval)
    float intervalMinOverride = 0.0f;            // 0x4C8 (<= 0: the description's)
    float intervalMaxOverride = 0.0f;            // 0x4CC
    float interval = 0.0f;                       // 0x4D0 until the next shot
    float field_4D4 = 0.0f;                      // 0x4D4
    uint32_t ownerGroup = 0;                     // 0x4D8 collision group the shots ignore
    entity::Entity* target = nullptr;            // 0x4DC
    ape::Vec3 aimPoint{};                        // 0x4E0 aimed at with kFlag_FireAlways
    uint32_t nextWeapon = 0;                     // 0x4F0
    uint32_t flags = kFlag_AimAtTarget;          // 0x4F4 Flags
    uint32_t projectileTag = 0;                  // 0x4F8 given to every shot (projectile +0x25C)
    void (*preShotCallback)(entity::Entity* owner) = nullptr;   // 0x4FC
    void (*shotCallback)(entity::Entity* owner) = nullptr;   // 0x500
    entity::Entity* attached = nullptr;          // 0x504
    ape::ApeTArray<entity::Entity*> shots;       // 0x508 live projectiles

private:
    // Fires point `point` at `at` (else the target): its two scripts play,
    // then its projectile is launched as its launch type says (a fan of
    // shots when the point spreads); the live shots are counted (0x00295268).
    void Fire(uint32_t point, entity::Entity* at);
    // Plays `script` on firing point `point` with the owner, the point's
    // object and the target bound (0x00294DD0); the aim frame is worked out
    // once per shot.
    void PlayPointScript(ape::Matrix34& aim, bool& aimReady, uint32_t point, ape::ApeAnimScript* script,
                         ape::world::ApeObj* object, entity::Entity* at);
    // A shot to count against the limit.
    void TrackShot(entity::Entity* shot);
public:
    // The frame point `point` aims at: the target's frame at its aim point,
    // led by its velocity (and dropped to the ground when the point asks);
    // with kFlag_FireAlways the owner's frame at aimPoint. False without a
    // target to aim at (0x00250AF0).
    bool AimFrame(ape::Matrix34& out, uint32_t point, entity::Entity* at) const;
    // An identity frame where the active point's muzzle ray (40 m) first
    // hits something other than the owner, else at its end (0x002947F8).
    ape::Matrix34 AttachedTransform() const;

    // A shot being worked out: the muzzle frame, the aim frame shared with
    // the point scripts (worked out at most once) and the launch speed.
    struct Shot {
        ape::Matrix34 frame;                     // +0x00 muzzle frame (out)
        ape::Matrix34* aim = nullptr;            // +0x40
        float speed = 0.0f;                      // +0x44 (out)
        bool aimReady = false;                   // +0x48 `aim` holds the aim frame
    };
    // The frame point `point` fires from: its source frame (the aim frame for
    // points firing along the aim, else its object, bone, attach point, the
    // owner's object or the owner), kept upright when the point asks, moved
    // to `origin` when given, turned and offset by the point's local
    // rotation (blended towards the second rotation with the owner's speed)
    // and scattered at random; plus the launch speed (weapon override, point
    // override, else the projectile definition's) (0x00250F40).
    void MuzzleFrame(Shot& shot, uint32_t point, const ape::Vec3* origin) const;

    // The direction the next point (nextWeapon) must shoot in to reach `at`
    // (else the target): by its launch type an aimed (ballistic) or direct
    // launch solution, nothing for homing shots (type 3), else towards the
    // aim frame. False without a live target (unless kFlag_FireAlways) or
    // a solution (0x00296910).
    bool LaunchDirection(ape::Vec3& out, entity::Entity* at) const;
    // The same for point `point`, except that without a live target the
    // muzzle's z axis is the answer, and the aim direction is replaced by the
    // muzzle's z axis while flag bit 27 is clear (0x00296D48).
    bool ShotDirection(ape::Vec3& out, entity::Entity* at, uint32_t point) const;

private:
    bool SolveShotDirection(ape::Vec3& out, entity::Entity* at, uint32_t point, bool shotRules) const;
};

} // namespace components
} // namespace sly

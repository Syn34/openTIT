// openTIT - Character body model for the PC physics world.
//
// On the console the <Physics> component drives an hkpCharacterRigidBody:
// a capsule rigid body whose velocity the game sets every frame, with
// Havok's solver keeping it out of the level and reporting its support
// (the surfaces under it). This module is the PC replacement: a kinematic
// capsule moved by "move and slide" against the bodies of physics::World.
// It is new PC code, not a port of Havok. It provides:
//   * support queries: whether the capsule stands on a walkable surface
//     (normal within the slope limit) within a short probe distance below;
//   * movement: the capsule follows a velocity for one step, sliding along
//     walls, stepping up onto low ledges and keeping to the ground on the
//     way down small steps and slopes.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include "ape/math/ApeMath.h"

#include <vector>

namespace sly {
namespace physics {

struct CharacterSettings {
    ape::Vec3 up{ 0.0f, 1.0f, 0.0f, 0.0f };   // the character's up direction (unit)
    float maxSlopeCos = 0.70710678f;          // cos of the steepest walkable slope
    float stepHeight = 0.3f;                  // highest ledge the character steps onto
    bool climbSteepSlopes = false;            // the way asked for is followed up steep slopes too
    float supportDistance = 0.1f;             // how far below the feet support is looked for
    float skinWidth = 0.01f;                  // gap kept between the capsule and the level
    bool snapToGround = true;                 // follow the ground down while supported
};

struct CharacterSupport {
    bool supported = false;                   // standing on a walkable surface
    bool touching = false;                    // something is below, walkable or not
    ape::Vec3 point{ 0.0f, 0.0f, 0.0f, 0.0f };
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };
    float distance = 0.0f;                    // gap between the feet and the surface
    Body* ground = nullptr;
};

// Result of one movement step.
struct CharacterMoveResult {
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f };   // where the body ended up
    ape::Vec3 velocity{ 0.0f, 0.0f, 0.0f, 0.0f };   // the velocity left after the collisions
    bool hitCeiling = false;
    bool hitWall = false;
    bool stepped = false;
    CharacterSupport support;
};

// Capsule character body. It does not own the body: the user creates a
// keyframed body with a capsule (or sphere) shape, adds it to the world and
// lets CharacterBody move it.
class CharacterBody {
public:
    CharacterBody() = default;
    explicit CharacterBody(Body* body) : m_body(body) {}

    Body* GetBody() const { return m_body; }
    void SetBody(Body* body) { m_body = body; }

    CharacterSettings& Settings() { return m_settings; }
    const CharacterSettings& Settings() const { return m_settings; }

    // Looks for support below the body at its current transform.
    CharacterSupport CheckSupport() const;

    // Works out where `velocity` takes the body in `dt` seconds (sliding,
    // stepping, keeping to the ground). The body stays where it is with the
    // velocity that the world's next step needs to get it there; the result
    // carries the target position, the velocity the character keeps and
    // the support there.
    CharacterMoveResult Move(const ape::Vec3& velocity, float dt);

    // Pushes the body out of whatever it overlaps (after a teleport or a
    // shape change), by `maxDistance` at most. Returns true when it had to move.
    bool Depenetrate(float maxDistance);

private:
    // How far the body gets from `frame` to `to`, and what it touches, not
    // counting loose bodies much lighter than the character: those are
    // pushed out of its way and never stop or move it.
    float FreeWay(const ape::Matrix34& frame, const ape::Vec3& to, ape::Vec3* normal = nullptr,
                  Body** met = nullptr) const;
    // Tells the listeners of both bodies that the character, moving at `velocity`, runs into `other`. False when
    // one of them does not want it stopped there (it breaks): the body is let through then, in this move.
    bool Touch(Body& other, const ape::Vec3& normal, const ape::Vec3& velocity);
    void Contacts(std::vector<BodyContact>& out) const;
    void LiftOutOfGround(std::vector<BodyContact>& contacts) const;
    // Moves by `delta` with sliding, telling what it runs into at `velocity`; returns the motion left unmade.
    ape::Vec3 SlideMove(const ape::Vec3& delta, const ape::Vec3& velocity, CharacterMoveResult& result);
    // Tries to climb a ledge in front: up, along `delta`, then down.
    bool TryStep(const ape::Vec3& delta);
    // First blocking contact normal at `frame`'s position nudged by `push`.
    bool BlockingNormal(const ape::Matrix34& frame, const ape::Vec3& push, ape::Vec3& normal) const;
    // Bottom of the capsule's shape relative to the body origin, along up.
    float FootOffset() const;

    Body* m_body = nullptr;
    CharacterSettings m_settings;
    std::vector<uint32_t> m_touching;     // uids of the bodies touched in this move
    std::vector<uint32_t> m_wasTouching;  // and in the one before
    std::vector<Body*> m_passed;          // those that do not stop the character in this move
};

} // namespace physics
} // namespace sly

// openTIT - Contact points of a character body and the shape queries the
// character's ledge detection runs on them (PC code).
//
// On the console hkpCharacterRigidBody keeps the contact points of the
// character's capsule (hkpRootCdPoint: position, normal, other body), and
// the ledge check of PhysicsComponent::CheckSupport casts rays into the
// touched shapes to find the triangle or the shape extent behind each
// contact. The PC character model has no persistent contact list, so the
// list is rebuilt on demand from a short sweep along -up plus the current
// overlaps.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include <vector>

namespace sly {
namespace physics {

// One contact of the character body.
struct CharacterContact {
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f };   // on the other body's surface
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };     // from the other body towards the character
    Body* other = nullptr;
};

// Contacts of `body`: what its shape touches when swept `range` along -`up`
// from where it is, then whatever it overlaps (one per body). Returns the count.
int CollectCharacterContacts(const Body& body, const ape::Vec3& up, float range, std::vector<CharacterContact>& out);

// World frame of a body's shape (its transform with the shape offset applied).
ape::Matrix34 ShapeWorldFrame(const Body& body);

// Index of the triangle of a mesh shape placed at `frame` that the ray
// [from, to] hits first (either side), -1 when none or not a mesh.
int RayMeshTriangle(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& from, const ape::Vec3& to);

// World corners of triangle `index` of a mesh shape placed at `frame`.
void MeshTriangleCorners(const Shape& shape, const ape::Matrix34& frame, size_t index, ape::Vec3 corner[3]);

// The furthest the placed shape reaches along the unit `direction`: the
// largest dot(direction, p) over its points (hkpShape::getMaximumProjection
// plus the frame's offset along the direction).
float ShapeMaximumProjection(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& direction);

} // namespace physics
} // namespace sly

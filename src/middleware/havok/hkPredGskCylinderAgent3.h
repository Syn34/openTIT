// hkPredGskCylinderAgent3: the predictive GSK agent for pairs with a cylinder. GSK only
// sees a cylinder's rims as a few points, which makes one that lies on its side rock from
// point to point; while the contact normal is across its axis, the cylinder is therefore
// collided as a capsule of the same radius.
#pragma once
#include "middleware/havok/hkPredGskAgent3.h"

namespace hk::PredGskCylinderAgent3 {

using Data = PredGskAgent3::Data;

// Bits kept in the agent's feature cache flags (bit i + n for body i: 0 = A, 1 = B).
enum Flags : std::uint8_t {
    kIsCylinder = 0x01,        // bits 0, 1: the body's shape is a cylinder
    kUsesCapsule = 0x04,       // bits 2, 3: it is treated as a capsule at the moment
};

// As the plain agent's creation, and notes which shapes are cylinders.
void* create(const Agent3Input& input, AgentEntry* entry, void* data);
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output);
// Registers the agent for cylinders against every convex shape; returns the agent3 type.
int registerAgent3(CollisionDispatcher& dispatcher, int typeA, int typeB);

} // namespace hk::PredGskCylinderAgent3
